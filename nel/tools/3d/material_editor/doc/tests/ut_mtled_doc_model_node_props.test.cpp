/**
 * \file ut_mtled_doc_model_node_props.test.cpp
 * \brief The NeL properties of the nodes of a model file (doc/backend_assimp_nodes.cpp): a glTF of the .max
 * converter, a glTF that keeps them in its own extras, a model with a sidecar; a node of a model takes no other name.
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

#include <gtest/gtest.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <set>

#include <QFileInfo>
#include <QStringList>
#include <QUndoStack>

#include <nel/misc/base64.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

#include "doc/document.h"
#include "doc/node_props.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "doc_test_util.h"

#include "../../../mesh_utils/gltf_nel_scene.h"
#include "../../../mesh_utils/model_extras.h"
#include "../../../mesh_utils/nel_sidecar.h"
#include "../../../nel_gltf/gltf_json_patch.h"
#include "../../../nel_gltf/gltf_node_props.h"
#include "../../../nel_gltf/json_value.h"

using namespace NLMTLDOC;
using namespace NLSCENEPROPS;
using namespace MTLEDTEST;

// The tests of the nodes of a model file run the backend of the files assimp reads, and read the sidecar
// and the extras of a model through mesh_utils, which is built with assimp only (WITH_ASSIMP)
#ifdef NL_MTLED_WITH_ASSIMP

namespace {

/// A value of the type of a row that is not its default (\a variant: another one of them)
CPropValue otherValue(TNodeProp prop, uint variant)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	const CPropValue def = nodePropDefault(prop);
	switch (desc.Type)
	{
	case PropBool:
		return CPropValue::fromBool(!def.asBool());
	case PropInt: {
		sint32 v = def.asInt() + 1 + (sint32)variant;
		if (desc.Min != 0 || desc.Max != 0)
			v = v > (sint32)desc.Max ? (sint32)desc.Min : v;
		return CPropValue::fromInt(v);
	}
	case PropEnum: {
		std::vector<std::string> items;
		nodePropItems(prop, items);
		const sint32 v = items.empty() ? def.asInt() + 1 : (def.asInt() + 1 + (sint32)variant) % (sint32)items.size();
		return CPropValue::fromInt(v == def.asInt() ? (v + 1) % (sint32)items.size() : v);
	}
	case PropFloat: {
		float v = def.asFloat() + 0.25f + 0.5f * (float)variant;
		if ((desc.Min != 0 || desc.Max != 0) && v > (float)desc.Max)
			v = (float)desc.Min + 0.125f;
		return CPropValue::fromFloat(v);
	}
	case PropString:
		// (a letter outside Windows-1252 and one outside the basic plane: the JSON of the file holds every character)
		return CPropValue::fromString(variant ? "another name" : "n\xC4\x81me \xF0\x9F\x8C\xB3");
	case PropColor:
		return CPropValue::fromColor(NLMISC::CRGBA(12, 200, (uint8)(34 + variant), 255));
	case PropStringList: {
		std::vector<std::string> names;
		for (uint i = 0; i < 1 + variant * 2; ++i)
			names.push_back(NLMISC::toString("lod_%u", i));
		return CPropValue::fromStringList(names);
	}
	}
	return CPropValue();
}

/// The glTF files of the .max converter in NEL_GLTF_SAMPLE_DIR up to a size, smallest first; empty without it
std::vector<std::string> converterSamples(size_t maxBytes)
{
	std::vector<std::string> out;
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		return out;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::vector<std::pair<size_t, std::string>> sized;
	for (size_t i = 0; i < files.size(); ++i)
	{
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) != "gltf")
			continue;
		const size_t size = (size_t)NLMISC::CFile::getFileSize(files[i]);
		if (size <= maxBytes)
			sized.push_back(std::make_pair(size, files[i]));
	}
	std::sort(sized.begin(), sized.end());
	for (size_t i = 0; i < sized.size(); ++i)
		out.push_back(sized[i].second);
	return out;
}

/// Copies a converter glTF and its buffer into a folder; the path of the copy
std::string copyConverterFile(const std::string &gltf, const std::string &folder)
{
	NLMISC::CFile::createDirectoryTree(folder);
	const std::string copy = NLMISC::CPath::standardizePath(folder, true) + NLMISC::CFile::getFilename(gltf);
	NLMISC::CFile::copyFile(copy, gltf);
	NLGLTF::CJsonValue root;
	if (root.parse(fileText(gltf)))
	{
		const NLGLTF::CJsonValue *buffers = root.get("buffers");
		for (size_t b = 0; buffers && b < buffers->size(); ++b)
		{
			const std::string uri = buffers->at(b)->getString("uri", "");
			if (!uri.empty() && uri.find(':') == std::string::npos)
				NLMISC::CFile::copyFile(NLMISC::CPath::standardizePath(folder, true) + uri, NLMISC::CFile::getPath(gltf) + uri);
		}
	}
	return copy;
}

TSceneNodeId nodeNamed(const CDocument *doc, const char *name)
{
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name == QString::fromUtf8(name))
			return id;
	return NoSceneNode;
}

const SDocShape *shapeNamed(const CDocument *doc, const char *name)
{
	for (const SDocShape &shape : doc->shapes())
		if (shape.Name == QString::fromUtf8(name))
			return &shape;
	return nullptr;
}

/// What the nodes of a glTF store, read by the library alone, by the name each node has in the scene (the names
/// that only one node has)
std::map<std::string, CNodePropValues> libraryRead(const std::string &path, const char *member = NLGLTF::NodePropsMember)
{
	std::map<std::string, CNodePropValues> result;
	std::set<std::string> twice;
	NLGLTF::CJsonValue root;
	std::string err;
	if (!root.parse(fileText(path), &err))
	{
		ADD_FAILURE() << path << ": " << err;
		return result;
	}
	const NLGLTF::CJsonValue *nodes = root.get("nodes");
	for (size_t i = 0; nodes && i < nodes->size(); ++i)
	{
		const NLGLTF::CJsonValue *extras = nodes->at(i)->get("extras");
		const std::string name = extras && extras->isObject() && !extras->getString("nel_name", "").empty() ? extras->getString("nel_name", "")
		                                                                                                    : nodes->at(i)->getString("name", "");
		if (result.count(name))
			twice.insert(name);
		const NLGLTF::CGltfNodeProps props(extras, member);
		CNodePropValues values;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			CPropValue value;
			if (props.stored((TNodeProp)p, value))
				values.setState((TNodeProp)p, SNodePropState(value));
		}
		result[name] = values;
	}
	for (const std::string &name : twice)
		result.erase(name);
	return result;
}

/// A save of the document, with what it said when it did not write
testing::AssertionResult savedOk(CDocument *doc)
{
	QString error;
	const TSaveResult result = doc->save(SaveIfUnchangedOnDisk, &error);
	if (result == SaveOk)
		return testing::AssertionSuccess();
	return testing::AssertionFailure() << "the save answered " << (int)result << ": " << error.toStdString();
}

/// The properties the NeL data of a glTF model gives the node of a name, as the reader of the export takes them
bool modelRead(const std::string &path, const std::string &node, CNodeProperties &properties)
{
	CModelExtras extras;
	NLPIPELINE::CToolLogger quiet;
	std::vector<std::string> told;
	if (!readModelExtras(path, extras, quiet, path, &told))
	{
		ADD_FAILURE() << path << ": " << (told.empty() ? std::string("not read") : told.back());
		return false;
	}
	for (const CModelFileNode &n : extras.Nodes)
	{
		if (n.Name != node)
			continue;
		properties = n.Properties;
		return true;
	}
	return false;
}

/// The properties a sidecar gives a node, as the reader of the export takes them
bool sidecarRead(const std::string &path, const std::string &node, CNodeProperties &properties)
{
	NLGLTF::CJsonValue json;
	NLPIPELINE::CToolLogger quiet;
	TNodePropertiesMap nodes;
	std::vector<std::string> told;
	if (!json.parse(fileText(path)) || !readNodeSidecar(json, path, nodes, quiet, path, &told))
	{
		ADD_FAILURE() << path << ": " << (told.empty() ? std::string("not read") : told.back());
		return false;
	}
	const CNodeProperties *found = findNodeProperties(nodes, node);
	if (!found)
		return false;
	properties = *found;
	return true;
}

/// A .glb of a glTF of gltfText: the buffer of its data URI in the binary chunk
std::string glbOf(const std::string &json)
{
	const std::string uri = ",\"uri\":\"data:application/octet-stream;base64,";
	std::string text = json;
	const size_t at = text.find(uri);
	const size_t end = text.find('"', at + uri.size());
	std::string bin = NLMISC::base64::decode(text.substr(at + uri.size(), end - at - uri.size()));
	text.erase(at, end + 1 - at);
	while (text.size() % 4)
		text += ' ';
	while (bin.size() % 4)
		bin += '\0';
	std::string out = "glTF";
	const auto u32 = [&out](uint32 value) {
		for (int b = 0; b < 4; ++b)
			out += (char)((value >> (8 * b)) & 0xff);
	};
	u32(2);
	u32((uint32)(12 + 8 + text.size() + 8 + bin.size()));
	u32((uint32)text.size());
	u32(0x4E4F534A);
	out += text;
	u32((uint32)bin.size());
	u32(0x004E4942);
	return out + bin;
}

/// The ERROR lines of mesh_export on a model, its output in a folder of its own
std::set<std::string> meshExportErrors(const std::string &model, const std::string &out)
{
	std::set<std::string> errors;
#ifdef MTLED_MESH_EXPORT_EXE
	NLMISC::CFile::createDirectoryTree(out);
	QString text;
	runProgram(MTLED_MESH_EXPORT_EXE, QStringList() << "-d" << QString::fromStdString(out) << QString::fromStdString(model), &text);
	for (const QString &line : text.split('\n'))
		if (line.trimmed().startsWith("ERROR"))
			errors.insert(line.trimmed().toStdString());
#else
	(void)model;
	(void)out;
#endif
	return errors;
}

/// Whether a line of errors holds a text
bool anyHolds(const std::set<std::string> &errors, const std::string &text)
{
	for (const std::string &line : errors)
		if (line.find(text) != std::string::npos)
			return true;
	return false;
}

class CUTMtledDocModelNodeProps : public testing::Test
{
protected:
	CUTMtledDocModelNodeProps()
	    : m_Project("doc_model_node_props")
	{
	}

	CDocument *open(CSession &session, const std::string &model, bool everything = false)
	{
		if (!session.initialised())
		{
			SDocumentOptions options;
			options.AllGeometryNodes = everything;
			session.setOptions(options);
			EXPECT_TRUE(m_Project.initSession(session));
		}
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// A glTF with three nodes that have a mesh each, and one without
	std::string threeNodes(const std::string &rel, const std::string &extrasOfA = std::string())
	{
		std::vector<int> meshMaterials(3, 0);
		return m_Project.write(rel,
		    gltfText("{\"name\":\"A\",\"mesh\":0" + (extrasOfA.empty() ? std::string() : ",\"extras\":" + extrasOfA)
		            + "},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2},{\"name\":\"Root\"}",
		        "{\"name\":\"Wood\"}", meshMaterials, "0,1,2,3"));
	}

	/// A copy of a glTF of the converter in a folder of its own, rows given to the node of a name and saved through a
	/// document: the note of the last row as the document has it then, and the ERROR lines the export of the copy has after
	/// the save that it had not before
	testing::AssertionResult editAndExport(const std::string &sample, const std::string &node, const std::vector<std::pair<TNodeProp, CPropValue>> &values,
	    QString &note, std::set<std::string> &errors)
	{
		const std::string model = copyConverterFile(sample, m_Project.graphics() + NLMISC::toString("/notes/%u", m_Copies));
		const std::string out = m_Project.scratch().dir() + NLMISC::toString("notes_out/%u", m_Copies++);
		const std::set<std::string> before = meshExportErrors(model, out + "/before");
		CSession session;
		CDocument *doc = open(session, model, true);
		if (!doc)
			return testing::AssertionFailure() << model << " does not open";
		const TSceneNodeId id = nodeNamed(doc, node.c_str());
		if (id == NoSceneNode)
			return testing::AssertionFailure() << "no node '" << node << "' in " << model;
		QString error;
		for (const std::pair<TNodeProp, CPropValue> &value : values)
			if (!doc->setNodeProp(std::vector<TSceneNodeId>(1, id), value.first, value.second, 0, &error))
				return testing::AssertionFailure() << nodePropDesc(value.first).Key << " on '" << node << "': " << error.toStdString();
		if (!doc->flushRebuild(&error))
			return testing::AssertionFailure() << error.toStdString();
		note = doc->nodePropNote(id, values.back().first);
		const testing::AssertionResult saved = savedOk(doc);
		if (!saved)
			return saved;
		errors.clear();
		for (const std::string &line : meshExportErrors(model, out + "/after"))
			if (!before.count(line))
				errors.insert(line);
		return testing::AssertionSuccess();
	}

	CScratchProject m_Project;
	uint m_Copies = 0;
};

/// The preferred place of the NeL data of a model that has none yet, for the time of a test
class CPreferredStorage
{
public:
	explicit CPreferredStorage(bool inFile)
	    : m_Before(preferredMetadataStorage())
	{
		setPreferredMetadataStorage(inFile);
	}
	~CPreferredStorage() { setPreferredMetadataStorage(m_Before); }

private:
	bool m_Before;
};

} // namespace

// A glTF saved from a .max file: every row of the table a .max file stores, on the first node of the file the export
// reads it on, stored through the document, saved (the save reads every row of every node back), read from the saved
// file by the library alone and by a load of its own; what the file was converted with stays; and after an undo of
// every edit the file is the one from before, byte for byte. A row added to the table is covered.
TEST_F(CUTMtledDocModelNodeProps, AGltfOfTheConverterStoresEveryRowOfItsNodes)
{
	const std::vector<std::string> samples = converterSamples(12000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// The smallest file that has a node of each kind the rows are read on, among the files that store properties on
	// their nodes
	static const char *const kinds[] = { "\"nel_class\":\"mesh\"", "\"nel_class\":\"light\"", "\"nel_class\":\"bone\"", "\"nel_class\":\"patch\"",
		"\"nel_class\":\"helper\"" };
	std::vector<size_t> chosen;
	std::set<std::string> missing;
	for (const char *kind : kinds)
	{
		bool found = false;
		for (size_t f = 0; f < samples.size() && !found; ++f)
		{
			const std::string text = fileText(samples[f]);
			if (text.find("\"nel_props\":") == std::string::npos || text.find(kind) == std::string::npos)
				continue;
			found = true;
			if (std::find(chosen.begin(), chosen.end(), f) == chosen.end())
				chosen.push_back(f);
		}
		if (!found)
			missing.insert(kind);
	}
	uint files = 0;
	std::set<TNodeProp> covered;
	for (size_t f : chosen)
	{
		SCOPED_TRACE(samples[f]);
		const std::string model = copyConverterFile(samples[f], m_Project.graphics() + NLMISC::toString("/converted/%u", (uint)f));
		const std::string original = fileText(model);
		const std::map<std::string, CNodePropValues> convertedBefore = libraryRead(model, NLGLTF::NodePropsConvertedMember);
		CSession session;
		CDocument *doc = open(session, model, true);
		ASSERT_TRUE(doc);
		ASSERT_TRUE(doc->capabilities().CanEditNodeProps);
		EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
		// what the load read is what the library reads of the file
		const std::map<std::string, CNodePropValues> before = libraryRead(model);
		for (std::map<std::string, CNodePropValues>::const_iterator it = before.begin(); it != before.end(); ++it)
		{
			const TSceneNodeId id = nodeNamed(doc, it->first.c_str());
			if (id == NoSceneNode)
				continue;
			EXPECT_TRUE(*doc->nodeProps(id) == it->second) << "the properties of '" << it->first << "' as loaded";
		}
		std::map<std::pair<TSceneNodeId, TNodeProp>, CPropValue> edits;
		uint refused = 0;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			for (TSceneNodeId id : doc->sceneNodeIds())
			{
				const SSceneNode *n = doc->sceneNode(id);
				if (!nodePropApplies(*n, prop))
					continue;
				QString why;
				if (!doc->canEditNodeProp(id, prop, &why))
				{
					// the two rows a .max file does not store are not stored in the glTF saved from one either
					EXPECT_EQ(0u, nodePropDesc(prop).MaxSubId) << nodePropDesc(prop).Key << ": " << why.toStdString();
					EXPECT_TRUE(why.contains(".max file")) << why.toStdString();
					++refused;
					break;
				}
				// a value the node does not export with already
				CPropValue value = otherValue(prop, 0);
				if (doc->nodeProps(id)->value(prop) == value)
					value = otherValue(prop, 1);
				QString error;
				ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, id), prop, value, 0, &error)) << nodePropDesc(prop).Key << ": " << error.toStdString();
				const SNodePropState stored = doc->nodeProps(id)->state(prop);
				EXPECT_TRUE(stored.Stored && stored.Value == value) << nodePropDesc(prop).Key << " is stored as it is given";
				edits[std::make_pair(id, prop)] = value;
				covered.insert(prop);
				break;
			}
		}
		ASSERT_FALSE(edits.empty());
		QString error;
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_TRUE(savedOk(doc));
		EXPECT_FALSE(doc->isDirty());

		// the library alone, the properties as they are now and as the file was converted with
		const std::map<std::string, CNodePropValues> saved = libraryRead(model);
		uint compared = 0;
		for (std::map<std::pair<TSceneNodeId, TNodeProp>, CPropValue>::const_iterator it = edits.begin(); it != edits.end(); ++it)
		{
			const std::string name = doc->sceneNode(it->first.first)->Name.toStdString();
			std::map<std::string, CNodePropValues>::const_iterator read = saved.find(name);
			if (read == saved.end())
				continue;
			const SNodePropState state = read->second.state(it->first.second);
			EXPECT_TRUE(state.Stored && state.Value == it->second) << nodePropDesc(it->first.second).Key << " of '" << name << "' in the saved file";
			++compared;
		}
		EXPECT_GT(compared, 0u);
		EXPECT_TRUE(libraryRead(model, NLGLTF::NodePropsConvertedMember) == convertedBefore) << "what the file was converted with is not written";
		// a load of its own
		{
			CSession other;
			CDocument *again = open(other, model, true);
			ASSERT_TRUE(again);
			for (TSceneNodeId id : doc->sceneNodeIds())
				EXPECT_TRUE(*again->nodeProps(id) == *doc->nodeProps(id)) << "the properties of '" << doc->sceneNode(id)->Name.toStdString() << "' in a second load";
		}
		// every edit undone: the file from before
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_TRUE(savedOk(doc));
		EXPECT_TRUE(fileText(model) == original) << "the file after the undo of every edit is not the file from before";
		std::cout << "[ INFO     ] " << NLMISC::CFile::getFilename(samples[f]) << ": " << edits.size() << " rows edited, " << refused << " refused" << std::endl;
		++files;
	}
	ASSERT_GT(files, 0u) << "no file of the sample stores properties on its nodes";
	// every row a .max file stores and the export reads on some kind of node, on a node of these files
	for (const std::string &kind : missing)
		ADD_FAILURE() << "no file of NEL_GLTF_SAMPLE_DIR up to 12 MB has a node with " << kind << ": the rows read on that kind are not covered";
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const SNodePropDesc &desc = nodePropDesc((TNodeProp)p);
		EXPECT_TRUE(!desc.MaxSubId || !desc.Kinds || covered.count((TNodeProp)p)) << "no node of these files takes " << desc.Key;
	}
}

// What the export of a glTF saved from a .max file does not build from a node is said beside the row, as the export does
// it: the edit of a row whose note names the shape of the node, the multi-LOD shape it is a level of or an output the file
// holds as written at the conversion is refused by the export for that, by name, and the edit of a row whose note names
// none of them is refused for none of them. A node its own switches keep out is skipped by the export: no note names its
// shape. Don't export leaves the zones of a ligo brick, which the export writes whatever the switch says
TEST_F(CUTMtledDocModelNodeProps, AGltfOfTheConverterSaysWhatItsExportDoesNotBuild)
{
#ifndef MTLED_MESH_EXPORT_EXE
	GTEST_SKIP() << "mesh_export is not built: the notes are held against what it does";
#else
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// The smallest files of the sample with a node with the data of a shape in a file that holds instance groups as written
	// at the conversion, with a level of a multi-LOD shape, and a ligo brick (nodes the file names as the scene does, with
	// names no other node has)
	std::string kept, shapeNode, levels, level, master, brick;
	for (const std::string &sample : samples)
	{
		const std::string text = fileText(sample);
		NLGLTF::CJsonValue root;
		if (text.find("\"nel_props\":") == std::string::npos || !root.parse(text) || !root.get("nodes"))
			continue;
		const NLGLTF::CJsonValue *nodes = root.get("nodes");
		std::map<std::string, uint> names;
		for (size_t i = 0; i < nodes->size(); ++i)
			++names[NLMISC::toLowerAscii(nodes->at(i)->getString("name", ""))];
		const auto plainName = [&](size_t i) {
			const NLGLTF::CJsonValue *extras = nodes->at(i)->get("extras");
			const std::string name = nodes->at(i)->getString("name", "");
			return !name.empty() && names[NLMISC::toLowerAscii(name)] == 1 && extras && extras->isObject() && !extras->get("nel_name") ? name : std::string();
		};
		const auto givesShape = [&](size_t i) {
			const NLGLTF::CJsonValue *extras = nodes->at(i)->get("extras");
			return extras && extras->isObject() && !extras->getString("nel_shape_name", "").empty() && !nelGltfHoldsWholeShape(*extras)
			    && nodeShapeSwitch(NLGLTF::CGltfNodeProps(extras)) == NodeGivesShape;
		};
		for (size_t i = 0; i < nodes->size() && kept.empty() && (nelGltfKeptOutputs(root) & KeptInstanceGroups); ++i)
		{
			if (plainName(i).empty() || !givesShape(i))
				continue;
			kept = sample;
			shapeNode = plainName(i);
		}
		std::vector<std::vector<uint>> masters;
		nelGltfLodMasters(root, masters);
		for (size_t i = 0; i < masters.size() && levels.empty(); ++i)
		{
			if (masters[i].empty() || plainName(i).empty() || plainName(masters[i][0]).empty() || !givesShape(masters[i][0]))
				continue;
			levels = sample;
			level = plainName(i);
			master = plainName(masters[i][0]);
		}
		if (brick.empty() && (nelGltfKeptOutputs(root) & KeptZones) && text.find("\"zoneligos/") != std::string::npos)
			brick = sample;
	}
	if (kept.empty() || levels.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR has no glTF of the converter up to 3 MB with "
		             << (kept.empty() ? "a node with the data of a shape and instance groups" : "a level of a multi-LOD shape");

	// the note and what the edit adds to the errors of the export say the same of the shape and of the outputs the file holds
	const auto agree = [](const std::string &sample, const QString &note, const std::set<std::string> &errors, const std::string &node, const char *what) {
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(fileText(sample)));
		std::vector<std::string> words;
		nelGltfKeptOutputWords(nelGltfKeptOutputs(root), words);
		std::string all;
		for (const std::string &line : errors)
			all += "\n  " + line;
		EXPECT_EQ(note.contains("the shape of this node"), anyHolds(errors, "the shape of the node '" + node + "' is not written"))
		    << what << ": " << note.toStdString() << all;
		for (const std::string &word : words)
			EXPECT_EQ(note.contains(QString::fromStdString(word)), anyHolds(errors, ": " + word + ": not written")) << what << ", " << word << ": " << note.toStdString() << all;
	};
	// The rows of the shape node: one the build does not read from the node, one it reads that the instance groups of the
	// file depend on, one that is neither (not one of the switches that select the node)
	TNodeProp notBuilt = NodePropCount, builtKept = NodePropCount, quiet = NodePropCount;
	CPropValue notBuiltValue, builtKeptValue, quietValue;
	TNodeProp levelRow = NodePropCount;
	CPropValue levelValue;
	{
		CSession session;
		CDocument *doc = open(session, copyConverterFile(kept, m_Project.graphics() + "/notes/rows"), true);
		ASSERT_TRUE(doc);
		const TSceneNodeId id = nodeNamed(doc, shapeNode.c_str());
		ASSERT_NE(NoSceneNode, id) << shapeNode;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			CPropValue value = otherValue(prop, 0);
			if (doc->nodeProps(id)->value(prop) == value)
				value = otherValue(prop, 1);
			if (nodePropSelectsShape(prop) || !nodePropApplies(*doc->sceneNode(id), prop) || !doc->checkNodePropEdit(std::vector<TSceneNodeId>(1, id), prop, &value))
				continue;
			const QString note = doc->nodePropNote(id, prop);
			if (notBuilt == NodePropCount && note.contains("the shape of this node"))
			{
				notBuilt = prop;
				notBuiltValue = value;
			}
			else if (builtKept == NodePropCount && !note.contains("the shape of this node") && note.contains("the instance groups"))
			{
				builtKept = prop;
				builtKeptValue = value;
			}
			else if (quiet == NodePropCount && note.isEmpty())
			{
				quiet = prop;
				quietValue = value;
			}
		}
	}
	ASSERT_NE(NodePropCount, notBuilt) << "no row of '" << shapeNode << "' whose note names its shape";
	ASSERT_NE(NodePropCount, builtKept) << "no row of '" << shapeNode << "' whose note names the instance groups alone";
	ASSERT_NE(NodePropCount, quiet) << "no row of '" << shapeNode << "' without a note";
	QString note;
	std::set<std::string> errors;
	ASSERT_TRUE(editAndExport(kept, shapeNode, { std::make_pair(notBuilt, notBuiltValue) }, note, errors));
	EXPECT_TRUE(note.contains("the shape of this node")) << note.toStdString();
	agree(kept, note, errors, shapeNode, nodePropDesc(notBuilt).Key);
	ASSERT_TRUE(editAndExport(kept, shapeNode, { std::make_pair(builtKept, builtKeptValue) }, note, errors));
	agree(kept, note, errors, shapeNode, nodePropDesc(builtKept).Key);
	ASSERT_TRUE(editAndExport(kept, shapeNode, { std::make_pair(quiet, quietValue) }, note, errors));
	EXPECT_TRUE(note.isEmpty()) << note.toStdString();
	agree(kept, note, errors, shapeNode, nodePropDesc(quiet).Key);
	// the node kept out by its own switch: the export skips it, and the note of the same row names no shape of it
	ASSERT_TRUE(editAndExport(kept, shapeNode, { std::make_pair(DontExport, CPropValue::fromBool(true)), std::make_pair(notBuilt, notBuiltValue) }, note, errors));
	EXPECT_FALSE(note.contains("the shape of this node")) << note.toStdString();
	agree(kept, note, errors, shapeNode, "Don't export, then the row whose note named the shape");

	// a level of a multi-LOD shape: a row the build does not read from it refuses the shape of the node with the LOD list
	{
		CSession session;
		CDocument *doc = open(session, copyConverterFile(levels, m_Project.graphics() + "/notes/level"), true);
		ASSERT_TRUE(doc);
		const TSceneNodeId id = nodeNamed(doc, level.c_str());
		ASSERT_NE(NoSceneNode, id) << level;
		for (uint p = 0; p < (uint)NodePropCount && levelRow == NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			CPropValue value = otherValue(prop, 0);
			if (doc->nodeProps(id)->value(prop) == value)
				value = otherValue(prop, 1);
			if (!nodePropReadByShapeProcess(prop) || nodePropBuiltFromGltf(prop) || !nodePropApplies(*doc->sceneNode(id), prop)
			    || !doc->checkNodePropEdit(std::vector<TSceneNodeId>(1, id), prop, &value))
				continue;
			levelRow = prop;
			levelValue = value;
		}
	}
	ASSERT_NE(NodePropCount, levelRow) << "no row of '" << level << "' the build does not read from the node";
	ASSERT_TRUE(editAndExport(levels, level, { std::make_pair(levelRow, levelValue) }, note, errors));
	EXPECT_TRUE(note.contains(QString::fromStdString("the multi-LOD shape of '" + master + "'"))) << note.toStdString();
	EXPECT_FALSE(note.contains("the shape of this node")) << note.toStdString();
	EXPECT_TRUE(anyHolds(errors, "the shape of the node '" + master + "' is not written")) << nodePropDesc(levelRow).Key << ": " << errors.size() << " errors";

	// a ligo brick: Don't export changed on a node of it leaves its zones, as the note says
	if (brick.empty())
	{
		std::cout << "[ INFO     ] NEL_GLTF_SAMPLE_DIR has no ligo brick up to 3 MB: Don't export and the zones of a brick are not held against the export"
		          << std::endl;
	}
	else
	{
		const std::string model = copyConverterFile(brick, m_Project.graphics() + "/notes/brick");
		std::string name;
		{
			CSession session;
			CDocument *doc = open(session, model, true);
			ASSERT_TRUE(doc);
			for (TSceneNodeId id : doc->sceneNodeIds())
			{
				if (!name.empty() || !doc->nodeProps(id)->value(DontExport).asBool())
					continue;
				name = toUtf8(doc->sceneNode(id)->Name);
				EXPECT_FALSE(doc->nodePropNote(id, DontExport).contains("the zones")) << doc->nodePropNote(id, DontExport).toStdString();
			}
		}
		ASSERT_FALSE(name.empty()) << "no node of " << brick << " is flagged not to export";
		const std::string out = m_Project.scratch().dir() + "notes_out/brick";
		const std::set<std::string> before = meshExportErrors(model, out + "/before");
		std::string text = fileText(model);
		const size_t on = text.find("\"instance.dont_export\":true", text.find("\"name\":\"" + name + "\""));
		ASSERT_NE(std::string::npos, on);
		text.replace(on, 27, "\"instance.dont_export\":false");
		m_Project.write("notes/brick/" + NLMISC::CFile::getFilename(model), text);
		errors.clear();
		for (const std::string &line : meshExportErrors(model, out + "/after"))
			if (!before.count(line))
				errors.insert(line);
		EXPECT_FALSE(anyHolds(errors, ": the zones: not written"));
	}
	std::cout << "[ INFO     ] held against the export: " << NLMISC::CFile::getFilename(kept) << " ('" << shapeNode << "': " << nodePropDesc(notBuilt).Key << ", "
	          << nodePropDesc(builtKept).Key << ", " << nodePropDesc(quiet).Key << "), " << NLMISC::CFile::getFilename(levels) << " ('" << level << "', a LOD of '"
	          << master << "'), " << (brick.empty() ? std::string("no brick") : NLMISC::CFile::getFilename(brick)) << std::endl;
#endif
}

// A glTF of the converter has the node of a light, of a PACS primitive and of a member of an instance group without the
// object: the export writes it with the outputs the file holds as built from the .max file. Such a node says what it is to
// the export, by the rows it stores as the .max file says it of the same node, and which outputs those are, by the table
// the notes of the rows use; it no longer says "not exported". A PACS primitive also says why the view draws nothing for it
TEST_F(CUTMtledDocModelNodeProps, AGltfOfTheConverterSaysWhatTheExportMakesOfANodeWithoutItsObject)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// the smallest files of the sample with a light, with a PACS primitive, and with a helper in an instance group, in a
	// file of the layout whose nodes store their rows
	std::string withLight, withPacs, withMember;
	for (const std::string &sample : samples)
	{
		const std::string text = fileText(sample);
		if (text.find("\"nel_props\":") == std::string::npos)
			continue;
		if (withLight.empty() && text.find("\"nel_class\":\"light\"") != std::string::npos && text.find("\"nel_lmscene\"") != std::string::npos)
			withLight = sample;
		if (withPacs.empty() && text.find("\"nel_class\":\"pacs_") != std::string::npos && text.find("\"nel_pacs_prim\"") != std::string::npos)
			withPacs = sample;
		if (withMember.empty() && text.find("\"nel_class\":\"helper\"") != std::string::npos && text.find("\"nel_ig_name\"") != std::string::npos
		    && text.find("\"nel_igs\"") != std::string::npos)
			withMember = sample;
	}
	ASSERT_FALSE(withLight.empty()) << "no file of NEL_GLTF_SAMPLE_DIR up to 3 MB has a light and a lightmap scene";
	ASSERT_FALSE(withPacs.empty()) << "no file of NEL_GLTF_SAMPLE_DIR up to 3 MB has a PACS primitive";
	const QString carried("; the node does not carry it in this file: the export writes it with what the file holds as built from the .max file (");
	const QString changed("and no longer writes that once a property of the node that went into it is changed");
	uint lights = 0, primitives = 0, members = 0;
	{
		CSession session;
		CDocument *doc = open(session, copyConverterFile(withLight, m_Project.graphics() + "/kept/light"), true);
		ASSERT_TRUE(doc);
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *node = doc->sceneNode(id);
			if (node->Kind != SceneNodeLight)
				continue;
			const CNodePropValues *rows = doc->nodeProps(id);
			ASSERT_TRUE(rows != nullptr);
			const bool lightmap = rows->value(LightmapLight).asBool(), realtime = rows->value(RealtimeLight).asBool(), sun = rows->value(SunLight).asBool();
			if (!lightmap && !realtime && !sun)
			{
				EXPECT_EQ(QString("not exported"), node->ExportText) << node->Name.toStdString();
				continue;
			}
			++lights;
			// what it is, as the .max file says it of the node, and its flags
			EXPECT_EQ(lightmap, node->ExportText.contains(QString("a lightmap light of group %1").arg(rows->value(LightGroup).asInt()))) << node->ExportText.toStdString();
			EXPECT_EQ(realtime, node->ExportText.contains("a realtime light")) << node->ExportText.toStdString();
			EXPECT_EQ(sun, node->ExportText.contains("the sun")) << node->ExportText.toStdString();
			EXPECT_EQ(lightmap, (node->Export & ExportLightmapLight) != 0);
			EXPECT_EQ(realtime, (node->Export & ExportRealtimeLight) != 0);
			EXPECT_EQ(sun, (node->Export & ExportSun) != 0);
			EXPECT_FALSE(node->ExportText.contains("not exported")) << node->ExportText.toStdString();
			// the outputs: those the note of the row names (the file holds a lightmap scene, which a light row goes into)
			EXPECT_TRUE(node->ExportText.contains(carried)) << node->ExportText.toStdString();
			EXPECT_TRUE(node->ExportText.contains("the lightmap scene")) << node->ExportText.toStdString();
			EXPECT_TRUE(node->ExportText.contains(changed)) << node->ExportText.toStdString();
			const QString note = doc->nodePropNote(id, lightmap ? LightmapLight : (realtime ? RealtimeLight : SunLight));
			EXPECT_TRUE(note.contains("the lightmap scene")) << "the note of the row and the line of the node name the same outputs: " << note.toStdString();
			// the view draws no light for the node: the Lights entry says why for the file
			EXPECT_FALSE(node->FileLight);
		}
		EXPECT_GT(lights, 0u) << withLight;
		EXPECT_FALSE(doc->lightsNotShown().isEmpty());
	}
	{
		CSession session;
		CDocument *doc = open(session, copyConverterFile(withPacs, m_Project.graphics() + "/kept/pacs"), true);
		ASSERT_TRUE(doc);
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *node = doc->sceneNode(id);
			if (!node->ClassName.startsWith("PACS"))
				continue;
			++primitives;
			EXPECT_TRUE(node->ExportText.startsWith("a PACS primitive")) << node->ExportText.toStdString();
			EXPECT_NE(0u, node->Export & ExportPacs);
			EXPECT_TRUE(node->ExportText.contains(carried)) << node->ExportText.toStdString();
			EXPECT_TRUE(node->ExportText.contains("PACS primitives")) << node->ExportText.toStdString();
			// why the view draws nothing for it, as the PACS Primitives entry says it for the file
			EXPECT_EQ(doc->pacsPrimitivesNotShown(), node->HelperProblem);
			EXPECT_FALSE(node->HelperProblem.isEmpty());
		}
		EXPECT_GT(primitives, 0u) << withPacs;
	}
	if (!withMember.empty())
	{
		CSession session;
		CDocument *doc = open(session, copyConverterFile(withMember, m_Project.graphics() + "/kept/member"), true);
		ASSERT_TRUE(doc);
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *node = doc->sceneNode(id);
			const CNodePropValues *rows = doc->nodeProps(id);
			if (node->Kind != SceneNodeHelper || !rows || rows->value(InstanceGroup).asString().empty())
				continue;
			++members;
			const QString group = fromUtf8(rows->value(InstanceGroup).asString());
			EXPECT_TRUE(node->ExportText.startsWith(QString("in the instance group '%1'").arg(group))) << node->ExportText.toStdString();
			EXPECT_EQ(group, node->InstanceGroup);
			EXPECT_NE(0u, node->Export & ExportInstanceGroup);
			EXPECT_TRUE(node->ExportText.contains(carried)) << node->ExportText.toStdString();
			EXPECT_TRUE(node->ExportText.contains("the instance groups")) << node->ExportText.toStdString();
			EXPECT_TRUE(node->ExportText.contains(changed)) << node->ExportText.toStdString();
		}
		EXPECT_GT(members, 0u) << withMember;
	}
	std::cout << "[ INFO     ] " << lights << " lights of " << NLMISC::CFile::getFilename(withLight) << ", " << primitives << " PACS primitives of "
	          << NLMISC::CFile::getFilename(withPacs) << ", " << members << " helpers in an instance group of "
	          << (withMember.empty() ? std::string("no file") : NLMISC::CFile::getFilename(withMember)) << std::endl;
}

// A glTF that keeps its NeL data in itself: the properties of a node go into the extras of that node as nel_props,
// every other byte of the file stays, the import follows the edit before the save, and the undo of every edit gives
// the file from before
TEST_F(CUTMtledDocModelNodeProps, AGltfKeepsThePropertiesOfANodeInItsExtras)
{
	const CPreferredStorage inFile(true);
	const std::string model = threeNodes("props/three.gltf");
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(doc->metadataStorage().InFile);
	const TSceneNodeId a = nodeNamed(doc, "A"), b = nodeNamed(doc, "B"), root = nodeNamed(doc, "Root");
	ASSERT_NE(NoSceneNode, a);
	ASSERT_NE(NoSceneNode, b);
	ASSERT_NE(NoSceneNode, root);
	ASSERT_TRUE(shapeNamed(doc, "A") && shapeNamed(doc, "A")->Shape);
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportShape);
	EXPECT_TRUE(doc->nodeProps(a)->empty());
	QString error;

	// Don't export: the node gives no shape, at once
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(shapeNamed(doc, "A")->Shape) << "the shape of a node flagged not to export";
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportFlaggedOff);
	EXPECT_FALSE(doc->sceneNode(a)->Export & ExportShape);
	EXPECT_TRUE(doc->sceneNode(a)->ExportText.contains("flagged not to export")) << doc->sceneNode(a)->ExportText.toStdString();
	EXPECT_TRUE(shapeNamed(doc, "B")->Shape);
	// a row the export of a model file does not read: stored, and said
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, b), LodDistMax, CPropValue::fromFloat(150.f), 0, &error)) << error.toStdString();
	EXPECT_TRUE(doc->nodePropNote(b, LodDistMax).contains("reads this property for neither")) << doc->nodePropNote(b, LodDistMax).toStdString();
	EXPECT_TRUE(doc->nodePropNote(b, DontExport).isEmpty());
	EXPECT_TRUE(doc->nodePropNote(b, Collision).contains("writes no collision mesh"));
	// the root of a skeleton is a node without an object
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, root), SkeletonRoot, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();

	ASSERT_TRUE(savedOk(doc));
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(sidecarPathOf(model)))) << "the data is kept in the file";
	// the reader of the export takes the rows it reads from the member
	{
		CNodeProperties read;
		ASSERT_TRUE(modelRead(model, "Root", read));
		EXPECT_TRUE(read.HasSkeletonRoot && read.SkeletonRoot);
		ASSERT_TRUE(modelRead(model, "A", read));
		EXPECT_FALSE(read.Shape);
		EXPECT_EQ(CNodeProperties::FlaggedOff, read.NotExported);
		ASSERT_TRUE(modelRead(model, "C", read));
		EXPECT_TRUE(read.Shape);
	}
	const std::map<std::string, CNodePropValues> saved = libraryRead(model);
	ASSERT_TRUE(saved.count("A") && saved.count("B") && saved.count("C") && saved.count("Root"));
	EXPECT_TRUE(saved.find("A")->second.state(DontExport) == SNodePropState(CPropValue::fromBool(true)));
	EXPECT_TRUE(saved.find("B")->second.state(LodDistMax) == SNodePropState(CPropValue::fromFloat(150.f)));
	EXPECT_TRUE(saved.find("Root")->second.state(SkeletonRoot) == SNodePropState(CPropValue::fromBool(true)));
	EXPECT_TRUE(saved.find("C")->second.empty());
	// the node that was not edited, and everything that is no node, byte for byte
	{
		NLGLTF::CGltfExtrasPatch was, now;
		std::string err;
		ASSERT_TRUE(was.init(original, err)) << err;
		ASSERT_TRUE(now.init(fileText(model), err)) << err;
		ASSERT_EQ(was.numNodes(), now.numNodes());
		EXPECT_EQ(was.json().substr(was.node(2).Begin, was.node(2).End - was.node(2).Begin), now.json().substr(now.node(2).Begin, now.node(2).End - now.node(2).Begin));
		for (size_t m = 0; m < was.root().Members.size(); ++m)
		{
			if ((sint)m == was.nodesMember())
				continue;
			const NLGLTF::SJsonMemberSpan &x = was.root().Members[m];
			const NLGLTF::SJsonMemberSpan &y = now.root().Members[m];
			EXPECT_EQ(was.json().substr(x.KeyBegin, x.ValueEnd - x.KeyBegin), now.json().substr(y.KeyBegin, y.ValueEnd - y.KeyBegin)) << x.Key;
		}
	}
	// a load of its own: the same properties, the same shapes
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again);
		for (TSceneNodeId id : doc->sceneNodeIds())
			EXPECT_TRUE(*again->nodeProps(id) == *doc->nodeProps(id)) << doc->sceneNode(id)->Name.toStdString();
		EXPECT_FALSE(shapeNamed(again, "A")) << "no shape of a node flagged not to export";
	}
	// every edit undone: the shape is back, and the file is the one from before
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(shapeNamed(doc, "A")->Shape);
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportShape);
	ASSERT_TRUE(savedOk(doc));
	EXPECT_EQ(original, fileText(model));
}

// Save As glTF of a model that keeps its NeL data in a sidecar: the copy has the properties of the nodes as the document
// has them, unsaved ones too, in the extras of its nodes; the model and the document stay as they are
TEST_F(CUTMtledDocModelNodeProps, ACopyWithItsDataInsideHasThePropertiesOfTheNodes)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/source.gltf");
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_FALSE(doc->metadataStorage().InFile);
	const TSceneNodeId a = nodeNamed(doc, "A");
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const QString target = QString::fromStdString(m_Project.graphics()) + "/props/copy.gltf";
	QStringList written;
	SSaveNotes notes;
	ASSERT_TRUE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error)) << error.toStdString();
	const std::map<std::string, CNodePropValues> copied = libraryRead(target.toStdString());
	ASSERT_TRUE(copied.count("A") && copied.count("B"));
	EXPECT_TRUE(copied.find("A")->second.state(DontExport) == SNodePropState(CPropValue::fromBool(true)));
	EXPECT_TRUE(copied.find("B")->second.empty());
	EXPECT_EQ(original, fileText(model));
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(sidecarPathOf(model))));
	EXPECT_TRUE(doc->isDirty());
	EXPECT_TRUE(doc->nodePropsEdited(a));
	// the copy opens with the node flagged
	CSession other;
	CDocument *again = open(other, target.toStdString());
	ASSERT_TRUE(again);
	EXPECT_TRUE(again->nodeProps(nodeNamed(again, "A"))->value(DontExport).asBool());
	EXPECT_FALSE(shapeNamed(again, "A"));
}

// A view that shows everything keeps the shape of a node its properties keep out of the export, with the role it has
TEST_F(CUTMtledDocModelNodeProps, TheRoleOfAShapeFollowsTheSwitchesOfItsNode)
{
	const CPreferredStorage inFile(true);
	const std::string model = threeNodes("props/roles.gltf");
	CSession session;
	CDocument *doc = open(session, model, true);
	ASSERT_TRUE(doc);
	const TSceneNodeId a = nodeNamed(doc, "A");
	QString error;
	ASSERT_EQ(ShapeExported, shapeNamed(doc, "A")->Role);
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), Collision, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(shapeNamed(doc, "A")->Shape);
	EXPECT_EQ(ShapeCollision, shapeNamed(doc, "A")->Role);
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportCollision);
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), AccelType, CPropValue::fromInt(1), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(ShapePortal, shapeNamed(doc, "A")->Role);
	// a cluster is told from a portal by the same row
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), AccelType, CPropValue::fromInt(2), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(ShapeCluster, shapeNamed(doc, "A")->Role);
	EXPECT_STREQ("cluster", shapeRoleName(shapeNamed(doc, "A")->Role));
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(ShapePortal, shapeNamed(doc, "A")->Role);
	doc->undoStack()->undo();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(ShapeExported, shapeNamed(doc, "A")->Role);
	EXPECT_EQ(0u, shapeNamed(doc, "B")->Revision) << "a node whose properties did not change is not built again";
}

// A model with a sidecar: the properties of a node go into the entry of its name, as nel_props; a row the entry holds
// under its older key is that row, and is written under the new one; what else the sidecar and the entry hold stays;
// and the reader of the export takes what the editor wrote
TEST_F(CUTMtledDocModelNodeProps, AModelWithASidecarKeepsThePropertiesInTheEntryOfTheNode)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/side.gltf");
	const std::string sidecar = sidecarPathOf(model);
	const std::string originalModel = fileText(model);
	m_Project.write("props/side.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_shape\":false,\"other_tool\":7},\"note\":\"kept\"},"
	    "{\"name\":\"Elsewhere\",\"extras\":{\"nel_shape\":false}}],\"another\":{\"kept\":true}}");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_FALSE(doc->metadataStorage().InFile);
	const TSceneNodeId a = nodeNamed(doc, "A"), b = nodeNamed(doc, "B");
	QString error;
	// the older key is the row Don't export
	EXPECT_TRUE(doc->nodeProps(a)->state(DontExport) == SNodePropState(CPropValue::fromBool(true)));
	EXPECT_FALSE(shapeNamed(doc, "A"));
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportFlaggedOff);
	// taken out: the node gives a shape again, a new one of the document
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(shapeNamed(doc, "A") && shapeNamed(doc, "A")->Shape);
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportShape);
	ASSERT_EQ(1u, doc->sceneNode(a)->Shapes.size());
	EXPECT_EQ(&doc->shapes()[doc->sceneNode(a)->Shapes[0]], shapeNamed(doc, "A"));
	// an instance name: no shape of its own
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, b), InstanceName, CPropValue::fromString("placed"), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(shapeNamed(doc, "B")->Shape);
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), LodDistMax, CPropValue::fromFloat(80.f), 0, &error)) << error.toStdString();

	ASSERT_TRUE(savedOk(doc));
	EXPECT_EQ(originalModel, fileText(model)) << "the model file is not written";
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse(fileText(sidecar)));
	ASSERT_TRUE(root.get("another") && root.get("another")->getBool("kept", false)) << "what else the sidecar holds stays";
	const NLGLTF::CJsonValue *nodes = root.get("nodes");
	ASSERT_TRUE(nodes && nodes->isArray());
	ASSERT_EQ(3u, nodes->size()) << fileText(sidecar);
	EXPECT_EQ("A", nodes->at(0)->getString("name", ""));
	EXPECT_EQ("kept", nodes->at(0)->getString("note", ""));
	const NLGLTF::CJsonValue *extrasOfA = nodes->at(0)->get("extras");
	ASSERT_TRUE(extrasOfA);
	EXPECT_FALSE(extrasOfA->get("nel_shape")) << "the older key of a row that was taken out goes";
	EXPECT_EQ(7, extrasOfA->getInt("other_tool", 0));
	EXPECT_TRUE(NLGLTF::CGltfNodeProps(extrasOfA).hasEntry(LodDistMax));
	EXPECT_FALSE(NLGLTF::CGltfNodeProps(extrasOfA).hasEntry(DontExport));
	EXPECT_EQ("Elsewhere", nodes->at(1)->getString("name", "")) << "an entry of no node of the model stays as it is";
	EXPECT_TRUE(nodes->at(1)->get("extras") && nodes->at(1)->get("extras")->get("nel_shape"));
	EXPECT_EQ("B", nodes->at(2)->getString("name", ""));
	// the reader of the export
	CNodeProperties read;
	ASSERT_TRUE(sidecarRead(sidecar, "B", read));
	EXPECT_TRUE(read.HasInstanceName);
	EXPECT_EQ("placed", read.InstanceName);
	ASSERT_TRUE(sidecarRead(sidecar, "A", read));
	EXPECT_TRUE(read.Shape);
	// a load of its own
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again);
		for (TSceneNodeId id : doc->sceneNodeIds())
			EXPECT_TRUE(*again->nodeProps(id) == *doc->nodeProps(id)) << doc->sceneNode(id)->Name.toStdString();
		EXPECT_TRUE(shapeNamed(again, "A"));
		EXPECT_FALSE(shapeNamed(again, "B"));
	}
	// the properties of B taken out again: its entry goes with them
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, b), InstanceName, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(shapeNamed(doc, "B")->Shape);
	ASSERT_TRUE(savedOk(doc));
	ASSERT_TRUE(root.parse(fileText(sidecar)));
	ASSERT_TRUE(root.get("nodes"));
	EXPECT_EQ(2u, root.get("nodes")->size()) << fileText(sidecar);
}

// A .glb keeps the properties of its nodes in its JSON chunk: an edit is saved there, the binary chunk stays as it was, the
// reader of the export takes the row, and the undo of the edit gives the file from before
TEST_F(CUTMtledDocModelNodeProps, AGlbKeepsThePropertiesOfItsNodesInItsJsonChunk)
{
	const CPreferredStorage inFile(true);
	std::vector<int> meshMaterials(2, 0);
	const std::string model = m_Project.write("props/two.glb", glbOf(gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}", "{\"name\":\"Wood\"}", meshMaterials, "0,1")));
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(doc->metadataStorage().InFile);
	const TSceneNodeId a = nodeNamed(doc, "A");
	ASSERT_NE(NoSceneNode, a);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(shapeNamed(doc, "A")->Shape);
	ASSERT_TRUE(savedOk(doc));
	const std::string saved = fileText(model);
	ASSERT_NE(original, saved);
	// a .glb still, its binary chunk as it was
	NLGLTF::SGltfContainer was, now;
	std::string err;
	ASSERT_TRUE(NLGLTF::splitGltfBytes(original, was, err)) << err;
	ASSERT_TRUE(NLGLTF::splitGltfBytes(saved, now, err)) << err;
	EXPECT_TRUE(now.Binary);
	EXPECT_TRUE(original.substr(was.JsonEnd) == saved.substr(now.JsonEnd)) << "the binary chunk changed";
	CNodeProperties read;
	ASSERT_TRUE(modelRead(model, "A", read));
	EXPECT_FALSE(read.Shape);
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again);
		EXPECT_TRUE(again->nodeProps(nodeNamed(again, "A"))->value(DontExport).asBool());
		EXPECT_FALSE(shapeNamed(again, "A"));
	}
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(savedOk(doc));
	EXPECT_TRUE(fileText(model) == original) << "the file after the undo is not the file from before";
}

// A node of a model file that holds properties under the older keys: a save of the node writes them into nel_props and takes
// the older keys out, with a note that names them and the rows an earlier mesh_export reads from the older keys alone. The
// members of nel_props the editor does not know keep their text (a number a float does not hold, one beyond its range), and
// what else the extras hold stays
TEST_F(CUTMtledDocModelNodeProps, AModelFileTakesTheOlderKeysOfAWrittenNodeOutAndSaysSo)
{
	const CPreferredStorage inFile(true);
	const std::string model = threeNodes("props/older.gltf", "{\"nel_instance_name\":\"placed\",\"nel_shape\":true,\"nel_props\":{\"later.row\":0.1,\"big\":1e39},\"other_tool\":1}");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(doc->metadataStorage().InFile);
	const TSceneNodeId a = nodeNamed(doc, "A");
	EXPECT_TRUE(doc->nodeProps(a)->state(InstanceName) == SNodePropState(CPropValue::fromString("placed")));
	EXPECT_TRUE(doc->nodeProps(a)->state(DontExport) == SNodePropState(CPropValue::fromBool(false)));
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), LodDistMax, CPropValue::fromFloat(150.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(savedOk(doc));
	const std::string text = fileText(model);
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse(text));
	const NLGLTF::CJsonValue *extras = root.get("nodes")->at(0)->get("extras");
	ASSERT_TRUE(extras);
	EXPECT_FALSE(extras->get("nel_instance_name"));
	EXPECT_FALSE(extras->get("nel_shape"));
	EXPECT_EQ(1, extras->getInt("other_tool", 0));
	const NLGLTF::CGltfNodeProps props(extras);
	CPropValue value;
	ASSERT_TRUE(props.stored(InstanceName, value));
	EXPECT_EQ("placed", value.asString());
	ASSERT_TRUE(props.stored(DontExport, value));
	EXPECT_FALSE(value.asBool());
	EXPECT_TRUE(props.hasEntry(LodDistMax));
	EXPECT_NE(std::string::npos, text.find("\"later.row\":0.1,\"big\":1e39}")) << "the members the editor does not know as they were written";
	const QString notes = doc->saveNotes().join("\n");
	EXPECT_TRUE(notes.contains("'A' (nel_instance_name, nel_shape)") || notes.contains("'A' (nel_shape, nel_instance_name)")) << notes.toStdString();
	EXPECT_TRUE(notes.contains("reads Instance name from the older key alone")) << notes.toStdString();
	EXPECT_FALSE(notes.contains("Don't export")) << notes.toStdString();
	CNodeProperties read;
	ASSERT_TRUE(modelRead(model, "A", read));
	EXPECT_TRUE(read.HasInstanceName);
	EXPECT_EQ("placed", read.InstanceName);
	// the next save of the node takes nothing more out, and says nothing of it
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), LodDistMax, CPropValue::fromFloat(160.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(savedOk(doc));
	EXPECT_FALSE(doc->saveNotes().join("\n").contains("older keys")) << doc->saveNotes().join("\n").toStdString();
	EXPECT_NE(std::string::npos, fileText(model).find("\"later.row\":0.1,\"big\":1e39}"));
}

// A sidecar is written at the precision of a float: a save that would change a number it holds that the editor does not own
// (0.1 in a member of nel_props no row has, a number beyond the range of a float in the data of another tool) is refused with
// the number, its place and what it would become, and writes nothing. The value of a row is read as a float: it keeps its
// meaning at that precision
TEST_F(CUTMtledDocModelNodeProps, ASidecarIsNotSavedWhenANumberItHoldsWouldChange)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/numbers.gltf");
	const std::string sidecar = sidecarPathOf(model);
	const auto sidecarWith = [&](const std::string &extrasOfC) {
		m_Project.write("props/numbers.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_props\":"
		                                          "{\"lod.dist_max\":0.1}}},{\"name\":\"C\",\"extras\":"
		        + extrasOfC + "}]}");
	};
	struct SCase
	{
		const char *ExtrasOfC;
		const char *Number;
		const char *Becomes;
		const char *Where;
	};
	const SCase cases[] = {
		{ "{\"nel_props\":{\"later.row\":0.1}}", "holds 0.1 in", "write as 0.100000001", "extras.nel_props.later.row of the entry of the node 'C'" },
		{ "{\"other_tool\":{\"far\":[1,1e39]}}", "holds 1e+39 in", "write as 0.0", "extras.other_tool.far[1] of the entry of the node 'C'" },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.ExtrasOfC);
		sidecarWith(c.ExtrasOfC);
		const std::string before = fileText(sidecar);
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, nodeNamed(doc, "B")), LodDistMax, CPropValue::fromFloat(150.f), 0, &error))
		    << error.toStdString();
		EXPECT_NE(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error));
		EXPECT_TRUE(error.contains(c.Number) && error.contains(c.Becomes) && error.contains(c.Where)) << error.toStdString();
		EXPECT_TRUE(fileText(sidecar) == before) << "the sidecar after a refused save";
		EXPECT_TRUE(doc->isDirty());
	}
	// numbers a float holds, and a row at any precision: saved
	sidecarWith("{\"other_tool\":{\"near\":0.5,\"count\":12345678901}}");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, nodeNamed(doc, "B")), LodDistMax, CPropValue::fromFloat(150.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(savedOk(doc));
	CNodeProperties read;
	ASSERT_TRUE(sidecarRead(sidecar, "B", read));
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse(fileText(sidecar)));
	const NLGLTF::CJsonValue *c = root.get("nodes") && root.get("nodes")->size() > 1 ? root.get("nodes")->at(1) : nullptr;
	ASSERT_TRUE(c && c->get("extras") && c->get("extras")->get("other_tool")) << fileText(sidecar);
	EXPECT_EQ(12345678901LL, (long long)c->get("extras")->get("other_tool")->getInt("count", 0));
	EXPECT_EQ(0.5, c->get("extras")->get("other_tool")->getDouble("near", 0.0));
}

// The shape a property edit emptied stays empty through a material edit and an assignment, which build the other shapes
// again, and comes back when the property is taken out (the view runs the import with the properties of the document for
// the material rebuilds too)
TEST_F(CUTMtledDocModelNodeProps, AMaterialEditAfterAPropertyEditKeepsTheShapeOfTheNodeEmpty)
{
	const CPreferredStorage inFile(true);
	std::vector<int> meshMaterials(3, 0);
	meshMaterials[2] = 1;
	const std::string model = m_Project.write("props/sequence.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2}", "{\"name\":\"Wood\"},{\"name\":\"Stone\"}", meshMaterials, "0,1,2"));
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	const TSceneNodeId a = nodeNamed(doc, "A"), b = nodeNamed(doc, "B");
	TNodeId wood = NoNode, stone = NoNode;
	for (TNodeId id : doc->topLevel())
	{
		if (doc->node(id) && doc->node(id)->name() == "Wood")
			wood = id;
		if (doc->node(id) && doc->node(id)->name() == "Stone")
			stone = id;
	}
	ASSERT_NE(NoNode, wood);
	ASSERT_NE(NoNode, stone);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_FALSE(shapeNamed(doc, "A")->Shape);
	// an edit of the material of A's mesh, then the other material given to A and to B
	ASSERT_TRUE(doc->setParam(wood, NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(shapeNamed(doc, "A")->Shape) << "the shape of a node flagged not to export after an edit of its material";
	const uint revision = shapeNamed(doc, "B")->Revision;
	std::vector<TSceneNodeId> both;
	both.push_back(a);
	both.push_back(b);
	ASSERT_TRUE(doc->assignMaterial(both, stone, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(shapeNamed(doc, "A")->Shape) << "the shape of a node flagged not to export after an assignment";
	EXPECT_GT(shapeNamed(doc, "B")->Revision, revision) << "the shape of B is built again with the material assigned";
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportFlaggedOff);
	EXPECT_TRUE(doc->sceneNode(a)->Shapes.empty());
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, a), DontExport, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(shapeNamed(doc, "A") && shapeNamed(doc, "A")->Shape);
	EXPECT_TRUE(doc->sceneNode(a)->Export & ExportShape);
}

// A model of which no node takes property edits says so first, for the whole model: a glTF saved from a .max file by an
// earlier version of the tools (its export does not read the properties of its nodes), a model whose sidecar has a node part
// the export cannot use. That reason comes before any of a node or a row
TEST_F(CUTMtledDocModelNodeProps, AModelOfWhichNoNodeTakesEditsSaysSoFirst)
{
	// (the reason of the file on a row the export does not read on the node)
	const auto refusedFirst = [](CDocument *doc, const char *says) {
		QString why;
		EXPECT_FALSE(doc->storesNodeProps(&why));
		EXPECT_TRUE(why.contains(QString::fromUtf8(says))) << why.toStdString();
		uint tried = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			for (uint p = 0; p < (uint)NodePropCount && !tried; ++p)
			{
				if (nodePropApplies(*doc->sceneNode(id), (TNodeProp)p) || nodePropDesc((TNodeProp)p).Type != PropBool)
					continue;
				QString refused, checked;
				EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, id), (TNodeProp)p, CPropValue::fromBool(true), 0, &refused));
				EXPECT_TRUE(refused.contains(QString::fromUtf8(says))) << refused.toStdString();
				EXPECT_FALSE(refused.contains("The export does not read '")) << refused.toStdString();
				const CPropValue value = CPropValue::fromBool(true);
				EXPECT_FALSE(doc->checkNodePropEdit(std::vector<TSceneNodeId>(1, id), (TNodeProp)p, &value, &checked));
				EXPECT_EQ(refused.toStdString(), checked.toStdString());
				++tried;
			}
		}
		EXPECT_EQ(1u, tried);
	};
	const std::vector<std::string> samples = converterSamples(3000000);
	// (the samples are converted from files saved at tick 0: the layout before the one that says a time)
	const std::string layoutOfThisBuild = "\"nel_layout\":" + NLMISC::toString(NLGLTF::FileTimeLayout - 1);
	std::string sample;
	for (size_t i = 0; i < samples.size() && sample.empty(); ++i)
	{
		const std::string text = fileText(samples[i]);
		if (text.find("\"nel_props\":") != std::string::npos && text.find(layoutOfThisBuild) != std::string::npos)
			sample = samples[i];
	}
	if (sample.empty())
	{
		std::cout << "[ INFO     ] NEL_GLTF_SAMPLE_DIR has no glTF of the converter up to 3 MB: the case of an earlier layout is not run" << std::endl;
	}
	else
	{
		const std::string copy = copyConverterFile(sample, m_Project.graphics() + "/layout2");
		std::string text = fileText(copy);
		text.replace(text.find(layoutOfThisBuild), layoutOfThisBuild.size(), "\"nel_layout\":2");
		m_Project.write("layout2/" + NLMISC::CFile::getFilename(copy), text);
		CSession session;
		CDocument *doc = open(session, copy, true);
		ASSERT_TRUE(doc);
		refusedFirst(doc, "by an earlier version of the tools");
	}
	const std::string model = threeNodes("props/badnodes.gltf");
	m_Project.write("props/badnodes.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_shape\":false}},{\"name\":\"A\"}]}");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	refusedFirst(doc, "The node part of the sidecar 'badnodes.nel.gltf' cannot be used");
}

// The sidecar beside a glTF saved from a .max file is none of the files of its save: neither the document nor the export of
// the file reads it, so one the export would refuse keeps no save of the glTF from being made, and stays as it is
TEST_F(CUTMtledDocModelNodeProps, TheSidecarBesideAGltfOfTheConverterIsNoFileOfItsSave)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	std::string sample;
	for (size_t i = 0; i < samples.size() && sample.empty(); ++i)
	{
		const std::string text = fileText(samples[i]);
		if (text.find("\"nel_props\":") != std::string::npos && text.find("\"nel_class\":\"mesh\"") != std::string::npos)
			sample = samples[i];
	}
	if (sample.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR has no glTF of the converter with a mesh node up to 3 MB";
	const std::string model = copyConverterFile(sample, m_Project.graphics() + "/beside");
	const std::string sidecar = m_Project.write("beside/" + NLMISC::CFile::getFilename(sidecarPathOf(model)), "{\"nodes\":[{\"name\":\"X\"},{\"name\":\"X\"}]}");
	CSession session;
	CDocument *doc = open(session, model, true);
	ASSERT_TRUE(doc);
	bool saved = false;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		if (saved || !nodePropApplies(*doc->sceneNode(id), LodDistMax) || !doc->canEditNodeProp(id, LodDistMax))
			continue;
		QString error;
		const float value = doc->nodeProps(id)->value(LodDistMax).asFloat() + 10.f;
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, id), LodDistMax, CPropValue::fromFloat(value), 0, &error)) << error.toStdString();
		ASSERT_TRUE(savedOk(doc));
		saved = true;
	}
	EXPECT_TRUE(saved) << "no node of " << sample << " takes Dist Max";
	EXPECT_EQ("{\"nodes\":[{\"name\":\"X\"},{\"name\":\"X\"}]}", fileText(sidecar));
}

// Two nodes whose names differ only by letter case cannot both have an entry in a sidecar, which the export refuses as
// ambiguous: the edit of one is refused while the other has an entry or gets one from the document, with both names
TEST_F(CUTMtledDocModelNodeProps, TwoNodesWhoseNamesDifferOnlyByLetterCaseShareNoSidecar)
{
	const CPreferredStorage inSidecar(false);
	std::vector<int> meshMaterials(2, 0);
	const std::string model = m_Project.write("props/cases.gltf", gltfText("{\"name\":\"Bone\",\"mesh\":0},{\"name\":\"bone\",\"mesh\":1}", "{\"name\":\"Wood\"}", meshMaterials, "0,1"));
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_FALSE(doc->metadataStorage().InFile);
	const TSceneNodeId upper = nodeNamed(doc, "Bone"), lower = nodeNamed(doc, "bone");
	ASSERT_NE(NoSceneNode, upper);
	ASSERT_NE(NoSceneNode, lower);
	QString why;
	EXPECT_TRUE(doc->canEditNodeProp(lower, LodDistMax, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, upper), LodDistMax, CPropValue::fromFloat(150.f), 0, &why)) << why.toStdString();
	EXPECT_FALSE(doc->canEditNodeProp(lower, LodDistMax, &why));
	EXPECT_TRUE(why.contains("'bone' and 'Bone' differ only by letter case")) << why.toStdString();
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, lower), LodDistMax, CPropValue::fromFloat(160.f), 0, &why));
	EXPECT_TRUE(why.contains("Give one of the two nodes another name")) << why.toStdString();
	doc->undoStack()->undo();
	EXPECT_TRUE(doc->canEditNodeProp(lower, LodDistMax, &why)) << why.toStdString();
	// saved: the entry in the sidecar refuses it now
	doc->undoStack()->redo();
	ASSERT_TRUE(savedOk(doc));
	CNodeProperties read;
	EXPECT_TRUE(sidecarRead(sidecarPathOf(model), "Bone", read));
	EXPECT_FALSE(doc->canEditNodeProp(lower, LodDistMax, &why));
	EXPECT_TRUE(why.contains("'bone' and 'Bone' differ only by letter case")) << why.toStdString();
}

// One edit of both nodes: each takes the edit alone while the other has no entry, so the two together are refused at the
// edit, with both names, and nothing changes (a save would refuse everything then). A node whose every row is taken out
// again loses its entry at the save, so its twin takes an edit before that save, and one save writes both
TEST_F(CUTMtledDocModelNodeProps, TwoNodesWhoseNamesDifferOnlyByLetterCaseAreNotEditedTogether)
{
	const CPreferredStorage inSidecar(false);
	std::vector<int> meshMaterials(2, 0);
	const std::string model = m_Project.write("props/cases2.gltf", gltfText("{\"name\":\"Bone\",\"mesh\":0},{\"name\":\"bone\",\"mesh\":1}", "{\"name\":\"Wood\"}", meshMaterials, "0,1"));
	const std::string sidecar = sidecarPathOf(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	ASSERT_FALSE(doc->metadataStorage().InFile);
	const TSceneNodeId upper = nodeNamed(doc, "Bone"), lower = nodeNamed(doc, "bone");
	ASSERT_NE(NoSceneNode, upper);
	ASSERT_NE(NoSceneNode, lower);
	std::vector<TSceneNodeId> both;
	both.push_back(upper);
	both.push_back(lower);
	QString why;
	EXPECT_TRUE(doc->canEditNodeProp(upper, LodDistMax, &why)) << why.toStdString();
	EXPECT_TRUE(doc->canEditNodeProp(lower, LodDistMax, &why)) << why.toStdString();
	const CPropValue far = CPropValue::fromFloat(150.f);
	EXPECT_FALSE(doc->checkNodePropEdit(both, LodDistMax, &far, &why));
	EXPECT_TRUE(why.contains("'Bone' and 'bone' differ only by letter case") && why.contains("on one of them alone")) << why.toStdString();
	EXPECT_FALSE(doc->setNodeProp(both, LodDistMax, far, 0, &why));
	EXPECT_FALSE(doc->isDirty());
	EXPECT_FALSE(doc->nodeProps(upper)->state(LodDistMax).Stored);
	EXPECT_FALSE(doc->nodeProps(lower)->state(LodDistMax).Stored);
	// taking the row out of both stores nothing: no refusal
	EXPECT_TRUE(doc->checkNodePropEdit(both, LodDistMax, nullptr, &why)) << why.toStdString();

	// 'bone' alone, saved: it has the entry
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, lower), LodDistMax, far, 0, &why)) << why.toStdString();
	ASSERT_TRUE(savedOk(doc));
	EXPECT_NE(std::string::npos, fileText(sidecar).find("\"name\": \"bone\""));
	EXPECT_FALSE(doc->canEditNodeProp(upper, LodDistMax, &why));
	// its row taken out again: the save will drop its entry, so 'Bone' takes the edit now, and the save writes both changes
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, lower), LodDistMax, &why)) << why.toStdString();
	EXPECT_TRUE(doc->canEditNodeProp(upper, LodDistMax, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, upper), LodDistMax, CPropValue::fromFloat(160.f), 0, &why)) << why.toStdString();
	ASSERT_TRUE(savedOk(doc));
	const std::string text = fileText(sidecar);
	EXPECT_NE(std::string::npos, text.find("\"name\": \"Bone\"")) << text;
	EXPECT_EQ(std::string::npos, text.find("\"name\": \"bone\"")) << text;
	CNodeProperties read;
	EXPECT_TRUE(sidecarRead(sidecar, "Bone", read));
	// and 'bone' is the one that is refused now
	EXPECT_FALSE(doc->canEditNodeProp(lower, LodDistMax, &why));
	EXPECT_TRUE(why.contains("'bone' and 'Bone' differ only by letter case")) << why.toStdString();
}

// A sidecar with two entries of one name (its node part cannot be used, and a save keeps the entries as they are): the
// numbers of the entries are held against each other in their order, the first with the first. Two entries with
// different numbers a float holds refuse no save of a material; a number of the second entry that the save would change
// refuses it, with its place
TEST_F(CUTMtledDocModelNodeProps, TheEntriesOfARepeatedNameAreComparedInTheirOrder)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/twice.gltf");
	const std::string sidecar = sidecarPathOf(model);
	const auto sidecarWith = [&](const std::string &second) {
		m_Project.write("props/twice.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_props\":"
		                                        "{\"lod.dist_max\":10}}},{\"name\":\"A\",\"extras\":"
		        + second + "}]}");
	};
	const auto editWood = [&](CDocument *doc, QString &error) {
		TNodeId wood = NoNode;
		for (TNodeId id : doc->topLevel())
		{
			if (doc->node(id) && doc->node(id)->name() == "Wood")
				wood = id;
		}
		if (wood == NoNode)
			return false;
		return doc->setParam(wood, NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(true), 0, &error);
	};
	{
		// another number at the same place in the second entry: the save of a material goes through, the entries stay
		sidecarWith("{\"nel_props\":{\"lod.dist_max\":20}}");
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		const std::string text = fileText(sidecar);
		EXPECT_NE(std::string::npos, text.find("\"lod.dist_max\": 10")) << text;
		EXPECT_NE(std::string::npos, text.find("\"lod.dist_max\": 20")) << text;
	}
	{
		// a number only the second entry has, which a float does not hold: refused, with its place
		sidecarWith("{\"other_tool\":{\"fine\":0.1}}");
		const std::string before = fileText(sidecar);
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_NE(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error));
		EXPECT_TRUE(error.contains("holds 0.1 in") && error.contains("extras.other_tool.fine of the entry of the node 'A'")) << error.toStdString();
		EXPECT_TRUE(fileText(sidecar) == before) << "the sidecar after a refused save";
	}
}

// The entry of a material in a sidecar holds what other tools put there beside the NeL data, and the writer keeps it: a
// number of theirs that a save would write otherwise (the sidecar is written at the precision of a float) refuses the
// save, with its place, as a number outside the materials does; what the writer owns of the entry is written as it is
TEST_F(CUTMtledDocModelNodeProps, ASidecarIsNotSavedWhenANumberOfAnotherToolInAMaterialEntryWouldChange)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/matnumbers.gltf");
	const std::string sidecar = sidecarPathOf(model);
	const auto sidecarWith = [&](const std::string &extrasOfWood) {
		m_Project.write("props/matnumbers.nel.gltf",
		    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Wood\",\"pbrMetallicRoughness\":{\"metallicFactor\":0.1},\"extras\":" + extrasOfWood + "}]}");
	};
	const auto editWood = [&](CDocument *doc, QString &error) {
		TNodeId wood = NoNode;
		for (TNodeId id : doc->topLevel())
		{
			if (doc->node(id) && doc->node(id)->name() == "Wood")
				wood = id;
		}
		return wood != NoNode && doc->setParam(wood, NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(true), 0, &error);
	};
	{
		sidecarWith("{\"other_tool\":{\"fine\":0.1}}");
		const std::string before = fileText(sidecar);
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_NE(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error));
		EXPECT_TRUE(error.contains("holds 0.1 in") && error.contains("extras.other_tool.fine of the entry of the material 'Wood'")) << error.toStdString();
		EXPECT_TRUE(fileText(sidecar) == before) << "the sidecar after a refused save";
		EXPECT_TRUE(doc->isDirty());
	}
	{
		// numbers a float holds: saved, and the factor the writer owns (0.1 above) is no number of another tool
		sidecarWith("{\"other_tool\":{\"fine\":0.5,\"count\":7}}");
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		const std::string text = fileText(sidecar);
		EXPECT_NE(std::string::npos, text.find("\"fine\": 0.5")) << text;
		EXPECT_NE(std::string::npos, text.find("\"count\": 7")) << text;
	}
}

// The writer of a sidecar writes the entry of a material again from the material when the save writes that material.
// Every other entry (of no material of the model, of a material whose entry the save keeps as it is) is written again as
// it was read, at the precision of a float: there the members the writer owns elsewhere (the alpha cutoff, the factors of
// the PBR view, the nel_* keys) are numbers of the file like any other, and one a save would write otherwise refuses the
// save, with its place
TEST_F(CUTMtledDocModelNodeProps, ASidecarIsNotSavedWhenANumberOfAnEntryThatIsKeptAsItIsWouldChange)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = threeNodes("props/keptnumbers.gltf");
	const std::string sidecar = sidecarPathOf(model);
	const auto sidecarWith = [&](const std::string &entries) {
		m_Project.write("props/keptnumbers.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + entries + "]}");
	};
	const auto editWood = [&](CDocument *doc, QString &error) {
		TNodeId wood = NoNode;
		for (TNodeId id : doc->topLevel())
		{
			if (doc->node(id) && doc->node(id)->name() == "Wood")
				wood = id;
		}
		return wood != NoNode && doc->setParam(wood, NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(true), 0, &error);
	};
	{
		// an entry of no material of the model, with a cutoff no float holds: the save of Wood would write it as 0.330000013
		sidecarWith("{\"name\":\"Wood\",\"alphaCutoff\":0.33},{\"name\":\"Stone\",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.33}");
		const std::string before = fileText(sidecar);
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_NE(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error));
		EXPECT_TRUE(error.contains("holds 0.33 in") && error.contains("alphaCutoff of the entry of the material 'Stone'")) << error.toStdString();
		EXPECT_TRUE(error.contains("Change that number in the sidecar")) << "the remedy: " << error.toStdString();
		EXPECT_TRUE(fileText(sidecar) == before) << "the sidecar after a refused save";
		EXPECT_TRUE(doc->isDirty());
	}
	{
		// the same cutoff in the entry of the material the save writes is the writer's own: written from the material
		sidecarWith("{\"name\":\"Wood\",\"alphaCutoff\":0.33},{\"name\":\"Stone\",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.5,"
		            "\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.5,0.25,1,1]}}");
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		QString error;
		ASSERT_TRUE(editWood(doc, error)) << error.toStdString();
		EXPECT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		const std::string text = fileText(sidecar);
		EXPECT_NE(std::string::npos, text.find("\"alphaCutoff\": 0.5")) << "the entry kept as it is: " << text;
	}
}

namespace {

/// A model with a skeleton: Hips the root by its NeL data in the file, Spine and Arm under it; Prop beside it and Body a mesh
std::string skeletonModel(const CScratchProject &project, const std::string &rel)
{
	std::vector<int> meshMaterials(1, 0);
	return project.write(rel, gltfText("{\"name\":\"Hips\",\"children\":[1,2],\"extras\":{\"nel_props\":{\"skeleton.root\":true}}},{\"name\":\"Spine\"},"
	                                   "{\"name\":\"Arm\"},{\"name\":\"Body\",\"mesh\":0},{\"name\":\"Prop\"}",
	                              "{\"name\":\"Wood\"}", meshMaterials, "0,3,4"));
}

} // namespace

// One root of a skeleton: a node made the root while another is, in the model file or in its sidecar, is refused at the edit
// with the root named, and several made the root at once too; the root moved is saved into the two files, which give one
TEST_F(CUTMtledDocModelNodeProps, ASecondRootOfTheSkeletonIsRefusedAtTheEdit)
{
	const CPreferredStorage inSidecar(false);
	const std::string model = skeletonModel(m_Project, "props/roots.gltf");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	const TSceneNodeId hips = nodeNamed(doc, "Hips"), spine = nodeNamed(doc, "Spine"), arm = nodeNamed(doc, "Arm");
	ASSERT_TRUE(doc->nodeProps(hips)->value(SkeletonRoot).asBool());
	const CPropValue on = CPropValue::fromBool(true);
	QString why, checked;
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, spine), SkeletonRoot, on, 0, &why));
	EXPECT_TRUE(why.contains("'Hips' is the root of the skeleton already")) << why.toStdString();
	EXPECT_FALSE(doc->checkNodePropEdit(std::vector<TSceneNodeId>(1, spine), SkeletonRoot, &on, &checked));
	EXPECT_EQ(why.toStdString(), checked.toStdString());
	// the root set again where it is changes nothing and is taken
	EXPECT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, hips), SkeletonRoot, on, 0, &why)) << why.toStdString();
	// the root taken off Hips: one other node takes it, two at once do not
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, hips), SkeletonRoot, &why)) << why.toStdString();
	std::vector<TSceneNodeId> both;
	both.push_back(spine);
	both.push_back(arm);
	EXPECT_FALSE(doc->setNodeProp(both, SkeletonRoot, on, 0, &why));
	EXPECT_TRUE(why.contains("A skeleton has one root")) << why.toStdString();
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, spine), SkeletonRoot, on, 0, &why)) << why.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&why)) << why.toStdString();
	ASSERT_TRUE(savedOk(doc));
	CNodeProperties read;
	ASSERT_TRUE(sidecarRead(sidecarPathOf(model), "Spine", read));
	EXPECT_TRUE(read.HasSkeletonRoot && read.SkeletonRoot);
	ASSERT_TRUE(modelRead(model, "Hips", read));
	EXPECT_FALSE(read.SkeletonRoot);
}

// The notes of a model that is no glTF saved from a .max file: a node with an instance name is in nothing its export writes,
// and the rows of a bone count on the nodes of the skeleton alone (its root, flagged, else the node named Bip01, and the nodes
// under it)
TEST_F(CUTMtledDocModelNodeProps, TheNotesOfAModelFileSayWhatItsExportMakesOfARow)
{
	const CPreferredStorage inFile(true);
	const std::string model = skeletonModel(m_Project, "props/notes.gltf");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc);
	const TSceneNodeId hips = nodeNamed(doc, "Hips"), spine = nodeNamed(doc, "Spine"), body = nodeNamed(doc, "Body"), prop = nodeNamed(doc, "Prop");
	EXPECT_TRUE(doc->nodePropNote(body, InstanceName).contains("writes no instance group")) << doc->nodePropNote(body, InstanceName).toStdString();
	EXPECT_TRUE(doc->nodePropNote(hips, BoneUnheritScale).isEmpty()) << doc->nodePropNote(hips, BoneUnheritScale).toStdString();
	EXPECT_TRUE(doc->nodePropNote(spine, BoneLodDistance).isEmpty()) << doc->nodePropNote(spine, BoneLodDistance).toStdString();
	const QString beside = doc->nodePropNote(prop, BoneUnheritScale);
	EXPECT_TRUE(beside.contains("'Hips' and the nodes under it. 'Prop' is not one of them")) << beside.toStdString();
	// without a root among the nodes of the tree no note: the root of the scene of the import may be the root of the skeleton
	QString error;
	ASSERT_TRUE(doc->resetNodeProp(std::vector<TSceneNodeId>(1, hips), SkeletonRoot, &error)) << error.toStdString();
	EXPECT_TRUE(doc->nodePropNote(prop, BoneLodDistance).isEmpty()) << doc->nodePropNote(prop, BoneLodDistance).toStdString();
}

// What cannot be stored is refused with the reason, at the edit: two nodes of one name in a sidecar, a node that has
// properties in both files
TEST_F(CUTMtledDocModelNodeProps, WhatCannotBeStoredIsRefusedAtTheEdit)
{
	std::vector<int> meshMaterials(2, 0);
	// two nodes of one name: a sidecar would give the properties to both
	{
		const CPreferredStorage inSidecar(false);
		const std::string model = m_Project.write("props/twins.gltf",
		    gltfText("{\"name\":\"Twin\",\"mesh\":0},{\"name\":\"Twin\",\"mesh\":1},{\"name\":\"Top\",\"children\":[0,1]},{\"name\":\"Beside\"}", "{\"name\":\"Wood\"}",
		        meshMaterials, "2,3"));
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		const TSceneNodeId twin = nodeNamed(doc, "Twin");
		ASSERT_NE(NoSceneNode, twin);
		QString why;
		EXPECT_FALSE(doc->canEditNodeProp(twin, DontExport, &why));
		EXPECT_TRUE(why.contains("2 nodes of the model are named 'Twin'")) << why.toStdString();
		EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, twin), DontExport, CPropValue::fromBool(true), 0, &why));
		EXPECT_TRUE(doc->canEditNodeProp(nodeNamed(doc, "Top"), SkeletonRoot, &why)) << why.toStdString();
		// in the file itself a node is known by its place
		ASSERT_TRUE(doc->setMetadataStorage(true, &why)) << why.toStdString();
		EXPECT_TRUE(doc->canEditNodeProp(twin, DontExport, &why)) << why.toStdString();
	}
	// properties in both files
	{
		const CPreferredStorage inSidecar(false);
		const std::string model = threeNodes("props/both.gltf", "{\"nel_props\":{\"collision.mesh\":true}}");
		m_Project.write("props/both.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_shape\":true}}]}");
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc);
		const TSceneNodeId a = nodeNamed(doc, "A");
		QString why;
		EXPECT_FALSE(doc->canEditNodeProp(a, DontExport, &why));
		EXPECT_TRUE(why.contains("both hold NeL properties of 'A'")) << why.toStdString();
		EXPECT_TRUE(doc->canEditNodeProp(nodeNamed(doc, "B"), DontExport, &why)) << why.toStdString();
	}
}

// A node of a model file takes no other name: the model binds its nodes to their NeL data by their names, and a glTF saved
// from a .max file binds to them so what it holds of the export of that file. The question whether the node takes a name, the
// check and the rename say why, in the words of an artist, and nothing changes
TEST_F(CUTMtledDocModelNodeProps, ANodeOfAModelFileIsNotRenamed)
{
	const auto refused = [](CDocument *doc, TSceneNodeId id, const char *says) {
		QString why, checked, renamed;
		EXPECT_FALSE(doc->canRenameSceneNode(id, &why));
		EXPECT_TRUE(why.contains(QString::fromUtf8(says))) << why.toStdString();
		EXPECT_FALSE(doc->checkSceneNodeRename(id, "renamed_by_the_test", &checked));
		EXPECT_FALSE(doc->renameSceneNode(id, "renamed_by_the_test", &renamed));
		EXPECT_EQ(why.toStdString(), checked.toStdString());
		EXPECT_EQ(why.toStdString(), renamed.toStdString());
		EXPECT_NE("renamed_by_the_test", toUtf8(doc->sceneNode(id)->Name));
		EXPECT_EQ(0, doc->undoStack()->count());
	};
	{
		CSession session;
		CDocument *doc = open(session, threeNodes("props/names.gltf"));
		ASSERT_TRUE(doc);
		const TSceneNodeId a = nodeNamed(doc, "A");
		ASSERT_NE(NoSceneNode, a);
		refused(doc, a, "rename the node in the tool the model is made with");
		session.close(doc);
	}
	// the smallest glTF of the converter with a mesh node
	const std::vector<std::string> samples = converterSamples(3000000);
	std::string sample;
	for (size_t i = 0; i < samples.size() && sample.empty(); ++i)
		if (fileText(samples[i]).find("\"nel_class\":\"mesh\"") != std::string::npos)
			sample = samples[i];
	if (sample.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR has no glTF of the .max converter with a mesh node up to 3 MB: the case of a glTF saved from a .max file is "
		                "not run";
	const std::string model = copyConverterFile(sample, m_Project.graphics() + "/converted/names");
	CSession session;
	CDocument *doc = open(session, model, true);
	ASSERT_TRUE(doc);
	ASSERT_FALSE(doc->sceneNodeIds().empty()) << sample;
	refused(doc, doc->sceneNodeIds()[0], "Rename the node in the .max file and save that as glTF again");
	session.close(doc);
}

#endif /* NL_MTLED_WITH_ASSIMP */

/* end of file */
