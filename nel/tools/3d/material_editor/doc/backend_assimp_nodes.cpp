/**
 * \file backend_assimp_nodes.cpp
 * \brief The NeL properties of the nodes of a model the assimp importer reads (CAssimpBackend): read from
 * the entry of a node in the sidecar and from its own extras in a glTF model file, edited in the document,
 * given to the import for the view, written back where the node keeps them and read back.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "backend_assimp.h"

#include <QFileInfo>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

#include <algorithm>
#include <set>

#include "document.h"
#include "path_text.h"
#include "workspace.h"

#include "../../mesh_utils/gltf_nel_scene.h"
#include "../../mesh_utils/nel_sidecar.h"
#include "../../nel_gltf/gltf_json_patch.h"
#include "../../nel_gltf/gltf_node_props.h"
#include "../../nel_gltf/json_value.h"

using namespace NLSCENEPROPS;

namespace NLMTLDOC {

namespace {

QString fileNameOf(const std::string &path)
{
	return QFileInfo(fromUtf8(path)).fileName();
}

/// The extras of an element of a "nodes" array when they are an object, else NULL
const NLGLTF::CJsonValue *extrasOf(const NLGLTF::CJsonValue *node)
{
	const NLGLTF::CJsonValue *extras = node && node->isObject() ? node->get("extras") : nullptr;
	return extras && extras->isObject() ? extras : nullptr;
}

/// A copy of a JSON value into a member of an object
void copyInto(NLGLTF::CJsonValue &object, const std::string &key, const NLGLTF::CJsonValue &value)
{
	std::string text;
	value.write(text);
	object.set(key.c_str())->parse(text);
}

/// The older keys of the vocabulary of a node that are rows of the table (SNodePropDesc::SidecarKey)
std::vector<std::string> olderKeys()
{
	std::vector<std::string> keys;
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const char *key = nodePropDesc((TNodeProp)p).SidecarKey;
		if (key && std::find(keys.begin(), keys.end(), key) == keys.end())
			keys.push_back(key);
	}
	return keys;
}

/// "a, b and c"
QString wordList(const QStringList &words)
{
	if (words.size() < 2)
		return words.join(QString());
	return words.mid(0, words.size() - 1).join(", ") + " and " + words.last();
}

/// The row an older key of the vocabulary of a node is (SNodePropDesc::SidecarKey); NodePropCount for another key
TNodeProp rowOfOlderKey(const std::string &key)
{
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const char *older = nodePropDesc((TNodeProp)p).SidecarKey;
		if (older && key == older)
			return (TNodeProp)p;
	}
	return NodePropCount;
}

/// A value of a sidecar in a message: a number as it reads, anything else as its JSON
std::string valueText(const NLGLTF::CJsonValue &value)
{
	if (value.isNumber() && !value.isInt())
		return NLGLTF::formatJsonDouble(value.asDouble());
	std::string text;
	value.write(text);
	return text;
}

/// Where a value of a sidecar (was) and the value the text a save writes has in its place (now) first differ, in path,
/// with the two values: a number by its value (as a float where it is the value of a row of floats, all the export
/// reads of it), an object member by member, an array element by element. A member now has not is not compared (a save
/// takes members out on purpose), and a text or a switch is written as it was read.
bool firstChangedNumber(const NLGLTF::CJsonValue &was, const NLGLTF::CJsonValue &now, const std::string &at, bool asFloat, std::string &path,
    std::string &before, std::string &after)
{
	if (was.isNumber())
	{
		bool same = now.isNumber();
		if (same && asFloat)
			same = (float)was.asDouble() == (float)now.asDouble();
		else if (same)
			same = was.isInt() && now.isInt() ? was.asInt() == now.asInt() : was.asDouble() == now.asDouble();
		if (same)
			return false;
		path = at;
		before = valueText(was);
		after = valueText(now);
		return true;
	}
	if (was.isObject() && now.isObject())
	{
		for (const std::pair<std::string, NLGLTF::CJsonValue *> &member : was.members())
		{
			const NLGLTF::CJsonValue *in = now.get(member.first.c_str());
			if (in && firstChangedNumber(*member.second, *in, at.empty() ? member.first : at + "." + member.first, asFloat, path, before, after))
				return true;
		}
	}
	else if (was.isArray() && now.isArray())
	{
		for (size_t i = 0; i < was.size() && i < now.size(); ++i)
			if (firstChangedNumber(*was.at(i), *now.at(i), at + "[" + std::to_string(i) + "]", asFloat, path, before, after))
				return true;
	}
	return false;
}

/// The same for the entry of a material in a sidecar that the writer of the sidecar writes again from the material:
/// what it keeps of it (writeSidecarText: the members of other tools), not what it owns and writes from the material (its
/// name, the alpha mode and cutoff, the sides, the three factors of pbrMetallicRoughness, the nel_* keys of its extras).
/// An entry the writer writes again as it was read (of no material of the model, of a material whose entry the save keeps
/// as it is) is compared whole, with firstChangedNumber.
bool firstChangedNumberOfMaterial(const NLGLTF::CJsonValue &was, const NLGLTF::CJsonValue &now, std::string &path, std::string &before,
    std::string &after)
{
	for (const std::pair<std::string, NLGLTF::CJsonValue *> &member : was.members())
	{
		const std::string &key = member.first;
		const NLGLTF::CJsonValue *in = now.get(key.c_str());
		if (!in || key == "name" || key == "alphaMode" || key == "alphaCutoff" || key == "doubleSided")
			continue;
		const bool pbr = key == "pbrMetallicRoughness", extras = key == "extras";
		if ((!pbr && !extras) || !member.second->isObject() || !in->isObject())
		{
			if (firstChangedNumber(*member.second, *in, key, false, path, before, after))
				return true;
			continue;
		}
		for (const std::pair<std::string, NLGLTF::CJsonValue *> &inner : member.second->members())
		{
			const std::string &name = inner.first;
			const NLGLTF::CJsonValue *inInner = in->get(name.c_str());
			const bool owned = pbr ? (name == "baseColorFactor" || name == "metallicFactor" || name == "roughnessFactor") : name.compare(0, 4, "nel_") == 0;
			if (!inInner || owned)
				continue;
			if (firstChangedNumber(*inner.second, *inInner, key + "." + name, false, path, before, after))
				return true;
		}
	}
	return false;
}

/// The same for the entry of a node in a sidecar: the members of nel_props and the older keys that are values of rows
/// are compared as the rows read them, and not at all for a node the save writes (written: they are the document's)
bool firstChangedNumberOfNode(const NLGLTF::CJsonValue &was, const NLGLTF::CJsonValue &now, bool written, std::string &path, std::string &before,
    std::string &after)
{
	for (const std::pair<std::string, NLGLTF::CJsonValue *> &member : was.members())
	{
		const NLGLTF::CJsonValue *in = now.get(member.first.c_str());
		if (!in)
			continue;
		if (member.first != "extras" || !member.second->isObject() || !in->isObject())
		{
			if (firstChangedNumber(*member.second, *in, member.first, false, path, before, after))
				return true;
			continue;
		}
		for (const std::pair<std::string, NLGLTF::CJsonValue *> &extra : member.second->members())
		{
			const NLGLTF::CJsonValue *inExtras = in->get(extra.first.c_str());
			const std::string at = "extras." + extra.first;
			const TNodeProp older = rowOfOlderKey(extra.first);
			if (!inExtras || (older != NodePropCount && written))
				continue;
			if (extra.first == NLGLTF::NodePropsMember && extra.second->isObject() && inExtras->isObject())
			{
				for (const std::pair<std::string, NLGLTF::CJsonValue *> &prop : extra.second->members())
				{
					const NLGLTF::CJsonValue *inProps = inExtras->get(prop.first.c_str());
					const TNodeProp row = findNodeProp(prop.first);
					CPropValue value;
					const bool ofRow = row != NodePropCount && NLGLTF::propValueFromJson(row, *prop.second, value);
					if (!inProps || (ofRow && written))
						continue;
					if (firstChangedNumber(*prop.second, *inProps, at + "." + prop.first, ofRow && nodePropDesc(row).Type == PropFloat, path, before, after))
						return true;
				}
				continue;
			}
			if (firstChangedNumber(*extra.second, *inExtras, at, older != NodePropCount && nodePropDesc(older).Type == PropFloat, path, before, after))
				return true;
		}
	}
	return false;
}

} // namespace

const INodePropSource *CAssimpBackend::nodeProps(sint fileNode, const std::string &name)
{
	// (a load reads the nodes from the files; a rebuild from the document, for the nodes that take edits)
	if (!m_Building || !m_NodePropsUnavailable.isEmpty())
		return nullptr;
	TSceneNodeId id = NoSceneNode;
	if (fileNode >= 0)
	{
		std::map<sint, TSceneNodeId>::const_iterator it = m_NodeOfFileNode.find(fileNode);
		id = it != m_NodeOfFileNode.end() ? it->second : NoSceneNode;
	}
	else
	{
		std::map<std::string, TSceneNodeId>::const_iterator it = m_NodeOfName.find(name);
		id = it != m_NodeOfName.end() ? it->second : NoSceneNode;
	}
	if (id == NoSceneNode || id > m_NodeStores.size())
		return nullptr;
	// a node with properties in both places is read from them as the export reads it
	const SNodeStore &store = m_NodeStores[id - 1];
	if (store.InFile && store.InSidecar)
		return nullptr;
	return m_Building->nodeProps(id);
}

void CAssimpBackend::readNodeRows(const NLGLTF::CJsonValue *fileRoot, const NLGLTF::CJsonValue *sidecarRoot, std::vector<CNodePropValues> &rows,
    std::vector<SNodeStore> *stores) const
{
	rows.assign(m_NodeStores.size(), CNodePropValues());
	const NLGLTF::CJsonValue *fileNodes = fileRoot && m_UseModelExtras ? fileRoot->get("nodes") : nullptr;
	if (fileNodes && !fileNodes->isArray())
		fileNodes = nullptr;
	// the entries of the sidecar bind by the name, exactly as written
	std::map<std::string, const NLGLTF::CJsonValue *> entries;
	const NLGLTF::CJsonValue *sidecarNodes = sidecarRoot && m_UseModelSidecar ? sidecarRoot->get("nodes") : nullptr;
	for (size_t i = 0; sidecarNodes && sidecarNodes->isArray() && i < sidecarNodes->size(); ++i)
	{
		const NLGLTF::CJsonValue *entry = sidecarNodes->at(i);
		const std::string name = entry->isObject() ? entry->getString("name", std::string()) : std::string();
		if (!name.empty() && !entries.count(name))
			entries[name] = extrasOf(entry);
	}
	for (size_t i = 0; i < m_NodeStores.size(); ++i)
	{
		const SNodeStore &store = m_NodeStores[i];
		const NLGLTF::CJsonValue *fileExtras = fileNodes && store.FileNode >= 0 ? extrasOf(fileNodes->at((size_t)store.FileNode)) : nullptr;
		std::map<std::string, const NLGLTF::CJsonValue *>::const_iterator entry = store.Name.empty() ? entries.end() : entries.find(store.Name);
		// (in a file of a converter nel_shape is the converter's mark, no property)
		const CPlaceNodeProps inFile(fileExtras, !m_NelSource);
		const CPlaceNodeProps inSidecar(entry != entries.end() ? entry->second : nullptr, true);
		bool fileHas = false, sidecarHas = false;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			fileHas = fileHas || inFile.hasEntry(prop);
			sidecarHas = sidecarHas || inSidecar.hasEntry(prop);
			// the sidecar over the model file
			CPropValue value;
			if (inSidecar.hasEntry(prop) ? inSidecar.stored(prop, value) : inFile.stored(prop, value))
				rows[i].setState(prop, SNodePropState(value));
		}
		if (stores && i < stores->size())
		{
			(*stores)[i].InFile = fileHas;
			(*stores)[i].InSidecar = sidecarHas;
		}
	}
}

void CAssimpBackend::refreshNodeStores()
{
	NLGLTF::CJsonValue fileRoot, sidecarRoot;
	bool haveFile = false, haveSidecar = false;
	if (m_Gltf)
	{
		std::string json, err;
		haveFile = NLGLTF::gltfJsonText(m_ModelBytes, json, err) && fileRoot.parse(json, &err) && fileRoot.isObject();
	}
	if (!m_NelSource && m_Sidecar.Exists && !m_Sidecar.RootJson.empty())
		haveSidecar = sidecarRoot.parse(m_Sidecar.RootJson) && sidecarRoot.isObject();
	readNodeRows(haveFile ? &fileRoot : nullptr, haveSidecar ? &sidecarRoot : nullptr, m_SavedNodeProps, &m_NodeStores);

	// what the editor can write of each node of the file
	NLGLTF::CGltfExtrasPatch patch;
	std::string err;
	const bool patchable = m_Gltf && patch.init(m_ModelBytes, err);
	const NLGLTF::CJsonValue *fileNodes = haveFile ? fileRoot.get("nodes") : nullptr;
	for (size_t i = 0; i < m_NodeStores.size(); ++i)
	{
		SNodeStore &store = m_NodeStores[i];
		store.FileProblem.clear();
		store.ShapeData = false;
		store.WholeShape = false;
		store.LodMasters.clear();
		if (store.FileNode < 0)
			continue;
		if (patchable)
			store.FileProblem = patch.nodeProblem((uint)store.FileNode);
		const NLGLTF::CJsonValue *extras = fileNodes && fileNodes->isArray() ? extrasOf(fileNodes->at((size_t)store.FileNode)) : nullptr;
		if (m_NelSource && extras)
		{
			store.ShapeData = !extras->getString("nel_shape_name", std::string()).empty();
			store.WholeShape = nelGltfHoldsWholeShape(*extras);
		}
	}
	m_SidecarNodeNames.clear();
	const NLGLTF::CJsonValue *sidecarNodes = haveSidecar ? sidecarRoot.get("nodes") : nullptr;
	for (size_t i = 0; sidecarNodes && sidecarNodes->isArray() && i < sidecarNodes->size(); ++i)
	{
		const std::string name = sidecarNodes->at(i)->isObject() ? sidecarNodes->at(i)->getString("name", std::string()) : std::string();
		if (!name.empty())
			m_SidecarNodeNames[NLMISC::toLowerAscii(name)] = name;
	}
	m_ConverterLayout = -1;
	m_KeptOutputsChangedBy.assign(NodePropCount, 0);
	m_KeptOutputs = 0;
	if (m_NelSource && haveFile)
	{
		const NLGLTF::CJsonValue *asset = fileRoot.get("asset");
		const NLGLTF::CJsonValue *assetExtras = asset ? asset->get("extras") : nullptr;
		m_ConverterLayout = assetExtras ? (int)assetExtras->getInt("nel_layout", 1) : 1;
		m_KeptOutputs = nelGltfKeptOutputs(fileRoot);
		for (uint p = 0; p < (uint)NodePropCount; ++p)
			m_KeptOutputsChangedBy[p] = nelGltfKeptOutputsChangedBy(fileRoot, (TNodeProp)p);
		// the multi-LOD shapes each node is a level of, as the export builds them
		std::vector<std::vector<uint>> masters;
		nelGltfLodMasters(fileRoot, masters);
		for (SNodeStore &store : m_NodeStores)
		{
			for (size_t m = 0; store.FileNode >= 0 && (size_t)store.FileNode < masters.size() && m < masters[store.FileNode].size(); ++m)
			{
				std::map<sint, TSceneNodeId>::const_iterator master = m_NodeOfFileNode.find((sint)masters[store.FileNode][m]);
				if (master != m_NodeOfFileNode.end())
					store.LodMasters.push_back(master->second);
			}
		}
	}
}

void CAssimpBackend::loadNodeProps(const CMeshUtilsScene &scene, SLoadResult &result)
{
	const std::vector<CMeshUtilsNode> &nodes = scene.nodes();
	m_NodeStores.assign(nodes.size(), SNodeStore());
	m_NodeOfFileNode.clear();
	m_NodeOfName.clear();
	std::map<std::string, uint> nameCount;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		m_NodeStores[i].FileNode = nodes[i].FileNode;
		m_NodeStores[i].Name = nodes[i].Name;
		++nameCount[nodes[i].Name];
	}
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		SNodeStore &store = m_NodeStores[i];
		store.NameCount = nameCount[store.Name];
		if (store.FileNode >= 0)
			m_NodeOfFileNode[store.FileNode] = (TSceneNodeId)i + 1;
		if (!m_NodeOfName.count(store.Name))
			m_NodeOfName[store.Name] = (TSceneNodeId)i + 1;
	}
	refreshNodeStores();
	m_NodePropsUnavailable.clear();
	if (m_NelSource && m_ConverterLayout < 3)
		m_NodePropsUnavailable = "This glTF was saved from a .max file by an earlier version of the tools: its export does not read the NeL "
		                         "properties of its nodes, so a change of them would change nothing. Save the .max file as glTF again, then "
		                         "edit the properties in the new file.";
	else if (!m_NelSource && m_Sidecar.Exists && !m_UseModelSidecar)
		m_NodePropsUnavailable = QString("The node part of the sidecar '%1' cannot be used (see the messages): the editor does not write over it. "
		                                 "Repair it, then open the model again.")
		                             .arg(fileNameOf(m_SidecarPath));
	result.NodeProps = m_SavedNodeProps;
	// a converter's file: what the export makes of the nodes whose objects the file keeps in its outputs, by their rows (the
	// nodes that place a particle system kept for particleSystemsChanged)
	m_ParticleNodes.clear();
	for (size_t i = 0; i < nodes.size() && i < result.SceneNodes.size() && i < result.NodeProps.size(); ++i)
	{
		SSceneNode &s = result.SceneNodes[i];
		const SSceneNode described = s.Kind == SceneNodeParticles ? s : SSceneNode();
		describeKeptData(s, nodes[i].ObjectKind, nodes[i].ParticleFile, &result.NodeProps[i]);
		keepParticleNode(described, s, nodes[i].ObjectKind, nodes[i].ParticleFile);
	}
}

void CAssimpBackend::keepParticleNode(const SSceneNode &described, const SSceneNode &s, const std::string &objectKind, const std::string &particleFile)
{
	m_ParticleNodes.erase(s.Id);
	if (s.Kind != SceneNodeParticles || particleFile.empty() || !(s.Helpers & SceneHelperParticles))
		return;
	SParticleNode &node = m_ParticleNodes[s.Id];
	node.Described = described;
	node.ObjectKind = objectKind;
	node.File = particleFile;
}

const SParticleFileLookup &CAssimpBackend::particleLookup(const std::string &authored) const
{
	// the same string, the same file: what the load found stays for the rebuilds of the model
	std::map<std::string, SParticleFileLookup>::const_iterator found = m_ParticleLookups.find(authored);
	if (found != m_ParticleLookups.end())
		return found->second;
	// the particle folders of the build workspace, as the load of the .max file takes them (a load without a session has no
	// workspace, so no particle folders)
	if (!m_ParticleFolders)
		m_ParticleFolders.reset(new CParticleFiles(m_Context.ParticleFolders ? *m_Context.ParticleFolders : particleFoldersOf(QString(), SWorkspace(), m_Context.Graphics)));
	return m_ParticleLookups[authored] = lookUpParticleFile(*m_ParticleFolders, authored);
}

SDocParticleSystem CAssimpBackend::particleSystemNow(const std::string &authored) const
{
	// as the document holds it since it told it (particleSystemsChanged), else as the load found its file
	std::map<std::string, SDocParticleSystem>::const_iterator known = m_ParticleSystemsNow.find(authored);
	if (known != m_ParticleSystemsNow.end())
		return known->second;
	SDocParticleSystem system;
	system.Authored = authored;
	system.Found = particleLookup(authored);
	return system;
}

std::vector<SProblem> CAssimpBackend::particleMessages() const
{
	// the messages the load of the .max file says of its nodes, by the same decision; the remedy that changes the file of the
	// node says where that is chosen
	std::vector<SProblem> messages;
	for (const std::pair<const TSceneNodeId, SParticleNode> &node : m_ParticleNodes)
	{
		const SDocParticleSystem system = particleSystemNow(node.second.File);
		const SParticleSystemState state = particleSystemState(system);
		const QString &name = node.second.Described.Name;
		const QString file = fromUtf8(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)));
		if (system.Found.File.isEmpty() && !system.Found.Uncopied.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system '%2' is %3.").arg(name, fromUtf8(system.Authored), state.Problem),
			    QString("Put %1 into one of the particle folders, or list its folder '%2' in PsSourceDirectories of a project's directories.py in the "
			            "build workspace.")
			        .arg(file, pathInText(QFileInfo(system.Found.Uncopied.first()).absolutePath()))));
		else if (system.Found.File.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system '%2' is %3.").arg(name, fromUtf8(system.Authored), state.Problem),
			    QString("Put %1 into one of those folders, or give the node a .ps file of this project in its .max file and save that as glTF "
			            "again.")
			        .arg(file)));
		else if (!state.Problem.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system is '%2', %3.").arg(name, pathInText(system.Found.File), state.Problem),
			    QFileInfo(system.Found.File).isFile()
			        ? QString("Save it again from the particle editor (Object Viewer).")
			        : QString("Put the file back, or give the node another .ps file in its .max file and save that as glTF again.")));
		if (!system.Found.Others.isEmpty())
		{
			QStringList others;
			for (const QString &other : system.Found.Others)
				others << QString("'%1'").arg(pathInText(other));
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': several files of the particle folders are named %2: '%3' and %4. %5 The view shows '%3', of the folder listed "
			            "first.")
			        .arg(name, file, pathInText(system.Found.File), others.join(", "), particleCopiesText(*m_ParticleFolders, system.Found)),
			    QString("Keep one file named %1 in the particle folders.").arg(file)));
		}
	}
	return messages;
}

bool CAssimpBackend::particleSystemsChanged(const CDocument &document, const std::vector<SDocParticleSystem> &systems, SRebuildResult &result)
{
	if (!m_NelSource || m_ParticleNodes.empty())
		return false;
	// the systems as the document holds them now: what the export makes of their nodes follows, as at a rebuild of the nodes
	// (the markers and the Export lines of the nodes that place one, of which those that changed are given)
	m_ParticleSystemsNow.clear();
	for (const SDocParticleSystem &system : systems)
		m_ParticleSystemsNow[system.Authored] = system;
	for (const std::pair<const TSceneNodeId, SParticleNode> &node : m_ParticleNodes)
	{
		SSceneNode now = node.second.Described;
		describeKeptData(now, node.second.ObjectKind, node.second.File, document.nodeProps(node.first));
		const SSceneNode *had = document.sceneNode(node.first);
		if (!had || (had->ExportText == now.ExportText && had->Helpers == now.Helpers && had->HelperProblems == now.HelperProblems))
			continue;
		result.SceneNodes.push_back(now);
		result.HelpersChanged = result.HelpersChanged || had->Helpers != now.Helpers || had->HelperProblems != now.HelperProblems;
	}
	// and what the load says of them
	const std::vector<SProblem> said = particleMessages();
	if (said != m_ParticleMessages)
	{
		result.MessagesChanged = true;
		result.MessagesReplaced = m_ParticleMessages;
		result.Messages = said;
		m_ParticleMessages = said;
	}
	return !result.SceneNodes.empty() || result.MessagesChanged;
}

void CAssimpBackend::describeKeptData(SSceneNode &s, const std::string &objectKind, const std::string &particleFile, const CNodePropValues *rows) const
{
	if (!m_NelSource || !rows)
		return;
	if (s.ExportText != QString("not exported"))
	{
		// a node the file carries (a shape, a collision mesh, a level of a multi-LOD shape) in an instance group: said after what
		// it is, as of the node of the .max file (the note of the row says what the instance groups the file holds make of a
		// change of it)
		const std::string group = rows->value(InstanceGroup).asString();
		if (!group.empty() && !(s.Export & ExportInstanceGroup))
		{
			s.Export |= ExportInstanceGroup;
			s.InstanceGroup = fromUtf8(group);
			s.ExportText += QString(", in the instance group '%1'").arg(s.InstanceGroup);
			s.PropKinds = nodePropKinds(s.Kind, s.Export);
		}
		return;
	}
	// The rows that make the node what it is to the export, read as the .max backend reads them on the node of the .max
	// file, and for each the outputs of the conversion a change of it leaves out, of those the file holds (the table of
	// the notes of the rows)
	const auto changedBy = [this](TNodeProp prop) { return (uint)prop < m_KeptOutputsChangedBy.size() ? m_KeptOutputsChangedBy[prop] : 0u; };
	QStringList what;
	uint32 kept = 0;
	if (s.Kind == SceneNodeLight)
	{
		if (rows->value(LightmapLight).asBool())
		{
			s.Export |= ExportLightmapLight;
			what << QString("a lightmap light of group %1").arg(rows->value(LightGroup).asInt());
			kept |= changedBy(LightmapLight);
		}
		if (rows->value(RealtimeLight).asBool())
		{
			s.Export |= ExportRealtimeLight;
			what << "a realtime light";
			kept |= changedBy(RealtimeLight);
		}
		if (rows->value(SunLight).asBool())
		{
			s.Export |= ExportSun;
			what << "the sun";
			kept |= changedBy(SunLight);
		}
	}
	else if (objectKind == "pacs_box" || objectKind == "pacs_cylinder")
	{
		s.Export |= ExportPacs;
		what << "a PACS primitive";
		// (no row makes a node a PACS primitive: the primitives are the block of the export the file holds)
		kept |= m_KeptOutputs & (uint32)KeptPacsPrimitives;
		// the view draws no primitive of such a file: the node says why, as a primitive the view does not draw says it
		s.HelperProblem = pacsPrimitivesNotShown();
	}
	else if (s.Kind == SceneNodeParticles)
	{
		s.Export |= ExportParticles;
		if (m_ConverterLayout < NLGLTF::NodeStateLayout)
		{
			// (a file of before does not say which file a particle system names)
			what << QString("a particle system (this glTF has the layout %1 of the NeL data, which does not say the file it names: convert the .max "
			                "file again for the view to show it)")
			            .arg(m_ConverterLayout);
		}
		else if (particleFile.empty())
		{
			what << "a particle system that names no .ps file (the instance group export names its instance after the node)";
			s.Helpers |= SceneHelperParticles;
			s.HelperProblems |= SceneHelperParticles;
		}
		else
		{
			// what an instance group writes of it, the shape the game finds by its name (the file without its folders,
			// MAXSCENE::instanceShapeName), and the file the view shows, as the state of the system decides, as of the .max file
			const SDocParticleSystem system = particleSystemNow(particleFile);
			const SParticleFileLookup &found = system.Found;
			const SParticleSystemState state = particleSystemState(system);
			QString words = QString("a particle system of '%1', which an instance group places as an instance of the shape '%2'")
			                    .arg(fromUtf8(particleFile), fromUtf8(NLMISC::CFile::getFilename(particleFile)));
			if (found.File.isEmpty())
				words += QString(": that file is %1").arg(state.Problem);
			else if (!state.Problem.isEmpty())
				words += QString(": that file is '%1', %2").arg(pathInText(found.File), state.Problem);
			else
				words += QString(": the view shows '%1'%2")
				             .arg(pathInText(found.File),
				                 found.Others.isEmpty() ? QString() : QString(" (the first of %1 files of that name in the particle folders)").arg(found.Others.size() + 1));
			what << words;
			s.Helpers |= SceneHelperParticles;
			if (!state.Drawn)
				s.HelperProblems |= SceneHelperParticles;
		}
	}
	const std::string group = rows->value(InstanceGroup).asString();
	if (!group.empty())
	{
		s.Export |= ExportInstanceGroup;
		s.InstanceGroup = fromUtf8(group);
		what << QString("in the instance group '%1'").arg(s.InstanceGroup);
		kept |= changedBy(InstanceGroup);
	}
	if (what.isEmpty())
		return;
	s.PropKinds = nodePropKinds(s.Kind, s.Export);
	s.ExportText = what.join(", ");
	std::vector<std::string> words;
	nelGltfKeptOutputWords(kept, words);
	if (words.empty())
		return;
	QStringList outputs;
	for (const std::string &word : words)
		outputs << fromUtf8(word);
	// whether a row the export reads on the node goes into one of them: the export leaves that output out then
	uint32 changeable = 0;
	for (uint p = 0; p < (uint)NodePropCount; ++p)
		if (nodePropApplies(s, (TNodeProp)p))
			changeable |= changedBy((TNodeProp)p);
	s.ExportText += QString("; the node does not carry it in this file: the export writes it with what the file holds as built from the .max file (%1)")
	                    .arg(wordList(outputs));
	if (kept & changeable)
		s.ExportText += QString(", and no longer writes that once a property of the node that went into it is changed (the note of a property says "
		                        "which)");
}

bool CAssimpBackend::nodeWriteTarget(const CDocument &document, TSceneNodeId node, bool &inFile, QString *reason, bool atSave) const
{
	QString why;
	inFile = false;
	if (node == NoSceneNode || node > m_NodeStores.size())
	{
		why = QString("There is no node %1 in the scene.").arg(node);
	}
	else
	{
		const SNodeStore &store = m_NodeStores[node - 1];
		const QString name = fromUtf8(store.Name);
		if (store.InFile && store.InSidecar)
		{
			why = QString("The model file and the sidecar '%1' both hold NeL properties of '%2', and the export takes some from each: the editor does "
			              "not edit them while both are there. Keep them in one of the two files.")
			          .arg(fileNameOf(m_SidecarPath), name);
		}
		else
		{
			// where the NeL data of the node is; a node without any: where the NeL data of the model is kept
			inFile = m_NelSource || (!store.InSidecar && (store.InFile || m_Storage == StorageModelFile));
			if (inFile)
			{
				if (!m_FileUnwritable.empty())
					why = QString("The editor cannot write into '%1' (%2).").arg(fileNameOf(m_Path), fromUtf8(m_FileUnwritable));
				else if (store.FileNode < 0)
					why = QString("The editor cannot match '%1' to a node of the model file, so it cannot keep its NeL properties there. Keep the NeL "
					              "data of the model in its sidecar (the NeL data selector of the Material page).")
					          .arg(name);
				else if (!store.FileProblem.empty())
					why = QString("'%1' cannot hold NeL properties in the model file: %2.").arg(name, fromUtf8(store.FileProblem));
			}
			else
			{
				const std::string lower = NLMISC::toLowerAscii(store.Name);
				std::map<std::string, std::string>::const_iterator other = m_SidecarNodeNames.find(lower);
				// another node whose name differs only by letter case, of which the sidecar has an entry once the document is
				// saved: one it has and keeps, or one that the properties the document gives the node make
				const SNodeStore *twin = nullptr;
				// (the entry of the other name is one the save drops)
				bool entryDropped = false;
				for (size_t i = 0; i < m_NodeStores.size() && !twin && !store.Name.empty(); ++i)
				{
					const SNodeStore &of = m_NodeStores[i];
					if (of.Name == store.Name || NLMISC::toLowerAscii(of.Name) != lower)
						continue;
					const bool hasEntry = other != m_SidecarNodeNames.end() && other->second == of.Name;
					const CNodePropValues *now = document.nodeProps((TSceneNodeId)i + 1);
					const bool changed = now && i < m_SavedNodeProps.size() && *now != m_SavedNodeProps[i];
					const bool toSidecar = hasEntry || (!of.InFile && m_Storage != StorageModelFile);
					// (a node the save writes: what the save leaves of its entry, which it drops when the node stores nothing any
					// more and the entry holds nothing else)
					if (changed && toSidecar ? sidecarEntryAfterSave(document, (TSceneNodeId)i + 1) : hasEntry)
						twin = &of;
					else if (hasEntry)
						entryDropped = true;
				}
				// (asked for an edit, the node gets an entry; at a save it may be the one whose entry the save drops, and
				// then it shares the sidecar with no one)
				if (twin && atSave && !sidecarEntryAfterSave(document, node))
					twin = nullptr;
				if (store.Name.empty())
					why = "The node has no name: the sidecar binds the NeL properties of a node by its name. Name the node in the source file.";
				else if (store.NameCount > 1)
					why = QString("%1 nodes of the model are named '%2': the sidecar binds the NeL properties of a node by its name, and would give "
					              "them to each of these nodes. Give the nodes different names in the source file.")
					          .arg(store.NameCount)
					          .arg(name);
				else if (twin)
					why = QString("The names of the nodes '%1' and '%2' differ only by letter case, and the sidecar '%3' would hold an entry for each: the "
					              "export refuses two such entries as ambiguous. Give one of the two nodes another name in the source file.")
					          .arg(name, fromUtf8(twin->Name), fileNameOf(m_SidecarPath));
				else if (other != m_SidecarNodeNames.end() && other->second != store.Name && !entryDropped)
					why = QString("The sidecar '%1' has an entry for a node '%2', a name that differs from '%3' only by letter case: the export refuses "
					              "two such entries as ambiguous. Rename or remove that entry in the sidecar.")
					          .arg(fileNameOf(m_SidecarPath), fromUtf8(other->second), name);
			}
		}
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CAssimpBackend::canEditNodeProp(const CDocument &document, TSceneNodeId node, TNodeProp prop, const CPropValue *value, QString *reason) const
{
	(void)value;
	QString why;
	bool inFile = false;
	if (!m_NodePropsUnavailable.isEmpty())
		why = m_NodePropsUnavailable;
	else if (!nodeWriteTarget(document, node, inFile, &why))
		;
	else if (m_NelSource && !nodePropDesc(prop).MaxSubId)
		why = QString("A glTF saved from a .max file is exported as that file is, and a .max file does not store '%1': the export finds the skeleton "
		              "by the name of its root, Bip01, and takes the scale rule of a bone from its transform.")
		          .arg(nodePropLabel(prop));
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CAssimpBackend::canRenameNode(const CDocument &document, TSceneNodeId node, const QString *name, QString *reason) const
{
	(void)document;
	(void)node;
	(void)name;
	if (reason)
		*reason = m_NelSource ? QString("A glTF saved from a .max file knows its nodes by their names: their NeL data, and what the file holds of the export "
		                                "of the .max file (instance groups, collision, animations), are bound to them so. Rename the node in the .max file "
		                                "and save that as glTF again.")
		                      : QString("A model file binds its nodes to their NeL data, in the sidecar or in the file, by their names, so the editor does not "
		                                "rename them: rename the node in the tool the model is made with, and export the model again.");
	return false;
}

bool CAssimpBackend::nodePropEdit(const CDocument &document, TSceneNodeId node, TNodeProp prop, const CPropValue *value,
    std::vector<std::pair<TNodeProp, SNodePropState>> &after, uint *replaced, QString *reason) const
{
	after.clear();
	if (replaced)
		*replaced = 0;
	if (!canEditNodeProp(document, node, prop, value, reason))
		return false;
	after.push_back(std::make_pair(prop, value ? SNodePropState(*value) : SNodePropState()));
	return true;
}

QString CAssimpBackend::nodePropNote(const CDocument &document, TSceneNodeId node, TNodeProp prop) const
{
	if (node == NoSceneNode || node > m_NodeStores.size() || !m_NodePropsUnavailable.isEmpty())
		return QString();
	const SNodeStore &store = m_NodeStores[node - 1];
	if (m_NelSource)
	{
		// What the export of the file builds from the node, and what it holds as the export of the .max file wrote it: the
		// shape of the node, unless its own switches keep it out (the export skips it then and refuses nothing of it), the
		// multi-LOD shapes it is a level of, and the outputs a change of the row leaves out (nelGltfKeptOutputsChangedBy)
		const auto givesShape = [&document](TSceneNodeId id) {
			const CNodePropValues *rows = document.nodeProps(id);
			return rows && nodeShapeSwitch(*rows) == NodeGivesShape;
		};
		QStringList shapes;
		if (store.ShapeData && nodePropReadByShapeProcess(prop) && !(store.WholeShape ? nodePropSelectsShape(prop) : nodePropBuiltFromGltf(prop))
		    && givesShape(node))
			shapes << "the shape of this node";
		for (TSceneNodeId master : store.LodMasters)
		{
			const SSceneNode *of = document.sceneNode(master);
			if (of && nodePropReadByShapeProcess(prop) && !nodePropBuiltFromGltf(prop) && givesShape(master))
				shapes << QString("the multi-LOD shape of '%1'").arg(of->Name);
		}
		QStringList left = shapes;
		std::vector<std::string> words;
		nelGltfKeptOutputWords((uint)prop < m_KeptOutputsChangedBy.size() ? m_KeptOutputsChangedBy[prop] : 0, words);
		for (const std::string &word : words)
			left << fromUtf8(word);
		if (left.isEmpty())
			return QString();
		return QString("This glTF holds %1 as built from the .max file it was saved from. The export does not build %2 from the nodes yet: once this "
		               "property is no longer what it was when the file was saved from the .max file, the export reports an error and does not write "
		               "%2. To change it for those too, set it in the .max file and save that as glTF again.")
		    .arg(wordList(left), left.size() == 1 && !left[0].endsWith('s') ? QString("it") : QString("them"));
	}
	if (prop == Collision || prop == CollisionExterior)
		return "The export of a model file leaves a collision mesh out of the shapes, and writes no collision mesh of it: collision meshes are built "
		       "from a .max file or a glTF saved from one.";
	if (prop == AccelType)
		return "The export of a model file leaves a portal or a cluster out of the shapes, and writes none of it into an instance group: instance "
		       "groups are built from a .max file or a glTF saved from one.";
	if (prop == InstanceName)
		return "In the export of a model file a node with an instance name gives no shape of its own, and that export writes no instance group to "
		       "place it in: nothing it writes shows the node. Instance groups are built from a .max file or a glTF saved from one.";
	if (prop == BoneUnheritScale || prop == BoneLodDistance)
	{
		// read on the bones of the skeleton alone: its root, the node flagged Skeleton root, else the first node named Bip01,
		// and the nodes under it (the import's skeleton, mesh_utils/assimp_skel.cpp). Said where that root is a node of the
		// tree: the root of the scene of the import, which the tree does not show without meshes of its own (the one node at
		// the top of a glTF), may be the root of the skeleton by its name
		const std::vector<TSceneNodeId> ids = document.sceneNodeIds();
		TSceneNodeId root = NoSceneNode;
		for (size_t i = 0; i < ids.size() && root == NoSceneNode; ++i)
			if (document.nodeProps(ids[i]) && document.nodeProps(ids[i])->value(SkeletonRoot).asBool())
				root = ids[i];
		for (size_t i = 0; i < ids.size() && root == NoSceneNode; ++i)
			if (NLMISC::toLowerAscii(toUtf8(document.sceneNode(ids[i])->Name)) == "bip01")
				root = ids[i];
		if (root == NoSceneNode)
			return QString();
		for (TSceneNodeId at = node; at != NoSceneNode;)
		{
			if (at == root)
				return QString();
			const SSceneNode *s = document.sceneNode(at);
			at = s ? s->Parent : NoSceneNode;
		}
		return QString("The export of a model file reads this property on the nodes of its skeleton alone: '%1' and the nodes under it. '%2' is not "
		               "one of them, so the property changes nothing in its export.")
		    .arg(document.sceneNode(root)->Name, document.sceneNode(node) ? document.sceneNode(node)->Name : QString::number(node));
	}
	if (!importReadsNodeProp(prop))
		return "The export of a model file builds shapes and a skeleton, and reads this property for neither: it is kept in the file and changes "
		       "nothing there. The export reads it in a .max file and in a glTF saved from one.";
	return QString();
}

bool CAssimpBackend::changedNodeProps(const CDocument &document, bool forCopy, std::vector<TSceneNodeId> &toFile, std::vector<TSceneNodeId> &toSidecar,
    QString &error) const
{
	toFile.clear();
	toSidecar.clear();
	for (size_t i = 0; i < m_NodeStores.size() && i < m_SavedNodeProps.size(); ++i)
	{
		const TSceneNodeId id = (TSceneNodeId)i + 1;
		const CNodePropValues *now = document.nodeProps(id);
		if (!now || *now == m_SavedNodeProps[i])
			continue;
		const SSceneNode *s = document.sceneNode(id);
		const QString name = s ? s->Name : QString::number(id);
		const SNodeStore &store = m_NodeStores[i];
		bool inFile = true;
		QString why;
		if (forCopy)
		{
			// (the model with its data inside: every node keeps its properties in the copy)
			if (!m_FileUnwritable.empty() || store.FileNode < 0 || !store.FileProblem.empty())
			{
				const QString cannot = store.FileNode < 0
				    ? QString("match the node to a node of the model file")
				    : QString("write into the node in the file (%1)").arg(fromUtf8(m_FileUnwritable.empty() ? store.FileProblem : m_FileUnwritable));
				error = QString("The NeL properties of '%1' cannot be written into the copy: the editor cannot %2. Save the model with its sidecar instead.")
				            .arg(name, cannot);
				return false;
			}
		}
		else if (!nodeWriteTarget(document, id, inFile, &why, true))
		{
			error = QString("The NeL properties of '%1' cannot be saved: %2").arg(name, why);
			return false;
		}
		(inFile ? toFile : toSidecar).push_back(id);
	}
	return true;
}

bool CAssimpBackend::patchNodeProps(const CDocument &document, const std::vector<TSceneNodeId> &nodes, NLGLTF::CGltfExtrasPatch &patch, TMovedKeys &moved,
    QString &error) const
{
	std::string json, err;
	NLGLTF::CJsonValue root;
	if (!NLGLTF::gltfJsonText(m_ModelBytes, json, err) || !root.parse(json, &err) || !root.isObject())
	{
		error = QString("The NeL properties of the nodes cannot be written into '%1': the file does not read (%2).").arg(fromUtf8(m_Path), fromUtf8(err));
		return false;
	}
	const NLGLTF::CJsonValue *fileNodes = root.get("nodes");
	const std::vector<std::string> older = olderKeys();
	for (TSceneNodeId id : nodes)
	{
		const SNodeStore &store = m_NodeStores[id - 1];
		const CNodePropValues *now = document.nodeProps(id);
		const NLGLTF::CJsonValue *extras = fileNodes && fileNodes->isArray() && store.FileNode >= 0 ? extrasOf(fileNodes->at((size_t)store.FileNode)) : nullptr;
		// the properties the node stores, then what else the member held as it is written (a number of it would be at the
		// precision of a float written again as a value); an older key that is a row goes: the row is in the member now,
		// or was taken out
		NLGLTF::CJsonValue holder(NLGLTF::CJsonValue::Object);
		NLGLTF::writeNodeProps(*now, holder, NLGLTF::NodePropsMember);
		std::vector<std::string> kept;
		NLGLTF::keptNodePropsMembers(*now, extras, kept);
		const NLGLTF::CJsonValue *props = holder.get(NLGLTF::NodePropsMember);
		if (!props && !kept.empty())
			props = holder.setObject(NLGLTF::NodePropsMember);
		std::vector<std::pair<std::string, const NLGLTF::CJsonValue *>> members;
		members.push_back(std::make_pair(std::string(NLGLTF::NodePropsMember), props));
		std::vector<std::string> movedKeys;
		for (const std::string &key : older)
		{
			if (m_NelSource || !extras || !extras->get(key.c_str()))
				continue;
			members.push_back(std::make_pair(key, (const NLGLTF::CJsonValue *)nullptr));
			if (now->state(rowOfOlderKey(key)).Stored)
				movedKeys.push_back(key);
		}
		if (!movedKeys.empty())
			moved.push_back(std::make_pair(id, movedKeys));
		if (store.FileNode < 0 || !patch.setNodeExtrasMembers((uint)store.FileNode, members, NLGLTF::NodePropsMember, kept, err))
		{
			const SSceneNode *s = document.sceneNode(id);
			error = QString("The NeL properties of '%1' cannot be written into '%2': %3.")
			            .arg(s ? s->Name : QString::number(id), fromUtf8(m_Path), store.FileNode < 0 ? QString("the node is not matched to the file") : fromUtf8(err));
			return false;
		}
	}
	return true;
}

bool CAssimpBackend::sidecarEntryAfterSave(const CDocument &document, TSceneNodeId node) const
{
	const std::string &name = m_NodeStores[node - 1].Name;
	std::string root = m_Sidecar.RootJson;
	TMovedKeys moved;
	QString error;
	NLGLTF::CJsonValue json;
	// (a sidecar the writer cannot take: the save says so; the entry counts as kept)
	if (!sidecarRootWithNodes(document, std::vector<TSceneNodeId>(1, node), root, moved, error) || !json.parse(root) || !json.isObject())
		return true;
	const NLGLTF::CJsonValue *nodes = json.get("nodes");
	for (size_t i = 0; nodes && nodes->isArray() && i < nodes->size(); ++i)
	{
		if (nodes->at(i)->isObject() && nodes->at(i)->getString("name", std::string()) == name)
			return true;
	}
	return false;
}

bool CAssimpBackend::canEditNodePropsTogether(const CDocument &document, const std::vector<TSceneNodeId> &nodes, QString *reason) const
{
	// two nodes of one edit whose properties go to the sidecar and whose names differ only by letter case: each is
	// taken alone while the other has no entry, and the edit gives both one
	std::map<std::string, TSceneNodeId> byLowerName;
	for (TSceneNodeId node : nodes)
	{
		if (node == NoSceneNode || node > m_NodeStores.size())
			continue;
		bool inFile = false;
		if (!nodeWriteTarget(document, node, inFile, nullptr) || inFile)
			continue;
		const SNodeStore &store = m_NodeStores[node - 1];
		const std::string lower = NLMISC::toLowerAscii(store.Name);
		const std::map<std::string, TSceneNodeId>::const_iterator other = byLowerName.find(lower);
		if (other == byLowerName.end())
		{
			byLowerName[lower] = node;
			continue;
		}
		if (m_NodeStores[other->second - 1].Name == store.Name)
			continue;
		if (reason)
			*reason = QString("The names of the nodes '%1' and '%2' differ only by letter case, and the sidecar '%3' would hold an entry for each: the "
			                  "export refuses two such entries as ambiguous. Give one of the two nodes another name in the source file, or set the "
			                  "property on one of them alone.")
			              .arg(fromUtf8(m_NodeStores[other->second - 1].Name), fromUtf8(store.Name), fileNameOf(m_SidecarPath));
		return false;
	}
	return true;
}

bool CAssimpBackend::sidecarRootWithNodes(const CDocument &document, const std::vector<TSceneNodeId> &nodes, std::string &root, TMovedKeys &moved,
    QString &error) const
{
	NLGLTF::CJsonValue before;
	if (!m_Sidecar.RootJson.empty() && (!before.parse(m_Sidecar.RootJson) || !before.isObject()))
	{
		error = QString("The sidecar '%1' cannot be read again: nothing was saved.").arg(fromUtf8(m_SidecarPath));
		return false;
	}
	// the nodes to write, by the name the sidecar binds them by
	std::map<std::string, TSceneNodeId> byName;
	for (TSceneNodeId id : nodes)
		byName[m_NodeStores[id - 1].Name] = id;
	const std::vector<std::string> older = olderKeys();
	// The entry of a node with its properties: its extras without the member of the properties and the older keys
	// that are rows (each row is in the member now, or was taken out), then the member; the other members of the
	// entry and of its extras stay. False when the entry holds nothing but its name afterwards.
	const auto writeEntry = [&](const NLGLTF::CJsonValue *entry, const std::string &name, TSceneNodeId id, NLGLTF::CJsonValue &out) {
		const NLGLTF::CJsonValue *extras = extrasOf(entry);
		NLGLTF::CJsonValue newExtras(NLGLTF::CJsonValue::Object);
		std::vector<std::string> movedKeys;
		for (size_t m = 0; extras && m < extras->members().size(); ++m)
		{
			const std::string &key = extras->members()[m].first;
			const bool olderKey = std::find(older.begin(), older.end(), key) != older.end();
			if (key != NLGLTF::NodePropsMember && !olderKey)
				copyInto(newExtras, key, *extras->members()[m].second);
			else if (olderKey && document.nodeProps(id)->state(rowOfOlderKey(key)).Stored)
				movedKeys.push_back(key);
		}
		if (!movedKeys.empty())
			moved.push_back(std::make_pair(id, movedKeys));
		NLGLTF::writeEditedNodeProps(*document.nodeProps(id), extras, newExtras);
		bool wroteExtras = false, other = false;
		for (size_t m = 0; entry && m < entry->members().size(); ++m)
		{
			const std::string &key = entry->members()[m].first;
			if (key == "extras")
			{
				if (!newExtras.members().empty())
					copyInto(out, "extras", newExtras);
				wroteExtras = true;
			}
			else
			{
				copyInto(out, key, *entry->members()[m].second);
				other = other || key != "name";
			}
		}
		if (!entry)
			out.setString("name", name);
		if (!wroteExtras && !newExtras.members().empty())
			copyInto(out, "extras", newExtras);
		return other || !newExtras.members().empty();
	};
	NLGLTF::CJsonValue newNodes(NLGLTF::CJsonValue::Array);
	const NLGLTF::CJsonValue *had = before.isObject() ? before.get("nodes") : nullptr;
	std::set<std::string> written;
	for (size_t i = 0; had && had->isArray() && i < had->size(); ++i)
	{
		const NLGLTF::CJsonValue *entry = had->at(i);
		const std::string name = entry->isObject() ? entry->getString("name", std::string()) : std::string();
		std::map<std::string, TSceneNodeId>::const_iterator it = name.empty() ? byName.end() : byName.find(name);
		std::string text;
		if (it == byName.end() || written.count(name))
		{
			entry->write(text);
			newNodes.push()->parse(text);
			continue;
		}
		written.insert(name);
		NLGLTF::CJsonValue out(NLGLTF::CJsonValue::Object);
		if (!writeEntry(entry, name, it->second, out))
			continue;
		out.write(text);
		newNodes.push()->parse(text);
	}
	for (std::map<std::string, TSceneNodeId>::const_iterator it = byName.begin(); it != byName.end(); ++it)
	{
		if (written.count(it->first))
			continue;
		NLGLTF::CJsonValue out(NLGLTF::CJsonValue::Object);
		if (!writeEntry(nullptr, it->first, it->second, out))
			continue;
		std::string text;
		out.write(text);
		newNodes.push()->parse(text);
	}
	// the root with these nodes in the place of the ones it had (after its other members when it had none); a
	// sidecar that is left without an entry has no "nodes"
	NLGLTF::CJsonValue out(NLGLTF::CJsonValue::Object);
	bool placed = false;
	for (size_t m = 0; before.isObject() && m < before.members().size(); ++m)
	{
		const std::string &key = before.members()[m].first;
		if (key != "nodes")
		{
			copyInto(out, key, *before.members()[m].second);
			continue;
		}
		placed = true;
		if (newNodes.size())
			copyInto(out, "nodes", newNodes);
	}
	if (!placed && newNodes.size())
		copyInto(out, "nodes", newNodes);
	root.clear();
	out.write(root);
	return true;
}

bool CAssimpBackend::nodePropsReadBack(const CDocument &document, const std::string &fileBytes, const std::string &sidecarText,
    const std::set<TSceneNodeId> &notYet, QString &mismatch) const
{
	NLGLTF::CJsonValue fileRoot, sidecarRoot;
	bool haveFile = false, haveSidecar = false;
	std::string err;
	if (m_Gltf)
	{
		std::string json;
		haveFile = NLGLTF::gltfJsonText(fileBytes, json, err) && fileRoot.parse(json, &err) && fileRoot.isObject();
		if (!haveFile)
		{
			mismatch = QString("the written model file does not read back (%1)").arg(fromUtf8(err));
			return false;
		}
	}
	// (the sidecar of a model whose sidecar neither the document nor its export reads, a glTF saved from a .max file, is
	// none of the files of the save)
	if (!sidecarText.empty() && m_UseModelSidecar)
	{
		haveSidecar = sidecarRoot.parse(sidecarText, &err) && sidecarRoot.isObject();
		// the node part as the reader of the export takes it
		NLPIPELINE::CToolLogger quiet;
		TNodePropertiesMap read;
		std::vector<std::string> told;
		if (!haveSidecar || !readNodeSidecar(sidecarRoot, m_SidecarPath, read, quiet, m_Path, &told))
		{
			mismatch = QString("the export refuses the nodes of the written sidecar (%1)").arg(fromUtf8(!haveSidecar ? err : (told.empty() ? std::string("no reason given") : told.back())));
			return false;
		}
	}
	std::vector<CNodePropValues> rows;
	readNodeRows(haveFile ? &fileRoot : nullptr, haveSidecar ? &sidecarRoot : nullptr, rows, nullptr);
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const TSceneNodeId id = (TSceneNodeId)i + 1;
		const CNodePropValues *now = document.nodeProps(id);
		const CNodePropValues &want = notYet.count(id) || !now ? m_SavedNodeProps[i] : *now;
		if (rows[i] == want)
			continue;
		const SSceneNode *s = document.sceneNode(id);
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const SNodePropState read = rows[i].state((TNodeProp)p);
			const SNodePropState expected = want.state((TNodeProp)p);
			if (read == expected)
				continue;
			mismatch = QString("the node '%1' reads back with '%2' %3, and the document has it %4")
			               .arg(s ? s->Name : QString::number(id), nodePropLabel((TNodeProp)p),
			                   read.Stored ? nodePropValueText((TNodeProp)p, read.Value) : QString("not stored"),
			                   expected.Stored ? nodePropValueText((TNodeProp)p, expected.Value) : QString("not stored"));
			return false;
		}
	}
	// one root of the skeleton from the two files together, which the import of a model that is no glTF saved from a .max
	// file takes from either and refuses twice (the edit refuses a second one: this is what holds it at the save too)
	std::vector<TSceneNodeId> roots;
	for (size_t i = 0; i < rows.size() && !m_NelSource; ++i)
		if (rows[i].value(SkeletonRoot).asBool())
			roots.push_back((TSceneNodeId)i + 1);
	if (roots.size() > 1)
	{
		const SSceneNode *a = document.sceneNode(roots[0]);
		const SSceneNode *b = document.sceneNode(roots[1]);
		mismatch = QString("the files would make both '%1' and '%2' the root of the skeleton, which the export refuses")
		               .arg(a ? a->Name : QString::number(roots[0]), b ? b->Name : QString::number(roots[1]));
		return false;
	}
	return true;
}

QString CAssimpBackend::movedKeysNote(const CDocument &document, const QString &fileName, const TMovedKeys &moved) const
{
	QStringList nodes, missed;
	std::set<TNodeProp> rows;
	for (const std::pair<TSceneNodeId, std::vector<std::string>> &of : moved)
	{
		const SSceneNode *s = document.sceneNode(of.first);
		QStringList keys;
		for (const std::string &key : of.second)
		{
			keys << fromUtf8(key);
			rows.insert(rowOfOlderKey(key));
		}
		nodes << QString("'%1' (%2)").arg(s ? s->Name : QString::number(of.first), keys.join(", "));
	}
	// (an earlier mesh_export read the switches that keep a node out of the shapes from nel_props already)
	for (TNodeProp row : rows)
		if (row != NodePropCount && row != DontExport)
			missed << nodePropLabel(row);
	QString note = QString("In '%1' the NeL properties of %2 that were stored under their older keys are written into nel_props, and the older keys "
	                       "are taken out.")
	                   .arg(fileName, wordList(nodes));
	if (!missed.isEmpty())
		note += QString(" A mesh_export of an earlier version of the tools reads %1 from the older key alone, so it does not find %2 in this file: "
		                "export the model with this version of the tools.")
		            .arg(wordList(missed), missed.size() == 1 ? QString("it") : QString("them"));
	return note;
}

bool CAssimpBackend::sidecarValuesKept(const std::string &before, const std::string &after, const std::vector<TSceneNodeId> &written,
    const std::set<std::string> &regenerated, QString &problem) const
{
	NLGLTF::CJsonValue was, now;
	std::string err;
	if (before.empty())
		return true;
	if (!was.parse(before, &err) || !was.isObject() || !now.parse(after, &err) || !now.isObject())
	{
		problem = QString("the sidecar '%1' as it is on disk, or the text the save writes into it, does not read as a JSON object (%2): open the model "
		                  "again")
		              .arg(fileNameOf(m_SidecarPath), fromUtf8(err.empty() ? std::string("no object") : err));
		return false;
	}
	std::set<std::string> writtenNames;
	for (TSceneNodeId id : written)
		writtenNames.insert(m_NodeStores[id - 1].Name);
	std::string path, from, to, node, material;
	bool changed = false;
	// every member of the root; of the entries of the materials what the writer keeps of them, by their names; the entries
	// of the nodes by their names (those without one in their order, as the save keeps them)
	for (size_t m = 0; m < was.members().size() && !changed; ++m)
	{
		const std::string &key = was.members()[m].first;
		const NLGLTF::CJsonValue &value = *was.members()[m].second;
		const NLGLTF::CJsonValue *in = now.get(key.c_str());
		if (!in)
			continue;
		if (key == "materials" && value.isArray() && in->isArray())
		{
			// (the name of a material is the name of one entry: the writer refuses a repeated one)
			std::map<std::string, const NLGLTF::CJsonValue *> byName;
			for (size_t i = 0; i < in->size(); ++i)
				if (in->at(i)->isObject() && !in->at(i)->getString("name", std::string()).empty())
					byName.insert(std::make_pair(in->at(i)->getString("name", std::string()), in->at(i)));
			for (size_t i = 0; i < value.size() && !changed; ++i)
			{
				const NLGLTF::CJsonValue *entry = value.at(i);
				const std::string name = entry->isObject() ? entry->getString("name", std::string()) : std::string();
				const std::map<std::string, const NLGLTF::CJsonValue *>::const_iterator match = byName.find(name);
				if (name.empty() || match == byName.end())
					continue;
				// (an entry written again as it was read has the numbers the writer owns in the others rewritten too)
				changed = regenerated.count(name) ? firstChangedNumberOfMaterial(*entry, *match->second, path, from, to)
				                                  : firstChangedNumber(*entry, *match->second, std::string(), false, path, from, to);
				if (changed)
					material = name;
			}
			continue;
		}
		if (key != "nodes" || !value.isArray() || !in->isArray())
		{
			changed = firstChangedNumber(value, *in, key, false, path, from, to);
			continue;
		}
		// (a name several entries have, which the export refuses and a save keeps as it is: the entries of the name in
		// their order, the first with the first)
		std::map<std::string, std::vector<const NLGLTF::CJsonValue *>> named;
		std::map<std::string, size_t> taken;
		std::vector<const NLGLTF::CJsonValue *> nameless;
		for (size_t i = 0; i < in->size(); ++i)
		{
			const std::string name = in->at(i)->isObject() ? in->at(i)->getString("name", std::string()) : std::string();
			if (name.empty())
				nameless.push_back(in->at(i));
			else
				named[name].push_back(in->at(i));
		}
		size_t unnamed = 0;
		for (size_t i = 0; i < value.size() && !changed; ++i)
		{
			const NLGLTF::CJsonValue *entry = value.at(i);
			const std::string name = entry->isObject() ? entry->getString("name", std::string()) : std::string();
			const NLGLTF::CJsonValue *match = nullptr;
			if (name.empty())
				match = unnamed < nameless.size() ? nameless[unnamed++] : nullptr;
			else if (named.count(name))
			{
				// (an entry the save drops, of a node that stores nothing any more, has no entry after it: the others of the
				// name are paired in their order all the same, as a dropped entry is one of a name a single entry has)
				const size_t k = taken[name]++;
				match = k < named[name].size() ? named[name][k] : nullptr;
			}
			if (!match || !entry->isObject() || !match->isObject())
				continue;
			changed = firstChangedNumberOfNode(*entry, *match, writtenNames.count(name) != 0, path, from, to);
			if (changed)
				node = name;
		}
	}
	if (!changed)
		return true;
	problem = QString("the sidecar '%1' holds %2 in %3%4, which the save would write as %5: the editor writes the numbers of a sidecar as floats, "
	                  "the precision the export reads them at. Change that number in the sidecar to one a float holds, or take it out, then save again")
	              .arg(fileNameOf(m_SidecarPath), fromUtf8(from), fromUtf8(path),
	                  !node.empty() ? QString(" of the entry of the node '%1'").arg(fromUtf8(node))
	                                : (!material.empty() ? QString(" of the entry of the material '%1'").arg(fromUtf8(material)) : QString()),
	                  fromUtf8(to));
	return false;
}

void CAssimpBackend::nodePropsSaved(const CDocument &document)
{
	(void)document;
	// what the files hold now (the read-back of the save compared it with the document)
	refreshNodeStores();
}

TRebuildOutcome CAssimpBackend::tryRebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error)
{
	result = SRebuildResult();
	// the nodes with a changed row the import reads: the others change nothing the view shows
	std::set<TSceneNodeId> propNodes;
	for (const TNodePropRef &ref : request.NodeProps)
		if (m_NelSource ? nodePropSelectsShape(ref.second) : importReadsNodeProp(ref.second))
			propNodes.insert(ref.first);
	if (propNodes.empty())
		return rebuildShapes(document, request, result.Updates, error) ? RebuildDone : RebuildFailed;
	if (SFileStamp::of(fromUtf8(m_Path)) != m_ModelStamp)
	{
		error = QString("'%1' changed on disk since it was opened: revert to open it again.").arg(fromUtf8(m_Path));
		return RebuildFailed;
	}
	// the shapes a changed material or assignment builds again, as rebuildShapes chooses them
	const std::vector<SDocShape> &current = document.shapes();
	std::set<TNodeId> wanted(request.Materials.begin(), request.Materials.end());
	std::set<int> again;
	for (size_t i = 0; i < request.SceneNodes.size(); ++i)
		if (const SSceneNode *s = document.sceneNode(request.SceneNodes[i]))
			again.insert(s->Shapes.begin(), s->Shapes.end());
	for (size_t i = 0; i < current.size(); ++i)
		for (size_t k = 0; k < current[i].UsedNodes.size(); ++k)
			if (wanted.count(current[i].UsedNodes[k]))
				again.insert((int)i);

	// the import, built with the properties the document gives its nodes and the materials it gives its meshes
	CMeshUtilsScene scene;
	m_Building = &document;
	const bool ok = importModel(scene, error) && mapImport(document, scene, error) && buildModel(scene, error);
	m_Building = nullptr;
	if (!ok)
	{
		m_ImportToLoaded.clear();
		return RebuildFailed;
	}
	if (m_NelSource)
	{
		// A glTF of the converter: the shapes of the export's own build of the file as a save would write the properties of the
		// nodes, against those of the document by the node of the file each is built from (m_ConverterShapeNodes). A shape of a
		// node whose properties changed, or with a level of such a node, is taken again, and so is the shape of a node the
		// properties bring back or keep out
		std::vector<SNelGltfShape> converter;
		std::vector<std::string> lines;
		m_Building = &document;
		const bool built = buildConverterShapes(&document, converter, lines, error);
		m_Building = nullptr;
		m_ImportToLoaded.clear();
		if (!built)
			return RebuildFailed;
		std::set<sint> changedFileNodes;
		for (TSceneNodeId id : propNodes)
			if (id <= m_NodeStores.size() && m_NodeStores[id - 1].FileNode >= 0)
				changedFileNodes.insert(m_NodeStores[id - 1].FileNode);
		std::vector<int> docShape(converter.size(), -1);
		std::set<int> given;
		for (size_t s = 0; s < converter.size(); ++s)
		{
			const SNelGltfShape &c = converter[s];
			int index = -1;
			for (size_t k = 0; k < m_ConverterShapeNodes.size() && k < current.size() && index < 0; ++k)
				if (m_ConverterShapeNodes[k] == (sint)c.Node)
					index = (int)k;
			std::map<sint, TSceneNodeId>::const_iterator node = m_NodeOfFileNode.find((sint)c.Node);
			const CNodePropValues *rows = node != m_NodeOfFileNode.end() ? document.nodeProps(node->second) : nullptr;
			if (index < 0)
			{
				SDocShape d;
				takeConverterShape(c, rows, d);
				docShape[s] = (int)(current.size() + result.NewShapes.size());
				result.NewShapes.push_back(d);
				// (the document appends the new shapes in this order)
				m_ConverterShapeNodes.push_back((sint)c.Node);
				continue;
			}
			docShape[s] = index;
			given.insert(index);
			bool changed = changedFileNodes.count((sint)c.Node) != 0;
			for (size_t l = 0; l < c.Levels.size() && !changed; ++l)
				changed = changedFileNodes.count((sint)c.Levels[l]) != 0;
			if (!again.count(index) && !changed && current[index].Shape)
				continue;
			SDocShape d = current[index];
			takeConverterShape(c, rows, d);
			result.Updates.push_back(TShapeUpdate(index, d));
		}
		for (size_t i = 0; i < current.size(); ++i)
		{
			if (given.count((int)i) || !current[i].Shape)
				continue;
			SDocShape d = current[i];
			d.Shape = nullptr;
			d.SkipReason = "no-shape";
			d.HasAnimation = false;
			result.Updates.push_back(TShapeUpdate((int)i, d));
		}
		// what the export makes of the nodes now
		std::vector<std::string> converted;
		convertedWords(converted, nullptr);
		for (size_t i = 0; i < scene.nodes().size(); ++i)
		{
			SSceneNode now;
			describeNode(scene, i, docShape, converted, now, &converter);
			const SSceneNode described = now.Kind == SceneNodeParticles ? now : SSceneNode();
			describeKeptData(now, scene.nodes()[i].ObjectKind, scene.nodes()[i].ParticleFile, document.nodeProps(now.Id));
			keepParticleNode(described, now, scene.nodes()[i].ObjectKind, scene.nodes()[i].ParticleFile);
			const SSceneNode *had = document.sceneNode(now.Id);
			if (!had)
				continue;
			if (had->Export != now.Export || had->ExportText != now.ExportText || had->ShapeProcess != now.ShapeProcess || had->PropKinds != now.PropKinds
			    || had->Shapes != now.Shapes || had->InstanceGroup != now.InstanceGroup || had->HelperProblem != now.HelperProblem || had->LodOf != now.LodOf
			    || had->Lod != now.Lod || had->Helpers != now.Helpers)
				result.SceneNodes.push_back(now);
		}
		return RebuildDone;
	}
	// The shapes of the import against those of the document, by their names (a shape is named after its node): a
	// node the properties keep out or bring back changes the role of its shape, loses it or gets one
	const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
	std::map<QString, int> docIndex;
	for (size_t i = 0; i < current.size(); ++i)
		if (!docIndex.count(current[i].Name))
			docIndex[current[i].Name] = (int)i;
	std::vector<int> docShape(shapes.size(), -1);
	std::set<int> given;
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		std::map<QString, int>::const_iterator it = docIndex.find(fromUtf8(shapes[s].Name));
		if (it == docIndex.end())
		{
			SDocShape d;
			takeShape(shapes[s], d);
			acceleratorRoleOf(d, shapes[s].Node >= 0 ? document.nodeProps((TSceneNodeId)shapes[s].Node + 1) : nullptr);
			docShape[s] = (int)(current.size() + result.NewShapes.size());
			result.NewShapes.push_back(d);
			continue;
		}
		const int index = it->second;
		docShape[s] = index;
		given.insert(index);
		const bool ofChangedNode = shapes[s].Node >= 0 && propNodes.count((TSceneNodeId)shapes[s].Node + 1) != 0;
		if (!again.count(index) && !ofChangedNode && current[index].Shape)
			continue;
		SDocShape d = current[index];
		takeShape(shapes[s], d);
		acceleratorRoleOf(d, shapes[s].Node >= 0 ? document.nodeProps((TSceneNodeId)shapes[s].Node + 1) : nullptr);
		result.Updates.push_back(TShapeUpdate(index, d));
	}
	for (size_t i = 0; i < current.size(); ++i)
	{
		if (given.count((int)i) || !current[i].Shape)
			continue;
		SDocShape d = current[i];
		d.Shape = nullptr;
		d.SkipReason = "no-shape";
		d.HasAnimation = false;
		result.Updates.push_back(TShapeUpdate((int)i, d));
	}
	m_ImportToLoaded.clear();

	// what the export makes of the nodes now
	std::vector<std::string> converted;
	convertedWords(converted, nullptr);
	for (size_t i = 0; i < scene.nodes().size(); ++i)
	{
		SSceneNode now;
		describeNode(scene, i, docShape, converted, now);
		describeKeptData(now, scene.nodes()[i].ObjectKind, scene.nodes()[i].ParticleFile, document.nodeProps(now.Id));
		const SSceneNode *had = document.sceneNode(now.Id);
		if (!had)
			continue;
		if (had->Export != now.Export || had->ExportText != now.ExportText || had->ShapeProcess != now.ShapeProcess || had->PropKinds != now.PropKinds
		    || had->Shapes != now.Shapes || had->InstanceGroup != now.InstanceGroup || had->HelperProblem != now.HelperProblem)
			result.SceneNodes.push_back(now);
	}
	return RebuildDone;
}

} /* namespace NLMTLDOC */

/* end of file */
