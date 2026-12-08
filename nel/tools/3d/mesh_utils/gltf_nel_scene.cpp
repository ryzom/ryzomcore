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

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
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
#include "../nel_gltf/gltf_node_props.h"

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

		// Of the attributes of a primitive, the viewing tier a glTF viewer draws, the exact build takes:
		//  - POSITION for its count alone (the positions are nel_vertices);
		//  - NORMAL as the exact corner normals, unless the primitive has nel_normals: a mesh in another space than
		//    its node's (the mesh of a LOD node is in the space of the node with the LOD list, layout 5) has its
		//    viewing tier in its node's space, and its exact normals there;
		//  - TEXCOORD_n and COLOR_0 as they are (no space changes them);
		//  - no TANGENT (the converter writes none); the skin from nel_skin_*, the weld from nel_iface_* and the
		//    morph targets from nel_bs_*, the exact data of their own.
		// An attribute added to the exact build is asked the same: does the space of a mesh change it?
		size_t nVerts = 0, nIdx = 0, nFaces = 0, nSm = 0, nVid = 0, nColor = 0;
		const float *pos = doc.floats((sint)attrs->getInt("POSITION", -1), "VEC3", 3, nVerts, err);
		if (!pos) return false;
		const size_t nPositions = nVerts;
		const float *norm = doc.floats((sint)attrs->getInt("NORMAL", -1), "VEC3", 3, nVerts, err);
		if (!norm) return false;
		if (pex && pex->get("nel_normals"))
		{
			size_t nExact = 0;
			norm = doc.floats((sint)pex->getInt("nel_normals", -1), "VEC3", 3, nExact, err);
			if (!norm) return false;
			if (nExact != nPositions)
			{
				if (err)
					*err = NLMISC::toString("primitive %u: nel_normals has %u elements, and POSITION %u: the attributes of a primitive have one count", (uint)p,
					    (uint)nExact, (uint)nPositions);
				return false;
			}
		}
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

// Whether the properties of the nodes are what a build reads of the file: the layout 3 of the NeL data and later
// (asset.extras.nel_layout; a file without it is of the first). A file of the layout before has the properties on
// its nodes too, and nothing of them is read.
bool fileCarriesProps(const SGltfDoc &doc)
{
	const CJsonValue *asset = doc.Json.get("asset");
	const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
	return assetExtras && assetExtras->getInt("nel_layout", 1) >= 3;
}

// Whether a property of a node is no longer what the file was converted with (carriesProps: fileCarriesProps of
// its file; false for a file of before, whatever its nodes hold). A value the converter wrote for the build is
// taken as it wrote it while the property is as it was, by the converter's own reading of the .max file, and from
// the property once the property was changed in the glTF.
bool nodePropChanged(const CJsonValue &extras, bool carriesProps, NLSCENEPROPS::TNodeProp prop)
{
	if (!carriesProps || (!extras.get(NLGLTF::NodePropsConvertedMember) && !extras.get(NLGLTF::NodePropsMember)))
		return false;
	return NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(&extras), prop)
	    != NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(&extras, NLGLTF::NodePropsConvertedMember), prop);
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
	if (nodePropChanged(*extras, fileCarriesProps(doc), NLSCENEPROPS::CameraCollision))
	{
		// (as the mesh build of the .max file reads it: SCENELIB's buildBaseMeshInterface)
		const sint32 cameraCol = NLSCENEPROPS::nodePropInt(NLGLTF::CGltfNodeProps(extras), NLSCENEPROPS::CameraCollision);
		bbm.CollisionMeshGeneration = cameraCol >= 3 ? CMeshBase::ForceCameraCol : (CMeshBase::TCameraCollisionGenerate)cameraCol;
	}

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
void mrmParamsFromExtras(const CJsonValue &extras, bool carriesProps, CMRMParameters &parameters)
{
	parameters.NLods = (uint)extras.getInt("nel_mrm_nlods", 11);
	parameters.Divisor = (uint)extras.getInt("nel_mrm_divisor", 20);
	parameters.SkinReduction = (CMRMParameters::TSkinReduction)extras.getInt("nel_mrm_skin_reduction", CMRMParameters::SkinReductionMax);
	parameters.DistanceFinest = (float)extras.getDouble("nel_mrm_dist_finest", 5.0);
	parameters.DistanceMiddle = (float)extras.getDouble("nel_mrm_dist_middle", 30.0);
	parameters.DistanceCoarsest = (float)extras.getDouble("nel_mrm_dist_coarsest", 200.0);
	// A number that was changed in the glTF, as the build of the .max file reads it (buildMRMParameters)
	const NLGLTF::CGltfNodeProps props(&extras);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmSteps))
		parameters.NLods = (uint)NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmSteps);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDivisor))
		parameters.Divisor = (uint)NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmDivisor);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmSkinReduction))
	{
		switch (NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmSkinReduction))
		{
		case 0:
			parameters.SkinReduction = CMRMParameters::SkinReductionMin;
			break;
		case 1:
			parameters.SkinReduction = CMRMParameters::SkinReductionMax;
			break;
		case 2:
			parameters.SkinReduction = CMRMParameters::SkinReductionBest;
			break;
		}
	}
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistFinest))
		parameters.DistanceFinest = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistFinest);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistMiddle))
		parameters.DistanceMiddle = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistMiddle);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistCoarsest))
		parameters.DistanceCoarsest = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistCoarsest);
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
	{
		mrmParamsFromExtras(slotExtras, fileCarriesProps(doc), parameters);
		// (numbers the builder would end the program on: no shape, as the build of the .max file)
		const std::string problem = mrmParametersProblem(parameters);
		if (!problem.empty())
		{
			if (err) *err = problem;
			return NULL;
		}
	}
	return buildMeshGeom(mb, numMaxMaterial, wantMrm, parameters);
}

