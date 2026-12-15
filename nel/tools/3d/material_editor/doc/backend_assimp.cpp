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
#include "model_file_access.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/atomic.h>
#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>
#include <nel/3d/animated_material.h>
#include <nel/3d/animated_morph.h>
#include <nel/3d/animated_value.h>
#include <nel/3d/animation.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/track.h>
#include <nel/3d/transformable.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/track_keyframer.h>
#include <nel/pipeline/tool_logger.h>

#include <algorithm>
#include <memory>
#include <set>
#include <typeinfo>

#include "document.h"
#include "gltf_files.h"
#include "path_text.h"
#include "param_diff.h"

#include "../../mesh_utils/gltf_nel_scene.h"
#include "../../mesh_utils/material_sidecar.h"
#include "../../mesh_utils/model_extras.h"
#include "../../mesh_utils/nel_sidecar.h"
#include "../../nel_gltf/gltf_json_patch.h"
#include "../../nel_gltf/hex_blob.h"
#include "../../nel_gltf/json_value.h"
#include "../../nel_material/material_build.h"
#include "../../nel_material/material_logic.h"
#include "../../nel_material/material_script_json.h"

using namespace NLMTL;

namespace NLMTLDOC {

namespace {

/// The transform of an instance as an animatable: the values of its channels, by their names (no track of its own)
class CTransformValues : public NL3D::ITransformable
{
public:
	NL3D::ITrack *getDefaultTrack(uint valueId) override
	{
		(void)valueId;
		return nullptr;
	}
	void registerToChannelMixer(NL3D::CChannelMixer *mixer, const std::string &prefix) override
	{
		(void)mixer;
		(void)prefix;
	}
};

/// The type of the value of each channel the view binds a default animation to (registerToChannelMixer of the instance of a
/// shape, CSceneBinding::bindAnimation), by the name of the channel: those of the transform ("pos", "rotquat"...); of an
/// animated material, which the instance names "<material>.<value>"; of a morph target, "<target>MorphFactor". Null for a
/// name of none of them.
const std::type_info *channelValueType(const std::string &name)
{
	static std::map<std::string, const std::type_info *> s_Transform, s_Material, s_Morph;
	if (s_Transform.empty())
	{
		CTransformValues transform;
		for (uint id = NL3D::ITransformable::OwnerBit + 1; id < NL3D::ITransformable::AnimValueLast; ++id)
			s_Transform[transform.getValueName(id)] = &typeid(*transform.getValue(id));
		NL3D::CMaterialBase base;
		NL3D::CAnimatedMaterial material(&base);
		for (uint id = NL3D::CAnimatedMaterial::OwnerBit + 1; id < NL3D::CAnimatedMaterial::AnimValueLast; ++id)
			s_Material[material.getValueName(id)] = &typeid(*material.getValue(id));
		NL3D::CMorphBase morphBase;
		NL3D::CAnimatedMorph morph(&morphBase);
		s_Morph[morph.getValueName(NL3D::CAnimatedMorph::FactorValue)] = &typeid(*morph.getValue(NL3D::CAnimatedMorph::FactorValue));
	}
	std::map<std::string, const std::type_info *>::const_iterator it = s_Transform.find(name);
	if (it != s_Transform.end())
		return it->second;
	for (const std::pair<const std::string, const std::type_info *> &m : s_Morph)
		if (name.size() > m.first.size() && name.compare(name.size() - m.first.size(), m.first.size(), m.first) == 0)
			return m.second;
	const std::string::size_type dot = name.rfind('.');
	if (dot != std::string::npos && (it = s_Material.find(name.substr(dot + 1))) != s_Material.end())
		return it->second;
	return nullptr;
}

/// Reads the default animation of a shape that a glTF of the converter holds (nel_shape_anims) and checks it as the view plays it:
/// the bytes hold the animation and nothing after it, and the value of each track the view binds to a channel is of the type of
/// that channel (NeL's reader checks the tracks themselves: CAnimation::serial). Null, with why, when it does not read or a check
/// fails; the caller owns it.
NL3D::CAnimation *readShapeAnimation(const std::vector<uint8> &bytes, std::string &why)
{
	std::unique_ptr<NL3D::CAnimation> animation(new NL3D::CAnimation());
	try
	{
		// the classes of the tracks
		NL3D::registerSerial3d();
		NLMISC::CMemStream stream(true);
		stream.fill(bytes.empty() ? nullptr : &bytes[0], (uint32)bytes.size());
		animation->serial(stream);
		if ((uint32)stream.getPos() != (uint32)bytes.size())
		{
			why = NLMISC::toString("%u bytes follow the animation", (uint)(bytes.size() - (uint32)stream.getPos()));
			return nullptr;
		}
	}
	catch (const std::bad_alloc &)
	{
		why = "it asks for more memory than there is";
		return nullptr;
	}
	catch (const NLMISC::Exception &e)
	{
		// (a stream error, a class of track not registered)
		why = e.what();
		return nullptr;
	}
	std::set<std::string> names;
	animation->getTrackNames(names);
	for (const std::string &name : names)
	{
		const std::type_info *channel = channelValueType(name);
		if (!channel)
			continue;
		NL3D::ITrack *track = animation->getTrack(animation->getIdTrackByName(name));
		NL3D::CAnimatedValueBlock block;
		const NL3D::IAnimatedValue &value = track->eval(track->getBeginTime(), block);
		if (typeid(value) != *channel)
		{
			why = NLMISC::toString("its track '%s' gives a value of another type than the channel of its name", name.c_str());
			return nullptr;
		}
	}
	return animation.release();
}

/// The kind of a node by the word a converter's file has for its object (SCENELIB::nodeObjectKind), as the kinds
/// of a node of a .max file are told.
TSceneNodeKind kindOfObjectWord(const std::string &word)
{
	static const struct
	{
		const char *Word;
		TSceneNodeKind Kind;
	} kinds[] = {
		{ "mesh", SceneNodeMesh }, { "patch", SceneNodePatch }, { "shape", SceneNodeShape }, { "light", SceneNodeLight },
		{ "camera", SceneNodeCamera }, { "helper", SceneNodeHelper }, { "bone", SceneNodeBone }, { "particles", SceneNodeParticles },
		{ "target", SceneNodeTarget }, { "flare", SceneNodeNelObject }, { "pacs_box", SceneNodeNelObject }, { "pacs_cylinder", SceneNodeNelObject }
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i)
	{
		if (word == kinds[i].Word)
			return kinds[i].Kind;
	}
	return SceneNodeOther;
}

/// Gives a file the modification time it had (milliseconds since the epoch).
bool setModificationTime(const QString &path, qint64 msecs)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadWrite))
		return false;
	return file.setFileTime(QDateTime::fromMSecsSinceEpoch(msecs), QFileDevice::FileModificationTime);
}

