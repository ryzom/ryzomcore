/**
 * \file water_build.cpp
 * \brief See water_build.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7 (1M context)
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
#include "water_build.h"

#include "../pipeline_max_export_common/export_ids.h"

#include <cstdio>
#include <cstring>

#include <nel/misc/polygon.h>
#include <nel/misc/vector_2f.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/matrix.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_blend.h>

#include "mesh_eval.h"
#include "material_build.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/bitmap_tex.h"
#include "../pipeline_max/builtin/nel_mtl.h"
#include "../pipeline_max/builtin/nel_multi_bitmap.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMISC;
using namespace NL3D;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;
using namespace MATBUILD;
using MAXSCENE::decompMatrix;
using MAXSCENE::convertMatrix;

namespace WATERBUILD {

// -----------------------------------------------------------------------------
// The water values of the material: its parameters as the material extraction reads them
// (MATBUILD::nelMaterialParamsAtFileTime: the constants, the values at the time of the file of the controllers it
// evaluates, the export fallbacks), the values the material editor shows and writes; or the
// parameters a caller holds for it (MATBUILD::IMaterialParamsSource: the material editor's edited
// values). A material the extraction does not read (a script version without a parameter table)
// keeps the CWaterShape defaults.

static bool waterInt(const NLMTL::CMaterialParams *values, NLMTL::TParamId id, int &out)
{
	if (!values) return false;
	const NLMTL::CParamValue v = NLMTL::getParam(*values, id);
	out = v.type() == NLMTL::CParamValue::TypeBool ? (v.asBool() ? 1 : 0) : v.asInt();
	return true;
}

static bool waterFloat(const NLMTL::CMaterialParams *values, NLMTL::TParamId id, float &out)
{
	if (!values) return false;
	out = NLMTL::getParam(*values, id).asFloat();
	return true;
}

// A water texture from the file names of a NeL Multi Bitmap (1..8) or the path of a bitmap
static ITexture *waterTexture(bool multi, const std::string files[8], const std::string &path, const std::string &nodeName, const char *tag)
{
	if (multi)
	{
		uint numUsed = 0;
		for (uint l = 0; l < 8; ++l)
			if (!files[l].empty()) numUsed = l + 1;
		if (!numUsed)
		{
			fprintf(stderr, "WARNING: water '%s': %s NeL multi-bitmap has no slot filenames\n",
			        nodeName.c_str(), tag);
			return nullptr;
		}
		CTextureMultiFile *mf = new CTextureMultiFile(numUsed);
		for (uint k = 0; k < numUsed; ++k)
			if (!files[k].empty())
				mf->setFileName(k, NLMISC::CFile::getFilename(files[k]).c_str());
		return mf;
	}
	if (path.empty())
	{
		fprintf(stderr, "WARNING: water '%s': %s BitmapTex has no file name\n",
		    nodeName.c_str(), tag);
		return nullptr;
	}
	CTextureFile *tf = new CTextureFile;
	tf->setFileName(NLMISC::CFile::getFilename(path));
	return tf;
}

// Build a CTextureFile (bitmap texmap) or CTextureMultiFile (NeL Multi Bitmap with 1..8 file
// names) from a texmap reference. Returns NULL if the texmap is neither of these classes —
// water requires bitmap-compatible sources per the reference exporter's own gating
// (isClassIdCompatible + BMTEX_CLASS_ID checks, TRUE for the NeL Multi Bitmap too).
static ITexture *waterTextureFromTexmap(CSceneClass *texmap, const std::string &nodeName, const char *tag)
{
	if (!texmap) return nullptr;
	if (CNelMultiBitmap *multi = dynamic_cast<CNelMultiBitmap *>(texmap))
	{
		std::string files[8];
		for (uint k = 0; k < 8; ++k)
			multi->fileName(k, files[k]);
		return waterTexture(true, files, std::string(), nodeName, tag);
	}
	if (CBitmapTex *bitmap = dynamic_cast<CBitmapTex *>(texmap))
	{
		std::string path, err;
		if (!bitmap->path(path, err)) path.clear();
		return waterTexture(false, nullptr, path, nodeName, tag);
	}
	fprintf(stderr, "WARNING: water '%s': %s texmap class %s not a BitmapTex-compatible source\n",
	    nodeName.c_str(), tag, texmap->classDesc()->classId().toString().c_str());
	return nullptr;
}

// The same from a texture slot of held parameters
static ITexture *waterTextureFromSlot(const NLMTL::CTextureSlot &slot, const std::string &nodeName, const char *tag)
{
	if (slot.Kind == NLMTL::TexMapMultiBitmap) return waterTexture(true, slot.MultiFiles, std::string(), nodeName, tag);
	if (slot.Kind == NLMTL::TexMapBitmap) return waterTexture(false, nullptr, slot.File, nodeName, tag);
	fprintf(stderr, "WARNING: water '%s': %s texture slot holds no bitmap\n", nodeName.c_str(), tag);
	return nullptr;
}

// The matrix of the color map of a water shape, as the reference exporter plugin computes it in buildWaterShape: it takes
// the XY of a point of the plane of the water, in the space of the node, to its coordinates in the color map. Of the
// vertices of the mesh, the three CPolygon2D::getBestTriplet picks on their projection (\a projected, the vertices of the
// mesh in the space of the node, in their order), in the space of the node as the modelling program transforms a point; the
// coordinates of each are those of the first corner of a face, in the order of the faces, that is the vertex, in the map
// channel 1, through the placement of the map (NLMTL::placementMatrix: its value at the time of the file, as the export takes every
// placement), then with the crop of its bitmap and V turned as in the texture coordinates of a mesh; and the matrix is
// C * inverse(A), A of the three XY and C of the three coordinates, each with a third component of 1. False when the mesh
// has no coordinates of the map channel 1: the reference writes no shape then. (The exports of the reference export of
// 2019-2021 took the coordinates of the map vertex of the same number as the vertex, and the placement of a map that
// nothing had evaluated as the identity: this is the computation of the plugin of today.)
static bool colorMapMatrix(const SEvalMesh &mesh, const Matrix3M &objectToLocal, CPolygon2D &projected, const NLMTL::CTextureSlot &slot,
    NLMISC::CVector2f matrix[3])
{
	const std::map<int, SMapChannel>::const_iterator channel = mesh.Maps.find(1);
	if (channel == mesh.Maps.end() || channel->second.Verts.empty())
		return false;
	const SMapChannel &map = channel->second;
	uint index[3];
	projected.getBestTriplet(index[0], index[1], index[2]);
	const NLMTL::CUVMatrix placement = NLMTL::placementMatrix(slot);
	float cropU = 0.f, cropV = 0.f, cropW = 1.f, cropH = 1.f;
	if (slot.CropApply)
	{
		cropU = slot.CropU;
		cropV = slot.CropV;
		cropW = slot.CropW;
		cropH = slot.CropH;
	}
	NLMISC::CVector a[3], c[3];
	for (uint k = 0; k < 3; ++k)
	{
		const Point3M v = transformPoint(mesh.Verts[index[k]], objectToLocal);
		a[k].set(v.x, v.y, 1.f);
		Point3M uv = { 0.f, 0.f, 0.f };
		bool found = false;
		for (size_t f = 0; f < mesh.Faces.size() && f < map.Faces.size() && !found; ++f)
		{
			for (uint corner = 0; corner < 3 && !found; ++corner)
			{
				if (mesh.Faces[f].V[corner] != index[k])
					continue;
				found = true;
				if (map.Faces[f].T[corner] < map.Verts.size())
					uv = map.Verts[map.Faces[f].T[corner]];
			}
		}
		// uv * placement (the modelling program's Point3 * Matrix3)
		const float u = uv.x * placement.m[0][0] + uv.y * placement.m[1][0] + uv.z * placement.m[2][0] + placement.m[3][0];
		const float w = uv.x * placement.m[0][1] + uv.y * placement.m[1][1] + uv.z * placement.m[2][1] + placement.m[3][1];
		// (the crop, each coordinate one expression of the plugin, in double, rounded once)
		c[k].set((float)((double)u * cropW + cropU), (float)((1.0 - w) * cropH + cropV), 1.f);
	}
	// B = C * A.inverted() in the plugin's arithmetic (MAXSCENE::SPluginMatrix: the inverse of A by its cofactors and the
	// product, each entry rounded once)
	MAXSCENE::SPluginMatrix ma, mc;
	ma.setRot(a[0], a[1], a[2]);
	mc.setRot(c[0], c[1], c[2]);
	const MAXSCENE::SPluginMatrix mb = MAXSCENE::pluginMul(mc, MAXSCENE::pluginInverted(ma));
	matrix[0].set(mb.getI().x, mb.getI().y);
	matrix[1].set(mb.getJ().x, mb.getJ().y);
	matrix[2].set(mb.getK().x, mb.getK().y);
	return true;
}

NL3D::IShape *buildWaterShape(INode &node, SNodeTMCache &tmCache)
{
	std::string nodeName = SCENELIB::nodeName(node);
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);

	// The material must be a NeL material with bWater=1 (caller-gated via hasWaterMaterial).
	CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(materialOf(node));
	if (!mtl)
	{
		fprintf(stderr, "WARNING: water '%s': not a NeL material\n", nodeName.c_str());
		return nullptr;
	}
	const NLMTL::CMaterialParams *held = materialParamsSource() ? materialParamsSource()->materialParams(mtl) : nullptr;
	// the values: the held ones, else the extraction's
	NLMTL::CMaterialParams extracted;
	const NLMTL::CMaterialParams *values = held ? held : (nelMaterialParamsAtFileTime(mtl, extracted) ? &extracted : nullptr);
	std::vector<SPB2Block> mtlBlocks;
	readObjectPB2Blocks(mtl, mtlBlocks);

	// Diagnostic dump: PMB_WATER_DUMP=1 dumps the material's PB2 blocks (block index, param id,
	// type, value) — used to pin the water-specific param ids empirically against a corpus file.
	// Not the standing exporter behavior; enable per-run when investigating byte-identity.
	if (getenv("PMB_WATER_DUMP"))
	{
		fprintf(stderr, "=== PMB_WATER_DUMP '%s': %u PB2 blocks ===\n",
		        nodeName.c_str(), (uint)mtlBlocks.size());
		for (uint b = 0; b < mtlBlocks.size(); ++b)
		{
			fprintf(stderr, "  block[%u] id=%u count=%u\n", b,
			        mtlBlocks[b].BlockId, (uint)mtlBlocks[b].Params.size());
			for (std::map<uint16, SPB2Param>::const_iterator it = mtlBlocks[b].Params.begin();
			     it != mtlBlocks[b].Params.end(); ++it)
			{
				const SPB2Param &p = it->second;
				fprintf(stderr, "    param id=0x%02x type=0x%x const=%d ref=%d tab=%d",
				        p.Id, p.Type, p.HasConstant, p.RefBacked, p.IsTab);
				if (p.HasConstant)
				{
					uint16 basetype = p.Type & 0x7ff;
					if (basetype == PB2_FLOAT)
						fprintf(stderr, " F=%g", p.F[0]);
					else if (basetype == PB2_INT || basetype == PB2_BOOL || basetype == PB2_RADIOBTN_INDEX)
						fprintf(stderr, " I=%d", p.I);
					else if (basetype == PB2_RGBA || basetype == PB2_POINT3)
						fprintf(stderr, " (%g,%g,%g)", p.F[0], p.F[1], p.F[2]);
					else if (basetype == PB2_STRING || basetype == PB2_FILENAME)
						fprintf(stderr, " S='%s'", p.S.c_str());
				}
				fprintf(stderr, "\n");
			}
		}
	}

	// The reference exporter reads slot enables/textures at material scope; per the water
	// param table, water uses slots: 1=env-above (required), 2=env-above-alt (blend, optional),
	// 3=env-below (optional), 4=env-below-alt (optional), 5=bump (required), 6=displace
	// (required), 7=diffuse/color (optional).
	int enable[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	bool present[8] = { false, false, false, false, false, false, false, false };
	CSceneClass *texmap[8] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
	for (uint s = 0; s < 7; ++s)
	{
		if (held)
		{
			enable[s] = held->Slots[s].Enabled ? 1 : 0;
			present[s] = held->Slots[s].Kind != NLMTL::TexMapNone;
			continue;
		}
		waterInt(values, NLMTL::enableSlotParam(s), enable[s]);
		CParamBlock2 *textures = mtl->positionalBlock((uint)NLMTL::BlockTextures);
		const CParamBlock2::SParam *pt = textures ? textures->findParam(nelParamIdFor(mtl, NLMTL::textureParam(s))) : nullptr;
		if (pt)
			texmap[s] = textures->refValue(*pt);
		present[s] = texmap[s] != nullptr;
	}

	if (!enable[0] || !enable[4] || !enable[5])
	{
		fprintf(stderr, "SKIP water '%s': missing required slot enables (env+bump+displace)\n",
		        nodeName.c_str());
		return nullptr;
	}
	if (!present[0] || !present[4] || !present[5])
	{
		fprintf(stderr, "SKIP water '%s': missing required texmaps (env/bump/displace)\n",
		        nodeName.c_str());
		return nullptr;
	}
	// The color map (texture slot 7), as the reference exporter plugin builds it: from the map the slot holds, whether its
	// switch is on or off. The switch only makes the plugin check the class of the map: a map that is not a bitmap (a NeL
	// multi bitmap is one) in a slot switched on gives no shape
	if (present[6] && enable[6]
	    && !(held ? (held->Slots[6].Kind == NLMTL::TexMapBitmap || held->Slots[6].Kind == NLMTL::TexMapMultiBitmap)
	              : (dynamic_cast<CBitmapTex *>(texmap[6]) || dynamic_cast<CNelMultiBitmap *>(texmap[6]))))
	{
		const std::string source = MATBUILD::messageSource();
		fprintf(stderr, "SKIP water '%s'%s: its color map (texture slot 7) is switched on and is not a bitmap, and the reference export writes no shape then. "
		                "Put a bitmap in the slot, or switch the slot off\n",
		    nodeName.c_str(), source.empty() ? "" : (" in " + source).c_str());
		return nullptr;
	}

	// Evaluate the mesh (respects the modifier stack — XForm etc.).
	SEvalMesh mesh;
	if (!evalNodeMesh(node, mesh, nullptr))
	{
		fprintf(stderr, "WARNING: water '%s': mesh evaluation failed\n", nodeName.c_str());
		return nullptr;
	}
	if (mesh.Verts.empty())
	{
		fprintf(stderr, "WARNING: water '%s': mesh has no vertices\n", nodeName.c_str());
		return nullptr;
	}

	// objectTM = offsetTM * nodeTM; objectToLocal = objectTM * inverse(nodeTM). Same construction
	// as the mesh path uses in buildMeshInterface — the reference:
	//   invNodeTM = node.GetNodeTM(time); invNodeTM.Invert();
	//   objectTM = node.GetObjectTM(time);
	//   objectToLocal = objectTM * invNodeTM;
	// Then convertMatrix into NeL space and transform the verts (v goes to node-local).
	NLMISC::CMatrix toExportSpace;
	Matrix3M objectToLocal;
	{
		Matrix3M nodeTM = MAXSCENE::getNodeTM(&node, tmCache);
		Point3M opos;
		QuatM orot;
		ScaleValueM oscale;
		MAXSCENE::readObjectOffset(n, opos, orot, oscale);
		Matrix3M objectTM = objectMatrix(nodeTM, opos, orot, oscale);
		objectToLocal = objectTM * MAXSCENE::inverseNodeTM(&node, tmCache);
		convertMatrix(toExportSpace, objectToLocal);
	}

	// Build the polygon in node-local space (verts already in object space; project to Z=0
	// after transforming into node-local).
	CPolygon dest;
	dest.Vertices.reserve(mesh.Verts.size());
	for (uint i = 0; i < mesh.Verts.size(); ++i)
	{
		NLMISC::CVector v(mesh.Verts[i].x, mesh.Verts[i].y, mesh.Verts[i].z);
		dest.Vertices.push_back(toExportSpace * v);
	}

	// Project into 2D and build the convex hull. Same projection matrix the reference uses
	// (rows [1,0,0,0], [0,1,0,0], [0,0,0,0], [0,0,0,0] — drop Z).
	static const float proj[] = { 1, 0, 0, 0,
	                              0, 1, 0, 0,
	                              0, 0, 0, 0,
	                              0, 0, 0, 0 };
	NLMISC::CMatrix projMat;
	projMat.set(proj);
	CPolygon2D projDest(dest, projMat);
	CPolygon2D convexPoly;
	projDest.buildConvexHull(convexPoly);

	if (convexPoly.Vertices.size() < 3)
	{
		fprintf(stderr, "WARNING: water '%s': convex hull too small (%u verts)\n",
		        nodeName.c_str(), (uint)convexPoly.Vertices.size());
		return nullptr;
	}

	// Build the shape
	CWaterShape *ws = new CWaterShape;

	// Env maps — reference exporter's rule (see export_mesh.cpp:1879-1911):
	//   if (maxEnvMap):        envMap = maxEnvMap2 ? CTextureBlend(m1,m2) : buildATexture(m1)
	//   if (maxEnvMapUnder):   envMapUnder = maxEnvMapUnder2 ? CTextureBlend(...) : plain
	// The blend gate is TEXMAP presence (not the enable-slot flag) — the corpus's above-water
	// envmap on tr_water_00 is `CTextureBlend(waterenvmap.png, water_night_envmap.png)`, i.e.
	// the day/night blend that CWaterPoolManager::setBlend drives at runtime.
	const char *tags[7] = { "env", "env-alt", "env-under", "env-under-alt", "bump", "displace", "diffuse" };
	NLMISC::CSmartPtr<ITexture> envMap = nullptr;
	{
		ITexture *t0 = held ? waterTextureFromSlot(held->Slots[0], nodeName, tags[0]) : waterTextureFromTexmap(texmap[0], nodeName, tags[0]);
		if (t0)
		{
			if (present[1])
			{
				ITexture *t1 = held ? waterTextureFromSlot(held->Slots[1], nodeName, tags[1]) : waterTextureFromTexmap(texmap[1], nodeName, tags[1]);
				if (t1)
				{
					CTextureBlend *b = new CTextureBlend;
					b->setBlendTexture(0, t0);
					b->setBlendTexture(1, t1);
					envMap = b;
				}
				else
					envMap = t0;
			}
			else
				envMap = t0;
		}
	}
	NLMISC::CSmartPtr<ITexture> envMapUnder = nullptr;
	if (present[2])
	{
		ITexture *t0 = held ? waterTextureFromSlot(held->Slots[2], nodeName, tags[2]) : waterTextureFromTexmap(texmap[2], nodeName, tags[2]);
		if (t0)
		{
			if (present[3])
			{
				ITexture *t1 = held ? waterTextureFromSlot(held->Slots[3], nodeName, tags[3]) : waterTextureFromTexmap(texmap[3], nodeName, tags[3]);
				if (t1)
				{
					CTextureBlend *b = new CTextureBlend;
					b->setBlendTexture(0, t0);
					b->setBlendTexture(1, t1);
					envMapUnder = b;
				}
				else
					envMapUnder = t0;
			}
			else
				envMapUnder = t0;
		}
	}
	NLMISC::CSmartPtr<ITexture> bumpMap = held ? waterTextureFromSlot(held->Slots[4], nodeName, tags[4]) : waterTextureFromTexmap(texmap[4], nodeName, tags[4]);
	NLMISC::CSmartPtr<ITexture> displaceMap = held ? waterTextureFromSlot(held->Slots[5], nodeName, tags[5]) : waterTextureFromTexmap(texmap[5], nodeName, tags[5]);
	// (whether the switch of its slot is on or off, as above: a map of a slot switched off that is not a bitmap gives no
	// color map, and a line says so)
	NLMISC::CSmartPtr<ITexture> colorMap = nullptr;
	if (present[6])
		colorMap = held ? waterTextureFromSlot(held->Slots[6], nodeName, tags[6]) : waterTextureFromTexmap(texmap[6], nodeName, tags[6]);

	if (!envMap || !bumpMap || !displaceMap)
	{
		delete ws;
		return nullptr;
	}

	ws->setEnvMap(0, (ITexture *)envMap);
	if (envMapUnder != nullptr)
		ws->setEnvMap(1, (ITexture *)envMapUnder);
	ws->setHeightMap(0, (ITexture *)displaceMap);
	ws->setHeightMap(1, (ITexture *)bumpMap);

	// Bump/displace map scale + speed. Missing params → keep the CWaterShape defaults.
	NLMISC::CVector2f bumpScale(1.f, 1.f), bumpSpeed(0.f, 0.f);
	NLMISC::CVector2f dispScale(1.f, 1.f), dispSpeed(0.f, 0.f);
	waterFloat(values, NLMTL::P_fBumpUScale, bumpScale.x);
	waterFloat(values, NLMTL::P_fBumpVScale, bumpScale.y);
	waterFloat(values, NLMTL::P_fBumpUSpeed, bumpSpeed.x);
	waterFloat(values, NLMTL::P_fBumpVSpeed, bumpSpeed.y);
	waterFloat(values, NLMTL::P_fDisplaceMapUScale, dispScale.x);
	waterFloat(values, NLMTL::P_fDisplaceMapVScale, dispScale.y);
	waterFloat(values, NLMTL::P_fDisplaceMapUSpeed, dispSpeed.x);
	waterFloat(values, NLMTL::P_fDisplaceMapVSpeed, dispSpeed.y);
	ws->setHeightMapScale(0, dispScale);
	ws->setHeightMapScale(1, bumpScale);
	ws->setHeightMapSpeed(0, dispSpeed);
	ws->setHeightMapSpeed(1, bumpSpeed);

	// Whether the water takes the environment map of the scene above and under it: the material's switches
	// bWaterUseSceneEnvMapAbove and bWaterUseSceneEnvMapUnder, which the plugin reads by name (export_mesh.cpp:1967), off
	// where the material has none
	int useSceneEnvMapAbove = 0, useSceneEnvMapUnder = 0;
	waterInt(values, NLMTL::P_bWaterUseSceneEnvMapAbove, useSceneEnvMapAbove);
	waterInt(values, NLMTL::P_bWaterUseSceneEnvMapUnder, useSceneEnvMapUnder);
	ws->setUseSceneWaterEnvMap(0, useSceneEnvMapAbove != 0);
	ws->setUseSceneWaterEnvMap(1, useSceneEnvMapUnder != 0);

	// Color map: set when the slot 7 holds a bitmap, its switch on or off, with the matrix that takes the plane of the water
	// to its coordinates (colorMapMatrix)
	if (colorMap != nullptr)
	{
		NLMTL::CTextureSlot slot;
		if (held)
		{
			slot = held->Slots[6];
		}
		else
		{
			std::vector<std::string> messages;
			extractTexMapObject(texmap[6], slot, messages);
			for (size_t i = 0; i < messages.size(); ++i)
				fprintf(stderr, "WARNING: water '%s': its color map: %s\n", nodeName.c_str(), messages[i].c_str());
		}
		NLMISC::CVector2f colorMapMat[3];
		if (!colorMapMatrix(mesh, objectToLocal, projDest, slot, colorMapMat))
		{
			const std::string source = MATBUILD::messageSource();
			fprintf(stderr, "SKIP water '%s'%s: its color map (texture slot 7) has no mapping to take: the mesh has no texture coordinates in the map "
			                "channel 1, and the reference export writes no shape then. Apply a mapping to the mesh, or take the map out of the slot\n",
			    nodeName.c_str(), source.empty() ? "" : (" in " + source).c_str());
			delete ws;
			return nullptr;
		}
		ws->setColorMap((ITexture *)colorMap);
		ws->setColorMapMat(colorMapMat[0], colorMapMat[1], colorMapMat[2]);
	}

	ws->setShape(convexPoly);

	// Water height factor + pool id. Not on the shape's flag list — the reference reads from
	// the NODE's PB2 (getValueByNameUsingParamBlock2(node, "iWaterPoolID", ...)) meaning the
	// scripted plugin's own params. For NEL_MTL these live on the material's PB2 in v14 (the
	// scripted-plugin dispatch pattern places them there). Keep the material PB2 read.
	float heightFactor = 1.f;
	waterFloat(values, NLMTL::P_fWaterHeightFactor, heightFactor);
	ws->setWaveHeightFactor(heightFactor);

	int poolId = 0;
	waterInt(values, NLMTL::P_iWaterPoolID, poolId);
	ws->setWaterPoolID((uint32)poolId);

	// Default transformation (same as the mesh path — nodeBasis = local matrix).
	NLMISC::CVector defPos, defScale;
	NLMISC::CQuat defRot;
	Matrix3M localTM = MAXSCENE::getLocalMatrix(node, tmCache);
	decompMatrix(defScale, defRot, defPos, localTM);
	ws->getDefaultPos()->setDefaultValue(defPos);
	ws->getDefaultScale()->setDefaultValue(defScale);
	ws->getDefaultRotQuat()->setDefaultValue(defRot);

	// The splash: the material's switch bEnableWaterSplash, which the plugin reads by name (export_mesh.cpp:2099), on where
	// the material has none
	int splash = 1;
	waterInt(values, NLMTL::P_bEnableWaterSplash, splash);
	ws->enableSplash(splash != 0);

	// Realtime reflection + fresnel params are v15+ material-script additions; the corpus is
	// v14, so these PB2 reads would fail on every corpus file. The CWaterShape defaults
	// (realtimeRefl=false, envMapCalc=false, fresnel=0.15/0.85/2) apply, and the v4 stream
	// truncation (main.cpp) drops these fields entirely on write anyway. Kept documented for
	// a future v15+ material corpus.

	// The reference builds water inside the mesh path of buildShape, so it reaches the dist max at its end
	// (not a multi-lod object there).
	ws->setDistMax(getScriptAppDataFloat(n, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f));
	return ws;
}

} /* namespace WATERBUILD */

/* end of file */