// A value the build reads of a node: the property the node stores, or the table's default, in a file that carries
// the properties of its nodes (fromProps); else the value the converter wrote for the build, in a file written
// before it did.
bool nodeBool(const CJsonValue &extras, bool fromProps, NLSCENEPROPS::TNodeProp prop, const char *key, bool def)
{
	return fromProps ? NLSCENEPROPS::nodePropBool(NLGLTF::CGltfNodeProps(&extras), prop) : extras.getBool(key, def);
}

float nodeFloat(const CJsonValue &extras, bool fromProps, NLSCENEPROPS::TNodeProp prop, const char *key, double def)
{
	return fromProps ? NLSCENEPROPS::nodePropFloat(NLGLTF::CGltfNodeProps(&extras), prop) : (float)extras.getDouble(key, def);
}

// The properties of a node whose value in effect is not the one the file was converted with
void changedNodeProps(const CJsonValue *extras, std::vector<NLSCENEPROPS::TNodeProp> &out)
{
	out.clear();
	const NLGLTF::CGltfNodeProps now(extras);
	const NLGLTF::CGltfNodeProps converted(extras, NLGLTF::NodePropsConvertedMember);
	for (uint p = 0; p < (uint)NLSCENEPROPS::NodePropCount; ++p)
		if (!(NLSCENEPROPS::nodePropValue(now, (NLSCENEPROPS::TNodeProp)p) == NLSCENEPROPS::nodePropValue(converted, (NLSCENEPROPS::TNodeProp)p)))
			out.push_back((NLSCENEPROPS::TNodeProp)p);
}

// "the NeL property '<key>' of the node '<name>' was <value> when the file was converted and is <value> now"
std::string changedPropText(const CJsonValue &node, NLSCENEPROPS::TNodeProp prop)
{
	const CJsonValue *extras = node.get("extras");
	return "the NeL property '" + std::string(NLSCENEPROPS::nodePropDesc(prop).Key) + "' of the node '" + printableName(node.getString("name", "")) + "' was "
	    + NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(extras, NLGLTF::NodePropsConvertedMember), prop).toString() + " when the file was converted and is "
	    + NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(extras), prop).toString() + " now";
}

// Whether a changed property of a node may give the file an output of a kind it does not hold yet (kind: one
// NLSCENEPROPS::TKeptOutput): with the change the node is set up as the process of that kind takes a node, as far
// as its own properties and its place in the tree say (topLevel: it has no parent node). Each case is the test the
// process itself makes before it builds; what its build then makes of the node, only that build can tell, so a
// node that passes here may still give nothing.
bool mayGiveKeptOutput(const CJsonValue *extras, bool topLevel, NLSCENEPROPS::TNodeProp prop, uint32 kind)
{
	using namespace NLSCENEPROPS;
	const NLGLTF::CGltfNodeProps now(extras);
	const bool flaggedOffChanged = prop == DontExport;
	const bool flaggedOff = nodePropBool(now, DontExport);
	// what the object of the node is (nel_class), for the processes that take or leave a node by it
	const std::string objectClass = extras ? extras->getString("nel_class", "") : std::string();
	switch (kind)
	{
	case KeptInstanceGroups:
		// (the instance group process: a node with a group name whose object is geometry, a light or a helper; it
		// does not read the switch that keeps a node out of the export)
		return prop == InstanceGroup && !nodePropString(now, InstanceGroup).empty() && objectClass != "shape" && objectClass != "camera"
		    && objectClass != "other" && !objectClass.empty();
	case KeptCollision:
		// (a node flagged Collision Exterior alone is selected and gives the mesh no geometry)
		return (prop == Collision || prop == CollisionExterior) && nodePropBool(now, Collision);
	case KeptVegetables:
		// (the vegetable process: a node at the top of the scene, flagged, and not flagged not to export; no
		// particle system)
		return (prop == Vegetable || flaggedOffChanged) && topLevel && nodePropBool(now, Vegetable) && !flaggedOff && objectClass != "particles";
	case KeptCharacterLods:
		// (the character LOD process: the same of its own flag; no patch, particle system or PACS primitive)
		return (prop == CharacterLod || flaggedOffChanged) && topLevel && nodePropBool(now, CharacterLod) && !flaggedOff && objectClass != "patch"
		    && objectClass != "particles" && objectClass != "pacs_box" && objectClass != "pacs_cylinder";
	case KeptSkeletonWeights:
		return prop == ExportSwt && nodePropBool(now, ExportSwt);
	case KeptAnimation:
		return prop == ExportNodeAnimation && nodePropBool(now, ExportNodeAnimation);
	case KeptShapeAnimations:
		// (the shape process writes the default animation of a node flagged for it that none of the three switches
		// keeps out: SHAPEANIM::isAnimToBeExported)
		return (prop == AutomaticAnimation || flaggedOffChanged || prop == Collision || prop == CollisionExterior) && nodePropBool(now, AutomaticAnimation)
		    && !flaggedOff && !nodePropBool(now, Collision) && !nodePropBool(now, CollisionExterior);
	// (no property makes a PACS primitive of a node; the skeleton process takes the node named Bip01 and reads no
	// switch of it; a zone comes with its node)
	case KeptPacsPrimitives:
	case KeptSkeleton:
		return false;
	case KeptZones:
		// (a zone is made of a patch node)
		return flaggedOffChanged && objectClass == "patch";
	case KeptLightmapScene:
		// a node with LightMap materials becomes a receiver once it is a shape. (A light gives a file without a
		// receiver no lightmap scene: the scene is written for its receivers.)
		return (flaggedOffChanged || prop == Collision || prop == CollisionExterior || prop == AccelType) && extras && extras->getBool("nel_lightmap", false);
	// (a kind this function does not know: any change that may change it may give one)
	default:
		return true;
	}
}