/// Two paths name the same file, as the system compares them.
bool samePathAs(const QString &a, const QString &b)
{
	const QString x = QDir::cleanPath(QDir::fromNativeSeparators(a));
	const QString y = QDir::cleanPath(QDir::fromNativeSeparators(b));
#ifdef Q_OS_WIN
	return x.compare(y, Qt::CaseInsensitive) == 0;
#else
	return x == y;
#endif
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

/// The materials of a glTF of the .max converter that the lightmapper builds into shapes from the
/// lightmap scene stored in the file (asset.extras.nel_lmscene): those of the meshes of the nodes with
/// LightMap materials (nel_lightmap), whose shapes are its receivers.
void lightmapMaterialsOf(const NLGLTF::CJsonValue &root, std::set<uint> &out)
{
	out.clear();
	const NLGLTF::CJsonValue *asset = root.get("asset");
	const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
	if (!extras || !extras->get("nel_lmscene"))
		return;
	const NLGLTF::CJsonValue *nodes = root.get("nodes");
	const NLGLTF::CJsonValue *meshes = root.get("meshes");
	for (size_t n = 0; nodes && nodes->isArray() && n < nodes->size(); ++n)
	{
		const NLGLTF::CJsonValue *node = nodes->at(n);
		const NLGLTF::CJsonValue *nodeExtras = node->get("extras");
		const NLGLTF::CJsonValue *mesh = node->get("mesh");
		if (!nodeExtras || !nodeExtras->getBool("nel_lightmap", false) || !mesh || !mesh->isInt() || !meshes)
			continue;
		const NLGLTF::CJsonValue *m = meshes->at((size_t)mesh->asInt());
		const NLGLTF::CJsonValue *meshExtras = m ? m->get("extras") : nullptr;
		const NLGLTF::CJsonValue *used = meshExtras ? meshExtras->get("nel_materials") : nullptr;
		for (size_t k = 0; used && used->isArray() && k < used->size(); ++k)
			if (used->at(k)->isInt() && used->at(k)->asInt() >= 0)
				out.insert((uint)used->at(k)->asInt());
	}
}

/// The lightmap scene a glTF of the .max converter carries, read from its bytes in the thread of the
/// collection.
class CConverterLightmapSource : public ILightmapSceneSource
{
public:
	std::string Bytes;
	std::string Path;
	std::vector<std::string> TextureFolders;
	std::map<std::string, std::string> TextureFiles;
	std::vector<std::string> Missing;

	bool collect(NL3D::CLightmapScene &scene, std::string &error, const NLMISC::CAtomicInt *cancel, const std::function<void(float)> &progress) override
	{
		if (cancel && cancel->load())
			return false;
		std::string json;
		if (!NLGLTF::gltfJsonText(Bytes, json, error))
		{
			error = "'" + Path + "' does not read as a glTF: " + error;
			return false;
		}
		NLGLTF::CJsonValue root;
		std::string parseError;
		if (!root.parse(json, &parseError) || !root.isObject())
		{
			error = "the JSON of '" + Path + "' does not parse: " + parseError;
			return false;
		}
		const NLGLTF::CJsonValue *asset = root.get("asset");
		const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
		const NLGLTF::CJsonValue *blob = extras ? extras->get("nel_lmscene") : nullptr;
		std::vector<uint8> data;
		if (!blob || !NLGLTF::hexToBytes(blob->getString("data", ""), data) || data.empty())
		{
			error = "'" + Path + "' has no readable lightmap scene (asset.extras.nel_lmscene.data)";
			return false;
		}
		if (progress)
			progress(0.5f);
		try
		{
			// the stream holds the scene alone: bytes after it are refused as a damaged or a later scene
			scene.fromBytes(data);
		}
		catch (const NLMISC::Exception &e)
		{
			error = "the lightmap scene of '" + Path + "' does not read: " + e.what();
			return false;
		}
		if (scene.Receivers.empty())
		{
			error = "the lightmap scene of '" + Path + "' has no receiver";
			return false;
		}
		resolveLightmapSceneTextures(scene, TextureFiles, TextureFolders, Missing);
		if (progress)
			progress(1.f);
		return true;
	}
	std::vector<std::string> notes() const override
	{
		std::vector<std::string> notes;
		if (!Missing.empty())
		{
			std::string names;
			for (size_t i = 0; i < Missing.size(); ++i)
				names += (i ? ", " : "") + Missing[i];
			notes.push_back(NLMISC::toString("%u texture(s) of the scene's materials not found: ", (uint)Missing.size()) + names);
		}
		return notes;
	}
	std::string limits() const override
	{
		return "The lightmap scene stored in this glTF when it was saved from its .max file: its materials are read-only here (edit them in the "
		       ".max file), and its lights are the .max file's lightmap lights, which the File set lists only when they were also saved as glTF "
		       "lights.";
	}
};

QString fileNameOf(const std::string &path)
{
	return fromUtf8(NLMISC::CFile::getFilename(path));
}

/// The ticks of the key times of CParamTrack in a second.
const float s_TicksPerSecond = 4800.f;

/// The class of a built shape in the words of SDocShape::ClassName, as the .max backend names the classes of its build
QString shapeClassWords(NL3D::IShape *shape)
{
	if (dynamic_cast<NL3D::CMeshMultiLod *>(shape))
		return "multi_lod";
	if (dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
		return "mrm_skinned";
	if (dynamic_cast<NL3D::CMeshMRM *>(shape))
		return "mrm";
	if (dynamic_cast<NL3D::CMesh *>(shape))
		return "mesh";
	if (dynamic_cast<NL3D::CWaterShape *>(shape))
		return "water";
	if (dynamic_cast<NL3D::CFlareShape *>(shape))
		return "flare";
	if (dynamic_cast<NL3D::CSegRemanenceShape *>(shape))
		return "remanence";
	return "other";
}

bool geomSkinned(const NL3D::IMeshGeom *geom)
{
	if (const NL3D::CMeshGeom *g = dynamic_cast<const NL3D::CMeshGeom *>(geom))
		return g->isSkinned();
	if (const NL3D::CMeshMRMGeom *g = dynamic_cast<const NL3D::CMeshMRMGeom *>(geom))
		return g->isSkinned();
	return dynamic_cast<const NL3D::CMeshMRMSkinnedGeom *>(geom) != nullptr;
}

/// A built shape carries skin weights: its vertices are in the space of the skeleton (SDocShape::Skinned)
bool shapeSkinned(NL3D::IShape *shape)
{
	if (dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
		return true;
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		return m->getMeshGeom().isSkinned();
	if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return m->getMeshGeom().isSkinned();
	if (NL3D::CMeshMultiLod *m = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
		for (uint i = 0; i < m->getNumSlotMesh(); ++i)
			if (geomSkinned(&m->getMeshGeom(i)))
				return true;
	return false;
}

bool geomHasColors(const NL3D::IMeshGeom *geom)
{
	if (const NL3D::CMeshGeom *g = dynamic_cast<const NL3D::CMeshGeom *>(geom))
		return (g->getVertexBuffer().getVertexFormat() & NL3D::CVertexBuffer::PrimaryColorFlag) != 0;
	if (const NL3D::CMeshMRMGeom *g = dynamic_cast<const NL3D::CMeshMRMGeom *>(geom))
		return (g->getVertexBuffer().getVertexFormat() & NL3D::CVertexBuffer::PrimaryColorFlag) != 0;
	return false;
}

/// The vertices of a built shape carry colours (SDocShape::VertexColors)
bool shapeHasVertexColors(NL3D::IShape *shape)
{
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		return geomHasColors(&m->getMeshGeom());
	if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return geomHasColors(&m->getMeshGeom());
	if (NL3D::CMeshMultiLod *m = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
		for (uint i = 0; i < m->getNumSlotMesh(); ++i)
			if (geomHasColors(&m->getMeshGeom(i)))
				return true;
	return false;
}

/// The role of a shape the export's own build gives a node (a glTF of the converter) by the switch of the node that keeps it
/// out of the export; a portal and a cluster are told by the rows of the node (acceleratorRole)
TShapeRole roleOfSwitch(NLSCENEPROPS::TNodeShapeSwitch sw, const CNodePropValues *rows)
{
	switch (sw)
	{
	case NLSCENEPROPS::NodeGivesShape:
		return ShapeExported;
	case NLSCENEPROPS::NodeCollisionMesh:
		return ShapeCollision;
	case NLSCENEPROPS::NodeCollisionMeshExterior:
		return ShapeCollisionExterior;
	case NLSCENEPROPS::NodeAccelerator:
		return acceleratorRole(rows ? rows->value(NLSCENEPROPS::AccelType).asInt() : 0);
	default:
		return ShapeNotExported;
	}
}

/// A line the export says of a node (its ERROR, WARNING or SKIP line) as a message of the load
SProblem exportLineProblem(const std::string &line)
{
	if (line.compare(0, 7, "ERROR: ") == 0)
		return SProblem(SeverityError, ProblemLoad, QString("The export: %1").arg(fromUtf8(line.substr(7))));
	if (line.compare(0, 9, "WARNING: ") == 0)
		return SProblem(SeverityWarning, ProblemLoad, QString("The export: %1").arg(fromUtf8(line.substr(9))));
	return SProblem(SeverityInfo, ProblemLoad, QString("The export: %1").arg(fromUtf8(line)));
}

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
	c.SubMaterialsUnavailable = "A model file (glTF, FBX, OBJ, ...) has no Multi/Sub-Object materials: each of its materials is one material here.";
	c.CanAddMaterial = false;
	c.AddMaterialUnavailable = "A sidecar entry belongs to a material of the model: add the material in the source file.";
	c.CanConvertStandard = false;
	c.ConvertStandardUnavailable = "The materials of a model file are NeL Materials here already.";
	// a glTF in itself or in its sidecar: metadataStorage says per model
	c.CanChooseStorage = true;
	// (canEditNodeProp says per node and row)
	c.CanEditNodeProps = true;
	return c;
}

QString CAssimpBackend::lightsNotShown() const
{
	// (a model file with lights of its own: the import reads them, importLights. The converter writes every node of
	// the scene, a light too, with its name, its place, its class and its stored properties, and nothing of the light)
	if (!m_NelSource)
		return QString();
	return "This file was converted from a .max file: the node of a light does not carry the light itself (its kind, color, range, cone and target), "
	       "which the file keeps in its instance groups and its lightmap scene. The lighting reads no light from it and the view draws none: open "
	       "the .max file to see its lights.";
}

QString CAssimpBackend::pacsPrimitivesNotShown() const
{
	if (m_NelSource)
		return "This file was converted from a .max file: the node of a PACS primitive does not carry its shape and size, which the file keeps in a "
		       "block of data as the export wrote it. The view draws no primitive from it: open the .max file to see them.";
	return "PACS primitives are objects of a .max file: a model file of this kind holds none.";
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

bool CAssimpBackend::buildForStorage(const CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const
{
	if (!m_NelSource)
		return buildForShapes(params, material, errors);
	// the exact route of the converter's file replays the shape exporter's build: a LightMap material
	// keeps its shader (the lightmapper adds the lightmaps downstream)
	CBuildOptions options;
	options.ExportLighting = true;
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

const SSidecarEntry *CAssimpBackend::inFileEntry(uint index) const
{
	return index < m_InFile.Entries.size() ? &m_InFile.Entries[index] : nullptr;
}

void CAssimpBackend::readModelFile()
{
	m_InFile = SSidecarContent();
	m_FileUnwritable.clear();
	m_FileMaterialProblems.clear();
	m_MeshesProblem.clear();
	m_PrimitiveProblems.clear();
	m_LightmapMaterials.clear();
	// a glTF of the converter as the export tells one, with what it cannot read of it (the buffer files a .gltf names
	// looked for through the rule of the import)
	{
		const CModelFileAccess access(fromUtf8(m_Path), m_Context.Graphics);
		SNelGltfCheck check;
		checkNelGltfBytes(m_Path, m_ModelBytes, check, &access);
		m_NelSource = check.Mark == NelGltfMarked;
		m_NelGltfProblem = m_NelSource ? check.Problem : std::string();
		m_NelGltfWarnings = check.Warnings;
		m_NameMismatch = check.NameMismatch;
	}
	const std::string where = "the model '" + m_Path + "'";
	std::string json, err;
	if (!NLGLTF::gltfJsonText(m_ModelBytes, json, err))
	{
		m_FileUnwritable = err;
		m_InFile.Exists = true;
		m_InFile.Errors.push_back(where + ": " + err);
		return;
	}
	NLGLTF::CJsonValue root;
	if (!root.parse(json, &err) || !root.isObject())
	{
		m_FileUnwritable = "its JSON does not parse (" + (err.empty() ? std::string("not an object") : err) + ")";
		m_InFile.Exists = true;
		m_InFile.Errors.push_back(where + " is not a glTF JSON object (" + (err.empty() ? std::string("not an object") : err) + "): repair it");
		return;
	}
	parseModelMaterials(root, where, m_InFile);
	// what the edits of the extras can write into
	NLGLTF::CGltfExtrasPatch patch;
	if (!patch.init(m_ModelBytes, err))
	{
		m_FileUnwritable = err;
	}
	else
	{
		m_FileMaterialProblems.resize(patch.numMaterials());
		for (uint i = 0; i < patch.numMaterials(); ++i)
		{
			const NLGLTF::SGltfMaterialSpan &m = patch.material(i);
			if (!m.IsObject)
				m_FileMaterialProblems[i] = "the material is not an object";
			else if (m.DuplicateExtras)
				m_FileMaterialProblems[i] = "it has the member \"extras\" twice";
			else if (m.Extras >= 0 && !m.ExtrasIsObject)
				m_FileMaterialProblems[i] = "its extras are not an object (data of another tool)";
		}
		// what the edits of the materials of the primitives cannot write
		m_MeshesProblem = patch.meshesProblem();
		for (uint m = 0; m < patch.numMeshes(); ++m)
		{
			for (uint p = 0; p < patch.numPrimitives(m); ++p)
			{
				sint material;
				std::string why;
				if (!patch.primitiveMaterial(m, p, material, why))
					m_PrimitiveProblems[std::make_pair(m, p)] = why;
			}
		}
	}
	if (m_NelSource)
		lightmapMaterialsOf(root, m_LightmapMaterials);
	// the default animations of the shapes the file holds as the shape process wrote them (nel_shape_anims), by the names of their
	// nodes (an entry that is not the bytes of a file refuses the file: the export and its build of the shapes for the view say so).
	// The export writes their bytes as they are; the view plays an animation that reads and passes the checks of
	// readShapeAnimation, and the load says why of another, whose shape plays none
	m_ShapeAnims.clear();
	m_ShapeAnimProblems.clear();
	const NLGLTF::CJsonValue *asset = m_NelSource ? root.get("asset") : nullptr;
	const NLGLTF::CJsonValue *assetExtras = asset && asset->isObject() ? asset->get("extras") : nullptr;
	const NLGLTF::CJsonValue *anims = assetExtras && assetExtras->isObject() ? assetExtras->get("nel_shape_anims") : nullptr;
	for (size_t i = 0; anims && anims->isArray() && i < anims->size(); ++i)
	{
		const NLGLTF::CJsonValue *entry = anims->at(i);
		const NLGLTF::CJsonValue *data = entry && entry->isObject() ? entry->get("data") : nullptr;
		std::vector<uint8> bytes;
		if (!data || !data->isString() || !NLGLTF::hexToBytes(data->asString(), bytes) || bytes.empty())
			continue;
		const std::string name = entry->getString("name", std::string());
		std::string why;
		std::unique_ptr<NL3D::CAnimation> animation(readShapeAnimation(bytes, why));
		if (animation)
			m_ShapeAnims[name] = bytes;
		else
			m_ShapeAnimProblems.push_back(std::make_pair(name, why));
	}
}

std::unique_ptr<ILightmapSceneSource> CAssimpBackend::lightmapSceneSource(const CDocument &document, const std::shared_ptr<IBackend> &self,
    QString &reason) const
{
	(void)self;
	if (!m_NelSource || m_LightmapMaterials.empty())
	{
		reason = m_NelSource
		    ? QString("This glTF, saved from a .max file, carries no lightmap scene: its .max file has no lightmap receiver.")
		    : QString("A model file carries no lightmap scene: nothing in it says which surfaces take lightmaps, from which UV set, or "
		              "with which lights and groups. Lightmaps are shown for .max files and for the glTF files saved from them: "
		              "open the .max file for its lightmaps.");
		return std::unique_ptr<ILightmapSceneSource>();
	}
	std::unique_ptr<CConverterLightmapSource> source(new CConverterLightmapSource());
	source->Bytes = m_ModelBytes;
	source->Path = m_Path;
	if (m_Context.AssetPaths)
		source->TextureFolders = m_Context.AssetPaths->textureFolders();
	source->TextureFolders.push_back(NLMISC::CFile::getPath(m_Path));
	documentTextureFiles(document, source->TextureFiles);
	return std::unique_ptr<ILightmapSceneSource>(source.release());
}

bool CAssimpBackend::canStoreIn(TStorage s, QString *reason) const
{
	QString why;
	if (s == StorageModelFile && !m_Gltf)
		why = QString("Only a glTF model (.gltf, .glb) can hold its NeL data itself: '%1' keeps it in its sidecar '%2'.")
		          .arg(fileNameOf(m_Path), fileNameOf(m_SidecarPath));
	else if (s == StorageSidecar && m_NelSource)
		why = "This glTF was saved from a .max file: its export reads the NeL data "
		      "in the file itself, never a sidecar.";
	else if (s == StorageModelFile && !m_FileUnwritable.empty())
		why = QString("The editor cannot write into the model file (%1): its NeL data stays in the sidecar.").arg(fromUtf8(m_FileUnwritable));
	else if (s != m_Storage)
	{
		for (size_t i = 0; i < m_Materials.size() && why.isEmpty(); ++i)
		{
			const CMeshUtilsMaterial &mi = m_Materials[i];
			const SSidecarEntry *own = mi.FileIndex >= 0 ? inFileEntry((uint)mi.FileIndex) : nullptr;
			const bool unnamed = mi.Binding == MeshUtilsMaterialUnnamed || !mi.HasName;
			const bool duplicate = mi.Binding == MeshUtilsMaterialDuplicate;
			if (s == StorageSidecar && own && own->HasNelKeys && (unnamed || duplicate))
				why = unnamed ? QString("Material %1 holds NeL data in the model file but has no name, and a sidecar binds its entries by name: "
				                        "name it in the source file first.")
				                    .arg(mi.Index)
				              : QString("The material '%1' holds NeL data in the model file but repeats the name of another material, and a "
				                        "sidecar binds its entries by name: give the materials different names in the source file first.")
				                    .arg(fromUtf8(mi.Name));
			if (s == StorageModelFile && !unnamed && !duplicate && m_Sidecar.find(mi.Name))
			{
				if (mi.FileIndex < 0 || (size_t)mi.FileIndex >= m_FileMaterialProblems.size())
					why = QString("The material '%1' has no place in the model file's materials: its NeL data stays in the sidecar.").arg(fromUtf8(mi.Name));
				else if (!m_FileMaterialProblems[mi.FileIndex].empty())
					why = QString("The material '%1' cannot take NeL data in the model file (%2): its data stays in the sidecar.")
					          .arg(fromUtf8(mi.Name), fromUtf8(m_FileMaterialProblems[mi.FileIndex]));
			}
		}
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

QString CAssimpBackend::storageNote() const
{
	QStringList notes;
	const QString place = storagePlaceNote();
	if (!place.isEmpty())
		notes << place;
	// the material of a primitive is a part of the glTF: an assignment goes into it wherever the NeL data is
	if (m_Gltf && !m_NelSource)
		notes << QString("Material assignments are always written into the model file '%1'.").arg(fileNameOf(m_Path));
	// what a save of the sidecar replaces in the entries of materials nobody edited: said before the save does it
	const QString replaced = sidecarDifferencesNote();
	if (!replaced.isEmpty())
		notes << replaced;
	return notes.join(" ");
}

namespace {

/// A member of a sidecar entry a save replaces, in words: for a message of the load (the value in the file and the value
/// a save writes), and shorter for the note of the save.
QString replacedWords(const SSidecarReplaced &r, bool note)
{
	const QString member = fromUtf8(r.Member), inFile = fromUtf8(r.InFile), written = fromUtf8(r.Written);
	if (r.InFile.empty())
		return note ? QString("%1 is added as %2").arg(member, written) : QString("%1 is not in the file and is %2 when saved").arg(member, written);
	if (r.Written.empty())
		return note ? QString("%1 %2 is taken out").arg(member, inFile) : QString("%1 is %2 in the file and is taken out when saved").arg(member, inFile);
	return note ? QString("%1 %2 becomes %3").arg(member, inFile, written) : QString("%1 is %2 in the file and %3 when saved").arg(member, inFile, written);
}

/// The entries of a sidecar as its file has them, by their names: read from the text of the file, so that their numbers
/// have the digits of the file (those of SSidecarEntry::Json are written again as floats).
class CSidecarAsRead
{
public:
	explicit CSidecarAsRead(const SSidecarContent &sidecar)
	{
		const NLGLTF::CJsonValue *materials = !sidecar.Text.empty() && m_Root.parse(sidecar.Text) && m_Root.isObject() ? m_Root.get("materials") : nullptr;
		for (size_t i = 0; materials && materials->isArray() && i < materials->size(); ++i)
		{
			const NLGLTF::CJsonValue *entry = materials->at(i);
			if (entry->isObject() && !entry->getString("name", std::string()).empty())
				m_Entries[entry->getString("name", std::string())] = entry;
		}
	}
	const NLGLTF::CJsonValue *entry(const std::string &name) const
	{
		const std::map<std::string, const NLGLTF::CJsonValue *>::const_iterator it = m_Entries.find(name);
		return it != m_Entries.end() ? it->second : nullptr;
	}

private:
	NLGLTF::CJsonValue m_Root;
	std::map<std::string, const NLGLTF::CJsonValue *> m_Entries;
};

} // namespace

QString CAssimpBackend::sidecarDifferencesNote() const
{
	// (a save that moves the data out of the sidecar takes the entries as they are)
	if (m_SidecarDifferences.empty() || m_Storage != StorageSidecar || m_SavedStorage != StorageSidecar)
		return QString();
	QStringList materials;
	for (const SSidecarDifference &d : m_SidecarDifferences)
	{
		QStringList words;
		for (const SSidecarReplaced &r : d.Replaced)
			words << replacedWords(r, true);
		if (d.WithoutBuiltKeys)
			words << QString("its built keys are added, which the export then builds the material from");
		materials << QString("'%1' (%2)").arg(fromUtf8(d.Name), words.join("; "));
	}
	return QString("Saving writes the sidecar entry of every material with a NeL Material record again from the record, edited or not, which "
	               "replaces values the sidecar holds now (the messages of the load say more): %1.")
	    .arg(materials.join(", "));
}

bool CAssimpBackend::sidecarMaterialOf(const std::string &name, TBinding binding, const CMaterialParams &params, bool edited, SSidecarMaterial &m,
    bool &builds, std::string &why) const
{
	// A load and a save never change the meaning of a material nobody edited. An edited material, and
	// one whose entry has the authoring record already, is written with its record and freshly built
	// keys; a converted one nobody edited gets no entry (the shape process converts it as before); an
	// imported entry nobody edited is written back as it was, as is the entry of a material whose
	// parameters do not build (it is never written wrong, and the others are saved)
	m = SSidecarMaterial();
	builds = true;
	why.clear();
	if (!edited && binding == BindingConverted)
		return false;
	m.Name = name;
	m.Params = params;
	// what the entry holds besides what the editor writes stays
	const SSidecarEntry *entry = m_Sidecar.find(m.Name);
	if (entry)
		m.Previous = entry->Json;
	// a material nobody edited whose NeL data is in the model file keeps it there
	if (!edited && !entry)
		return false;
	if (!edited && binding == BindingImported && entry)
	{
		m.Verbatim = true;
		return true;
	}
	std::vector<std::string> errors;
	if (!buildForShapes(m.Params, m.Built, errors))
	{
		builds = false;
		why = errors.empty() ? std::string() : errors[0];
		m.Verbatim = entry != nullptr;
		return entry != nullptr;
	}
	return true;
}

bool CAssimpBackend::sidecarDifferenceOf(const std::string &name, TBinding binding, const CMaterialParams &params, const NLGLTF::CJsonValue *inFile,
    SSidecarDifference &difference, QString &problem) const
{
	difference = SSidecarDifference();
	problem.clear();
	// (a sidecar with errors is not written over; a save that moves the data takes the entries as they are)
	if (m_NelSource || m_Storage != StorageSidecar || m_SavedStorage != StorageSidecar || !m_Sidecar.clean())
		return false;
	if (binding == BindingUnnamed || binding == BindingDuplicate)
		return false;
	SSidecarMaterial m;
	bool builds = true;
	std::string why;
	if (!sidecarMaterialOf(name, binding, params, false, m, builds, why) || m.Verbatim)
		return false;
	std::string error;
	difference.Name = name;
	if (!sidecarReplacedValues(m, difference.Replaced, difference.WithoutBuiltKeys, error, inFile))
	{
		problem = fromUtf8(error);
		return false;
	}
	return !difference.Replaced.empty() || difference.WithoutBuiltKeys;
}

void CAssimpBackend::refreshSidecarDifferences(const CDocument &document)
{
	m_SidecarDifferences.clear();
	const CSidecarAsRead asRead(m_Sidecar);
	for (TNodeId id : document.topLevel())
	{
		const CMaterialNode *node = document.node(id);
		SSidecarDifference difference;
		QString problem;
		if (node && sidecarDifferenceOf(toUtf8(node->name()), node->binding(), node->params(), asRead.entry(toUtf8(node->name())), difference, problem))
			m_SidecarDifferences.push_back(difference);
	}
}

QString CAssimpBackend::saveTargets() const
{
	QStringList lines;
	if (m_Gltf && !m_NelSource && m_Storage != StorageModelFile)
		lines << QString("Saving writes the NeL data of the materials into the sidecar '%1' and the material assignments into the model file '%2'.")
		             .arg(fileNameOf(m_SidecarPath), fileNameOf(m_Path));
	// (the note under the selector has each value)
	if (!sidecarDifferencesNote().isEmpty())
		lines << QString("Saving replaces values the sidecar '%1' holds in the %2 nobody edited: the note under \"NeL data\" lists them.")
		             .arg(fileNameOf(m_SidecarPath), m_SidecarDifferences.size() == 1 ? QString("entry of a material") : QString("entries of %1 materials").arg(m_SidecarDifferences.size()));
	return lines.join("\n");
}

QString CAssimpBackend::storagePlaceNote() const
{
	if (m_Storage != m_SavedStorage)
	{
		// what the place it leaves holds moves with it
		bool held = false;
		if (m_SavedStorage == StorageSidecar)
			held = m_Sidecar.Exists && !m_Sidecar.Entries.empty();
		for (size_t e = 0; m_SavedStorage == StorageModelFile && e < m_InFile.Entries.size(); ++e)
			held = held || m_InFile.Entries[e].HasNelKeys;
		if (!held)
			return m_Storage == StorageModelFile ? QString("Saving writes the NeL data of the edited materials into the model file.")
			                                     : QString("Saving writes the NeL data of the edited materials into the sidecar.");
		return m_Storage == StorageModelFile ? QString("Saving moves the NeL data of the materials into the model file and takes it out of the sidecar.")
		                                     : QString("Saving moves the NeL data of the materials into the sidecar and takes it out of the model file.");
	}
	if (m_BothPlaces && m_Storage == StorageSidecar)
		return "The sidecar and the model file both hold NeL data: where a material has both, the sidecar's entry overrides the file's own "
		       "data. Saving writes to the sidecar.";
	return QString();
}

SMetadataStorage CAssimpBackend::metadataStorage() const
{
	SMetadataStorage s;
	s.Applies = true;
	s.InFile = m_Storage == StorageModelFile;
	s.CanChoose = canStoreIn(s.InFile ? StorageSidecar : StorageModelFile, &s.Reason);
	s.Note = storageNote();
	s.Targets = saveTargets();
	return s;
}

bool CAssimpBackend::setMetadataStorage(bool inFile, QString *reason)
{
	const TStorage s = inFile ? StorageModelFile : StorageSidecar;
	// back to where the data is on disk (an undo) needs no check: nothing was written yet
	if (s != m_Storage && s != m_SavedStorage && !canStoreIn(s, reason))
		return false;
	m_Storage = s;
	return true;
}

void CAssimpBackend::bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material)
{
	if (m_Building)
	{
		// A rebuild: the document's current parameters (mapImport made sure it knows every material)
		const CMaterialNode *node = m_Building->node(nodeIdOf(loadedIndexOf(info.Index)));
		std::vector<std::string> errors;
		NL3D::CMaterial built;
		if (node && buildForShapes(node->params(), built, errors))
			material = built;
		return;
	}

	// The place of the material's NeL data, in the order of the shape process: the sidecar entry of its
	// name, then the material's own data in the model file (by its place), then none
	SBound bound;
	const SSidecarEntry *sidecar = m_NelSource ? nullptr : m_Sidecar.find(info.Name);
	const SSidecarEntry *own = info.FileIndex >= 0 ? inFileEntry((uint)info.FileIndex) : nullptr;
	const bool ownData = own && (own->HasScript || own->HasBuilt);
	const TMeshUtilsMaterialSource source = meshUtilsMaterialSource(sidecar != nullptr, ownData, false);
	const SSidecarEntry *entry = nullptr;
	if (source == MeshUtilsSourceModelSidecar)
		entry = sidecar;
	else if (source == MeshUtilsSourceModelFile)
		entry = own;
	const char *place = source == MeshUtilsSourceModelFile ? "the material's own NeL data in the model file" : "the sidecar entry";
	if (sidecar && own && own->HasNelKeys)
		bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
		    "The material has NeL data both in the sidecar and in the model file: the sidecar's entry overrides the file's own data, as in "
		    "the export."));
	if (entry && entry->HasScript && entry->ScriptReport.Errors.empty())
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
		    QString("Read from the built material of %1, which has no NeL Material record (nel_material_script): what the built material does not "
		            "tell has the values of a new material. Saving an edit writes the full record.")
		        .arg(place)));
		addLines(bound.Problems, SeverityInfo, undetermined);
		addLines(bound.Problems, SeverityWarning, entry->Warnings);
	}
	else
	{
		bound.Params = seedFromConversion(material, info.Name);
		bound.Binding = BindingConverted;
		bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
		    "No NeL data: a new NeL Material with the colors, the opacity and the diffuse texture of the model's material. Saving an edit "
		    "writes its NeL data."));
		if (sidecar)
			addLines(bound.Problems, SeverityWarning, sidecar->Warnings);
	}
	// A glTF of the .max converter: the view shows the material of the file, which its exact route builds
	if (m_NelSource && entry && entry->Built)
	{
		material = *entry->Built;
		bound.Ok = true;
		m_Bound[info.Index] = bound;
		return;
	}

	// The shapes get the material the parameters build, as the shape process will once it is saved
	std::vector<std::string> errors;
	NL3D::CMaterial built;
	if (buildForShapes(bound.Params, built, errors))
	{
		NL3D::CMaterial stored;
		std::vector<std::string> ignored;
		if (entry && entry->HasScript && entry->Built && buildForStorage(bound.Params, stored, ignored)
		    && (materialBytes(stored) != materialBytes(*entry->Built) || entry->Built->getStainedGlassWindow() != bound.Params.bStainedGlassWindow))
		{
			bound.BuiltDiffers = (sint)bound.Problems.size();
			bound.Problems.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("The built material of %1 (its nel_* keys) differs from what its NeL Material record builds (it was changed outside the "
			            "editor): the view shows what the record builds, and saving an edit writes the built material from it.")
			        .arg(place)));
		}
		if (bound.Binding == BindingConverted && materialBytes(built) != materialBytes(material))
			bound.Problems.push_back(SProblem(SeverityInfo, ProblemLoad,
			    "The view shows the NeL Material made from the model's material. Until it is edited and saved, the export "
			    "converts the model's material itself, which gives a different material."));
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
		problem = "it cannot be read again";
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
	return importModel(scene, error) && buildModel(scene, error);
}

