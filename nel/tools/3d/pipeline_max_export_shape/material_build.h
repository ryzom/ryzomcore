/**
 * \file material_build.h
 * \brief NeL material construction from .max materials — the headless counterpart of
 * CExportNel::buildMaterials / buildAMaterial / buildATexture (plugin_max/nel_mesh_lib/
 * export_material.cpp). A NeL Material (scripted plugin, classid (0x64c75fec, 0x222b9eb9)) is
 * read from its ParamBlock2 blocks into NLMTL::CMaterialParams through the parameter table of
 * its script version (v14, v15), then built by the nel_material library; standard materials
 * through the delegate's blocks.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_BUILD_H
#define PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/3d/material.h>

#include <string>
#include <vector>

#include "scene_lib.h"

#include "../nel_material/material_params.h"
#include "../nel_material/material_catalogue.h"
#include "../nel_material/material_build.h"

namespace PIPELINE {
namespace MAX {
class CConfig;
}
}

namespace MATBUILD {

using namespace SCENELIB;

#define MAX_MAX_TEXTURE 8

// The UV channel description and the mesh-side material record are the nel_material library's.
typedef NLMTL::SMaterialDesc SMaterialDesc;
typedef NLMTL::SMaterialInfo SMaterialInfo;

// CExportNel::CMaxMeshBaseBuild counterpart
struct SMaxMeshBaseBuild
{
	uint FirstMaterial;
	uint NumMaterials;
	uint8 UVRouting[MAX_MAX_TEXTURE];
	bool NeedVertexColor;
	std::vector<SMaterialInfo> MaterialInfo;

	SMaxMeshBaseBuild()
	{
		FirstMaterial = 0;
		NumMaterials = 0;
		NeedVertexColor = false;
		for (uint i = 0; i < MAX_MAX_TEXTURE; i++)
			UVRouting[i] = 0xff;
	}
};

// Is this material scene object a NeL material with bWater set? (single material only)
bool hasWaterMaterial(INode &node);

// Does any (sub-)material carry a per-pixel-lighting shader needing a specific VP?
bool hasMaterialWithShaderForVP(INode &node, NL3D::CMaterial::TShader &shader);

// buildMaterials replication: appends this node's materials to the array.
void buildMaterials(std::vector<NL3D::CMaterial> &materials, SMaxMeshBaseBuild &maxBaseBuild, INode &node,
                    bool exportLighting);

// One material scene object (not a Multi/Sub-Object) built as the exporter builds it: a NeL
// material through its parameters, any other class through the Standard material path. The
// material editor shows the result of the latter read-only.
void buildSceneMaterial(NL3D::CMaterial &material, SMaterialInfo &materialInfo, CSceneClass *mtl, bool exportLighting);

// Parameters a caller holds for NeL material scene objects (the material editor, for the materials
// it edited): buildSceneMaterial builds such a material from them instead of reading the object,
// hasMaterialWithShaderForVP reads its shader type from them, hasWaterMaterial its water flag and
// the water shape builder its water values and textures. The exporters set no source.
class IMaterialParamsSource
{
public:
	virtual ~IMaterialParamsSource() { }
	// The parameters to build the NeL material object from, NULL to read the object.
	virtual const NLMTL::CMaterialParams *materialParams(CSceneClass *mtl) const = 0;
};

// The source the builds read until it is set again (NULL: none, the default). Process-wide, for the
// thread that builds: MAXSHAPE::buildSceneShapes sets it from its options for one build.
void setMaterialParamsSource(const IMaterialParamsSource *source);
const IMaterialParamsSource *materialParamsSource();

// The source file the warnings about materials name ("WARNING: material 'X' in <file>: ..."): a tool sets it for
// the file it builds, since a material is read from a scene that does not know its file. Empty (the default): the
// warnings name no file. Process-wide, for the thread that builds. Each message about a material is said once per
// file, however many nodes have the material and passes build it; naming the same file again keeps what was said.
void setMessageSource(const std::string &file);
const std::string &messageSource();
// True the first time a message is given since the file was named (setMessageSource): what a build says of a node that
// is built in several passes of a tool is said once per file. Guarded, as the editor builds in threads of its own.
bool firstSaid(const std::string &message);

// Whether buildSceneMaterial checks the values of a NeL material before it builds it (NLMTL::checkBuildValues:
// an item outside its list, an alpha argument with a colour operand, a constant alpha outside 0 to 255): a
// material NeL would stop on is then built as the default material, with an error on standard error. Off
// (the default) the material reaches NL3D as it always did, its asserts included: the exporters leave it off.
// Process-wide, for the thread that builds: MAXSHAPE::buildSceneShapes sets it from its options for one build.
void setMaterialValueCheck(bool check);
bool materialValueCheck();

// The scripted plugin definitions the file of the materials being read stores (its Config stream,
// PMAXLOAD::loadMaxFile with loadConfig), to check a NeL Material's parameter blocks against the NeL
// Material definition stored there: a material whose blocks do not match it (nelMaterialBlocksMismatch)
// is not read by the parameter table of its version, which would decode other values than the modelling
// program reads from those blocks. extractNelMaterial and nelMaterialParamsAtFileTime refuse it, buildSceneMaterial
// builds it as the default material. NULL (the default), or a file that stores no NeL Material definition:
// nothing to check against. Process-wide, for the thread that builds, and for the objects of that one file:
// the caller sets it while it reads them (CMaterialConfigScope; MAXSHAPE::buildSceneShapes sets the scene's).
void setMaterialConfig(const PIPELINE::MAX::CConfig *config);
const PIPELINE::MAX::CConfig *materialConfig();

// setMaterialConfig for the life of the object, the previous one restored after it.
class CMaterialConfigScope
{
public:
	explicit CMaterialConfigScope(const PIPELINE::MAX::CConfig *config);
	~CMaterialConfigScope();

private:
	const PIPELINE::MAX::CConfig *m_Previous;
};

// A NeL Material of a script version with a parameter table whose parameter blocks do not match the
// NeL Material definition of the file set by setMaterialConfig: a block of the definition missing or
// another one in its place, a parameter count, id or stored type that differs, or a block that is not
// where the reader by position finds it. True, with why (the first difference), for such a material;
// false for any other object, and when no definition is set.
bool nelMaterialBlocksMismatch(CSceneClass *mtl, std::string &why);

// The first material of a node, its own or one of the sub-materials the build uses, for which
// nelMaterialBlocksMismatch is true: its name and why. The exporters export no file of such a node.
bool nodeMaterialBlocksMismatch(INode &node, std::string &material, std::string &why);

// What the exporters say of such a material, after what they do not write: "its material '<name>' is not read:
// its stored data does not match ... (<why>). Open the file in the modelling program and save it, ..."
std::string unreadMaterialText(const std::string &material, const std::string &why);

// Material name (0x4001 chunk on the material scene object, UTF-16)
std::string materialName(CSceneClass *mtl);

// Is this scene object a Multi/Sub-Object material?
bool isMultiMaterial(CSceneClass *mtl);

// The sub-materials of a Multi/Sub-Object as the build uses them: reference 0 is its ParamBlock2,
// the references after it that are materials (superclass 0xc00) are the sub-materials, until the
// count stored in the Multi (chunk 0x4002) is reached. When slots is not NULL it receives the slot
// of each sub-material. Returns the stored count, which is larger than subs.size() when slots are
// empty or do not hold materials.
uint compactSubMaterials(CSceneClass *multi, std::vector<CSceneClass *> &subs, std::vector<sint> *slots);

// Is this material scene object a NeL Material?
bool isNelMaterialObject(CSceneClass *mtl);

// The NeL Material script version of a material object (chunk 0x0010), 0 when absent.
uint32 nelMaterialScriptVersion(CSceneClass *mtl);

// Whether a material object is a NeL Material of a script version with a parameter table (14 and
// 15): only those are built from their blocks. The others are built from their Standard delegate
// (versions below 14) or as the default material, so the water, per-pixel lighting and texture
// matrix reads take none of them for one.
bool nelMaterialHasParamTable(CSceneClass *mtl);

// Read a NeL Material (script version 14 or 15) into its parameter set: the stored constants, the
// texmaps of all eight slots, and the animation tracks of the texture placement coordinates. A
// parameter that is not a stored constant gets a note; its value is its controller's at the time of the file
// where nelControllerValueAtFileTime evaluates it, else the exporter's fallback. False, with the reason in
// messages, for another class or script version, and for a material whose blocks do not match the
// definition the file stores (nelMaterialBlocksMismatch). messages also receives the warnings of the read.
bool extractNelMaterial(CSceneClass *mtl, NLMTL::CMaterialParams &params, std::vector<std::string> &messages);
/// The parameters of a NeL Material as extractNelMaterial reads them, for a build that takes values of it
/// (the water shape, the water and vertex program checks): the constants, the values at the time of the file of
/// the controllers the extraction evaluates (Linear and Bezier Float, On/Off), each parameter's export fallback
/// otherwise, so the build takes what the material editor shows and writes. False for a material of a
/// script version without a parameter table, which is not built from its blocks, and for one the
/// extraction cannot read.
bool nelMaterialParamsAtFileTime(CSceneClass *mtl, NLMTL::CMaterialParams &params);

// The value at the time of the file of a NeL Material parameter that a controller drives, as the extraction
// reads it, the time the export plugin evaluates a material at: a boolean driven by an On/Off controller
// (COnOffController::stateAtFileTime), or an integer, float or percent driven by a Linear or Bezier Float
// controller (CControlKeyFramerBase::floatValue; an integer is the nearest one). Where the file does not give
// the value at its time, PIPELINE::MAX::BUILTIN::EValueAtTime is thrown. The flags derived
// from the shader type are not evaluated: their stored animation is not kept in step with the
// shader type in the files, and the exporter does not build from them. False for any other
// parameter or controller (the extraction then uses the parameter's export fallback).
bool nelControllerValueAtFileTime(NLMTL::TParamId id, CSceneClass *controller, NLMTL::CParamValue &value);

// The texmap fields of one texmap object as a texture slot of a NeL material reads them (kind,
// name, files, placement, crop, tracks; the slot's enable and texgen flags are left as they are).
// NULL gives an empty slot. A coordinate of the placement that a controller drives is taken at its value at
// the time of the file where the controller is a Linear Float or Bezier Float one (what the export plugin bakes
// for a file it exports at that time): in a file saved at tick 0 from the keys of its track by the build
// (NLMTL::placementAtFileTime), else read into the slot, its track marked as such (CParamTrack::AtTime); read into
// the slot where it has no track or no key; it stays at its default otherwise. slot.Facts names both
// kinds and the settings of the placement the export does not read. Who holds the map (slot.Facts.MapHolder) is
// not known to this function: extractNelMaterial sets it from the Standard material under the NeL Material.
void extractTexMapObject(CSceneClass *texmap, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages);

// The same from the material's decoded ParamBlock2 blocks (reference order) and script version;
// the name is left empty.
bool extractNelMaterialBlocks(const std::vector<SPB2Block> &blocks, uint32 version, NLMTL::CMaterialParams &params,
    std::vector<std::string> &messages);

// Positional id of a NeL Material parameter in the material's own script version; 0xffff for a
// parameter the version does not have and for a version without a parameter table.
uint16 nelParamIdFor(CSceneClass *mtl, NLMTL::TParamId id);

} /* namespace MATBUILD */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_BUILD_H */

/* end of file */
