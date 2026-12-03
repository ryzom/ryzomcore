// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2015  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// Author: Jan BOON (Kaetemi) <jan.boon@kaetemi.be>

#include <nel/misc/types_nl.h>
#include "assimp_shape.h"

#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/Importer.hpp>

#define NL_NODE_INTERNAL_TYPE aiNode
#define NL_SCENE_INTERNAL_TYPE aiScene
#include "scene_context.h"

#include <nel/misc/debug.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

#include <nel/3d/mesh.h>
#include <nel/3d/texture_file.h>

using namespace std;
using namespace NLMISC;
using namespace NL3D;

// http://assimp.sourceforge.net/lib_html/materials.html

inline CRGBA convColor(const aiColor3D &ac, uint8 a = 255)
{
	return CRGBA(ac.r * 255.99f, ac.g * 255.99f, ac.b * 255.99f);
}

inline CRGBA convColor(const aiColor4D &ac)
{
	return CRGBA(ac.r * 255.99f, ac.g * 255.99f, ac.b * 255.99f, ac.a * 255.99f);
}

void assimpMaterial(NL3D::CMaterial &mat, CMeshUtilsContext &context, const aiMaterial *am)
{
	aiString amname;
	if (am->Get(AI_MATKEY_NAME, amname) != aiReturn_SUCCESS)
		amname = "";

	mat.initLighted();
	mat.setShader(CMaterial::Normal);

	int i;
	float f;
	aiColor3D c3;
	aiColor4D c4;

	if (am->Get(AI_MATKEY_TWOSIDED, i) == aiReturn_SUCCESS)
		mat.setDoubleSided(i != 0);

	if (am->Get(AI_MATKEY_BLEND_FUNC, i) == aiReturn_SUCCESS) switch ((aiBlendMode)i)
	{
	case aiBlendMode_Default:
		mat.setSrcBlend(CMaterial::srcalpha);
		mat.setDstBlend(CMaterial::invsrcalpha);
		break;
	case aiBlendMode_Additive:
		mat.setSrcBlend(CMaterial::one);
		mat.setDstBlend(CMaterial::one);
		break;
	}

	// Colors follow GL convention
	// "While the ambient, diffuse, specular and emission
	// "material parameters all have alpha components, only the diffuse"
	// "alpha component is used in the lighting computation."
	if (am->Get(AI_MATKEY_COLOR_DIFFUSE, c3) == aiReturn_SUCCESS)
		mat.setDiffuse(convColor(c3));

	if (am->Get(AI_MATKEY_OPACITY, f) == aiReturn_SUCCESS)
		mat.setOpacity(f * 255.99f);

	if (am->Get(AI_MATKEY_COLOR_AMBIENT, c3) == aiReturn_SUCCESS)
		mat.setAmbient(convColor(c3));

	if (am->Get(AI_MATKEY_SHININESS, f) == aiReturn_SUCCESS)
		mat.setShininess(f); // (float)pow(2.0, f * 10.0) * 4.f;

	if (am->Get(AI_MATKEY_COLOR_SPECULAR, c3) == aiReturn_SUCCESS)
		mat.setSpecular(convColor(c3));

	if (am->Get(AI_MATKEY_SHININESS_STRENGTH, f) == aiReturn_SUCCESS)
		mat.setSpecular(CRGBAF(mat.getSpecular()) * f);
	else
		mat.setSpecular(NLMISC::CRGBA::Black);

	if (am->Get(AI_MATKEY_COLOR_EMISSIVE, c3) == aiReturn_SUCCESS)
		mat.setEmissive(convColor(c3));

	// Textures
	unsigned int texCount = am->GetTextureCount(aiTextureType_DIFFUSE);
	if (texCount > IDRV_MAT_MAXTEXTURES)
	{
		tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
			"Material '%s' has more than %i textures (%i textures found)", amname.C_Str(), IDRV_MAT_MAXTEXTURES, texCount);
		texCount = IDRV_MAT_MAXTEXTURES;
	}
	
	for (unsigned int ti = 0; ti < texCount; ++ti)
	{
		// GetTexture writes only what the material has (a glTF material has no texture operation), and
		// one mapping mode per axis
		aiString path;
		aiTextureMapping mapping = aiTextureMapping_UV;
		unsigned int uvindex = 0;
		float blend = 1.0f; // Partially supported
		aiTextureOp op = aiTextureOp_Multiply;
		aiTextureMapMode mapmode[3] = { aiTextureMapMode_Wrap, aiTextureMapMode_Wrap, aiTextureMapMode_Wrap };
		if (am->GetTexture(aiTextureType_DIFFUSE, ti, &path, &mapping, &uvindex, &blend, &op, mapmode) != aiReturn_SUCCESS)
		{
			tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
				"Failed to get texture %i in material '%s'", ti, amname.C_Str());
			break;
		}

		std::string fileName = CFile::getFilename(CPath::standardizePath(path.C_Str(), false));
		// the texture folders of the project configuration the import applied; a caller that read it
		// itself (CMeshUtilsSettings::ProjectConfiguration off) looks its textures up itself
		if (context.Settings.ProjectConfiguration && CPath::lookup(fileName, false, false, false).empty())
		{
			tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(), 
				"Texture '%s' referenced in material '%s' but not found in the database search paths", fileName.c_str(), amname.C_Str());
		}

		// NeL supports bitmap and cubemap, but we import only basic bitmap here. Cubemap can be inserted from the mesh editor tool
		// NeL also has fancy multi-bitmap thing to switch between summer and winter and so on. Same story
		CSmartPtr<CTextureFile> tex = new CTextureFile();
		tex->setFileName(fileName);
		// mapmode[0] is the mode of U (AI_MATKEY_MAPPINGMODE_U, a glTF sampler's wrapS), mapmode[1] the one of V
		// (AI_MATKEY_MAPPINGMODE_V, wrapT)
		tex->setWrapS(mapmode[0] == aiTextureMapMode_Clamp ? ITexture::Clamp : ITexture::Repeat);
		tex->setWrapT(mapmode[1] == aiTextureMapMode_Clamp ? ITexture::Clamp : ITexture::Repeat);
		mat.setTexture(ti, tex);

		// TODO uvindex for uv routing (probably necessary during shape import - if so also need to also ask the uv channel in the editor and store in meta)

		// TODO aiTextureMapping texcoordgen if useful to import

		mat.texEnvArg0Alpha(ti, CMaterial::Texture, CMaterial::SrcAlpha);
		mat.texEnvArg0RGB(ti, CMaterial::Texture, CMaterial::SrcColor);
		mat.texEnvArg1Alpha(ti, ti == 0 ? CMaterial::Diffuse : CMaterial::Previous, CMaterial::SrcAlpha);
		mat.texEnvArg1RGB(ti, ti == 0 ? CMaterial::Diffuse : CMaterial::Previous, CMaterial::SrcColor);
		switch (op)
		{
		case aiTextureOp_Multiply:
		default:
			mat.texEnvOpAlpha(ti, CMaterial::Modulate);
			mat.texEnvOpRGB(ti, CMaterial::Modulate);
			break;
		case aiTextureOp_Add:
			mat.texEnvOpAlpha(ti, CMaterial::Add);
			mat.texEnvOpRGB(ti, CMaterial::Add);
			break;
		case aiTextureOp_Subtract:
			mat.texEnvArg0Alpha(ti, CMaterial::Texture, CMaterial::InvSrcAlpha);
			mat.texEnvArg0RGB(ti, CMaterial::Texture, CMaterial::InvSrcColor);
			mat.texEnvOpAlpha(ti, CMaterial::Add);
			mat.texEnvOpRGB(ti, CMaterial::Add);
			break;
		case aiTextureOp_SignedAdd:
			mat.texEnvOpAlpha(ti, CMaterial::AddSigned);
			mat.texEnvOpRGB(ti, CMaterial::AddSigned);
			break;
		}
	}
}