bool CAssimpBackend::importModel(CMeshUtilsScene &scene, QString &error)
{
	CMeshUtilsSettings settings;
	settings.SourceFilePath = m_Path;
	settings.MaterialHook = this;
	// (the properties of the nodes as the document has them, once it has them: nodeProps)
	settings.NodePropsHook = this;
	// the shapes of the nodes the model's own switches keep out of the export, for a view that shows everything
	settings.UnexportedShapes = m_Context.Options.AllGeometryNodes;
	// The import reads the model's sidecar and its own NeL data as the shape process does (the node
	// properties decide which nodes give shapes); what is damaged is left out (load() said why)
	settings.ModelSidecar = m_UseModelSidecar;
	settings.ModelExtras = m_UseModelExtras;
	// The session read the project configuration (graphics/nel.cfg): the import applies none of its own,
	// which would change process-wide state from the thread of the load, and tells what the session's
	// cannot give (scene.messages()); the textures are found by the session's path rules
	settings.ProjectConfiguration = false;
	for (int i = 0; i < m_Context.ConfigMessages.size(); ++i)
		settings.ConfigurationMessages.push_back(toUtf8(m_Context.ConfigMessages[i]));
	// the files the model names itself (a glTF's buffers, an OBJ's material library): the folder of the model and the
	// project's graphics folder only; what is refused is named in the messages
	const CModelFileAccess access(fromUtf8(m_Path), m_Context.Graphics);
	settings.FileAccess = &access;
	bool imported = false;
	try
	{
		imported = importScene(scene, settings);
	}
	catch (const NLMISC::Exception &e)
	{
		error = QString("Importing '%1' stopped: %2").arg(fromUtf8(m_Path), QString::fromUtf8(e.what()));
		return false;
	}
	if (!imported)
	{
		error = QString("'%1' cannot be read as a model: %2").arg(fromUtf8(m_Path), fromUtf8(scene.error()));
		return false;
	}
	return true;
}

bool CAssimpBackend::buildModel(CMeshUtilsScene &scene, QString &error)
{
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
	m_NelGltfProblem.clear();
	m_NelGltfWarnings.clear();
	m_NameMismatch.clear();
	m_Sidecar = SSidecarContent();
	m_KeptEntries.clear();
	m_SidecarDifferences.clear();
	m_Materials.clear();
	m_Lights.clear();
	m_Bound.clear();
	m_Building = nullptr;
	m_PrimitivesSaved = false;
	m_DiskMaterials.clear();
	m_ImportToLoaded.clear();
	m_FileOnlyMaterials.clear();
	m_ParticleFolders.reset();
	m_ParticleLookups.clear();
	m_ParticleSystemsNow.clear();
	m_ParticleNodes.clear();
	m_ParticleMessages.clear();
	result = SLoadResult();
	result.SidecarPath = fromUtf8(m_SidecarPath);
	result.Files << context.Path;

	if (!QFileInfo(context.Path).isFile())
	{
		result.Error = QString("'%1' does not exist.").arg(context.Path);
		return false;
	}
	m_ModelStamp = SFileStamp::of(context.Path);

	// The model's own NeL data (a glTF): read from its bytes, which a save into the file patches
	m_Gltf = isGltfModelFile(m_Path);
	m_ModelBytes.clear();
	m_InFile = SSidecarContent();
	m_FileUnwritable.clear();
	m_FileMaterialProblems.clear();
	m_LightmapMaterials.clear();
	m_UseModelExtras = true;
	m_BothPlaces = false;
	m_Written.clear();
	if (m_Gltf)
	{
		if (!readFileBytes(m_Path, m_ModelBytes))
		{
			result.Error = QString("'%1' cannot be read: check that it is not locked.").arg(context.Path);
			return false;
		}
		readModelFile();
	}

	if (m_NelSource)
	{
		// Written by the .max converter: its own materials array holds the built materials, the exact
		// route of the shape process reads them and no sidecar
		result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
		    "This glTF was saved from a .max file: its export reads the NeL data in the "
		    "file itself. Edits are saved into the file."));
		// what the export says of the file, by the check it goes by
		if (!m_NameMismatch.empty())
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, QString("'%1': %2.").arg(fileNameOf(m_Path), fromUtf8(m_NameMismatch))));
		for (const std::string &warning : m_NelGltfWarnings)
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, QString("The export reads this glTF with a warning: %1.").arg(fromUtf8(warning))));
		if (!m_NelGltfProblem.empty())
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, QString("The export of this glTF fails: %1.").arg(fromUtf8(m_NelGltfProblem))));
		if (QFileInfo::exists(result.SidecarPath))
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("The sidecar '%1' is not used: the export of a glTF saved from a .max file reads no sidecar.").arg(result.SidecarPath),
			    "Move its content into the file, or remove it."));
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
	m_UseModelSidecar = !m_NelSource && m_Sidecar.clean();
	std::string nodeProblem;
	if (!m_NelSource && m_Sidecar.Exists && m_Sidecar.clean() && !nodePartUsable(nodeProblem))
	{
		// The editor does not own the nodes: they stay as they are when it saves
		m_UseModelSidecar = false;
		result.Messages.push_back(SProblem(SeverityError, ProblemLoad,
		    QString("The export cannot use the sidecar: %1").arg(fromUtf8(nodeProblem)),
		    "Repair the node part of the sidecar; the view shows the model without the properties of its nodes until then."));
	}

	// The model file's own NeL data: its problems, as the editor reads it and as the shape process does
	if (m_Gltf)
	{
		for (size_t i = 0; i < m_InFile.Errors.size(); ++i)
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, fromUtf8(m_InFile.Errors[i])));
		for (size_t e = 0; e < m_InFile.Entries.size(); ++e)
			for (size_t i = 0; i < m_InFile.Entries[e].Errors.size(); ++i)
				result.Messages.push_back(SProblem(SeverityError, ProblemLoad, fromUtf8(m_InFile.Entries[e].Errors[i])));
		std::string problem;
		if (m_InFile.clean() && m_FileUnwritable.empty())
		{
			CModelExtras extras;
			NLPIPELINE::CToolLogger quiet;
			std::vector<std::string> told;
			if (!readModelExtrasBytes(m_ModelBytes, m_Path, extras, quiet, m_Path, &told))
				problem = told.empty() ? std::string("no reason given") : told.back();
		}
		if (!m_InFile.clean() || !problem.empty())
		{
			if (!problem.empty())
				result.Messages.push_back(SProblem(SeverityError, ProblemLoad, fromUtf8(problem)));
			// the view shows the model without it, and nothing is written over it
			m_UseModelExtras = false;
			if (result.ReadOnlyReason.isEmpty())
				result.ReadOnlyReason = QString("The NeL data in the model file '%1' has errors (see the messages): the editor does not write over "
				                                "it. Repair it, then open the model again.")
				                            .arg(context.Path);
		}
	}

	std::unique_ptr<CMeshUtilsScene> imported(new CMeshUtilsScene());
	if (!importAndBuild(*imported, result.Error))
	{
		// NeL data of the file that the import cannot bind (a model whose tree assimp reads otherwise):
		// the model opens without it, read-only
		if (!m_UseModelExtras || result.Error.indexOf("The NeL data") < 0)
			return false;
		result.Messages.push_back(SProblem(SeverityError, ProblemLoad, result.Error));
		if (result.ReadOnlyReason.isEmpty())
			result.ReadOnlyReason = QString("The NeL data in the model file '%1' cannot be used (see the messages): the editor does not write "
			                                "over it.")
			                            .arg(context.Path);
		result.Error.clear();
		m_UseModelExtras = false;
		m_Bound.clear();
		imported.reset(new CMeshUtilsScene());
		if (!importAndBuild(*imported, result.Error))
			return false;
	}
	CMeshUtilsScene &scene = *imported;
	for (size_t i = 0; i < scene.messages().size(); ++i)
	{
		// (a mistake in the file, which the exports refuse to follow)
		const QString text = fromUtf8(scene.messages()[i]);
		if (text.startsWith("ASSET ERROR: "))
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, text.mid(13)));
		else
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, text));
	}
	m_Materials = scene.materials();
	m_Lights = scene.lights();
	// the editor writes into the material of the file a scene material is: the import's pairing gives it
	if (m_Gltf && m_FileUnwritable.empty() && !m_UseModelExtras)
		m_FileUnwritable = "its NeL data cannot be used";
	else if (m_Gltf && m_FileUnwritable.empty() && !scene.modelFileUnpaired().empty())
		m_FileUnwritable = "the editor cannot match the meshes and materials it reads to the file: " + scene.modelFileUnpaired();

	// Where the data is saved: where it is (both places: the sidecar, which wins), else the setting
	{
		bool fileHas = false;
		for (size_t e = 0; e < m_InFile.Entries.size(); ++e)
			fileHas = fileHas || m_InFile.Entries[e].HasNelKeys;
		const bool sidecarHas = !m_NelSource && m_Sidecar.Exists && !m_Sidecar.Entries.empty();
		m_BothPlaces = fileHas && sidecarHas;
		if (m_NelSource)
			m_Storage = StorageModelFile;
		else if (!m_Gltf || sidecarHas)
			m_Storage = StorageSidecar;
		else if (fileHas)
			m_Storage = StorageModelFile;
		else
			m_Storage = context.PreferStorageInFile && m_FileUnwritable.empty() ? StorageModelFile : StorageSidecar;
		m_SavedStorage = m_Storage;
	}

	// The nodes: one per material of the model, in its order; the id is the material index + 1
	std::set<std::string> boundNames;
	// (the entries of the sidecar with the digits of the file, for what a save replaces of them)
	const CSidecarAsRead sidecarAsRead(m_Sidecar);
	for (size_t i = 0; i < m_Materials.size(); ++i)
	{
		const CMeshUtilsMaterial &mi = m_Materials[i];
		// the default material the importer adds of its own (AI_DEFAULT_MATERIAL_NAME), which no primitive uses: not a
		// material of the file, not listed
		if (!mi.Used && mi.FileIndex < 0 && (m_Gltf || !mi.HasName || mi.Name == "DefaultMaterial"))
			continue;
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
			node.setReadOnlyReason(QString("Material %1 of the model has no name: the editor binds a material to its NeL data by its name, so "
			                               "that the data can be in the sidecar as in the model file. Name it in the source file.")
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
			node.setReadOnlyReason(QString("Another material of the model, '%1', has the same name: the export gives "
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
			// What the next save of the sidecar replaces of the entry of this material, which it writes again from the
			// record whether the material is edited or not: said here, with each member, the value the file has and the
			// value a save writes, and in the storage note until a save has done it
			SSidecarDifference difference;
			QString uncompared;
			const bool differs = b->second.Ok && sidecarDifferenceOf(mi.Name, b->second.Binding, b->second.Params, sidecarAsRead.entry(mi.Name), difference, uncompared);
			QStringList view, built, unread;
			for (const SSidecarReplaced &r : difference.Replaced)
				(r.Group == SSidecarReplaced::GroupBuilt ? built : (r.Group == SSidecarReplaced::GroupUnread ? unread : view)) << replacedWords(r, false);
			for (size_t p = 0; p < b->second.Problems.size(); ++p)
			{
				// (the built keys that differ are said one by one below)
				if (built.isEmpty() || (sint)p != b->second.BuiltDiffers)
					node.addProblem(b->second.Problems[p]);
			}
			if (differs)
			{
				m_SidecarDifferences.push_back(difference);
				if (!built.isEmpty())
					node.addProblem(SProblem(SeverityWarning, ProblemLoad,
					    QString("The built material of the sidecar entry (its nel_* keys) differs from what its NeL Material record builds (it was "
					            "changed outside the editor): %1. The export builds the material from the keys as they are in the file; the view shows "
					            "what the record builds, and the next save of the sidecar writes the keys from the record, whether this material was "
					            "edited or not.")
					        .arg(built.join("; ")),
					    "Set the values wanted in the material here, then save."));
				if (!view.isEmpty())
					node.addProblem(SProblem(SeverityWarning, ProblemLoad,
					    QString("The sidecar entry of this material holds values of its standard glTF members that differ from what the editor "
					            "writes for the material: %1. The next save of the sidecar replaces them, whether this material was edited or not: "
					            "the editor writes these members from the NeL Material at every save of the sidecar. No NeL tool reads them.")
					        .arg(view.join("; ")),
					    "To have another value written, change the material here; metallicFactor and roughnessFactor are always written as 0 and 1."));
				if (!unread.isEmpty())
					node.addProblem(SProblem(SeverityWarning, ProblemLoad,
					    QString("The sidecar entry of this material holds nel_* keys the export does not read, which the next save of the sidecar "
					            "takes out or writes from the NeL Material record, whether this material was edited or not: %1. The editor owns "
					            "every key of the extras of an entry that starts with nel_.")
					        .arg(unread.join("; ")),
					    "Keep data of another tool under a key that does not start with nel_."));
				if (difference.WithoutBuiltKeys)
					node.addProblem(SProblem(SeverityWarning, ProblemLoad,
					    "The sidecar entry of this material has a NeL Material record and no built keys (nel_flags and the nel_* keys with it), so "
					    "the export passes the entry by and converts the model's material itself. The view shows what the record builds. The next "
					    "save of the sidecar writes the built keys from the record, whether this material was edited or not, and the export then "
					    "builds the material from them.",
					    "Save the model here to have the export use the record now, or take the record out of the sidecar to keep the conversion."));
			}
			else if (!uncompared.isEmpty())
			{
				node.addProblem(SProblem(SeverityWarning, ProblemLoad,
				    QString("The sidecar entry of this material cannot be compared with what a save writes for it: %1. A save of the sidecar, which "
				            "writes this entry again, is refused for the same reason.")
				        .arg(uncompared),
				    "Repair the entry in the sidecar, then open the model again."));
			}
			if (!b->second.Ok)
				node.setReadOnlyReason("The parameters of the material's NeL data do not build (see the problems): repair its entry in the sidecar "
				                       "or in the model file.");
			else if (m_NelSource && mi.FileIndex >= 0 && m_LightmapMaterials.count((uint)mi.FileIndex))
				node.setReadOnlyReason("The lightmapper builds the shape of this material from the lightmap scene stored in the file when it was "
				                       "saved from its .max file (asset.extras.nel_lmscene), which holds the material as it was then: an edit would not "
				                       "reach the lightmapped shape. Edit the material in the .max file and save it as glTF again.");
			boundNames.insert(mi.Name);
		}
		if (mi.HasName && !mi.Used)
			node.addProblem(SProblem(SeverityInfo, ProblemLoad, "No mesh of the model uses this material."));
		if (!mi.Used)
			result.Holders[node.id()] << "the model file (no mesh uses it)";
		// a material of the file that loses its last primitive is still held by the file
		else if (m_Gltf && mi.FileIndex >= 0)
			result.HolderWhenUnused[node.id()] = QString("the model file (material %1, no primitive uses it)").arg(mi.FileIndex);
		result.Nodes.push_back(node);
		result.TopLevel.push_back(node.id());
	}

	// Two materials whose names differ only by letter case are two materials (names bind exactly as written), but
	// a sidecar cannot hold the NeL data of both: the loader refuses such entries as ambiguous
	{
		std::map<std::string, std::string> byLower;
		for (size_t i = 0; i < m_Materials.size(); ++i)
		{
			const CMeshUtilsMaterial &mi = m_Materials[i];
			if (!mi.HasName || mi.Name.empty() || mi.Binding == MeshUtilsMaterialDuplicate)
				continue;
			std::map<std::string, std::string>::const_iterator seen = byLower.find(lowerName(mi.Name));
			if (seen == byLower.end())
				byLower[lowerName(mi.Name)] = mi.Name;
			else if (seen->second != mi.Name)
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The materials '%1' and '%2' have names that differ only by letter case: they are two materials, but a sidecar "
				            "cannot hold the NeL data of both (the export refuses such entries as ambiguous), so a save of both into the sidecar "
				            "is refused. %3")
				        .arg(fromUtf8(seen->second), fromUtf8(mi.Name),
				            m_Gltf ? QString("Keep their NeL data in the model file, or rename one in the source file.")
				                   : QString("Rename one in the source file."))));
		}
	}

	// The entries that match no material of the model are kept as they are
	if (!m_NelSource)
	{
		for (size_t e = 0; e < m_Sidecar.Entries.size(); ++e)
		{
			const SSidecarEntry &entry = m_Sidecar.Entries[e];
			if (!entry.Name.empty() && boundNames.count(entry.Name))
				continue;
			m_KeptEntries.push_back(entry.Json);
			if (entry.Name.empty())
				continue;
			// names bind exactly as written: a material whose name differs only by letter case is said
			std::string variant;
			for (std::set<std::string>::const_iterator b = boundNames.begin(); b != boundNames.end() && variant.empty(); ++b)
				if (lowerName(*b) == lowerName(entry.Name))
					variant = *b;
			if (variant.empty())
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The sidecar entry '%1' matches no material of the model: it is kept as it is.").arg(fromUtf8(entry.Name))));
			else
				result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("The sidecar entry '%1' matches no material of the model, which has '%2': names bind exactly as written, so it is not used; "
				            "it is kept as it is, and a save of '%2' into the sidecar is refused as long as both are there (the export refuses names that "
				            "differ only by letter case). Write the name with the same letter case in both.")
				        .arg(fromUtf8(entry.Name), fromUtf8(variant))));
		}
	}

	// The materials of a glTF that no primitive uses: assimp leaves them out of the import, the file has them.
	// Shown as the file holds them, read-only: without a material of the import the view cannot build a
	// primitive with one
	m_FileOnlyMaterials.clear();
	if (m_Gltf)
	{
		std::set<sint> paired;
		for (size_t i = 0; i < m_Materials.size(); ++i)
			paired.insert(m_Materials[i].FileIndex);
		for (size_t f = 0; f < m_InFile.Entries.size(); ++f)
		{
			if (paired.count((sint)f))
				continue;
			const SSidecarEntry &entry = m_InFile.Entries[f];
			CMaterialNode node;
			node.setId(nodeIdOf((uint)(m_Materials.size() + f)));
			node.setSourceIndex(-1);
			node.setKind(NodeNel);
			CMaterialParams params = newMaterialParams(entry.Name);
			if (entry.HasScript && entry.ScriptReport.Errors.empty())
			{
				params = entry.ScriptParams;
				node.setBinding(BindingScript);
			}
			else if (entry.Built)
			{
				std::vector<std::string> undetermined;
				importFromBuiltMaterial(*entry.Built, entry.Name, params, undetermined);
				node.setBinding(BindingImported);
			}
			else
			{
				node.setBinding(BindingConverted);
			}
			params.Name = entry.Name;
			node.setParams(params);
			node.setName(fromUtf8(entry.Name));
			node.setReadOnlyReason(QString("Material %1 of the file is used by no primitive, so it is not read with the model: it is shown as the "
			                               "file holds it%2. Use it on a primitive in the modelling tool to edit it here.")
			        .arg(f)
			        .arg(entry.HasNelKeys ? QString(" (its NeL data)") : QString(" (it has no NeL data: a new material's values)")));
			result.Nodes.push_back(node);
			result.Holders[node.id()] << QString("the model file (material %1, no primitive uses it)").arg(f);
			m_FileOnlyMaterials[node.id()] = (uint)f;
		}
	}

	const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
	m_ConverterShapeNodes.clear();
	m_ConverterNodes.clear();
	if (m_NelSource)
	{
		// A glTF of the converter: the shapes the export builds, by its own build (the view shows what it writes, not what the
		// import of another tool's model makes of the meshes). What it says of the nodes is said with the messages
		for (size_t i = 0; i < scene.nodes().size(); ++i)
		{
			const CMeshUtilsNode &n = scene.nodes()[i];
			if (n.FileNode < 0)
				continue;
			if ((size_t)n.FileNode >= m_ConverterNodes.size())
				m_ConverterNodes.resize((size_t)n.FileNode + 1);
			SConverterNode &c = m_ConverterNodes[n.FileNode];
			c.Scene = (sint)i;
			c.Name = fromUtf8(n.SceneName.empty() ? n.Name : n.SceneName);
			c.World = n.WorldMatrix;
		}
		std::vector<SNelGltfShape> converter;
		std::vector<std::string> lines;
		QString refused;
		if (!buildConverterShapes(nullptr, converter, lines, refused))
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, QString("The export refuses this glTF, so the view shows none of its shapes: %1").arg(refused)));
		for (const std::string &line : lines)
			result.Messages.push_back(exportLineProblem(line));
		// the default animations the view does not play (readModelFile)
		for (const std::pair<std::string, std::string> &problem : m_ShapeAnimProblems)
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("The default animation of '%1' that '%2' holds (nel_shape_anims) does not load (%3): the view plays none of it.")
			        .arg(fromUtf8(problem.first), fileNameOf(m_Path), fromUtf8(problem.second)),
			    "Save the .max file as glTF again."));
		for (const SNelGltfShape &c : converter)
		{
			SDocShape d;
			takeConverterShape(c, nullptr, d);
			// a shape the file holds as the bytes of its file that does not load (buildNelGltfShapes), which the export writes as they are
			if (!c.Shape)
				result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("The shape of '%1' that '%2' holds as the bytes of its file (nel_shape_blob) does not load (%3): the view shows none of it.")
				        .arg(d.Name, fileNameOf(m_Path), fromUtf8(c.Unread)),
				    "Save the .max file as glTF again."));
			result.Shapes.push_back(d);
			m_ConverterShapeNodes.push_back((sint)c.Node);
		}
		std::vector<std::string> words;
		convertedWords(words, &result.Messages);
		std::vector<int> docShape(converter.size());
		for (size_t i = 0; i < docShape.size(); ++i)
			docShape[i] = (int)i;
		for (size_t i = 0; i < scene.nodes().size(); ++i)
		{
			SSceneNode s;
			describeNode(scene, i, docShape, words, s, &converter);
			if (s.Parent == NoSceneNode)
				result.SceneTopLevel.push_back(s.Id);
			result.SceneNodes.push_back(s);
		}
		loadNodeProps(scene, result);
		// a portal and a cluster are told by the rows of the node, which are read now
		for (size_t s = 0; s < converter.size() && s < result.Shapes.size(); ++s)
		{
			std::map<sint, TSceneNodeId>::const_iterator node = m_NodeOfFileNode.find((sint)converter[s].Node);
			if (converter[s].Switch == NLSCENEPROPS::NodeAccelerator && node != m_NodeOfFileNode.end() && node->second <= result.NodeProps.size())
				result.Shapes[s].Role = roleOfSwitch(converter[s].Switch, &result.NodeProps[node->second - 1]);
		}
		// what a file of an earlier layout does not say of its nodes
		if (m_ConverterLayout < NLGLTF::NodeStateLayout)
			result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
			    QString("This glTF has the layout %1 of the NeL data, which does not say which nodes its .max file hides, nor the files of its particle "
			            "systems: the Scene panel and the view show every node, and the view runs no particle system.")
			        .arg(m_ConverterLayout),
			    "Save the .max file as glTF again."));
		// The particle systems the nodes place, each where the import places its node (the instance group export places its
		// instance where the node is), with what was found of its file, said with the load as of a .max file (the nodes that
		// place one: loadNodeProps)
		for (const std::pair<const TSceneNodeId, SParticleNode> &node : m_ParticleNodes)
		{
			SDocParticleSystem system;
			system.SceneNode = node.first;
			system.Authored = node.second.File;
			system.Found = particleLookup(node.second.File);
			system.Matrix = scene.nodes()[node.first - 1].WorldMatrix;
			result.ParticleSystems.push_back(system);
		}
		m_ParticleMessages = particleMessages();
		result.Messages.insert(result.Messages.end(), m_ParticleMessages.begin(), m_ParticleMessages.end());
		result.Ok = true;
		return true;
	}
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		SDocShape d;
		takeShape(shapes[s], d);
		result.Shapes.push_back(d);
	}
	const std::vector<CMeshUtilsNodeIssue> &issues = scene.nodeIssues();
	for (size_t i = 0; i < issues.size(); ++i)
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, fromUtf8(issues[i].Message)));
	readSceneNodes(scene, result);
	loadNodeProps(scene, result);
	// a portal and a cluster are told by the rows of the node, which are read now
	for (size_t s = 0; s < shapes.size() && s < result.Shapes.size(); ++s)
		if (shapes[s].Node >= 0 && (size_t)shapes[s].Node < result.NodeProps.size())
			acceleratorRoleOf(result.Shapes[s], &result.NodeProps[shapes[s].Node]);
	result.Ok = true;
	return true;
}

