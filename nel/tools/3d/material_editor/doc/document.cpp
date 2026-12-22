/**
 * \file document.cpp
 * \brief See document.h.
 * \author Jan Boon (Kaetemi)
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

#include "document.h"
#include "doc/path_text.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUndoStack>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/water_shape.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <functional>
#include <thread>

#include "backend.h"
#include "commands.h"
#include "param_diff.h"
#include "session.h"
#include "sidecar.h"
#include "texture_resolver.h"
#include "water_preview.h"

#include "../../nel_material/material_build.h"
#include "../../nel_material/material_catalogue.h"
#include "../../pipeline_max_export_common/tool_contracts.h"

using namespace NLMTL;

namespace NLMTLDOC {

namespace {

QString keyName(const CParamKey &key)
{
	return fromUtf8(NLMTL::paramKeyName(key));
}

/// The name of an edit of one key, as Edit > Undo shows it ("Undo Diffuse color"): the label of
/// its control with what heads its row, "color" for a color, the rollout of a combiner stage.
QString keyLabel(const CParamKey &key)
{
	return fromUtf8(paramLabel(key));
}

/// The same for a key of a material: the parameters of a Standard material hold its Diffuse map in texture slot 1
/// and its Specular map in texture slot 2, and an edit of one is named after the map ("Undo Diffuse map",
/// "U Tiling of the Diffuse map").
QString keyLabelOf(const CMaterialNode *node, const CParamKey &key)
{
	const std::string map = node && node->kind() == NodeStandard ? standardMapLabel(key) : std::string();
	return map.empty() ? keyLabel(key) : fromUtf8(map);
}

/// The texture of a stage with its files given by the resolver (copies; the material's own textures
/// are shared with its source).
NL3D::ITexture *retargeted(NL3D::ITexture *texture, const ITextureResolver &resolver)
{
	if (!texture)
		return nullptr;
	if (NL3D::CTextureFile *tf = dynamic_cast<NL3D::CTextureFile *>(texture))
	{
		NL3D::CTextureFile *copy = new NL3D::CTextureFile(*tf);
		copy->setFileName(resolver.textureFileName(tf->getFileName()));
		return copy;
	}
	if (NL3D::CTextureMultiFile *tm = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
	{
		NL3D::CTextureMultiFile *copy = new NL3D::CTextureMultiFile(*tm);
		for (uint i = 0; i < tm->getNumFileName(); ++i)
			if (!tm->getFileName(i).empty())
				copy->setFileName(i, resolver.textureFileName(tm->getFileName(i)).c_str());
		return copy;
	}
	if (NL3D::CTextureCube *tc = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		NL3D::CTextureCube *copy = new NL3D::CTextureCube(*tc);
		for (uint f = 0; f < 6; ++f)
			copy->setTexture((NL3D::CTextureCube::TFace)f, retargeted(tc->getTexture((NL3D::CTextureCube::TFace)f), resolver));
		return copy;
	}
	return texture;
}

bool containsError(const std::vector<std::string> &list, const std::string &error)
{
	return std::find(list.begin(), list.end(), error) != list.end();
}

} // namespace

/// A load in a thread of its own (startBackgroundLoad).
struct CDocument::SLoadJob
{
	SLoadContext Context;
	SLoadResult Result;
	bool Ok;
	std::thread Thread;

	SLoadJob()
	    : Ok(false)
	{
	}
};

CDocument::CDocument(CSession *session, const QString &path, TDocumentKind kind, std::unique_ptr<IBackend> backend)
    : QObject(session)
    , m_Session(session)
    , m_Path(path)
    , m_Kind(kind)
    , m_Backend(std::move(backend))
    , m_LoadState(LoadNone)
    , m_LastId(0)
    , m_TopLevelFromNodes(false)
    , m_CurrentMaterial(NoNode)
    , m_UndoStack(new QUndoStack(this))
    , m_LastInteraction(0)
    , m_RebuildTimer(new QTimer(this))
    , m_WaitingForBuild(false)
    , m_Reloading(false)
    , m_Closed(false)
{
	if (m_Backend)
		m_Capabilities = m_Backend->capabilities();
	if (kind == DocumentAssimp)
		m_SidecarPath = fromUtf8(sidecarPathOf(toUtf8(path)));
	connect(m_UndoStack, &QUndoStack::cleanChanged, this, [this](bool clean) { emit dirtyChanged(!clean); });
	m_RebuildTimer->setSingleShot(true);
	m_RebuildTimer->setInterval(0);
	connect(m_RebuildTimer, &QTimer::timeout, this, &CDocument::runScheduledRebuild);
}

CDocument::~CDocument()
{
	// a load in the background uses the backend: it ends first, and what waited for the shared build
	// it held may run
	const bool running = m_Job && m_Job->Thread.joinable();
	waitForLoadThread();
	if (running && m_Session)
		m_Session->sharedBuildReleased();
	// The commands refer to the document
	m_UndoStack->clear();
}

void CDocument::waitForLoadThread()
{
	if (m_Job && m_Job->Thread.joinable())
		m_Job->Thread.join();
}

bool CDocument::loadThreadRunning() const
{
	return m_Job && m_Job->Thread.joinable();
}

void CDocument::markClosed()
{
	m_Closed = true;
	// no edit of it is undone any more; the rebuilds it scheduled do not run
	m_UndoStack->clear();
	m_PendingRebuild.clear();
	m_PendingSceneRebuild.clear();
	m_PendingPropRebuild.clear();
	m_RebuildTimer->stop();
}

QString CDocument::lastMessage() const
{
	for (size_t i = m_Messages.size(); i > 0; --i)
		if (m_Messages[i - 1].Severity == SeverityError)
			return m_Messages[i - 1].Text;
	return m_Messages.empty() ? QString() : m_Messages.back().Text;
}

// ---------------------------------------------------------------------------------------------
// The tree

std::vector<TNodeId> CDocument::nodeIds() const
{
	std::vector<TNodeId> ids;
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		ids.push_back(it->first);
	return ids;
}

const CMaterialNode *CDocument::node(TNodeId id) const
{
	std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.find(id);
	return it != m_Nodes.end() ? &it->second : nullptr;
}

CMaterialNode *CDocument::mutableNode(TNodeId id)
{
	std::map<TNodeId, CMaterialNode>::iterator it = m_Nodes.find(id);
	return it != m_Nodes.end() ? &it->second : nullptr;
}

std::vector<TNodeId> CDocument::parents(TNodeId id) const
{
	std::vector<TNodeId> result;
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.kind() != NodeMultiSub)
			continue;
		const std::vector<SSubSlot> &subSlots = it->second.subSlots();
		for (size_t i = 0; i < subSlots.size(); ++i)
		{
			if (subSlots[i].Child == id)
			{
				result.push_back(it->first);
				break;
			}
		}
	}
	return result;
}

bool CDocument::canEdit(TNodeId id, QString *reason) const
{
	QString why;
	const CMaterialNode *n = node(id);
	if (m_Reloading)
		why = "The file is being loaded again: it takes edits when the load is done.";
	else if (m_LoadState != LoadLoaded)
		why = "The file is not loaded.";
	else if (readOnly())
		why = readOnlyReason();
	else if (!n)
		why = QString("There is no material %1 in the document.").arg(id);
	else if (!n->readOnlyReason().isEmpty())
		why = n->readOnlyReason();
	else if (n->kind() == NodeMultiSub)
		why = "A Multi/Sub-Object has no parameters of its own: select one of its sub-materials.";
	else if (n->kind() == NodeStandard && !m_Capabilities.CanEditStandard)
		why = "A material of another class than the NeL Material is shown read-only.";
	else if (n->kind() == NodeUnsupported)
		why = "The material cannot be read.";
	else if (m_Backend && !m_Backend->canEditMaterial(*this, id, &why) && why.isEmpty())
		why = "The material cannot be written back into the file.";
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::paramRange(TNodeId id, const CParamKey &key, float &minimum, float &maximum) const
{
	bool has = false;
	if (key.isStandardField())
	{
		// (a switch: no range)
		return false;
	}
	else if (key.isTexField())
	{
		const CTexFieldInfo &info = texFieldInfo(key.Field);
		has = info.HasRange;
		minimum = info.RangeMin;
		maximum = info.RangeMax;
	}
	else
	{
		const CParamInfo &info = paramInfo(key.Param);
		has = info.HasRange && !info.isDropDown();
		minimum = info.RangeMin;
		maximum = info.RangeMax;
	}
	if (m_Backend && m_Backend->paramRange(*this, id, key, minimum, maximum))
		has = true;
	return has;
}

bool CDocument::canEditParam(TNodeId id, const CParamKey &key, QString *reason) const
{
	if (!canEdit(id, reason))
		return false;
	QString why;
	if (key.isStandardField())
	{
		// a value of a material that is no NeL Material: whether the file takes it is the backend's to say
		if ((uint)key.Standard >= (uint)NumStandardFields)
			why = "Unknown parameter.";
		else if (node(id)->params().Kind == MaterialNel)
			why = QString("%1 is a setting of a Standard material, which a NeL Material does not have.").arg(keyLabel(key));
		else if (!(m_Backend && m_Backend->canEditParam(*this, id, key, &why)) && why.isEmpty())
			why = QString("%1 cannot be written back into the file.").arg(keyLabel(key));
	}
	else if ((uint)key.Param >= (uint)ParamCount)
	{
		why = "Unknown parameter.";
	}
	else
	{
		const CParamInfo &info = paramInfo(key.Param);
		const CMaterialParams &params = node(id)->params();
		if (key.isTexField() && info.Type != ParamTexMap)
			why = QString("%1 is not a texmap parameter.").arg(fromUtf8(info.Name));
		else if (!key.isTexField() && info.Type == ParamTexMap)
			why = QString("%1 is a texmap: edit one of its fields.").arg(fromUtf8(info.Name));
		else if (key.isTexField() && (uint)key.Field >= (uint)NumTexFields)
			why = "Unknown texmap field.";
		else if (key.isTexField() && texFieldInfo(key.Field).ReadOnly)
			why = QString("%1 is read from the file only.").arg(keyLabelOf(node(id), key));
		else if (info.Since > params.Version)
			why = QString("%1 came with version %2 of the NeL Material script; this material is of the older version %3 and has no such parameter.")
			          .arg(keyLabel(key), QString::number(info.Since), QString::number(params.Version));
		else if ((info.Flags & FlagDerived) != 0)
			why = QString("%1 follows the shader type: set the shader type.").arg(keyLabel(key));
		else if (!params.isConstant(key.Param) && !(m_Backend && m_Backend->writesControllerValues()))
		{
			for (size_t i = 0; i < params.Notes.size(); ++i)
				if (params.Notes[i].Param == key.Param)
					why = QString("%1 is %2; it is shown read-only.").arg(keyLabel(key), fromUtf8(params.Notes[i].Text));
		}
		// What a save can write is the backend's to say
		if (why.isEmpty() && m_Backend && !m_Backend->canEditParam(*this, id, key, &why) && why.isEmpty())
			why = QString("%1 cannot be written back into the file.").arg(keyLabelOf(node(id), key));
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

// ---------------------------------------------------------------------------------------------
// Shapes

std::vector<SMaterialPlace> CDocument::places(TNodeId id) const
{
	std::vector<SMaterialPlace> result;
	for (size_t s = 0; s < m_Shapes.size(); ++s)
		for (size_t m = 0; m < m_Shapes[s].Materials.size(); ++m)
			if (m_Shapes[s].Materials[m] == id)
				result.push_back(SMaterialPlace((int)s, (uint)m));
	return result;
}

std::vector<int> CDocument::shapesUsing(TNodeId id) const
{
	std::vector<int> result;
	for (size_t s = 0; s < m_Shapes.size(); ++s)
		if (std::find(m_Shapes[s].UsedNodes.begin(), m_Shapes[s].UsedNodes.end(), id) != m_Shapes[s].UsedNodes.end())
			result.push_back((int)s);
	return result;
}

void CDocument::scheduleRebuild(TNodeId id)
{
	m_PendingRebuild.insert(id);
	if (!m_RebuildTimer->isActive())
		m_RebuildTimer->start();
}

void CDocument::runScheduledRebuild()
{
	flushRebuild(nullptr);
}

void CDocument::retryQueuedRebuild()
{
	if (!m_WaitingForBuild)
		return;
	m_WaitingForBuild = false;
	if (rebuildPending() && !m_RebuildTimer->isActive())
		m_RebuildTimer->start();
}

bool CDocument::flushRebuild(QString *error)
{
	m_RebuildTimer->stop();
	if (!rebuildPending())
		return true;
	SRebuildRequest request;
	request.Materials.assign(m_PendingRebuild.begin(), m_PendingRebuild.end());
	request.SceneNodes.assign(m_PendingSceneRebuild.begin(), m_PendingSceneRebuild.end());
	request.NodeProps.assign(m_PendingPropRebuild.begin(), m_PendingPropRebuild.end());
	request.Renamed.assign(m_PendingRenames.begin(), m_PendingRenames.end());
	const std::vector<TNodeId> &nodes = request.Materials;
	m_PendingRebuild.clear();
	m_PendingSceneRebuild.clear();
	m_PendingPropRebuild.clear();
	m_PendingRenames.clear();
	m_WaitingForBuild = false;
	if (!m_Backend || m_LoadState != LoadLoaded)
		return true;

	// Parameters NeL stops on are never built
	QString failure;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		CMaterialNode *n = mutableNode(nodes[i]);
		if (!n || n->kind() != NodeNel)
			continue;
		CBuildOptions options;
		options.ExportLighting = false;
		std::vector<std::string> errors;
		checkBuildValues(n->params(), options, errors);
		std::vector<SProblem> problems;
		for (size_t k = 0; k < errors.size(); ++k)
			problems.push_back(SProblem(SeverityError, ProblemBuild, fromUtf8(errors[k])));
		n->setProblems(ProblemBuild, problems);
		if (!errors.empty() && failure.isEmpty())
			failure = QString("The shapes of '%1' are not built again: %2").arg(n->name(), fromUtf8(errors[0]));
	}
	SRebuildResult rebuilt;
	std::vector<TShapeUpdate> &updates = rebuilt.Updates;
	if (failure.isEmpty())
	{
		const TRebuildOutcome outcome = m_Backend->tryRebuild(*this, request, rebuilt, failure);
		if (outcome == RebuildBusy)
		{
			// another document's load holds the shared build: the rebuild waits for its end, and the view
			// shows the shapes as they are meanwhile (the window never waits for the load)
			m_PendingRebuild.insert(nodes.begin(), nodes.end());
			m_PendingSceneRebuild.insert(request.SceneNodes.begin(), request.SceneNodes.end());
			m_PendingPropRebuild.insert(request.NodeProps.begin(), request.NodeProps.end());
			m_PendingRenames.insert(request.Renamed.begin(), request.Renamed.end());
			m_WaitingForBuild = true;
			if (error)
				*error = failure;
			return false;
		}
		if (outcome == RebuildFailed && failure.isEmpty())
			failure = "The shapes cannot be built again.";
		// (the scene of the view may have been left apart from the file by a structural edit)
		refreshStructureError();
	}
	if (!failure.isEmpty())
	{
		// the shapes of assigned nodes are built when the next rebuild runs (the edit that corrects a value,
		// a save that makes the file give the import what it lacked), so the document's assignment is not
		// lost for the view
		m_PendingSceneRebuild.insert(request.SceneNodes.begin(), request.SceneNodes.end());
		// and what the export makes of the nodes whose properties or names changed is read with it
		m_PendingPropRebuild.insert(request.NodeProps.begin(), request.NodeProps.end());
		m_PendingRenames.insert(request.Renamed.begin(), request.Renamed.end());
		if (error)
			*error = failure;
		emit rebuildFailed(failure);
		return false;
	}
	// a Standard material is built by the backend from the values the rebuild gave it: what shows it follows now
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		const CMaterialNode *n = node(nodes[i]);
		if (!n || n->kind() != NodeStandard)
			continue;
		mutableNode(nodes[i])->bumpRevision();
		SMaterialChange change;
		change.Node = nodes[i];
		change.Rebuild = RebuildMaterial;
		emit materialChanged(change);
	}
	QList<int> indices;
	for (size_t i = 0; i < updates.size(); ++i)
	{
		const int index = updates[i].first;
		if (index < 0 || index >= (int)m_Shapes.size())
			continue;
		const uint32 revision = m_Shapes[index].Revision;
		m_Shapes[index] = updates[i].second;
		m_Shapes[index].Revision = revision + 1;
		indices.append(index);
	}
	// the shapes of nodes that had none (a node a changed property gives a shape of its own)
	for (const SDocShape &shape : rebuilt.NewShapes)
	{
		indices.append((int)m_Shapes.size());
		m_Shapes.push_back(shape);
	}
	// what the export makes of the nodes whose properties changed
	QList<quint32> described;
	for (const SSceneNode &now : rebuilt.SceneNodes)
	{
		std::map<TSceneNodeId, SSceneNode>::iterator it = m_SceneNodes.find(now.Id);
		if (it == m_SceneNodes.end())
			continue;
		SSceneNode &n = it->second;
		n.Export = now.Export;
		n.ExportText = now.ExportText;
		n.ExportLabel = now.ExportLabel;
		n.LodOf = now.LodOf;
		n.Lod = now.Lod;
		n.InstanceGroup = now.InstanceGroup;
		n.ShapeProcess = now.ShapeProcess;
		n.PropKinds = now.PropKinds;
		n.Shapes = now.Shapes;
		// the markers the view draws on it, as the markers of the scene are read again (sceneHelpersChanged): the cells of the patch of a
		// brick follow the zones, a level and a name of a LOD list that names no node or several the edit of the list, a bone scale
		// reference and a radial pivot the rename of the node they name
		n.Helpers = now.Helpers;
		n.HelperProblems = now.HelperProblems;
		described.append(now.Id);
	}
	// the zones of the patch nodes as the zone export makes them now (the name of a patch changed)
	if (rebuilt.ZonesRead)
	{
		m_Zones = rebuilt.Zones;
		m_LigoCells = rebuilt.LigoCells;
	}
	bool topChanged = false;
	if (!described.isEmpty() && m_TopLevelFromNodes)
	{
		// the materials of the nodes the shape process considers are the top level: a node flagged off leaves it
		const std::vector<TNodeId> top = topLevelFromNodes();
		topChanged = top != m_TopLevel;
		m_TopLevel = top;
	}
	if (!described.isEmpty())
		emit sceneNodesChanged(described);
	if (rebuilt.ZonesRead)
		emit zonesChanged();
	if (rebuilt.HelpersChanged)
		emit sceneHelpersChanged();
	if (!indices.isEmpty())
		emit shapesRebuilt(indices);
	if (topChanged)
		emit structureChanged();
	// the lights of the file as the edited properties of its lights make them
	if (rebuilt.FileLightsChanged)
		emit fileLightsChanged();
	// what the load said of the scene, as it is now
	if (rebuilt.MessagesChanged)
	{
		for (const SProblem &replaced : rebuilt.MessagesReplaced)
		{
			std::vector<SProblem>::iterator it = std::find(m_Messages.begin(), m_Messages.end(), replaced);
			if (it != m_Messages.end())
				m_Messages.erase(it);
		}
		m_Messages.insert(m_Messages.end(), rebuilt.Messages.begin(), rebuilt.Messages.end());
		emit messagesChanged();
	}
	return true;
}

std::map<std::string, std::string> CDocument::zoneCasterTextureFiles(QStringList &missing) const
{
	std::map<std::string, std::string> files;
	missing.clear();
	if (!m_Session || !m_Session->initialised())
		return files;
	CAssetTextureResolver resolver(m_Session->assetPaths(), std::vector<std::string>());
	for (const SDocZoneCaster &caster : m_ZoneCasters)
	{
		for (const std::string &name : caster.AlphaTextures)
		{
			const std::string file = resolver.textureFileName(name);
			if (!file.empty())
				files[name] = file;
			else if (!missing.contains(QString("'%1' of '%2'").arg(fromUtf8(name), caster.Name)))
				missing << QString("'%1' of '%2'").arg(fromUtf8(name), caster.Name);
		}
	}
	return files;
}

NL3D::CAnimation *CDocument::buildDefaultAnimation(int shape) const
{
	if (!m_Backend || m_LoadState != LoadLoaded || shape < 0 || shape >= (int)m_Shapes.size() || !m_Shapes[shape].HasAnimation)
		return nullptr;
	return m_Backend->buildAnimation(*this, shape);
}

// ---------------------------------------------------------------------------------------------
// Materials for the view

namespace {

/// Where the textures of a model are looked for by their names, for what is said of one that is not found
class CTextureLookup
{
public:
	/// besideModel: the folder of the model is looked in too (a generic model)
	CTextureLookup(CSession &session, const QString &model, bool besideModel)
	    : m_Folders(session.workspaceFolders())
	    , m_Graphics(session.graphics())
	    , m_Model(model)
	    , m_BesideModel(besideModel)
	{
	}
	/// "no file of that name is in the 71 texture folders of the build workspace", or why there is no folder to look in
	QString notFound() const
	{
		const QString beside = m_BesideModel ? QString("no file of that name is beside the model, and ") : QString();
		if (!m_Folders.lookupProblem().isEmpty())
			return beside + "there is no build workspace, whose texture folders its name is looked for in";
		const QString besides = unknownInText();
		if (m_Folders.lookupFolders().isEmpty())
			return beside + "no project of the build workspace lists a texture folder to look for its name in" + besides;
		return QString("no file of that name is in %1%2%3").arg(m_Folders.lookupText(), m_BesideModel ? QString(" or beside the model") : QString(), besides);
	}
	/// What of the workspace the editor does not understand, which may name the folder; empty when it understands everything
	QString unknownInText() const
	{
		const int unknown = (int)m_Folders.lookupUnknown().size();
		return unknown == 0 ? QString()
		                    : QString(" (%1 of the workspace not understood: a texture folder may be missing)")
		                          .arg(unknown == 1 ? QString("an entry") : QString("%1 entries").arg(unknown));
	}
	/// There is a build workspace, by which it is known what the build finds
	bool known() const { return m_Folders.lookupProblem().isEmpty(); }
	/// A project of the workspace exports the folder of the model
	bool exported() const { return !m_Folders.exportingProjects(m_Model).isEmpty(); }
	/// "MapSourceDirectories of common/objects/directories.py": where a texture folder is added
	QString advice() const { return m_Folders.lookupAdvice(m_Model); }
	/// A file, from the graphics folder
	QString file(const std::string &path) const { return QString("'%1'").arg(pathInGraphics(fromUtf8(path), m_Graphics)); }
	/// The files of an ambiguity, from the graphics folder
	QString files(const NLPIPELINE::CAssetPathResult &r) const
	{
		QStringList list;
		for (const std::string &candidate : r.Candidates)
			list << file(candidate);
		return list.join(", ");
	}

private:
	CWorkspaceFolders &m_Folders;
	QString m_Graphics;
	QString m_Model;
	bool m_BesideModel;
};

/// A texture that the path rules do not find (or find by another rule than its path), in the words of an artist:
/// the file, where it was looked for, what to do; and in a few words for a line of a panel (empty where the rules' own message
/// is the text). What the rules said in full is the detail.
void plainTextureProblem(const NLPIPELINE::CAssetPathResult &r, const QString &authored, const CTextureLookup &lookup, QString &text, QString &remedy, QString &label)
{
	const QString name = QFileInfo(QString(authored).replace('\\', '/')).fileName();
	const bool path = authored.contains('/') || authored.contains('\\');
	label.clear();
	if (r.ok())
	{
		const QString found = pathInText(fromUtf8(r.Relative.empty() ? r.Path : r.Relative));
		if (r.Rule == NLPIPELINE::CAssetPathResult::RuleOtherExtension)
			text = QString("'%1' is not at the path the material stores; '%2' beside it, with another extension, is used.").arg(name, fromUtf8(NLMISC::CFile::getFilename(r.Path)));
		else if (path)
			text = QString("'%1' is not at the path the material stores; it is found by its name: '%2'.").arg(name, found);
		else
			text = QString("'%1' (the material stores its name only) is found as '%2'.").arg(name, found);
		label = r.Rule == NLPIPELINE::CAssetPathResult::RuleOtherExtension ? QString("'%1' is used").arg(fromUtf8(NLMISC::CFile::getFilename(r.Path)))
		                                                                   : QString("'%1' is found by its name").arg(name);
		remedy.clear();
		return;
	}
	switch (r.Failure)
	{
	case NLPIPELINE::CAssetPathResult::FailureAmbiguous:
		text = QString("'%1' is in several texture folders of the build workspace as files that differ, of which the build keeps one: %2.").arg(name, lookup.files(r));
		label = QString("'%1' is in several folders").arg(name);
		remedy = "Remove or rename the duplicates, or choose the texture by its path.";
		break;
	case NLPIPELINE::CAssetPathResult::FailureAmbiguousCase:
		text = QString("'%1': the graphics folder holds several entries on its path whose names differ only in letter case.").arg(name);
		label = QString("'%1' is there in several spellings").arg(name);
		remedy = "Rename them so that their names differ by more than case.";
		break;
	case NLPIPELINE::CAssetPathResult::FailureOutsideGraphics:
		text = QString("'%1' is not looked for: the material stores a path outside the graphics folder (%2).").arg(name, pathInText(authored));
		label = QString("'%1' is outside the graphics folder").arg(name);
		remedy = "Copy the file into the graphics folder and choose it again.";
		break;
	case NLPIPELINE::CAssetPathResult::FailureParentComponent:
		text = QString("'%1' is not looked for: the path the material stores goes up a folder ('..').").arg(name);
		label = QString("'%1' is not looked for").arg(name);
		remedy = "Choose the texture again.";
		break;
	case NLPIPELINE::CAssetPathResult::FailureEmpty:
		text = "The material stores no file name for it.";
		label = "no file name";
		remedy = "Choose its texture.";
		break;
	case NLPIPELINE::CAssetPathResult::FailureNotFound:
	case NLPIPELINE::CAssetPathResult::FailureUnknownPrefix:
		if (r.PathFailure == NLPIPELINE::CAssetPathResult::FailureUnknownPrefix)
			text = QString("'%1' is not found: the material stores a path the editor cannot place in the graphics folder (%2), and %3.").arg(name, pathInText(authored), lookup.notFound());
		else if (path)
			text = QString("'%1' is not found: it is not at the path the material stores (%2), and %3.").arg(name, pathInText(authored), lookup.notFound());
		else
			text = QString("'%1' is not found: the material stores its name only, and %2.").arg(name, lookup.notFound());
		label = QString("'%1' is not found").arg(name);
		remedy = QString("Choose the texture again, put the file into a texture folder, or list its folder in %1.").arg(lookup.advice());
		break;
	default:
		text = fromUtf8(r.Message);
		remedy = fromUtf8(r.Remedy);
		break;
	}
}

/// A texture the path rules find, shown from its file, of which the build has none or another one: the export writes the file
/// name alone, and the game finds what the texture folders of the build workspace give for that name. False when that is the
/// file shown, or one with the same content, and without a workspace, which would say. detail is what the rules say of the name.
bool plainUnbuiltTexture(const NLPIPELINE::CAssetPaths &paths, const NLPIPELINE::CAssetPathResult &r, const CTextureLookup &lookup, QString &text, QString &remedy, QString &label,
    QString &detail)
{
	if (!r.ok() || !lookup.known())
		return false;
	const std::string bare = NLPIPELINE::CAssetPaths::bareName(r.Authored);
	const NLPIPELINE::CAssetPathResult built = paths.findTexture(bare, nullptr);
	if (built.ok() && (built.Path == r.Path || NLMISC::CFile::thoroughFileCompare(built.Path, r.Path)))
		return false;
	const QString name = fromUtf8(bare);
	detail = fromUtf8(built.Message);
	if (built.ok())
	{
		text = QString("'%1' is shown from %2, but the game gets another file of that name: %3.").arg(name, lookup.file(r.Path), lookup.file(built.Path));
		label = QString("'%1': the game gets another file").arg(name);
		remedy = "Choose the file the game gets, or give one of the two another name.";
	}
	else if (built.Failure == NLPIPELINE::CAssetPathResult::FailureAmbiguous || built.Failure == NLPIPELINE::CAssetPathResult::FailureAmbiguousCase)
	{
		text = QString("'%1' is shown from %2, but several texture folders of the build workspace have files of that name that differ, of which the build keeps one: %3.")
		           .arg(name, lookup.file(r.Path), lookup.files(built));
		label = QString("'%1' is in several folders").arg(name);
		remedy = "Remove or rename the duplicates.";
	}
	else
	{
		text = QString("'%1' is shown from %2, but no texture folder of the build workspace has a file of that name%3: the game does not find it.")
		           .arg(name, lookup.file(r.Path), lookup.unknownInText());
		label = QString("'%1' is in no texture folder").arg(name);
		remedy = QString("Choose a texture of a texture folder, or list the folder of this one in %1.").arg(lookup.advice());
	}
	return true;
}

/// plainTextureProblem for a texture a flare names: the flare stores it, and the editor does not choose it
void plainFlareTextureProblem(const NLPIPELINE::CAssetPathResult &r, const QString &authored, const CTextureLookup &lookup, QString &text, QString &remedy)
{
	QString label;
	plainTextureProblem(r, authored, lookup, text, remedy, label);
	text.replace("the material stores", "the flare stores");
	if (r.Failure == NLPIPELINE::CAssetPathResult::FailureNotFound || r.Failure == NLPIPELINE::CAssetPathResult::FailureUnknownPrefix)
		remedy = QString("Put the file into a texture folder, or list its folder in %1.").arg(lookup.advice());
}

/// The names of the files of a texture as the exporter's build gives them: a bitmap, the sets of a multi bitmap, the faces of
/// a cube
void textureNames(NL3D::ITexture *texture, std::vector<std::string> &names)
{
	if (const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(texture))
	{
		names.push_back(file->getFileName());
	}
	else if (const NL3D::CTextureMultiFile *multi = dynamic_cast<const NL3D::CTextureMultiFile *>(texture))
	{
		for (uint i = 0; i < multi->getNumFileName(); ++i)
			names.push_back(multi->getFileName(i));
	}
	else if (NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		for (uint f = 0; f < NumCubeFaces; ++f)
			textureNames(cube->getTexture((NL3D::CTextureCube::TFace)f), names);
	}
}

/// The string the parameters of a material hold for a file the exporter's build names, by its file name alone; empty when none
/// has that name
std::string storedTexture(const CMaterialParams &params, const std::string &name)
{
	const CBaseNameResolver exported;
	for (uint s = 0; s < NumTextureSlots; ++s)
	{
		const CTextureSlot &slot = params.Slots[s];
		if (slot.Kind == TexMapBitmap && !slot.File.empty() && exported.textureFileName(slot.File) == name)
			return slot.File;
		for (uint k = 0; slot.Kind == TexMapMultiBitmap && k < NumMultiBitmapFiles; ++k)
			if (!slot.MultiFiles[k].empty() && exported.textureFileName(slot.MultiFiles[k]) == name)
				return slot.MultiFiles[k];
		for (uint k = 0; slot.Kind == TexMapCube && k < NumCubeFaces; ++k)
			if (!slot.CubeFiles[k].empty() && exported.textureFileName(slot.CubeFiles[k]) == name)
				return slot.CubeFiles[k];
	}
	return std::string();
}

/// The files of a material the exporter's path built (a Standard material), whose textures have their file names alone: found by
/// the string the material stores, as its problems and its map buttons find them, and by the name for a map its parameters do
/// not show
class CStoredTextureResolver : public ITextureResolver
{
public:
	CStoredTextureResolver(const CMaterialParams &params, const ITextureResolver &paths)
	    : m_Params(params)
	    , m_Paths(paths)
	{
	}
	std::string textureFileName(const std::string &name) const NL_OVERRIDE
	{
		const std::string stored = storedTexture(m_Params, name);
		return m_Paths.textureFileName(stored.empty() ? name : stored);
	}

private:
	const CMaterialParams &m_Params;
	const ITextureResolver &m_Paths;
};

} // namespace

namespace {

/// Why the system of a particle system shape does not load (instanciateParticleSystem: the thread of the window); empty when it
/// does
QString particleSystemError(NL3D::IShape &shape)
{
	NL3D::CParticleSystemShape *particles = dynamic_cast<NL3D::CParticleSystemShape *>(&shape);
	if (!particles)
		return QString("the shape is no particle system");
	QString error;
	std::unique_ptr<NL3D::CParticleSystem> system(instanciateParticleSystem(*particles, error));
	return system ? QString() : error;
}

/// Why the file a particle system found does not load, as a file read again that does not load is said ("does not load (...)");
/// empty when the view draws its system
QString foundFileWhy(const SDocParticleSystem &system)
{
	if (!system.Found.Shape)
		return QString("does not load (%1)").arg(system.Found.ReadError);
	if (!system.SystemError.isEmpty())
		return QString("does not load (its system does not load: %1)").arg(system.SystemError);
	return QString();
}

} // namespace

bool CDocument::rereadParticleSystems(const QStringList &files, std::vector<SParticleFileNote> &notes)
{
	bool read = false;
	bool changed = false;
	const QString goneWhy("is no longer on disk");
	const QString graphics = m_Session ? m_Session->graphics() : QString();
	// (once for a file however many nodes place it)
	QSet<QString> said;
	const auto note = [&notes, &said, &goneWhy](const QString &file, const QString &why, const QString &meanwhile, const QString &other, const QString &otherWhy) {
		if (said.contains(file.toLower()))
			return;
		said.insert(file.toLower());
		SParticleFileNote n;
		n.File = file;
		n.Why = why;
		n.Gone = why == goneWhy;
		n.Meanwhile = meanwhile;
		n.Other = other;
		n.OtherWhy = otherWhy;
		notes.push_back(n);
	};
	// the particle folders listed again, once, when a file is gone: another file of its name there is the one now
	std::unique_ptr<CParticleFiles> listed;
	for (SDocParticleSystem &system : m_ParticleSystems)
	{
		if (system.Found.File.isEmpty())
		{
			// a file of its name that appeared (the view watches the file of its name in each particle folder): looked up as at the
			// load, and read when a particle folder has it
			const QString name = fromUtf8(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)));
			bool appeared = false;
			for (const QString &file : files)
				appeared = appeared || QFileInfo(file).fileName().compare(name, Qt::CaseInsensitive) == 0;
			if (!appeared)
				continue;
			if (!listed)
				listed.reset(new CParticleFiles(particleFolders()));
			const SParticleFileLookup found = lookUpParticleFile(*listed, system.Authored);
			if (found.File.isEmpty())
				continue;
			system.Found = found;
			system.Stale.clear();
			system.SystemError = found.Shape ? particleSystemError(*found.Shape) : QString();
			++system.Revision;
			read = true;
			// (it appeared and does not load: the view draws none of it)
			const QString why = foundFileWhy(system);
			if (!why.isEmpty())
				note(found.File, why, QString("the view draws none until the file loads"), QString(), QString());
			continue;
		}
		// a file of its name that appeared in a particle folder listed before the folder of the file read (the view watches the file
		// of its name there; the file read may be one of a later folder read in place of a file gone): the file a load finds now, read
		// in its place, as a file of its name that appeared is read for a system that had none
		const QString name = fromUtf8(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)));
		bool named = false, another = false;
		for (const QString &file : files)
		{
			const bool same = QDir::cleanPath(QDir::fromNativeSeparators(file)).compare(system.Found.File, Qt::CaseInsensitive) == 0;
			named = named || same;
			another = another || (!same && QFileInfo(file).fileName().compare(name, Qt::CaseInsensitive) == 0);
		}
		if (another)
		{
			if (!listed)
				listed.reset(new CParticleFiles(particleFolders()));
			const QStringList now = listed->find(system.Authored);
			if (!now.isEmpty() && now.first().compare(system.Found.File, Qt::CaseInsensitive) != 0)
			{
				const SParticleFileLookup found = lookUpParticleFile(*listed, system.Authored);
				system.Found = found;
				system.Stale.clear();
				system.SystemError = found.Shape ? particleSystemError(*found.Shape) : QString();
				++system.Revision;
				read = true;
				// (it does not load: the view draws none of it, as a load would)
				const QString why = foundFileWhy(system);
				if (!why.isEmpty())
					note(found.File, why, QString("the view draws none until the file loads"), QString(), QString());
				continue;
			}
		}
		if (!named)
			continue;
		NLMISC::CSmartPtr<NL3D::IShape> shape;
		QString error;
		const SFileStamp stamp = SFileStamp::of(system.Found.File);
		const bool gone = !QFileInfo(system.Found.File).isFile();
		if (gone)
		{
			if (!listed)
				listed.reset(new CParticleFiles(particleFolders()));
			const SParticleFileLookup found = lookUpParticleFile(*listed, system.Authored);
			if (!found.File.isEmpty())
			{
				// what the load would have found, said as at the load (describeParticleSystems)
				const QString before = system.Found.File;
				system.Found = found;
				system.Stale.clear();
				system.SystemError = found.Shape ? particleSystemError(*found.Shape) : QString();
				++system.Revision;
				read = true;
				const QString why = foundFileWhy(system);
				if (why.isEmpty())
					note(before, goneWhy, QString("the view shows '%1', the file of its name in another particle folder").arg(pathInGraphics(found.File, graphics)), QString(), QString());
				else
					note(before, goneWhy, QString("'%1', the file of its name in another particle folder, %2, so the view draws none").arg(pathInGraphics(found.File, graphics), why),
					    found.File, why);
				continue;
			}
			error = goneWhy;
		}
		else if (!readParticleShape(system.Found.File, shape, error))
			error = QString("does not load (%1)").arg(error.endsWith('.') ? error.left(error.size() - 1) : error);
		else if (!(error = particleSystemError(*shape)).isEmpty())
			error = QString("does not load (its system does not load: %1)").arg(error);
		system.Found.Read = stamp;
		if (!error.isEmpty())
		{
			// (the system read last stays, which the view draws where it loaded)
			changed = changed || system.Stale != error;
			system.Stale = error;
			const bool kept = particleSystemState(system).Drawn;
			note(system.Found.File, error,
			    kept ? QString("the view keeps the particle system it read last until the file %1").arg(gone ? "is back" : "loads")
			         : QString("the view draws none until the file %1").arg(gone ? "is back and loads" : "loads"),
			    QString(), QString());
			continue;
		}
		system.Found.Shape = shape;
		system.Found.Problem.clear();
		system.Stale.clear();
		system.SystemError.clear();
		++system.Revision;
		read = true;
	}
	// what the export makes of the nodes and what the load said of them, as the systems are now
	if (read || changed)
		describeParticleSystems(true);
	return read;
}

bool CDocument::checkParticleSystems(const QSet<QString> *files)
{
	bool changed = false;
	std::map<QString, QString> checked;
	for (SDocParticleSystem &system : m_ParticleSystems)
	{
		const QString key = system.Found.File.toLower();
		if (!system.Found.Shape || (files && !files->contains(key)))
			continue;
		std::map<QString, QString>::const_iterator known = checked.find(key);
		const QString error = known != checked.end() ? known->second : (checked[key] = particleSystemError(*system.Found.Shape));
		changed = changed || system.SystemError != error;
		system.SystemError = error;
	}
	return changed;
}

void CDocument::describeParticleSystems(bool signal)
{
	SRebuildResult rebuilt;
	if (!m_Backend || m_ParticleSystems.empty() || !m_Backend->particleSystemsChanged(*this, m_ParticleSystems, rebuilt))
		return;
	QList<quint32> described;
	for (const SSceneNode &now : rebuilt.SceneNodes)
	{
		for (std::map<TSceneNodeId, SSceneNode> *nodes : { &m_SceneNodes, &m_LoadedSceneNodes })
		{
			// (the load takes them as it read them)
			if (signal && nodes == &m_LoadedSceneNodes)
				continue;
			std::map<TSceneNodeId, SSceneNode>::iterator it = nodes->find(now.Id);
			if (it == nodes->end())
				continue;
			it->second.ExportText = now.ExportText;
			it->second.ExportLabel = now.ExportLabel;
			it->second.Helpers = now.Helpers;
			it->second.HelperProblems = now.HelperProblems;
		}
		described.append(now.Id);
	}
	if (rebuilt.MessagesChanged)
	{
		for (const SProblem &replaced : rebuilt.MessagesReplaced)
		{
			std::vector<SProblem>::iterator it = std::find(m_Messages.begin(), m_Messages.end(), replaced);
			if (it != m_Messages.end())
				m_Messages.erase(it);
		}
		m_Messages.insert(m_Messages.end(), rebuilt.Messages.begin(), rebuilt.Messages.end());
	}
	if (!signal)
		return;
	if (!described.isEmpty())
		emit sceneNodesChanged(described);
	if (rebuilt.HelpersChanged)
		emit sceneHelpersChanged();
	if (rebuilt.MessagesChanged)
		emit messagesChanged();
}

std::vector<TNodeId> CDocument::refreshTextureProblems()
{
	std::vector<TNodeId> changed;
	for (std::map<TNodeId, CMaterialNode>::iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		const std::vector<SProblem> before = it->second.problems();
		refreshTextureProblems(it->second, true);
		if (it->second.problems() != before)
			changed.push_back(it->first);
	}
	const std::vector<SProblem> said = m_Messages;
	refreshFlareTextureProblems();
	if (m_Messages != said)
		emit messagesChanged();
	return changed;
}

void CDocument::refreshFlareTextureProblems()
{
	// the textures of the flares, which no material holds: a file not found is said as for a material
	m_Messages.erase(std::remove_if(m_Messages.begin(), m_Messages.end(), [](const SProblem &problem) { return problem.Source == ProblemTexture; }), m_Messages.end());
	if (!m_Session || !m_Session->initialised())
		return;
	CAssetTextureResolver resolver(m_Session->assetPaths(), std::vector<std::string>());
	const CTextureLookup lookup(*m_Session, m_Path, false);
	for (const SDocShape &shape : m_Shapes)
	{
		// (a flare the export does not write is no problem of the file)
		if (shape.Role != ShapeExported)
			continue;
		const NL3D::CFlareShape *flare = dynamic_cast<const NL3D::CFlareShape *>((NL3D::IShape *)shape.Shape);
		for (uint k = 0; flare && k < NL3D::MaxFlareNum; ++k)
		{
			const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(flare->getTexture(k));
			if (!file || file->getFileName().empty())
				continue;
			const NLPIPELINE::CAssetPathResult &r = resolver.resolve(file->getFileName());
			if (r.ok())
				continue;
			SProblem problem;
			problem.Severity = SeverityError;
			problem.Source = ProblemTexture;
			problem.File = fromUtf8(file->getFileName());
			QString text, remedy;
			plainFlareTextureProblem(r, problem.File, lookup, text, remedy);
			problem.Text = QString("Texture %1 of the flare '%2': %3").arg(k + 1).arg(shape.Name, text);
			problem.Remedy = remedy;
			problem.Detail = QString("Flare '%1', texture %2, '%3': %4").arg(shape.Name, QString::number(k + 1), problem.File, fromUtf8(r.Message));
			m_Messages.push_back(problem);
		}
	}
}

void CDocument::refreshTextureProblems(CMaterialNode &n, bool built)
{
	std::vector<SProblem> problems;
	if (m_Session && m_Session->initialised() && (n.kind() == NodeNel || n.kind() == NodeStandard))
	{
		const CTextureLookup lookup(*m_Session, m_Path, m_Kind == DocumentAssimp);
		std::vector<std::string> extra;
		if (m_Kind == DocumentAssimp)
			extra.push_back(NLMISC::CPath::standardizePath(NLMISC::CFile::getPath(toUtf8(m_Path)), true));
		CAssetTextureResolver resolver(m_Session->assetPaths(), extra);
		const CMaterialParams &p = n.params();
		for (uint s = 0; s < NumTextureSlots; ++s)
		{
			const CTextureSlot &slot = p.Slots[s];
			std::vector<std::pair<TTexField, std::string>> files;
			// which file of a multi bitmap or a cube, in the message
			std::vector<QString> where;
			if (slot.Kind == TexMapBitmap)
			{
				files.push_back(std::make_pair(TexFieldFile, slot.File));
				where.push_back(QString());
			}
			else if (slot.Kind == TexMapMultiBitmap)
			{
				for (uint k = 0; k < NumMultiBitmapFiles; ++k)
				{
					if (!slot.MultiFiles[k].empty())
					{
						files.push_back(std::make_pair((TTexField)(TexFieldMultiFile1 + k), slot.MultiFiles[k]));
						where.push_back(QString(" ID %1").arg(k + 1));
					}
				}
			}
			else if (slot.Kind == TexMapCube)
			{
				for (uint k = 0; k < NumCubeFaces; ++k)
				{
					if (!slot.CubeFiles[k].empty())
					{
						files.push_back(std::make_pair((TTexField)(TexFieldCubeFile1 + k), slot.CubeFiles[k]));
						where.push_back(QString(" face %1").arg(k + 1));
					}
				}
			}
			for (size_t f = 0; f < files.size(); ++f)
			{
				SProblem problem;
				problem.Source = ProblemTexture;
				problem.HasKey = true;
				problem.Key = CParamKey(textureParam(s), files[f].first);
				if (files[f].second.empty())
				{
					problem.Severity = slot.Enabled ? SeverityWarning : SeverityInfo;
					problem.Text = QString("Texture %1 of '%2' has a bitmap without a file.").arg(s + 1).arg(n.name());
					problem.Remedy = "Choose its texture.";
					problem.Label = QString("Texture %1 has a bitmap without a file").arg(s + 1);
					problems.push_back(problem);
					continue;
				}
				const NLPIPELINE::CAssetPathResult &r = resolver.resolve(files[f].second);
				problem.File = fromUtf8(files[f].second);
				// in plain words for the panel and the status bar; the rules' own message for the tooltip and the log
				QString text, remedy, label, built;
				// (nothing reads the texture of a slot that is off, and the game gets nothing of a file no project exports)
				if (slot.Enabled && plainUnbuiltTexture(m_Session->assetPaths(), r, lookup, text, remedy, label, built))
				{
					problem.Severity = lookup.exported() ? SeverityWarning : SeverityInfo;
				}
				else
				{
					if (r.ok() && r.Message.empty())
						continue;
					problem.Severity = !r.ok() && slot.Enabled ? SeverityError : SeverityInfo;
					plainTextureProblem(r, problem.File, lookup, text, remedy, label);
				}
				problem.Text = QString("Texture %1%2 of '%3': %4").arg(s + 1).arg(where[f], n.name(), text);
				if (!label.isEmpty())
					problem.Label = QString("Texture %1%2: %3").arg(s + 1).arg(where[f], label);
				problem.Remedy = remedy;
				problem.Detail = QString("Texture slot %1%2, '%3': %4").arg(s + 1).arg(where[f], problem.File, fromUtf8(r.Message));
				if (!r.Remedy.empty())
					problem.Detail += " (" + fromUtf8(r.Remedy) + ")";
				if (!built.isEmpty())
					problem.Detail += (r.Message.empty() ? QString() : QString("; ")) + QString("the build: %1").arg(built);
				problems.push_back(problem);
			}
		}
		// the export also takes a map from a slot of a Standard material the editor does not show: the build has its file name, by
		// which the view looks for it. An edit changes none of these
		NL3D::CMaterial fixed;
		std::vector<std::string> names;
		if (!built)
		{
			for (const SProblem &problem : n.problems())
				if (problem.Source == ProblemTexture && !problem.HasKey)
					problems.push_back(problem);
		}
		else if (n.kind() == NodeStandard && m_Backend && m_Backend->fixedMaterial(n.id(), fixed))
		{
			for (uint s = 0; s < NL3D::IDRV_MAT_MAXTEXTURES; ++s)
				textureNames(fixed.getTexture((uint8)s), names);
		}
		std::sort(names.begin(), names.end());
		names.erase(std::unique(names.begin(), names.end()), names.end());
		for (const std::string &name : names)
		{
			if (name.empty() || !storedTexture(p, name).empty())
				continue;
			const NLPIPELINE::CAssetPathResult &r = resolver.resolve(name);
			if (r.ok())
				continue;
			SProblem problem;
			problem.Severity = SeverityError;
			problem.Source = ProblemTexture;
			problem.File = fromUtf8(name);
			QString text, remedy, label;
			plainTextureProblem(r, problem.File, lookup, text, remedy, label);
			problem.Text = QString("A map of '%1' the export reads: %2").arg(n.name(), text);
			if (!label.isEmpty())
				problem.Label = QString("A map: %1").arg(label);
			problem.Remedy = remedy;
			problem.Detail = QString("A map of the Standard material, '%1': %2").arg(problem.File, fromUtf8(r.Message));
			problems.push_back(problem);
		}
	}
	n.setProblems(ProblemTexture, problems);
}

TNodeId CDocument::waterMaterial(int shape) const
{
	if (shape < 0 || shape >= (int)m_Shapes.size() || m_Shapes[shape].ClassName != "water")
		return NoNode;
	for (size_t i = 0; i < m_Shapes[shape].UsedNodes.size(); ++i)
	{
		const CMaterialNode *n = node(m_Shapes[shape].UsedNodes[i]);
		if (n && n->kind() == NodeNel)
			return n->id();
	}
	return NoNode;
}

bool CDocument::buildWaterShape(int shape, TTextureNames names, NLMISC::CSmartPtr<NL3D::IShape> &out, QString *error) const
{
	out = nullptr;
	const TNodeId material = waterMaterial(shape);
	const NL3D::CWaterShape *built = material != NoNode ? dynamic_cast<const NL3D::CWaterShape *>((const NL3D::IShape *)m_Shapes[shape].Shape) : nullptr;
	if (!built)
	{
		if (error)
			*error = "The shape is no water shape built from a NeL Material.";
		return false;
	}
	CBaseNameResolver exported;
	std::unique_ptr<CAssetTextureResolver> preview;
	if (names == TexturesForPreview && m_Session && m_Session->initialised())
		preview.reset(new CAssetTextureResolver(m_Session->assetPaths(), std::vector<std::string>()));
	const ITextureResolver &resolver = preview ? (const ITextureResolver &)*preview : (const ITextureResolver &)exported;
	std::string why;
	if (!rebuildWaterShape(*built, node(material)->params(), resolver, out, why))
	{
		if (error)
			*error = fromUtf8(why);
		return false;
	}
	return true;
}

NLPIPELINE::CAssetPathResult CDocument::resolveTexture(const std::string &authored) const
{
	if (!m_Session || !m_Session->initialised())
	{
		NLPIPELINE::CAssetPathResult result;
		result.Authored = authored;
		result.Failure = NLPIPELINE::CAssetPathResult::FailureNotInitialised;
		result.Message = "The session has no graphics folder.";
		return result;
	}
	std::vector<std::string> extra;
	if (m_Kind == DocumentAssimp)
		extra.push_back(NLMISC::CPath::standardizePath(NLMISC::CFile::getPath(toUtf8(m_Path)), true));
	CAssetTextureResolver resolver(m_Session->assetPaths(), extra);
	return resolver.resolve(authored);
}

bool CDocument::buildMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error)
{
	return buildMaterialFor(id, names, material, error, false);
}

bool CDocument::buildLightmapMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error)
{
	return buildMaterialFor(id, names, material, error, true);
}

bool CDocument::buildSampleMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error)
{
	if (!buildMaterialFor(id, names, material, error, false))
		return false;
	bool crop = false, placement = false;
	if (m_Backend)
		m_Backend->meshCarries(crop, placement);
	const CMaterialNode *n = node(id);
	if (!n || (!crop && !placement))
		return true;
	// the set of texture coordinates each stage reads, as the mesh build fills it
	SMaterialInfo info;
	if (n->kind() == NodeNel)
	{
		CBuildOptions options;
		options.CheckValues = false;
		NL3D::CMaterial built;
		if (!NLMTL::buildMaterial(n->params(), CBaseNameResolver(), options, built, info))
			return true;
	}
	else if (n->kind() == NodeStandard && m_Backend && m_Backend->fixedMaterialInfo(id, info))
	{
		// (a Standard material shown read-only: its parameters are those of the material as built, without the placement
		// and the crop that its build gives the meshes, which the backend kept)
	}
	else if (n->kind() == NodeStandard)
	{
		// (the Diffuse map is the texture of the first stage, on its map channel; no texture matrix is exported)
		const CTextureSlot &diffuse = n->params().Slots[0];
		if (!diffuse.Enabled || (diffuse.Kind != TexMapBitmap && diffuse.Kind != TexMapMultiBitmap))
			return true;
		SMaterialDesc entry;
		entry.IndexInMaxMaterial = diffuse.MapChannel;
		entry.UVMatrix = placementMatrix(diffuse);
		if (diffuse.CropApply)
		{
			entry.CropU = diffuse.CropU;
			entry.CropV = diffuse.CropV;
			entry.CropW = diffuse.CropW;
			entry.CropH = diffuse.CropH;
		}
		info.RemapChannel.push_back(entry);
		info.UVRouting[0] = 0;
	}
	else
	{
		return true;
	}
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES && stage < NumUVRoutings; ++stage)
	{
		if (!material.getTexture((uint8)stage) || material.getTexCoordGen(stage))
			continue;
		const uint entry = info.UVRouting[stage];
		if (entry >= info.RemapChannel.size() || info.RemapChannel[entry].IndexInMaxMaterial < 0)
			continue;
		const NLMISC::CMatrix mesh = meshSideMatrix(info.RemapChannel[entry], crop, placement && !info.TextureMatrixEnabled);
		float has[16], none[16];
		mesh.get(has);
		NLMISC::CMatrix::Identity.get(none);
		if (memcmp(has, none, sizeof(has)) == 0)
			continue;
		const bool exported = material.isUserTexMatEnabled(stage);
		const NLMISC::CMatrix own = exported ? material.getUserTexMat(stage) : NLMISC::CMatrix::Identity;
		material.enableUserTexMat(stage);
		material.setUserTexMat(stage, own * mesh);
	}
	return true;
}

std::unique_ptr<ILightmapSceneSource> CDocument::lightmapSceneSource(QString &reason) const
{
	if (!m_Backend || m_LoadState != LoadLoaded)
	{
		reason = isLoading() ? QString("The model is loading.") : QString("The model is not loaded.");
		return std::unique_ptr<ILightmapSceneSource>();
	}
	return m_Backend->lightmapSceneSource(*this, m_Backend, reason);
}

namespace {

/// What the build says of the placement of a map, in a few words: "Texture 1: part of its placement is not exported" (the text
/// names the slot, the map and its file first: placementFactsOfSlot of nel_material); empty for another text
QString placementLabel(const QString &text)
{
	static const QRegularExpression placement("^(?:texture slot (\\d+)|the Diffuse map) '.*?'(?: \\(.*?\\))?: (?:its placement stores |.* is (animated in the file|driven by a controller))");
	const QRegularExpressionMatch match = placement.match(text);
	if (!match.hasMatch())
		return QString();
	const QString what = match.captured(2).startsWith("animated") ? QString("its animation is not exported")
	    : match.captured(2).isEmpty()                             ? QString("part of its placement is not exported")
	                                                              : QString("a controller of its placement is not read");
	return QString("%1: %2").arg(match.captured(1).isEmpty() ? QString("Diffuse map") : "Texture " + match.captured(1), what);
}

} // namespace

bool CDocument::buildMaterialFor(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error, bool exportLighting)
{
	CMaterialNode *n = mutableNode(id);
	QString why;
	if (!n)
		why = QString("There is no material %1 in the document.").arg(id);
	else if (n->kind() == NodeMultiSub && !(m_Backend && m_Backend->fixedMaterial(id, material)))
		why = "A Multi/Sub-Object builds no material of its own: build its sub-materials.";
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}

	std::vector<std::string> extra;
	if (m_Kind == DocumentAssimp)
		extra.push_back(NLMISC::CPath::standardizePath(NLMISC::CFile::getPath(toUtf8(m_Path)), true));
	CBaseNameResolver exported;
	std::unique_ptr<CAssetTextureResolver> preview;
	if (names == TexturesForPreview && m_Session && m_Session->initialised())
		preview.reset(new CAssetTextureResolver(m_Session->assetPaths(), extra));
	const ITextureResolver &resolver = preview ? (const ITextureResolver &)*preview : (const ITextureResolver &)exported;

	if (n->kind() != NodeNel)
	{
		NL3D::CMaterial fixed;
		if (!m_Backend || !m_Backend->fixedMaterial(id, fixed))
		{
			if (error)
				*error = QString("The material '%1' cannot be drawn: no NeL material is made from it.").arg(n->name());
			return false;
		}
		material = fixed;
		if (preview)
		{
			const CStoredTextureResolver stored(n->params(), resolver);
			for (uint s = 0; s < NL3D::IDRV_MAT_MAXTEXTURES; ++s)
				if (NL3D::ITexture *t = material.getTexture((uint8)s))
					material.setTexture((uint8)s, retargeted(t, stored));
		}
		return true;
	}

	CBuildOptions options;
	options.ExportLighting = exportLighting;
	options.CheckValues = true;
	CBuildReport report;
	SMaterialInfo info;
	material = NL3D::CMaterial();
	bool ok = NLMTL::buildMaterial(n->params(), resolver, options, material, info, &report);
	std::vector<SProblem> problems;
	for (size_t i = 0; i < report.Errors.size(); ++i)
		problems.push_back(SProblem(SeverityError, ProblemBuild, fromUtf8(report.Errors[i])));
	for (size_t i = 0; i < report.Warnings.size(); ++i)
	{
		// (a texmap the build has no texture for: the load of a .max file says it of the slot, with the name of its class where the
		// build has its id)
		if (m_Kind == DocumentMax && report.Warnings[i].compare(0, 13, "texmap class ") == 0)
			continue;
		problems.push_back(SProblem(SeverityWarning, ProblemBuild, fromUtf8(report.Warnings[i])).labelled(placementLabel(fromUtf8(report.Warnings[i]))));
	}
	// (a note of the build is information: it gives the material no mark)
	for (size_t i = 0; i < report.Notes.size(); ++i)
		problems.push_back(SProblem(SeverityInfo, ProblemBuild, fromUtf8(report.Notes[i])).labelled(placementLabel(fromUtf8(report.Notes[i]))));
	// the problems of the node are those of the build the panels and the samples show
	if (!exportLighting)
		n->setProblems(ProblemBuild, problems);
	if (!ok)
	{
		if (error)
			*error = QString("The material '%1' does not build: %2").arg(n->name(), report.Errors.empty() ? QString() : fromUtf8(report.Errors[0]));
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Undo

bool CDocument::isDirty() const
{
	return !m_UndoStack->isClean();
}

// ---------------------------------------------------------------------------------------------
// Edits

bool CDocument::checkEditable(TNodeId id, QString *error) const
{
	return canEdit(id, error);
}

bool CDocument::validateNewParams(TNodeId id, const CMaterialParams &after, QString *error) const
{
	// No edit brings in a value NeL stops on (the values a file had already are its own)
	CBuildOptions options;
	options.ExportLighting = false;
	std::vector<std::string> before, now;
	checkBuildValues(node(id)->params(), options, before);
	checkBuildValues(after, options, now);
	for (size_t i = 0; i < now.size(); ++i)
	{
		if (!containsError(before, now[i]))
		{
			if (error)
				*error = fromUtf8(now[i]);
			return false;
		}
	}
	return true;
}

bool CDocument::pushParamsCommand(TNodeId id, const CMaterialParams &edited, int interaction, const QString &name, bool macro, QString *error)
{
	if (!checkEditable(id, error))
		return false;
	// The value of the edit is the text as the file stores it: a field shows what the file holds
	CMaterialParams after = edited;
	QStringList replaced;
	if (m_Backend)
		m_Backend->storedParams(*this, id, after, &replaced);
	const QString text = replaced.isEmpty() ? name : QString("%1 (a character the file cannot store was replaced by '_')").arg(name);
	const CMaterialParams &before = node(id)->params();
	SParamsDiff diff = diffParams(before, after);
	diff.NameChanged = false;
	if (diff.empty())
		return true;
	// a Standard material takes the values the export reads of it and nothing else, whatever asked for the edit (a
	// preset, a kind of texmap, a track)
	if (node(id)->kind() == NodeStandard)
	{
		QString why;
		for (size_t i = 0; i < diff.Edits.size() && why.isEmpty(); ++i)
			canEditParam(id, diff.Edits[i].Key, &why);
		if (why.isEmpty() && !diff.Tracks.empty())
			why = "A Standard material has no animated texture placement here: change it in 3ds Max.";
		if (!why.isEmpty())
		{
			if (error)
				*error = why;
			return false;
		}
	}
	if (!validateNewParams(id, after, error))
		return false;
	// No edit a save would refuse is taken
	QString why;
	if (m_Backend && !m_Backend->canWriteParams(*this, id, after, &why))
	{
		if (error)
			*error = why.isEmpty() ? QString("The edit cannot be written back into the file.") : why;
		return false;
	}
	if (!replaced.isEmpty())
	{
		SReplacedText r;
		r.Id = id;
		for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
			for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
				if (after.Slots[s].MultiFiles[k] != edited.Slots[s].MultiFiles[k])
				{
					r.Where.push_back(std::make_pair(s, k));
					r.Stored.push_back(after.Slots[s].MultiFiles[k]);
				}
		r.Lines = replaced;
		m_Replaced.push_back(r);
	}
	if (macro)
		m_UndoStack->push(new CParamMacroCommand(this, id, before, after, text));
	else
		m_UndoStack->push(new CSetParamsCommand(this, id, before, after, interaction, text));
	return true;
}

QStringList CDocument::replacedNotes() const
{
	QStringList res;
	for (size_t i = 0; i < m_Replaced.size(); ++i)
	{
		// an edit that was undone, or a text typed over since, is not told
		const CMaterialNode *n = node(m_Replaced[i].Id);
		if (!n)
			continue;
		bool still = true;
		for (size_t w = 0; still && w < m_Replaced[i].Where.size(); ++w)
			if (n->params().Slots[m_Replaced[i].Where[w].first].MultiFiles[m_Replaced[i].Where[w].second] != m_Replaced[i].Stored[w])
				still = false;
		if (!still)
			continue;
		for (int l = 0; l < m_Replaced[i].Lines.size(); ++l)
		{
			const QString line = QString("'%1': %2").arg(n->name(), m_Replaced[i].Lines[l]);
			if (!res.contains(line))
				res << line;
		}
	}
	return res;
}

/// (document and id: the material the value is for, whose range may be another than the catalogue's)
static bool checkValue(const CParamKey &key, const CParamValue &value, QString *error, const CDocument *document, TNodeId id)
{
	QString why;
	if (key.isStandardField())
	{
		const CParamValue::TType type = paramKeyValueType(key);
		if (value.type() != type && !(type == CParamValue::TypeBool && value.type() == CParamValue::TypeInt))
			why = QString("%1 takes another kind of value than %2.").arg(keyName(key), fromUtf8(value.toString()));
	}
	else if (key.isTexField())
	{
		const CTexFieldInfo &info = texFieldInfo(key.Field);
		if (value.type() != info.Type && !(info.Type == CParamValue::TypeBool && value.type() == CParamValue::TypeInt))
			why = QString("%1 takes another kind of value than %2.").arg(keyName(key), fromUtf8(value.toString()));
		else if (info.HasRange && (value.type() == CParamValue::TypeFloat || value.type() == CParamValue::TypeInt))
		{
			float v = value.type() == CParamValue::TypeFloat ? value.asFloat() : (float)value.asInt();
			if (v < info.RangeMin || v > info.RangeMax)
				why = QString("%1 is %2, outside %3 to %4.").arg(keyName(key)).arg(v).arg(info.RangeMin).arg(info.RangeMax);
		}
	}
	else
	{
		const CParamInfo &info = paramInfo(key.Param);
		CParamValue::TType type = valueTypeOf(info.Type);
		if (value.type() != type && !(type == CParamValue::TypeBool && value.type() == CParamValue::TypeInt))
			why = QString("%1 takes another kind of value than %2.").arg(keyName(key), fromUtf8(value.toString()));
		else if (info.isDropDown() && (value.asInt() < 1 || value.asInt() > (sint32)info.Items.size()))
			why = QString("%1 is %2, outside its list (1 to %3).").arg(keyName(key)).arg(value.asInt()).arg(info.Items.size());
		else if (info.HasRange && (value.type() == CParamValue::TypeFloat || value.type() == CParamValue::TypeInt) && !info.isDropDown())
		{
			float v = value.type() == CParamValue::TypeFloat ? value.asFloat() : (float)value.asInt();
			float lowest = info.RangeMin, highest = info.RangeMax;
			if (document)
				document->paramRange(id, key, lowest, highest);
			if (v < lowest || v > highest)
				why = QString("%1 is %2, outside %3 to %4.").arg(keyName(key)).arg(v).arg(lowest).arg(highest);
		}
	}
	if (why.isEmpty())
		return true;
	if (error)
		*error = why;
	return false;
}

bool CDocument::setParam(TNodeId id, const CParamKey &key, const CParamValue &value, int interaction, QString *error)
{
	if (!key.isTexField() && key.Param == P_iShaderType)
		return setShaderType(id, value.asInt(), error);
	if (!key.isTexField() && key.Param == P_iShader)
		return applyStagePreset(id, value.asInt(), error);
	if (key.isTexField() && key.Field == TexFieldKind && (uint)key.Param < (uint)ParamCount && paramInfo(key.Param).Type == ParamTexMap)
		return setTexMapKind(id, (uint)paramInfo(key.Param).Slot, (TTexMapKind)value.asInt(), error);
	std::vector<CParamChange> changes(1, CParamChange(key, value));
	return setParams(id, changes, interaction, keyLabelOf(node(id), key), error);
}

bool CDocument::setParams(TNodeId id, const std::vector<CParamChange> &changes, int interaction, const QString &text, QString *error)
{
	if (!checkEditable(id, error))
		return false;
	CMaterialParams after = node(id)->params();
	for (size_t i = 0; i < changes.size(); ++i)
	{
		const CParamKey &key = changes[i].Key;
		if (!canEditParam(id, key, error))
			return false;
		if ((!key.isTexField() && (key.Param == P_iShaderType || key.Param == P_iShader)) || (key.isTexField() && key.Field == TexFieldKind))
		{
			if (error)
				*error = QString("%1 is set by its own edit (the shader type, the stage preset or the texmap kind), not with others.").arg(keyName(key));
			return false;
		}
		if (!checkValue(key, changes[i].Value, error, this, id))
			return false;
		std::string err;
		if (!setValue(after, key, changes[i].Value, &err))
		{
			if (error)
				*error = fromUtf8(err);
			return false;
		}
	}
	QString undoText = text;
	if (undoText.isEmpty())
		undoText = changes.size() == 1 ? keyLabelOf(node(id), changes[0].Key) : QString("%1 parameters").arg(changes.size());
	return pushParamsCommand(id, after, interaction, undoText, false, error);
}

bool CDocument::setShaderType(TNodeId id, sint32 shaderType, QString *error)
{
	if (!canEditParam(id, CParamKey(P_iShaderType), error))
		return false;
	const CParamInfo &info = paramInfo(P_iShaderType);
	if (shaderType < 1 || shaderType > (sint32)info.Items.size())
	{
		if (error)
			*error = QString("%1 is not a shader type (1 to %2).").arg(shaderType).arg(info.Items.size());
		return false;
	}
	CMaterialParams after = node(id)->params();
	NLMTL::applyShaderType(after, shaderType);
	return pushParamsCommand(id, after, 0, QString("Shader type %1").arg(fromUtf8(info.Items[shaderType - 1])), true, error);
}

bool CDocument::applyAlphaPreset(TNodeId id, TAlphaPreset preset, QString *error)
{
	if (!checkEditable(id, error))
		return false;
	static const char *names[] = { "Setup Blend", "Setup Additive", "Setup Alpha Additive" };
	if ((uint)preset > (uint)AlphaPresetAlphaAdditive)
	{
		if (error)
			*error = "Unknown alpha preset.";
		return false;
	}
	CMaterialParams after = node(id)->params();
	NLMTL::applyAlphaPreset(after, preset);
	return pushParamsCommand(id, after, 0, names[preset], true, error);
}

bool CDocument::applyStagePreset(TNodeId id, sint32 preset, QString *error)
{
	if (!canEditParam(id, CParamKey(P_iShader), error))
		return false;
	const CParamInfo &info = paramInfo(P_iShader);
	if (preset < 1 || preset > (sint32)info.Items.size())
	{
		if (error)
			*error = QString("%1 is not a texture slot preset (1 to %2).").arg(preset).arg(info.Items.size());
		return false;
	}
	CMaterialParams after = node(id)->params();
	after.iShader = preset;
	NLMTL::applyStagePreset(after, preset);
	return pushParamsCommand(id, after, 0, QString("Setup Texture Slots: %1").arg(fromUtf8(info.Items[preset - 1])), true, error);
}

bool CDocument::setTexMapKind(TNodeId id, uint slot, TTexMapKind kind, QString *error)
{
	if (slot >= NumTextureSlots)
	{
		if (error)
			*error = QString("There is no texture slot %1 (1 to %2).").arg(slot + 1).arg(NumTextureSlots);
		return false;
	}
	if (!canEditParam(id, CParamKey(textureParam(slot), TexFieldKind), error))
		return false;
	if (kind != TexMapNone && kind != TexMapBitmap && kind != TexMapMultiBitmap && kind != TexMapCube)
	{
		if (error)
			*error = "A texture slot holds no texmap, a bitmap, a multi bitmap or a cube map.";
		return false;
	}
	CMaterialParams after = node(id)->params();
	if (!applyTexMapKind(after.Slots[slot], slot, kind, error))
		return false;
	static const char *names[] = { "None", "Bitmap", "Multi Bitmap", "Cube", "" };
	return pushParamsCommand(id, after, 0, QString("Texture slot %1: %2").arg(slot + 1).arg(names[kind]), true, error);
}

bool CDocument::applyTexMapKind(CTextureSlot &s, uint slot, TTexMapKind kind, QString *error)
{
	if (s.Kind == TexMapUnsupported && kind != TexMapNone)
	{
		if (error)
			*error = QString("Texture slot %1 holds a texmap the export does not support: clear it first.").arg(slot + 1);
		return false;
	}
	if (kind == TexMapNone)
	{
		s.resetTexMap();
		return true;
	}
	if (kind == TexMapBitmap && s.Kind == TexMapMultiBitmap && s.File.empty())
	{
		for (uint k = 0; k < NumMultiBitmapFiles && s.File.empty(); ++k)
			s.File = s.MultiFiles[k];
	}
	if (kind == TexMapMultiBitmap)
	{
		bool any = false;
		for (uint k = 0; k < NumMultiBitmapFiles; ++k)
			any = any || !s.MultiFiles[k].empty();
		if (!any)
			s.MultiFiles[0] = s.File;
	}
	s.Kind = kind;
	return true;
}

bool CDocument::setTexMapFile(TNodeId id, uint slot, const std::string &file, QString *error)
{
	if (slot >= NumTextureSlots)
	{
		if (error)
			*error = QString("There is no texture slot %1 (1 to %2).").arg(slot + 1).arg(NumTextureSlots);
		return false;
	}
	// everything is checked before the one step is pushed: a refusal leaves the history as it was
	const CParamKey kindKey(textureParam(slot), TexFieldKind);
	const CParamKey fileKey(textureParam(slot), TexFieldFile);
	if (!canEditParam(id, kindKey, error) || !canEditParam(id, fileKey, error))
		return false;
	CMaterialParams after = node(id)->params();
	CTextureSlot &s = after.Slots[slot];
	if (s.Kind != TexMapBitmap && s.Kind != TexMapMultiBitmap && !applyTexMapKind(s, slot, TexMapBitmap, error))
		return false;
	const CParamValue value = CParamValue::fromString(file);
	if (!checkValue(fileKey, value, error, this, id))
		return false;
	std::string err;
	if (!setValue(after, fileKey, value, &err))
	{
		if (error)
			*error = fromUtf8(err);
		return false;
	}
	return pushParamsCommand(id, after, 0, QString("Texture %1").arg(slot + 1), true, error);
}

bool CDocument::canEditTrack(TNodeId id, uint slot, TTexMatCoord coord, QString *reason) const
{
	if (!canEdit(id, reason))
		return false;
	QString why;
	if (slot >= NumTextureSlots || (uint)coord >= (uint)NumTexMatCoords)
		why = "There is no such animation track.";
	else if (node(id)->params().Slots[slot].Tracks[coord].Interpolation != CParamTrack::Linear)
		why = "Only linear tracks can be edited; the keys of other controllers are shown for information.";
	else if (m_Backend && !m_Backend->canEditTrack(*this, id, slot, coord, &why) && why.isEmpty())
		why = "The keys of the track cannot be written back into the file.";
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::setTrack(TNodeId id, uint slot, TTexMatCoord coord, const CParamTrack &track, int interaction, QString *error)
{
	if (!canEditTrack(id, slot, coord, error))
		return false;
	QString why;
	if (track.Interpolation != CParamTrack::Linear || !track.ControllerClass.empty())
		why = "An edited track is a linear track.";
	else
	{
		for (size_t k = 1; k < track.Keys.size() && why.isEmpty(); ++k)
			if (track.Keys[k].Time <= track.Keys[k - 1].Time)
				why = QString("The keys are not in time order: key %1 at %2 follows key %3 at %4.").arg(k + 1).arg(track.Keys[k].Time).arg(k).arg(track.Keys[k - 1].Time);
	}
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	CMaterialParams after = node(id)->params();
	after.Slots[slot].Tracks[coord] = track;
	return pushParamsCommand(id, after, interaction,
	    QString("Animation of %1 of texture slot %2").arg(fromUtf8(texFieldInfo(texMatCoordField(coord)).Label)).arg(slot + 1), false, error);
}

bool CDocument::rename(TNodeId id, const QString &name, QString *error)
{
	QString why;
	const CMaterialNode *n = node(id);
	if (!m_Capabilities.CanRename)
		why = m_Capabilities.RenameUnavailable;
	else if (m_LoadState != LoadLoaded)
		why = "The file is not loaded.";
	else if (readOnly())
		why = readOnlyReason();
	else if (!n)
		why = QString("There is no material %1 in the document.").arg(id);
	else if (!n->readOnlyReason().isEmpty())
		why = n->readOnlyReason();
	else if (name.isEmpty())
		why = "A material needs a name.";
	else if (n->name() != name && m_Backend && !m_Backend->canRename(*this, id, name, &why) && why.isEmpty())
		why = "The name cannot be written back into the file.";
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	if (n->name() == name)
		return true;
	m_UndoStack->push(new CRenameCommand(this, id, n->name(), name));
	return true;
}

bool CDocument::canRename(TNodeId id, QString *reason) const
{
	QString why;
	const CMaterialNode *n = node(id);
	if (!m_Capabilities.CanRename)
		why = m_Capabilities.RenameUnavailable;
	else if (m_LoadState != LoadLoaded)
		why = "The file is not loaded.";
	else if (readOnly())
		why = readOnlyReason();
	else if (!n)
		why = QString("There is no material %1 in the document.").arg(id);
	else if (!n->readOnlyReason().isEmpty())
		why = n->readOnlyReason();
	else if (m_Backend && !m_Backend->canRename(*this, id, n->name(), &why) && why.isEmpty())
		why = "The name cannot be written back into the file.";
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

TNodeId CDocument::addSubMaterial(TNodeId multi, int position, const QString &name, QString *error)
{
	QString why;
	const CMaterialNode *n = node(multi);
	if (!m_Capabilities.CanEditSubMaterials)
		why = m_Capabilities.SubMaterialsUnavailable;
	else if (m_LoadState != LoadLoaded || readOnly())
		why = readOnly() ? readOnlyReason() : QString("The file is not loaded.");
	else if (!n || n->kind() != NodeMultiSub)
		why = "Sub-materials are added to a Multi/Sub-Object.";
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return NoNode;
	}
	CMaterialNode child;
	child.setId(allocateId());
	child.setKind(NodeNel);
	child.setParams(newMaterialParams(toUtf8(name)));
	child.setName(name);
	CInsertSubMaterialCommand *command = new CInsertSubMaterialCommand(this, multi, position, child);
	m_UndoStack->push(command);
	return child.id();
}

bool CDocument::removeSubMaterial(TNodeId multi, int position, QString *error)
{
	QString why;
	const CMaterialNode *n = node(multi);
	if (!m_Capabilities.CanEditSubMaterials)
		why = m_Capabilities.SubMaterialsUnavailable;
	else if (m_LoadState != LoadLoaded || readOnly())
		why = readOnly() ? readOnlyReason() : QString("The file is not loaded.");
	else if (!n || n->kind() != NodeMultiSub)
		why = "Sub-materials are removed from a Multi/Sub-Object.";
	else if (position < 0 || position >= (int)n->subSlots().size())
		why = QString("The Multi/Sub-Object has no sub-material %1.").arg(position + 1);
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	m_UndoStack->push(new CRemoveSubMaterialCommand(this, multi, position));
	return true;
}

bool CDocument::moveSubMaterial(TNodeId multi, int from, int to, QString *error)
{
	QString why;
	const CMaterialNode *n = node(multi);
	if (!m_Capabilities.CanEditSubMaterials)
		why = m_Capabilities.SubMaterialsUnavailable;
	else if (m_LoadState != LoadLoaded || readOnly())
		why = readOnly() ? readOnlyReason() : QString("The file is not loaded.");
	else if (!n || n->kind() != NodeMultiSub)
		why = "Sub-materials are moved within a Multi/Sub-Object.";
	else if (from < 0 || from >= (int)n->subSlots().size() || to < 0 || to >= (int)n->subSlots().size())
		why = QString("The Multi/Sub-Object has %1 sub-materials.").arg(n->subSlots().size());
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	if (from == to)
		return true;
	m_UndoStack->push(new CMoveSubMaterialCommand(this, multi, from, to));
	return true;
}

TNodeId CDocument::newMaterial(const QString &name, QString *error)
{
	QString why;
	if (!m_Capabilities.CanAddMaterial)
		why = m_Capabilities.AddMaterialUnavailable;
	else if (m_LoadState != LoadLoaded || readOnly())
		why = readOnly() ? readOnlyReason() : QString("The file is not loaded.");
	else if (name.isEmpty())
		why = "A material needs a name.";
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return NoNode;
	}
	CMaterialNode n;
	n.setId(allocateId());
	n.setKind(NodeNel);
	n.setParams(newMaterialParams(toUtf8(name)));
	n.setName(name);
	m_UndoStack->push(new CNewMaterialCommand(this, n));
	return n.id();
}

void CDocument::planConvertStandard(TNodeId id, SConvertPlan &plan) const
{
	plan = SConvertPlan();
	const CMaterialNode *n = node(id);
	if (!m_Capabilities.CanConvertStandard)
		plan.Reason = m_Capabilities.ConvertStandardUnavailable;
	else if (m_LoadState != LoadLoaded || readOnly())
		plan.Reason = readOnly() ? readOnlyReason() : QString("The file is not loaded.");
	else if (!n || n->kind() != NodeStandard)
		plan.Reason = "Only a material of another class than the NeL Material is converted.";
	if (!plan.Reason.isEmpty())
		return;
	// what a kind of file does that keeps the NeL data of a material beside the model: the material is a NeL Material
	// with the parameters it is shown with. The kind of file says the rest
	plan.Taken = true;
	plan.Params = n->params();
	plan.Params.Kind = MaterialNel;
	if (m_Backend)
		m_Backend->planConvertStandard(*this, id, plan);
	if (!plan.Taken && plan.Reason.isEmpty())
		plan.Reason = "The file does not take the conversion.";
}

bool CDocument::convertStandard(TNodeId id, QString *error, QStringList *consequences)
{
	SConvertPlan plan;
	planConvertStandard(id, plan);
	const CMaterialNode *n = node(id);
	QString why = plan.Reason;
	SStructuralEdit edit;
	edit.Kind = SStructuralEdit::ConvertStandard;
	edit.Material = id;
	// the file first: a refusal there leaves the document as it is
	if (plan.Taken && m_Backend && !m_Backend->structureChanged(*this, edit, true, &why))
		plan.Taken = false;
	// (a step of the file that could not be taken back leaves the backend's copies apart: no further edit then)
	refreshStructureError();
	if (!plan.Taken)
	{
		if (error)
			*error = why.isEmpty() ? QString("The file does not take the conversion.") : why;
		return false;
	}
	CMaterialNode after = *n;
	after.setKind(NodeNel);
	after.setParams(plan.Params);
	after.setName(n->name());
	after.setReadOnlyReason(QString());
	m_UndoStack->push(new CConvertStandardCommand(this, *n, after, edit));
	if (consequences)
		*consequences = plan.Consequences;
	return true;
}

bool CDocument::backendStructureChanged(const SStructuralEdit &edit, bool done)
{
	QString why;
	const bool ok = !m_Backend || m_Backend->structureChanged(*this, edit, done, &why);
	if (!ok)
		nlwarning("Material editor: '%s': a structural edit of material %u was not %s in the file: %s", toUtf8(m_Path).c_str(), (uint32)edit.Material,
		    done ? "made again" : "taken back", toUtf8(why).c_str());
	refreshStructureError();
	return ok;
}

void CDocument::refreshStructureError()
{
	const QString error = m_Backend ? m_Backend->structureError() : QString();
	if (error == m_StructureError)
		return;
	m_StructureError = error;
	// read-only from now on, with the reason: the panels and the window ask again
	emit structureChanged();
}

// ---------------------------------------------------------------------------------------------
// The material list and the uses of a material

std::vector<TNodeId> CDocument::materialList() const
{
	std::vector<TNodeId> list;
	std::set<TNodeId> seen;
	// a Multi/Sub-Object, then its sub-materials, depth first (a nested one with its own)
	std::function<void(TNodeId)> add = [&](TNodeId id) {
		const CMaterialNode *n = node(id);
		if (!n || !seen.insert(id).second)
			return;
		list.push_back(id);
		if (n->kind() == NodeMultiSub)
			for (const SSubSlot &slot : n->subSlots())
				add(slot.Child);
	};
	for (TNodeId id : m_TopLevel)
		add(id);
	// the others: those no Multi/Sub-Object holds first, each with its sub-materials, so that a sub-material
	// with a lower id than its Multi/Sub-Object comes after it; then whatever is left (a holder in a loop)
	std::set<TNodeId> held;
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.kind() == NodeMultiSub)
			for (const SSubSlot &slot : it->second.subSlots())
				held.insert(slot.Child);
	}
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (!held.count(it->first))
			add(it->first);
	}
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		add(it->first);
	return list;
}

std::vector<SMaterialUse> CDocument::materialUses(TNodeId id) const
{
	std::vector<SMaterialUse> uses;
	if (id == NoNode)
		return uses;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		const SSceneNode &n = it->second;
		if (n.Material == id)
		{
			SMaterialUse use;
			use.Kind = SMaterialUse::UseNode;
			use.Node = n.Id;
			uses.push_back(use);
		}
		for (size_t k = 0; k < n.Primitives.size(); ++k)
		{
			if (n.Primitives[k].Material != id)
				continue;
			SMaterialUse use;
			use.Kind = SMaterialUse::UseNode;
			use.Node = n.Id;
			use.Primitive = (sint)k;
			uses.push_back(use);
		}
	}
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.kind() != NodeMultiSub)
			continue;
		const std::vector<SSubSlot> &subSlots = it->second.subSlots();
		for (size_t p = 0; p < subSlots.size(); ++p)
		{
			if (subSlots[p].Child != id)
				continue;
			SMaterialUse use;
			use.Kind = SMaterialUse::UseSubMaterial;
			use.Multi = it->first;
			use.Position = (sint)p;
			use.Slot = subSlots[p].Slot;
			uses.push_back(use);
		}
	}
	std::map<TNodeId, QStringList>::const_iterator held = m_Holders.find(id);
	if (held != m_Holders.end())
	{
		for (const QString &holder : held->second)
		{
			SMaterialUse use;
			use.Kind = SMaterialUse::UseHeld;
			use.Holder = holder;
			uses.push_back(use);
		}
	}
	return uses;
}

QString CDocument::materialUseText(TNodeId id) const
{
	const std::vector<SMaterialUse> uses = materialUses(id);
	std::set<TSceneNodeId> nodes;
	QStringList subs, holders;
	for (const SMaterialUse &use : uses)
	{
		if (use.Kind == SMaterialUse::UseNode)
			nodes.insert(use.Node);
		else if (use.Kind == SMaterialUse::UseSubMaterial)
			subs << QString("sub-material %1 of '%2'").arg(use.Position + 1).arg(node(use.Multi) ? node(use.Multi)->name() : QString());
		else
			holders << use.Holder;
	}
	QStringList parts;
	if (nodes.size() == 1)
		parts << QString("on '%1'").arg(sceneNode(*nodes.begin())->Name);
	else if (!nodes.empty())
		parts << QString("on %1 nodes").arg(nodes.size());
	parts << subs;
	if (parts.isEmpty())
	{
		// a material that lost its last node: what holds it then (a glTF's material: the model file)
		std::map<TNodeId, QString>::const_iterator unused = m_HolderWhenUnused.find(id);
		if (holders.isEmpty() && unused != m_HolderWhenUnused.end())
			holders << unused->second;
		return holders.isEmpty() ? QString("not used: nothing in the file holds it") : QString("not on a node: held by %1").arg(holders.join(", "));
	}
	return parts.join("; ");
}

// ---------------------------------------------------------------------------------------------
// The scene

std::vector<TSceneNodeId> CDocument::sceneNodeIds() const
{
	std::vector<TSceneNodeId> ids;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		ids.push_back(it->first);
	return ids;
}

const SSceneNode *CDocument::sceneNode(TSceneNodeId id) const
{
	std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.find(id);
	return it != m_SceneNodes.end() ? &it->second : nullptr;
}

const SSceneNode *CDocument::loadedSceneNode(TSceneNodeId id) const
{
	std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_LoadedSceneNodes.find(id);
	return it != m_LoadedSceneNodes.end() ? &it->second : nullptr;
}

std::vector<TSceneNodeId> CDocument::nodesOfShape(int shape) const
{
	std::vector<TSceneNodeId> ids;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		if (std::find(it->second.Shapes.begin(), it->second.Shapes.end(), shape) != it->second.Shapes.end())
			ids.push_back(it->first);
	return ids;
}

TSceneNodeId CDocument::nodeOfShape(int shape) const
{
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		if (it->second.LodOf == NoSceneNode && std::find(it->second.Shapes.begin(), it->second.Shapes.end(), shape) != it->second.Shapes.end())
			return it->first;
	return NoSceneNode;
}

bool CDocument::sceneEquals(const CDocument &other, QString *difference) const
{
	if (m_SceneTopLevel != other.m_SceneTopLevel || m_SceneNodes.size() != other.m_SceneNodes.size())
	{
		if (difference)
			*difference = QString("the scenes differ: %1 nodes (%2 at the top) and %3 (%4 at the top)")
			                  .arg(m_SceneNodes.size())
			                  .arg(m_SceneTopLevel.size())
			                  .arg(other.m_SceneNodes.size())
			                  .arg(other.m_SceneTopLevel.size());
		return false;
	}
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		const SSceneNode *o = other.sceneNode(it->first);
		if (!o)
		{
			if (difference)
				*difference = QString("node %1 is in one scene only").arg(it->first);
			return false;
		}
		if (!it->second.sameContent(*o, difference))
			return false;
	}
	return true;
}

std::vector<TNodeId> CDocument::topLevelFromNodes() const
{
	std::vector<TNodeId> top;
	std::set<TNodeId> seen;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		if (!it->second.ShapeProcess)
			continue;
		for (TNodeId id : it->second.materials())
			if (node(id) && seen.insert(id).second)
				top.push_back(id);
	}
	return top;
}

// ---------------------------------------------------------------------------------------------
// The selection

bool CDocument::isSelected(TSceneNodeId id) const
{
	return std::find(m_Selection.begin(), m_Selection.end(), id) != m_Selection.end();
}

void CDocument::selectNodes(const std::vector<TSceneNodeId> &nodes, TNodeId material)
{
	std::vector<TSceneNodeId> selection;
	for (TSceneNodeId id : nodes)
		if (sceneNode(id) && std::find(selection.begin(), selection.end(), id) == selection.end())
			selection.push_back(id);
	const bool changed = selection != m_Selection;
	m_Selection = selection;
	TNodeId current = m_CurrentMaterial;
	if (material != NoNode && node(material))
	{
		current = material;
	}
	else
	{
		for (TSceneNodeId id : m_Selection)
		{
			const std::vector<TNodeId> materials = sceneNode(id)->materials();
			if (!materials.empty())
			{
				current = materials[0];
				break;
			}
		}
	}
	// both are set before either signal, so a slot of one reads the other as it now is
	const bool currentChanged = current != m_CurrentMaterial;
	m_CurrentMaterial = current;
	if (changed)
		emit selectionChanged();
	if (currentChanged)
		emit currentMaterialChanged(current);
}

void CDocument::setCurrentMaterial(TNodeId id)
{
	if (id != NoNode && !node(id))
		return;
	if (id == m_CurrentMaterial)
		return;
	m_CurrentMaterial = id;
	emit currentMaterialChanged(id);
}

void CDocument::clearSelection()
{
	const bool selectionWas = !m_Selection.empty();
	const bool currentWas = m_CurrentMaterial != NoNode;
	m_Selection.clear();
	m_CurrentMaterial = NoNode;
	if (selectionWas)
		emit selectionChanged();
	if (currentWas)
		emit currentMaterialChanged(NoNode);
}

// ---------------------------------------------------------------------------------------------
// Assigning materials

bool CDocument::expandAssignment(TSceneNodeId id, sint primitive, TNodeId material, std::vector<SMaterialAssignment> &out, QString *error) const
{
	const SSceneNode *n = sceneNode(id);
	QString why;
	if (!n)
		why = QString("There is no node %1 in the scene.").arg(id);
	else if (!n->TakesMaterial)
		why = n->MaterialUnavailable.isEmpty() ? QString("'%1' takes no material.").arg(n->Name) : n->MaterialUnavailable;
	else if (n->Primitives.empty() && primitive >= 0)
		why = QString("'%1' has one material, not one per primitive.").arg(n->Name);
	else if (primitive >= (sint)n->Primitives.size())
		why = QString("'%1' has %2 primitives: there is no primitive %3 (they are counted from 1).").arg(n->Name, QString::number(n->Primitives.size()), QString::number(primitive + 1));
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	if (n->Primitives.empty())
	{
		out.push_back(SMaterialAssignment(id, -1, material));
		return true;
	}
	for (size_t k = 0; k < n->Primitives.size(); ++k)
	{
		if (primitive >= 0 && (sint)k != primitive)
			continue;
		const SScenePrimitive &p = n->Primitives[k];
		// the material is a part of the mesh: every node that shows the same primitive takes it
		for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		{
			for (size_t j = 0; j < it->second.Primitives.size(); ++j)
			{
				const SScenePrimitive &q = it->second.Primitives[j];
				const bool same = (it->first == id && j == k)
				    || (p.FileMesh >= 0 ? (q.FileMesh == p.FileMesh && q.FilePrimitive == p.FilePrimitive) : (p.SceneMesh >= 0 && q.SceneMesh == p.SceneMesh));
				if (!same)
					continue;
				SMaterialAssignment a(it->first, (sint)j, material);
				bool known = false;
				for (const SMaterialAssignment &o : out)
					known = known || (o.Node == a.Node && o.Primitive == a.Primitive);
				if (!known)
					out.push_back(a);
			}
		}
	}
	return true;
}

bool CDocument::canAssignMaterial(TSceneNodeId id, sint primitive, TNodeId material, QString *reason) const
{
	QString why;
	if (m_Reloading)
		why = "The file is being loaded again: it takes edits when the load is done.";
	else if (m_LoadState != LoadLoaded)
		why = "The file is not loaded.";
	else if (readOnly())
		why = readOnlyReason();
	else if (material != NoNode && !node(material))
		why = QString("There is no material %1 in the document.").arg(material);
	std::vector<SMaterialAssignment> expanded;
	if (why.isEmpty() && !expandAssignment(id, primitive, material, expanded, &why) && why.isEmpty())
		why = "The node takes no material.";
	for (size_t i = 0; i < expanded.size() && why.isEmpty(); ++i)
	{
		if (m_Backend && !m_Backend->canAssignMaterial(*this, expanded[i].Node, expanded[i].Primitive, material, &why) && why.isEmpty())
			why = "The material cannot be written to the node in the file.";
		if (!m_Backend)
			why = "The document has no backend.";
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::assignMaterial(const std::vector<TSceneNodeId> &nodes, TNodeId material, sint primitive, QString *error)
{
	std::vector<SMaterialAssignment> expanded;
	for (TSceneNodeId id : nodes)
	{
		QString why;
		if (!canAssignMaterial(id, primitive, material, &why))
		{
			if (error)
			{
				const SSceneNode *n = sceneNode(id);
				*error = n ? QString("'%1': %2").arg(n->Name, why) : why;
			}
			return false;
		}
		std::vector<SMaterialAssignment> one;
		expandAssignment(id, primitive, material, one, nullptr);
		for (const SMaterialAssignment &a : one)
		{
			bool known = false;
			for (const SMaterialAssignment &o : expanded)
				known = known || (o.Node == a.Node && o.Primitive == a.Primitive);
			if (!known)
				expanded.push_back(a);
		}
	}
	std::vector<SMaterialAssignment> before, after;
	for (const SMaterialAssignment &a : expanded)
	{
		const SSceneNode *n = sceneNode(a.Node);
		const TNodeId current = a.Primitive < 0 ? n->Material : n->Primitives[a.Primitive].Material;
		if (current == material)
			continue;
		before.push_back(SMaterialAssignment(a.Node, a.Primitive, current));
		after.push_back(a);
	}
	if (after.empty())
		return true;
	// the undo text: the material and the nodes asked for, the nodes that share their mesh
	std::set<TSceneNodeId> asked(nodes.begin(), nodes.end()), touched;
	QStringList sharing;
	for (const SMaterialAssignment &a : after)
	{
		if (touched.insert(a.Node).second && !asked.count(a.Node))
			sharing << QString("'%1'").arg(sceneNode(a.Node)->Name);
	}
	QString target;
	std::set<TSceneNodeId> askedTouched;
	for (const SMaterialAssignment &a : after)
		if (asked.count(a.Node))
			askedTouched.insert(a.Node);
	if (askedTouched.size() == 1)
		target = QString("'%1'").arg(sceneNode(*askedTouched.begin())->Name);
	else
		target = QString("%1 nodes").arg(askedTouched.size());
	// the primitives of a node counted from 1, as the Scene panel and the view show them
	if (primitive >= 0)
		target = QString("primitive %1 of %2").arg(primitive + 1).arg(target);
	QString text = material == NoNode ? QString("Remove the material of %1").arg(target) : QString("Assign '%1' to %2").arg(node(material)->name(), target);
	if (!sharing.isEmpty())
		text += QString(" (the mesh is shared: %1 take%2 it too)").arg(sharing.join(", "), sharing.size() == 1 ? QString("s") : QString());
	m_UndoStack->push(new CAssignMaterialCommand(this, before, after, text));
	return true;
}

std::vector<SMaterialAssignment> CDocument::assignmentsSinceLoad() const
{
	std::vector<SMaterialAssignment> result;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		const SSceneNode *loaded = loadedSceneNode(it->first);
		if (!loaded)
			continue;
		if (it->second.Material != loaded->Material)
			result.push_back(SMaterialAssignment(it->first, -1, it->second.Material));
		for (size_t k = 0; k < it->second.Primitives.size() && k < loaded->Primitives.size(); ++k)
			if (it->second.Primitives[k].Material != loaded->Primitives[k].Material)
				result.push_back(SMaterialAssignment(it->first, (sint)k, it->second.Primitives[k].Material));
	}
	return result;
}

void CDocument::scheduleSceneRebuild(TSceneNodeId id)
{
	m_PendingSceneRebuild.insert(id);
	if (!m_RebuildTimer->isActive())
		m_RebuildTimer->start();
}

void CDocument::applyAssignments(const std::vector<SMaterialAssignment> &assignments)
{
	std::set<TNodeId> materials;
	QList<quint32> nodes;
	for (const SMaterialAssignment &a : assignments)
	{
		std::map<TSceneNodeId, SSceneNode>::iterator it = m_SceneNodes.find(a.Node);
		if (it == m_SceneNodes.end())
			continue;
		SSceneNode &n = it->second;
		if (a.Primitive >= (sint)n.Primitives.size())
			continue;
		TNodeId &slot = a.Primitive < 0 ? n.Material : n.Primitives[(size_t)a.Primitive].Material;
		materials.insert(slot);
		materials.insert(a.Material);
		slot = a.Material;
		if (!nodes.contains(a.Node))
			nodes.append(a.Node);
		scheduleSceneRebuild(a.Node);
	}
	materials.erase(NoNode);
	bool topChanged = false;
	if (m_TopLevelFromNodes)
	{
		const std::vector<TNodeId> top = topLevelFromNodes();
		topChanged = top != m_TopLevel;
		m_TopLevel = top;
	}
	// the uses of these materials changed, and the shapes that show them are built again
	for (TNodeId id : materials)
	{
		SMaterialChange change;
		change.Node = id;
		change.Rebuild = RebuildShape;
		emit materialChanged(change);
	}
	emit assignmentChanged(nodes);
	if (topChanged)
		emit structureChanged();
}

// ---------------------------------------------------------------------------------------------
// The NeL properties of the nodes

const CNodePropValues *CDocument::nodeProps(TSceneNodeId id) const
{
	static const CNodePropValues s_None;
	if (!sceneNode(id))
		return nullptr;
	std::map<TSceneNodeId, CNodePropValues>::const_iterator it = m_NodeProps.find(id);
	return it != m_NodeProps.end() ? &it->second : &s_None;
}

const CNodePropValues *CDocument::loadedNodeProps(TSceneNodeId id) const
{
	static const CNodePropValues s_None;
	if (!loadedSceneNode(id))
		return nullptr;
	std::map<TSceneNodeId, CNodePropValues>::const_iterator it = m_LoadedNodeProps.find(id);
	return it != m_LoadedNodeProps.end() ? &it->second : &s_None;
}

bool CDocument::nodePropsEdited(TSceneNodeId id) const
{
	const CNodePropValues *now = nodeProps(id);
	const CNodePropValues *loaded = loadedNodeProps(id);
	return now && loaded && *now != *loaded;
}

QString CDocument::nodePropsUnavailable() const
{
	if (m_Reloading)
		return "The file is being loaded again: it takes edits when the load is done.";
	if (m_LoadState != LoadLoaded)
		return "The file is not loaded.";
	if (readOnly())
		return readOnlyReason();
	QString why;
	if (!storesNodeProps(&why))
		return why;
	if (!m_Backend)
		return "The document has no backend.";
	return QString();
}

bool CDocument::storesNodeProps(QString *reason) const
{
	QString why;
	if (!m_Capabilities.CanEditNodeProps)
		why = m_Capabilities.NodePropsUnavailable.isEmpty() ? QString("This kind of model stores no NeL properties on its nodes.") : m_Capabilities.NodePropsUnavailable;
	else if (m_Backend)
		why = m_Backend->nodePropsUnavailable();
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::canEditNodeProp(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop, QString *reason) const
{
	// the document and its kind of file first: a model that stores no node properties says so whatever its nodes are
	QString why = nodePropsUnavailable();
	if (why.isEmpty() && !sceneNode(id))
		why = QString("There is no node %1 in the scene.").arg(id);
	else if (why.isEmpty() && (uint)prop >= (uint)NLSCENEPROPS::NodePropCount)
		why = "There is no such property.";
	else if (why.isEmpty())
	{
		// (whether the file can hold the row at all: asked with the value every row takes, its default)
		const NLSCENEPROPS::CPropValue value = NLSCENEPROPS::nodePropDefault(prop);
		if (!m_Backend->canEditNodeProp(*this, id, prop, &value, &why) && why.isEmpty())
			why = "The property cannot be written to the node in the file.";
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::setNodeProp(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, int interaction,
    QString *error)
{
	return pushNodePropEdit(nodes, prop, &value, interaction, error);
}

bool CDocument::resetNodeProp(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, QString *error)
{
	return pushNodePropEdit(nodes, prop, nullptr, 0, error);
}

namespace {

/// The nodes of a step in words: the name of one, the number of several
QString nodeStepTarget(const CDocument &document, const std::vector<TSceneNodeId> &nodes)
{
	std::set<TSceneNodeId> distinct(nodes.begin(), nodes.end());
	const SSceneNode *one = distinct.size() == 1 ? document.sceneNode(*distinct.begin()) : nullptr;
	return one ? QString("'%1'").arg(one->Name) : QString("%1 nodes").arg(distinct.size());
}

/// The names of nodes in words: "'a'", "'a' and 'b'", "'a', 'b' and 'c'"
QString nodeNameList(const CDocument &document, const std::vector<TSceneNodeId> &ids)
{
	QStringList names;
	for (TSceneNodeId id : ids)
		names << QString("'%1'").arg(document.sceneNode(id)->Name);
	if (names.size() < 2)
		return names.join(QString());
	const QString last = names.takeLast();
	return QString("%1 and %2").arg(names.join(", "), last);
}

/// The LOD lists of the nodes of a document by the nodes they name: every node of a name, as the export takes every node
/// whose name a LOD list holds for a LOD, which gives no shape of its own then (the case of the letters aside, as the
/// modelling program finds a node by its name)
class CLodLists
{
public:
	/// renamed: a node that has another name than the document gives it (the LOD lists as a rename leaves them)
	explicit CLodLists(const CDocument &document, TSceneNodeId renamed = NoSceneNode, const QString &name = QString())
	    : m_Document(document)
	{
		for (TSceneNodeId id : document.sceneNodeIds())
			m_NodesOfName[NLMISC::toLowerAscii(toUtf8(id == renamed ? name : document.sceneNode(id)->Name))].push_back(id);
	}

	/// The LOD list of a node in place of the one it holds
	void setList(TSceneNodeId id, const std::vector<std::string> &list) { m_Lists[id] = list; }

	/// The nodes the LOD list of a node names; the nodes of changed have list instead of their own
	std::vector<TSceneNodeId> named(TSceneNodeId id, const std::vector<TSceneNodeId> &changed, const std::vector<std::string> &list) const
	{
		std::vector<std::string> own;
		const bool replaced = std::find(changed.begin(), changed.end(), id) != changed.end();
		std::map<TSceneNodeId, std::vector<std::string>>::const_iterator given = m_Lists.find(id);
		if (!replaced && given != m_Lists.end())
			own = given->second;
		else if (!replaced)
			if (const CNodePropValues *values = m_Document.nodeProps(id))
				own = values->value(NLSCENEPROPS::LodNames).asStringList();
		std::vector<TSceneNodeId> out;
		for (const std::string &name : replaced ? list : own)
		{
			std::map<std::string, std::vector<TSceneNodeId>>::const_iterator it = m_NodesOfName.find(NLMISC::toLowerAscii(name));
			if (it != m_NodesOfName.end())
				out.insert(out.end(), it->second.begin(), it->second.end());
		}
		return out;
	}

	/// The nodes of a name (the case of the letters aside)
	std::vector<TSceneNodeId> nodesOf(const std::string &name) const
	{
		std::map<std::string, std::vector<TSceneNodeId>>::const_iterator it = m_NodesOfName.find(NLMISC::toLowerAscii(name));
		return it != m_NodesOfName.end() ? it->second : std::vector<TSceneNodeId>();
	}

	/// The ring of LOD lists that leads from a node back to it, in its order from the node: the node alone when its list
	/// names itself; empty when there is none
	std::vector<TSceneNodeId> ring(TSceneNodeId start, const std::vector<TSceneNodeId> &changed, const std::vector<std::string> &list) const
	{
		// breadth first: the shortest ring
		std::map<TSceneNodeId, TSceneNodeId> from;
		std::deque<TSceneNodeId> queue(1, start);
		while (!queue.empty())
		{
			const TSceneNodeId at = queue.front();
			queue.pop_front();
			for (TSceneNodeId next : named(at, changed, list))
			{
				if (next == start)
				{
					std::vector<TSceneNodeId> path;
					for (TSceneNodeId p = at; p != start; p = from[p])
						path.push_back(p);
					path.push_back(start);
					std::reverse(path.begin(), path.end());
					return path;
				}
				if (!from.count(next))
				{
					from[next] = at;
					queue.push_back(next);
				}
			}
		}
		return std::vector<TSceneNodeId>();
	}

private:
	const CDocument &m_Document;
	std::map<std::string, std::vector<TSceneNodeId>> m_NodesOfName;
	std::map<TSceneNodeId, std::vector<std::string>> m_Lists;
};

} // namespace

bool CDocument::setNodeProps(const std::vector<TSceneNodeId> &nodes, const std::vector<std::pair<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue>> &values,
    QString *error)
{
	if (values.size() == 1)
		return setNodeProp(nodes, values[0].first, values[0].second, 0, error);
	// every row is checked before one is stored: a call refused for one of its rows makes no step at all
	for (const std::pair<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue> &value : values)
	{
		SNodePropPlan plan;
		if (!planNodePropEdit(nodes, value.first, &value.second, plan, error))
			return false;
	}
	// one after another through one interaction: they merge into one step, and each sees what the ones before it
	// stored; the change is told once, at the end
	const int interaction = newInteraction();
	const QString text = QString("%1 NeL properties on %2").arg(values.size()).arg(nodeStepTarget(*this, nodes));
	++m_NodePropBatch;
	for (const std::pair<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue> &value : values)
	{
		if (!pushNodePropEdit(nodes, value.first, &value.second, interaction, error, text))
		{
			cancelNodePropEdits(interaction);
			endNodePropBatch(false);
			return false;
		}
	}
	endNodePropBatch(true);
	return true;
}

bool CDocument::resetNodeProps(const std::vector<TSceneNodeId> &nodes, const std::vector<NLSCENEPROPS::TNodeProp> &props, QString *error)
{
	if (props.size() == 1)
		return resetNodeProp(nodes, props[0], error);
	for (NLSCENEPROPS::TNodeProp prop : props)
	{
		SNodePropPlan plan;
		if (!planNodePropEdit(nodes, prop, nullptr, plan, error))
			return false;
	}
	const int interaction = newInteraction();
	const QString text = QString("Reset %1 NeL properties of %2").arg(props.size()).arg(nodeStepTarget(*this, nodes));
	++m_NodePropBatch;
	for (NLSCENEPROPS::TNodeProp prop : props)
	{
		if (!pushNodePropEdit(nodes, prop, nullptr, interaction, error, text))
		{
			cancelNodePropEdits(interaction);
			endNodePropBatch(false);
			return false;
		}
	}
	endNodePropBatch(true);
	return true;
}

void CDocument::endNodePropBatch(bool tell)
{
	m_NodePropBatch = 0;
	QList<quint32> nodes;
	QList<int> props;
	nodes.swap(m_BatchNodes);
	props.swap(m_BatchProps);
	if (tell && !nodes.isEmpty())
		emit nodePropsChanged(nodes, props);
}

bool CDocument::checkNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value, QString *reason,
    int *changes, QString *unchanged, bool *keepsStored) const
{
	SNodePropPlan plan;
	const bool taken = planNodePropEdit(nodes, prop, value, plan, reason);
	if (changes)
		*changes = (int)plan.Changes.size();
	if (unchanged)
		*unchanged = plan.Unchanged;
	if (keepsStored)
	{
		*keepsStored = false;
		for (const SNodePropChange &c : plan.Changes)
			*keepsStored = *keepsStored || (c.Prop == prop && c.After.Stored);
	}
	return taken;
}

bool CDocument::pushNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value, int interaction,
    QString *error, const QString &stepText)
{
	using namespace NLSCENEPROPS;
	SNodePropPlan plan;
	if (!planNodePropEdit(nodes, prop, value, plan, error))
		return false;
	if (plan.Changes.empty())
		return true;
	const QString label = nodePropLabel(prop);
	const QString target = plan.Changed.size() == 1 ? QString("'%1'").arg(sceneNode(*plan.Changed.begin())->Name) : QString("%1 nodes").arg(plan.Changed.size());
	QString text;
	if (!stepText.isEmpty())
		text = stepText;
	else if (!value)
		text = QString("Reset %1 of %2").arg(label, target);
	else if (value->type() == CPropValue::TypeBool)
		text = value->asBool() ? QString("%1 on %2").arg(label, target) : QString("%1 off on %2").arg(label, target);
	else
		text = QString("%1 %2 on %3").arg(label, nodePropValueText(prop, *value), target);
	if (!plan.ReplacedTexts.empty())
		text += " (a character the file cannot store was replaced by '_')";
	m_ReplacedNodeTexts.insert(m_ReplacedNodeTexts.end(), plan.ReplacedTexts.begin(), plan.ReplacedTexts.end());
	m_UndoStack->push(new CSetNodePropsCommand(this, plan.Changes, interaction, text));
	return true;
}

bool CDocument::planNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
    SNodePropPlan &plan, QString *error) const
{
	using namespace NLSCENEPROPS;
	plan = SNodePropPlan();
	const auto refuse = [error](const QString &why) {
		if (error)
			*error = why;
		return false;
	};
	if ((uint)prop >= (uint)NodePropCount)
		return refuse("There is no such property.");
	// the document and its kind of file first: a model that stores no node properties says so, whatever its nodes are
	const QString unavailable = nodePropsUnavailable();
	if (!unavailable.isEmpty())
		return refuse(unavailable);
	const QString label = nodePropLabel(prop);
	if (value)
	{
		std::string why;
		if (!nodePropAccepts(prop, *value, why))
			return refuse(QString("%1 is no value of '%2': %3").arg(nodePropValueText(prop, *value), label, fromUtf8(why)));
		// a name that ends up as the name of a file of the build is refused here as the export tools refuse it
		if (nodePropNamesFile(prop) && !value->asString().empty() && !NLMISC::CFile::isUsableFileName(value->asString(), &why))
			return refuse(QString("'%1' cannot be used for '%2': the export writes a file under this name, and %3.").arg(fromUtf8(value->asString()), label, fromUtf8(why)));
		if (prop == LodNames)
			for (const std::string &name : value->asStringList())
				if (name.empty())
					return refuse("A LOD list holds the names of nodes: an empty name names none.");
	}
	// the nodes the edit is for: a value goes to those the export reads the row on, the others are not touched
	std::vector<TSceneNodeId> targets;
	for (TSceneNodeId id : nodes)
	{
		const SSceneNode *n = sceneNode(id);
		if (!n)
			return refuse(QString("There is no node %1 in the scene.").arg(id));
		if (std::find(targets.begin(), targets.end(), id) != targets.end())
			continue;
		if (!value || nodePropApplies(*n, prop))
			targets.push_back(id);
	}
	if (targets.empty())
	{
		if (nodes.size() == 1)
			return refuse(QString("The export does not read '%1' on %2 ('%3').").arg(label, nodePropKindWords(*sceneNode(nodes[0])), sceneNode(nodes[0])->Name));
		return refuse(nodes.empty() ? QString("No node is given.") : QString("The export reads '%1' on none of these nodes.").arg(label));
	}
	// the LOD lists that name each other as the edit would leave them: a node in a LOD list gives no shape of its own
	std::unique_ptr<CLodLists> lodLists;
	if (value && prop == LodNames)
		lodLists.reset(new CLodLists(*this));
	// One root of a skeleton: the export of a model takes the node flagged Skeleton root, from the model file or its sidecar
	// alike, and refuses a second one (a kind of file that does not store the row refuses it per node, below)
	if (value && prop == SkeletonRoot && value->asBool())
	{
		std::vector<TSceneNodeId> becoming;
		for (TSceneNodeId id : targets)
			if (!nodeProps(id)->value(SkeletonRoot).asBool() && canEditNodeProp(id, prop))
				becoming.push_back(id);
		for (TSceneNodeId id : becoming.empty() ? std::vector<TSceneNodeId>() : sceneNodeIds())
		{
			if (std::find(becoming.begin(), becoming.end(), id) == becoming.end() && nodeProps(id)->value(SkeletonRoot).asBool())
				return refuse(QString("'%1' is the root of the skeleton already, and the export takes one root: take Skeleton root off '%1' first, then "
				                      "make '%2' the root.")
				        .arg(sceneNode(id)->Name, sceneNode(becoming[0])->Name));
		}
		if (becoming.size() > 1)
			return refuse(QString("A skeleton has one root, and the export refuses a model with two: make one of %1 the root.").arg(nodeNameList(*this, becoming)));
	}
	// the nodes the edit stores a value on: each can take it alone (below), and they must be able to take it together
	std::vector<TSceneNodeId> storing;
	for (TSceneNodeId id : targets)
	{
		const SSceneNode *n = sceneNode(id);
		QString why;
		if (!canEditNodeProp(id, prop, &why))
			return refuse(QString("'%1': %2").arg(n->Name, why));
		const CNodePropValues *now = nodeProps(id);
		// a node that exports with the value already, or stores nothing to take out, is left as it is: a ring of LOD lists it
		// is in stays as the file has it (a problem of the file, said on its list), and refuses no edit that keeps it so
		if (value ? now->value(prop) == *value : !now->state(prop).Stored)
			continue;
		if (lodLists)
		{
			const std::vector<TSceneNodeId> ring = lodLists->ring(id, targets, value->asStringList());
			if (ring.size() == 1)
				return refuse(QString("'%1' cannot be a LOD of itself: a node in a LOD list gives no shape of its own, so the export would write no shape "
				                      "of '%1'.")
				        .arg(n->Name));
			if (!ring.empty())
				return refuse(QString("With '%1' in the LOD list of '%2', the LOD lists of %3 would name each other in a ring: a node in a LOD list "
				                      "gives no shape of its own, so the export would write no shape of any of them.")
				        .arg(sceneNode(ring[1])->Name, n->Name, nodeNameList(*this, ring)));
		}
		if (value)
			storing.push_back(id);
		std::vector<std::pair<TNodeProp, SNodePropState>> after;
		uint replaced = 0;
		if (!m_Backend->nodePropEdit(*this, id, prop, value, after, &replaced, &why))
			return refuse(QString("'%1': %2").arg(n->Name, why.isEmpty() ? QString("the property cannot be written to the node in the file.") : why));
		bool changes = false;
		for (const std::pair<TNodeProp, SNodePropState> &state : after)
		{
			SNodePropChange c;
			c.Node = id;
			c.Prop = state.first;
			c.Before = now->state(state.first);
			c.After = state.second;
			if (c.Before == c.After)
				continue;
			plan.Changes.push_back(c);
			plan.Changed.insert(id);
			changes = true;
			if (replaced && state.first == prop)
			{
				SReplacedNodeText r;
				r.Node = id;
				r.Prop = prop;
				r.Stored = state.second;
				r.Line = QString("'%1': %2 is stored as %3: a .max file keeps this text in the Windows-1252 code page, and %4 of its characters "
				                 "that this code page does not have %5 replaced by '_'.")
				             .arg(n->Name, label, nodePropValueText(prop, state.second.Value))
				             .arg(replaced)
				             .arg(replaced == 1 ? QString("was") : QString("were"));
				plan.ReplacedTexts.push_back(r);
			}
		}
		// a value taken out that the file keeps all the same: it is a part of an entry of several properties, at its default
		if (!value && !changes && plan.Unchanged.isEmpty())
			plan.Unchanged = QString("The file keeps %1 of '%2' in one entry with other properties and cannot take it out alone; it holds its default, "
			                         "%3, already.")
			                     .arg(label, n->Name, nodePropValueText(prop, now->value(prop)));
	}
	QString together;
	if (storing.size() > 1 && !m_Backend->canEditNodePropsTogether(*this, storing, &together))
		return refuse(together);
	return true;
}

void CDocument::cancelNodePropEdits(int interaction)
{
	const CSetNodePropsCommand *last = interaction != 0 && m_UndoStack->index() > 0
	    ? dynamic_cast<const CSetNodePropsCommand *>(m_UndoStack->command(m_UndoStack->index() - 1))
	    : nullptr;
	if (!last || last->interaction() != interaction)
		return;
	// the step back through the gesture's interaction: the command it merges into ends where it started
	std::vector<SNodePropChange> back = last->changes();
	for (SNodePropChange &c : back)
		std::swap(c.Before, c.After);
	m_UndoStack->push(new CSetNodePropsCommand(this, back, interaction, last->text()));
}

void CDocument::applyNodeProps(const std::vector<SNodePropChange> &changes, bool forward)
{
	using namespace NLSCENEPROPS;
	QList<quint32> nodes;
	QList<int> props;
	std::vector<TNodePropRef> refs;
	bool names = false;
	for (const SNodePropChange &c : changes)
	{
		if (!m_SceneNodes.count(c.Node))
			continue;
		CNodePropValues &values = m_NodeProps[c.Node];
		values.setState(c.Prop, forward ? c.After : c.Before);
		if (values.empty())
			m_NodeProps.erase(c.Node);
		refs.push_back(TNodePropRef(c.Node, c.Prop));
		m_PendingPropRebuild.insert(TNodePropRef(c.Node, c.Prop));
		if (!nodes.contains(c.Node))
			nodes.append(c.Node);
		if (!props.contains((int)c.Prop))
			props.append((int)c.Prop);
		// (the switches that keep a node out of the shapes: the list of such a node is read by no build, which the problems of
		// the LOD lists that share a LOD with it say)
		names = names || c.Prop == LodNames || c.Prop == RadialNormal28 || c.Prop == RadialNormal29 || c.Prop == RadialNormal30 || c.Prop == RadialNormal31
		    || c.Prop == BoneScale || c.Prop == BoneScaleNameExt || nodePropSelectsShape(c.Prop);
	}
	if (refs.empty())
		return;
	if (m_Backend)
		m_Backend->nodePropsChanged(*this, refs);
	if (names)
		refreshNodePropProblems();
	if (!m_RebuildTimer->isActive())
		m_RebuildTimer->start();
	if (m_NodePropBatch)
	{
		// a call of several rows tells its step once, at its end (endNodePropBatch)
		for (quint32 node : nodes)
			if (!m_BatchNodes.contains(node))
				m_BatchNodes.append(node);
		for (int prop : props)
			if (!m_BatchProps.contains(prop))
				m_BatchProps.append(prop);
		return;
	}
	emit nodePropsChanged(nodes, props);
}

void CDocument::applySceneNodeName(TSceneNodeId id, const QString &name, const std::vector<SNodePropChange> &changes, bool forward)
{
	std::map<TSceneNodeId, SSceneNode>::iterator node = m_SceneNodes.find(id);
	if (node == m_SceneNodes.end())
		return;
	node->second.Name = name;
	QList<quint32> referrers;
	QList<int> props;
	std::vector<TNodePropRef> refs;
	for (const SNodePropChange &c : changes)
	{
		if (!m_SceneNodes.count(c.Node))
			continue;
		CNodePropValues &values = m_NodeProps[c.Node];
		values.setState(c.Prop, forward ? c.After : c.Before);
		if (values.empty())
			m_NodeProps.erase(c.Node);
		refs.push_back(TNodePropRef(c.Node, c.Prop));
		m_PendingPropRebuild.insert(TNodePropRef(c.Node, c.Prop));
		if (!referrers.contains(c.Node))
			referrers.append(c.Node);
		if (!props.contains((int)c.Prop))
			props.append((int)c.Prop);
	}
	if (m_Backend)
	{
		if (!refs.empty())
			m_Backend->nodePropsChanged(*this, refs);
		m_Backend->nodeNamesChanged(*this, std::vector<TSceneNodeId>(1, id));
	}
	m_PendingRenames.insert(id);
	// the references by name of every node: an ambiguous name may be one node's alone now, a name no node had may name this one
	refreshNodePropProblems();
	if (!m_RebuildTimer->isActive())
		m_RebuildTimer->start();
	emit sceneNodeRenamed(id, referrers, props);
}

void CDocument::refreshNodePropProblems()
{
	using namespace NLSCENEPROPS;
	m_NodePropProblems.clear();
	std::vector<TSceneNodeId> ids;
	std::vector<std::string> names, where;
	std::vector<const INodePropSource *> props;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		ids.push_back(it->first);
		names.push_back(toUtf8(it->second.Name));
		const SSceneNode *parent = sceneNode(it->second.Parent);
		where.push_back(parent ? "under '" + toUtf8(parent->Name) + "'" : std::string("at the top of the scene"));
		std::map<TSceneNodeId, CNodePropValues>::const_iterator stored = m_NodeProps.find(it->first);
		props.push_back(stored != m_NodeProps.end() ? &stored->second : nullptr);
	}
	std::vector<SNodeNameReference> refs;
	nodeNameReferences(names, props, refs);
	for (const SNodeNameReference &ref : refs)
	{
		if (ref.Named.size() == 1)
			continue;
		SNodePropProblem problem;
		problem.Prop = ref.Prop;
		problem.Name = fromUtf8(ref.Name);
		if (ref.Named.empty())
		{
			problem.Severity = SeverityWarning;
			if (ref.Prop == LodNames)
				problem.Text = QString("No node of the scene is named '%1': the export leaves this LOD out.").arg(fromUtf8(ref.Name));
			else if (ref.Prop == BoneScaleNameExt)
				problem.Text = QString("No node of the scene is named '%1'.").arg(fromUtf8(ref.Name));
			else
				problem.Text = QString("No node of the scene is named '%1': the export turns the normals of this smoothing group away from the origin of the "
				                       "object.")
				                   .arg(fromUtf8(ref.Name));
		}
		else
		{
			// (the pivot of a radial normal group: the export takes the nearest of the nodes of the name, and says so)
			const QString text = fromUtf8(ambiguousNodeReferenceText(names, where, ref));
			problem.Severity = nodePropIsRadialPivot(ref.Prop) ? SeverityWarning : SeverityError;
			problem.Text = text.startsWith("ASSET ERROR: ") ? text.mid(13) : text;
		}
		std::vector<SNodePropProblem> &of = m_NodePropProblems[ids[ref.Node]];
		if (std::find(of.begin(), of.end(), problem) == of.end())
			of.push_back(problem);
	}

	// a LOD list that names its own node, and LOD lists that name each other in a ring: a node in a LOD list gives no shape
	// of its own, so the export writes no shape of any of them (and says nothing of it)
	const CLodLists lodLists(*this);
	const std::vector<TSceneNodeId> asStored;
	// the nodes in a ring, and the nodes that list each node
	std::set<TSceneNodeId> inRing;
	std::map<TSceneNodeId, std::vector<TSceneNodeId>> listers;
	for (std::map<TSceneNodeId, CNodePropValues>::const_iterator it = m_NodeProps.begin(); it != m_NodeProps.end(); ++it)
	{
		if (!sceneNode(it->first))
			continue;
		for (TSceneNodeId named : lodLists.named(it->first, asStored, std::vector<std::string>()))
		{
			std::vector<TSceneNodeId> &of = listers[named];
			if (std::find(of.begin(), of.end(), it->first) == of.end())
				of.push_back(it->first);
		}
	}
	for (std::map<TSceneNodeId, CNodePropValues>::const_iterator it = m_NodeProps.begin(); it != m_NodeProps.end(); ++it)
	{
		const std::vector<std::string> list = it->second.value(LodNames).asStringList();
		if (list.empty() || !sceneNode(it->first))
			continue;
		const std::vector<TSceneNodeId> ring = lodLists.ring(it->first, asStored, list);
		if (ring.empty())
			continue;
		inRing.insert(it->first);
		SNodePropProblem problem;
		problem.Prop = LodNames;
		problem.Severity = SeverityError;
		// the name of the list that leads into the ring
		const std::string next = NLMISC::toLowerAscii(toUtf8(sceneNode(ring.size() == 1 ? ring[0] : ring[1])->Name));
		for (const std::string &name : list)
		{
			if (NLMISC::toLowerAscii(name) != next)
				continue;
			problem.Name = fromUtf8(name);
			break;
		}
		problem.Text = ring.size() == 1 ? QString("'%1' names itself in its LOD list: a node in a LOD list gives no shape of its own, so the export writes no "
		                                          "shape of '%1'. Take the name out of the list.")
		                                      .arg(sceneNode(it->first)->Name)
		                                : QString("The LOD lists of %1 name each other in a ring: a node in a LOD list gives no shape of its own, so the "
		                                          "export writes no shape of any of them. Take one of these names out of its list.")
		                                      .arg(nodeNameList(*this, ring));
		std::vector<SNodePropProblem> &of = m_NodePropProblems[it->first];
		if (std::find(of.begin(), of.end(), problem) == of.end())
			of.push_back(problem);
	}

	// a LOD list of a node that another LOD list names (a chain: A lists B, B lists C): the shape process gives such a node no
	// shape of its own and builds the shape of A with the LOD list of A alone, so the list of B is read by no build. A node it
	// names gives no shape of its own either (a node a LOD list names is a LOD, whatever that list's node is): it is in no
	// shape, unless the list of a node that gives one names it too
	for (std::map<TSceneNodeId, CNodePropValues>::const_iterator it = m_NodeProps.begin(); it != m_NodeProps.end(); ++it)
	{
		const std::vector<std::string> list = it->second.value(LodNames).asStringList();
		if (list.empty() || !sceneNode(it->first) || inRing.count(it->first))
			continue;
		std::vector<TSceneNodeId> masters = listers[it->first];
		masters.erase(std::remove(masters.begin(), masters.end(), it->first), masters.end());
		if (masters.empty())
			continue;
		const QString lodOf = QString("'%1' is a LOD of %2: the export gives it no shape of its own and does not read its LOD list")
		                          .arg(sceneNode(it->first)->Name, nodeNameList(*this, masters));
		for (const std::string &name : list)
		{
			// (a name no node has, or several have, is a problem of its own)
			const std::vector<TSceneNodeId> named = lodLists.nodesOf(name);
			if (named.size() != 1 || named[0] == it->first)
				continue;
			const TSceneNodeId lod = named[0];
			// the nodes whose list the export builds and that name it (lodListReadForShape: a node no LOD list names, in no
			// ring, that its own switches do not keep out of the shapes); and those that such a switch keeps out (flagged not
			// to export, a collision mesh, a portal or a cluster), whose list is read for no shape either
			std::vector<TSceneNodeId> built, switchedOff;
			for (TSceneNodeId lister : listers[lod])
			{
				if (lister == it->first)
					continue;
				const bool named = !listers[lister].empty() || inRing.count(lister) != 0;
				if (lodListReadForShape(*nodeProps(lister), named))
					built.push_back(lister);
				else if (!named)
					switchedOff.push_back(lister);
			}
			SNodePropProblem problem;
			problem.Prop = LodNames;
			problem.Name = fromUtf8(name);
			if (built.empty() && !switchedOff.empty())
			{
				problem.Severity = SeverityError;
				problem.Text = QString("%1, so '%2' is in no shape of the export: '%3' lists '%2' too, but gives no shape itself (it %4). Put '%2' into the "
				                       "LOD list of a node the export writes a shape of.")
				                   .arg(lodOf, sceneNode(lod)->Name, sceneNode(switchedOff[0])->Name, lodListUnreadWords(*nodeProps(switchedOff[0]), false));
			}
			else if (built.empty())
			{
				problem.Severity = SeverityError;
				problem.Text = QString("%1, so '%2' is in no shape of the export. Put '%2' into the LOD list of %3, or take '%4' out of %5.")
				                   .arg(lodOf, sceneNode(lod)->Name, masters.size() == 1 ? QString("'%1'").arg(sceneNode(masters[0])->Name) : QString("one of them"),
				                       sceneNode(it->first)->Name, masters.size() == 1 ? QString("it") : QString("their LOD lists"));
			}
			else
			{
				problem.Severity = SeverityWarning;
				problem.Text = QString("%1, so the name '%2' in it does nothing ('%3' is a LOD of %4 all the same).")
				                   .arg(lodOf, fromUtf8(name), sceneNode(lod)->Name, nodeNameList(*this, built));
			}
			std::vector<SNodePropProblem> &of = m_NodePropProblems[it->first];
			if (std::find(of.begin(), of.end(), problem) == of.end())
				of.push_back(problem);
		}
	}
}

std::vector<SNodePropProblem> CDocument::nodePropProblems(TSceneNodeId id) const
{
	std::map<TSceneNodeId, std::vector<SNodePropProblem>>::const_iterator it = m_NodePropProblems.find(id);
	return it != m_NodePropProblems.end() ? it->second : std::vector<SNodePropProblem>();
}

QString CDocument::nodePropNote(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop) const
{
	return m_Backend && sceneNode(id) && (uint)prop < (uint)NLSCENEPROPS::NodePropCount ? m_Backend->nodePropNote(*this, id, prop) : QString();
}

QString CDocument::nodePropConsequence(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop) const
{
	return m_Backend && sceneNode(id) && (uint)prop < (uint)NLSCENEPROPS::NodePropCount ? m_Backend->nodePropConsequence(*this, id, prop) : QString();
}

std::string CDocument::placementNote(TNodeId id, uint slot) const
{
	const CMaterialNode *n = node(id);
	if (!n || !m_Backend)
		return std::string();
	return NLMTLDOC::placementNote(n->params(), slot, [this, id](const NLMTL::CMaterialParams &params, bool turn) {
		return m_Backend->placementAnimationNote(*this, id, params, turn);
	});
}

QStringList CDocument::replacedNodeTextNotes() const
{
	QStringList lines;
	for (const SReplacedNodeText &r : m_ReplacedNodeTexts)
	{
		// an edit that was undone, or a text typed over since, is not told
		const CNodePropValues *now = nodeProps(r.Node);
		if (now && now->state(r.Prop) == r.Stored && !lines.contains(r.Line))
			lines << r.Line;
	}
	return lines;
}

// ---------------------------------------------------------------------------------------------
// The names of the nodes of the scene

namespace {

/// A file the export writes under the name of a node: what it is, and its name for a name of the node
struct SNamedFile
{
	QString What;
	std::string File;
};

/// The files the export writes under the name of a node, for that name: its shape (a node the shape process writes a shape
/// of; the name in lower case), its vegetable and its character LOD (a node of geometry at the top of the scene with
/// Vegetable or Export as Lod character on, not flagged not to export), its default animation (Automatic animation on, not
/// flagged not to export, no collision mesh)
std::vector<SNamedFile> filesNamedAfter(const SSceneNode &node, const CNodePropValues &props, const std::string &name)
{
	using namespace NLSCENEPROPS;
	std::vector<SNamedFile> files;
	const bool flaggedOff = props.value(DontExport).asBool();
	const bool topGeometry = node.Parent == NoSceneNode && (node.PropKinds & KindGeometry) && !flaggedOff;
	SNamedFile file;
	if (node.Export & ExportShape)
	{
		file.What = "its shape";
		file.File = NLMISC::toLowerAscii(name) + TOOLCONTRACTS::ShapeExtension;
		files.push_back(file);
	}
	if (topGeometry && props.value(Vegetable).asBool())
	{
		file.What = "its vegetable";
		file.File = name + TOOLCONTRACTS::VegetExtension;
		files.push_back(file);
	}
	if (topGeometry && props.value(CharacterLod).asBool())
	{
		file.What = "its character LOD";
		file.File = name + TOOLCONTRACTS::ClodExtension;
		files.push_back(file);
	}
	if (!flaggedOff && props.value(AutomaticAnimation).asBool() && !props.value(Collision).asBool() && !props.value(CollisionExterior).asBool())
	{
		file.What = "its default animation";
		file.File = name + TOOLCONTRACTS::AnimExtension;
		files.push_back(file);
	}
	return files;
}

/// A reference by name in words, as the node that makes it has it ("its LOD list")
QString referenceWords(NLSCENEPROPS::TNodeProp prop)
{
	if (prop == NLSCENEPROPS::LodNames)
		return "its LOD list";
	if (prop == NLSCENEPROPS::BoneScaleNameExt)
		return "its bone scale reference";
	return QString("its radial normals (%1)").arg(nodePropLabel(prop));
}

/// Whether a name makes a node a part of a skeleton to the shape process, with the nodes under it when it is at the top of
/// the scene: one that starts with Bip, in that case of the letters
bool namesSkeletonPart(const std::string &name)
{
	return name.size() >= 3 && name.compare(0, 3, "Bip") == 0;
}

/// When the Instance shape of a node names the shape of a name another node had (of has: that node, now named name): what
/// that is after the rename; empty when it names another shape
QString instanceShapeNote(const SSceneNode &node, const CNodePropValues &props, TSceneNodeId of, const QString &oldName, const QString &name)
{
	const QString shape = fromUtf8(props.value(NLSCENEPROPS::InstanceShape).asString());
	if (shape.isEmpty() || (shape.compare(oldName, Qt::CaseInsensitive) != 0 && shape.compare(oldName + TOOLCONTRACTS::ShapeExtension, Qt::CaseInsensitive) != 0))
		return QString();
	const QString written = fromUtf8(NLMISC::toLowerAscii(toUtf8(name))) + TOOLCONTRACTS::ShapeExtension;
	if (node.Id == of)
		return QString("The Instance shape of '%1' is '%2', the shape of the name '%3' it had: an instance group places that shape, not '%4', which the "
		               "export writes of the node now. Set the Instance shape again if it is to follow the name.")
		    .arg(name, shape, oldName, written);
	return QString("The Instance shape of '%1' is '%2', the shape of '%3' by the name it had: an instance group places that shape, not '%4', which the "
	               "export writes of '%3' now. Set the Instance shape of '%1' again if it is to follow the name.")
	    .arg(node.Name, shape, name, written);
}

/// What a rename changes for the zone export, in a sentence: the zones it writes with the names of now against those it
/// would write with the node renamed (IBackend::zoneExportWithName), and what it says of the new name. Empty when it
/// writes the same.
QString zoneRenameSentence(const CDocument &document, const SZoneExportByName &zones, const QString &name)
{
	const auto nameOf = [&document](TSceneNodeId id) {
		const SSceneNode *node = document.sceneNode(id);
		return node ? node->Name : QString("(a node the document does not have)");
	};
	const auto find = [](const std::vector<SZoneWritten> &written, TSceneNodeId id) -> const SZoneWritten * {
		for (const SZoneWritten &zone : written)
			if (zone.Node == id)
				return &zone;
		return nullptr;
	};
	const auto words = [&nameOf](const SZoneWritten &zone) {
		return zone.Brick.isEmpty() ? QString("the zone of '%1' (zone number %2, cell %3)").arg(nameOf(zone.Node), QString::number(zone.ZoneId), zone.Cell)
		                            : QString("the brick '%1' of the patch '%2'").arg(zone.Brick, nameOf(zone.Node));
	};
	QStringList parts;
	// (the direct zone process numbers its zone; a brick of the ligo export has its name from the file)
	bool numbered = false;
	for (const SZoneWritten &was : zones.Now)
	{
		numbered = numbered || was.Brick.isEmpty();
		const SZoneWritten *is = find(zones.Then, was.Node);
		if (!is || is->Brick != was.Brick)
			parts << QString("no longer writes %1").arg(words(was));
		else if (is->ZoneId != was.ZoneId)
			parts << QString("writes the zone of '%1' under zone number %2 (cell %3) in place of %4 (cell %5), which to the landscape is the zone of another "
			                 "cell")
			             .arg(nameOf(was.Node), QString::number(is->ZoneId), is->Cell, QString::number(was.ZoneId), was.Cell);
	}
	for (const SZoneWritten &is : zones.Then)
	{
		numbered = numbered || is.Brick.isEmpty();
		const SZoneWritten *was = find(zones.Now, is.Node);
		if (!was || was->Brick != is.Brick)
			parts << QString("writes %1").arg(words(is));
	}
	if (parts.isEmpty())
		return QString();
	QString what = parts.join(" and ");
	if (zones.Then.empty())
		what += numbered ? QString(", and writes no zone of this file") : QString(", and writes no brick of this file");
	QString sentence = numbered ? QString("The zone export takes the number of the zone it writes from the name of its patch: renamed to '%1', it %2.").arg(name, what)
	                            : QString("Renamed to '%1', the zone export %2.").arg(name, what);
	if (!zones.Says.isEmpty())
		sentence += QString(" It then says: %1").arg(zones.Says.join(" "));
	return sentence;
}

} // namespace

QString CDocument::sceneNodeRenameUnavailable() const
{
	if (m_Reloading)
		return "The file is being loaded again: it takes edits when the load is done.";
	if (m_LoadState != LoadLoaded)
		return "The file is not loaded.";
	if (readOnly())
		return readOnlyReason();
	if (!m_Backend)
		return "The document has no backend.";
	return QString();
}

bool CDocument::canRenameSceneNode(TSceneNodeId id, QString *reason) const
{
	QString why = sceneNodeRenameUnavailable();
	if (why.isEmpty() && !sceneNode(id))
		why = QString("There is no node %1 in the scene.").arg(id);
	else if (why.isEmpty() && !m_Backend->canRenameNode(*this, id, nullptr, &why) && why.isEmpty())
		why = QString("'%1' cannot be renamed in this file.").arg(sceneNode(id)->Name);
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CDocument::checkSceneNodeRename(TSceneNodeId id, const QString &name, QString *reason, int *references, QStringList *consequences,
    int *general) const
{
	SNodeRenamePlan plan;
	const bool taken = planSceneNodeRename(id, name, plan, reason);
	if (references)
		*references = taken ? plan.References : 0;
	if (consequences)
		*consequences = taken ? plan.Consequences : QStringList();
	if (general)
		*general = taken ? plan.General : 0;
	return taken;
}

bool CDocument::renameSceneNode(TSceneNodeId id, const QString &name, QString *error, QStringList *consequences)
{
	if (consequences)
		consequences->clear();
	SNodeRenamePlan plan;
	if (!planSceneNodeRename(id, name, plan, error))
		return false;
	if (plan.From == plan.To)
		return true;
	if (consequences)
		*consequences = plan.Consequences;
	m_ReplacedNodeTexts.insert(m_ReplacedNodeTexts.end(), plan.ReplacedTexts.begin(), plan.ReplacedTexts.end());
	m_UndoStack->push(new CRenameSceneNodeCommand(this, id, plan.From, plan.To, plan.Changes, plan.Text));
	return true;
}

bool CDocument::sceneNodeNameEdited(TSceneNodeId id) const
{
	const SSceneNode *now = sceneNode(id);
	const SSceneNode *loaded = loadedSceneNode(id);
	return now && loaded && now->Name != loaded->Name;
}

QStringList CDocument::sceneNodeNameNotes(TSceneNodeId id) const
{
	QStringList notes;
	const SSceneNode *now = sceneNode(id);
	const CNodePropValues *props = nodeProps(id);
	if (!now || !props)
		return notes;
	// An Instance shape that names the shape of the name a node had when the file was loaded or last saved: said of the
	// node whose Instance shape it is and of the node that was renamed, while the name differs from the file
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator renamed = m_SceneNodes.begin(); renamed != m_SceneNodes.end(); ++renamed)
	{
		const SSceneNode *loaded = loadedSceneNode(renamed->first);
		if (!loaded || loaded->Name == renamed->second.Name)
			continue;
		if (renamed->first != id)
		{
			// (another node was renamed: the Instance shape of this one)
			const QString note = instanceShapeNote(*now, *props, renamed->first, loaded->Name, renamed->second.Name);
			if (!note.isEmpty())
				notes << note;
			continue;
		}
		// (this node was renamed: its own Instance shape, then those of the other nodes)
		const QString own = instanceShapeNote(*now, *props, id, loaded->Name, now->Name);
		if (!own.isEmpty())
			notes << own;
		for (std::map<TSceneNodeId, SSceneNode>::const_iterator other = m_SceneNodes.begin(); other != m_SceneNodes.end(); ++other)
		{
			if (other->first == id)
				continue;
			const QString note = instanceShapeNote(other->second, *nodeProps(other->first), id, loaded->Name, now->Name);
			if (!note.isEmpty())
				notes << note;
		}
	}
	return notes;
}

bool CDocument::planSceneNodeRename(TSceneNodeId id, const QString &name, SNodeRenamePlan &plan, QString *error) const
{
	using namespace NLSCENEPROPS;
	plan = SNodeRenamePlan();
	const auto refuse = [error](const QString &why) {
		if (error)
			*error = why;
		return false;
	};
	// the document, the node and whether its file takes a name for it, then the name
	QString why;
	if (!canRenameSceneNode(id, &why))
		return refuse(why);
	const SSceneNode *node = sceneNode(id);
	plan.Node = id;
	plan.From = node->Name;
	plan.To = name;
	if (name.isEmpty())
		return refuse(QString("'%1' needs a name: the export names the files of a node after it.").arg(node->Name));
	if (name == node->Name)
		return true;
	const std::string from = toUtf8(node->Name);
	const std::string to = toUtf8(name);
	// (a lone half of a pair of UTF-16 code units is no character: it would not come back as typed)
	if (fromUtf8(to) != name)
		return refuse(QString("'%1' holds a part of a character that is no character on its own: type the name again.").arg(name));
	if (!m_Backend->canRenameNode(*this, id, &name, &why))
		return refuse(why.isEmpty() ? QString("'%1' cannot take the name '%2' in this file.").arg(node->Name, name) : why);
	// a second root of the skeleton: the skeleton and animation exports start from the node named Bip01 at any depth of the
	// scene, found without the case of the letters, and refuse several, as nothing the file stores says which one is meant
	if (nodeNameIsSkeletonRoot(to) && !nodeNameIsSkeletonRoot(from))
	{
		for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		{
			if (it->first == id || !nodeNameIsSkeletonRoot(toUtf8(it->second.Name)))
				continue;
			const SSceneNode *parent = sceneNode(it->second.Parent);
			return refuse(QString("'%1' cannot be named '%2': the skeleton and animation exports start from the node named Bip01, wherever it is in the scene "
			                      "and whatever the case of its letters, and '%3' (%4) has that name already. With two nodes of the name, which of them 3ds "
			                      "Max finds is in nothing the file stores, and the exports write neither the skeleton nor the animation. Rename '%3' first, "
			                      "or choose another name.")
			        .arg(node->Name, name, it->second.Name, parent ? QString("under '%1'").arg(parent->Name) : QString("at the top of the scene")));
		}
	}
	// the name of another node, the case of the letters aside: the export writes the files of a node under its name, and a
	// reference by name takes no case
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		if (it->first == id || it->second.Name.compare(name, Qt::CaseInsensitive) != 0)
			continue;
		const SSceneNode *parent = sceneNode(it->second.Parent);
		return refuse(QString("Another node of the scene is named '%1' (%2): the export names the files of a node after it, and two names that differ only by "
		                      "the case of their letters name one file and are one name to a LOD list. Choose a name no other node has.")
		        .arg(it->second.Name, parent ? QString("under '%1'").arg(parent->Name) : QString("at the top of the scene")));
	}
	// the files the export writes under the name of the node, which the export tools refuse a name for that cannot name them
	const CNodePropValues &props = *nodeProps(id);
	for (const SNamedFile &file : filesNamedAfter(*node, props, to))
	{
		std::string reason;
		if (!NLMISC::CFile::isUsableFileName(file.File, &reason))
			return refuse(QString("'%1' cannot be the name of '%2': the export writes %3 under it ('%4'), and %5.")
			        .arg(name, node->Name, file.What, fromUtf8(file.File), fromUtf8(reason)));
	}

	// the references by name of the scene (NLSCENEPROPS::nodeNameReferences): the nodes in the order of the document
	std::vector<TSceneNodeId> ids;
	std::vector<std::string> names;
	std::vector<const INodePropSource *> sources;
	std::map<TSceneNodeId, size_t> indexOf;
	size_t self = 0;
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		if (it->first == id)
			self = ids.size();
		indexOf[it->first] = ids.size();
		ids.push_back(it->first);
		names.push_back(toUtf8(it->second.Name));
		std::map<TSceneNodeId, CNodePropValues>::const_iterator stored = m_NodeProps.find(it->first);
		sources.push_back(stored != m_NodeProps.end() ? &stored->second : nullptr);
	}
	std::vector<SNodeNameReference> before;
	nodeNameReferences(names, sources, before);
	// the rows of the references that named the node and no other one, or that the node makes by its own name (its bone scale
	// reference), with the value that makes each name the same node after the rename; and that node, by the place of the
	// reference
	std::map<TNodePropRef, CPropValue> rows;
	std::map<size_t, size_t> follows;
	const std::string fromLower = NLMISC::toLowerAscii(from);
	for (size_t r = 0; r < before.size(); ++r)
	{
		const SNodeNameReference &ref = before[r];
		if (ref.Named.size() != 1)
			continue;
		const bool namesNode = ref.Named[0] == self;
		const bool byOwnName = ref.Prop == BoneScaleNameExt && ref.Node == self;
		if (!namesNode && !byOwnName)
			continue;
		follows[r] = ref.Named[0];
		const TSceneNodeId namer = ids[ref.Node];
		const CNodePropValues *values = nodeProps(namer);
		const TNodePropRef key(namer, ref.Prop);
		if (ref.Prop == LodNames)
		{
			std::vector<std::string> list = rows.count(key) ? rows[key].asStringList() : values->value(LodNames).asStringList();
			for (std::string &entry : list)
				if (NLMISC::toLowerAscii(entry) == fromLower)
					entry = to;
			rows[key] = CPropValue::fromStringList(list);
		}
		else if (ref.Prop == BoneScaleNameExt)
		{
			// the name of the bone with the extension: the extension that gives the name of the node it names after the rename
			const std::string bone = byOwnName ? to : names[ref.Node];
			const std::string target = namesNode ? to : names[ref.Named[0]];
			const QString ext = fromUtf8(values->value(BoneScaleNameExt).asString());
			if (target.size() <= bone.size() || NLMISC::toLowerAscii(target.substr(0, bone.size())) != NLMISC::toLowerAscii(bone))
			{
				if (byOwnName)
					return refuse(QString("'%1' takes its bone scale from '%2', which it names by its own name and the extension '%3': '%2' does not start "
					                      "with '%4', so no extension would name it after the rename. Choose a name that '%2' starts with, or set the "
					                      "Bone Scale of '%1' otherwise first.")
					        .arg(node->Name, fromUtf8(names[ref.Named[0]]), ext, name));
				return refuse(QString("The bone '%1' takes its scale from '%2', which it names by its own name and the extension '%3': '%4' does not start "
				                      "with '%1', so no extension would name the node after the rename. Choose a name that starts with '%1', or set the "
				                      "Bone Scale of '%1' otherwise first.")
				        .arg(fromUtf8(names[ref.Node]), node->Name, ext, name));
			}
			rows[key] = CPropValue::fromString(target.substr(bone.size()));
		}
		else
		{
			// the pivot of a radial normal group
			rows[key] = CPropValue::fromString(to);
		}
	}
	// the rows as the file will hold them (a .max file keeps them in the Windows-1252 code page, with '_' for what it has not)
	std::map<TNodePropRef, SNodePropState> stored;
	std::set<TNodePropRef> replacedRows;
	for (std::map<TNodePropRef, CPropValue>::const_iterator it = rows.begin(); it != rows.end(); ++it)
	{
		const TSceneNodeId namer = it->first.first;
		const TNodeProp prop = it->first.second;
		const SSceneNode *n = sceneNode(namer);
		const CNodePropValues *now = nodeProps(namer);
		std::vector<std::pair<TNodeProp, SNodePropState>> after;
		uint replaced = 0;
		if (!m_Backend->nodePropEdit(*this, namer, prop, &it->second, after, &replaced, &why))
		{
			const QString reason = why.isEmpty() ? QString("the property cannot be written to the node") : why;
			return refuse(QString("'%1' names '%2' in %3, and the file cannot take the new name there: %4%5 Change %3 in 3ds Max first, or rename the node there.")
			        .arg(n->Name, node->Name, referenceWords(prop), reason, reason.endsWith('.') ? QString() : QString(".")));
		}
		for (const std::pair<TNodeProp, SNodePropState> &state : after)
		{
			SNodePropChange c;
			c.Node = namer;
			c.Prop = state.first;
			c.Before = now->state(state.first);
			c.After = state.second;
			if (state.first == prop)
				stored[it->first] = state.second;
			if (c.Before != c.After)
				plan.Changes.push_back(c);
		}
		if (!replaced)
			continue;
		replacedRows.insert(it->first);
		SReplacedNodeText r;
		r.Node = namer;
		r.Prop = prop;
		r.Stored = stored[it->first];
		// the text the reference holds now: the entry of a list that took the name, the value of another row
		std::string held = r.Stored.Value.asString();
		if (prop == LodNames)
		{
			const std::vector<std::string> &given = it->second.asStringList();
			const std::vector<std::string> &kept = r.Stored.Value.asStringList();
			for (size_t i = 0; i < given.size() && i < kept.size(); ++i)
			{
				if (given[i] != to)
					continue;
				held = kept[i];
				break;
			}
		}
		r.Line = QString("'%1' holds the name '%2' in %3 as '%4': a .max file keeps that text in the Windows-1252 code page, which has not every character "
		                 "of the name, so %3 names no node there now.")
		             .arg(n->Name, name, referenceWords(prop), fromUtf8(held));
		plan.ReplacedTexts.push_back(r);
		plan.Consequences << r.Line;
	}
	// the references as the rename leaves them: each one that followed names its node after it, or no node where the file keeps
	// the text otherwise (said in the consequences); never another node
	std::vector<std::string> namesAfter = names;
	std::vector<SNodeNameReference> after;
	{
		namesAfter[self] = to;
		std::vector<CNodePropValues> valuesAfter(ids.size());
		for (size_t i = 0; i < ids.size(); ++i)
			if (sources[i])
				valuesAfter[i] = *static_cast<const CNodePropValues *>(sources[i]);
		for (const SNodePropChange &c : plan.Changes)
			valuesAfter[indexOf[c.Node]].setState(c.Prop, c.After);
		std::vector<const INodePropSource *> sourcesAfter;
		for (size_t i = 0; i < ids.size(); ++i)
			sourcesAfter.push_back(&valuesAfter[i]);
		nodeNameReferences(namesAfter, sourcesAfter, after);
		if (after.size() != before.size())
			return refuse(QString("The references by name of the scene would not be the same after the rename of '%1' (%2 before, %3 after): it is not made.")
			        .arg(node->Name, QString::number(before.size()), QString::number(after.size())));
		for (std::map<size_t, size_t>::const_iterator f = follows.begin(); f != follows.end(); ++f)
		{
			const SNodeNameReference &ref = after[f->first];
			if (ref.Named.size() == 1 && ref.Named[0] == f->second)
				continue;
			const bool replaced = replacedRows.count(TNodePropRef(ids[ref.Node], ref.Prop)) != 0;
			if (replaced && ref.Named.empty())
				continue;
			QStringList others;
			for (size_t n : ref.Named)
				others << QString("'%1'").arg(fromUtf8(namesAfter[n]));
			return refuse(replaced ? QString("With the name '%1', '%2' would hold '%3' in %4 (a .max file keeps that text in the Windows-1252 code page, which "
			                                 "has not every character of the name), and that names %5. Choose a name of characters of that code page.")
			                             .arg(name, fromUtf8(namesAfter[ref.Node]), fromUtf8(ref.Name), referenceWords(ref.Prop), others.join(", "))
			                       : QString("With the name '%1', %2 of '%3' would name %4: it is not made.")
			                             .arg(name, referenceWords(ref.Prop), fromUtf8(namesAfter[ref.Node]), others.isEmpty() ? QString("no node") : others.join(", ")));
		}
	}
	// a LOD list that would name its own node, or close a ring of LOD lists: no shape of any of those nodes comes out of the
	// export (the rings the file has already are its own, said on their lists)
	{
		const CLodLists now(*this);
		CLodLists then(*this, id, name);
		for (const SNodePropChange &c : plan.Changes)
			if (c.Prop == LodNames)
				then.setList(c.Node, c.After.Stored ? c.After.Value.asStringList() : std::vector<std::string>());
		const std::vector<TSceneNodeId> none;
		const std::vector<std::string> noList;
		const auto nameAfter = [this, id, &name](TSceneNodeId n) { return n == id ? name : sceneNode(n)->Name; };
		for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
		{
			const std::vector<TSceneNodeId> ring = then.ring(it->first, none, noList);
			if (ring.empty() || !now.ring(it->first, none, noList).empty())
				continue;
			if (ring.size() == 1)
				return refuse(QString("With the name '%1', the LOD list of '%2' would name its own node: a node in a LOD list gives no shape of its own, so the "
				                      "export would write no shape of '%2'. Take the name out of that list first, or choose another name.")
				        .arg(name, nameAfter(ring[0])));
			QStringList members;
			for (TSceneNodeId n : ring)
				members << QString("'%1'").arg(nameAfter(n));
			const QString last = members.takeLast();
			return refuse(QString("With the name '%1', the LOD lists of %2 and %3 would name each other in a ring: a node in a LOD list gives no shape of its "
			                      "own, so the export would write no shape of any of them. Take a name out of one of these lists first, or choose another "
			                      "name.")
			        .arg(name, members.join(", "), last));
		}
	}

	// the name of the step, and what the rename says besides
	int lists = 0, pivots = 0, bones = 0;
	for (const SNodePropChange &c : plan.Changes)
	{
		if (c.Prop == LodNames)
			++lists;
		else if (c.Prop == BoneScaleNameExt)
			++bones;
		else
			++pivots;
	}
	plan.References = lists + pivots + bones;
	QStringList parts;
	if (lists)
		parts << (lists == 1 ? QString("1 LOD list") : QString("%1 LOD lists").arg(lists));
	if (pivots)
		parts << (pivots == 1 ? QString("1 radial normal group") : QString("%1 radial normal groups").arg(pivots));
	if (bones)
		parts << (bones == 1 ? QString("1 bone scale") : QString("%1 bone scales").arg(bones));
	plan.Text = QString("Rename '%1' to '%2'").arg(plan.From, plan.To);
	if (!parts.isEmpty())
	{
		const QString last = parts.takeLast();
		plan.Text += QString(" (and in %1)").arg(parts.isEmpty() ? last : QString("%1 and %2").arg(parts.join(", "), last));
	}
	if (!plan.ReplacedTexts.empty())
		plan.Text += " (a character the file cannot store was replaced by '_' there)";

	// What the rename changes for the export beyond the name of the node, a sentence each (a reference that followed into a
	// text the file stores otherwise is said above). The words for what the export does are those of the export tools: the
	// shape process for the LOD lists, the pivots of radial normals and the files, the skeleton and animation exports for the
	// root of a skeleton, the instance group export for the names of a group, the reference exporter plugin for what the
	// headless tools do not read (the bone scale references).
	QStringList &said = plan.Consequences;
	const auto where = [this](TSceneNodeId n) {
		const SSceneNode *parent = sceneNode(sceneNode(n)->Parent);
		return parent ? QString("under '%1'").arg(parent->Name) : QString("at the top of the scene");
	};
	// whether a LOD list names a node, by the references of the scene before or after the rename
	const auto lodNamed = [](const std::vector<SNodeNameReference> &refs, size_t n) {
		for (const SNodeNameReference &ref : refs)
			if (ref.Prop == LodNames && std::find(ref.Named.begin(), ref.Named.end(), n) != ref.Named.end())
				return true;
		return false;
	};
	// whether the shape process reads the LOD list of a node for a shape once the node is renamed (lodListReadForShape: a
	// rename changes which nodes the lists name, and no switch of a node), why not, and whether a list that is read, other
	// than that of a reference, names a node then
	const auto listReadThen = [&](size_t n) { return lodListReadForShape(*nodeProps(ids[n]), lodNamed(after, n)); };
	const auto unreadThen = [&](size_t n) {
		return QString("'%1' %2").arg(fromUtf8(namesAfter[n]), lodListUnreadWords(*nodeProps(ids[n]), lodNamed(after, n)));
	};
	const auto inAnotherReadList = [&](size_t n, size_t except) {
		for (size_t k = 0; k < after.size(); ++k)
			if (k != except && after[k].Prop == LodNames && std::find(after[k].Named.begin(), after[k].Named.end(), n) != after[k].Named.end()
			    && listReadThen(after[k].Node))
				return true;
		return false;
	};
	const bool lodAfter = lodNamed(after, self);
	const bool geometry = (node->PropKinds & KindGeometry) != 0;
	const bool shapeNow = (node->Export & ExportShape) != 0;
	const QString ownShape = fromUtf8(NLMISC::toLowerAscii(from)) + TOOLCONTRACTS::ShapeExtension;

	// 1. The references by name that did not follow, as they named no node or several, and that name other nodes after the
	// rename. The shape process gives a node that a LOD list names no shape of its own, builds the shape of the node of the
	// list with the one node of each name of it, and builds no shape of a node whose list holds a name several nodes have.
	for (size_t r = 0; r < before.size(); ++r)
	{
		const SNodeNameReference &was = before[r], &is = after[r];
		if (follows.count(r) || was.Named == is.Named)
			continue;
		const QString namer = fromUtf8(names[was.Node]);
		if (was.Prop == BoneScaleNameExt && was.Node == self)
		{
			// the bone scale reference of the node itself is its own name with the extension: another name after the rename
			const QString start = QString("'%1' takes its bone scale from the node that its own name and its bone reference name extension name together, '%2' "
			                              "now, a name %3: renamed to '%4', ")
			                          .arg(node->Name, fromUtf8(was.Name),
			                              was.Named.empty() ? QString("no node has") : QString("%1 nodes have").arg(was.Named.size()), name);
			if (is.Named.size() == 1)
			{
				said << start + QString("it takes it from '%1', which an export from 3ds Max then measures the scale of the bone against.").arg(fromUtf8(is.Name));
			}
			else if (is.Named.size() > 1 && was.Named.empty())
			{
				QStringList nodes;
				for (size_t n : is.Named)
					nodes << QString("'%1' %2").arg(fromUtf8(namesAfter[n]), where(ids[n]));
				said << start + QString("that is '%1', a name %2 nodes have (%3), which is an error of the file: no export follows a name several nodes have. Give "
				                        "each of these nodes a name of its own, or choose another name for '%4'.")
				                    .arg(fromUtf8(is.Name), QString::number(is.Named.size()), nodes.join("; "), node->Name);
			}
			continue;
		}
		const bool selfWas = std::find(was.Named.begin(), was.Named.end(), self) != was.Named.end();
		const bool selfIs = std::find(is.Named.begin(), is.Named.end(), self) != is.Named.end();
		QString head;
		if (was.Prop == LodNames)
			head = QString("'%1' names '%2' in its LOD list").arg(namer, fromUtf8(was.Name));
		else if (was.Prop == BoneScaleNameExt)
			head = QString("'%1' takes its bone scale from the node named '%2' (its own name with its bone reference name extension)").arg(namer, fromUtf8(was.Name));
		else
			head = QString("'%1' names '%2' as the pivot of its radial normals (%3)").arg(namer, fromUtf8(was.Name), nodePropLabel(was.Prop));
		if (selfIs && !selfWas)
		{
			// a name no node had: it names this node after the rename
			QString tail;
			if (was.Prop == LodNames)
			{
				// (the list of a node that gives no shape, a LOD itself or a node its own switches keep out, is read by no build:
				// the node is in a shape then only where a list that is read names it too, which the sentence of that list says)
				const bool listRead = listReadThen(was.Node);
				const QString unread = listRead ? QString() : unreadThen(was.Node);
				if (listRead && shapeNow)
					tail = QString("'%1' is the LOD it names, so the export builds it into the shape of '%2' and no longer writes its own shape ('%3')")
					           .arg(node->Name, namer, ownShape);
				else if (listRead && geometry)
					tail = QString("'%1' is the LOD it names, so the export builds it into the shape of '%2'").arg(node->Name, namer);
				else if (listRead)
					tail = QString("'%1' is the LOD it names, and the export finds no mesh on it for the shape of '%2'").arg(node->Name, namer);
				else if (inAnotherReadList(self, r))
					tail = QString("'%1' is the LOD it names, but %2, and no build reads its LOD list").arg(node->Name, unread);
				else if (shapeNow)
					tail = QString("'%1' is the LOD it names, so the export no longer writes its own shape ('%3') and builds it into no other: %2, and no "
					               "build reads its LOD list")
					           .arg(node->Name, unread, ownShape);
				else
					tail = QString("'%1' is the LOD it names, in no shape of the export: %2, and no build reads its LOD list").arg(node->Name, unread);
			}
			else if (was.Prop == BoneScaleNameExt)
			{
				tail = QString("'%1' is that node, which an export from 3ds Max then measures the scale of the bone against").arg(node->Name);
			}
			else
			{
				tail = QString("'%1' is that pivot, which the export then turns the normals of that smoothing group away from").arg(node->Name);
			}
			said << QString("%1, and no node has that name now: renamed to '%2', %3.").arg(head, name, tail);
		}
		else if (selfWas && !selfIs)
		{
			// a name the node shared with others, which no export followed: one node less has it
			const QString ownAgain = was.Prop == LodNames && !lodAfter && geometry
			    ? QString("; '%1' is no LOD by its name then, and the export writes a shape of its own of it again unless its other properties keep it out")
			          .arg(node->Name)
			    : QString();
			// (a list that no build reads keeps no shape from being built: its node gives none whatever the list holds)
			const QString notFollowed = was.Prop == LodNames
			    ? (lodListReadForShape(*nodeProps(ids[was.Node]), lodNamed(before, was.Node))
			              ? QString("so that no export follows it and builds no shape of '%1'").arg(namer)
			              : QString("so that no export follows it"))
			    : was.Prop == BoneScaleNameExt ? QString("so that no export follows it")
			                                   : QString("so that the export takes the nearest of them to '%1' as the pivot").arg(namer);
			if (is.Named.size() == 1)
			{
				const TSceneNodeId other = ids[is.Named[0]];
				QString tail;
				if (was.Prop == LodNames && !listReadThen(was.Node))
					tail = inAnotherReadList(is.Named[0], r)
					    ? QString("which is that LOD then, though %1, and no build reads its LOD list").arg(unreadThen(was.Node))
					    : QString("which is that LOD then, in no shape of the export: %1, and no build reads its LOD list").arg(unreadThen(was.Node));
				else if (was.Prop == LodNames && (sceneNode(other)->PropKinds & KindGeometry))
					tail = QString("which the export then builds into the shape of '%1' as that LOD").arg(namer);
				else if (was.Prop == LodNames)
					tail = QString("on which the export then finds no mesh for the shape of '%1'").arg(namer);
				else if (was.Prop == BoneScaleNameExt)
					tail = QString("which an export from 3ds Max then measures the scale of the bone against");
				else
					tail = QString("which is that pivot then");
				said << QString("%1, a name two nodes have now ('%2' %3 and '%4' %5), %6: renamed to '%7', '%2' leaves the name to the other node, %8%9.")
				            .arg(head, node->Name, where(id), sceneNode(other)->Name, where(other), notFollowed, name, tail, ownAgain);
			}
			else if (was.Prop == LodNames)
			{
				said << QString("%1, a name %2 nodes have now, %3: renamed to '%4', '%5' is no longer one of them, but %6 nodes still have the name and the "
				                "error of the file stays%7.")
				            .arg(head, QString::number(was.Named.size()), notFollowed, name, node->Name, QString::number(is.Named.size()), ownAgain);
			}
			else if (was.Prop != BoneScaleNameExt)
			{
				// a pivot: the nearest of the nodes that keep the name, which may be another node than before (no export follows a bone
				// scale reference of a name several nodes have, before the rename or after it: nothing to say of it)
				said << QString("%1, a name %2 nodes have now, %3: renamed to '%4', '%5' is no longer one of them, and the export takes the nearest of the "
				                "%6 nodes that still have the name.")
				            .arg(head, QString::number(was.Named.size()), notFollowed, name, node->Name, QString::number(is.Named.size()));
			}
		}
	}

	// 2. An Instance shape that names the shape of the old name, which follows no rename (it names a shape, not a node)
	for (std::map<TSceneNodeId, SSceneNode>::const_iterator it = m_SceneNodes.begin(); it != m_SceneNodes.end(); ++it)
	{
		const QString note = instanceShapeNote(it->second, *nodeProps(it->first), id, plan.From, name);
		if (!note.isEmpty())
			said << note;
	}

	// 3. The skeleton. The skeleton export writes the skeleton of the node named Bip01, at any depth of the scene, and the
	// animation export takes that node first, with the nodes under it; both find it without the case of the letters
	// (nodeNameIsSkeletonRoot), and refuse several nodes of the name (PMAX_RIG::findSkeletonRoot). (A second node of the name is
	// refused above: a rename makes the one root, takes it away, or leaves one of several.)
	const auto rootOf = [&](const std::vector<std::string> &nodeNames, TSceneNodeId &root, int &named) {
		root = NoSceneNode;
		named = 0;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			if (!nodeNameIsSkeletonRoot(nodeNames[i]))
				continue;
			++named;
			root = ids[i];
		}
		if (named != 1)
			root = NoSceneNode;
	};
	TSceneNodeId rootWas, rootIs;
	int namedWas, namedIs;
	rootOf(names, rootWas, namedWas);
	rootOf(namesAfter, rootIs, namedIs);
	// (a node with Export node animation on is in the animation by that switch, whatever its name)
	const bool animated = props.value(ExportNodeAnimation).asBool();
	if (rootWas == id && rootIs == NoSceneNode)
	{
		said << QString("The skeleton export writes the skeleton of the node named Bip01, wherever it is in the scene: renamed to '%1', '%2' is no longer that "
		                "node, and the export writes no skeleton of this file.")
		            .arg(name, node->Name);
		if (!animated)
			said << QString("The animation export takes the node named Bip01 first, with the nodes under it: renamed to '%1', '%2' is no longer that node, and "
			                "the animation of this file no longer holds its animation and that of the nodes under it (a node with Export node animation on "
			                "keeps its own).")
			            .arg(name, node->Name);
	}
	else if (rootWas != id && rootIs == id)
	{
		said << QString("The skeleton export writes the skeleton of the node named Bip01, wherever it is in the scene and whatever the case of the letters: "
		                "renamed to '%1', '%2' is that node, and the export writes a skeleton of it and the nodes under it.")
		            .arg(name, node->Name);
		if (!animated)
			said << QString("The animation export takes the node named Bip01 first, whatever the case of the letters, with the nodes under it: renamed to '%1', "
			                "'%2' is that node, and the animation of this file holds its animation and that of the nodes under it.")
			            .arg(name, node->Name);
	}
	else if (namedWas > 1 && namedIs < namedWas)
	{
		// one node of several of the name renamed away: the error of the file goes when one is left
		const QString head = QString("%1 nodes are named Bip01, and the skeleton and animation exports write neither the skeleton nor the animation of this file "
		                             "with several: renamed to '%2', '%3' is no longer one of them, ")
		                         .arg(QString::number(namedWas), name, node->Name);
		if (rootIs != NoSceneNode)
			said << head + QString("and the exports start from '%1' (%2), the one node of the name left: the skeleton export writes the skeleton of it and the "
			                       "nodes under it, and the animation export takes it first, with the nodes under it.")
			                   .arg(sceneNode(rootIs)->Name, where(rootIs));
		else
			said << head + QString("but %1 nodes still have the name, and the error of the file stays.").arg(namedIs);
	}
	// a part of a skeleton: the bones are bound by their names to what other files export of the skeleton; and a name that
	// starts with Bip, which makes a node a part of a skeleton to the shape process, with the nodes under it when it is at the
	// top of the scene
	const bool partWas = namesSkeletonPart(from), partIs = namesSkeletonPart(to);
	const SSceneNode *top = node;
	while (const SSceneNode *parent = sceneNode(top->Parent))
		top = parent;
	const bool underSkeleton = top != node && namesSkeletonPart(toUtf8(top->Name));
	if (node->Export & ExportSkeleton)
		said << QString("'%1' is a part of a skeleton: the skinned meshes and the animations of other files name the bones of a skeleton, and they do "
		                "not follow a rename. Rename the bone in those files too.")
		            .arg(node->Name);
	if (!(node->Export & ExportSkeleton) && partIs)
		said << QString("A name that starts with Bip makes '%1' a part of a skeleton to the export, with the nodes under it when it is at the top of "
		                "the scene: it writes no shape of them.")
		            .arg(name);
	else if ((node->Export & ExportSkeleton) && partWas && !partIs && !underSkeleton)
		said << (node->Parent == NoSceneNode && !node->Children.empty()
		        ? QString("A name that starts with Bip made '%1' a part of a skeleton to the export, with the nodes under it: renamed to '%2' it is none, nor "
		                  "are the nodes under it whose own names do not start with Bip, and the export writes a shape of each of them that is a mesh it "
		                  "exports.")
		              .arg(node->Name, name)
		        : QString("A name that starts with Bip made '%1' a part of a skeleton to the export: renamed to '%2' it is none, and the export writes a shape "
		                  "of it if it is a mesh it exports.")
		              .arg(node->Name, name));

	// 4. A morph target: the mesh build names a blend shape after its target node, and the animation builds name the track
	// of the blend shape so
	for (TSceneNodeId user : m_Backend->morphTargetUsers(*this, id))
	{
		if (const SSceneNode *mesh = sceneNode(user))
			said << QString("'%1' is a morph target of '%2': the export names the blend shape after its target node, in the shape of '%2' and in the animation "
			                "track of the blend shape, '%3MorphFactor' in place of '%1MorphFactor'; the animations exported from other files name that track by "
			                "the old name and do not follow the rename.")
			            .arg(node->Name, mesh->Name, name);
	}

	// 5. The files the export names after the node, which it writes under the new name (a node that a LOD list names, or that
	// its name makes a part of a skeleton, gives no shape of its own: said above). The shape is named in lower case; the
	// vegetable, the character LOD and the default animation as the name is written, so that a change of the case of the
	// letters alone gives them names that are the same file where file names take no case, and another file where they do.
	{
		SSceneNode renamed = *node;
		if (lodAfter || partIs)
			renamed.Export &= ~(uint32)ExportShape;
		const std::vector<SNamedFile> was = filesNamedAfter(*node, props, from), is = filesNamedAfter(renamed, props, to);
		QStringList files, caseOnly;
		for (const SNamedFile &old : was)
			for (const SNamedFile &now : is)
				if (old.What == now.What && old.File != now.File)
					(NLMISC::toLowerAscii(old.File) == NLMISC::toLowerAscii(now.File) ? caseOnly : files)
					    << QString("'%1' in place of '%2' (%3)").arg(fromUtf8(now.File), fromUtf8(old.File), old.What);
		if (!files.isEmpty())
			said << QString("The export names files after the node: renamed to '%1', it writes %2; the files of an earlier export stay under the old name, and "
			                "what names them outside this file (a sheet, an instance group or a vegetable set of another file) does not follow the rename.")
			            .arg(name, files.join(", "));
		if (!caseOnly.isEmpty())
			said << QString("The export names files after the node as its name is written: renamed to '%1', it writes %2, names that differ from the old ones "
			                "by the case of their letters alone. Where file names take no case (Windows) that is the same file, written again under the name "
			                "it has; where they do (Linux) it is another file, and the file of an earlier export stays beside it under the old name.")
			            .arg(name, caseOnly.join(", "));
	}

	// 6. The names the instance group export takes from the node: that of its instance when it has no Instance name (a mesh
	// or a helper that is no portal, cluster or collision mesh), that of a cluster always, that of a dynamic portal without an
	// Instance name. The game finds the instances and the dynamic portals of a group by these names.
	const QString group = fromUtf8(props.value(InstanceGroup).asString());
	if (!group.isEmpty())
	{
		const sint32 accelerator = props.value(AccelType).asInt();
		const bool unnamed = props.value(InstanceName).asString().empty();
		if (accelerator == 0 && unnamed && nodePropApplies(*node, InstanceName) && !props.value(Collision).asBool())
			said << QString("'%1' is in the instance group '%2' without an Instance name, so the export names its instance after the node, '%3' in place of "
			                "'%1'; the game finds an instance by its name (the parts of a door, the flag and the buildings of an outpost, what is played on "
			                "an instance), and what names '%1' there does not follow the rename.")
			            .arg(node->Name, group, name);
		else if (accelerator == 2 && geometry)
			said << QString("'%1' is a cluster of the instance group '%2', and the export names a cluster after its node, '%3' in place of '%1'; what names "
			                "the cluster outside this file does not follow the rename.")
			            .arg(node->Name, group, name);
		else if (accelerator == 1 && props.value(AccelDynamicPortal).asBool() && unnamed && geometry)
			said << QString("'%1' is a dynamic portal of the instance group '%2' without an Instance name, so the export names the portal after the node, "
			                "'%3' in place of '%1'; the game opens and closes a dynamic portal by its name, and what names '%1' there does not follow the "
			                "rename.")
			            .arg(node->Name, group, name);
		// ... and the shape of its instance, when it has no Instance shape: the name of the node, which the game puts in lower
		// case and adds .shape to. Said where this file writes no shape of that name: of a node that gives a shape, the file
		// of the shape follows the name with the instance group, which the files above say. (A particle system gives its
		// instance the name of its file.)
		const auto shapePlaced = [](const std::string &of) {
			return fromUtf8(NLMISC::toLowerAscii(of)) + (of.find('.') == std::string::npos ? QString(TOOLCONTRACTS::ShapeExtension) : QString());
		};
		const bool instance = accelerator == 0 && nodePropApplies(*node, InstanceName) && !props.value(Collision).asBool();
		const bool shapeThen = shapeNow && !lodAfter && !partIs;
		const bool shapeAgain = !shapeNow && ((lodNamed(before, self) && !lodAfter) || (partWas && !partIs));
		if (instance && node->Kind != SceneNodeParticles && props.value(InstanceShape).asString().empty() && !shapeThen && !shapeAgain
		    && shapePlaced(to) != shapePlaced(from))
			said << QString("'%1' is in the instance group '%2' without an Instance shape, so the export names the shape of its instance after the node: the "
			                "group places '%3' in place of '%4' then. This file writes no shape of that name: it has to come from another file, or the "
			                "Instance shape of '%1' is to name the shape it places.")
			            .arg(node->Name, group, shapePlaced(to), shapePlaced(from));
	}

	// The entries of the skeleton weight template of the file: of each node flagged for it that the file does not hide, its
	// name, a dot and the value (rotquat, pos, scale). A template weights the animation channels of these names.
	if (props.value(ExportSwt).asBool() && !node->Hidden)
		said << QString("'%1' is in the skeleton weight template of this file ('%2' is on), whose entries the export names after the node: '%3.rotquat', "
		                "'%3.pos' and '%3.scale' in place of '%1.rotquat', '%1.pos' and '%1.scale'. A template weights the animation channels of these names, "
		                "those of the bones of a skeleton: the skeletons it is used with do not follow the rename.")
		            .arg(node->Name, nodePropLabel(ExportSwt), name);

	// The names of the animation tracks: of a node the animation export takes (the node named Bip01, a node with Export node
	// animation on), with the prefix switch on, the tracks of the node and of every node under it start with its Instance
	// name, else with the name of the node, and a dot. Said of a node that is in the animation before and after the rename.
	if ((animated || rootWas == id) && (animated || rootIs == id) && props.value(AnimationPrefixName).asBool()
	    && props.value(InstanceName).asString().empty())
		said << QString("'%1' has '%2' on and no Instance name, so the animation export starts the names of its tracks, and of those of the nodes under it, "
		                "with the name of the node, '%3.' in place of '%1.'; what plays the animation of this file finds the tracks by their names, and does "
		                "not follow the rename.")
		            .arg(node->Name, nodePropLabel(AnimationPrefixName), name);

	// 7. The zone of a patch. The direct zone process takes the number of the zone it writes from the name of its patch, and
	// leaves out a patch whose name gives none; each zone process leaves out a patch named as a marker of the ligo export.
	// The export itself is asked what it writes with the names of now and with the new one, and the difference is said.
	{
		SZoneExportByName zones;
		if (!m_Backend->zoneExportWithName(*this, id, name, zones, &why))
			return refuse(why.isEmpty() ? QString("The zone export cannot be asked what it makes of the name '%1': the rename is not made.").arg(name) : why);
		const QString sentence = zoneRenameSentence(*this, zones, name);
		if (!sentence.isEmpty())
			said << sentence;
	}

	// 8. Other files. An XRef object finds the node it shows by the name of the node, without the case of the letters. The
	// editor opens no other file to look for one, so this is one general sentence, the last, counted apart (a caller that
	// asks the user does not ask for it alone), for every node of a kind whose object an export takes through an XRef
	// object. The exports that resolve one: the shape process, which builds a shape of the geometry or the shape (a spline)
	// that the object shows, also through an XRef object of the other file; the instance group export, which places
	// geometry and a dummy and takes a light; the collision export, which takes geometry. A patch, a camera and a target are
	// nothing to an export through an XRef object.
	if (NLMISC::toLowerAscii(from) != NLMISC::toLowerAscii(to))
	{
		switch (node->Kind)
		{
		case SceneNodeMesh:
		case SceneNodeShape:
		case SceneNodeBone:
		case SceneNodeLight:
		case SceneNodeHelper:
		case SceneNodeParticles:
		case SceneNodeNelObject:
		case SceneNodeXRef:
			said << QString("Another file can show '%1' as an XRef object, which finds the node by its name: the editor does not see such files, and their "
			                "export no longer finds the node once it is renamed to '%2'.")
			            .arg(node->Name, name);
			++plan.General;
			break;
		default:
			break;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Mutators

void CDocument::applyEdit(TNodeId id, const CMaterialParams &before, const CMaterialParams &after)
{
	CMaterialNode *n = mutableNode(id);
	if (!n)
		return;
	SParamsDiff diff = diffParams(before, after);
	n->setParams(after);
	if (diff.NameChanged)
		n->setName(fromUtf8(after.Name));
	n->bumpRevision();
	refreshTextureProblems(*n);
	SMaterialChange change;
	change.Node = id;
	diff.fill(change);
	change.Rebuild = genericRebuild(before, after, diff);
	if (m_Backend)
		change.Rebuild = m_Backend->refineRebuild(*this, change, change.Rebuild);
	if (change.Rebuild & RebuildShape)
		scheduleRebuild(id);
	emit materialChanged(change);
}

void CDocument::insertNode(const CMaterialNode &n, bool topLevel, int topLevelPosition)
{
	m_Nodes[n.id()] = n;
	if (topLevel)
	{
		if (topLevelPosition < 0 || topLevelPosition > (int)m_TopLevel.size())
			topLevelPosition = (int)m_TopLevel.size();
		m_TopLevel.insert(m_TopLevel.begin() + topLevelPosition, n.id());
	}
	refreshTextureProblems(m_Nodes[n.id()]);
}

CMaterialNode CDocument::removeNode(TNodeId id)
{
	CMaterialNode removed;
	std::map<TNodeId, CMaterialNode>::iterator it = m_Nodes.find(id);
	if (it == m_Nodes.end())
		return removed;
	removed = it->second;
	m_Nodes.erase(it);
	m_TopLevel.erase(std::remove(m_TopLevel.begin(), m_TopLevel.end(), id), m_TopLevel.end());
	m_PendingRebuild.erase(id);
	if (m_CurrentMaterial == id)
	{
		m_CurrentMaterial = NoNode;
		emit currentMaterialChanged(NoNode);
	}
	return removed;
}

void CDocument::replaceNode(const CMaterialNode &n)
{
	CMaterialNode *current = mutableNode(n.id());
	if (!current)
		return;
	const CMaterialParams before = current->params();
	const QString oldName = current->name();
	const uint32 revision = current->revision();
	*current = n;
	while (current->revision() <= revision)
		current->bumpRevision();
	refreshTextureProblems(*current);
	SMaterialChange change;
	change.Node = n.id();
	SParamsDiff diff = diffParams(before, n.params());
	diff.fill(change);
	change.NameChanged = oldName != n.name();
	change.Rebuild = RebuildMaterial | RebuildShape;
	scheduleRebuild(n.id());
	emit materialChanged(change);
}

void CDocument::setSubSlots(TNodeId multi, const std::vector<SSubSlot> &subSlots)
{
	CMaterialNode *n = mutableNode(multi);
	if (!n)
		return;
	n->setSubSlots(subSlots);
	n->bumpRevision();
	scheduleRebuild(multi);
}

void CDocument::notifyStructure()
{
	emit structureChanged();
}

// ---------------------------------------------------------------------------------------------
// Where the NeL data of the materials is saved (IBackend::metadataStorage)

namespace {

/// The editor's setting for the models loaded after it changes (SLoadContext::PreferStorageInFile).
std::atomic<bool> s_PreferStorageInFile(false);

} // namespace

SMetadataStorage CDocument::metadataStorage() const
{
	SMetadataStorage s;
	if (!m_Backend || !m_Capabilities.CanChooseStorage || m_LoadState != LoadLoaded)
		return s;
	s = m_Backend->metadataStorage();
	if (s.Applies && s.CanChoose && readOnly())
	{
		s.CanChoose = false;
		s.Reason = readOnlyReason();
	}
	return s;
}

bool CDocument::setMetadataStorage(bool inFile, QString *error)
{
	const SMetadataStorage s = metadataStorage();
	QString why;
	if (!m_Capabilities.CanChooseStorage)
		why = m_Capabilities.ChooseStorageUnavailable.isEmpty() ? QString("This model has no choice of where its NeL data is kept.")
		                                                        : m_Capabilities.ChooseStorageUnavailable;
	else if (!s.Applies)
		why = "The file is not loaded.";
	else if (s.InFile == inFile)
		return true;
	else if (!s.CanChoose)
		why = s.Reason;
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return false;
	}
	m_UndoStack->push(new CMetadataStorageCommand(this, inFile));
	return true;
}

void setPreferredMetadataStorage(bool inFile)
{
	s_PreferStorageInFile = inFile;
}

bool preferredMetadataStorage()
{
	return s_PreferStorageInFile.load();
}

void CDocument::applyMetadataStorage(bool inFile)
{
	// the command's do was allowed by metadataStorage(), its undo goes back to where the data is
	QString why;
	if (m_Backend && !m_Backend->setMetadataStorage(inFile, &why))
		nlwarning("The NeL data of '%s' cannot be put %s: %s", toUtf8(m_Path).c_str(), inFile ? "into the model file" : "into the sidecar", toUtf8(why).c_str());
	emit metadataStorageChanged();
}

// ---------------------------------------------------------------------------------------------
// Loading

void CDocument::setProbing()
{
	m_LoadState = LoadProbing;
}

QString CDocument::loadStageText() const
{
	if (m_LoadState == LoadProbing)
		return "Checking the file";
	if (m_LoadState == LoadLoading)
		return "Reading the scene and building its shapes";
	return QString();
}

QString CDocument::lightsNotShown() const
{
	return m_Backend && isLoaded() ? m_Backend->lightsNotShown() : QString();
}

QString CDocument::pacsPrimitivesNotShown() const
{
	return m_Backend && isLoaded() ? m_Backend->pacsPrimitivesNotShown() : QString();
}

uint32 CDocument::markersRead() const
{
	return m_Backend && isLoaded() ? m_Backend->markersRead() : 0u;
}

void CDocument::setFailed(const QString &message, const std::vector<SProblem> &messages)
{
	// a revert that fails ends as an open that fails: the content of the last load goes too
	const bool reloading = m_Reloading;
	m_Reloading = false;
	m_ReloadBackend.reset();
	if (reloading)
		m_Messages.clear();
	m_LoadState = LoadFailed;
	m_PendingRebuild.clear();
	m_WaitingForBuild = false;
	m_RebuildTimer->stop();
	m_Nodes.clear();
	m_LoadedNodes.clear();
	m_TopLevel.clear();
	m_Shapes.clear();
	m_Zones.clear();
	m_LigoCells.clear();
	m_ZoneBank.reset();
	m_ZoneBankProblem.clear();
	m_ZoneBankFile.clear();
	m_ZoneCasters.clear();
	m_ParticleSystems.clear();
	m_SceneNodes.clear();
	m_LoadedSceneNodes.clear();
	m_SceneTopLevel.clear();
	m_Holders.clear();
	m_HolderWhenUnused.clear();
	m_PendingSceneRebuild.clear();
	m_NodeProps.clear();
	m_LoadedNodeProps.clear();
	m_NodePropProblems.clear();
	m_PendingPropRebuild.clear();
	clearSelection();
	m_Messages.insert(m_Messages.end(), messages.begin(), messages.end());
	m_Messages.push_back(SProblem(SeverityError, ProblemLoad, message));
	if (reloading)
		emit structureChanged();
	emit loadFailed(message);
}

void CDocument::takeLoadResult(SLoadResult &result)
{
	m_PendingRebuild.clear();
	m_RebuildTimer->stop();
	m_Nodes.clear();
	m_LastId = 0;
	for (size_t i = 0; i < result.Nodes.size(); ++i)
	{
		const CMaterialNode &n = result.Nodes[i];
		m_Nodes[n.id()] = n;
		m_LastId = std::max(m_LastId, n.id());
	}
	m_TopLevel = result.TopLevel;
	m_Shapes = result.Shapes;
	m_Zones = result.Zones;
	m_LigoCells = result.LigoCells;
	m_ZoneBank = result.ZoneBank;
	m_ZoneBankProblem = result.ZoneBankProblem;
	m_ZoneBankFile = result.ZoneBankFile;
	m_ZoneCasters = result.ZoneCasters;
	m_ParticleSystems = result.ParticleSystems;
	m_SceneNodes.clear();
	for (size_t i = 0; i < result.SceneNodes.size(); ++i)
		m_SceneNodes[result.SceneNodes[i].Id] = result.SceneNodes[i];
	m_LoadedSceneNodes = m_SceneNodes;
	m_SceneTopLevel = result.SceneTopLevel;
	m_Holders = result.Holders;
	m_HolderWhenUnused = result.HolderWhenUnused;
	m_TopLevelFromNodes = result.TopLevelFromNodes;
	// the same rule as after an assignment
	if (m_TopLevelFromNodes)
		m_TopLevel = topLevelFromNodes();
	m_PendingSceneRebuild.clear();
	// (a load makes the backend's copies of the file again)
	m_StructureError.clear();
	m_NodeProps.clear();
	for (size_t i = 0; i < result.SceneNodes.size() && i < result.NodeProps.size(); ++i)
		if (!result.NodeProps[i].empty())
			m_NodeProps[result.SceneNodes[i].Id] = result.NodeProps[i];
	m_LoadedNodeProps = m_NodeProps;
	m_PendingPropRebuild.clear();
	m_PendingRenames.clear();
	m_ReplacedNodeTexts.clear();
	refreshNodePropProblems();
	clearSelection();
	m_Messages.insert(m_Messages.end(), result.Messages.begin(), result.Messages.end());
	m_ReadOnlyReason = result.ReadOnlyReason;
	m_TimeText = result.TimeText;
	m_TimeKnown = result.TimeKnown;
	m_TimeTicks = result.TimeTicks;
	m_ShownAtFrame0 = result.ShownAtFrame0;
	m_ReadOnlyOnDisk = !m_ReadOnlyReason.isEmpty() && result.ReadOnlyOnDisk;
	if (!result.SidecarPath.isEmpty())
		m_SidecarPath = result.SidecarPath;
	// what a save that did not end left beside the files of the model: said at each load, and left to the user
	for (const QString &file : { m_Path, m_SidecarPath })
	{
		if (file.isEmpty())
			continue;
		const std::vector<std::string> left = leftSaveFiles(toUtf8(file));
		for (const std::string &one : left)
			m_Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("'%1' is left from a save of '%2' that did not end, and the editor does not read it: compare it with the file, "
			            "then remove it.")
			        .arg(pathInText(fromUtf8(one)), pathInText(file))));
	}
	// The stamps of the files as they were before the backend read them: a change while the load runs
	// is a change since the load (the next save sees it), not taken for what was read
	m_Stamps.clear();
	for (int i = 0; i < result.Files.size(); ++i)
	{
		std::map<QString, SFileStamp>::const_iterator before = m_ReadStamps.find(result.Files[i]);
		m_Stamps[result.Files[i]] = before != m_ReadStamps.end() ? before->second : SFileStamp::of(result.Files[i]);
	}
	m_ReadStamps.clear();
	for (std::map<TNodeId, CMaterialNode>::iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		refreshTextureProblems(it->second, true);
	refreshFlareTextureProblems();
	// the systems of the particle systems, which load on this thread only: one that does not is said on its node and by the load
	if (checkParticleSystems(nullptr))
		describeParticleSystems(false);
	m_LoadedNodes = m_Nodes;
	m_LoadState = LoadLoaded;
}

SLoadContext CDocument::loadContext() const
{
	SLoadContext context;
	context.Path = m_Path;
	if (m_Session)
	{
		// the project stays while the load runs, also when the session takes another one meanwhile
		context.Project = m_Session->project();
		context.Graphics = context.Project->graphics();
		context.AssetPaths = &context.Project->assetPaths();
		context.Options = m_Session->options();
		// the particle folders of the build workspace, which the session reads on this thread (the load runs in a thread of its own)
		context.ParticleFolders = std::make_shared<SParticleFolders>(particleFolders());
	}
	context.PreferStorageInFile = preferredMetadataStorage();
	context.ReadAtFrame0 = m_ReadAtFrame0;
	return context;
}

bool CDocument::canReadAtFrame0(QString *why) const
{
	QString reason;
	if (m_Kind != DocumentMax)
		reason = "Only the scene of a .max file is read at a time.";
	else if (!isLoaded())
		reason = QString("'%1' is not loaded.").arg(m_Path);
	else if (m_TimeKnown && m_TimeTicks == 0)
		reason = "The file was saved with the time slider at frame 0, where the scene is shown already.";
	if (why)
		*why = reason;
	return reason.isEmpty();
}

bool CDocument::setReadAtFrame0(bool on, QString *error)
{
	if (on == m_ReadAtFrame0)
		return true;
	QString why;
	if (!canReadAtFrame0(&why))
	{
		if (error)
			*error = why;
		return false;
	}
	if (isDirty())
	{
		if (error)
			*error = QString("'%1' has changes that are not saved: the scene is read again at the other frame, which drops them. Save them, or "
			                 "revert them, first.")
			             .arg(m_Path);
		return false;
	}
	m_ReadAtFrame0 = on;
	if (!startRevert(error))
	{
		m_ReadAtFrame0 = !on;
		return false;
	}
	return true;
}

SParticleFolders CDocument::particleFolders() const
{
	if (!m_Session)
		return particleFoldersOf(QString(), SWorkspace(), QString());
	const std::shared_ptr<const CSessionProject> project = m_Session->project();
	return particleFoldersOf(project->root(), m_Session->workspaceFolders().workspace(), project->graphics());
}

bool CDocument::loadNow(QString *error)
{
	if (!m_Backend)
	{
		const QString message = QString("There is no backend for '%1'.").arg(m_Path);
		setFailed(message, std::vector<SProblem>());
		if (error)
			*error = message;
		return false;
	}
	SLoadResult result;
	stampBeforeRead();
	bool ok = false;
	try
	{
		ok = m_Backend->load(loadContext(), result);
	}
	catch (const std::exception &e)
	{
		// as the load in a thread says it (startBackgroundLoad): a value the file does not give at its time, among others
		ok = false;
		result.Error = QString("Loading '%1' stopped: %2").arg(m_Path, QString::fromUtf8(e.what()));
	}
	return finishLoad(ok, result, error);
}

void CDocument::stampBeforeRead()
{
	// the model, and the sidecar of an assimp model, which the backends read first
	m_ReadStamps.clear();
	m_ReadStamps[m_Path] = SFileStamp::of(m_Path);
	if (!m_SidecarPath.isEmpty())
		m_ReadStamps[m_SidecarPath] = SFileStamp::of(m_SidecarPath);
}

bool CDocument::finishLoad(bool ok, SLoadResult &result, QString *error)
{
	if (!ok)
	{
		const QString message = result.Error.isEmpty() ? QString("'%1' does not load.").arg(m_Path) : result.Error;
		setFailed(message, result.Messages);
		if (error)
			*error = message;
		return false;
	}
	takeLoadResult(result);
	emit loaded();
	return true;
}

void CDocument::startBackgroundLoad()
{
	if (!m_Backend)
	{
		loadNow(nullptr);
		return;
	}
	m_LoadState = LoadLoading;
	emit loadStage(loadStageText());
	std::shared_ptr<SLoadJob> job(new SLoadJob());
	job->Context = loadContext();
	stampBeforeRead();
	m_Job = job;
	// a revert loads into a new backend: the window keeps using this one until the load is done
	IBackend *backend = m_Reloading && m_ReloadBackend ? m_ReloadBackend.get() : m_Backend.get();
	QPointer<CDocument> self(this);
	QObject *receiver = m_Session ? (QObject *)m_Session : (QObject *)this;
	job->Thread = std::thread([job, backend, self, receiver]() {
		try
		{
			job->Ok = backend->load(job->Context, job->Result);
		}
		catch (const std::exception &e)
		{
			// an exception must not leave the thread
			job->Ok = false;
			job->Result.Error = QString("Loading '%1' stopped: %2").arg(job->Context.Path, QString::fromUtf8(e.what()));
		}
		// back in the thread of the window
		QMetaObject::invokeMethod(
		    receiver, [job, self]() {
			    if (self)
				    self->finishBackgroundLoad(job);
		    },
		    Qt::QueuedConnection);
	});
}

void CDocument::finishBackgroundLoad(const std::shared_ptr<SLoadJob> &job)
{
	if (job->Thread.joinable())
		job->Thread.join();
	if (m_Job != job)
		return;
	m_Job.reset();
	if (m_Closed)
	{
		// closed while it loaded: nothing of the load is taken or told, and the document goes
		if (m_Session)
		{
			m_Session->sharedBuildReleased();
			m_Session->dropClosed(this);
		}
		return;
	}
	if (m_LoadState == LoadLoading)
	{
		if (m_Reloading)
			finishReload(job->Ok, job->Result);
		else
			finishLoad(job->Ok, job->Result, nullptr);
	}
	// the load no longer holds the shared build: what waited for it runs
	if (m_Session)
		m_Session->sharedBuildReleased();
}

void CDocument::finishReload(bool ok, SLoadResult &result)
{
	if (!ok)
	{
		setFailed(result.Error.isEmpty() ? QString("'%1' does not load.").arg(m_Path) : result.Error, result.Messages);
		return;
	}
	m_Reloading = false;
	// the backend of the new load, its content and its capabilities
	m_Backend = std::move(m_ReloadBackend);
	m_Capabilities = m_Backend->capabilities();
	m_Messages.clear();
	takeLoadResult(result);
	emit structureChanged();
	emit metadataStorageChanged();
	emit reverted();
}

// ---------------------------------------------------------------------------------------------
// Saving

TSaveResult CDocument::save(TSaveMode mode, QString *error)
{
	QString why;
	if (m_LoadState != LoadLoaded)
		why = "The file is not loaded.";
	else if (!m_Capabilities.CanSave)
		why = m_Capabilities.SaveUnavailable;
	else if (readOnly())
		why = readOnlyReason();
	if (!why.isEmpty())
	{
		if (error)
			*error = why;
		return SaveUnavailable;
	}
	if (!isDirty())
		return SaveNothingToDo;
	QString what;
	if (mode == SaveIfUnchangedOnDisk && changedOnDisk(&what))
	{
		if (error)
			*error = what;
		return SaveConflict;
	}
	// The materials edited since the load: the save writes their full record (and keeps the others'
	// meaning, CAssimpBackend::save)
	std::set<TNodeId> edited;
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		if (isEditedSinceLoad(it->first))
			edited.insert(it->first);
	QString failure;
	const bool done = m_Backend->save(*this, mode == SaveOverwrite, failure);
	// what the save said besides its result, whether it wrote or not, and the texts the file's form changed
	SSaveNotes said = m_Backend->saveNotes();
	said.Warnings += replacedNotes() + replacedNodeTextNotes();
	setSaveNotes(said);
	m_ThumbnailNote = done ? m_Backend->thumbnailNote() : QString();
	refreshStructureError();
	if (done)
	{
		m_Replaced.clear();
		m_ReplacedNodeTexts.clear();
	}
	if (!done)
	{
		if (error)
			*error = failure.isEmpty() ? QString("Saving '%1' failed.").arg(m_Path) : failure;
		return SaveFailed;
	}
	const QStringList written = m_Backend->writtenFiles();
	for (int i = 0; i < written.size(); ++i)
		m_Stamps[written[i]] = SFileStamp::of(written[i]);
	// Overwriting is the answer to a change on disk: the files as they are now are the ones the edits
	// were saved over (the model of an assimp sidecar too)
	if (mode == SaveOverwrite)
	{
		for (std::map<QString, SFileStamp>::iterator it = m_Stamps.begin(); it != m_Stamps.end(); ++it)
			it->second = SFileStamp::of(it->first);
	}
	// The file holds the full record of the edited materials now; the others keep where their
	// parameters come from (no entry, or the entry as it was)
	for (std::map<TNodeId, CMaterialNode>::iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		CMaterialNode &n = it->second;
		if ((n.binding() == BindingImported || n.binding() == BindingConverted) && edited.count(it->first))
		{
			// The notes about where the parameters came from no longer hold
			n.setBinding(BindingScript);
			std::vector<SProblem> kept;
			for (size_t p = 0; p < n.problems().size(); ++p)
				if (n.problems()[p].Source == ProblemLoad && n.problems()[p].Severity != SeverityInfo)
					kept.push_back(n.problems()[p]);
			n.setProblems(ProblemLoad, kept);
		}
	}
	m_LoadedNodes = m_Nodes;
	m_LoadedSceneNodes = m_SceneNodes;
	m_LoadedNodeProps = m_NodeProps;
	m_UndoStack->setClean();
	emit saved();
	// the place of the data is the saved one now (a move is done)
	emit metadataStorageChanged();
	// shapes of assigned nodes whose rebuild failed may build from the file as saved now
	if (!m_PendingSceneRebuild.empty() && !m_RebuildTimer->isActive())
		m_RebuildTimer->start();
	return SaveOk;
}

bool CDocument::canOverwriteChanged() const
{
	return m_Backend && m_Backend->canOverwriteChanged();
}

QString CDocument::overwriteConsequence() const
{
	return m_Backend ? m_Backend->overwriteConsequence() : QString();
}

bool CDocument::overwriteWithoutCopy() const
{
	return m_Backend && m_Backend->overwriteWithoutCopy();
}

void CDocument::setSaveNotes(const SSaveNotes &notes)
{
	m_SaveNotes = notes;
	emit saveNotesChanged(m_SaveNotes.all());
}

bool CDocument::startRevert(QString *error)
{
	if (isLoading())
	{
		if (error)
			*error = m_Reloading ? QString("'%1' is being loaded again already.").arg(m_Path)
			                     : QString("'%1' is still loading: it can be loaded again once it opened or failed.").arg(m_Path);
		return false;
	}
	std::unique_ptr<IBackend> fresh = m_Backend ? m_Backend->newInstance() : std::unique_ptr<IBackend>();
	// as an open without the session's background loads, at once
	if (!m_Session || !m_Session->backgroundLoads() || !fresh)
		return revert(error);
	// the edits go now (the user chose to drop them); the content of the last load stays shown,
	// read-only, until the new load replaces it
	m_UndoStack->clear();
	// and what was noted of them for the next save
	m_Replaced.clear();
	if (!m_SaveNotes.isEmpty())
		setSaveNotes(SSaveNotes());
	m_ReplacedNodeTexts.clear();
	m_Reloading = true;
	m_ReloadBackend = std::move(fresh);
	m_PendingRebuild.clear();
	m_PendingPropRebuild.clear();
	m_WaitingForBuild = false;
	m_RebuildTimer->stop();
	emit structureChanged();
	if (m_Session->probing() && m_Session->probe())
	{
		// the probe child first, as an open does (CSession::takeProbeResult goes on with the load)
		m_LoadState = LoadProbing;
		emit loadStage(loadStageText());
		m_Session->probe()->start(m_Path);
	}
	else
	{
		m_Session->loadDocument(this, false);
	}
	return true;
}

bool CDocument::revert(QString *error)
{
	if (isLoading())
	{
		if (error)
			*error = QString("'%1' is still loading: it can be loaded again once it opened or failed.").arg(m_Path);
		return false;
	}
	if (m_Session && m_Session->probing() && m_Session->probe())
	{
		SProbeResult probe = m_Session->probe()->run(m_Path);
		if (!probe.ok())
		{
			if (error)
				*error = QString("'%1' does not load any more: %2").arg(m_Path, probe.Message);
			return false;
		}
	}
	m_UndoStack->clear();
	m_Replaced.clear();
	m_ReplacedNodeTexts.clear();
	m_Messages.clear();
	if (!m_SaveNotes.isEmpty())
		setSaveNotes(SSaveNotes());
	if (!loadNow(error))
	{
		emit structureChanged();
		return false;
	}
	emit structureChanged();
	emit reverted();
	return true;
}

bool CDocument::changedOnDisk(QString *what) const
{
	for (std::map<QString, SFileStamp>::const_iterator it = m_Stamps.begin(); it != m_Stamps.end(); ++it)
	{
		SFileStamp now = SFileStamp::of(it->first);
		if (now == it->second)
			continue;
		if (what)
		{
			if (!it->second.Exists)
				*what = QString("'%1' appeared on disk since the file was opened.").arg(it->first);
			else if (!now.Exists)
				*what = QString("'%1' was removed from disk since the file was opened.").arg(it->first);
			else
				*what = QString("'%1' changed on disk since the file was opened.").arg(it->first);
		}
		return true;
	}
	return false;
}

bool CDocument::writableAgain(QString *what) const
{
	if (!readOnly() || !m_ReadOnlyOnDisk)
		return false;
	std::map<QString, SFileStamp>::const_iterator loaded = m_Stamps.find(m_Path);
	if (loaded == m_Stamps.end() || !loaded->second.Exists || loaded->second.Writable)
		return false;
	const SFileStamp now = SFileStamp::of(m_Path);
	if (!now.Exists || !now.Writable)
		return false;
	if (what)
		*what = QString("'%1' was read-only on disk when it was loaded and can be written now.").arg(m_Path);
	return true;
}

QString CDocument::readOnlyFile() const
{
	if (m_LoadState != LoadLoaded || !m_Backend)
		return QString();
	const QString file = readOnly() ? (openedReadOnly() ? m_Path : QString()) : (m_Capabilities.CanSave ? m_Backend->savedFile() : QString());
	if (file.isEmpty())
		return QString();
	const SFileStamp now = SFileStamp::of(file);
	return now.Exists && !now.Writable ? file : QString();
}

std::vector<SNodeChanges> CDocument::changesSinceLoad() const
{
	std::vector<SNodeChanges> result;
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		const CMaterialNode &n = it->second;
		std::map<TNodeId, CMaterialNode>::const_iterator loaded = m_LoadedNodes.find(it->first);
		SNodeChanges c;
		c.Node = it->first;
		SParamsDiff diff;
		if (loaded == m_LoadedNodes.end())
		{
			c.StructureChanged = true;
			c.NameChanged = true;
			diff = diffParams(newMaterialParams(toUtf8(n.name())), n.params());
		}
		else
		{
			diff = diffParams(loaded->second.params(), n.params());
			c.NameChanged = loaded->second.name() != n.name();
			c.StructureChanged = loaded->second.kind() != n.kind() || loaded->second.subSlots() != n.subSlots();
		}
		for (size_t i = 0; i < diff.Edits.size(); ++i)
			c.Keys.push_back(diff.Edits[i].Key);
		for (size_t i = 0; i < diff.Tracks.size(); ++i)
			c.Tracks.push_back(diff.Tracks[i].Track);
		if (c.NameChanged || c.StructureChanged || !c.Keys.empty() || !c.Tracks.empty())
			result.push_back(c);
	}
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_LoadedNodes.begin(); it != m_LoadedNodes.end(); ++it)
	{
		if (m_Nodes.find(it->first) != m_Nodes.end())
			continue;
		SNodeChanges c;
		c.Node = it->first;
		c.StructureChanged = true;
		result.push_back(c);
	}
	return result;
}

bool CDocument::isEditedSinceLoad(TNodeId id) const
{
	std::map<TNodeId, CMaterialNode>::const_iterator now = m_Nodes.find(id);
	std::map<TNodeId, CMaterialNode>::const_iterator loaded = m_LoadedNodes.find(id);
	if (now == m_Nodes.end())
		return false;
	if (loaded == m_LoadedNodes.end())
		return true;
	return now->second.name() != loaded->second.name() || !diffParams(loaded->second.params(), now->second.params()).empty();
}

const CMaterialParams *CDocument::loadedParams(TNodeId id) const
{
	std::map<TNodeId, CMaterialNode>::const_iterator it = m_LoadedNodes.find(id);
	return it != m_LoadedNodes.end() ? &it->second.params() : nullptr;
}

bool CDocument::contentEquals(const CDocument &other, QString *difference) const
{
	if (m_TopLevel != other.m_TopLevel)
	{
		if (difference)
			*difference = "the top-level materials differ";
		return false;
	}
	if (m_Nodes.size() != other.m_Nodes.size())
	{
		if (difference)
			*difference = QString("%1 materials / %2").arg(m_Nodes.size()).arg(other.m_Nodes.size());
		return false;
	}
	for (std::map<TNodeId, CMaterialNode>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		const CMaterialNode *o = other.node(it->first);
		if (!o)
		{
			if (difference)
				*difference = QString("material %1 is in one document only").arg(it->first);
			return false;
		}
		if (!it->second.sameContent(*o, difference))
			return false;
	}
	return true;
}

} /* namespace NLMTLDOC */

/* end of file */
