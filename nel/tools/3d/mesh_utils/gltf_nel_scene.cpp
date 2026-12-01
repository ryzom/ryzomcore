/**
 * \file gltf_nel_scene.cpp
 * \brief See gltf_nel_scene.h. The reconstruction inverts the encoding documented in
 * pipeline_max_export_gltf/gltf_build.cpp (and wiki drafts/nel_gltf_extras.md): original
 * vertex array from nel_vertices, faces scattered back into nel_faces order with corners
 * rebuilt from primitive attributes + nel_vertex_ids, materials from the nel_* extras codec.
 * The shape build then replays exactly what pipeline_max_export_shape's buildShapeForNode does
 * for the mesh path (CMesh / CMeshMRM(Skinned) via the same NL3D calls, optimizeMaterialUsage,
 * animated-material names, auto-anim, dist-max, the CMeshBase v10->v9 version-byte patch and
 * the SerialOldPreferredMemory stream versions) — identical inputs through identical code, so
 * the output .shape is byte-identical to the direct route's on the same host.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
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

#include <nel/misc/types_nl.h>
#include "gltf_nel_scene.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mrm_parameters.h>
#include <nel/3d/shape.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>

#include "../nel_gltf/json_value.h"
#include "../nel_gltf/gltf_material.h"
#include "../nel_gltf/gltf_special_shape.h"
#include "../nel_gltf/shape_export_bytes.h"
#include "../nel_gltf/mesh_shape_build.h"
#include "../nel_gltf/hex_blob.h"

#include "mesh_utils.h"
#include "scene_context.h"

using namespace NLMISC;
using namespace NL3D;
using namespace NLGLTF;

namespace {

// ---------------------------------------------------------------------------------------------
// Document + accessor access (strict to what pipeline_max_export_gltf emits: one buffer with a
// uri, one tightly-packed bufferView per accessor, no accessor byteOffset)

struct SGltfDoc
{
	CJsonValue Json;
	std::vector<uint8> Bin;
	std::string Path;

	bool load(const std::string &path, std::string *err)
	{
		Path = path;
		std::string content;
		{
			CIFile f;
			if (!f.open(path))
			{
				if (err) *err = "cannot open " + path;
				return false;
			}
			content.resize(f.getFileSize());
			if (!content.empty())
				f.serialBuffer((uint8 *)&content[0], (uint)content.size());
		}
		if (!Json.parse(content, err))
			return false;
		const CJsonValue *buffers = Json.get("buffers");
		if (buffers && buffers->size())
		{
			const CJsonValue *buf = buffers->at(0);
			std::string uri = buf->getString("uri", "");
			if (uri.empty())
			{
				if (err) *err = "buffer without uri";
				return false;
			}
			// Tolerate an empty buffer (mesh-less scene, e.g. ig-only or all-skip files):
			// CIFile::open refuses zero-byte files.
			if (buf->getInt("byteLength", 0) > 0)
			{
				std::string binPath = CFile::getPath(path) + uri;
				CIFile f;
				if (!f.open(binPath))
				{
					if (err) *err = "cannot open " + binPath;
					return false;
				}
				Bin.resize(f.getFileSize());
				if (!Bin.empty())
					f.serialBuffer(&Bin[0], (uint)Bin.size());
			}
		}
		return true;
	}

	// Raw accessor payload; validates componentType/type and returns element count.
	const uint8 *accessor(sint idx, int componentType, const char *type, size_t elemBytes,
	                      size_t &count, std::string *err) const
	{
		const CJsonValue *accessors = Json.get("accessors");
		const CJsonValue *views = Json.get("bufferViews");
		const CJsonValue *ac = accessors ? accessors->at((size_t)idx) : NULL;
		if (!ac)
		{
			if (err) *err = "missing accessor";
			return NULL;
		}
		if (ac->getInt("componentType", 0) != componentType || ac->getString("type", "") != type
			|| ac->getInt("byteOffset", 0) != 0)
		{
			if (err) *err = "accessor format mismatch";
			return NULL;
		}
		count = (size_t)ac->getInt("count", 0);
		const CJsonValue *bv = views ? views->at((size_t)ac->getInt("bufferView", -1)) : NULL;
		if (!bv)
		{
			if (err) *err = "missing bufferView";
			return NULL;
		}
		if (bv->get("byteStride"))
		{
			if (err) *err = "strided bufferView not supported";
			return NULL;
		}
		size_t off = (size_t)bv->getInt("byteOffset", 0);
		size_t len = (size_t)bv->getInt("byteLength", 0);
		if (len < count * elemBytes || off + len > Bin.size())
		{
			if (err) *err = "bufferView out of range";
			return NULL;
		}
		return &Bin[off];
	}

	const float *floats(sint idx, const char *type, int nComp, size_t &count, std::string *err) const
	{
		return (const float *)accessor(idx, 5126, type, (size_t)nComp * 4, count, err);
	}
	const uint32 *u32s(sint idx, size_t &count, std::string *err) const
	{
		return (const uint32 *)accessor(idx, 5125, "SCALAR", 4, count, err);
	}
	const uint8 *u8vec4(sint idx, size_t &count, std::string *err) const
	{
		return accessor(idx, 5121, "VEC4", 4, count, err);
	}
};

// ---------------------------------------------------------------------------------------------

struct SStats
{
	uint Exported;
	uint Igs;
	uint Anims;
	uint Zones;
	uint Others; // single-output process blobs (swt, pacs_prim, ...)
	uint Skipped;
	std::map<std::string, uint> SkipReasons;
	SStats() : Exported(0), Igs(0), Anims(0), Zones(0), Others(0), Skipped(0) { }
	void skip(const std::string &r)
	{
		++Skipped;
		++SkipReasons[r];
	}
};

bool reconstructMeshBuild(const SGltfDoc &doc, const CJsonValue &mesh, const CJsonValue &nodeExtras,
                          CMesh::CMeshBuild &mb, std::string *err)
{
	const CJsonValue *mex = mesh.get("extras");
	if (!mex)
	{
		if (err) *err = "mesh without extras";
		return false;
	}

	mb.VertexFlags = (sint32)mex->getInt("nel_vertex_flags", 0);
	{
		const CJsonValue *r = mex->get("nel_uv_routing");
		for (uint i = 0; i < CVertexBuffer::MaxStage; ++i)
		{
			const CJsonValue *v = r ? r->at(i) : NULL;
			mb.UVRouting[i] = v ? (uint8)v->asInt() : (uint8)i;
		}
	}
	std::vector<uint> uvStages;
	{
		const CJsonValue *st = mex->get("nel_uv_stages");
		for (size_t s = 0; st && s < st->size(); ++s)
			uvStages.push_back((uint)st->at(s)->asInt());
	}

	// Original vertex array
	{
		sint acc = (sint)mex->getInt("nel_vertices", -1);
		if (acc >= 0)
		{
			size_t count = 0;
			const float *v = doc.floats(acc, "VEC3", 3, count, err);
			if (!v) return false;
			mb.Vertices.resize(count);
			for (size_t i = 0; i < count; ++i)
				mb.Vertices[i].set(v[i * 3], v[i * 3 + 1], v[i * 3 + 2]);
		}
	}

	// Default transform from the node's bit-exact TRS extras (same values
	// buildBaseMeshInterface derived from the local matrix on the writer side)
	(void)nodeExtras;

	// Faces from the primitives, scattered into original global order
	const CJsonValue *prims = mesh.get("primitives");
	size_t totalFaces = 0;
	for (size_t p = 0; prims && p < prims->size(); ++p)
	{
		const CJsonValue *prim = prims->at(p);
		const CJsonValue *pex = prim->get("extras");
		if (!pex)
		{
			if (err) *err = "primitive without extras";
			return false;
		}
		size_t nf = 0;
		std::string dummy;
		const uint32 *faces = doc.u32s((sint)pex->getInt("nel_faces", -1), nf, err);
		if (!faces) return false;
		totalFaces += nf;
	}
	mb.Faces.resize(totalFaces);
	std::vector<bool> faceSeen(totalFaces, false);

	for (size_t p = 0; prims && p < prims->size(); ++p)
	{
		const CJsonValue *prim = prims->at(p);
		const CJsonValue *pex = prim->get("extras");
		const CJsonValue *attrs = prim->get("attributes");
		if (!attrs)
		{
			if (err) *err = "primitive without attributes";
			return false;
		}
		sint matId = (sint)pex->getInt("nel_material_id", -1);

		size_t nVerts = 0, nIdx = 0, nFaces = 0, nSm = 0, nVid = 0, nColor = 0;
		const float *pos = doc.floats((sint)attrs->getInt("POSITION", -1), "VEC3", 3, nVerts, err);
		if (!pos) return false;
		const float *norm = doc.floats((sint)attrs->getInt("NORMAL", -1), "VEC3", 3, nVerts, err);
		if (!norm) return false;
		std::vector<const float *> uvs(uvStages.size(), (const float *)NULL);
		for (size_t s = 0; s < uvStages.size(); ++s)
		{
			char an[24];
			snprintf(an, sizeof(an), "TEXCOORD_%u", (uint)s);
			uvs[s] = doc.floats((sint)attrs->getInt(an, -1), "VEC2", 2, nVerts, err);
			if (!uvs[s]) return false;
		}
		const uint8 *colors = NULL;
		if ((uint32)mb.VertexFlags & CVertexBuffer::PrimaryColorFlag)
		{
			colors = doc.u8vec4((sint)attrs->getInt("COLOR_0", -1), nColor, err);
			if (!colors) return false;
		}
		const uint32 *indices = doc.u32s((sint)prim->getInt("indices", -1), nIdx, err);
		if (!indices) return false;
		const uint32 *faces = doc.u32s((sint)pex->getInt("nel_faces", -1), nFaces, err);
		if (!faces) return false;
		const uint32 *smGroups = doc.u32s((sint)pex->getInt("nel_smgroups", -1), nSm, err);
		if (!smGroups) return false;
		const uint32 *vertexIds = doc.u32s((sint)pex->getInt("nel_vertex_ids", -1), nVid, err);
		if (!vertexIds) return false;
		if (nIdx != nFaces * 3 || nSm != nFaces || nVid != nVerts)
		{
			if (err) *err = "primitive extras count mismatch";
			return false;
		}

		for (size_t k = 0; k < nFaces; ++k)
		{
			uint32 gf = faces[k];
			if (gf >= totalFaces || faceSeen[gf])
			{
				if (err) *err = "bad nel_faces ordering";
				return false;
			}
			faceSeen[gf] = true;
			CMesh::CFace &face = mb.Faces[gf];
			face.MaterialId = matId;
			face.SmoothGroup = (sint32)smGroups[k];
			for (uint c = 0; c < 3; ++c)
			{
				uint32 gv = indices[k * 3 + c];
				if (gv >= nVerts)
				{
					if (err) *err = "index out of range";
					return false;
				}
				CMesh::CCorner &corner = face.Corner[c];
				corner.Vertex = (sint32)vertexIds[gv];
				if (corner.Vertex < 0 || (size_t)corner.Vertex >= mb.Vertices.size())
				{
					if (err) *err = "nel_vertex_ids out of range";
					return false;
				}
				corner.Normal.set(norm[gv * 3], norm[gv * 3 + 1], norm[gv * 3 + 2]);
				for (size_t s = 0; s < uvStages.size(); ++s)
				{
					corner.Uvws[uvStages[s]].U = uvs[s][gv * 2];
					corner.Uvws[uvStages[s]].V = uvs[s][gv * 2 + 1];
					corner.Uvws[uvStages[s]].W = 0.0f;
				}
				if (colors)
				{
					corner.Color.R = colors[gv * 4];
					corner.Color.G = colors[gv * 4 + 1];
					corner.Color.B = colors[gv * 4 + 2];
					corner.Color.A = colors[gv * 4 + 3];
				}
			}
		}
	}
	for (size_t f = 0; f < totalFaces; ++f)
		if (!faceSeen[f])
		{
			if (err) *err = "nel_faces does not cover the face range";
			return false;
		}

	// Interface weld state
	{
		const CJsonValue *counts = mex->get("nel_iface_counts");
		if (counts && counts->size())
		{
			size_t nPos = 0, nNorm = 0;
			const float *ipos = doc.floats((sint)mex->getInt("nel_iface_pos", -1), "VEC3", 3, nPos, err);
			if (!ipos) return false;
			const float *inorm = doc.floats((sint)mex->getInt("nel_iface_norm", -1), "VEC3", 3, nNorm, err);
			if (!inorm) return false;
			size_t at = 0;
			mb.Interfaces.resize(counts->size());
			for (size_t m = 0; m < counts->size(); ++m)
			{
				size_t n = (size_t)counts->at(m)->asInt();
				if (at + n > nPos || nPos != nNorm)
				{
					if (err) *err = "nel_iface_counts out of range";
					return false;
				}
				mb.Interfaces[m].Vertices.resize(n);
				for (size_t k = 0; k < n; ++k)
				{
					mb.Interfaces[m].Vertices[k].Pos.set(ipos[(at + k) * 3], ipos[(at + k) * 3 + 1], ipos[(at + k) * 3 + 2]);
					mb.Interfaces[m].Vertices[k].Normal.set(inorm[(at + k) * 3], inorm[(at + k) * 3 + 1], inorm[(at + k) * 3 + 2]);
				}
				at += n;
			}
		}
		const CJsonValue *links = mex->get("nel_iface_links");
		if (links && links->size())
		{
			if (links->size() != mb.Vertices.size() * 2)
			{
				if (err) *err = "nel_iface_links count mismatch";
				return false;
			}
			mb.InterfaceLinks.resize(mb.Vertices.size());
			mb.InterfaceVertexFlag.resize((uint)mb.Vertices.size());
			for (size_t k = 0; k < mb.InterfaceLinks.size(); ++k)
			{
				mb.InterfaceLinks[k].InterfaceId = (sint)links->at(k * 2)->asInt();
				mb.InterfaceLinks[k].InterfaceVertexId = (uint)links->at(k * 2 + 1)->asInt();
				if (mb.InterfaceLinks[k].InterfaceId >= 0)
					mb.InterfaceVertexFlag.set((uint)k);
			}
		}
	}

	// Skinning: per-original-vertex weights/joints (parallel to nel_vertices) + the full bone
	// name list applyPhysiqueSkinning produced on the writer side
	if ((uint32)mb.VertexFlags & CVertexBuffer::PaletteSkinFlag)
	{
		size_t nW = 0, nJ = 0;
		const float *weights = doc.floats((sint)mex->getInt("nel_skin_weights", -1), "VEC4", 4, nW, err);
		if (!weights) return false;
		const uint32 *joints = doc.u32s((sint)mex->getInt("nel_skin_joints", -1), nJ, err);
		if (!joints) return false;
		if (nW != mb.Vertices.size() || nJ != nW * 4)
		{
			if (err) *err = "nel_skin_* count mismatch";
			return false;
		}
		mb.SkinWeights.resize(nW);
		for (size_t i = 0; i < nW; ++i)
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			{
				mb.SkinWeights[i].Weights[k] = weights[i * 4 + k];
				mb.SkinWeights[i].MatrixId[k] = joints[i * 4 + k];
			}
		const CJsonValue *bones = mex->get("nel_bones_names");
		for (size_t i = 0; bones && i < bones->size(); ++i)
			mb.BonesNames.push_back(bones->at(i)->asString());
	}

	mb.VertLink.clear();
	mb.MeshVertexProgram = NULL;
	return true;
}

// MRM morph-target list from the nel_bs_* mesh extras: per-target full vertex array + corner
// attribute streams in global face order. The bs meshes' own face topology is never read by
// CMRMBuilder::buildBlendShapes (it iterates the BASE faces), so topology fields are copied
// from the base build. Caller owns (and deletes) the returned builds, like the direct route.
bool reconstructBsList(const SGltfDoc &doc, const CJsonValue &mex, const CMesh::CMeshBuild &base,
                       std::vector<CMesh::CMeshBuild *> &bsList, std::string *err)
{
	sint count = (sint)mex.getInt("nel_bs_geoms", 0);
	std::vector<uint> uvStages;
	{
		const CJsonValue *st = mex.get("nel_uv_stages");
		for (size_t s = 0; st && s < st->size(); ++s)
			uvStages.push_back((uint)st->at(s)->asInt());
	}
	bool hasColor = ((uint32)base.VertexFlags & CVertexBuffer::PrimaryColorFlag) != 0;
	bool hasNormal = ((uint32)base.VertexFlags & CVertexBuffer::NormalFlag) != 0;
	size_t nCorners = base.Faces.size() * 3;
	for (sint i = 0; i < count; ++i)
	{
		char keyBuf[40];
		CMesh::CMeshBuild *bs = new CMesh::CMeshBuild;
		bsList.push_back(bs); // caller frees the partial list on failure too
		bs->VertexFlags = base.VertexFlags;
		for (uint s = 0; s < CVertexBuffer::MaxStage; ++s)
		{
			bs->UVRouting[s] = base.UVRouting[s];
			bs->NumCoords[s] = base.NumCoords[s];
		}
		{
			size_t nV = 0;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_vertices", (uint)i);
			const float *v = doc.floats((sint)mex.getInt(keyBuf, -1), "VEC3", 3, nV, err);
			if (!v) return false;
			if (nV != base.Vertices.size())
			{
				if (err) *err = "morph target vertex count mismatch";
				return false;
			}
			bs->Vertices.resize(nV);
			for (size_t k = 0; k < nV; ++k)
				bs->Vertices[k].set(v[k * 3], v[k * 3 + 1], v[k * 3 + 2]);
		}
		const float *norms = NULL;
		const uint8 *cols = NULL;
		std::vector<const float *> uvs(uvStages.size(), (const float *)NULL);
		if (hasNormal && nCorners)
		{
			size_t n = 0;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_normals", (uint)i);
			norms = doc.floats((sint)mex.getInt(keyBuf, -1), "VEC3", 3, n, err);
			if (!norms) return false;
			if (n != nCorners)
			{
				if (err) *err = "morph target normal count mismatch";
				return false;
			}
		}
		if (hasColor && nCorners)
		{
			size_t n = 0;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_colors", (uint)i);
			cols = doc.u8vec4((sint)mex.getInt(keyBuf, -1), n, err);
			if (!cols) return false;
			if (n != nCorners)
			{
				if (err) *err = "morph target color count mismatch";
				return false;
			}
		}
		for (size_t s = 0; s < uvStages.size() && nCorners; ++s)
		{
			size_t n = 0;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_uvw%u", (uint)i, uvStages[s]);
			uvs[s] = doc.floats((sint)mex.getInt(keyBuf, -1), "VEC2", 2, n, err);
			if (!uvs[s]) return false;
			if (n != nCorners)
			{
				if (err) *err = "morph target uv count mismatch";
				return false;
			}
		}
		bs->Faces.resize(base.Faces.size());
		for (size_t f = 0; f < base.Faces.size(); ++f)
		{
			CMesh::CFace &face = bs->Faces[f];
			face.MaterialId = base.Faces[f].MaterialId;
			face.SmoothGroup = base.Faces[f].SmoothGroup;
			for (uint c = 0; c < 3; ++c)
			{
				CMesh::CCorner &corner = face.Corner[c];
				corner.Vertex = base.Faces[f].Corner[c].Vertex;
				size_t at = f * 3 + c;
				if (norms)
					corner.Normal.set(norms[at * 3], norms[at * 3 + 1], norms[at * 3 + 2]);
				for (size_t s = 0; s < uvStages.size(); ++s)
				{
					corner.Uvws[uvStages[s]].U = uvs[s][at * 2];
					corner.Uvws[uvStages[s]].V = uvs[s][at * 2 + 1];
					corner.Uvws[uvStages[s]].W = 0.0f;
				}
				if (cols)
				{
					corner.Color.R = cols[at * 4];
					corner.Color.G = cols[at * 4 + 1];
					corner.Color.B = cols[at * 4 + 2];
					corner.Color.A = cols[at * 4 + 3];
				}
			}
		}
	}
	return true;
}

/// (mesh: the mesh of the node, NULL for the node with the LOD list of a multi-LOD shape that has none)
bool reconstructBaseBuild(const SGltfDoc &doc, const CJsonValue &node, const CJsonValue *mesh,
    CMeshBase::CMeshBaseBuild &bbm, std::vector<std::string> &matNames,
    std::string *err)
{
	const CJsonValue *extras = node.get("extras");
	const CJsonValue *mex = mesh ? mesh->get("extras") : NULL;
	if (!extras || (mesh && !mex))
	{
		if (err) *err = "missing extras";
		return false;
	}

	bbm.bCastShadows = extras->getBool("nel_cast_shadows", true);
	bbm.bRcvShadows = extras->getBool("nel_rcv_shadows", true);
	bbm.UseLightingLocalAttenuation = extras->getBool("nel_lighting_local_atten", false);
	bbm.CollisionMeshGeneration = (CMeshBase::TCameraCollisionGenerate)extras->getInt("nel_collision_mesh_gen", 0);

	bbm.DefaultPos.set((float)extras->getDouble("nel_tx", 0.0), (float)extras->getDouble("nel_ty", 0.0),
	                   (float)extras->getDouble("nel_tz", 0.0));
	bbm.DefaultRotQuat.set((float)extras->getDouble("nel_rx", 0.0), (float)extras->getDouble("nel_ry", 0.0),
	                       (float)extras->getDouble("nel_rz", 0.0), (float)extras->getDouble("nel_rw", 1.0));
	bbm.DefaultScale.set((float)extras->getDouble("nel_sx", 1.0), (float)extras->getDouble("nel_sy", 1.0),
	                     (float)extras->getDouble("nel_sz", 1.0));
	bbm.DefaultRotEuler.set(0, 0, 0);
	bbm.DefaultPivot.set(0, 0, 0);

	// Morph channel defaults
	{
		const CJsonValue *bsn = extras->get("nel_bs_names");
		const CJsonValue *bsf = extras->get("nel_bs_factors");
		for (size_t i = 0; bsn && i < bsn->size(); ++i)
		{
			bbm.BSNames.push_back(bsn->at(i)->asString());
			bbm.DefaultBSFactors.push_back(bsf && i < bsf->size() ? bsf->at(i)->asFloat() : 0.0f);
		}
	}

	// Materials: those of the mesh, or, for a node without a mesh that is the node with the LOD list of a
	// multi-LOD shape, those the node itself carries
	const CJsonValue *mats = mex ? mex->get("nel_materials") : extras->get("nel_base_materials");
	const CJsonValue *gltfMats = doc.Json.get("materials");
	if (!mats)
	{
		if (err) *err = mex ? "mesh without nel_materials" : "node without a mesh and without nel_base_materials";
		return false;
	}
	bbm.Materials.resize(mats->size());
	matNames.resize(mats->size());
	for (size_t i = 0; i < mats->size(); ++i)
	{
		sint gi = (sint)mats->at(i)->asInt();
		const CJsonValue *jm = gltfMats ? gltfMats->at((size_t)gi) : NULL;
		const CJsonValue *jex = jm ? jm->get("extras") : NULL;
		if (!jex)
		{
			if (err) *err = "material without nel extras";
			return false;
		}
		if (!materialFromExtras(*jex, bbm.Materials[i], err))
			return false;
		matNames[i] = jm->getString("name", "");
	}

	return true;
}

// Emit a decoded blob to its file — the shared re-emission discipline of every nel_* blob
// block below (igs, anim, per-node lists, singles, zones, shape blobs). Through a temporary file
// (writeOutputFile): a write that fails leaves the file as it was, and no temporary file behind.
bool writeBlobFile(const std::string &path, std::vector<uint8> &bytes, std::string *err)
{
	return writeOutputFile(path, bytes, err);
}

// MRM parameters from a node's nel_mrm_* extras (defaults = buildMRMParameters' defaults on the
// writer side, though the writer always emits every key alongside nel_lod_mrm).
void mrmParamsFromExtras(const CJsonValue &extras, CMRMParameters &parameters)
{
	parameters.NLods = (uint)extras.getInt("nel_mrm_nlods", 11);
	parameters.Divisor = (uint)extras.getInt("nel_mrm_divisor", 20);
	parameters.SkinReduction = (CMRMParameters::TSkinReduction)extras.getInt("nel_mrm_skin_reduction", CMRMParameters::SkinReductionMax);
	parameters.DistanceFinest = (float)extras.getDouble("nel_mrm_dist_finest", 5.0);
	parameters.DistanceMiddle = (float)extras.getDouble("nel_mrm_dist_middle", 30.0);
	parameters.DistanceCoarsest = (float)extras.getDouble("nel_mrm_dist_coarsest", 200.0);
}

// IMeshGeom for one multilod slot — the slot node's own nel_lod_mrm extras pick the branch;
// the geom build itself is the shared NLGLTF::buildMeshGeom the direct route calls too.
// firstMaterial: where the materials of the slot's node start in the base of the shape (the faces of
// the mesh name them from 0).
IMeshGeom *buildGeomForSlot(const SGltfDoc &doc, const CJsonValue &slotExtras,
    const CJsonValue &mesh, uint numMaxMaterial, uint firstMaterial, std::string *err)
{
	CMesh::CMeshBuild mb;
	if (!reconstructMeshBuild(doc, mesh, slotExtras, mb, err))
		return NULL;
	for (size_t f = 0; f < mb.Faces.size(); ++f)
	{
		mb.Faces[f].MaterialId += (sint32)firstMaterial;
		if (mb.Faces[f].MaterialId < 0 || (uint)mb.Faces[f].MaterialId >= numMaxMaterial)
		{
			if (err) *err = "a face of the slot names a material its node does not have";
			return NULL;
		}
	}
	bool wantMrm = slotExtras.getBool("nel_lod_mrm", false);
	CMRMParameters parameters;
	if (wantMrm)
		mrmParamsFromExtras(slotExtras, parameters);
	return buildMeshGeom(mb, numMaxMaterial, wantMrm, parameters);
}

// A node whose shape the file's data cannot build (damaged or outdated data, not a class the route
// leaves out on purpose): an error of the export, with the place
void nodeNotBuilt(const CMeshUtilsSettings &settings, SStats &stats, int &ret, const char *kind, const std::string &name, const std::string &why)
{
	stats.skip(kind);
	fprintf(stderr, "ERROR: %s: the shape of the node '%s' cannot be built (%s): %s; write the file again with the converter\n",
	    settings.SourceFilePath.c_str(), name.c_str(), kind, why.c_str());
	ret = EXIT_FAILURE;
}

// A file named after a name the glTF carries (a node, an instance group, an entry of the NeL data): the name must
// name a file in its output folder. Else an error of that entry, with the entry and the reason
bool usableOutputName(const std::string &fileName, const char *what, const std::string &name, int &ret)
{
	std::string why;
	if (CFile::isUsableFileName(fileName, &why))
		return true;
	fprintf(stderr, "ERROR: %s '%s': its name cannot name its file, as %s\n", what, printableName(name).c_str(), why.c_str());
	ret = EXIT_FAILURE;
	return false;
}

} // anonymous namespace

bool isNelGltfFile(const std::string &filePath)
{
	std::string ext = NLMISC::toLowerAscii(CFile::getExtension(filePath));
	if (ext != "gltf")
		return false;
	// Cheap sniff: nel_source in the asset extras (full parse; files are small relative to the
	// asset pipeline's budget, and only .gltf inputs reach this).
	SGltfDoc doc;
	std::string err;
	if (!doc.load(filePath, &err))
		return false;
	const CJsonValue *asset = doc.Json.get("asset");
	const CJsonValue *extras = asset ? asset->get("extras") : NULL;
	return extras && extras->get("nel_source");
}

int exportNelGltfScene(const CMeshUtilsSettings &settings)
{
	SGltfDoc doc;
	std::string err;
	if (!doc.load(settings.SourceFilePath, &err))
	{
		fprintf(stderr, "ERROR: %s: %s\n", settings.SourceFilePath.c_str(), err.c_str());
		return EXIT_FAILURE;
	}

	// Export-era stream versions, matching the direct exporter (see pipeline_max_export_shape).
	bool oldVB = CVertexBuffer::SerialOldPreferredMemory;
	bool oldIB = CIndexBuffer::SerialOldPreferredMemory;
	CVertexBuffer::SerialOldPreferredMemory = true;
	CIndexBuffer::SerialOldPreferredMemory = true;

	std::string outDir = CPath::standardizePath(settings.DestinationDirectoryPath, true);
	std::string coarseDir = settings.ShapeCoarseDirectoryPath.empty() ? outDir
		: CPath::standardizePath(settings.ShapeCoarseDirectoryPath, true);
	CFile::createDirectoryTree(outDir);
	if (coarseDir != outDir)
		CFile::createDirectoryTree(coarseDir);

	SStats stats;
	const CJsonValue *nodes = doc.Json.get("nodes");
	const CJsonValue *meshes = doc.Json.get("meshes");
	int ret = EXIT_SUCCESS;
	// The layout of the NeL data (the converter writes it into the asset; a file without it is of the first)
	int layout = 1;
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
		layout = assetExtras ? (int)assetExtras->getInt("nel_layout", 1) : 1;
		if (layout > 2)
		{
			fprintf(stderr, "ERROR: %s: the file has the layout %d of the NeL data, and this build reads up to the layout 2: it is written by a newer "
			                "converter than this tool. Nothing of it is written\n",
			    settings.SourceFilePath.c_str(), layout);
			return EXIT_FAILURE;
		}
	}

	// Instance groups: the asset-level nel_igs blob list carries each CInstanceGroup's exact
	// serial stream (dual representation — the per-node nel_ig_name tags are the editable
	// view; rebuilding an edited ig from them is future work, the blob is authoritative).
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		const CJsonValue *igs = aex ? aex->get("nel_igs") : NULL;
		std::string igDir = settings.IGDirectoryPath.empty() ? outDir
			: CPath::standardizePath(settings.IGDirectoryPath, true);
		if (igs && igs->size())
			CFile::createDirectoryTree(igDir);
		for (size_t i = 0; igs && i < igs->size(); ++i)
		{
			const CJsonValue *e = igs->at(i);
			std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (name.empty() || !hexToBytes(e->getString("data", ""), bytes) || bytes.empty())
			{
				fprintf(stderr, "ERROR: bad nel_igs entry %u\n", (uint)i);
				ret = EXIT_FAILURE;
				continue;
			}
			if (!usableOutputName(name + ".ig", "instance group", name, ret))
				continue;
			std::string igPath = igDir + name + ".ig";
			std::string werr;
			if (writeBlobFile(igPath, bytes, &werr))
				++stats.Igs;
			else
			{
				fprintf(stderr, "ERROR: %s: %s\n", igPath.c_str(), werr.c_str());
				ret = EXIT_FAILURE;
			}
		}
	}

	// Animation: the asset-level nel_anim blob carries the exact CAnimation serial stream the
	// anim process built (dual representation — sampled glTF channels are a later additive
	// interop tier; the blob is authoritative).
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		const CJsonValue *anim = aex ? aex->get("nel_anim") : NULL;
		if (anim)
		{
			std::string name = anim->getString("name", "");
			std::vector<uint8> bytes;
			if (name.empty() || !hexToBytes(anim->getString("data", ""), bytes) || bytes.empty())
			{
				fprintf(stderr, "ERROR: bad nel_anim entry\n");
				ret = EXIT_FAILURE;
			}
			else if (usableOutputName(name + ".anim", "animation", name, ret))
			{
				std::string animDir = settings.AnimDirectoryPath.empty() ? outDir
					: CPath::standardizePath(settings.AnimDirectoryPath, true);
				CFile::createDirectoryTree(animDir);
				std::string animPath = animDir + name + ".anim";
				std::string werr;
				if (writeBlobFile(animPath, bytes, &werr))
					++stats.Anims;
				else
				{
					fprintf(stderr, "ERROR: %s: %s\n", animPath.c_str(), werr.c_str());
					ret = EXIT_FAILURE;
				}
			}
		}
	}

	// Per-node process blob lists (full parity): nel_vegets -> <name>.veget, nel_clods ->
	// <name>.clod — exact bytes verbatim.
	{
		static const struct { const char *Key; const char *Ext; } kLists[] = {
			{ "nel_vegets", ".veget" }, { "nel_clods", ".clod" }, { "nel_cmbs", ".cmb" },
		};
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		for (uint li = 0; aex && li < 3; ++li)
		{
			const CJsonValue *list = aex->get(kLists[li].Key);
			for (size_t vi = 0; list && vi < list->size(); ++vi)
			{
				const CJsonValue *entry = list->at(vi);
				std::string name = entry->getString("name", "");
				std::vector<uint8> bytes;
				if (name.empty() || !hexToBytes(entry->getString("data", ""), bytes) || bytes.empty())
				{
					fprintf(stderr, "ERROR: bad %s entry %u\n", kLists[li].Key, (uint)vi);
					ret = EXIT_FAILURE;
					continue;
				}
				if (!usableOutputName(name + kLists[li].Ext, kLists[li].Key, name, ret))
					continue;
				std::string outPath2 = outDir + name + kLists[li].Ext;
				std::string werr;
				if (writeBlobFile(outPath2, bytes, &werr))
					++stats.Others;
				else
				{
					fprintf(stderr, "ERROR: %s: %s\n", outPath2.c_str(), werr.c_str());
					ret = EXIT_FAILURE;
				}
			}
		}
	}

	// Single-output process blobs (full parity): nel_swt -> <name>.swt, nel_pacs_prim ->
	// <name>.pacs_prim, nel_skel -> <name>.skel, nel_lmscene -> <name>.lmscene — the shared
	// whole-file flows' exact bytes, re-emitted verbatim.
	{
		static const struct { const char *Key; const char *Ext; } kSingles[] = {
			{ "nel_swt", ".swt" }, { "nel_pacs_prim", ".pacs_prim" }, { "nel_skel", ".skel" },
			{ "nel_lmscene", ".lmscene" },
		};
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		for (uint si = 0; aex && si < 4; ++si)
		{
			const CJsonValue *entry = aex->get(kSingles[si].Key);
			if (!entry)
				continue;
			std::string name = entry->getString("name", "");
			std::vector<uint8> bytes;
			if (name.empty() || !hexToBytes(entry->getString("data", ""), bytes) || bytes.empty())
			{
				fprintf(stderr, "ERROR: bad %s entry\n", kSingles[si].Key);
				ret = EXIT_FAILURE;
				continue;
			}
			if (!usableOutputName(name + kSingles[si].Ext, kSingles[si].Key, name, ret))
				continue;
			std::string outPath2 = outDir + name + kSingles[si].Ext;
			std::string werr;
			if (writeBlobFile(outPath2, bytes, &werr))
				++stats.Others;
			else
			{
				fprintf(stderr, "ERROR: %s: %s\n", outPath2.c_str(), werr.c_str());
				ret = EXIT_FAILURE;
			}
		}
	}

	// Ligo zones: the asset-level nel_zones blob list carries every file the zone process
	// produced (zones/*.zone + zoneligos/*.ligozone, names carry the subdir) — emitted
	// verbatim. The tessellated nel_proxy nodes are viewing meshes only and are naturally
	// ignored below (they carry no nel_shape).
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		const CJsonValue *zones = aex ? aex->get("nel_zones") : NULL;
		std::string zoneDir = settings.ZoneDirectoryPath.empty() ? outDir
			: CPath::standardizePath(settings.ZoneDirectoryPath, true);
		for (size_t i = 0; zones && i < zones->size(); ++i)
		{
			const CJsonValue *e = zones->at(i);
			std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (name.empty() || !hexToBytes(e->getString("data", ""), bytes) || bytes.empty())
			{
				fprintf(stderr, "ERROR: bad nel_zones entry %u\n", (uint)i);
				ret = EXIT_FAILURE;
				continue;
			}
			// the name holds the folder of its kind, as the zone tool writes them: zones/<name>.zone or
			// zoneligos/<name>.ligozone, and nothing else
			const std::string::size_type slash = name.find('/');
			const std::string folder = slash == std::string::npos ? std::string() : name.substr(0, slash);
			const std::string file = slash == std::string::npos ? name : name.substr(slash + 1);
			const std::string ext = toLowerAscii(CFile::getExtension(file));
			if (!((folder == "zones" && ext == "zone") || (folder == "zoneligos" && ext == "ligozone")))
			{
				fprintf(stderr, "ERROR: zone '%s': it is neither zones/<name>.zone nor zoneligos/<name>.ligozone\n", printableName(name).c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			if (!usableOutputName(file, "zone", name, ret))
				continue;
			std::string zonePath = zoneDir + name;
			CFile::createDirectoryTree(CFile::getPath(zonePath));
			std::string werr;
			if (writeBlobFile(zonePath, bytes, &werr))
				++stats.Zones;
			else
			{
				fprintf(stderr, "ERROR: %s: %s\n", zonePath.c_str(), werr.c_str());
				ret = EXIT_FAILURE;
			}
		}
	}

	// Case-insensitive node lookup for multilod slave resolution (last name wins — the same
	// std::map assignment discipline as the exporters' nodesByName)
	std::map<std::string, size_t> nodesByLowerName;
	for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
		nodesByLowerName[NLMISC::toLowerAscii(nodes->at(ni)->getString("name", ""))] = ni;

	for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
	{
		const CJsonValue *node = nodes->at(ni);
		const CJsonValue *extras = node->get("extras");
		if (!extras || !extras->getBool("nel_shape", false))
			continue;
		std::string name = node->getString("name", "");
		std::string shapeName = extras->getString("nel_shape_name", NLMISC::toLowerAscii(name));
		// the shape file is named after the node (its shape name): a name that cannot name it is an error of the node
		{
			std::string why;
			if (!CFile::isUsableFileName(shapeName + ".shape", &why))
			{
				fprintf(stderr, "ERROR: node '%s': its shape name '%s' cannot name its shape file, as %s\n", printableName(name).c_str(),
				    printableName(shapeName).c_str(), why.c_str());
				ret = EXIT_FAILURE;
				stats.skip("unusable-name");
				continue;
			}
		}

		// Special IShape classes (water/remanence/flare): normally carried as STRUCTURAL
		// nel_water_*/nel_rem_*/nel_flare_* extras (full parity — the writer self-checked
		// them byte-exact against the directly-built shape before dropping the blob); rebuild
		// through the same setter sequence and serialize with the direct exporter's patches.
		// nel_shape_blob remains the writer's fallback carrier for a failed self-check — emit
		// it verbatim when present.
		{
			std::string blobHex = extras->getString("nel_shape_blob", "");
			std::string shapeClass = extras->getString("nel_shape_class", "");
			std::vector<uint8> blob;
			if (!blobHex.empty())
			{
				if (!hexToBytes(blobHex, blob) || blob.empty())
				{
					fprintf(stderr, "ERROR: bad nel_shape_blob for '%s'\n", name.c_str());
					ret = EXIT_FAILURE;
					continue;
				}
			}
			else if (shapeClass == "water" || shapeClass == "remanence" || shapeClass == "flare")
			{
				std::string cerr;
				NL3D::IShape *shape = specialShapeFromExtras(*extras, shapeClass, &cerr);
				if (!shape || !shapeToExportFileBytes(shape, blob, &cerr) || blob.empty())
				{
					fprintf(stderr, "ERROR: structural %s rebuild failed for '%s': %s\n",
					        shapeClass.c_str(), name.c_str(), cerr.c_str());
					delete shape;
					ret = EXIT_FAILURE;
					continue;
				}
				delete shape;
			}
			if (!blob.empty())
			{
				std::string outPath = outDir + shapeName + ".shape";
				std::string werr;
				if (writeBlobFile(outPath, blob, &werr))
					++stats.Exported;
				else
				{
					fprintf(stderr, "ERROR: %s: %s\n", outPath.c_str(), werr.c_str());
					ret = EXIT_FAILURE;
				}
				continue;
			}
		}

		uint lodCount = (uint)extras->getInt("nel_lod_count", 0);
		if (lodCount > 0 && layout < 2)
		{
			// The meshes of the LOD nodes of such a file name the materials of the node with the LOD list by number:
			// the materials of the LOD nodes themselves are not in the file, and the shape built from it would have
			// the wrong ones
			nodeNotBuilt(settings, stats, ret, "layout",
			    name, NLMISC::toString("it is a multi-LOD shape, and the file has the layout %d of the NeL data, in which the LOD nodes do not carry their own materials "
			                           "(this build reads the layout 2). Convert the .max file again",
			              layout));
			continue;
		}

		CMeshBase *meshBase = NULL;
		std::vector<sint> materialRemap;
		std::vector<std::string> matNames;

		if (lodCount > 0)
		{
			// CMeshMultiLod assembly — mirrors buildShapeForNode's multilod branch: LOD 0 is
			// this node's own mesh, LOD 1..count the slave nodes named by nel_lod_name_<i>
			// (case-insensitive), every slot encoded with the materials of its own node by the
			// writer. Slot order feeds CMeshMultiLod::build unchanged (it sorts by DistMax
			// itself); no optimizeMaterialUsage (fixed shared material list — identity remap).

			// Resolve the slot node+mesh pairs first, so a staged slave class skips the whole
			// shape before any geometry is built. A slot whose mesh is absent because the
			// writer's eval or Physique decode failed (nel_skip_class "mesh-eval"/
			// "skinned-physique", or an unselected node) drops out silently — the direct route
			// drops that slot the same way.
			std::vector<std::pair<const CJsonValue *, const CJsonValue *> > slots;
			std::string stagedSlot;
			{
				const CJsonValue *jmesh = node->get("mesh");
				const CJsonValue *mesh = (jmesh && jmesh->isNumber() && meshes) ? meshes->at((size_t)jmesh->asInt()) : NULL;
				if (mesh)
					slots.push_back(std::make_pair(node, mesh));
				else
				{
					std::string sc = extras->getString("nel_skip_class", "");
					if (sc != "mesh-eval" && sc != "skinned-physique" && !sc.empty())
						stagedSlot = sc;
				}
			}
			for (uint l = 0; l < lodCount && l < 10 && stagedSlot.empty(); ++l)
			{
				char keyBuf[32];
				snprintf(keyBuf, sizeof(keyBuf), "nel_lod_name_%u", l);
				std::string slaveName = extras->getString(keyBuf, "");
				if (slaveName.empty())
					continue;
				std::map<std::string, size_t>::const_iterator it = nodesByLowerName.find(NLMISC::toLowerAscii(slaveName));
				if (it == nodesByLowerName.end())
				{
					fprintf(stderr, "WARNING: multilod '%s': slave LOD '%s' not found\n",
					        name.c_str(), slaveName.c_str());
					continue;
				}
				const CJsonValue *slave = nodes->at(it->second);
				const CJsonValue *jmesh = slave->get("mesh");
				const CJsonValue *mesh = (jmesh && jmesh->isNumber() && meshes) ? meshes->at((size_t)jmesh->asInt()) : NULL;
				if (!mesh)
				{
					const CJsonValue *sx = slave->get("extras");
					std::string sc = sx ? sx->getString("nel_skip_class", "") : std::string();
					if (sc != "mesh-eval" && sc != "skinned-physique" && !sc.empty())
						stagedSlot = sc;
					continue;
				}
				slots.push_back(std::make_pair(slave, mesh));
			}
			if (!stagedSlot.empty())
			{
				stats.skip("multilod-" + stagedSlot);
				fprintf(stderr, "SKIP gltf-import '%s': multilod slot class '%s' not carried yet\n",
				        name.c_str(), stagedSlot.c_str());
				continue;
			}
			if (slots.empty())
			{
				// direct parity: no LOD came through -> no shape
				stats.skip("mesh-eval");
				continue;
			}

			try
			{
				CMeshMultiLod::CMeshMultiLodBuild mlBuild;
				mlBuild.StaticLod = !extras->getBool("nel_lod_dynamic_mesh", false);
				// The base of the shape as the direct route builds it: that of the node with the LOD list, to which
				// each LOD node adds its own materials, after those the base holds, for the faces of its slot. The
				// node's own mesh carries its materials; a node without one (its mesh was not evaluated) carries them
				// itself.
				CMeshBase::CMeshBaseBuild &base = mlBuild.BaseMesh;
				if (!reconstructBaseBuild(doc, *node, slots[0].first == node ? slots[0].second : NULL, base, matNames, &err))
				{
					nodeNotBuilt(settings, stats, ret, "base-build", name, err);
					continue;
				}
				// what the shape keeps of the node with the LOD list, whatever a slot puts into the base after it
				const CVector lod0Scale = base.DefaultScale;
				const CQuat lod0RotQuat = base.DefaultRotQuat;
				const CVector lod0Pos = base.DefaultPos;
				const CMeshBase::TCameraCollisionGenerate lod0CollisionMeshGeneration = base.CollisionMeshGeneration;
				uint numMaterials = (uint)base.Materials.size();
				bool slotFail = false;
				for (size_t s = 0; s < slots.size(); ++s)
				{
					const CJsonValue *sx = slots[s].first->get("extras");
					// the materials of the slot's node: those of the base for the node with the LOD list, its own
					// after them for a LOD node, with the flags of its node over those of the slot before it
					uint firstMaterial = 0;
					uint slotMaterials = numMaterials;
					if (slots[s].first != node)
					{
						CMeshBase::CMeshBaseBuild slotBase;
						std::vector<std::string> slotNames;
						if (!reconstructBaseBuild(doc, *slots[s].first, slots[s].second, slotBase, slotNames, &err))
						{
							slotFail = true;
							break;
						}
						firstMaterial = (uint)base.Materials.size();
						slotMaterials = (uint)slotBase.Materials.size();
						base.Materials.insert(base.Materials.end(), slotBase.Materials.begin(), slotBase.Materials.end());
						matNames.insert(matNames.end(), slotNames.begin(), slotNames.end());
						base.bCastShadows = slotBase.bCastShadows;
						base.bRcvShadows = slotBase.bRcvShadows;
						base.UseLightingLocalAttenuation = slotBase.UseLightingLocalAttenuation;
						base.BSNames.insert(base.BSNames.end(), slotBase.BSNames.begin(), slotBase.BSNames.end());
						base.DefaultBSFactors.insert(base.DefaultBSFactors.end(), slotBase.DefaultBSFactors.begin(), slotBase.DefaultBSFactors.end());
						numMaterials = (uint)base.Materials.size();
					}
					CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot slot;
					slot.DistMax = (float)sx->getDouble("nel_lod_dist_max", 1000.0);
					slot.BlendLength = (float)sx->getDouble("nel_lod_blend_length", 0.0);
					slot.Flags = 0;
					if (sx->getBool("nel_lod_blend_in", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn;
					if (sx->getBool("nel_lod_blend_out", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;
					if (sx->getBool("nel_lod_coarse_mesh", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh;
					// the render passes of the slot, from the materials of its node as the direct route sets them
					slot.Flags |= NLGLTF::lodSlotOpacityFlags(base.Materials, firstMaterial, slotMaterials);
					slot.MeshGeom = buildGeomForSlot(doc, *sx, *slots[s].second, numMaterials, firstMaterial, &err);
					if (!slot.MeshGeom)
					{
						slotFail = true;
						break;
					}
					mlBuild.LodMeshes.push_back(slot);
				}
				if (slotFail)
				{
					for (size_t s = 0; s < mlBuild.LodMeshes.size(); ++s)
						delete mlBuild.LodMeshes[s].MeshGeom;
					nodeNotBuilt(settings, stats, ret, "mesh-build", name, err);
					continue;
				}
				base.DefaultScale = lod0Scale;
				base.DefaultRotQuat = lod0RotQuat;
				base.DefaultPos = lod0Pos;
				base.CollisionMeshGeneration = lod0CollisionMeshGeneration;
				CMeshMultiLod *ml = new CMeshMultiLod;
				ml->build(mlBuild);
				materialRemap.resize(numMaterials);
				for (uint m = 0; m < numMaterials; ++m)
					materialRemap[m] = (sint)m;
				meshBase = ml;
			}
			catch (const NLMISC::Exception &e)
			{
				nodeNotBuilt(settings, stats, ret, "build", name, e.what());
				continue;
			}
		}
		else
		{
			bool wantMrm = extras->getBool("nel_lod_mrm", false);

			const CJsonValue *jmesh = node->get("mesh");
			const CJsonValue *mesh = (jmesh && jmesh->isNumber() && meshes) ? meshes->at((size_t)jmesh->asInt()) : NULL;
			if (!mesh)
			{
				stats.skip("no-mesh");
				continue;
			}

			CMeshBase::CMeshBaseBuild bbm;
			if (!reconstructBaseBuild(doc, *node, mesh, bbm, matNames, &err))
			{
				nodeNotBuilt(settings, stats, ret, "base-build", name, err);
				continue;
			}
			CMesh::CMeshBuild mb;
			if (!reconstructMeshBuild(doc, *mesh, *extras, mb, &err))
			{
				nodeNotBuilt(settings, stats, ret, "mesh-build", name, err);
				continue;
			}

			// MRM morph targets (nel_bs_* streams — the direct route's buildBSList output)
			std::vector<CMesh::CMeshBuild *> bsList;
			if (wantMrm && !reconstructBsList(doc, *mesh->get("extras"), mb, bsList, &err))
			{
				for (size_t k = 0; k < bsList.size(); ++k)
					delete bsList[k];
				nodeNotBuilt(settings, stats, ret, "mesh-build", name, err);
				continue;
			}

			// Replay the shape build — the shared NLGLTF::buildMeshShape the direct route's
			// buildShapeForNode mesh path calls too (identical inputs through identical code).
			try
			{
				CMRMParameters parameters;
				if (wantMrm)
					mrmParamsFromExtras(*extras, parameters);
				std::string skipReason;
				meshBase = buildMeshShape(bbm, mb, bsList, wantMrm, parameters, materialRemap,
				                          &skipReason);
				for (size_t k = 0; k < bsList.size(); ++k)
					delete bsList[k];
				if (!meshBase)
				{
					stats.skip(skipReason.empty() ? "build" : skipReason);
					continue;
				}
			}
			catch (const NLMISC::Exception &e)
			{
				for (size_t k = 0; k < bsList.size(); ++k)
					delete bsList[k];
				nodeNotBuilt(settings, stats, ret, "build", name, e.what());
				continue;
			}
		}

		if (extras->getBool("nel_animated_materials", false))
		{
			for (uint i = 0; i < matNames.size(); ++i)
			{
				sint dstMatId = i < materialRemap.size() ? materialRemap[i] : (sint)i;
				if (dstMatId >= 0)
					meshBase->setAnimatedMaterial((uint)dstMatId, matNames[i]);
			}
		}
		if (extras->getBool("nel_auto_anim", false))
			meshBase->setAutoAnim(true);
		if (lodCount == 0) // a multi-lod shape keeps the dist max its build takes from the last lod
			meshBase->setDistMax((float)extras->getDouble("nel_lod_dist_max", 1000.0));

		std::string outPath = (extras->getBool("nel_coarse", false) ? coarseDir : outDir)
			+ shapeName + ".shape";
		if (!writeShapeExportFile(meshBase, outPath, &err))
		{
			fprintf(stderr, "ERROR: gltf-import '%s': %s\n", name.c_str(), err.c_str());
			ret = EXIT_FAILURE;
		}
		else
			++stats.Exported;
		delete meshBase;
	}

	CVertexBuffer::SerialOldPreferredMemory = oldVB;
	CIndexBuffer::SerialOldPreferredMemory = oldIB;

	printf("GLTF-IMPORT %s (%u shapes, %u igs, %u anims, %u zones, %u others, %u skipped)\n", settings.SourceFilePath.c_str(),
	       stats.Exported, stats.Igs, stats.Anims, stats.Zones, stats.Others, stats.Skipped);
	for (std::map<std::string, uint>::iterator it = stats.SkipReasons.begin(); it != stats.SkipReasons.end(); ++it)
		printf("SKIPCLASS %s %u\n", it->first.c_str(), it->second);
	return ret;
}

/* end of file */