void CAssimpBackend::acceleratorRoleOf(SDocShape &d, const CNodePropValues *rows)
{
	if (d.Role == ShapePortal && rows)
		d.Role = acceleratorRole(rows->value(NLSCENEPROPS::AccelType).asInt());
}

void CAssimpBackend::takeShape(const CMeshUtilsShape &ms, SDocShape &d) const
{
	d.Name = fromUtf8(ms.Name);
	d.Shape = ms.Shape;
	d.WorldMatrix = ms.WorldMatrix;
	d.ClassName = "mesh";
	switch (ms.NotExported)
	{
	case CNodeProperties::ExportedNode:
		d.Role = ShapeExported;
		break;
	case CNodeProperties::CollisionMesh:
		d.Role = ShapeCollision;
		break;
	case CNodeProperties::CollisionMeshExterior:
		d.Role = ShapeCollisionExterior;
		break;
	case CNodeProperties::Accelerator:
		// (the import says that the node is a portal or a cluster, not which: acceleratorRoleOf, with its rows)
		d.Role = ShapePortal;
		break;
	default:
		d.Role = ShapeNotExported;
		break;
	}
	d.Materials.clear();
	d.UsedNodes.clear();
	d.SkipReason.clear();
	for (size_t k = 0; k < ms.Slots.size(); ++k)
	{
		const uint index = loadedIndexOf(ms.Slots[k].MaterialIndex);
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
}

TNodeId CAssimpBackend::documentMaterialOfFile(uint fileMaterial) const
{
	for (size_t i = 0; i < m_Materials.size(); ++i)
	{
		if (m_Materials[i].FileIndex != (sint)fileMaterial)
			continue;
		// (the slot of a duplicate name gets the first material of the name, as the import gives it: takeShape)
		if (m_Materials[i].Binding == MeshUtilsMaterialDuplicate && m_Materials[i].DuplicateOf >= 0)
			return nodeIdOf((uint)m_Materials[i].DuplicateOf);
		return nodeIdOf((uint)i);
	}
	// a material of the file no primitive uses (the import leaves it out), which a node without a mesh carries for its shape
	for (const std::pair<const TNodeId, uint> &f : m_FileOnlyMaterials)
		if (f.second == fileMaterial)
			return f.first;
	return NoNode;
}

bool CAssimpBackend::nelGltfMaterial(uint fileMaterial, NL3D::CMaterial &material)
{
	if (!m_Building)
		return false;
	const TNodeId id = documentMaterialOfFile(fileMaterial);
	const CMaterialNode *node = id != NoNode ? m_Building->node(id) : nullptr;
	// (a material nobody edited is the material of the file, as the view shows it: bindMaterial)
	if (!node || node->kind() != NodeNel || !m_Building->isEditedSinceLoad(id))
		return false;
	std::vector<std::string> errors;
	NL3D::CMaterial built;
	if (!buildForShapes(node->params(), built, errors))
		return false;
	material = built;
	return true;
}

bool CAssimpBackend::buildConverterShapes(const CDocument *document, std::vector<SNelGltfShape> &shapes, std::vector<std::string> &lines, QString &error)
{
	shapes.clear();
	lines.clear();
	// a file whose container or buffers the export does not read (load() said why)
	if (!m_NelGltfProblem.empty())
	{
		error = fromUtf8(m_NelGltfProblem);
		return false;
	}
	std::string bytes = m_ModelBytes;
	if (document)
	{
		// the properties the document gives the nodes, as a save writes them into the file
		std::vector<TSceneNodeId> toFile, toSidecar;
		if (!changedNodeProps(*document, false, toFile, toSidecar, error))
			return false;
		if (!toFile.empty())
		{
			NLGLTF::CGltfExtrasPatch patch;
			TMovedKeys moved;
			std::string err;
			if (!patch.init(m_ModelBytes, err))
			{
				error = QString("The properties of the nodes cannot be put into '%1' for the view (%2).").arg(fromUtf8(m_Path), fromUtf8(err));
				return false;
			}
			if (!patchNodeProps(*document, toFile, patch, moved, error))
				return false;
			if (!patch.apply(bytes, err))
			{
				error = QString("The properties of the nodes cannot be put into '%1' for the view (%2).").arg(fromUtf8(m_Path), fromUtf8(err));
				return false;
			}
		}
	}
	SNelGltfBuild build;
	build.Path = m_Path;
	build.Bytes = &bytes;
	// the shapes of the nodes the model's own switches keep out of the export, for a view that shows everything
	build.UnexportedShapes = m_Context.Options.AllGeometryNodes;
	build.Materials = this;
	std::string why;
	try
	{
		if (buildNelGltfShapes(build, shapes, lines, why))
			return true;
	}
	catch (const NLMISC::Exception &e)
	{
		why = e.what();
	}
	error = fromUtf8(why);
	shapes.clear();
	return false;
}

void CAssimpBackend::takeConverterShape(const SNelGltfShape &shape, const CNodePropValues *rows, SDocShape &d) const
{
	// the node of the import of the node of the file
	const SConverterNode *node = shape.Node < m_ConverterNodes.size() && m_ConverterNodes[shape.Node].Scene >= 0 ? &m_ConverterNodes[shape.Node] : nullptr;
	// (named after its node as the scene of the .max file names it, as the shapes of a .max file are)
	d.Name = node ? node->Name : fromUtf8(shape.ShapeName);
	d.Role = roleOfSwitch(shape.Switch, rows);
	d.Shape = shape.Shape;
	d.Skinned = shapeSkinned(shape.Shape);
	// (a skinned shape has its vertices in the space of the skeleton: an identity matrix)
	d.WorldMatrix = d.Skinned || !node ? NLMISC::CMatrix::Identity : node->World;
	d.ClassName = shapeClassWords(shape.Shape);
	d.VertexColors = shapeHasVertexColors(shape.Shape);
	d.SkipReason = shape.Shape ? QString() : fromUtf8(shape.Unread);
	d.Materials.clear();
	d.UsedNodes.clear();
	for (size_t m = 0; m < shape.Materials.size(); ++m)
	{
		const TNodeId id = shape.Materials[m] >= 0 ? documentMaterialOfFile((uint)shape.Materials[m]) : NoNode;
		d.Materials.push_back(id);
		if (id != NoNode)
			d.UsedNodes.push_back(id);
	}
	std::sort(d.UsedNodes.begin(), d.UsedNodes.end());
	d.UsedNodes.erase(std::unique(d.UsedNodes.begin(), d.UsedNodes.end()), d.UsedNodes.end());
	d.LodLevels.clear();
	NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape.Shape);
	for (size_t l = 0; multi && l < shape.Levels.size() && l < multi->getNumSlotMesh(); ++l)
	{
		SDocLodLevel level;
		const uint of = shape.Levels[l];
		level.Node = of < m_ConverterNodes.size() && m_ConverterNodes[of].Scene >= 0 ? (quint32)m_ConverterNodes[of].Scene + 1 : 0u;
		level.DistMax = multi->getSlotDistMax((uint)l);
		multi->getSlotMesh((uint)l, level.Coarse);
		d.LodLevels.push_back(level);
	}
	// the default animation the shape process writes of the node, which the file holds (buildAnimation)
	d.HasAnimation = d.Shape && shape.Switch == NLSCENEPROPS::NodeGivesShape && m_ShapeAnims.count(toUtf8(d.Name)) != 0;
}

void CAssimpBackend::convertedWords(std::vector<std::string> &converted, std::vector<SProblem> *messages) const
{
	// a glTF of the .max converter: what the extras of its nodes say of the shape process
	converted.clear();
	if (m_NelSource)
	{
		std::string json, err;
		NLGLTF::CJsonValue root;
		if (!NLGLTF::gltfJsonText(m_ModelBytes, json, err) || !root.parse(json, &err))
		{
			if (messages)
				messages->push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("The nodes of the file cannot be read for what the .max file they were saved from says of them (%1): the scene tree does not show it.")
				        .arg(fromUtf8(err))));
		}
		else
		{
			const NLGLTF::CJsonValue *fileNodes = root.get("nodes");
			for (size_t i = 0; fileNodes && fileNodes->isArray() && i < fileNodes->size(); ++i)
			{
				const NLGLTF::CJsonValue *extras = fileNodes->at(i)->get("extras");
				std::string what;
				if (extras && extras->isObject())
				{
					if (extras->getBool("nel_shape", false))
						what = "a shape '" + extras->getString("nel_shape_name", std::string()) + "' of the .max file";
					else if (!extras->getString("nel_skip_class", std::string()).empty())
						what = "no shape in the .max file (" + extras->getString("nel_skip_class", std::string()) + ")";
				}
				converted.push_back(what);
			}
		}
	}
}

void CAssimpBackend::readSceneNodes(const CMeshUtilsScene &scene, SLoadResult &result) const
{
	std::vector<std::string> converted;
	convertedWords(converted, &result.Messages);
	// (the shapes of the document are those of the import, in its order)
	std::vector<int> docShape(scene.shapes().size());
	for (size_t i = 0; i < docShape.size(); ++i)
		docShape[i] = (int)i;
	for (size_t i = 0; i < scene.nodes().size(); ++i)
	{
		SSceneNode s;
		describeNode(scene, i, docShape, converted, s);
		if (s.Parent == NoSceneNode)
			result.SceneTopLevel.push_back(s.Id);
		result.SceneNodes.push_back(s);
	}
}