// The outputs the file carries as the bytes the export of the .max file wrote at the conversion: the member of
// the asset extras of each kind, and its words in a message
struct SKept
{
	const char *Key;
	uint32 Kind;
	const char *What;
};
const SKept s_Kept[] = {
	{ "nel_igs", NLSCENEPROPS::KeptInstanceGroups, "the instance groups" }, { "nel_anim", NLSCENEPROPS::KeptAnimation, "the animation" },
	{ "nel_vegets", NLSCENEPROPS::KeptVegetables, "the vegetables" }, { "nel_clods", NLSCENEPROPS::KeptCharacterLods, "the character LODs" },
	{ "nel_cmbs", NLSCENEPROPS::KeptCollision, "the collision meshes" }, { "nel_swt", NLSCENEPROPS::KeptSkeletonWeights, "the skeleton weights" },
	{ "nel_pacs_prim", NLSCENEPROPS::KeptPacsPrimitives, "the PACS primitives" }, { "nel_skel", NLSCENEPROPS::KeptSkeleton, "the skeleton" },
	{ "nel_lmscene", NLSCENEPROPS::KeptLightmapScene, "the lightmap scene" }, { "nel_zones", NLSCENEPROPS::KeptZones, "the zones" },
	{ "nel_shape_anims", NLSCENEPROPS::KeptShapeAnimations, "the default animations of the shapes" }
};

// The first changed property of a node that the build of the shapes does not read from the node
// (NLSCENEPROPS::nodePropBuiltFromGltf); NodePropCount when there is none
NLSCENEPROPS::TNodeProp firstChangeNotBuilt(const std::vector<NLSCENEPROPS::TNodeProp> &changed, bool wholeShape)
{
	// (a property the shape process does not read changes no shape, in the .max file as here). A shape the file
	// holds whole as the conversion made it (a water surface, a remanence, a flare) follows the switches that
	// select its node, and no other property.
	for (size_t i = 0; i < changed.size(); ++i)
	{
		if (!NLSCENEPROPS::nodePropReadByShapeProcess(changed[i]))
			continue;
		if (wholeShape ? !NLSCENEPROPS::nodePropSelectsShape(changed[i]) : !NLSCENEPROPS::nodePropBuiltFromGltf(changed[i]))
			return changed[i];
	}
	return NLSCENEPROPS::NodePropCount;
}

