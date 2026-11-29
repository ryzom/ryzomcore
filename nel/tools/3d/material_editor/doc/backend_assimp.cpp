/**
 * \file backend_assimp.cpp
 * \brief See backend_assimp.h.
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

#include "backend_assimp.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>
#include <nel/3d/animated_material.h>
#include <nel/3d/animation.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/track_keyframer.h>
#include <nel/misc/config_file.h>
#include <nel/pipeline/project_config.h>
#include <nel/pipeline/tool_logger.h>

#include <algorithm>
#include <set>

#include "document.h"
#include "param_diff.h"

#include "../../mesh_utils/material_sidecar.h"
#include "../../mesh_utils/nel_sidecar.h"
#include "../../nel_gltf/json_value.h"
#include "../../nel_material/material_build.h"
#include "../../nel_material/material_logic.h"
#include "../../nel_material/material_script_json.h"

using namespace NLMTL;

namespace NLMTLDOC {

namespace {

/// Gives a file the modification time it had (milliseconds since the epoch).
bool setModificationTime(const QString &path, qint64 msecs)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadWrite))
		return false;
	return file.setFileTime(QDateTime::fromMSecsSinceEpoch(msecs), QFileDevice::FileModificationTime);
}

CColorF colorFrom8(NLMISC::CRGBA c)
{
	return CColorF((float)c.R / 255.f, (float)c.G / 255.f, (float)c.B / 255.f);
}

/// A new material's parameters seeded from assimp's conversion of the model's material: the
/// colours, the opacity, two-sided and the diffuse texture.
CMaterialParams seedFromConversion(const NL3D::CMaterial &converted, const std::string &name)
{
	NL3D::CMaterial &m = const_cast<NL3D::CMaterial &>(converted);
	CMaterialParams p = newMaterialParams(name);
	p.cDiffuse = colorFrom8(m.getDiffuse());
	p.pOpacity = (float)m.getOpacity() / 255.f;
	p.cAmbient = colorFrom8(m.getAmbient());
	NLMISC::CRGBA specular = m.getSpecular();
	if (specular.R || specular.G || specular.B)
	{
		p.cSpecular = colorFrom8(specular);
		p.pSpecularLevel = 1.f;
	}
	NLMISC::CRGBA emissive = m.getEmissive();
	if (emissive.R || emissive.G || emissive.B)
	{
		p.bUseSelfIllumColor = true;
		p.cSelfIllumColor = colorFrom8(emissive);
	}
	p.bTwoSided = m.getDoubleSided();
	if (NL3D::CTextureFile *tex = dynamic_cast<NL3D::CTextureFile *>(m.getTexture(0)))
	{
		CTextureSlot &slot = p.Slots[0];
		slot.Enabled = true;
		slot.Kind = TexMapBitmap;
		slot.File = tex->getFileName();
		slot.WrapU = tex->getWrapS() == NL3D::ITexture::Repeat;
		slot.WrapV = tex->getWrapT() == NL3D::ITexture::Repeat;
	}
	return p;
}

std::string lowerName(const std::string &name)
{
	return NLMISC::toLowerAscii(name);
}

void addLines(std::vector<SProblem> &problems, TSeverity severity, const std::vector<std::string> &lines)
{
	for (size_t i = 0; i < lines.size(); ++i)
		problems.push_back(SProblem(severity, ProblemLoad, fromUtf8(lines[i])));
}

/// Whether a .gltf was written by the .max converter (asset.extras.nel_source); source receives the
/// .max file it names.
bool nelSourceOf(const std::string &path, std::string &source)
{
	if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(path)) != "gltf")
		return false;
	std::string text;
	if (!readFileBytes(path, text))
		return false;
	NLGLTF::CJsonValue root;
	if (!root.parse(text, nullptr))
		return false;
	const NLGLTF::CJsonValue *asset = root.get("asset");
	const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
	const NLGLTF::CJsonValue *value = extras ? extras->get("nel_source") : nullptr;
	if (!value)
		return false;
	source = value->isString() ? value->asString() : std::string("(not named)");
	return true;
}

/// The ticks of the key times of CParamTrack in a second.
const float s_TicksPerSecond = 4800.f;

/// The shape has a material the channel mixer animates (the model's node asked for animated
/// materials).
bool hasAnimatedMaterial(NL3D::IShape *shape)
{
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape);
	for (uint m = 0; mesh && m < mesh->getNbMaterial(); ++m)
		if (mesh->getAnimatedMaterial(m))
			return true;
	return false;
}

/// The texture matrix tracks of a material's parameters as the runtime names them
/// ('<material>.UTrans<stage>'...): linear keys, the time in seconds. Returns the number of tracks.
uint addTexMatTracks(NL3D::CAnimation &animation, const CMaterialParams &params, const std::string &materialName)
{
	if (!params.bExportTextureMatrix)
		return 0;
	typedef const char *(*TNameOf)(uint stage);
	static const TNameOf s_Names[NumTexMatCoords] = { &NL3D::CAnimatedMaterial::getTexMatUTransName, &NL3D::CAnimatedMaterial::getTexMatVTransName,
		&NL3D::CAnimatedMaterial::getTexMatUScaleName, &NL3D::CAnimatedMaterial::getTexMatVScaleName, &NL3D::CAnimatedMaterial::getTexMatWRotName };
	uint count = 0;
	for (uint s = 0; s < NumTextureSlots && s < NL3D::IDRV_MAT_MAXTEXTURES; ++s)
	{
		if (!params.Slots[s].Enabled)
			continue;
		for (uint c = 0; c < (uint)NumTexMatCoords; ++c)
		{
			const CParamTrack &track = params.Slots[s].Tracks[c];
			if (track.Keys.empty())
				continue;
			NL3D::CTrackKeyFramerLinearFloat *keys = new NL3D::CTrackKeyFramerLinearFloat();
			for (size_t k = 0; k < track.Keys.size(); ++k)
			{
				NL3D::CKeyFloat key;
				key.Value = track.Keys[k].Value;
				keys->addKey(key, (NL3D::TAnimationTime)track.Keys[k].Time / (NL3D::TAnimationTime)s_TicksPerSecond);
			}
			const std::string name = materialName + "." + s_Names[c](s);
			if (animation.getTrackByName(name.c_str()))
			{
				delete keys;
				continue;
			}
			animation.addTrack(name, keys);
			++count;
		}
	}
	return count;
}

} // namespace

CAssimpBackend::CAssimpBackend()
    : m_NelSource(false)
    , m_Building(nullptr)
{
}

CAssimpBackend::~CAssimpBackend()
{
}

SBackendCapabilities CAssimpBackend::capabilities() const
{
	SBackendCapabilities c;
	c.CanSave = true;
	c.CanRename = false;
	c.RenameUnavailable = "A material of a model file is bound to its sidecar entry by its name: rename it in the source file.";
	c.CanEditSubMaterials = false;
	c.SubMaterialsUnavailable = "A model file read through assimp has no Multi/Sub-Object materials: each of its materials is one material here.";
	c.CanAddMaterial = false;
	c.AddMaterialUnavailable = "A sidecar entry belongs to a material of the model: add the material in the source file.";
	c.CanConvertStandard = false;
	c.ConvertStandardUnavailable = "The materials of a model file read through assimp are NeL Materials already.";
	return c;
}

bool CAssimpBackend::buildForShapes(const CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const
{
	CBuildOptions options;
	options.ExportLighting = false;
	options.CheckValues = true;
	CBuildReport report;
	SMaterialInfo info;
	material = NL3D::CMaterial();
	if (!buildMaterial(params, CBaseNameResolver(), options, material, info, &report))
	{
		errors = report.Errors;
		return false;
	}
	return true;
}

void CAssimpBackend::bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material)
{
	if (m_Building)
	{
		// A rebuild: the document's current parameters
		const CMaterialNode *node = m_Building->node(nodeIdOf(info.Index));
		std::vector<std::string> errors;
		NL3D::CMaterial built;
		if (node && buildForShapes(node->params(), built, errors))
			material = built;
		return;
	}

	SBound bound;
	const SSidecarEntry *entry = m_NelSource ? nullptr : m_Sidecar.find(info.Name);
	if (m_NelSource)
	{
		const SSidecarEntry *own = m_Sidecar.find(info.Name);
		std::vector<std::string> undetermined;
		if (own && own->Built)
			importFromBuiltMaterial(*own->Built, info.Name, bound.Params, undetermined);
		else
			bound.Params = seedFromConversion(material, info.Name);
		bound.Binding = BindingImported;
		addLines(bound.Problems, SeverityInfo, undetermined);
		if (own && own->Built)
		{
			material = *own->Built;
			bound.Ok = true;
			m_Bound[info.Index] = bound;
			return;
		}
	}
	else if (entry && entry->HasScript && entry->ScriptReport.Errors.empty())
	{
		bound.Params = entry->ScriptParams;
		bound.Params.Name = info.Name;
		bound.Binding = BindingScript;
		addLines(bound.Problems, SeverityWarning, entry->Warnings);
	}
	else if (entry && entry->Built)
	{
		std::vector<std::string> undetermined;
		importFromBuiltMaterial(*entry->Built, info.Name, bound.Params, undetermined);
		bound.Binding = BindingImported;
		bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
		    "Imported from the built keys of the sidecar entry, which has no nel_material_script object: what the built material does not "
		    "determine has the values of a new material. Saving writes the full record."));
		addLines(bound.Problems, SeverityInfo, undetermined);
		addLines(bound.Problems, SeverityWarning, entry->Warnings);
	}
	else
	{
		bound.Params = seedFromConversion(material, info.Name);
		bound.Binding = BindingConverted;
		bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
		    "No sidecar entry: a new NeL Material with the colours, the opacity and the diffuse texture of the model's material. Saving "
		    "adds its entry to the sidecar."));
		if (entry)
			addLines(bound.Problems, SeverityWarning, entry->Warnings);
	}

	// The shapes get the material the parameters build, as the shape process will with the sidecar
	std::vector<std::string> errors;
	NL3D::CMaterial built;
	if (buildForShapes(bound.Params, built, errors))
	{
		if (entry && entry->HasScript && entry->Built
		    && (materialBytes(built) != materialBytes(*entry->Built) || entry->Built->getStainedGlassWindow() != bound.Params.bStainedGlassWindow))
			bound.Problems.push_back(SProblem(SeverityWarning, ProblemLoad,
			    "The built nel_* keys of the sidecar entry differ from what its nel_material_script object builds (the sidecar was changed "
			    "outside the editor): the view shows what the script object builds, and saving writes the built keys from it."));
		if (bound.Binding == BindingConverted && materialBytes(built) != materialBytes(material))
			bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
			    "The view shows the NeL Material made from the model's material. Until it is edited and saved, the shape process "
			    "converts the model's material itself, which builds a different material."));
		material = built;
		bound.Ok = true;
	}
	else
	{
		for (size_t i = 0; i < errors.size(); ++i)
			bound.Problems.push_back(SProblem(SeverityError, ProblemBuild, fromUtf8(errors[i]),
			    "Correct the value; the view shows the material as the model file defines it until then."));
	}
	m_Bound[info.Index] = bound;
}

bool CAssimpBackend::nodePartUsable(std::string &problem) const
{
	NLGLTF::CJsonValue json;
	if (!json.parse(m_Sidecar.RootJson))
	{
		problem = "it does not parse again";
		return false;
	}
	NLPIPELINE::CToolLogger quiet;
	TNodePropertiesMap nodes;
	std::vector<std::string> told;
	if (readNodeSidecar(json, m_SidecarPath, nodes, quiet, m_Path, &told))
		return true;
	problem = told.empty() ? std::string("no reason given") : told.back();
	return false;
}

bool CAssimpBackend::importAndBuild(CMeshUtilsScene &scene, QString &error)
{
	CMeshUtilsSettings settings;
	settings.SourceFilePath = m_Path;
	settings.MaterialHook = this;
	// The import reads the model's sidecar as the shape process does (its node properties decide which
	// nodes give shapes); one that is damaged is left out (load() said why)
	settings.ModelSidecar = m_UseModelSidecar;
	bool imported = false;
	try
	{
		// what the project configuration (nel.cfg) cannot give does not stop the import: scene.messages()
		imported = importScene(scene, settings);
	}
	catch (const NLMISC::Exception &e)
	{
		NLPIPELINE::CProjectConfig::release();
		error = QString("Importing '%1' stopped: %2").arg(fromUtf8(m_Path), QString::fromUtf8(e.what()));
		return false;
	}
	// The import configures the texture search paths of the project for its own messages; the
	// session keeps its own path rules
	NLPIPELINE::CProjectConfig::release();
	if (!imported)
	{
		error = QString("Assimp cannot read '%1': %2").arg(fromUtf8(m_Path), fromUtf8(scene.error()));
		return false;
	}
	if (!buildScene(scene))
	{
		error = QString("The shapes of '%1' cannot be built: %2").arg(fromUtf8(m_Path), fromUtf8(scene.error()));
		return false;
	}
	return true;
}

bool CAssimpBackend::load(const SLoadContext &context, SLoadResult &result)
{
	m_Context = context;
	m_Path = toUtf8(context.Path);
	m_SidecarPath = sidecarPathOf(m_Path);
	m_NelSource = false;
	m_Sidecar = SSidecarContent();
	m_KeptEntries.clear();
	m_Materials.clear();
	m_Bound.clear();
	m_Building = nullptr;
	result = SLoadResult();
	result.SidecarPath = fromUtf8(m_SidecarPath);
	result.Files << context.Path;

	if (!QFileInfo(context.Path).isFile())
	{
		result.Error = QString("'%1' does not exist.").arg(context.Path);
		return false;
	}
	m_ModelStamp = SFileStamp::of(context.Path);

	std::string source;
	if (nelSourceOf(m_Path, source))
	{
		// Written by the .max converter: its own materials array holds the built materials
		m_NelSource = true;
		result.ReadOnlyReason = QString("This glTF was written by the .max converter from '%1': its materials belong to that .max file. "
		                                "Edit them in the .max file.")
		                            .arg(fromUtf8(source));
		readSidecarFile(m_Path, m_Sidecar);
	}
	else
	{
		result.Files << result.SidecarPath;
		readSidecarFile(m_SidecarPath, m_Sidecar);
		for (size_t i = 0; i < m_Sidecar.Errors.size(); ++i)
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, fromUtf8(m_Sidecar.Errors[i])));
		for (size_t i = 0; i < m_Sidecar.Warnings.size(); ++i)
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, fromUtf8(m_Sidecar.Warnings[i])));
		for (size_t e = 0; e < m_Sidecar.Entries.size(); ++e)
			for (size_t i = 0; i < m_Sidecar.Entries[e].Errors.size(); ++i)
				result.Messages.push_back(SProblem(SeverityError, ProblemLoad, fromUtf8(m_Sidecar.Entries[e].Errors[i])));
		if (!m_Sidecar.clean())
			result.ReadOnlyReason = QString("The sidecar '%1' has errors (see the messages): the editor does not write over it. Repair it "
			                                "or move it away, then open the model again.")
			                            .arg(result.SidecarPath);
	}
	m_UseModelSidecar = m_NelSource || m_Sidecar.clean();
	std::string nodeProblem;
	if (!m_NelSource && m_Sidecar.Exists && m_Sidecar.clean() && !nodePartUsable(nodeProblem))
	{
		// The editor does not own the nodes: they stay as they are when it saves
		m_UseModelSidecar = false;
		result.Messages.push_back(SProblem(SeverityError, ProblemLoad,
		    QString("The shape process cannot use the sidecar: %1").arg(fromUtf8(nodeProblem)),
		    "Repair the node part of the sidecar; the view shows the model without the properties of its nodes until then."));
	}

	CMeshUtilsScene scene;
	if (!importAndBuild(scene, result.Error))
		return false;
	for (size_t i = 0; i < scene.messages().size(); ++i)
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, fromUtf8(scene.messages()[i])));
	m_Materials = scene.materials();

	// The nodes: one per material of the model, in its order; the id is the material index + 1
	std::set<std::string> boundNames;
	for (size_t i = 0; i < m_Materials.size(); ++i)
	{
		const CMeshUtilsMaterial &mi = m_Materials[i];
		CMaterialNode node;
		node.setId(nodeIdOf(mi.Index));
		node.setSourceIndex((sint)mi.Index);
		node.setKind(NodeNel);
		if (mi.Binding == MeshUtilsMaterialUnnamed || !mi.HasName)
		{
			// Converted at every use: seeded from the first slot that uses it
			CMaterialParams params = newMaterialParams(std::string());
			const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
			bool seeded = false;
			for (size_t s = 0; s < shapes.size() && !seeded; ++s)
			{
				NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shapes[s].Shape.getPtr());
				for (size_t k = 0; mesh && k < shapes[s].Slots.size() && !seeded; ++k)
				{
					if (shapes[s].Slots[k].MaterialIndex == mi.Index && k < mesh->getNbMaterial())
					{
						params = seedFromConversion(mesh->getMaterial((uint)k), std::string());
						seeded = true;
					}
				}
			}
			node.setParams(params);
			node.setName(QString());
			node.setBinding(BindingUnnamed);
			node.setReadOnlyReason(QString("Material %1 of the model has no name: a sidecar entry is bound by name. Name it in the source file.")
			        .arg(mi.Index));
		}
		else if (mi.Binding == MeshUtilsMaterialDuplicate)
		{
			const sint first = mi.DuplicateOf;
			std::map<uint, SBound>::const_iterator b = first >= 0 ? m_Bound.find((uint)first) : m_Bound.end();
			CMaterialParams params = b != m_Bound.end() ? b->second.Params : newMaterialParams(mi.Name);
			params.Name = mi.Name;
			node.setParams(params);
			node.setName(fromUtf8(mi.Name));
			node.setBinding(BindingDuplicate);
			QString firstName = first >= 0 && (size_t)first < m_Materials.size() ? fromUtf8(m_Materials[first].Name) : QString();
			node.setReadOnlyReason(QString("Another material of the model, '%1', has the same name ignoring case: the shape process gives "
			                               "its slots that material. Give the materials different names in the source file.")
			        .arg(firstName));
		}
		else
		{
			std::map<uint, SBound>::const_iterator b = m_Bound.find(mi.Index);
			if (b == m_Bound.end())
			{
				result.Error = QString("The build did not bind material %1 '%2'.").arg(mi.Index).arg(fromUtf8(mi.Name));
				return false;
			}
			node.setParams(b->second.Params);
			node.setName(fromUtf8(mi.Name));
			node.setBinding(b->second.Binding);
			for (size_t p = 0; p < b->second.Problems.size(); ++p)
				node.addProblem(b->second.Problems[p]);
			if (!b->second.Ok)
				node.setReadOnlyReason("The parameters of the sidecar entry do not build (see the problems): repair the entry in the sidecar.");
			boundNames.insert(lowerName(mi.Name));
		}
		if (mi.HasName && !mi.Used)
			node.addProblem(SProblem(SeverityInfo, ProblemLoad, "No mesh of the model uses this material."));
		result.Nodes.push_back(node);
		result.TopLevel.push_back(node.id());
	}

	// The entries that match no material of the model are kept as they are
	if (!m_NelSource)
	{
		for (size_t e = 0; e < m_Sidecar.Entries.size(); ++e)
		{
			const SSidecarEntry &entry = m_Sidecar.Entries[e];
			if (!entry.Name.empty() && boundNames.count(lowerName(entry.Name)))
				continue;
			m_KeptEntries.push_back(entry.Json);
			if (!entry.Name.empty())
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The sidecar entry '%1' matches no material of the model: it is kept as it is.").arg(fromUtf8(entry.Name))));
		}
	}

	const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		const CMeshUtilsShape &ms = shapes[s];
		SDocShape d;
		d.Name = fromUtf8(ms.Name);
		d.Shape = ms.Shape;
		d.WorldMatrix = ms.WorldMatrix;
		d.ClassName = "mesh";
		for (size_t k = 0; k < ms.Slots.size(); ++k)
		{
			const uint index = ms.Slots[k].MaterialIndex;
			TNodeId id = nodeIdOf(index);
			d.UsedNodes.push_back(id);
			// The slot of a duplicate name gets the first material of the name
			if (index < m_Materials.size() && m_Materials[index].Binding == MeshUtilsMaterialDuplicate && m_Materials[index].DuplicateOf >= 0)
			{
				id = nodeIdOf((uint)m_Materials[index].DuplicateOf);
				d.UsedNodes.push_back(id);
			}
			d.Materials.push_back(id);
		}
		std::sort(d.UsedNodes.begin(), d.UsedNodes.end());
		d.UsedNodes.erase(std::unique(d.UsedNodes.begin(), d.UsedNodes.end()), d.UsedNodes.end());
		d.HasAnimation = hasAnimatedMaterial(d.Shape);
		result.Shapes.push_back(d);
	}
	const std::vector<CMeshUtilsNodeIssue> &issues = scene.nodeIssues();
	for (size_t i = 0; i < issues.size(); ++i)
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, fromUtf8(issues[i].Message)));
	result.Ok = true;
	return true;
}

uint32 CAssimpBackend::refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
{
	(void)document;
	if (!(generic & RebuildShape))
		return generic;
	// The assimp mesh build reads no mesh-side parameter (UV routing, crop, vertex colours) and builds
	// no water shape: only whether the material is lit is taken into the shape (CMeshBase lightable)
	for (size_t i = 0; i < change.Keys.size(); ++i)
	{
		const CParamKey &key = change.Keys[i];
		if (!key.isTexField() && (key.Param == P_bUnlighted || key.Param == P_iShaderType))
			return generic;
	}
	return generic & ~(uint32)RebuildShape;
}

bool CAssimpBackend::rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
    QString &error)
{
	updates.clear();
	if (SFileStamp::of(fromUtf8(m_Path)) != m_ModelStamp)
	{
		error = QString("'%1' changed on disk since it was opened: revert to open it again.").arg(fromUtf8(m_Path));
		return false;
	}
	std::set<TNodeId> wanted(nodes.begin(), nodes.end());
	const std::vector<SDocShape> &current = document.shapes();
	std::vector<int> indices;
	for (size_t i = 0; i < current.size(); ++i)
	{
		for (size_t k = 0; k < current[i].UsedNodes.size(); ++k)
		{
			if (wanted.count(current[i].UsedNodes[k]))
			{
				indices.push_back((int)i);
				break;
			}
		}
	}
	if (indices.empty())
		return true;

	CMeshUtilsScene scene;
	m_Building = &document;
	bool ok = importAndBuild(scene, error);
	m_Building = nullptr;
	if (!ok)
		return false;
	const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
	for (size_t i = 0; i < indices.size(); ++i)
	{
		SDocShape d = current[indices[i]];
		d.Shape = nullptr;
		d.SkipReason = "no-shape";
		for (size_t s = 0; s < shapes.size(); ++s)
		{
			if (fromUtf8(shapes[s].Name) == d.Name)
			{
				d.Shape = shapes[s].Shape;
				d.WorldMatrix = shapes[s].WorldMatrix;
				d.HasAnimation = hasAnimatedMaterial(d.Shape);
				d.SkipReason.clear();
				break;
			}
		}
		updates.push_back(TShapeUpdate(indices[i], d));
	}
	return true;
}

bool CAssimpBackend::save(const CDocument &document, QString &error)
{
	if (m_NelSource)
	{
		error = "This glTF was written by the .max converter: its materials are saved in the .max file.";
		return false;
	}
	m_SaveMessages.clear();
	// The sidecar as the save found it: the one it replaces, and what is put back when the replace
	// cannot be verified
	const QFileInfo target(fromUtf8(m_SidecarPath));
	const bool existed = target.exists();
	std::string before;
	if (existed && !readFileBytes(m_SidecarPath, before))
	{
		error = QString("The sidecar '%1' cannot be read: check that it is not locked, then save again.").arg(target.filePath());
		return false;
	}
	const SFileStamp beforeStamp = SFileStamp::of(target.filePath());

	// A load and a save never change the meaning of a material nobody edited. An edited material, and
	// one whose entry has the authoring record already, is written with its record and freshly built
	// keys; a converted one nobody edited gets no entry (the shape process converts it as before); an
	// imported entry nobody edited is written back as it was, as is the entry of a material whose
	// parameters do not build (it is never written wrong, and the others are saved)
	const std::vector<TNodeId> &top = document.topLevel();
	std::vector<SSidecarMaterial> materials;
	materials.reserve(top.size());
	bool bindable = false;
	for (size_t i = 0; i < top.size(); ++i)
	{
		const CMaterialNode *node = document.node(top[i]);
		if (!node || node->binding() == BindingUnnamed || node->binding() == BindingDuplicate)
			continue;
		bindable = true;
		const bool edited = document.isEditedSinceLoad(top[i]);
		if (!edited && node->binding() == BindingConverted)
			continue;
		SSidecarMaterial m;
		m.Name = toUtf8(node->name());
		m.Params = node->params();
		// what the entry holds besides what the editor writes stays
		const SSidecarEntry *entry = m_Sidecar.find(m.Name);
		if (entry)
			m.Previous = entry->Json;
		if (!edited && node->binding() == BindingImported && entry)
		{
			m.Verbatim = true;
			materials.push_back(m);
			continue;
		}
		std::vector<std::string> errors;
		if (!buildForShapes(m.Params, m.Built, errors))
		{
			const QString why = fromUtf8(errors.empty() ? std::string() : errors[0]);
			if (entry)
			{
				m.Verbatim = true;
				materials.push_back(m);
				m_SaveMessages << QString("The material '%1' was not written: its parameters do not build (%2). Its entry in the sidecar is "
				                          "kept as it was; repair the entry in the sidecar.")
				                      .arg(node->name(), why);
			}
			else
			{
				m_SaveMessages << QString("The material '%1' was not written: its parameters do not build (%2). It has no entry in the "
				                          "sidecar; the shape process converts the model's material.")
				                      .arg(node->name(), why);
			}
			continue;
		}
		materials.push_back(m);
	}
	if (!bindable)
	{
		error = "The model has no material a sidecar entry can be bound to (they have no name, or names that repeat): nothing to save.";
		return false;
	}
	if (materials.empty() && m_KeptEntries.empty() && !existed)
	{
		// no edit changes a material, and there is no sidecar: there is nothing to write
		return true;
	}

	std::string text, err;
	if (!writeSidecarText(materials, m_KeptEntries, text, err, m_Sidecar.RootJson))
	{
		error = fromUtf8(err);
		return false;
	}

	// A read-only sidecar is one that is not to be changed (not checked out): the replace would go
	// through, so the save stops here
	if (existed && !target.isWritable())
	{
		error = QString("The sidecar '%1' is read-only: make it writable (or check it out), then save again.").arg(target.filePath());
		return false;
	}

	// Written beside the sidecar, read back by the shape process's loader and by the editor's reader,
	// and only then put in its place
	std::string temp;
	if (!writeTempBeside(m_SidecarPath, text, temp, err))
	{
		error = fromUtf8(err);
		return false;
	}
	QString mismatch;
	{
		TMaterialMap loaded;
		NLPIPELINE::CToolLogger logger;
		std::vector<std::string> paths(1, temp);
		if (!loadMaterialSidecars(paths, loaded, logger, m_Path))
		{
			mismatch = "the shape process's loader refuses the written sidecar";
		}
		else
		{
			for (size_t i = 0; i < materials.size() && mismatch.isEmpty(); ++i)
			{
				TMaterialMap::const_iterator it = loaded.find(materials[i].Name);
				const SSidecarEntry *entry = m_Sidecar.find(materials[i].Name);
				if (materials[i].Verbatim)
				{
					// an entry written back as it was builds what it built before (one without built
					// keys, which the loader skips, too)
					if (entry && entry->Built
					    && (it == loaded.end() || materialBytes(*it->second) != materialBytes(*entry->Built)))
						mismatch = QString("the shape process's loader builds another material for '%1' than before").arg(fromUtf8(materials[i].Name));
				}
				else if (it == loaded.end())
					mismatch = QString("the shape process's loader does not find the material '%1' in it").arg(fromUtf8(materials[i].Name));
				else if (materialBytes(*it->second) != materialBytes(materials[i].Built))
					mismatch = QString("the shape process's loader builds another material for '%1' than the editor").arg(fromUtf8(materials[i].Name));
				else if (it->second->getStainedGlassWindow() != materials[i].Params.bStainedGlassWindow)
					mismatch = QString("the shape process's loader reads another stained glass flag for '%1'").arg(fromUtf8(materials[i].Name));
			}
		}
	}
	if (mismatch.isEmpty())
	{
		SSidecarContent back;
		parseSidecarText(text, "the written sidecar", back);
		if (!back.clean())
			mismatch = "the editor cannot read the written sidecar back";
		size_t unmatched = 0;
		for (size_t e = 0; e < back.Entries.size(); ++e)
		{
			bool matched = false;
			for (size_t i = 0; i < materials.size() && !matched; ++i)
				matched = lowerName(back.Entries[e].Name) == lowerName(materials[i].Name);
			if (!matched)
				++unmatched;
		}
		if (mismatch.isEmpty() && unmatched != m_KeptEntries.size())
			mismatch = QString("the written sidecar keeps %1 entries of other materials instead of %2").arg(unmatched).arg(m_KeptEntries.size());
		for (size_t i = 0; i < materials.size() && mismatch.isEmpty(); ++i)
		{
			const SSidecarEntry *entry = back.find(materials[i].Name);
			if (materials[i].Verbatim)
			{
				const SSidecarEntry *was = m_Sidecar.find(materials[i].Name);
				if (!entry || !was || entry->Json != was->Json)
					mismatch = QString("the entry of '%1' is not as it was").arg(fromUtf8(materials[i].Name));
				continue;
			}
			if (!entry || !entry->HasScript)
			{
				mismatch = QString("the material '%1' has no nel_material_script object in it").arg(fromUtf8(materials[i].Name));
				continue;
			}
			SParamsDiff diff = diffParams(materials[i].Params, entry->ScriptParams);
			if (!diff.empty() || entry->ScriptParams.Version != materials[i].Params.Version)
			{
				QString what = "its script version";
				if (!diff.Edits.empty())
					what = fromUtf8(paramInfo(diff.Edits[0].Key.Param).Name);
				else if (!diff.Tracks.empty())
					what = "an animation track";
				else if (diff.NameChanged)
					what = "the name";
				mismatch = QString("the material '%1' reads back with another %2").arg(fromUtf8(materials[i].Name), what);
			}
		}
	}
	// the sidecar has not changed since the save began (another program may have saved it meanwhile)
	if (mismatch.isEmpty())
	{
		std::string now;
		const bool exists = QFileInfo::exists(target.filePath());
		if (exists != existed || (exists && (!readFileBytes(m_SidecarPath, now) || now != before)))
			mismatch = "it changed on disk while it was being saved (another program saved it); reload it, or save again to overwrite it";
	}
	if (!mismatch.isEmpty())
	{
		NLMISC::CFile::deleteFile(temp);
		error = QString("The sidecar was not saved: %1. '%2' is as before.").arg(mismatch, fromUtf8(m_SidecarPath));
		return false;
	}
	if (!replaceWithTemp(m_SidecarPath, temp, err))
	{
		error = fromUtf8(err);
		return false;
	}
	std::string onDisk;
	if (!readFileBytes(m_SidecarPath, onDisk) || onDisk != text)
	{
		// the file from before goes back, with its time, so that the document does not take it for a
		// change by another program
		std::string restoreError;
		bool restored;
		if (existed)
		{
			restored = writeFileReplacing(m_SidecarPath, before, restoreError);
			if (restored && beforeStamp.Exists)
				restored = setModificationTime(target.filePath(), beforeStamp.Modified);
		}
		else
		{
			restored = NLMISC::CFile::deleteFile(m_SidecarPath) || !QFileInfo::exists(target.filePath());
		}
		error = restored ? QString("'%1' did not hold what was written after the save, and is as before now: check the disk and save again.")
		                       .arg(fromUtf8(m_SidecarPath))
		                 : QString("'%1' does not hold what was written after the save, and the file from before could not be put back (%2): "
		                           "check the disk, then save again.")
		                       .arg(fromUtf8(m_SidecarPath), fromUtf8(restoreError));
		return false;
	}
	// the next save starts from what is on disk now
	parseSidecarText(text, "the sidecar '" + m_SidecarPath + "'", m_Sidecar);
	return true;
}

QStringList CAssimpBackend::writtenFiles() const
{
	return QStringList() << fromUtf8(m_SidecarPath);
}

NL3D::CAnimation *CAssimpBackend::buildAnimation(const CDocument &document, int shape) const
{
	// The texture matrix tracks of the animated materials of the shape, from the key lists of their
	// parameters (the model file has no animation the editor reads)
	if (shape < 0 || shape >= (int)document.shapes().size())
		return nullptr;
	const SDocShape &d = document.shapes()[shape];
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)d.Shape);
	if (!mesh)
		return nullptr;
	NL3D::CAnimation *animation = new NL3D::CAnimation();
	uint tracks = 0;
	for (uint m = 0; m < mesh->getNbMaterial() && m < d.Materials.size(); ++m)
	{
		NL3D::CMaterialBase *animated = mesh->getAnimatedMaterial(m);
		const CMaterialNode *node = document.node(d.Materials[m]);
		if (!animated || !node || node->kind() != NodeNel)
			continue;
		tracks += addTexMatTracks(*animation, node->params(), animated->Name);
	}
	if (tracks == 0)
	{
		delete animation;
		return nullptr;
	}
	return animation;
}

} /* namespace NLMTLDOC */

/* end of file */