void CAssimpBackend::describeNode(const CMeshUtilsScene &scene, size_t i, const std::vector<int> &docShape, const std::vector<std::string> &converted,
    SSceneNode &s, const std::vector<SNelGltfShape> *converter) const
{
	const std::vector<CMeshUtilsNode> &nodes = scene.nodes();
	const std::vector<CMeshUtilsShape> &shapes = scene.shapes();
	{
		const CMeshUtilsNode &n = nodes[i];
		s = SSceneNode();
		s.Id = (TSceneNodeId)i + 1;
		s.Parent = n.Parent >= 0 ? (TSceneNodeId)n.Parent + 1 : NoSceneNode;
		for (size_t c = 0; c < n.Children.size(); ++c)
			s.Children.push_back((TSceneNodeId)n.Children[c] + 1);
		// (a node a converter wrote under another name, as a node before it has its name, is shown by the name it
		// has in the scene, as the .max file shows it)
		s.Name = fromUtf8(n.SceneName.empty() ? n.Name : n.SceneName);
		if (!n.ObjectKind.empty())
		{
			// a file a converter made from a scene says what the object of each node was
			s.Kind = n.XRef ? SceneNodeXRef : kindOfObjectWord(n.ObjectKind);
			s.ClassName = fromUtf8(n.ObjectClassName.empty() ? n.ObjectKind : n.ObjectClassName);
		}
		else if (!n.Meshes.empty())
		{
			s.Kind = SceneNodeMesh;
			s.ClassName = "mesh";
		}
		else if (n.Light)
		{
			s.Kind = SceneNodeLight;
			s.ClassName = "light";
		}
		else if (n.Camera)
		{
			s.Kind = SceneNodeCamera;
			s.ClassName = "camera";
		}
		else if (n.Bone)
		{
			s.Kind = SceneNodeBone;
			s.ClassName = "bone";
		}
		else
		{
			s.Kind = SceneNodePlain;
			s.ClassName = "node";
		}
		// a light of the import (the File set of the lighting lists it)
		s.FileLight = n.Light;
		// (a file of a converter says whether its source hides the node)
		s.Hidden = n.Hidden;
		for (size_t k = 0; k < n.Meshes.size(); ++k)
		{
			SScenePrimitive p;
			p.SceneMesh = (sint)n.Meshes[k];
			p.FileMesh = n.FileMesh;
			p.FilePrimitive = n.FileMesh >= 0 ? (sint)k : -1;
			p.Material = nodeIdOf(n.MeshMaterials[k]);
			s.Primitives.push_back(p);
		}
		QStringList what;
		bool built = false;
		// a level of the multi-LOD shape of another node (a glTF of the converter)
		bool level = false;
		for (size_t sh = 0; !converter && sh < shapes.size(); ++sh)
		{
			// the shape built from this node (a later node of the same name builds none); a node the model's own
			// switches keep out of the export has one for the view that shows everything only
			if (shapes[sh].Node == (sint)i && !n.Meshes.empty())
			{
				built = true;
				if (sh < docShape.size() && docShape[sh] >= 0)
					s.Shapes.push_back(docShape[sh]);
				if (!shapes[sh].NotExported)
				{
					s.Export |= ExportShape;
					what << "a shape";
				}
			}
		}
		// A glTF of the converter: the shapes of the export's own build. The node builds its shape, or is a level of the multi-LOD
		// shape of the node whose LOD list names it, as the .max backend says it of the node of the .max file
		for (size_t sh = 0; converter && n.FileNode >= 0 && sh < converter->size(); ++sh)
		{
			const SNelGltfShape &c = (*converter)[sh];
			const int doc = sh < docShape.size() ? docShape[sh] : -1;
			if (c.Node == (uint)n.FileNode)
			{
				built = true;
				if (doc >= 0)
					s.Shapes.push_back(doc);
				if (c.Switch == NLSCENEPROPS::NodeGivesShape)
				{
					s.Export |= ExportShape;
					what << "a shape";
				}
				// the first level of a multi-LOD shape of two levels or more has its numbered mark
				if (c.Levels.size() >= 2 && c.Levels[0] == c.Node)
					s.Helpers |= SceneHelperLodLevel;
			}
		}
		for (size_t sh = 0; converter && n.FileNode >= 0 && sh < converter->size(); ++sh)
		{
			const SNelGltfShape &c = (*converter)[sh];
			const int doc = sh < docShape.size() ? docShape[sh] : -1;
			for (size_t l = 0; l < c.Levels.size(); ++l)
			{
				if (c.Levels[l] != (uint)n.FileNode || c.Levels[l] == c.Node)
					continue;
				// (the node with the list, and the place of this node in it: the build takes the levels in the order of the list)
				const CMeshUtilsNode *lister = nullptr;
				size_t listerIndex = 0;
				for (size_t k = 0; k < nodes.size() && !lister; ++k)
					if (nodes[k].FileNode == (sint)c.Node)
					{
						lister = &nodes[k];
						listerIndex = k;
					}
				if (!level && lister)
				{
					level = true;
					s.Export |= ExportLod;
					s.LodOf = (TSceneNodeId)listerIndex + 1;
					s.Lod = c.LevelLods.size() > l ? c.LevelLods[l] : (uint)l;
					QString lodWords = QString("LOD %1 of '%2'").arg(s.Lod).arg(fromUtf8(lister->SceneName.empty() ? lister->Name : lister->SceneName));
					// its slot has the materials of its own primitives; the same as the node with the list, or others
					std::set<uint> own(n.MeshMaterials.begin(), n.MeshMaterials.end()), of(lister->MeshMaterials.begin(), lister->MeshMaterials.end());
					lodWords += std::includes(of.begin(), of.end(), own.begin(), own.end()) ? QString(", with the same material") : QString(", with its own materials");
					bool coarse = false;
					if (NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)c.Shape))
						if (l < multi->getNumSlotMesh())
							multi->getSlotMesh((uint)l, coarse);
					if (coarse)
						lodWords += QString(", a coarse mesh level");
					// (the multi-LOD shapes of the nodes whose lists name it)
					uint listers = 0;
					for (const SNelGltfShape &other : *converter)
						for (size_t k = 0; k < other.Levels.size(); ++k)
							listers += other.Levels[k] == (uint)n.FileNode && other.Node != (uint)n.FileNode ? 1 : 0;
					if (listers > 1)
						lodWords += QString(" (%1 nodes list it)").arg(listers);
					what << lodWords;
				}
				if (doc >= 0 && std::find(s.Shapes.begin(), s.Shapes.end(), doc) == s.Shapes.end())
					s.Shapes.push_back(doc);
				if (c.Levels.size() >= 2)
					s.Helpers |= SceneHelperLodLevel;
			}
		}
		// what keeps a node with meshes out of the export, as the node's NeL properties say it (the same words
		// whether its shape for the view was built or not)
		switch (n.NotExported)
		{
		case CNodeProperties::FlaggedOff:
			s.Export |= ExportFlaggedOff;
			what << "flagged not to export";
			break;
		case CNodeProperties::CollisionMesh:
		case CNodeProperties::CollisionMeshExterior:
			s.Export |= ExportCollision;
			what << "a collision mesh";
			break;
		case CNodeProperties::Accelerator:
			s.Export |= ExportAccelerator;
			what << "a portal or a cluster";
			break;
		default:
			break;
		}
		if (!n.Meshes.empty() && !built && !level && !n.NotExported)
		{
			s.Export |= ExportNoShape;
			// why, as the import says it of the node of this name (an unusable or repeated name, meshes a NeL mesh
			// cannot hold)
			const std::vector<CMeshUtilsNodeIssue> &issues = scene.nodeIssues();
			for (size_t k = 0; k < issues.size() && s.Problem.isEmpty(); ++k)
				if (issues[k].Name == n.Name)
					s.Problem = fromUtf8(issues[k].Message);
			what << (s.Problem.isEmpty() ? QString("no shape (the load messages say why)") : QString("no shape"));
		}
		if (n.Bone)
		{
			s.Export |= ExportSkeleton;
			what << "a bone of the skeleton";
		}
		// what the .max file gave the node, where the export's own build gives it nothing of a shape to say it
		if (n.FileNode >= 0 && (size_t)n.FileNode < converted.size() && !converted[n.FileNode].empty() && !(converter && (built || level)))
			what << QString::fromUtf8(converted[n.FileNode].c_str());
		s.ExportText = what.isEmpty() ? QString("not exported") : what.join(", ");
		s.TakesMaterial = !n.Meshes.empty();
		s.ShapeProcess = !n.Meshes.empty();
		if (!s.TakesMaterial)
			s.MaterialUnavailable = QString("'%1' has no mesh: it has no primitive to take a material.").arg(s.Name);
		// the rows of the property table the export reads on it. (In a model that is no file of a converter the
		// skeleton is the node flagged as its root and every node under it: any node without an object may be made
		// that root, so it has the rows of a bone.)
		s.PropKinds = nodePropKinds(s.Kind, s.Export);
		if (!m_NelSource && s.Kind == SceneNodePlain)
			s.PropKinds |= NLSCENEPROPS::KindBone;
	}
}

bool CAssimpBackend::canAssignMaterial(const CDocument &document, TSceneNodeId node, sint primitive, TNodeId material, QString *reason) const
{
	QString why;
	const SSceneNode *s = document.sceneNode(node);
	if (!m_Gltf)
		why = QString("The materials of the primitives of a model of this format are a part of the model file, which the editor writes only for glTF "
		              "models: assign the material in the modelling tool and export again.");
	else if (m_NelSource)
		why = "This glTF was saved from a .max file, its meshes built with their materials (the vertex colors, the UV channels of the "
		      "texture stages, the vertex format, the lightmaps): another material needs a new glTF. "
		      "Assign it in the .max file and save it as glTF again.";
	else if (!m_FileUnwritable.empty())
		why = QString("The editor cannot write into the file (%1).").arg(fromUtf8(m_FileUnwritable));
	else if (!QFileInfo(fromUtf8(m_Path)).isWritable())
		why = QString("'%1' is read-only, and a material assignment is always written into the model file (the material of a primitive is a part "
		              "of the glTF, wherever its NeL data is kept): make it writable (or check it out) first.")
		          .arg(fileNameOf(m_Path));
	else if (!s || primitive < 0 || primitive >= (sint)s->Primitives.size())
		why = "The node has no such primitive.";
	else if (s->Primitives[primitive].FileMesh < 0)
		why = "The editor cannot find this primitive in the file: its material cannot be written there.";
	else if (!m_MeshesProblem.empty())
		why = QString("The editor cannot write the meshes of the file (%1).").arg(fromUtf8(m_MeshesProblem));
	else if (m_PrimitiveProblems.count(std::make_pair((uint)s->Primitives[primitive].FileMesh, (uint)s->Primitives[primitive].FilePrimitive)))
		why = QString("The editor cannot write the material of primitive %1 of mesh %2 of the file (%3).")
		          .arg(s->Primitives[primitive].FilePrimitive)
		          .arg(s->Primitives[primitive].FileMesh)
		          .arg(fromUtf8(m_PrimitiveProblems.find(std::make_pair((uint)s->Primitives[primitive].FileMesh, (uint)s->Primitives[primitive].FilePrimitive))->second));
	else if (material == NoNode)
		why = "The material of a glTF primitive cannot be taken away here: read without one, the primitive gets a default material that the "
		      "editor does not hold. Give it another material instead.";
	else if (m_FileOnlyMaterials.count(material))
		why = "No primitive uses this material, so it is not read with the model and the view cannot draw a primitive with it. Use it on a "
		      "primitive in the modelling tool first.";
	else if (indexOf(material) >= m_Materials.size() || m_Materials[indexOf(material)].FileIndex < 0)
		why = "This material is a default made when the model was read (the file has no such material).";
	else if (m_PrimitivesSaved && !m_DiskMaterials.count(m_Materials[indexOf(material)].FileIndex))
		why = "The file was saved without a primitive that uses this material, and only the materials that primitives use are read with the "
		      "model: the view cannot draw a primitive with it. Use it on a primitive in the modelling tool first.";
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

namespace {

/// The meshes of a written glTF (after) against the file before (before): the primitives of changes read back
/// with their new material, every other byte of the meshes as it was (the other members of each mesh, every
/// other primitive, the other members of a changed primitive). Empty when they are, else what differs.
QString primitivesMismatch(const NLGLTF::CGltfExtrasPatch &before, const NLGLTF::CGltfExtrasPatch &after, const std::map<std::pair<uint, uint>, sint> &changes)
{
	if (before.numMeshes() != after.numMeshes())
		return "the written file has another number of meshes";
	const std::string &a = before.json(), &b = after.json();
	for (uint m = 0; m < before.numMeshes(); ++m)
	{
		const NLGLTF::SJsonObjectSpan &ma = before.mesh(m), &mb = after.mesh(m);
		if (ma.Members.size() != mb.Members.size() || before.numPrimitives(m) != after.numPrimitives(m))
			return QString("mesh %1 of the written file has another layout").arg(m);
		for (size_t k = 0; k < ma.Members.size(); ++k)
		{
			if (ma.Members[k].Key == "primitives")
				continue;
			const NLGLTF::SJsonMemberSpan &x = ma.Members[k], &y = mb.Members[k];
			if (a.compare(x.KeyBegin, x.ValueEnd - x.KeyBegin, b, y.KeyBegin, y.ValueEnd - y.KeyBegin) != 0)
				return QString("the member '%1' of mesh %2 changed").arg(QString::fromUtf8(x.Key.c_str()), QString::number(m));
		}
		for (uint p = 0; p < before.numPrimitives(m); ++p)
		{
			const NLGLTF::SGltfPrimitiveSpan &pa = before.primitive(m, p), &pb = after.primitive(m, p);
			std::map<std::pair<uint, uint>, sint>::const_iterator change = changes.find(std::make_pair(m, p));
			if (change == changes.end())
			{
				if (pa.IsObject != pb.IsObject || a.compare(pa.Object.Begin, pa.Object.End - pa.Object.Begin, b, pb.Object.Begin, pb.Object.End - pb.Object.Begin) != 0)
					return QString("primitive %1 of mesh %2 changed although it takes no other material").arg(p).arg(m);
				continue;
			}
			sint material;
			std::string err;
			if (!after.primitiveMaterial(m, p, material, err) || material != change->second)
				return QString("primitive %1 of mesh %2 does not read back with material %3").arg(p).arg(m).arg(change->second);
			// its other members as they were
			for (size_t k = 0; k < pa.Object.Members.size(); ++k)
			{
				const NLGLTF::SJsonMemberSpan &x = pa.Object.Members[k];
				if (x.Key == "material")
					continue;
				const sint at = pb.Object.find(x.Key);
				const NLGLTF::SJsonMemberSpan *y = at >= 0 ? &pb.Object.Members[at] : nullptr;
				if (!y || a.compare(x.KeyBegin, x.ValueEnd - x.KeyBegin, b, y->KeyBegin, y->ValueEnd - y->KeyBegin) != 0)
					return QString("the member '%1' of primitive %2 of mesh %3 changed").arg(QString::fromUtf8(x.Key.c_str()), QString::number(p), QString::number(m));
			}
			const size_t members = pa.Object.Members.size() + (pa.Material < 0 && change->second >= 0 ? 1 : 0) - (pa.Material >= 0 && change->second < 0 ? 1 : 0);
			if (pb.Object.Members.size() != members)
				return QString("primitive %1 of mesh %2 has other members than the one written").arg(p).arg(m);
		}
	}
	return QString();
}

} // namespace

bool CAssimpBackend::primitiveChanges(const CDocument &document, const NLGLTF::CGltfExtrasPatch &patch, std::map<std::pair<uint, uint>, sint> &changes,
    QString &error) const
{
	changes.clear();
	const std::vector<TSceneNodeId> ids = document.sceneNodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const SSceneNode *s = document.sceneNode(ids[i]);
		for (size_t k = 0; k < s->Primitives.size(); ++k)
		{
			const SScenePrimitive &p = s->Primitives[k];
			if (p.FileMesh < 0 || p.FilePrimitive < 0)
				continue;
			// the material of the file (-1: the importer's own, which a primitive without a material gets)
			const uint index = indexOf(p.Material);
			const sint fileMaterial = p.Material != NoNode && index < m_Materials.size() ? m_Materials[index].FileIndex : -1;
			sint stored;
			std::string err;
			if (!patch.primitiveMaterial((uint)p.FileMesh, (uint)p.FilePrimitive, stored, err))
			{
				// a primitive the document does not change is left as it is
				const SSceneNode *loaded = document.loadedSceneNode(ids[i]);
				if (loaded && k < loaded->Primitives.size() && loaded->Primitives[k].Material == p.Material)
					continue;
				error = fromUtf8(err);
				return false;
			}
			if (fileMaterial == stored)
				continue;
			const std::pair<uint, uint> key((uint)p.FileMesh, (uint)p.FilePrimitive);
			std::map<std::pair<uint, uint>, sint>::const_iterator known = changes.find(key);
			if (known != changes.end() && known->second != fileMaterial)
			{
				error = QString("primitive %1 of mesh %2 of the file would take two materials").arg(key.second).arg(key.first);
				return false;
			}
			changes[key] = fileMaterial;
		}
	}
	return true;
}

void CAssimpBackend::meshCarries(bool &crop, bool &placement) const
{
	// the meshes of a glTF of the .max converter are the ones the converter built from the parameters: cropped, and
	// placed from the layout 4 of its NeL data (NLGLTF::NelDataLayout); a model of another tool has its own coordinates
	crop = m_NelSource;
	placement = m_NelSource && m_ConverterLayout >= 4;
}

uint32 CAssimpBackend::refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
{
	(void)document;
	if (!(generic & RebuildShape))
		return generic;
	// The assimp mesh build reads no mesh-side parameter (UV routing, crop, vertex colors) and builds
	// no water shape: only whether the material is lit is taken into the shape (CMeshBase lightable)
	for (size_t i = 0; i < change.Keys.size(); ++i)
	{
		const CParamKey &key = change.Keys[i];
		if (!key.isTexField() && (key.Param == P_bUnlighted || key.Param == P_iShaderType))
			return generic;
	}
	return generic & ~(uint32)RebuildShape;
}

// ---------------------------------------------------------------------------------------------
// What is part of the mesh. The .max shape build takes it from the parameters (NLMTL::buildMaterial's
// SMaterialInfo: the UV channel of each stage and its crop, the placement baked into the UVs without an
// exported texture matrix, the vertex colour and vertex alpha use, the lightmap channel); mesh_utils
// builds the meshes of a model file from the file (every UV set to the stage of its number, the
// colours as they are), and a glTF of the .max converter carries the meshes the converter built.

namespace {

bool isPlacementField(TTexField field)
{
	return field == TexFieldUOffset || field == TexFieldVOffset || field == TexFieldUTiling || field == TexFieldVTiling || field == TexFieldUAngle
	    || field == TexFieldVAngle || field == TexFieldWAngle;
}

bool isCropField(TTexField field)
{
	return field == TexFieldCropApply || field == TexFieldCropU || field == TexFieldCropV || field == TexFieldCropW || field == TexFieldCropH;
}

bool defaultPlacement(const CTextureSlot &slot)
{
	const CTextureSlot defaults;
	return slot.UOffset == defaults.UOffset && slot.VOffset == defaults.VOffset && slot.UTiling == defaults.UTiling && slot.VTiling == defaults.VTiling
	    && slot.UAngle == defaults.UAngle && slot.VAngle == defaults.VAngle && slot.WAngle == defaults.WAngle;
}

} // namespace

QString CAssimpBackend::meshRemedy() const
{
	return m_NelSource ? QString("This is part of the mesh stored in this glTF when it was saved from its .max file: change it in the .max file and save it as glTF again.")
	                   : QString("This is part of the mesh, which the export builds from the model file and not from its NeL data: change it in "
	                             "the modelling tool and export again.");
}

QString CAssimpBackend::meshSideReason(const CMaterialParams &params, const CParamKey &key) const
{
	QString what;
	// what the UVs of the meshes carry (meshCarries): in a glTF of the .max converter the crop, and the placement from the
	// layout 4 of its NeL data on; a model of another tool has the UVs of its file, which the build takes as they are
	bool crop = false, placement = false;
	meshCarries(crop, placement);
	if (key.isStandardField())
	{
		// (no part of a mesh)
	}
	else if (key.isTexField())
	{
		const int slot = paramInfo(key.Param).Slot + 1;
		if (key.Field == TexFieldMapChannel)
			what = QString("The map channel of texture slot %1 chooses the UVs of the mesh the stage reads").arg(slot);
		else if (isCropField(key.Field) && crop)
			what = QString("The crop of texture slot %1 is baked into the UVs of the mesh").arg(slot);
		else if (isCropField(key.Field))
			what = QString("The crop of texture slot %1 is applied to no UVs: the mesh has the UVs of the model file, and the export applies no crop to "
			               "them")
			           .arg(slot);
		else if (isPlacementField(key.Field) && !params.bExportTextureMatrix && placement)
			what = QString("Without an exported texture matrix (Export texture matrix), the offset, tiling and angles of texture slot %1 are baked into "
			               "the UVs of the mesh")
			           .arg(slot);
		else if (isPlacementField(key.Field) && !params.bExportTextureMatrix && m_NelSource)
			what = QString("This glTF has the layout %1 of the NeL data, whose UVs carry the crop of a map alone: without an exported texture matrix "
			               "(Export texture matrix), the offset, tiling and angles of texture slot %2 are applied nowhere")
			           .arg(m_ConverterLayout)
			           .arg(slot);
		else if (isPlacementField(key.Field) && !params.bExportTextureMatrix)
			what = QString("Without an exported texture matrix (Export texture matrix), the offset, tiling and angles of texture slot %1 are applied to "
			               "no UVs: the mesh has the UVs of the model file, which the export takes as they are")
			           .arg(slot);
	}
	else
	{
		switch (key.Param)
		{
		case P_bColorVertex:
			what = "Whether the material uses the vertex colors is decided when the mesh is built";
			break;
		case P_bAlphaVertex:
		case P_iAlphaVertexChannel:
			what = "The vertex alpha and the channel it comes from are baked into the vertices of the mesh";
			break;
		case P_iLightMapChannel:
			what = "The lightmap channel chooses the UVs of the mesh the lightmap reads";
			break;
		case P_bExportTextureMatrix:
			if (placement)
				what = "Whether the texture matrix is exported decided whether the placements were baked into the UVs of the mesh when the glTF was saved from its .max file";
			else if (m_NelSource)
				what = QString("Whether the texture matrix is exported decided whether the placements went into it when the glTF was saved from its .max file: "
				               "this glTF has the layout %1 of the NeL data, whose UVs carry no placement")
				           .arg(m_ConverterLayout);
			break;
		default:
			break;
		}
	}
	return what.isEmpty() ? QString() : what + ". " + meshRemedy();
}