// Whether the shape of a node is one the file holds whole (its bytes, or the parameters of a water surface, a
// remanence or a flare)
bool isWholeShape(const CJsonValue &extras)
{
	const std::string shapeClass = extras.getString("nel_shape_class", "");
	return !extras.getString("nel_shape_blob", "").empty() || shapeClass == "water" || shapeClass == "remanence" || shapeClass == "flare";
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

uint32 nelGltfKeptOutputs(const NLGLTF::CJsonValue &root)
{
	const CJsonValue *asset = root.get("asset");
	const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
	uint32 mask = 0;
	for (size_t k = 0; assetExtras && assetExtras->isObject() && k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		if (assetExtras->get(s_Kept[k].Key))
			mask |= s_Kept[k].Kind;
	return mask;
}

uint32 nelGltfKeptOutputsChangedBy(const NLGLTF::CJsonValue &root, NLSCENEPROPS::TNodeProp prop)
{
	uint32 mask = NLSCENEPROPS::nodePropKeptOutputs(prop) & nelGltfKeptOutputs(root);
	// The zones of a ligo brick (zoneligos/<name>.ligozone): the brick flow of the zone process takes the patch of the
	// file whether it is flagged not to export or not
	if (prop == NLSCENEPROPS::DontExport && (mask & NLSCENEPROPS::KeptZones))
	{
		const CJsonValue *asset = root.get("asset");
		const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
		const CJsonValue *zones = assetExtras ? assetExtras->get("nel_zones") : NULL;
		for (size_t i = 0; zones && zones->isArray() && i < zones->size(); ++i)
			if (zones->at(i)->getString("name", "").compare(0, 10, "zoneligos/") == 0)
				mask &= ~(uint32)NLSCENEPROPS::KeptZones;
	}
	return mask;
}

void nelGltfLodMasters(const NLGLTF::CJsonValue &root, std::vector<std::vector<uint> > &masters)
{
	const CJsonValue *nodes = root.get("nodes");
	const size_t count = nodes && nodes->isArray() ? nodes->size() : 0;
	masters.assign(count, std::vector<uint>());
	// the nodes by the name of the scene in lower case, as the export finds a level: the last node of a name, and how many
	// have it
	std::map<std::string, size_t> byLowerName;
	std::map<std::string, uint> ofLowerName;
	for (size_t ni = 0; ni < count; ++ni)
	{
		const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
		const std::string own = nodes->at(ni)->getString("name", "");
		const std::string lower = NLMISC::toLowerAscii(nodeExtras ? nodeExtras->getString("nel_name", own) : own);
		byLowerName[lower] = ni;
		++ofLowerName[lower];
	}
	for (size_t ni = 0; ni < count; ++ni)
	{
		const CJsonValue *extras = nodes->at(ni)->get("extras");
		if (!extras || !extras->get("nel_shape_name") || isWholeShape(*extras))
			continue;
		std::vector<size_t> levels;
		bool ambiguous = false;
		const uint lodCount = (uint)extras->getInt("nel_lod_count", 0);
		for (uint l = 0; l < lodCount && l < 10 && !ambiguous; ++l)
		{
			const std::string name = extras->getString(NLMISC::toString("nel_lod_name_%u", l).c_str(), "");
			const std::string lower = NLMISC::toLowerAscii(name);
			std::map<std::string, size_t>::const_iterator it = name.empty() ? byLowerName.end() : byLowerName.find(lower);
			if (it == byLowerName.end())
				continue;
			// (a name several nodes have: the export builds no shape of the list)
			ambiguous = ofLowerName[lower] > 1;
			levels.push_back(it->second);
		}
		for (size_t l = 0; l < levels.size() && !ambiguous; ++l)
			if (std::find(masters[levels[l]].begin(), masters[levels[l]].end(), (uint)ni) == masters[levels[l]].end())
				masters[levels[l]].push_back((uint)ni);
	}
}

void nelGltfKeptOutputWords(uint32 mask, std::vector<std::string> &words)
{
	words.clear();
	for (size_t k = 0; k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		if (mask & s_Kept[k].Kind)
			words.push_back(s_Kept[k].What);
}

bool nelGltfHoldsWholeShape(const NLGLTF::CJsonValue &nodeExtras)
{
	return isWholeShape(nodeExtras);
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
	// A property that names a node by a name several nodes have: a mistake in the file, said once for the scene,
	// as the export of the .max file says it. The shape that follows such a reference is not built (below).
	if (nodes && nodes->isArray())
	{
		std::vector<std::string> mistakes;
		NLGLTF::ambiguousNodeReferences(*nodes, mistakes);
		for (size_t i = 0; i < mistakes.size(); ++i)
			fprintf(stderr, "%s\n", mistakes[i].c_str());
	}
	// The layout of the NeL data (the converter writes it into the asset; a file without it is of the first)
	int layout = 1;
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
		layout = assetExtras ? (int)assetExtras->getInt("nel_layout", 1) : 1;
		if (layout > NLGLTF::NelDataLayout)
		{
			fprintf(stderr, "ERROR: %s: the file has the layout %d of the NeL data, and this build reads up to the layout %d: it is written by a newer "
			                "converter than this tool. Nothing of it is written\n",
			    settings.SourceFilePath.c_str(), layout, NLGLTF::NelDataLayout);
			return EXIT_FAILURE;
		}
		// (a file from before the placement of the maps went into its texture coordinates is built as it is)
		if (!NLGLTF::unplacedTexCoordsNote(layout).empty())
			fprintf(stderr, "WARNING: %s: the file %s\n", settings.SourceFilePath.c_str(), NLGLTF::unplacedTexCoordsNote(layout).c_str());
	}

	// A file whose nodes carry the NeL properties they store (layout 3 of the NeL data): the properties
	// are what this build reads, as the exporters read them from the .max file, so that a switch set in the glTF
	// does what it does there. What the file holds only as it was built at the conversion follows no change: a
	// node keeps its properties as they were then (nel_props_converted), and where one differs now
	//   - an output the file carries as bytes (instance groups, collision, animation, ...) is not written when a
	//     changed property may change it (nodePropKeptOutputs): an error per such kind the file has, with the change;
	//   - the shape of a node is built only when every change of the node that the shape process reads at all
	//     (nodePropReadByShapeProcess) is of a property this build reads from the node (nodePropBuiltFromGltf): an
	//     error of the node else.
	bool carriesProps = false;
	uint32 staleOutputs = 0;
	std::vector<std::vector<NLSCENEPROPS::TNodeProp> > changedOfNode(nodes ? nodes->size() : 0);
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
		carriesProps = layout >= 3;
		// A file of the layout before carries the properties of its nodes already, and its build inputs alone are
		// what this build and the editor's import read of it: said once, so that an edit of them is not expected to count
		if (!carriesProps)
		{
			uint withProps = 0;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
				withProps += nodeExtras && nodeExtras->get(NLGLTF::NodePropsMember) ? 1 : 0;
			}
			if (withProps)
				fprintf(stderr, "WARNING: %s: the file has the layout %d of the NeL data: the NeL properties of its nodes (nel_props, on %u nodes) are "
				                "not read from it, and a change of them changes nothing. Convert the .max file again for a file whose "
				                "properties count\n",
				    settings.SourceFilePath.c_str(), layout, withProps);
		}
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
			changedNodeProps(nodes->at(ni)->get("extras"), changedOfNode[ni]);
		const SKept *const kept = s_Kept;
		// (the nodes that are a child of another: the others are at the top of the scene)
		std::vector<bool> childNode(nodes ? nodes->size() : 0, false);
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
		{
			const CJsonValue *children = nodes->at(ni)->get("children");
			for (size_t c = 0; children && children->isArray() && c < children->size(); ++c)
			{
				const sint64 child = children->at(c)->isInt() ? children->at(c)->asInt() : -1;
				if (child >= 0 && (size_t)child < childNode.size())
					childNode[(size_t)child] = true;
			}
		}
		// The nodes with LightMap materials: a receiver of the lightmap scene, each, once it gives a shape. A file
		// that has such nodes and no lightmap scene is one where none of them gave a shape at the conversion (or
		// that was converted without lighting): a change of a property this build reads from the node may make one
		// build that did not (the numbers of an MRM the builder did not take), the node itself or the multi-LOD
		// shape it is a level of, and the scene of the .max file then has a receiver.
		uint lightmapNodes = 0;
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
		{
			const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
			lightmapNodes += nodeExtras && nodeExtras->getBool("nel_lightmap", false) ? 1 : 0;
		}
		// What a change of each row leaves out of the outputs the file holds (nelGltfKeptOutputsChangedBy: the zones of a
		// ligo brick, which the brick flow of the zone process writes whether its patch is flagged not to export or not,
		// stay; the editor says the same beside the row)
		std::vector<uint32> keptChangedBy(carriesProps ? (size_t)NLSCENEPROPS::NodePropCount : 0, 0);
		for (size_t p = 0; p < keptChangedBy.size(); ++p)
			keptChangedBy[p] = nelGltfKeptOutputsChangedBy(doc.Json, (NLSCENEPROPS::TNodeProp)p);
		for (size_t k = 0; carriesProps && k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		{
			// (an output the caller does not ask for is not missed)
			if (kept[k].Kind == NLSCENEPROPS::KeptShapeAnimations && settings.ShapeAnimDirectoryPath.empty())
				continue;
			// the file has this kind: any change that may change it; it has none: a change that may give it one
			const bool has = assetExtras->get(kept[k].Key) != NULL;
			uint changes = 0;
			std::string first;
			bool firstByBuild = false;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				for (size_t c = 0; c < changedOfNode[ni].size(); ++c)
				{
					const NLSCENEPROPS::TNodeProp prop = changedOfNode[ni][c];
					const bool counts = has ? (keptChangedBy[prop] & kept[k].Kind) != 0
					                        : (NLSCENEPROPS::nodePropKeptOutputs(prop) & kept[k].Kind) != 0
					        && mayGiveKeptOutput(nodes->at(ni)->get("extras"), !childNode[ni], prop, kept[k].Kind);
					const bool byBuild = !counts && !has && kept[k].Kind == NLSCENEPROPS::KeptLightmapScene && lightmapNodes
					    && NLSCENEPROPS::nodePropBuiltFromGltf(prop);
					if (!counts && !byBuild)
						continue;
					if (!changes)
					{
						first = changedPropText(*nodes->at(ni), prop);
						firstByBuild = byBuild;
					}
					++changes;
				}
			}
			if (!changes)
				continue;
			staleOutputs |= kept[k].Kind;
			const std::string more = changes > 1 ? NLMISC::toString(" (%u such properties differ in all)", changes) : std::string();
			if (has)
				fprintf(stderr, "ERROR: %s: %s: not written. That data of this file was made from the .max file when it was converted, and %s%s. "
				                "A build from the glTF does not make it from the nodes yet: set the property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, first.c_str(), more.c_str());
			else if (firstByBuild)
				fprintf(stderr, "ERROR: %s: %s: this file holds none: none of its %u nodes with LightMap materials was a receiver of lightmaps "
				                "when the file was converted. And %s%s, which the build reads from the node: a shape that is built now where none "
				                "was then takes lightmaps, and a build from the glTF does not make the lightmap scene from the nodes yet: set the "
				                "property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, lightmapNodes, first.c_str(), more.c_str());
			else
				fprintf(stderr, "ERROR: %s: %s: this file holds none, and %s%s, which sets the node up for that data. Whether the scene then has "
				                "some is for the build of that data to tell, and a build from the glTF does not make it from the nodes yet: set the "
				                "property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, first.c_str(), more.c_str());
			ret = EXIT_FAILURE;
		}
	}

	// Instance groups: the asset-level nel_igs blob list carries each CInstanceGroup's exact
	// serial stream (dual representation — the per-node nel_ig_name tags are the editable
	// view; rebuilding an edited ig from them is future work, the blob is authoritative).
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		const CJsonValue *igs = aex && !(staleOutputs & NLSCENEPROPS::KeptInstanceGroups) ? aex->get("nel_igs") : NULL;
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
		const CJsonValue *anim = aex && !(staleOutputs & NLSCENEPROPS::KeptAnimation) ? aex->get("nel_anim") : NULL;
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

	// The default animations of the shapes (nel_shape_anims): one file per node flagged for automatic animation, named
	// after the node, as the shape process writes them. Written where the caller names their folder, as the shape
	// export writes them only with its animation folder.
	if (!settings.ShapeAnimDirectoryPath.empty())
	{
		const CJsonValue *asset = doc.Json.get("asset");
		const CJsonValue *aex = asset ? asset->get("extras") : NULL;
		const CJsonValue *anims = aex && !(staleOutputs & NLSCENEPROPS::KeptShapeAnimations) ? aex->get("nel_shape_anims") : NULL;
		// A file of a layout before the third was written by a converter that carried no default animation, whatever
		// the scene has. Where its nodes say that the scene has some, they are missing from this export, which the
		// export of the .max file writes: said, as what else such a file lacks is said.
		if (!carriesProps && !(aex && aex->get("nel_shape_anims")))
		{
			uint flagged = 0;
			std::string first;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
				if (!nodeExtras
				    || (!nodeExtras->getBool("nel_auto_anim", false) && !NLSCENEPROPS::nodePropBool(NLGLTF::CGltfNodeProps(nodeExtras), NLSCENEPROPS::AutomaticAnimation)))
					continue;
				if (!flagged)
					first = printableName(nodes->at(ni)->getString("name", ""));
				++flagged;
			}
			if (flagged)
			{
				// (an output the file cannot give, as a kept output a change made stale: the shapes of these nodes
				// keep their automatic animation, and the export of the .max file writes the animations)
				fprintf(stderr, "ERROR: %s: the default animations of the objects: not written. The file has the layout %d of the NeL data, "
				                "written by a converter that did not carry them, and %u of its nodes are flagged for automatic animation (the "
				                "first: '%s'). Convert the .max file again for a file that holds them\n",
				    settings.SourceFilePath.c_str(), layout, flagged, first.c_str());
				ret = EXIT_FAILURE;
			}
		}
		const std::string animDir = CPath::standardizePath(settings.ShapeAnimDirectoryPath, true);
		if (anims && anims->size())
			CFile::createDirectoryTree(animDir);
		for (size_t i = 0; anims && i < anims->size(); ++i)
		{
			const CJsonValue *e = anims->at(i);
			const std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (name.empty() || !hexToBytes(e->getString("data", ""), bytes) || bytes.empty())
			{
				fprintf(stderr, "ERROR: bad nel_shape_anims entry %u\n", (uint)i);
				ret = EXIT_FAILURE;
				continue;
			}
			if (!usableOutputName(name + ".anim", "default animation", name, ret))
				continue;
			std::string werr;
			if (writeBlobFile(animDir + name + ".anim", bytes, &werr))
				++stats.Anims;
			else
			{
				fprintf(stderr, "ERROR: %s%s.anim: %s\n", animDir.c_str(), name.c_str(), werr.c_str());
				ret = EXIT_FAILURE;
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
		static const uint32 kListKinds[3] = { NLSCENEPROPS::KeptVegetables, NLSCENEPROPS::KeptCharacterLods, NLSCENEPROPS::KeptCollision };
		for (uint li = 0; aex && li < 3; ++li)
		{
			if (staleOutputs & kListKinds[li])
				continue;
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
		static const uint32 kSingleKinds[4] = { NLSCENEPROPS::KeptSkeletonWeights, NLSCENEPROPS::KeptPacsPrimitives, NLSCENEPROPS::KeptSkeleton,
			NLSCENEPROPS::KeptLightmapScene };
		for (uint si = 0; aex && si < 4; ++si)
		{
			if (staleOutputs & kSingleKinds[si])
				continue;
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
		const CJsonValue *zones = aex && !(staleOutputs & NLSCENEPROPS::KeptZones) ? aex->get("nel_zones") : NULL;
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

	// Case-insensitive node lookup for multilod slave resolution, by the name the node has in the scene (nel_name
	// where the file writes the node under another name). A LOD list that names a name several nodes have gives no
	// shape, as in the build from the .max file (MAXSHAPE::buildNodeShape): which of them is meant is in neither file
	std::map<std::string, size_t> nodesByLowerName;
	std::map<std::string, uint> nodesOfLowerName;
	for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
	{
		const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
		const std::string own = nodes->at(ni)->getString("name", "");
		const std::string lower = NLMISC::toLowerAscii(nodeExtras ? nodeExtras->getString("nel_name", own) : own);
		nodesByLowerName[lower] = ni;
		++nodesOfLowerName[lower];
	}

	for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
	{
		const CJsonValue *node = nodes->at(ni);
		const CJsonValue *extras = node->get("extras");
		if (!extras)
			continue;
		std::string name = node->getString("name", "");
		if (carriesProps)
		{
			// A node with the data of a shape gives one unless a switch of its own says otherwise, as the shape
			// process selects a node of the .max file (SCENELIB::shapeProcessSwitchedOff)
			if (!extras->get("nel_shape_name"))
				continue;
			// (a node its switches keep out gives no shape whatever else changed on it: nothing of it is refused)
			if (NLSCENEPROPS::nodeShapeSwitch(NLGLTF::CGltfNodeProps(extras)) != NLSCENEPROPS::NodeGivesShape)
				continue;
			const NLSCENEPROPS::TNodeProp notBuilt = firstChangeNotBuilt(changedOfNode[ni], isWholeShape(*extras));
			if (notBuilt != NLSCENEPROPS::NodePropCount)
			{
				fprintf(stderr, "ERROR: %s: the shape of the node '%s' is not written: %s, and a build from the glTF does not read that property "
				                "from the node yet (what it gave is in the data of the conversion): set it in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), changedPropText(*node, notBuilt).c_str());
				stats.skip("property-changed");
				ret = EXIT_FAILURE;
				continue;
			}
		}
		else if (!extras->getBool("nel_shape", false))
			continue;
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
			                           "(the layouts from 2 have them). Convert the .max file again",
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
			std::string changedSlot;
			std::string ambiguousSlot;
			std::string notCarriedSlot;
			// the LOD nodes whose level the file does not carry for this node: a LOD node of several nodes has its mesh
			// in the space of the first of them, and this node places it otherwise (the converter said so)
			std::set<std::string> notCarried;
			{
				const CJsonValue *nc = extras->get("nel_lod_not_carried");
				for (size_t k = 0; nc && nc->isArray() && k < nc->size(); ++k)
					notCarried.insert(NLMISC::toLowerAscii(nc->at(k)->asString()));
			}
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
				if (it != nodesByLowerName.end() && nodesOfLowerName[NLMISC::toLowerAscii(slaveName)] > 1)
				{
					ambiguousSlot = NLMISC::toString("its LOD list names '%s', and %u nodes of the scene have that name", slaveName.c_str(),
					    nodesOfLowerName[NLMISC::toLowerAscii(slaveName)]);
					break;
				}
				if (it == nodesByLowerName.end())
				{
					fprintf(stderr, "WARNING: multilod '%s': slave LOD '%s' not found\n",
					        name.c_str(), slaveName.c_str());
					continue;
				}
				const CJsonValue *slave = nodes->at(it->second);
				if (carriesProps && firstChangeNotBuilt(changedOfNode[it->second], false) != NLSCENEPROPS::NodePropCount)
				{
					changedSlot = changedPropText(*slave, firstChangeNotBuilt(changedOfNode[it->second], false));
					break;
				}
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
				if (notCarried.count(NLMISC::toLowerAscii(slaveName)))
				{
					notCarriedSlot = slaveName;
					break;
				}
				slots.push_back(std::make_pair(slave, mesh));
			}
			if (!notCarriedSlot.empty())
			{
				fprintf(stderr, "ERROR: %s: the shape of the node '%s' is not written: its LOD node '%s' is a LOD node of another node too, which places it "
				                "otherwise, and the file carries its mesh in the space of that node alone. Build the shape from the .max file, or give each "
				                "of the two a LOD node of its own\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), printableName(notCarriedSlot).c_str());
				stats.skip("lod-not-carried");
				ret = EXIT_FAILURE;
				continue;
			}
			if (!changedSlot.empty())
			{
				fprintf(stderr, "ERROR: %s: the shape of the node '%s' is not written: %s, and a build from the glTF does not read that property "
				                "from the node yet (what it gave is in the data of the conversion): set it in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), changedSlot.c_str());
				stats.skip("property-changed");
				ret = EXIT_FAILURE;
				continue;
			}
			if (!ambiguousSlot.empty())
			{
				fprintf(stderr, "ERROR: node '%s': its shape is not built: %s (the ASSET ERROR of this node says which)\n",
				    printableName(name).c_str(), ambiguousSlot.c_str());
				stats.skip("ambiguous-lod-name");
				ret = EXIT_FAILURE;
				continue;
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
			// A file of a layout from before the meshes of LOD nodes were in the space of the node with the LOD list has
			// the level of a LOD node in that node's own space, and does not say whether the node is placed otherwise:
			// no shape with such a level (a shape whose LOD nodes give none is built as it was)
			if (layout < NLGLTF::LodLevelsPlacedLayout)
			{
				std::string lodNode;
				for (size_t s = 0; s < slots.size() && lodNode.empty(); ++s)
					if (slots[s].first != node)
						lodNode = slots[s].first->getString("name", "");
				if (!lodNode.empty())
				{
					nodeNotBuilt(settings, stats, ret, "layout", name,
					    NLMISC::toString("it is a multi-LOD shape with a level of the LOD node '%s', and the file has the layout %d of the NeL data: it was "
					                     "written before LOD levels were placed in the space of the node with the LOD list (the layouts from %d have them "
					                     "there), so the level may stand elsewhere than in the game. Convert the .max file again",
					        printableName(lodNode).c_str(), layout, NLGLTF::LodLevelsPlacedLayout));
					continue;
				}
			}

			try
			{
				CMeshMultiLod::CMeshMultiLodBuild mlBuild;
				mlBuild.StaticLod = !nodeBool(*extras, carriesProps, NLSCENEPROPS::LodDynamicMesh, "nel_lod_dynamic_mesh", false);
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
				// (MRM numbers of a slot that the builder does not take: an error of the values, said of the node that
				// holds them as the build of the .max file says it, and no file to write again)
				std::string mrmProblem;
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
					slot.DistMax = nodeFloat(*sx, carriesProps, NLSCENEPROPS::LodDistMax, "nel_lod_dist_max", 1000.0);
					slot.BlendLength = nodeFloat(*sx, carriesProps, NLSCENEPROPS::LodBlendLength, "nel_lod_blend_length", 0.0);
					slot.Flags = 0;
					if (nodeBool(*sx, carriesProps, NLSCENEPROPS::LodBlendIn, "nel_lod_blend_in", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn;
					if (nodeBool(*sx, carriesProps, NLSCENEPROPS::LodBlendOut, "nel_lod_blend_out", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;
					if (sx->getBool("nel_lod_coarse_mesh", false))
						slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh;
					// the render passes of the slot, from the materials of its node as the direct route sets them
					slot.Flags |= NLGLTF::lodSlotOpacityFlags(base.Materials, firstMaterial, slotMaterials);
					if (sx->getBool("nel_lod_mrm", false))
					{
						CMRMParameters slotParameters;
						mrmParamsFromExtras(*sx, carriesProps, slotParameters);
						mrmProblem = mrmParametersProblem(slotParameters);
						if (!mrmProblem.empty())
						{
							if (slots[s].first != node)
								mrmProblem = "its LOD '" + printableName(slots[s].first->getString("name", "")) + "': " + mrmProblem;
							slotFail = true;
							break;
						}
					}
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
					if (!mrmProblem.empty())
					{
						stats.skip("mrm-numbers");
						fprintf(stderr, "ERROR: node '%s': its shape is not built: %s\n", printableName(name).c_str(), mrmProblem.c_str());
						ret = EXIT_FAILURE;
					}
					else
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
				{
					mrmParamsFromExtras(*extras, carriesProps, parameters);
					// (numbers the builder would end the program on: no shape, as the build of the .max file)
					const std::string problem = mrmParametersProblem(parameters);
					if (!problem.empty())
					{
						for (size_t k = 0; k < bsList.size(); ++k)
							delete bsList[k];
						stats.skip("mrm-numbers");
						fprintf(stderr, "ERROR: node '%s': its shape is not built: %s\n", printableName(name).c_str(), problem.c_str());
						ret = EXIT_FAILURE;
						continue;
					}
				}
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

		if (nodeBool(*extras, carriesProps, NLSCENEPROPS::AnimatedMaterials, "nel_animated_materials", false))
		{
			for (uint i = 0; i < matNames.size(); ++i)
			{
				sint dstMatId = i < materialRemap.size() ? materialRemap[i] : (sint)i;
				if (dstMatId >= 0)
					meshBase->setAnimatedMaterial((uint)dstMatId, matNames[i]);
			}
		}
		if (nodeBool(*extras, carriesProps, NLSCENEPROPS::AutomaticAnimation, "nel_auto_anim", false))
			meshBase->setAutoAnim(true);
		if (lodCount == 0) // a multi-lod shape keeps the dist max its build takes from the last lod
			meshBase->setDistMax(nodeFloat(*extras, carriesProps, NLSCENEPROPS::LodDistMax, "nel_lod_dist_max", 1000.0));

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