CSmartPtr<CMaterial> assimpMaterial(CMeshUtilsContext &context, const aiMaterial *am)
{
	CSmartPtr<CMaterial> matp = new CMaterial();
	CMaterial &mat = *matp;
	assimpMaterial(mat, context, am);
	return matp;
}

// The caller's hook decides the material bound to a name
static void hookMaterial(CMeshUtilsContext &context, const CMeshUtilsMaterial &info, const char *name)
{
	if (context.Settings.MaterialHook)
		context.Settings.MaterialHook->bindMaterial(info, *context.Materials[name]);
}

// The entry of a map whose name differs from name only by letter case, empty when none (for the hint of a
// material that a sidecar does not bind)
static std::string caseVariantOf(const TMaterialMap &materials, const std::string &name)
{
	const std::string lower = toLowerAscii(name);
	for (TMaterialMap::const_iterator it = materials.begin(); it != materials.end(); ++it)
		if (it->first != name && toLowerAscii(it->first) == lower)
			return it->first;
	return std::string();
}

void assimpMaterials(CMeshUtilsContext &context)
{
	// Names bind exactly as written (material_sidecar.h): materials whose names differ only by letter case
	// are two materials
	set<std::string> materialNames;
	// For the caller's material list: the first index of each name
	map<std::string, uint> firstIndex;

	const aiScene *scene = context.InternalScene;
	const std::vector<CModelFileMaterial> &fileMaterials = context.ModelExtras.Materials;
	context.MaterialInfo.clear();
	context.MaterialInfo.resize(scene->mNumMaterials);
	context.IndexMaterials.clear();
	context.IndexMaterials.resize(scene->mNumMaterials);
	for (unsigned int mi = 0; mi < scene->mNumMaterials; ++mi)
	{
		const aiMaterial *am = scene->mMaterials[mi];
		CMeshUtilsMaterial &info = context.MaterialInfo[mi];
		info.Index = mi;
		// the material of a glTF file that scene material mi is (mapModelFileMaterials)
		info.FileIndex = mi < context.ModelFileMaterialIndex.size() ? context.ModelFileMaterialIndex[mi] : -1;
		const CSmartPtr<CMaterial> fileMaterial = info.FileIndex >= 0 && (size_t)info.FileIndex < fileMaterials.size() ? fileMaterials[info.FileIndex].Built : CSmartPtr<CMaterial>();
		info.InModelFile = fileMaterial != NULL;

		aiString amname;
		if (am->Get(AI_MATKEY_NAME, amname) != aiReturn_SUCCESS)
		{
			info.HasName = false;
			info.Binding = MeshUtilsMaterialUnnamed;
			tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
				"Material has no name");
			// the model file binds its own data by the place of the material: a name is not needed
			if (fileMaterial)
			{
				info.Source = MeshUtilsSourceModelFile;
				context.IndexMaterials[mi] = fileMaterial;
			}
			continue;
		}
		info.HasName = true;
		info.Name = amname.C_Str();
		const bool inSidecar = context.SidecarMaterials.find(amname.C_Str()) != context.SidecarMaterials.end();
		const bool inLibrary = context.LibraryMaterials.find(amname.C_Str()) != context.LibraryMaterials.end();
		info.InModelSidecar = inSidecar;
		const TMeshUtilsMaterialSource source = meshUtilsMaterialSource(inSidecar, fileMaterial != NULL, inLibrary);
		if (inSidecar && fileMaterial)
			tellSidecarProblem(context.ToolLogger, context.Settings.SourceFilePath, false,
			    NLMISC::toString("Material %u '%s' has NeL data both in the model's sidecar and in the model file: the sidecar's entry is used", mi,
			        amname.C_Str()),
			    &context.BuildMessages);
		bool duplicate = false;
		{
			map<std::string, uint>::iterator first = firstIndex.find(amname.C_Str());
			if (first != firstIndex.end())
			{
				duplicate = true;
				info.Binding = MeshUtilsMaterialDuplicate;
				info.DuplicateOf = (sint)first->second;
			}
			else
			{
				firstIndex[amname.C_Str()] = mi;
			}
		}

		if (materialNames.find(amname.C_Str()) != materialNames.end())
		{
			tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
				"Material name '%s' used more than once", amname.C_Str());
			// Its own data in the model file is bound by its place; else its slots share the material of the
			// first one of the name (what a sidecar or a library gives the name included)
			if (source == MeshUtilsSourceModelFile)
			{
				info.Source = MeshUtilsSourceModelFile;
				context.IndexMaterials[mi] = fileMaterial;
			}
			else
			{
				info.Source = info.DuplicateOf >= 0 ? context.MaterialInfo[info.DuplicateOf].Source : MeshUtilsSourceConversion;
				context.IndexMaterials[mi] = context.Materials[amname.C_Str()];
			}
			continue;
		}

		info.Source = source;
		CSmartPtr<CMaterial> material;
		switch (source)
		{
		case MeshUtilsSourceModelSidecar:
			nlinfo("Material '%s' bound from the model's sidecar", amname.C_Str());
			material = context.SidecarMaterials[amname.C_Str()];
			break;
		case MeshUtilsSourceModelFile:
			nlinfo("Material '%s' bound from its own extras in the model file", amname.C_Str());
			material = fileMaterial;
			break;
		case MeshUtilsSourceLibrary:
			nlinfo("Material '%s' bound from a materials library", amname.C_Str());
			material = context.LibraryMaterials[amname.C_Str()];
			break;
		default:
			if (!context.LibraryMaterials.empty() || !context.SidecarMaterials.empty())
			{
				std::string variant = caseVariantOf(context.SidecarMaterials, amname.C_Str());
				if (variant.empty())
					variant = caseVariantOf(context.LibraryMaterials, amname.C_Str());
				if (variant.empty())
					tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
					    "Material '%s' not found in materials sidecar(s); falling back to source material conversion", amname.C_Str());
				else
					tellSidecarProblem(context.ToolLogger, context.Settings.SourceFilePath, false,
					    toString("Material %u '%s' is not found in the materials sidecars, which have '%s': names bind exactly as written, so it is converted from "
					             "the source material; write the name with the same letter case in both",
					        mi, amname.C_Str(), variant.c_str()),
					    &context.BuildMessages);
			}
			material = assimpMaterial(context, am);
			break;
		}

		materialNames.insert(amname.C_Str());
		context.Materials[amname.C_Str()] = material;
		context.IndexMaterials[mi] = material;
		if (!duplicate)
		{
			if (source == MeshUtilsSourceConversion)
				info.Binding = MeshUtilsMaterialFallback;
			else if (source == MeshUtilsSourceModelFile)
				info.Binding = MeshUtilsMaterialModelFile;
			else
				info.Binding = MeshUtilsMaterialSidecar;
			hookMaterial(context, info, amname.C_Str());
		}
	}
}

/* end of file */