bool CAssimpBackend::canEditParam(const CDocument &document, TNodeId id, const CParamKey &key, QString *reason) const
{
	const CMaterialNode *node = document.node(id);
	if (!node)
		return true;
	if (key.isStandardField())
	{
		// (the maps of a Standard material of a .max file: a model has no such slot)
		if (reason)
			*reason = QString("%1 is a setting of a Standard material of a .max file, which a model file does not have.")
			              .arg(fromUtf8(paramLabel(key)));
		return false;
	}
	const QString why = meshSideReason(node->params(), key);
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

std::string CAssimpBackend::placementAnimationNote(const CDocument &document, TNodeId material, const CMaterialParams &params, bool turn) const
{
	(void)document;
	(void)material;
	bool crop = false, placement = false;
	meshCarries(crop, placement);
	const bool matrix = params.Kind == MaterialNel && params.bExportTextureMatrix;
	const std::string noMatrix = params.Kind != MaterialNel ? "A Standard material has no texture matrix" : "The material does not export its texture matrix";
	if (m_NelSource)
	{
		// a glTF saved from a .max file: the UVs of its meshes and the default animations of its shapes (nel_shape_anims) as
		// the shape process of the .max file built them at the conversion, which an edit of the keys does not build again
		// (canEditTrack)
		const std::string nowhere = NLMISC::toString("this glTF has the layout %d of the NeL data, whose UVs carry the crop of a map alone", m_ConverterLayout);
		const std::string again = " and save that as glTF again.";
		if (turn)
			return "No export animates a turn about U or V: the value at frame 0 "
			    + std::string(matrix ? "goes into the texture matrix of the material"
			                         : (placement ? "went into the texture coordinates of the mesh when this glTF was saved from its .max file"
			                                      : "is applied nowhere: " + nowhere))
			    + ", and the texture does not turn.";
		if (!matrix)
			return noMatrix
			    + (placement ? ", so the shape process put the value at frame 0 into the texture coordinates of the mesh when this glTF was saved from its "
			                   ".max file, and the texture does not move."
			                 : ", and " + nowhere + ": the value is applied nowhere, and the texture does not move.")
			    + (params.Kind != MaterialNel ? " To export the animation, make it a NeL Material with Export texture matrix in the .max file, turn on "
			                                    "Export animated materials on the nodes that show it,"
			                                  : " To export the animation, turn on Export texture matrix in the .max file, and Export animated materials on "
			                                    "the nodes that show the material,")
			    + again;
		return "The texture matrix of the material starts at the value at frame 0. The animation that moves it is the default animation this glTF holds of "
		       "a node with Export animated materials and Allow automatic animation, as the shape process wrote it when the glTF was saved from its .max "
		       "file: the keys shown here do not build it again. To change the animation, change the keys in the .max file"
		    + again;
	}
	// another model: the mesh has the UVs of the model file, which the export takes as they are, and the export builds shapes and
	// a skeleton, with no animated material (it does not read Export animated materials)
	const std::string notWritten = "The export of a model file writes no animation of its materials (it builds shapes and a skeleton), so the texture "
	                               "does not move in the game; a texture that moves is exported from a .max file or a glTF saved from one.";
	if (turn)
		return "No export animates a turn about U or V: the value at frame 0 "
		    + std::string(matrix ? "goes into the texture matrix of the material"
		                         : "is applied to no texture coordinates (the mesh has the UVs of the model file, which the export takes as they are)")
		    + ", and the texture does not turn.";
	if (!matrix)
		return noMatrix
		    + ", and the export of a model file applies the offset, tiling and angles of a map to no texture coordinates (the mesh has the UVs of the "
		      "model file, which it takes as they are): the value at frame 0 is applied nowhere. With Export texture matrix it goes into the texture "
		      "matrix of the material. "
		    + notWritten;
	return "The texture matrix of the material takes the value at frame 0. " + notWritten;
}

bool CAssimpBackend::canEditTrack(const CDocument &document, TNodeId id, uint slot, TTexMatCoord coord, QString *reason) const
{
	(void)document;
	(void)id;
	(void)slot;
	(void)coord;
	if (!m_NelSource)
		return true;
	if (reason)
		*reason = "This glTF, saved from a .max file, carries the animation the game plays as it was built (nel_anim): an edit of the keys does not "
		          "build it again. Edit the animation in the .max file and save it as glTF again.";
	return false;
}

bool CAssimpBackend::canWriteParams(const CDocument &document, TNodeId id, const CMaterialParams &after, QString *reason) const
{
	const CMaterialNode *node = document.node(id);
	if (!node)
		return true;
	const CMaterialParams &before = node->params();
	const SParamsDiff diff = diffParams(before, after);
	QString why;
	for (size_t i = 0; i < diff.Edits.size() && why.isEmpty(); ++i)
	{
		const CParamKey &key = diff.Edits[i].Key;
		if (key.isTexField())
		{
			// a texmap given to an empty slot or taken from one brings or takes its fields
			const uint slot = (uint)paramInfo(key.Param).Slot;
			if (before.Slots[slot].Kind == TexMapNone || after.Slots[slot].Kind == TexMapNone)
				continue;
		}
		why = meshSideReason(before, key);
		if (why.isEmpty())
			why = meshSideReason(after, key);
	}
	if (why.isEmpty() && !m_NelSource && before.bExportTextureMatrix && !after.bExportTextureMatrix)
	{
		for (uint s = 0; s < NumTextureSlots && why.isEmpty(); ++s)
		{
			const CTextureSlot &slot = after.Slots[s];
			if (slot.Kind != TexMapNone && !defaultPlacement(slot))
				why = QString("Without the texture matrix the offset, tiling and angles of texture slot %1 would have to be baked into the UVs of the mesh, "
				              "which the export builds from the model file: set them back to their defaults first, or keep the texture matrix.")
				          .arg(s + 1);
		}
	}
	if (why.isEmpty() && !diff.Tracks.empty())
		canEditTrack(document, id, diff.Tracks[0].Track.Slot, diff.Tracks[0].Track.Coord, &why);
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CAssimpBackend::rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error)
{
	const std::vector<TNodeId> &nodes = request.Materials;
	updates.clear();
	if (SFileStamp::of(fromUtf8(m_Path)) != m_ModelStamp)
	{
		error = QString("'%1' changed on disk since it was opened: revert to open it again.").arg(fromUtf8(m_Path));
		return false;
	}
	std::set<TNodeId> wanted(nodes.begin(), nodes.end());
	// the shapes of the nodes whose primitives take other materials
	std::set<int> assigned;
	for (size_t i = 0; i < request.SceneNodes.size(); ++i)
		if (const SSceneNode *s = document.sceneNode(request.SceneNodes[i]))
			assigned.insert(s->Shapes.begin(), s->Shapes.end());
	const std::vector<SDocShape> &current = document.shapes();
	std::vector<int> indices;
	for (size_t i = 0; i < current.size(); ++i)
	{
		bool use = assigned.count((int)i) != 0;
		for (size_t k = 0; k < current[i].UsedNodes.size() && !use; ++k)
			use = wanted.count(current[i].UsedNodes[k]) != 0;
		if (use)
			indices.push_back((int)i);
	}
	if (indices.empty())
		return true;

	if (m_NelSource)
	{
		// A glTF of the converter: the export's own build, with the materials the document edited
		std::vector<SNelGltfShape> converter;
		std::vector<std::string> lines;
		m_Building = &document;
		const bool built = buildConverterShapes(&document, converter, lines, error);
		m_Building = nullptr;
		if (!built)
			return false;
		for (int index : indices)
		{
			SDocShape d = current[index];
			d.Shape = nullptr;
			d.SkipReason = "no-shape";
			d.HasAnimation = false;
			const sint fileNode = (size_t)index < m_ConverterShapeNodes.size() ? m_ConverterShapeNodes[index] : -1;
			for (const SNelGltfShape &c : converter)
			{
				if ((sint)c.Node != fileNode)
					continue;
				std::map<sint, TSceneNodeId>::const_iterator node = m_NodeOfFileNode.find(fileNode);
				takeConverterShape(c, node != m_NodeOfFileNode.end() ? document.nodeProps(node->second) : nullptr, d);
				break;
			}
			updates.push_back(TShapeUpdate(index, d));
		}
		return true;
	}

	// the import, built with the materials the document gives its meshes
	CMeshUtilsScene scene;
	m_Building = &document;
	const bool ok = importModel(scene, error) && mapImport(document, scene, error) && buildModel(scene, error);
	m_Building = nullptr;
	if (!ok)
	{
		m_ImportToLoaded.clear();
		return false;
	}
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
				// the materials of its slots too: an assignment changes them
				takeShape(shapes[s], d);
				acceleratorRoleOf(d, shapes[s].Node >= 0 ? document.nodeProps((TSceneNodeId)shapes[s].Node + 1) : nullptr);
				break;
			}
		}
		updates.push_back(TShapeUpdate(indices[i], d));
	}
	m_ImportToLoaded.clear();
	return true;
}

uint CAssimpBackend::loadedIndexOf(uint importIndex) const
{
	if (m_ImportToLoaded.empty())
		return importIndex;
	return importIndex < m_ImportToLoaded.size() && m_ImportToLoaded[importIndex] >= 0 ? (uint)m_ImportToLoaded[importIndex] : (uint)m_Materials.size();
}

bool CAssimpBackend::mapImport(const CDocument &document, CMeshUtilsScene &scene, QString &error)
{
	m_ImportToLoaded.clear();
	const uint imported = scene.numImportedMaterials();
	if (m_PrimitivesSaved)
	{
		// the materials of this import by their place in the file (the importer's default by having none)
		const std::vector<sint> &files = scene.fileMaterialIndices();
		if (files.size() != imported)
		{
			error = QString("The import of '%1' as saved no longer pairs its materials with the file (%2): revert to open it again.")
			            .arg(fromUtf8(m_Path), scene.modelFileUnpaired().empty() ? QString("no reason given") : fromUtf8(scene.modelFileUnpaired()));
			return false;
		}
		m_ImportToLoaded.assign(imported, -1);
		for (uint j = 0; j < imported; ++j)
		{
			for (size_t i = 0; i < m_Materials.size() && m_ImportToLoaded[j] < 0; ++i)
				if (m_Materials[i].FileIndex == files[j])
					m_ImportToLoaded[j] = (sint)i;
			if (m_ImportToLoaded[j] < 0)
			{
				error = files[j] >= 0 ? QString("'%1' as saved uses material %2 of the file, which was not read with the model when it was opened: "
				                                "revert to open it again.")
				                            .arg(fromUtf8(m_Path), QString::number(files[j]))
				                      : QString("'%1' as saved gives a primitive a default material, which was not read with the model when it was "
				                                "opened: revert to open it again.")
				                            .arg(fromUtf8(m_Path));
				return false;
			}
		}
	}
	// every primitive of the document takes its material (the one the file gives it, or the assigned one)
	std::vector<sint> meshMaterials;
	const std::vector<TSceneNodeId> ids = document.sceneNodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const SSceneNode *s = document.sceneNode(ids[i]);
		for (size_t k = 0; k < s->Primitives.size(); ++k)
		{
			const SScenePrimitive &p = s->Primitives[k];
			if (p.SceneMesh < 0 || p.Material == NoNode)
				continue;
			const uint loaded = indexOf(p.Material);
			sint material = loaded < m_Materials.size() ? (sint)loaded : -1;
			if (material >= 0 && !m_ImportToLoaded.empty())
			{
				material = -1;
				for (uint j = 0; j < m_ImportToLoaded.size() && material < 0; ++j)
					if (m_ImportToLoaded[j] == (sint)loaded)
						material = (sint)j;
			}
			if (material < 0)
			{
				const CMaterialNode *node = document.node(p.Material);
				error = QString("The view cannot show '%1' on primitive %2 of '%3': the import of the file on disk does not hold it (a glTF import holds "
				                "only the materials its primitives use, and the file was saved without a primitive that uses it). Save, then "
				                "revert to open the file again.")
				            .arg(node ? node->name() : QString::number(p.Material), QString::number(k + 1), s->Name);
				return false;
			}
			if ((size_t)p.SceneMesh >= meshMaterials.size())
				meshMaterials.resize((size_t)p.SceneMesh + 1, -1);
			meshMaterials[p.SceneMesh] = material;
		}
	}
	scene.setMeshMaterials(meshMaterials);
	return true;
}

namespace {

bool putBack(const std::string &path, bool existed, const std::string &bytes, const SFileStamp &stamp, std::string &error);

} // namespace

bool CAssimpBackend::save(const CDocument &document, QString &error)
{
	if (!saveFiles(document, error))
		return false;
	nodePropsSaved(document);
	return true;
}

bool CAssimpBackend::saveFiles(const CDocument &document, QString &error)
{
	m_SaveNotes.clear();
	m_Written.clear();
	// The properties of the nodes that changed, by where each node keeps them
	std::vector<TSceneNodeId> nodesToFile, nodesToSidecar;
	if (!changedNodeProps(document, false, nodesToFile, nodesToSidecar, error))
		return false;
	// The data goes into the model file, or out of it: the file is written (with the materials of its
	// primitives); else the sidecar alone
	if (m_Storage == StorageModelFile || m_SavedStorage == StorageModelFile)
		return saveWithModelFile(document, error);
	const bool assigned = !document.assignmentsSinceLoad().empty();
	if (!assigned && nodesToFile.empty())
		return saveSidecarOnly(document, error);
	// The NeL data stays in the sidecar; the materials of the primitives go into the model file, and the properties
	// of the nodes that have theirs there. Neither changes an entry of the sidecar: without an edited material, and
	// without a node that has its properties in the sidecar, the model file alone is written
	const QString nodeWords = nodesToFile.size() == 1 ? QString("a node") : QString("%1 nodes").arg(nodesToFile.size());
	QString intoFile = "The material assignments were";
	QString whyFile = "an assignment always goes into the model file";
	if (assigned && !nodesToFile.empty())
	{
		intoFile = QString("The material assignments and the NeL properties of %1 were").arg(nodeWords);
		whyFile = "an assignment always goes into the model file, and these nodes have their NeL data there";
	}
	else if (!assigned)
	{
		intoFile = QString("The NeL properties of %1 were").arg(nodeWords);
		whyFile = nodesToFile.size() == 1 ? "this node has its NeL data there" : "these nodes have their NeL data there";
	}
	bool edited = !nodesToSidecar.empty();
	for (TNodeId id : document.topLevel())
		edited = edited || document.isEditedSinceLoad(id);
	if (!edited)
	{
		if (!saveWithModelFile(document, error, true))
			return false;
		m_SaveNotes << QString("%1 written into the model file '%2' (%3); the sidecar '%4' did not change.")
		                   .arg(intoFile, fileNameOf(m_Path), whyFile, fileNameOf(m_SidecarPath));
		return true;
	}
	// Else the model first, put back when the sidecar is not saved
	const std::string before = m_ModelBytes;
	const SFileStamp stamp = SFileStamp::of(fromUtf8(m_Path));
	const SSidecarContent sidecarBefore = m_Sidecar;
	const bool primitivesSavedBefore = m_PrimitivesSaved;
	const std::set<sint> diskMaterialsBefore = m_DiskMaterials;
	if (!saveWithModelFile(document, error, true))
		return false;
	const QStringList written = m_Written;
	if (!saveSidecarOnly(document, error))
	{
		std::string restoreError;
		if (putBack(m_Path, true, before, stamp, restoreError))
		{
			m_ModelBytes = before;
			m_ModelStamp = stamp;
			readModelFile();
			m_PrimitivesSaved = primitivesSavedBefore;
			m_DiskMaterials = diskMaterialsBefore;
			error += QString(" What was written into '%1' was put back.").arg(fromUtf8(m_Path));
		}
		else
		{
			error += QString(" '%1' was written, and the file from before could not be put back (%2): check the disk.")
			             .arg(fromUtf8(m_Path), fromUtf8(restoreError));
		}
		m_Sidecar = sidecarBefore;
		return false;
	}
	for (int i = 0; i < written.size(); ++i)
		if (!m_Written.contains(written[i]))
			m_Written << written[i];
	m_SaveNotes << QString("Two files were written: %1 written into the model file '%2' (%3), the other NeL data into the sidecar '%4'.")
	                   .arg(intoFile.left(1).toLower() + intoFile.mid(1), fileNameOf(m_Path), whyFile, fileNameOf(m_SidecarPath));
	return true;
}

