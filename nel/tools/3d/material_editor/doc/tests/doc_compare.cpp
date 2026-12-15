/**
 * \file doc_compare.cpp
 * \brief See doc_compare.h.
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

#include "doc_compare.h"

#include <nel/misc/common.h>
#include <nel/misc/matrix.h>
#include <nel/misc/path.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/polygon.h>
#include <nel/misc/vector_2f.h>
#include <nel/3d/animation.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/track.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/zone.h>

#include <algorithm>
#include <memory>
#include <set>
#include <typeinfo>

#include "doc/document.h"
#include "doc_test_util.h"

#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_script_json.h"

#ifdef NL_MTLED_WITH_MAX
#include "doc/backend_max.h"
#endif
#ifdef NL_MTLED_WITH_ASSIMP
#include "doc/backend_assimp.h"
#endif

using namespace NLMTLDOC;

namespace MTLEDTEST {

namespace {

const char *const s_None = "(none)";

uint64 fnv(const void *data, size_t size, uint64 h = 1469598103934665603ULL)
{
	const uint8 *p = (const uint8 *)data;
	for (size_t i = 0; i < size; ++i)
	{
		h ^= p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

std::string hex(uint64 h)
{
	return NLMISC::toString("%016" NL_I64 "x", h);
}

void put(TDocFacts &facts, const char *aspect, const std::string &subject, const std::string &value)
{
	facts[std::string(aspect) + " " + subject] = value;
}

/// A number as the facts write it: four decimals, so that a rounding of the last bit compares equal, and no "-0"
std::string num(float f)
{
	std::string s = NLMISC::toString("%.4f", f);
	if (s == "-0.0000")
		s = "0.0000";
	return s;
}

std::string matrixText(const NLMISC::CMatrix &m)
{
	float v[16];
	m.get(v);
	std::string out;
	for (uint i = 0; i < 16; ++i)
	{
		// (the last row of a NeL matrix is 0 0 0 1)
		if (i % 4 == 3)
			continue;
		out += (out.empty() ? "" : " ") + num(v[i]);
	}
	return out;
}

/// The vertices of a buffer: count, format, and a hash of each value of the vertices (the positions, the normals, each set of
/// texture coordinates, the colors, the skin weights and matrices...), each by its bits
std::string vertexText(const NL3D::CVertexBuffer &vb)
{
	static const char *const s_Values[NL3D::CVertexBuffer::NumValue] = { "pos", "normal", "uv0", "uv1", "uv2", "uv3", "uv4", "uv5", "uv6", "uv7", "color",
		"specular", "weight", "palette", "fog", "tangent" };
	std::string out = NLMISC::toString("v=%u fmt=%x", (uint)vb.getNumVertices(), (uint)vb.getVertexFormat());
	if (vb.getVertexFormat() & (NL3D::CVertexBuffer::PrimaryColorFlag | NL3D::CVertexBuffer::SecondaryColorFlag))
		out += NLMISC::toString(" colors=%d", (int)vb.getVertexColorFormat());
	if (!vb.getNumVertices())
		return out;
	NL3D::CVertexBufferRead read;
	vb.lock(read);
	for (uint v = 0; v < NL3D::CVertexBuffer::NumValue; ++v)
	{
		if (!(vb.getVertexFormat() & (1 << v)))
			continue;
		const uint size = NL3D::CVertexBuffer::SizeType[vb.getValueType(v)];
		uint64 h = 1469598103934665603ULL;
		for (uint i = 0; i < vb.getNumVertices(); ++i)
			h = fnv(read.getValueEx((NL3D::CVertexBuffer::TValue)v, i), size, h);
		out += std::string(" ") + s_Values[v] + "=" + hex(h);
	}
	return out;
}

/// The skin of a mesh: the bones it names and, where it keeps them besides its vertices, the weights of each vertex
std::string skinText(const std::vector<std::string> &bones, const std::vector<NL3D::CMesh::CSkinWeight> &weights)
{
	if (bones.empty() && weights.empty())
		return std::string();
	uint64 h = 1469598103934665603ULL;
	for (const std::string &bone : bones)
		h = fnv(bone.c_str(), bone.size() + 1, h);
	std::string out = NLMISC::toString(" bones=%u:", (uint)bones.size()) + hex(h);
	if (!weights.empty())
	{
		h = 1469598103934665603ULL;
		for (const NL3D::CMesh::CSkinWeight &w : weights)
		{
			h = fnv(w.MatrixId, sizeof(w.MatrixId), h);
			h = fnv(w.Weights, sizeof(w.Weights), h);
		}
		out += NLMISC::toString(" skin=%u:", (uint)weights.size()) + hex(h);
	}
	return out;
}

std::string indexText(const NL3D::CIndexBuffer &ib)
{
	NL3D::CIndexBufferRead read;
	ib.lock(read);
	const size_t size = ib.getNumIndexes() * (ib.getFormat() == NL3D::CIndexBuffer::Indices16 ? 2 : 4);
	return NLMISC::toString("%u:", (uint)ib.getNumIndexes()) + (size ? hex(fnv(read.getPtr(), size)) : std::string("0"));
}

std::string programText(NL3D::IMeshVertexProgram *program)
{
	if (!program)
		return "vp=none";
	if (NL3D::CMeshVPWindTree *wind = dynamic_cast<NL3D::CMeshVPWindTree *>(program))
	{
		std::string out = "vp=windtree";
		for (uint l = 0; l < NL3D::CMeshVPWindTree::HrcDepth; ++l)
			out += " " + num(wind->Frequency[l]) + "/" + num(wind->FrequencyWindFactor[l]) + "/" + num(wind->PowerXY[l]) + "/" + num(wind->PowerZ[l]) + "/"
			    + num(wind->Bias[l]);
		out += wind->SpecularLighting ? " spec" : "";
		return out;
	}
	return std::string("vp=") + typeid(*program).name();
}

std::string geomText(NL3D::IMeshGeom *geom)
{
	if (!geom)
		return s_None;
	if (NL3D::CMeshGeom *mesh = dynamic_cast<NL3D::CMeshGeom *>(geom))
	{
		// (the weights of a mesh are values of its vertices)
		std::string out = "mesh " + vertexText(mesh->getVertexBuffer()) + skinText(mesh->getBonesName(), std::vector<NL3D::CMesh::CSkinWeight>());
		for (uint b = 0; b < mesh->getNbMatrixBlock(); ++b)
			for (uint p = 0; p < mesh->getNbRdrPass(b); ++p)
				out += NLMISC::toString(" [%u.%u m%u ", b, p, (uint)mesh->getRdrPassMaterial(b, p)) + indexText(mesh->getRdrPassPrimitiveBlock(b, p)) + "]";
		return out + " " + programText(mesh->getMeshVertexProgram());
	}
	if (NL3D::CMeshMRMGeom *mrm = dynamic_cast<NL3D::CMeshMRMGeom *>(geom))
	{
		std::string out = "mrm " + vertexText(mrm->getVertexBuffer()) + skinText(mrm->getBonesName(), mrm->getSkinWeights()) + NLMISC::toString(" lods=%u", mrm->getNbLod());
		for (uint l = 0; l < mrm->getNbLod(); ++l)
			for (uint p = 0; p < mrm->getNbRdrPass(l); ++p)
				out += NLMISC::toString(" [%u.%u m%u ", l, p, (uint)mrm->getRdrPassMaterial(l, p)) + indexText(mrm->getRdrPassPrimitiveBlock(l, p)) + "]";
		return out + " " + programText(mrm->getMeshVertexProgram());
	}
	if (NL3D::CMeshMRMSkinnedGeom *skinned = dynamic_cast<NL3D::CMeshMRMSkinnedGeom *>(geom))
	{
		NL3D::CVertexBuffer vb;
		skinned->getVertexBuffer(vb);
		std::vector<NL3D::CMesh::CSkinWeight> weights;
		skinned->getSkinWeights(weights);
		std::string out = "mrm_skinned " + vertexText(vb) + skinText(skinned->getBonesName(), weights) + NLMISC::toString(" lods=%u", skinned->getNbLod());
		for (uint l = 0; l < skinned->getNbLod(); ++l)
			for (uint p = 0; p < skinned->getNbRdrPass(l); ++p)
			{
				NL3D::CIndexBuffer ib;
				skinned->getRdrPassPrimitiveBlock(l, p, ib);
				out += NLMISC::toString(" [%u.%u m%u ", l, p, (uint)skinned->getRdrPassMaterial(l, p)) + indexText(ib) + "]";
			}
		return out;
	}
	return std::string("geom ") + typeid(*geom).name();
}

/// The geometry of a shape: of each slot of a multi-LOD shape, else of the shape
std::string shapeGeometry(NL3D::IShape *shape)
{
	if (!shape)
		return s_None;
	if (NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
	{
		std::string out = NLMISC::toString("multi_lod slots=%u", multi->getNumSlotMesh());
		for (uint s = 0; s < multi->getNumSlotMesh(); ++s)
		{
			bool coarse = false;
			NL3D::IMeshGeom *geom = multi->getSlotMesh(s, coarse);
			out += NLMISC::toString(" {%u%s: ", s, coarse ? " coarse" : "") + geomText(geom) + "}";
		}
		return out;
	}
	if (NL3D::CMesh *mesh = dynamic_cast<NL3D::CMesh *>(shape))
		return geomText(const_cast<NL3D::CMeshGeom *>(&mesh->getMeshGeom()));
	if (NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return geomText(const_cast<NL3D::CMeshMRMGeom *>(&mrm->getMeshGeom()));
	if (NL3D::CMeshMRMSkinned *skinned = dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
		return geomText(const_cast<NL3D::CMeshMRMSkinnedGeom *>(&skinned->getMeshGeom()));
	// (a water, a flare, a remanence: the class; what it draws is in its material, which the document builds)
	if (dynamic_cast<NL3D::CWaterShape *>(shape))
		return "water";
	if (dynamic_cast<NL3D::CFlareShape *>(shape))
		return "flare";
	if (dynamic_cast<NL3D::CSegRemanenceShape *>(shape))
		return "remanence";
	return std::string("shape ") + typeid(*shape).name();
}

std::string colorText(NLMISC::CRGBA c)
{
	return NLMISC::toString("%02x%02x%02x%02x", c.R, c.G, c.B, c.A);
}

/// What a texture is: its class and the files it reads, in lower case
std::string textureText(NL3D::ITexture *texture)
{
	if (!texture)
		return s_None;
	if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
		return "file " + NLMISC::toLowerAscii(file->getFileName());
	if (NL3D::CTextureMultiFile *multi = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
	{
		std::string out = "multi";
		for (uint i = 0; i < multi->getNumFileName(); ++i)
			out += " " + NLMISC::toLowerAscii(multi->getFileName(i));
		return out;
	}
	if (NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		std::string out = "cube";
		for (uint f = 0; f < 6; ++f)
			out += " " + textureText(cube->getTexture((NL3D::CTextureCube::TFace)f));
		return out;
	}
	return typeid(*texture).name();
}

/// A material as the document builds it, with its textures as the exporters name them: what it draws, a fact a field
/// ("<subject> <field>")
void putMaterial(TDocFacts &facts, const std::string &subject, CDocument &document, TNodeId id)
{
	const char *const aspect = DocAspect::ShapeMaterial;
	if (id == NoNode)
	{
		put(facts, aspect, subject, s_None);
		return;
	}
	NL3D::CMaterial material;
	QString error;
	if (!document.buildMaterial(id, TexturesAsExported, material, &error))
	{
		put(facts, aspect, subject, "not built: " + toUtf8(error));
		return;
	}
	put(facts, aspect, subject + " shader", NLMISC::toString("%d flags=%x", (int)material.getShader(), (uint)material.getFlags()));
	put(facts, aspect, subject + " blend",
	    NLMISC::toString("%d %d/%d alpha_test=%s z=%d/%s", material.getBlend() ? 1 : 0, (int)material.getSrcBlend(), (int)material.getDstBlend(),
	        num(material.getAlphaTestThreshold()).c_str(), (int)material.getZFunc(), num(material.getZBias()).c_str()));
	put(facts, aspect, subject + " colors",
	    colorText(material.getDiffuse()) + " " + colorText(material.getAmbient()) + " " + colorText(material.getSpecular()) + " "
	        + colorText(material.getEmissive()) + " " + num(material.getShininess()) + " " + colorText(material.getColor()));
	for (uint s = 0; s < NL3D::IDRV_MAT_MAXTEXTURES; ++s)
	{
		NL3D::ITexture *texture = material.getTexture((uint8)s);
		std::string stage = textureText(texture);
		if (texture)
		{
			// (the texture environment is of the Normal and UserColor shaders alone)
			if (material.getShader() == NL3D::CMaterial::Normal || material.getShader() == NL3D::CMaterial::UserColor)
				stage += NLMISC::toString(" env=%x", material.getTexEnvMode(s));
			stage += NLMISC::toString(" gen=%d/%d", material.getTexCoordGen(s) ? 1 : 0, (int)material.getTexCoordGenMode(s));
			if (material.isUserTexMatEnabled(s))
				stage += " texmat=" + matrixText(material.getUserTexMat(s));
		}
		put(facts, aspect, subject + NLMISC::toString(" stage%u", s), stage);
	}
	NLMISC::CMemStream stream(false);
	material.serial(stream);
	put(facts, aspect, subject + " serial", hex(fnv(stream.buffer(), (size_t)stream.length())));
}

std::string vector2Text(const NLMISC::CVector2f &v)
{
	return num(v.x) + "," + num(v.y);
}

/// A water shape as the view draws it: the water its material builds (CDocument::buildWaterShape, with its textures as the exporters
/// name them), else the shape as the document holds it. A fact a field ("<subject> <field>"), the outline and the whole shape hashed by
/// their bits; and the material it is built of
void putWater(TDocFacts &facts, const std::string &subject, CDocument &document, int shape)
{
	const char *const aspect = DocAspect::ShapeWater;
	NLMISC::CSmartPtr<NL3D::IShape> drawn = document.shapes()[shape].Shape;
	const TNodeId material = document.waterMaterial(shape);
	put(facts, DocAspect::ShapeWaterMaterial, subject, material != NoNode ? toUtf8(document.node(material)->name()) : std::string("-"));
	if (material != NoNode)
	{
		QString error;
		if (!document.buildWaterShape(shape, TexturesAsExported, drawn, &error))
		{
			put(facts, aspect, subject + " built", "not built: " + toUtf8(error));
			return;
		}
	}
	NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>(drawn.getPtr());
	if (!water)
	{
		put(facts, aspect, subject + " built", s_None);
		return;
	}
	put(facts, aspect, subject + " maps",
	    "env=" + textureText(water->getEnvMap(0)) + " | " + textureText(water->getEnvMap(1)) + " height=" + textureText(water->getHeightMap(0)) + " | "
	        + textureText(water->getHeightMap(1)) + " color=" + textureText(water->getColorMap())
	        + NLMISC::toString(" scene_env=%d%d", water->getUseSceneWaterEnvMap(0) ? 1 : 0, water->getUseSceneWaterEnvMap(1) ? 1 : 0));
	put(facts, aspect, subject + " waves",
	    "scale=" + vector2Text(water->getHeightMapScale(0)) + " | " + vector2Text(water->getHeightMapScale(1)) + " speed=" + vector2Text(water->getHeightMapSpeed(0))
	        + " | " + vector2Text(water->getHeightMapSpeed(1)) + " factor=" + num(water->getWaveHeightFactor())
	        + NLMISC::toString(" pool=%u", water->getWaterPoolID()) + " transition=" + num(water->getTransitionRatio()));
	NLMISC::CVector2f column0, column1, position;
	water->getColorMapMat(column0, column1, position);
	put(facts, aspect, subject + " color_map", vector2Text(column0) + " " + vector2Text(column1) + " " + vector2Text(position));
	put(facts, aspect, subject + " flags",
	    NLMISC::toString("lightmap=%d splash=%d reflection=%d env_calc=%d fresnel=", water->isLightMappingEnabled() ? 1 : 0, water->isSplashEnabled() ? 1 : 0,
	        water->isRealtimeReflectionEnabled() ? 1 : 0, water->isEnvMapCalcReflectivityEnabled() ? 1 : 0)
	        + num(water->getReflectivityFresnelBias()) + "/" + num(water->getReflectivityFresnelScale()) + "/" + num(water->getReflectivityFresnelPower()));
	const std::vector<NLMISC::CVector2f> &points = water->getShape().Vertices;
	put(facts, aspect, subject + " outline",
	    NLMISC::toString("%u:", (uint)points.size()) + (points.empty() ? std::string("0") : hex(fnv(&points[0], points.size() * sizeof(NLMISC::CVector2f)))));
	NLMISC::CMemStream stream(false);
	NL3D::CShapeStream bytes(water);
	bytes.serial(stream);
	put(facts, aspect, subject + " serial", hex(fnv(stream.buffer(), (size_t)stream.length())));
}

std::string helperBits(uint32 mask)
{
	static const struct
	{
		uint32 Bit;
		const char *Name;
	} s_Bits[] = { { SceneHelperCamera, "camera" }, { SceneHelperDummy, "dummy" }, { SceneHelperTarget, "target" }, { SceneHelperBone, "bone" },
		{ SceneHelperBoneRoot, "bone_root" }, { SceneHelperBoneScale, "bone_scale" }, { SceneHelperPivot, "pivot" }, { SceneHelperInstance, "instance" },
		{ SceneHelperParticles, "particles" }, { SceneHelperLigo, "ligo" }, { SceneHelperLodLevel, "lod_level" } };
	std::string out;
	for (const auto &b : s_Bits)
		if (mask & b.Bit)
			out += (out.empty() ? "" : "|") + std::string(b.Name);
	return out.empty() ? std::string("-") : out;
}

std::string exportBits(uint32 mask)
{
	std::string out;
	for (const char *name : sceneExportNames(mask))
		out += (out.empty() ? "" : "|") + std::string(name);
	return out.empty() ? std::string("-") : out;
}

/// The members of a JSON object as facts, the members of an object in it each a fact of its own ("<at>.<member>")
void putJson(TDocFacts &facts, const char *aspect, const std::string &at, const NLGLTF::CJsonValue &value)
{
	if (!value.isObject())
	{
		std::string text;
		value.write(text);
		put(facts, aspect, at, text);
		return;
	}
	for (const std::pair<std::string, NLGLTF::CJsonValue *> &m : value.members())
		putJson(facts, aspect, at + "." + m.first, *m.second);
}

} // namespace

TDocFacts documentFacts(CDocument &document)
{
	TDocFacts facts;
	// the names of the nodes, the second of a name numbered
	std::map<TSceneNodeId, std::string> nameOf;
	{
		std::map<std::string, uint> seen;
		for (TSceneNodeId id : document.sceneNodeIds())
		{
			const std::string name = toUtf8(document.sceneNode(id)->Name);
			const uint n = ++seen[name];
			nameOf[id] = n > 1 ? NLMISC::toString("%s#%u", name.c_str(), n) : name;
		}
	}
	const auto nodeName = [&nameOf](TSceneNodeId id) { return id == NoSceneNode ? std::string(s_None) : (nameOf.count(id) ? nameOf[id] : NLMISC::toString("#%u", id)); };
	const auto materialName = [&document](TNodeId id) {
		const CMaterialNode *m = id != NoNode ? document.node(id) : nullptr;
		return m ? toUtf8(m->name()) : std::string(s_None);
	};
	// the names of the shapes, the second of a name numbered
	std::vector<std::string> shapeName(document.shapes().size());
	{
		std::map<std::string, uint> seen;
		for (size_t s = 0; s < document.shapes().size(); ++s)
		{
			const std::string name = toUtf8(document.shapes()[s].Name);
			const uint n = ++seen[name];
			shapeName[s] = n > 1 ? NLMISC::toString("%s#%u", name.c_str(), n) : name;
		}
	}

	for (TSceneNodeId id : document.sceneNodeIds())
	{
		const SSceneNode &n = *document.sceneNode(id);
		const std::string subject = nodeName(id);
		put(facts, DocAspect::Node, subject,
		    std::string(sceneNodeKindName(n.Kind)) + " class=" + toUtf8(n.ClassName) + " parent=" + nodeName(n.Parent) + (n.Hidden ? " hidden" : ""));
		put(facts, DocAspect::NodeExport, subject, exportBits(n.Export) + (n.InstanceGroup.isEmpty() ? "" : " ig=" + toUtf8(n.InstanceGroup)));
		put(facts, DocAspect::NodeText, subject, toUtf8(n.ExportText));
		put(facts, DocAspect::NodeLod, subject, n.LodOf == NoSceneNode ? std::string("-") : NLMISC::toString("%u of ", n.Lod) + nodeName(n.LodOf));
		put(facts, DocAspect::NodeHelpers, subject,
		    helperBits(n.Helpers) + " problems=" + helperBits(n.HelperProblems) + (n.FileLight ? " file_light" : "")
		        + (n.HelperProblem.isEmpty() ? "" : " why=" + toUtf8(n.HelperProblem)));
		std::string shapes;
		for (int s : n.Shapes)
			shapes += (shapes.empty() ? "" : ", ") + (s >= 0 && (size_t)s < shapeName.size() ? shapeName[s] : NLMISC::toString("#%d", s));
		put(facts, DocAspect::NodeShapes, subject, shapes.empty() ? std::string("-") : shapes);
		std::string materials;
		for (TNodeId m : n.materials())
			materials += (materials.empty() ? "" : ", ") + materialName(m);
		put(facts, DocAspect::NodeMaterials, subject, materials.empty() ? std::string("-") : materials);
		put(facts, DocAspect::NodeAssign, subject, n.TakesMaterial ? std::string("takes") : "no: " + toUtf8(n.MaterialUnavailable));
		std::string props;
		if (const CNodePropValues *rows = document.nodeProps(id))
			for (NLSCENEPROPS::TNodeProp prop : rows->storedProps())
				props += (props.empty() ? "" : "; ") + std::string(NLSCENEPROPS::nodePropDesc(prop).Key) + "=" + rows->value(prop).toString();
		put(facts, DocAspect::NodeProps, subject, props.empty() ? std::string("-") : props);
	}

	for (const SDocParticleSystem &system : document.particleSystems())
	{
		// whether the view draws it and why not, as the one decision says it
		const SParticleSystemState state = particleSystemState(system);
		put(facts, DocAspect::Particles, nodeName(system.SceneNode),
		    system.Authored + " found=" + NLMISC::toLowerAscii(NLMISC::CFile::getFilename(toUtf8(system.Found.File))) + (system.Found.Shape ? " read" : "")
		        + (state.Drawn ? " drawn" : " not drawn") + (state.Problem.isEmpty() ? "" : " problem=" + toUtf8(state.Problem)) + " at " + matrixText(system.Matrix));
	}
	for (const SProblem &message : document.messages())
		if (message.Source == ProblemLoad && message.Text.startsWith("Node '") && (message.Text.contains("particle system") || message.Text.contains("particle folders")))
			put(facts, DocAspect::ParticleMessages, toUtf8(message.Text), "said");

	for (size_t s = 0; s < document.shapes().size(); ++s)
	{
		const SDocShape &d = document.shapes()[s];
		const std::string subject = shapeName[s];
		put(facts, DocAspect::Shape, subject,
		    std::string(shapeRoleName(d.Role)) + " class=" + toUtf8(d.ClassName) + " node=" + nodeName(document.nodeOfShape((int)s)) + (d.Skinned ? " skinned" : "")
		        + (d.VertexColors ? " vertex_colors" : "") + (d.Shape ? std::string() : " not built: " + toUtf8(d.SkipReason)));
		std::string levels;
		for (const SDocLodLevel &l : d.LodLevels)
			levels += (levels.empty() ? "" : ", ") + nodeName(l.Node) + " " + num(l.DistMax) + (l.Coarse ? " coarse" : "");
		put(facts, DocAspect::ShapeLevels, subject, levels.empty() ? std::string("-") : levels);
		put(facts, DocAspect::ShapeGeometry, subject, shapeGeometry(d.Shape));
		std::string bound;
		for (size_t m = 0; m < d.Materials.size(); ++m)
		{
			bound += (bound.empty() ? "" : ", ") + materialName(d.Materials[m]);
			putMaterial(facts, subject + NLMISC::toString(" [%u]", (uint)m), document, d.Materials[m]);
			if (const CMaterialNode *material = d.Materials[m] != NoNode ? document.node(d.Materials[m]) : nullptr)
			{
				NLGLTF::CJsonValue record;
				NLMTL::scriptParamsToJson(material->params(), record);
				putJson(facts, DocAspect::MaterialParams, materialName(d.Materials[m]), record);
			}
		}
		put(facts, DocAspect::ShapeMaterials, subject, bound.empty() ? std::string("-") : bound);
		if (dynamic_cast<NL3D::CWaterShape *>(d.Shape.getPtr()))
			putWater(facts, subject, document, (int)s);
		put(facts, DocAspect::ShapePlace, subject, matrixText(d.WorldMatrix));
		std::string animation = d.HasAnimation ? "animated" : "-";
		if (d.HasAnimation)
		{
			std::unique_ptr<NL3D::CAnimation> built(document.buildDefaultAnimation((int)s));
			if (built)
			{
				// each track by its name, its class and what it holds (its keys, their times and values, by their bits)
				std::set<std::string> tracks;
				built->getTrackNames(tracks);
				animation += NLMISC::toString(" %u tracks from %s to %s", (uint)tracks.size(), num(built->getBeginTime()).c_str(), num(built->getEndTime()).c_str());
				for (const std::string &t : tracks)
				{
					NL3D::ITrack *track = built->getTrack(built->getIdTrackByName(t));
					NLMISC::CMemStream held(false);
					track->serial(held);
					animation += " " + t + "=" + track->getClassName() + ":" + hex(fnv(held.buffer(), (size_t)held.length()));
				}
			}
			else
			{
				animation += " (none built)";
			}
		}
		if (NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(d.Shape.getPtr()))
		{
			std::string animated;
			for (uint m = 0; m < mesh->getNbMaterial(); ++m)
				if (NL3D::CMaterialBase *a = mesh->getAnimatedMaterial(m))
					animated += NLMISC::toString(" %u=", m) + a->Name;
			if (!animated.empty())
				animation += " materials:" + animated;
			if (mesh->getAutoAnim())
				animation += " auto";
		}
		put(facts, DocAspect::ShapeAnimation, subject, animation);
	}

	for (size_t z = 0; z < document.zones().size(); ++z)
	{
		const SDocZone &zone = document.zones()[z];
		// (every control point of each patch: its corners, its tangents and its interior points)
		uint64 h = 1469598103934665603ULL;
		for (const NL3D::CPatchInfo &p : zone.Patches)
		{
			for (uint v = 0; v < 4; ++v)
				h = fnv(&p.Patch.Vertices[v], sizeof(NLMISC::CVector), h);
			for (uint t = 0; t < 8; ++t)
				h = fnv(&p.Patch.Tangents[t], sizeof(NLMISC::CVector), h);
			for (uint i = 0; i < 4; ++i)
				h = fnv(&p.Patch.Interiors[i], sizeof(NLMISC::CVector), h);
		}
		put(facts, DocAspect::Zone, toUtf8(zone.Name),
		    NLMISC::toString("node=%s id=%d patches=%u%s pos=", nodeName(zone.SceneNode).c_str(), (int)zone.ZoneId, (uint)zone.Patches.size(),
		        zone.Exported ? " exported" : "")
		        + hex(h));
	}
	{
		std::string cells;
		for (const SDocLigoCell &c : document.ligoCells())
			cells += NLMISC::toString("%s(%d,%d,%s,%d)", cells.empty() ? "" : " ", (int)c.X, (int)c.Y, num(c.Z).c_str(), (int)c.Number);
		put(facts, DocAspect::Ligo, "cells", cells.empty() ? std::string("-") : cells);
	}

	put(facts, DocAspect::Scene, "lights not shown", document.lightsNotShown().isEmpty() ? std::string("-") : std::string("said"));
	put(facts, DocAspect::Scene, "pacs not shown", document.pacsPrimitivesNotShown().isEmpty() ? std::string("-") : std::string("said"));
	{
		QString reason;
		std::unique_ptr<ILightmapSceneSource> source = document.lightmapSceneSource(reason);
		put(facts, DocAspect::Scene, "lightmap scene", source ? std::string("given") : "none: " + toUtf8(reason));
	}
	{
		std::string casters;
		for (const SDocZoneCaster &c : document.zoneCasters())
			casters += (casters.empty() ? "" : ", ") + toUtf8(c.Name);
		put(facts, DocAspect::Scene, "zone casters", casters.empty() ? std::string("-") : casters);
	}

#ifdef NL_MTLED_WITH_MAX
	if (const CMaxBackend *max = dynamic_cast<const CMaxBackend *>(document.backend()))
	{
		std::vector<CMaxBackend::SFileLight> lights;
		std::string error;
		if (max->fileLights(lights, error))
			for (const CMaxBackend::SFileLight &l : lights)
				put(facts, DocAspect::Light, nodeName(l.Node),
				    std::string(l.Decoded ? "decoded" : "not decoded") + (l.Realtime ? " realtime" : "") + (l.Lightmapped ? " lightmapped" : "") + (l.Sun ? " sun" : ""));
		std::map<std::string, std::string> markers;
		for (const SSceneHelper &h : max->sceneHelpers())
		{
			std::string &line = markers[nodeName(h.Node)];
			line += (line.empty() ? "" : "; ") + helperBits(h.Kind) + " at " + num(h.Position.x) + " " + num(h.Position.y) + " " + num(h.Position.z)
			    + NLMISC::toString(" links=%u", (uint)h.Links.size()) + (h.Problem ? " problem" : "");
		}
		for (const CMaxBackend::SPacsPrimitive &p : max->pacsPrimitives())
		{
			std::string &line = markers[nodeName(p.Node)];
			line += (line.empty() ? "" : "; ") + std::string("pacs at ") + num(p.Placement.Position.x) + " " + num(p.Placement.Position.y) + " "
			    + num(p.Placement.Position.z);
		}
		for (const auto &m : markers)
			put(facts, DocAspect::Marker, m.first, m.second);
	}
#endif
#ifdef NL_MTLED_WITH_ASSIMP
	if (const CAssimpBackend *assimp = dynamic_cast<const CAssimpBackend *>(document.backend()))
	{
		for (const CMeshUtilsLight &l : assimp->importLights())
			put(facts, DocAspect::Light, l.Name.empty() ? std::string(s_None) : l.Name, NLMISC::toString("import type=%d", (int)l.Type));
	}
#endif
	return facts;
}

std::vector<SDocDifference> compareFacts(const TDocFacts &a, const TDocFacts &b)
{
	std::vector<SDocDifference> out;
	std::set<std::string> keys;
	for (const auto &f : a)
		keys.insert(f.first);
	for (const auto &f : b)
		keys.insert(f.first);
	for (const std::string &key : keys)
	{
		TDocFacts::const_iterator ia = a.find(key), ib = b.find(key);
		const std::string va = ia != a.end() ? ia->second : std::string(s_None);
		const std::string vb = ib != b.end() ? ib->second : std::string(s_None);
		if (ia != a.end() && ib != b.end() && va == vb)
			continue;
		SDocDifference d;
		const std::string::size_type space = key.find(' ');
		d.Aspect = key.substr(0, space);
		d.Subject = space == std::string::npos ? std::string() : key.substr(space + 1);
		d.A = ia != a.end() ? va : std::string("(no such fact)");
		d.B = ib != b.end() ? vb : std::string("(no such fact)");
		out.push_back(d);
	}
	return out;
}

std::vector<SDocDifference> differencesOf(const std::vector<SDocDifference> &differences, const std::vector<std::string> &aspects)
{
	std::vector<SDocDifference> out;
	for (const SDocDifference &d : differences)
		if (std::find(aspects.begin(), aspects.end(), d.Aspect) != aspects.end())
			out.push_back(d);
	return out;
}

std::string differencesText(const std::vector<SDocDifference> &differences, size_t maxLines)
{
	std::string out;
	for (size_t i = 0; i < differences.size() && i < maxLines; ++i)
		out += differences[i].Aspect + " " + differences[i].Subject + ": " + differences[i].A + " | " + differences[i].B + "\n";
	if (differences.size() > maxLines)
		out += NLMISC::toString("(%u more)\n", (uint)(differences.size() - maxLines));
	return out;
}

} // namespace MTLEDTEST