bool CAssimpBackend::saveSidecarOnly(const CDocument &document, QString &error)
{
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

	// What the save writes for each material (sidecarMaterialOf: the rule the load compares the entries by)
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
		SSidecarMaterial m;
		bool builds = true;
		std::string why;
		const bool written = sidecarMaterialOf(toUtf8(node->name()), node->binding(), node->params(), document.isEditedSinceLoad(top[i]), m, builds, why);
		if (!builds)
		{
			if (written)
				m_SaveNotes << QString("The material '%1' was not written: its parameters do not build (%2). Its entry in the sidecar is "
				                       "kept as it was; repair the entry in the sidecar.")
				                   .arg(node->name(), fromUtf8(why));
			else
				m_SaveNotes << QString("The material '%1' was not written: its parameters do not build (%2). It has no entry in the "
				                       "sidecar; the export converts the model's material itself.")
				                   .arg(node->name(), fromUtf8(why));
		}
		if (written)
			materials.push_back(m);
	}
	// The properties of the nodes that keep theirs in the sidecar (those of the nodes that keep theirs in the model
	// file were written with it: saveFiles)
	std::vector<TSceneNodeId> nodesToFile, nodesToSidecar;
	std::string root = m_Sidecar.RootJson;
	TMovedKeys moved;
	if (!changedNodeProps(document, false, nodesToFile, nodesToSidecar, error))
		return false;
	if (!nodesToSidecar.empty() && !sidecarRootWithNodes(document, nodesToSidecar, root, moved, error))
		return false;
	if (!bindable && nodesToSidecar.empty())
	{
		error = "The model has no material a sidecar entry can be bound to (they have no name, or names that repeat): nothing to save.";
		return false;
	}
	if (materials.empty() && m_KeptEntries.empty() && !existed && nodesToSidecar.empty())
	{
		// no edit changes a material, and there is no sidecar: there is nothing to write
		return true;
	}

	std::string text, err;
	if (!writeSidecarText(materials, m_KeptEntries, text, err, root))
	{
		error = fromUtf8(err);
		return false;
	}
	// a number the sidecar holds that the text written would change (the sidecar is written at the precision of a float)
	QString changedValue;
	std::set<std::string> regenerated;
	for (size_t i = 0; i < materials.size(); ++i)
		if (!materials[i].Verbatim)
			regenerated.insert(materials[i].Name);
	if (existed && !sidecarValuesKept(before, text, nodesToSidecar, regenerated, changedValue))
	{
		error = QString("The sidecar was not saved: %1. '%2' is as before.").arg(changedValue, fromUtf8(m_SidecarPath));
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
	CTempBeside written;
	if (!written.write(m_SidecarPath, text, err))
	{
		error = fromUtf8(err);
		return false;
	}
	QString mismatch;
	{
		// (as the import reads the sidecar of a model, which may hold the properties of nodes and no material)
		TMaterialMap loaded;
		NLPIPELINE::CToolLogger logger;
		NLGLTF::CJsonValue json;
		if (!json.parse(text) || !addSidecarMaterials(json, written.name(), loaded, logger, m_Path, false))
		{
			mismatch = "the export refuses the written sidecar";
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
						mismatch = QString("the export builds another material for '%1' than before").arg(fromUtf8(materials[i].Name));
				}
				else if (it == loaded.end())
					mismatch = QString("the export does not find the material '%1' in it").arg(fromUtf8(materials[i].Name));
				else if (materialBytes(*it->second) != materialBytes(materials[i].Built))
					mismatch = QString("the export builds another material for '%1' than the editor").arg(fromUtf8(materials[i].Name));
				else if (it->second->getStainedGlassWindow() != materials[i].Params.bStainedGlassWindow)
					mismatch = QString("the export reads another stained glass flag for '%1'").arg(fromUtf8(materials[i].Name));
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
				matched = back.Entries[e].Name == materials[i].Name;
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
				mismatch = QString("the material '%1' has no NeL Material record (nel_material_script) in it").arg(fromUtf8(materials[i].Name));
				continue;
			}
			SParamsDiff diff = diffParams(materials[i].Params, entry->ScriptParams);
			if (!diff.empty() || entry->ScriptParams.Version != materials[i].Params.Version)
			{
				QString what = "its script version";
				if (!diff.Edits.empty())
					what = fromUtf8(NLMTL::paramKeyName(diff.Edits[0].Key));
				else if (!diff.Tracks.empty())
					what = "an animation track";
				else if (diff.NameChanged)
					what = "the name";
				mismatch = QString("the material '%1' reads back with another %2").arg(fromUtf8(materials[i].Name), what);
			}
		}
	}
	// the properties of every node, as the export reads them from the two files
	if (mismatch.isEmpty() && !nodesToSidecar.empty())
		nodePropsReadBack(document, m_ModelBytes, text, std::set<TSceneNodeId>(), mismatch);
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
		written.discard();
		error = QString("The sidecar was not saved: %1. '%2' is as before.").arg(mismatch, fromUtf8(m_SidecarPath));
		return false;
	}
	if (!written.replace(err))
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
	refreshSidecarDifferences(document);
	m_Written << fromUtf8(m_SidecarPath);
	if (!moved.empty())
		m_SaveNotes << movedKeysNote(document, target.fileName(), moved);
	return true;
}

namespace {

/// Puts the bytes a file had back, with its time (so that the document does not take it for a change by
/// another program); a file that did not exist goes. False, with the reason, when that fails.
bool putBack(const std::string &path, bool existed, const std::string &bytes, const SFileStamp &stamp, std::string &error)
{
	if (!existed)
		return NLMISC::CFile::deleteFile(path) || !NLMISC::CFile::fileExists(path);
	if (!writeFileReplacing(path, bytes, error))
		return false;
	return !stamp.Exists || setModificationTime(fromUtf8(path), stamp.Modified);
}

std::string compactText(const NLGLTF::CJsonValue &value)
{
	std::string text;
	value.write(text);
	return text;
}

/// JSON text as the compact writer gives it.
std::string compactOf(const std::string &json)
{
	NLGLTF::CJsonValue value;
	value.parse(json);
	return compactText(value);
}

} // namespace

bool CAssimpBackend::saveWithModelFile(const CDocument &document, QString &error, bool primitivesOnly)
{
	// a copy (writeGltfCopy) takes the data into the file wherever it is now, and writes it at its target
	const bool copy = !m_CopyTarget.empty();
	const bool toFile = copy || m_Storage == StorageModelFile;
	const QString model = fromUtf8(m_Path);
	// The data is written into the file as it was loaded, never into another version of it
	std::string onDisk;
	if (!readFileBytes(m_Path, onDisk))
	{
		error = QString("'%1' cannot be read: check that it is not locked, then save again.").arg(model);
		return false;
	}
	if (onDisk != m_ModelBytes)
	{
		error = QString("'%1' changed on disk since it was opened: its NeL data is saved into the file itself, and another program wrote the "
		                "file meanwhile. Reload it, then edit again.")
		            .arg(model);
		return false;
	}
	if (!m_FileUnwritable.empty())
	{
		error = QString("The editor cannot write into '%1' (%2).").arg(model, fromUtf8(m_FileUnwritable));
		return false;
	}
	if (!copy && !QFileInfo(model).isWritable())
	{
		error = QString("'%1' is read-only: make it writable (or check it out), then save again.").arg(model);
		return false;
	}
	NLGLTF::CGltfExtrasPatch patch;
	std::string err;
	if (!patch.init(m_ModelBytes, err))
	{
		error = QString("The editor cannot write into '%1' (%2).").arg(model, fromUtf8(err));
		return false;
	}

	// What goes where. Into the file: an edited material with its record and freshly built keys, the
	// data of a sidecar entry as it was; out of it: the NeL keys of a material whose data moves to the
	// sidecar. A material nobody edited keeps its meaning, and its bytes where it stays.
	struct SExpect
	{
		/// The material the built keys must reconstruct; HasBuilt false for the stripped keys.
		bool HasBuilt = false;
		std::string Built;
		bool StainedGlass = false;
		/// The record they must hold (an edited material).
		bool HasParams = false;
		CMaterialParams Params;
		/// The NeL members as they must read back (data moved as it was).
		bool HasMembers = false;
		std::string Members;
	};
	std::map<uint, SExpect> expected;
	std::vector<SSidecarMaterial> sidecarMaterials;
	bool sidecarChanged = false;
	// (an entry of a material left the sidecar for the model file)
	bool entriesMoved = false;
	const std::vector<TNodeId> &top = document.topLevel();
	// the materials of the primitives alone: the NeL data stays where it is (the sidecar's save follows)
	for (size_t t = 0; t < top.size() && !primitivesOnly; ++t)
	{
		const CMaterialNode *node = document.node(top[t]);
		// a material without a name of its own: its data stays where it is (canStoreIn kept it from moving)
		if (!node || node->binding() == BindingUnnamed || node->binding() == BindingDuplicate)
			continue;
		// the material of the file the scene material is (the import's pairing), by its place there
		const uint sceneIndex = indexOf(top[t]);
		const sint fileIndex = sceneIndex < m_Materials.size() ? m_Materials[sceneIndex].FileIndex : -1;
		const uint index = fileIndex >= 0 ? (uint)fileIndex : (uint)m_FileMaterialProblems.size();
		const std::string name = toUtf8(node->name());
		const bool edited = document.isEditedSinceLoad(top[t]);
		const SSidecarEntry *entry = m_NelSource ? nullptr : m_Sidecar.find(name);
		const SSidecarEntry *own = fileIndex >= 0 ? inFileEntry(index) : nullptr;
		const bool ownData = own && own->HasNelKeys;
		const std::string fileProblem = index < m_FileMaterialProblems.size() ? m_FileMaterialProblems[index] : std::string("it has no material of its own in the file");

		if (toFile)
		{
			// an entry that cannot move stays in the sidecar as it was
			SSidecarMaterial keep;
			keep.Name = name;
			keep.Previous = entry ? entry->Json : std::string();
			keep.Verbatim = true;
			NLGLTF::CJsonValue members;
			members.parse("{}");
			SExpect expect;
			if (edited)
			{
				NL3D::CMaterial built;
				std::vector<std::string> errors;
				if (!buildForStorage(node->params(), built, errors))
				{
					if (copy)
					{
						error = QString("The material '%1' cannot be written into the copy: its parameters do not build (%2). Correct the material, then "
						                "save again.")
						            .arg(node->name(), fromUtf8(errors.empty() ? std::string() : errors[0]));
						return false;
					}
					m_SaveNotes << QString("The material '%1' was not written: its parameters do not build (%2). Its NeL data is kept as it was.")
					                   .arg(node->name(), fromUtf8(errors.empty() ? std::string() : errors[0]));
					if (entry)
						sidecarMaterials.push_back(keep);
					continue;
				}
				if (!addNelMembers(built, node->params(), members, err))
				{
					error = QString("The material '%1' cannot be written: %2. NeL data stores colors with 8 bits per channel: pick the color "
					                "again in the color selector.")
					            .arg(node->name(), fromUtf8(err));
					return false;
				}
				expect.HasBuilt = true;
				expect.Built = materialBytes(built);
				expect.StainedGlass = node->params().bStainedGlassWindow;
				expect.HasParams = true;
				expect.Params = node->params();
			}
			else if (entry)
			{
				// the sidecar's data moves into the file as it is
				nelMembersOf(entry->Json, members);
				expect.HasMembers = true;
				expect.Members = compactText(members);
				if (entry->Built)
				{
					expect.HasBuilt = true;
					expect.Built = materialBytes(*entry->Built);
					expect.StainedGlass = entry->Built->getStainedGlassWindow();
				}
			}
			else
			{
				continue;
			}
			if (!fileProblem.empty() || index >= patch.numMaterials() || !patch.setNelKeys(index, members, err))
			{
				const QString why = fromUtf8(!fileProblem.empty() ? fileProblem : err);
				if (copy)
				{
					error = QString("The material '%1' cannot hold its NeL data in the glTF (%2): the copy would lose it. Keep the data in the sidecar.")
					            .arg(node->name(), why);
					return false;
				}
				m_SaveNotes << QString("The material '%1' was not written into the model file: %2. Its NeL data is kept where it was.").arg(node->name(), why);
				if (entry)
					sidecarMaterials.push_back(keep);
				continue;
			}
			expected[index] = expect;
			// its sidecar entry would override the file: it goes (a copy leaves the sidecar of the model as it is)
			if (entry && !copy)
			{
				sidecarChanged = true;
				entriesMoved = true;
			}
		}
		else
		{
			// into the sidecar, out of the file
			SSidecarMaterial m;
			m.Name = name;
			m.Params = node->params();
			if (entry)
				m.Previous = entry->Json;
			if (edited)
			{
				std::vector<std::string> errors;
				if (!buildForShapes(m.Params, m.Built, errors))
				{
					m_SaveNotes << QString("The material '%1' was not written: its parameters do not build (%2). Its NeL data is kept as it was.")
					                   .arg(node->name(), fromUtf8(errors.empty() ? std::string() : errors[0]));
					if (entry)
					{
						m.Verbatim = true;
						sidecarMaterials.push_back(m);
					}
					continue;
				}
			}
			else if (entry)
			{
				m.Verbatim = true;
			}
			else if (ownData)
			{
				// the file's data moves into the sidecar as it is
				NLGLTF::CJsonValue members;
				nelMembersOf(own->Json, members);
				m.Previous = entryJsonOf(name, own->Built ? own->Built.getPtr() : nullptr, members);
				m.Verbatim = true;
			}
			else
			{
				continue;
			}
			sidecarMaterials.push_back(m);
			sidecarChanged = true;
			if (ownData)
			{
				if (!patch.setNelKeys(index, NLGLTF::CJsonValue(NLGLTF::CJsonValue::Object), err))
				{
					m_SaveNotes << QString("The NeL data of '%1' stays in the model file too (%2); the sidecar's entry overrides it.").arg(node->name(), fromUtf8(err));
					continue;
				}
				SExpect stripped;
				expected[index] = stripped;
			}
		}
	}
	// The materials the document assigns to the primitives
	std::map<std::pair<uint, uint>, sint> primitives;
	{
		QString why;
		if (!primitiveChanges(document, patch, primitives, why))
		{
			error = QString("The materials of the primitives cannot be written into '%1': %2.").arg(model, why);
			return false;
		}
		for (std::map<std::pair<uint, uint>, sint>::const_iterator it = primitives.begin(); it != primitives.end(); ++it)
		{
			if (!patch.setPrimitiveMaterial(it->first.first, it->first.second, it->second, err))
			{
				error = QString("The materials of the primitives cannot be written into '%1': %2.").arg(model, fromUtf8(err));
				return false;
			}
		}
	}
	// The NeL properties of the nodes: into the extras of the nodes that keep theirs in the file (a copy: of every
	// node), into the entries of the sidecar of the others
	std::vector<TSceneNodeId> nodesToFile, nodesToSidecar;
	std::string sidecarRoot = m_Sidecar.RootJson;
	TMovedKeys movedInFile, movedInSidecar;
	if (!changedNodeProps(document, copy, nodesToFile, nodesToSidecar, error))
		return false;
	if (!nodesToFile.empty() && !patchNodeProps(document, nodesToFile, patch, movedInFile, error))
		return false;
	if (!nodesToSidecar.empty() && !primitivesOnly)
	{
		if (!sidecarRootWithNodes(document, nodesToSidecar, sidecarRoot, movedInSidecar, error))
			return false;
		sidecarChanged = true;
	}
	// The new model file, verified as the shape process and the editor read it
	const bool modelChanged = !patch.edits().empty();
	std::string newModel = m_ModelBytes;
	if (modelChanged && !patch.apply(newModel, err))
	{
		error = QString("The NeL data cannot be written into '%1': %2.").arg(model, fromUtf8(err));
		return false;
	}
	QString mismatch;
	// what the export refused the file for before the save and still refuses the written file for (the note of the save)
	QString stillRefused;
	if (modelChanged)
	{
		std::string json;
		NLGLTF::CJsonValue root;
		SSidecarContent back;
		if (!NLGLTF::gltfJsonText(newModel, json, err) || !root.parse(json, &err))
			mismatch = QString("the written file does not read back (%1)").arg(fromUtf8(err));
		else
			parseModelMaterials(root, "the written model", back);
		if (mismatch.isEmpty() && (!back.clean() || back.Entries.size() != m_InFile.Entries.size()))
			mismatch = "the editor cannot read the materials of the written file back";
		// a .glb: the whole written container, read as the format has it (every chunk where the lengths say, padded to
		// four bytes)
		if (mismatch.isEmpty() && patch.binary())
		{
			NLGLTF::SGlbChunks chunks;
			if (!NLGLTF::readGlbChunks(newModel, chunks, err))
				mismatch = QString("the written .glb does not read back as a container (%1)").arg(fromUtf8(err));
		}
		if (mismatch.isEmpty() && !m_NelSource)
		{
			CModelExtras extras;
			NLPIPELINE::CToolLogger quiet;
			std::vector<std::string> told;
			if (!readModelExtrasBytes(newModel, m_Path, extras, quiet, m_Path, &told))
				mismatch = QString("the export refuses the written file (%1)").arg(fromUtf8(told.empty() ? std::string() : told.back()));
		}
		if (mismatch.isEmpty() && m_NelSource)
		{
			// a glTF of the converter: the export still takes the written file as one, and refuses it for nothing the save
			// changed. The file as it is and the written one are checked with the same rule, the buffer files as they are
			// now (those of a copy are written after it, beside it): what the export refused the file for already does not
			// refuse the save, and the note of the save says it. (The container of a written .glb is held to the format
			// above: what is left is of the buffers, which a save does not change.)
			const CModelFileAccess access(model, m_Context.Graphics);
			SNelGltfCheck before, after;
			checkNelGltfBytes(m_Path, m_ModelBytes, before, &access);
			checkNelGltfBytes(m_Path, newModel, after, &access);
			if (after.Mark != NelGltfMarked)
				mismatch = "the export no longer takes the written file for a glTF saved from a .max file";
			else if (!after.Problem.empty() && before.Problem.empty())
				mismatch = QString("the export refuses the written file (%1)").arg(fromUtf8(after.Problem));
			else if (!after.Problem.empty())
				stillRefused = before.Problem == m_NelGltfProblem
				    ? QString("The export of this glTF still fails: %1.").arg(fromUtf8(after.Problem))
				    : QString("The export of this glTF fails now, for a file it names that changed on disk since it was opened: %1.").arg(fromUtf8(after.Problem));
		}
		for (size_t i = 0; i < back.Entries.size() && mismatch.isEmpty(); ++i)
		{
			const SSidecarEntry &now = back.Entries[i];
			std::map<uint, SExpect>::const_iterator e = expected.find((uint)i);
			if (e == expected.end())
			{
				// a material that is not written: as it was
				if (now.Json != m_InFile.Entries[i].Json)
					mismatch = QString("material %1 changed although it was not written").arg(i);
				continue;
			}
			const SExpect &x = e->second;
			if (!x.HasBuilt && !x.HasMembers && !x.HasParams)
			{
				if (now.HasNelKeys)
					mismatch = QString("material %1 keeps NeL data that was taken out").arg(i);
				continue;
			}
			if (x.HasBuilt && (!now.Built || materialBytes(*now.Built) != x.Built || now.Built->getStainedGlassWindow() != x.StainedGlass))
				mismatch = QString("material %1 reads back with another built material than the one written").arg(i);
			else if (x.HasParams && (!now.HasScript || !diffParams(x.Params, now.ScriptParams).empty() || now.ScriptParams.Version != x.Params.Version))
				mismatch = QString("material %1 reads back with another NeL Material record").arg(i);
			else if (x.HasMembers)
			{
				NLGLTF::CJsonValue members;
				nelMembersOf(now.Json, members);
				if (compactText(members) != x.Members)
					mismatch = QString("the NeL data of material %1 does not read back as it was moved").arg(i);
			}
		}
		// every byte outside the extras of the written materials: the other members of the root and the
		// other materials as they were, the chunks after the JSON of a .glb
		NLGLTF::CGltfExtrasPatch again;
		if (mismatch.isEmpty() && !again.init(newModel, err))
			mismatch = QString("the written file does not read back (%1)").arg(fromUtf8(err));
		if (mismatch.isEmpty() && (again.root().Members.size() != patch.root().Members.size() || again.numMaterials() != patch.numMaterials()))
			mismatch = "the written file has another layout";
		for (size_t r = 0; r < patch.root().Members.size() && mismatch.isEmpty(); ++r)
		{
			const NLGLTF::SJsonMemberSpan &a = patch.root().Members[r];
			const NLGLTF::SJsonMemberSpan &b = again.root().Members[r];
			if ((sint)r == patch.materialsMember() || ((sint)r == patch.meshesMember() && !primitives.empty())
			    || ((sint)r == patch.nodesMember() && !nodesToFile.empty()))
				continue;
			if (patch.json().compare(a.KeyBegin, a.ValueEnd - a.KeyBegin, again.json(), b.KeyBegin, b.ValueEnd - b.KeyBegin) != 0)
				mismatch = QString("the member '%1' of the file changed").arg(fromUtf8(a.Key));
		}
		for (uint i = 0; i < patch.numMaterials() && mismatch.isEmpty(); ++i)
		{
			if (expected.count(i))
				continue;
			const NLGLTF::SGltfMaterialSpan &a = patch.material(i);
			const NLGLTF::SGltfMaterialSpan &b = again.material(i);
			if (patch.json().compare(a.Begin, a.End - a.Begin, again.json(), b.Begin, b.End - b.Begin) != 0)
				mismatch = QString("material %1 of the file changed although it was not written").arg(i);
		}
		// (the chunks after the JSON chunk, from where they start in the file: after a padding its length did not count)
		size_t chunksBefore = 0;
		if (mismatch.isEmpty() && patch.binary()
		    && (!NLGLTF::glbChunksBegin(m_ModelBytes, patch.container(), chunksBefore, err)
		        || m_ModelBytes.compare(chunksBefore, std::string::npos, newModel, again.container().JsonEnd, std::string::npos) != 0))
			mismatch = "the binary chunk of the .glb changed";
		if (mismatch.isEmpty() && !primitives.empty())
			mismatch = primitivesMismatch(patch, again, primitives);
		// the nodes that are not written, byte for byte
		if (mismatch.isEmpty() && !nodesToFile.empty())
		{
			std::set<sint> writtenNodes;
			for (TSceneNodeId id : nodesToFile)
				writtenNodes.insert(m_NodeStores[id - 1].FileNode);
			if (again.numNodes() != patch.numNodes())
				mismatch = "the written file has another number of nodes";
			for (uint i = 0; i < patch.numNodes() && mismatch.isEmpty(); ++i)
			{
				if (writtenNodes.count((sint)i))
					continue;
				const NLGLTF::SGltfNodeSpan &a = patch.node(i);
				const NLGLTF::SGltfNodeSpan &b = again.node(i);
				if (patch.json().compare(a.Begin, a.End - a.Begin, again.json(), b.Begin, b.End - b.Begin) != 0)
					mismatch = QString("node %1 of the file changed although it was not written").arg(i);
			}
		}
	}
	// a copy holds the properties of every node (a sidecar with nodes refused it before)
	if (mismatch.isEmpty() && copy && !nodesToFile.empty())
		nodePropsReadBack(document, newModel, std::string(), std::set<TSceneNodeId>(), mismatch);
	if (!mismatch.isEmpty())
	{
		error = copy ? QString("The copy was not written: %1.").arg(mismatch) : QString("'%1' was not saved: %2. It is as before.").arg(model, mismatch);
		return false;
	}
	if (copy)
	{
		if (!movedInFile.empty())
			m_SaveNotes << movedKeysNote(document, QFileInfo(fromUtf8(m_CopyTarget)).fileName(), movedInFile);
		if (!stillRefused.isEmpty())
			m_SaveNotes << stillRefused;
		return writeCopyFiles(modelChanged ? newModel : m_ModelBytes, error);
	}

	// The new sidecar: what stays and what comes in; nothing left but an empty shell: it goes
	const QFileInfo target(fromUtf8(m_SidecarPath));
	const bool sidecarExisted = target.exists();
	std::string sidecarBefore;
	if (sidecarExisted && !readFileBytes(m_SidecarPath, sidecarBefore))
	{
		error = QString("The sidecar '%1' cannot be read: check that it is not locked, then save again.").arg(target.filePath());
		return false;
	}
	const SFileStamp sidecarStamp = SFileStamp::of(target.filePath());
	std::string sidecarText;
	bool deleteSidecar = false;
	if (sidecarChanged)
	{
		if (!writeSidecarText(sidecarMaterials, m_KeptEntries, sidecarText, err, sidecarRoot))
		{
			error = fromUtf8(err);
			return false;
		}
		if (isEmptySidecarShell(sidecarText))
		{
			deleteSidecar = sidecarExisted;
			if (!sidecarExisted)
				sidecarChanged = false;
		}
		if (sidecarExisted && !target.isWritable())
		{
			error = QString("The sidecar '%1' is read-only: make it writable (or check it out), then save again.").arg(target.filePath());
			return false;
		}
		// a number the sidecar holds that the text written would change (the sidecar is written at the precision of a float)
		QString changedValue;
		std::set<std::string> regenerated;
		for (size_t i = 0; i < sidecarMaterials.size(); ++i)
			if (!sidecarMaterials[i].Verbatim)
				regenerated.insert(sidecarMaterials[i].Name);
		if (!deleteSidecar && sidecarExisted
		    && !sidecarValuesKept(sidecarBefore, sidecarText, primitivesOnly ? std::vector<TSceneNodeId>() : nodesToSidecar, regenerated, changedValue))
		{
			error = QString("Nothing was saved: %1. '%2' and its sidecar are as before.").arg(changedValue, model);
			return false;
		}
	}
	if (sidecarChanged && !deleteSidecar)
	{
		// read back as the shape process's loader and the editor read it
		SSidecarContent back;
		parseSidecarText(sidecarText, "the written sidecar", back);
		if (!back.clean())
			mismatch = "the editor cannot read the written sidecar back";
		for (size_t i = 0; i < sidecarMaterials.size() && mismatch.isEmpty(); ++i)
		{
			const SSidecarEntry *entry = back.find(sidecarMaterials[i].Name);
			if (!entry)
				mismatch = QString("the material '%1' is not in the written sidecar").arg(fromUtf8(sidecarMaterials[i].Name));
			else if (sidecarMaterials[i].Verbatim && entry->Json != compactOf(sidecarMaterials[i].Previous))
				mismatch = QString("the entry of '%1' is not as it was").arg(fromUtf8(sidecarMaterials[i].Name));
			else if (!sidecarMaterials[i].Verbatim
			    && (!entry->HasScript || !entry->Built || materialBytes(*entry->Built) != materialBytes(sidecarMaterials[i].Built)
			        || !diffParams(sidecarMaterials[i].Params, entry->ScriptParams).empty()))
				mismatch = QString("the material '%1' reads back with other values").arg(fromUtf8(sidecarMaterials[i].Name));
		}
		if (mismatch.isEmpty() && !sidecarMaterials.empty())
		{
			NLGLTF::CJsonValue json;
			std::string why;
			TMaterialMap loaded;
			NLPIPELINE::CToolLogger logger;
			if (!json.parse(sidecarText, &why) || !addSidecarMaterials(json, m_SidecarPath, loaded, logger, m_Path, false))
				mismatch = "the export refuses the written sidecar";
		}
	}
	// the properties of every node, as the export reads them from the two files as they will be
	if (mismatch.isEmpty() && (!nodesToFile.empty() || (!nodesToSidecar.empty() && !primitivesOnly)))
	{
		std::set<TSceneNodeId> notYet;
		if (primitivesOnly)
			notYet.insert(nodesToSidecar.begin(), nodesToSidecar.end());
		const std::string sidecarNow = sidecarChanged ? (deleteSidecar ? std::string() : sidecarText) : (sidecarExisted ? sidecarBefore : std::string());
		nodePropsReadBack(document, modelChanged ? newModel : m_ModelBytes, sidecarNow, notYet, mismatch);
	}
	if (!mismatch.isEmpty())
	{
		error = QString("Nothing was saved: %1. '%2' and its sidecar are as before.").arg(mismatch, model);
		return false;
	}

	// Written beside, then in place: the model first, then the sidecar; a step that fails puts back what
	// the steps before it changed
	const SFileStamp modelStamp = SFileStamp::of(model);
	// the temporary files go with these objects when a step fails
	CTempBeside modelTemp, sidecarTemp;
	if (modelChanged && !modelTemp.write(m_Path, newModel, err))
	{
		error = fromUtf8(err);
		return false;
	}
	// a .glb written is read by the import as well, from the file beside, before it takes the place of the model: the
	// editor opens it so again (readSceneLights: the import's reading of the file, its meshes not processed)
	if (modelChanged && patch.binary())
	{
		const CModelFileAccess access(model, m_Context.Graphics);
		std::vector<CMeshUtilsLight> lights;
		std::vector<std::string> refused;
		if (!readSceneLights(modelTemp.name(), &access, lights, refused, err))
		{
			error = QString("Nothing was saved: the import cannot read the written file (%1). '%2' and its sidecar are as before.").arg(fromUtf8(err), model);
			return false;
		}
	}
	if (sidecarChanged && !deleteSidecar && !sidecarTemp.write(m_SidecarPath, sidecarText, err))
	{
		error = fromUtf8(err);
		return false;
	}
	if (modelChanged && !modelTemp.replace(err))
	{
		error = fromUtf8(err);
		return false;
	}
	std::string restoreError;
	if (sidecarChanged)
	{
		const bool done = deleteSidecar ? NLMISC::CFile::deleteFile(m_SidecarPath) : sidecarTemp.replace(err);
		if (!done)
		{
			const bool restored = !modelChanged || putBack(m_Path, true, m_ModelBytes, modelStamp, restoreError);
			error = restored ? QString("The sidecar '%1' cannot be %2 (%3): nothing was saved, '%4' is as before.")
			                       .arg(target.filePath(), deleteSidecar ? "removed" : "replaced", fromUtf8(err), model)
			                 : QString("The sidecar '%1' cannot be %2, and '%3' could not be put back (%4): check the disk.")
			                       .arg(target.filePath(), deleteSidecar ? "removed" : "replaced", model, fromUtf8(restoreError));
			return false;
		}
	}
	// What is on disk now is what was written
	std::string nowModel, nowSidecar;
	const bool modelOk = !modelChanged || (readFileBytes(m_Path, nowModel) && nowModel == newModel);
	const bool sidecarOk = !sidecarChanged || (deleteSidecar ? !QFileInfo::exists(target.filePath()) : readFileBytes(m_SidecarPath, nowSidecar) && nowSidecar == sidecarText);
	if (!modelOk || !sidecarOk)
	{
		bool restored = !modelChanged || putBack(m_Path, true, m_ModelBytes, modelStamp, restoreError);
		if (sidecarChanged)
			restored = putBack(m_SidecarPath, sidecarExisted, sidecarBefore, sidecarStamp, restoreError) && restored;
		error = restored ? QString("The files did not hold what was written after the save, and are as before now: check the disk and save again.")
		                 : QString("The files do not hold what was written after the save, and the files from before could not be put back (%1): check the "
		                           "disk, then save again.")
		                       .arg(fromUtf8(restoreError));
		return false;
	}

	// The next save starts from what is on disk now
	if (modelChanged)
	{
		m_ModelBytes = newModel;
		m_ModelStamp = SFileStamp::of(model);
		readModelFile();
		m_Written << model;
		if (!primitives.empty())
		{
			// the import of the file on disk holds the materials its primitives use now (mapImport)
			m_PrimitivesSaved = true;
			m_DiskMaterials.clear();
			const std::vector<TSceneNodeId> ids = document.sceneNodeIds();
			for (size_t i = 0; i < ids.size(); ++i)
			{
				const SSceneNode *s = document.sceneNode(ids[i]);
				for (size_t k = 0; k < s->Primitives.size(); ++k)
				{
					const uint index = indexOf(s->Primitives[k].Material);
					m_DiskMaterials.insert(s->Primitives[k].Material != NoNode && index < m_Materials.size() ? m_Materials[index].FileIndex : -1);
				}
			}
		}
	}
	if (sidecarChanged)
	{
		if (deleteSidecar)
		{
			m_Sidecar = SSidecarContent();
			m_SaveNotes << QString("The sidecar '%1' held nothing else and was removed.").arg(target.fileName());
		}
		else
		{
			parseSidecarText(sidecarText, "the sidecar '" + m_SidecarPath + "'", m_Sidecar);
			if (toFile && entriesMoved)
				m_SaveNotes << QString("The sidecar '%1' keeps what else it holds; the entries of the model's materials moved into the model file.")
				                   .arg(target.fileName());
		}
		m_Written << target.filePath();
	}
	if (!toFile && m_SavedStorage == StorageModelFile && modelChanged)
		m_SaveNotes << QString("The NeL data of the materials moved into the sidecar '%1' and out of '%2'.").arg(target.fileName(), fileNameOf(m_Path));
	if (!movedInFile.empty())
		m_SaveNotes << movedKeysNote(document, fileNameOf(m_Path), movedInFile);
	if (!movedInSidecar.empty() && sidecarChanged && !deleteSidecar)
		m_SaveNotes << movedKeysNote(document, target.fileName(), movedInSidecar);
	if (!stillRefused.isEmpty())
		m_SaveNotes << stillRefused;
	m_SavedStorage = m_Storage;
	bool fileHas = false;
	for (size_t e = 0; e < m_InFile.Entries.size(); ++e)
		fileHas = fileHas || m_InFile.Entries[e].HasNelKeys;
	m_BothPlaces = fileHas && m_Sidecar.Exists && !m_Sidecar.Entries.empty();
	if (sidecarChanged)
		refreshSidecarDifferences(document);
	return true;
}

QStringList CAssimpBackend::writtenFiles() const
{
	return m_Written;
}

bool CAssimpBackend::writeGltfCopy(const CDocument &document, const QString &target, QStringList &written, QStringList &notes, QString &error)
{
	written.clear();
	notes.clear();
	if (!m_Gltf)
	{
		error = QString("'%1' is not a glTF: the editor copies only a glTF model with its NeL data inside.").arg(fileNameOf(m_Path));
		return false;
	}
	// what the sidecar holds besides the entries of the materials (the properties of the nodes, which decide which nodes
	// give shapes, the data of other tools): the copy cannot take it into the glTF
	if (m_Sidecar.Exists && !m_Sidecar.RootJson.empty())
	{
		NLGLTF::CJsonValue root;
		QStringList other;
		if (root.parse(m_Sidecar.RootJson) && root.isObject())
		{
			for (size_t i = 0; i < root.members().size(); ++i)
			{
				const std::string &key = root.members()[i].first;
				if (key != "asset" && key != "materials")
					other << fromUtf8(key);
			}
		}
		if (!other.isEmpty())
		{
			error = QString("The sidecar '%1' holds more than the NeL data of materials (%2), which a copy with its data inside cannot hold: keep "
			                "the model with its sidecar, or move that data into the glTF in the modelling tool first.")
			            .arg(fileNameOf(m_SidecarPath), other.join(", "));
			return false;
		}
		// an entry with data of another tool beside its NeL data: the copy takes the NeL data only
		for (const SSidecarEntry &entry : m_Sidecar.Entries)
		{
			const std::vector<std::string> foreign = foreignMembersOf(entry.Json);
			if (foreign.empty())
				continue;
			QStringList keys;
			for (const std::string &k : foreign)
				keys << fromUtf8(k);
			error = QString("The entry of the material '%1' in the sidecar '%2' holds data of another tool (%3), which a copy with its data inside cannot "
			                "hold: keep the model with its sidecar, or remove that data from the entry first.")
			            .arg(fromUtf8(entry.Name), fileNameOf(m_SidecarPath), keys.join(", "));
			return false;
		}
	}
	// the notes of the last save stay those of the last save
	const QStringList saveNotes = m_SaveNotes;
	m_SaveNotes.clear();
	m_CopyTarget = toUtf8(QDir::cleanPath(target));
	m_CopyWritten.clear();
	const bool ok = saveWithModelFile(document, error);
	written = m_CopyWritten;
	notes = m_SaveNotes;
	m_SaveNotes = saveNotes;
	m_CopyTarget.clear();
	m_CopyWritten.clear();
	return ok;
}

bool CAssimpBackend::writeCopyFiles(const std::string &bytes, QString &error)
{
	const QString target = fromUtf8(m_CopyTarget);
	const QString targetFolder = QFileInfo(target).absolutePath();
	const QString modelFolder = QFileInfo(fromUtf8(m_Path)).absolutePath();
	// the buffers as the import reads them: in the folders it reads from
	const CModelFileAccess access(fromUtf8(m_Path), m_Context.Graphics);
	if (!writeGltfCopyFiles(bytes, modelFolder, target, [&access](const QString &file, QString &why) { return access.allowed(file, why); }, m_CopyWritten, error))
		return false;
	// the images keep their names: beside the model they are no longer beside the copy
	if (!samePathAs(targetFolder, modelFolder))
	{
		QStringList left;
		for (const QString &image : gltfImageFiles(bytes))
		{
			if (QFileInfo::exists(QDir(modelFolder).filePath(image)) && !QFileInfo::exists(QDir(targetFolder).filePath(image)))
				left << image;
		}
		if (!left.isEmpty())
			m_SaveNotes << QString("The images the glTF names beside the model (%1) are not copied: the editor and the NeL tools find the textures in the "
			                       "project's texture folders; a glTF viewer looks for them beside the file.")
			                   .arg(left.join(", "));
	}
	return true;
}

NL3D::CAnimation *CAssimpBackend::buildAnimation(const CDocument &document, int shape) const
{
	// The texture matrix tracks of the animated materials of the shape, from the key lists of their
	// parameters (the model file has no animation the editor reads)
	if (shape < 0 || shape >= (int)document.shapes().size())
		return nullptr;
	const SDocShape &d = document.shapes()[shape];
	if (m_NelSource)
	{
		// A glTF of the converter: the default animation of the node as the shape process wrote it, which the file holds
		std::map<std::string, std::vector<uint8>>::const_iterator bytes = d.HasAnimation ? m_ShapeAnims.find(toUtf8(d.Name)) : m_ShapeAnims.end();
		if (bytes == m_ShapeAnims.end())
			return nullptr;
		// (the bytes the load read and checked)
		std::string why;
		NL3D::CAnimation *animation = readShapeAnimation(bytes->second, why);
		if (!animation)
			nlwarning("Material editor: the default animation of '%s' that '%s' holds (nel_shape_anims) does not load (%s): it does not play.", toUtf8(d.Name).c_str(),
			    m_Path.c_str(), why.c_str());
		return animation;
	}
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
