/**
 * \file gltf_special_shape.cpp
 * \brief Structural special-shape codec — see gltf_special_shape.h. Field sets mirror the
 * builders (pipeline_max_export_shape/{water,remanence,flare}_build.cpp): the decompose side
 * reads every serialized field through the shape's getters, the rebuild side sets every field
 * through the same setters the builders call, so byte-identity of the reserialized shape is
 * the completeness proof.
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

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "gltf_special_shape.h"

#include <cfloat>
#include <cstdio>

#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/animated_material.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>

#include "gltf_material.h"
#include "json_checks.h"

using namespace NLMISC;
using namespace NL3D;

namespace NLGLTF {

// ---------------------------------------------------------------------------------------------
// Small helpers

static std::string colorToHex(const CRGBA &c)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "%02x%02x%02x%02x", c.R, c.G, c.B, c.A);
	return buf;
}

static bool hexToColor(const std::string &s, CRGBA &c)
{
	if (s.size() != 8) return false;
	uint v[4] = { 0, 0, 0, 0 };
	for (uint i = 0; i < 8; ++i)
	{
		const char h = s[i];
		uint x;
		if (h >= '0' && h <= '9') x = (uint)(h - '0');
		else if (h >= 'a' && h <= 'f') x = (uint)(h - 'a' + 10);
		else if (h >= 'A' && h <= 'F') x = (uint)(h - 'A' + 10);
		else return false;
		v[i / 2] = v[i / 2] * 16 + x;
	}
	c.set((uint8)v[0], (uint8)v[1], (uint8)v[2], (uint8)v[3]);
	return true;
}

// The readers below take each member only when it has the type and the range of what the builders write (the place of
// a problem is the key): an optional member that is not there leaves the value as it is.

// A color, 8 hexadecimal digits
static bool readColor(const CJsonValue &e, const char *key, CRGBA &c, CJsonChecks &checks)
{
	std::string hex;
	if (!checks.text(&e, "", key, hex))
		return false;
	const CJsonValue *v = e.get(key);
	if (v && !hexToColor(hex, c))
		return checks.fail(key, *v, "a color is 8 hexadecimal digits (red, green, blue, alpha)");
	return true;
}

// A float of a number
static bool readFloat(const CJsonValue &e, const char *key, float &value, CJsonChecks &checks)
{
	double d = value;
	if (!checks.number(&e, "", key, d))
		return false;
	value = (float)d;
	return true;
}

// An array of count numbers (present: whether the member is there)
static bool readFloats(const CJsonValue &e, const char *key, size_t count, float *out, bool &present, CJsonChecks &checks)
{
	present = false;
	const CJsonValue *a = checks.array(&e, "", key, false);
	if (!checks.ok())
		return false;
	if (!a)
		return true;
	if (a->size() != count)
		return checks.fail(key, *a, NLMISC::toString("it is an array of %u numbers", (uint)count));
	for (size_t i = 0; i < count; ++i)
	{
		double d = 0.0;
		if (!checks.numberAt(*a, key, i, d))
			return false;
		out[i] = (float)d;
	}
	present = true;
	return true;
}

static void putVector(CJsonValue &e, const char *key, const CVector &v)
{
	CJsonValue *a = e.setArray(key);
	a->pushDouble(v.x);
	a->pushDouble(v.y);
	a->pushDouble(v.z);
}

// A vector of three numbers; present: whether the member is there
static bool getVector(const CJsonValue &e, const char *key, CVector &v, bool &present, CJsonChecks &checks)
{
	float f[3];
	if (!readFloats(e, key, 3, f, present, checks))
		return false;
	if (present)
		v.set(f[0], f[1], f[2]);
	return true;
}

static void putQuat(CJsonValue &e, const char *key, const CQuat &q)
{
	CJsonValue *a = e.setArray(key);
	a->pushDouble(q.x);
	a->pushDouble(q.y);
	a->pushDouble(q.z);
	a->pushDouble(q.w);
}

// A quaternion of four numbers; present: whether the member is there
static bool getQuat(const CJsonValue &e, const char *key, CQuat &q, bool &present, CJsonChecks &checks)
{
	float f[4];
	if (!readFloats(e, key, 4, f, present, checks))
		return false;
	if (present)
		q.set(f[0], f[1], f[2], f[3]);
	return true;
}

// Plain-file or day/night-blend texture -> 1 or 2 file names (the only texture classes the
// builders construct: CTextureFile with just a file name, or CTextureBlend of two of them).
static bool texToFiles(const ITexture *t, std::vector<std::string> &files, std::string *err)
{
	files.clear();
	if (!t) return true;
	if (const CTextureFile *tf = dynamic_cast<const CTextureFile *>(t))
	{
		files.push_back(tf->getFileName());
		return true;
	}
	if (const CTextureBlend *tb = dynamic_cast<const CTextureBlend *>(t))
	{
		const CTextureFile *t0 = dynamic_cast<const CTextureFile *>(tb->getBlendtexture(0));
		const CTextureFile *t1 = dynamic_cast<const CTextureFile *>(tb->getBlendtexture(1));
		if (!t0 || !t1)
		{
			if (err) *err = "blend texture with non-file components";
			return false;
		}
		files.push_back(t0->getFileName());
		files.push_back(t1->getFileName());
		return true;
	}
	if (err) *err = "texture class not carried by the structural codec";
	return false;
}

// Rebuild the exact texture the water builder constructs: plain CTextureFile, or
// CTextureBlend(day, night).
static ITexture *texFromFiles(const std::vector<std::string> &files)
{
	if (files.empty()) return nullptr;
	if (files.size() == 1)
	{
		CTextureFile *tf = new CTextureFile;
		tf->setFileName(files[0]);
		return tf;
	}
	CTextureBlend *b = new CTextureBlend;
	CTextureFile *t0 = new CTextureFile;
	t0->setFileName(files[0]);
	CTextureFile *t1 = new CTextureFile;
	t1->setFileName(files[1]);
	b->setBlendTexture(0, t0);
	b->setBlendTexture(1, t1);
	return b;
}

static void putTexFiles(CJsonValue &e, const char *key, const std::vector<std::string> &files)
{
	if (files.empty()) return;
	CJsonValue *a = e.setArray(key);
	for (size_t i = 0; i < files.size(); ++i)
		a->pushString(files[i]);
}

// The files of a texture: one, or the day and night files of a blend; absent: no texture
static bool getTexFiles(const CJsonValue &e, const char *key, std::vector<std::string> &files, CJsonChecks &checks)
{
	files.clear();
	const CJsonValue *a = checks.array(&e, "", key, false);
	if (!checks.ok())
		return false;
	if (!a)
		return true;
	if (a->size() < 1 || a->size() > 2)
		return checks.fail(key, *a, "a texture is one file, or the day and the night file of a blend");
	files.resize(a->size());
	for (size_t i = 0; i < a->size(); ++i)
		if (!checks.textAt(*a, key, i, files[i]))
			return false;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Water

static bool waterToExtras(CWaterShape *ws, CJsonValue &e, std::string *err)
{
	std::vector<std::string> files;
	if (!texToFiles(ws->getEnvMap(0), files, err)) return false;
	putTexFiles(e, "nel_water_env", files);
	if (!texToFiles(ws->getEnvMap(1), files, err)) return false;
	putTexFiles(e, "nel_water_env_under", files);
	if (!texToFiles(ws->getHeightMap(0), files, err)) return false;
	if (files.size() != 1)
	{
		if (err) *err = "water displace map not a single file";
		return false;
	}
	e.setString("nel_water_displace_file", files[0]);
	if (!texToFiles(ws->getHeightMap(1), files, err)) return false;
	if (files.size() != 1)
	{
		if (err) *err = "water bump map not a single file";
		return false;
	}
	e.setString("nel_water_bump_file", files[0]);
	if (!texToFiles(ws->getColorMap(), files, err)) return false;
	if (files.size() > 1)
	{
		if (err) *err = "water color map not a single file";
		return false;
	}
	if (!files.empty())
		e.setString("nel_water_color_file", files[0]);

	CVector2f v;
	v = ws->getHeightMapScale(0);
	e.setDouble("nel_water_displace_scale_u", v.x);
	e.setDouble("nel_water_displace_scale_v", v.y);
	v = ws->getHeightMapSpeed(0);
	e.setDouble("nel_water_displace_speed_u", v.x);
	e.setDouble("nel_water_displace_speed_v", v.y);
	v = ws->getHeightMapScale(1);
	e.setDouble("nel_water_bump_scale_u", v.x);
	e.setDouble("nel_water_bump_scale_v", v.y);
	v = ws->getHeightMapSpeed(1);
	e.setDouble("nel_water_bump_speed_u", v.x);
	e.setDouble("nel_water_bump_speed_v", v.y);

	{
		NLMISC::CVector2f c0, c1, pos;
		ws->getColorMapMat(c0, c1, pos);
		CJsonValue *a = e.setArray("nel_water_color_mat");
		a->pushDouble(c0.x);
		a->pushDouble(c0.y);
		a->pushDouble(c1.x);
		a->pushDouble(c1.y);
		a->pushDouble(pos.x);
		a->pushDouble(pos.y);
	}

	const NLMISC::CPolygon2D &poly = ws->getShape();
	{
		CJsonValue *a = e.setArray("nel_water_poly");
		for (size_t i = 0; i < poly.Vertices.size(); ++i)
		{
			a->pushDouble(poly.Vertices[i].x);
			a->pushDouble(poly.Vertices[i].y);
		}
	}

	e.setDouble("nel_water_height_factor", ws->getWaveHeightFactor());
	e.setInt("nel_water_pool_id", (sint64)ws->getWaterPoolID());
	e.setDouble("nel_water_transition_ratio", ws->getTransitionRatio());
	e.setBool("nel_water_splash", ws->isSplashEnabled());
	e.setBool("nel_water_scene_env_above", ws->getUseSceneWaterEnvMap(0));
	e.setBool("nel_water_scene_env_under", ws->getUseSceneWaterEnvMap(1));
	e.setDouble("nel_water_dist_max", ws->getDistMax());

	putVector(e, "nel_water_def_pos", ws->getDefaultPos()->getDefaultValue());
	putVector(e, "nel_water_def_scale", ws->getDefaultScale()->getDefaultValue());
	putQuat(e, "nel_water_def_rot", ws->getDefaultRotQuat()->getDefaultValue());
	return true;
}

static IShape *waterFromExtras(const CJsonValue &e, CJsonChecks &checks)
{
	CWaterShape *ws = new CWaterShape;
	std::vector<std::string> env, envUnder;
	std::string displace, bump, colorFile;
	float dsu = 1.f, dsv = 1.f, dspu = 0.f, dspv = 0.f, bsu = 1.f, bsv = 1.f, bspu = 0.f, bspv = 0.f;
	float height = 1.f, ratio = ws->getTransitionRatio(), distMax = -1.f;
	sint64 pool = 0;
	bool splash = true, sceneAbove = false, sceneUnder = false;
	float colorMat[6];
	bool hasColorMat = false, hasPos = false, hasScale = false, hasRot = false;
	CVector pos, scale;
	CQuat rot;
	std::vector<float> poly;
	const CJsonValue *polyArray = checks.array(&e, "", "nel_water_poly", true);
	if (polyArray && (polyArray->size() < 6 || polyArray->size() % 2))
		checks.fail("nel_water_poly", *polyArray, "the polygon of a water surface is three points or more, two numbers each");
	for (size_t i = 0; checks.ok() && polyArray && i < polyArray->size(); ++i)
	{
		double d = 0.0;
		if (checks.numberAt(*polyArray, "nel_water_poly", i, d))
			poly.push_back((float)d);
	}
	if (!checks.ok() || !getTexFiles(e, "nel_water_env", env, checks) || !getTexFiles(e, "nel_water_env_under", envUnder, checks)
	    || !checks.text(&e, "", "nel_water_displace_file", displace) || !checks.text(&e, "", "nel_water_bump_file", bump)
	    || !checks.text(&e, "", "nel_water_color_file", colorFile) || !readFloat(e, "nel_water_displace_scale_u", dsu, checks)
	    || !readFloat(e, "nel_water_displace_scale_v", dsv, checks) || !readFloat(e, "nel_water_displace_speed_u", dspu, checks)
	    || !readFloat(e, "nel_water_displace_speed_v", dspv, checks) || !readFloat(e, "nel_water_bump_scale_u", bsu, checks)
	    || !readFloat(e, "nel_water_bump_scale_v", bsv, checks) || !readFloat(e, "nel_water_bump_speed_u", bspu, checks)
	    || !readFloat(e, "nel_water_bump_speed_v", bspv, checks) || !readFloats(e, "nel_water_color_mat", 6, colorMat, hasColorMat, checks)
	    || !readFloat(e, "nel_water_height_factor", height, checks)
	    || !checks.integer(&e, "", "nel_water_pool_id", 0, 0xFFFFFFFF, pool, false, "it is the number of a water pool, a whole number from 0 to 4294967295")
	    || !readFloat(e, "nel_water_transition_ratio", ratio, checks) || !checks.boolean(&e, "", "nel_water_splash", splash)
	    || !checks.boolean(&e, "", "nel_water_scene_env_above", sceneAbove) || !checks.boolean(&e, "", "nel_water_scene_env_under", sceneUnder)
	    || !readFloat(e, "nel_water_dist_max", distMax, checks) || !getVector(e, "nel_water_def_pos", pos, hasPos, checks)
	    || !getVector(e, "nel_water_def_scale", scale, hasScale, checks) || !getQuat(e, "nel_water_def_rot", rot, hasRot, checks))
	{
		delete ws;
		return nullptr;
	}
	if (!env.empty())
		ws->setEnvMap(0, texFromFiles(env));
	if (!envUnder.empty())
		ws->setEnvMap(1, texFromFiles(envUnder));
	{
		std::vector<std::string> one(1);
		one[0] = displace;
		ws->setHeightMap(0, texFromFiles(one));
		one[0] = bump;
		ws->setHeightMap(1, texFromFiles(one));
	}
	if (!colorFile.empty())
	{
		std::vector<std::string> one(1, colorFile);
		ws->setColorMap(texFromFiles(one));
	}
	ws->setHeightMapScale(0, CVector2f(dsu, dsv));
	ws->setHeightMapSpeed(0, CVector2f(dspu, dspv));
	ws->setHeightMapScale(1, CVector2f(bsu, bsv));
	ws->setHeightMapSpeed(1, CVector2f(bspu, bspv));
	if (hasColorMat)
		ws->setColorMapMat(CVector2f(colorMat[0], colorMat[1]), CVector2f(colorMat[2], colorMat[3]), CVector2f(colorMat[4], colorMat[5]));
	{
		NLMISC::CPolygon2D shape;
		shape.Vertices.resize(poly.size() / 2);
		for (size_t i = 0; i < shape.Vertices.size(); ++i)
			shape.Vertices[i].set(poly[i * 2], poly[i * 2 + 1]);
		ws->setShape(shape);
	}
	ws->setWaveHeightFactor(height);
	ws->setWaterPoolID((uint32)pool);
	ws->setTransitionRatio(ratio);
	ws->enableSplash(splash);
	ws->setUseSceneWaterEnvMap(0, sceneAbove);
	ws->setUseSceneWaterEnvMap(1, sceneUnder);
	ws->setDistMax(distMax);
	if (hasPos)
		ws->getDefaultPos()->setDefaultValue(pos);
	if (hasScale)
		ws->getDefaultScale()->setDefaultValue(scale);
	if (hasRot)
		ws->getDefaultRotQuat()->setDefaultValue(rot);
	return ws;
}

// ---------------------------------------------------------------------------------------------
// Remanence

static bool remanenceToExtras(CSegRemanenceShape *srs, CJsonValue &e, std::string *err)
{
	e.setInt("nel_rem_num_slices", (sint64)srs->getNumSlices());
	e.setDouble("nel_rem_slice_time", srs->getSliceTime());
	e.setDouble("nel_rem_rollup_ratio", srs->getRollupRatio());
	e.setBool("nel_rem_texture_shifting", srs->getTextureShifting());
	{
		CJsonValue *m = e.setObject("nel_rem_material");
		if (!materialToExtras(srs->getMaterial(), *m, err))
			return false;
	}
	{
		CJsonValue *a = e.setArray("nel_rem_corners");
		for (uint k = 0; k < srs->getNumCorners(); ++k)
		{
			CVector c = srs->getCorner(k);
			a->pushDouble(c.x);
			a->pushDouble(c.y);
			a->pushDouble(c.z);
		}
	}
	if (srs->getAnimatedMaterial())
		e.setString("nel_rem_anim_material", srs->getAnimatedMaterial()->Name);
	putVector(e, "nel_rem_def_pos", srs->getDefaultPos()->getDefaultValue());
	putVector(e, "nel_rem_def_scale", srs->getDefaultScale()->getDefaultValue());
	putQuat(e, "nel_rem_def_rot", srs->getDefaultRotQuat()->getDefaultValue());
	return true;
}

static IShape *remanenceFromExtras(const CJsonValue &e, CJsonChecks &checks)
{
	// The corners and the slices: 2 or more each (the builder), the slices a whole number of 32 bits as the shape keeps
	// them. (Whether the render draws the trail they make is asked of the shape by the caller: remanenceTrailProblem.)
	const CJsonValue *corners = checks.array(&e, "", "nel_rem_corners", true);
	if (corners && (corners->size() < 6 || corners->size() % 3))
		checks.fail("nel_rem_corners", *corners, "the corners of a remanence are two or more, three numbers each");
	const sint64 cornerCount = corners ? (sint64)(corners->size() / 3) : 2;
	sint64 slices = 2;
	if (checks.ok())
		checks.integer(&e, "", "nel_rem_num_slices", 2, 0xFFFFFFFF, slices, false, "a remanence has 2 slices or more, a whole number of 32 bits");
	float sliceTime = 0.05f, rollup = 1.f;
	bool shifting = false, hasPos = false, hasScale = false, hasRot = false;
	std::string animMaterial;
	CVector pos, scale;
	CQuat rot;
	if (!checks.ok() || !readFloat(e, "nel_rem_slice_time", sliceTime, checks) || !readFloat(e, "nel_rem_rollup_ratio", rollup, checks)
	    || !checks.boolean(&e, "", "nel_rem_texture_shifting", shifting) || !checks.text(&e, "", "nel_rem_anim_material", animMaterial)
	    || !getVector(e, "nel_rem_def_pos", pos, hasPos, checks) || !getVector(e, "nel_rem_def_scale", scale, hasScale, checks)
	    || !getQuat(e, "nel_rem_def_rot", rot, hasRot, checks))
		return nullptr;
	// (the builder takes a slice time and a rollup ratio above 0)
	if (!(sliceTime > 0.f && sliceTime <= FLT_MAX))
		checks.fail("nel_rem_slice_time", *e.get("nel_rem_slice_time"), "the time of a slice of a remanence is a finite number above 0");
	else if (!(rollup > 0.f && rollup <= FLT_MAX))
		checks.fail("nel_rem_rollup_ratio", *e.get("nel_rem_rollup_ratio"), "the rollup ratio of a remanence is a finite number above 0");
	if (!checks.ok())
		return nullptr;
	std::vector<CVector> points((size_t)cornerCount);
	for (size_t k = 0; k < points.size(); ++k)
	{
		double c[3];
		for (uint i = 0; i < 3; ++i)
			if (!checks.numberAt(*corners, "nel_rem_corners", k * 3 + i, c[i]))
				return nullptr;
		points[k].set((float)c[0], (float)c[1], (float)c[2]);
	}
	const CJsonValue *m = checks.object(&e, "", "nel_rem_material", true);
	if (!m)
		return nullptr;
	NL3D::CMaterial mat;
	std::string err;
	if (!materialFromExtras(*m, mat, &err))
	{
		checks.fail("nel_rem_material: " + err);
		return nullptr;
	}
	CSegRemanenceShape *srs = new CSegRemanenceShape;
	srs->setNumSlices((uint32)slices);
	srs->setSliceTime(sliceTime);
	srs->setRollupRatio(rollup);
	srs->setMaterial(mat);
	srs->setNumCorners((uint)points.size());
	for (size_t k = 0; k < points.size(); ++k)
		srs->setCorner((uint)k, points[k]);
	srs->setTextureShifting(shifting);
	if (!animMaterial.empty())
		srs->setAnimatedMaterial(animMaterial);
	if (hasPos)
		srs->getDefaultPos()->setDefaultValue(pos);
	if (hasScale)
		srs->getDefaultScale()->setDefaultValue(scale);
	if (hasRot)
		srs->getDefaultRotQuat()->setDefaultValue(rot);
	return srs;
}

// ---------------------------------------------------------------------------------------------
// Flare

static bool flareToExtras(CFlareShape *fs, CJsonValue &e, std::string *err)
{
	e.setString("nel_flare_color", colorToHex(fs->getColor()));
	e.setDouble("nel_flare_persistence", fs->getPersistence());
	e.setDouble("nel_flare_spacing", fs->getFlareSpacing());
	e.setBool("nel_flare_attenuable", fs->getAttenuable());
	e.setDouble("nel_flare_atten_range", fs->getAttenuationRange());
	e.setBool("nel_flare_first_keep_size", fs->getFirstFlareKeepSize());
	e.setString("nel_flare_dazzle_color", colorToHex(fs->getDazzleColor()));
	e.setDouble("nel_flare_dazzle_atten_range", fs->getDazzleAttenuationRange());
	e.setDouble("nel_flare_max_view_dist", fs->getMaxViewDist());
	e.setDouble("nel_flare_max_view_dist_ratio", fs->getMaxViewDistRatio());
	e.setBool("nel_flare_infinite_dist", fs->getFlareAtInfiniteDist());
	e.setBool("nel_flare_scale_disappear", fs->getScaleWhenDisappear());
	e.setDouble("nel_flare_size_disappear", fs->getSizeDisappear());
	e.setDouble("nel_flare_angle_disappear", fs->getAngleDisappear());
	e.setBool("nel_flare_look_at", fs->getLookAtMode());
	if (!fs->getOcclusionTestMeshName().empty())
		e.setString("nel_flare_occlusion_mesh", fs->getOcclusionTestMeshName());
	e.setBool("nel_flare_occlusion_inherit_scale_rot", fs->getOcclusionTestMeshInheritScaleRot());
	{
		CJsonValue *sizes = e.setArray("nel_flare_sizes");
		CJsonValue *rpos = e.setArray("nel_flare_rel_pos");
		CJsonValue *texs = e.setArray("nel_flare_textures");
		for (uint k = 0; k < MaxFlareNum; ++k)
		{
			sizes->pushDouble(fs->getSize(k));
			rpos->pushDouble(fs->getRelativePos(k));
			const ITexture *t = fs->getTexture(k);
			if (!t)
				texs->pushString("");
			else if (const CTextureFile *tf = dynamic_cast<const CTextureFile *>(t))
				texs->pushString(tf->getFileName());
			else
			{
				if (err) *err = "flare texture class not carried";
				return false;
			}
		}
	}
	putVector(e, "nel_flare_def_pos", fs->getDefaultPos()->getDefaultValue());
	return true;
}

static IShape *flareFromExtras(const CJsonValue &e, CJsonChecks &checks)
{
	CFlareShape *fs = new CFlareShape;
	CRGBA color = fs->getColor(), dazzle = fs->getDazzleColor();
	float persistence = fs->getPersistence(), spacing = fs->getFlareSpacing(), attenRange = fs->getAttenuationRange();
	float dazzleRange = fs->getDazzleAttenuationRange(), maxViewDist = fs->getMaxViewDist(), maxViewDistRatio = fs->getMaxViewDistRatio();
	float sizeDisappear = fs->getSizeDisappear(), angleDisappear = fs->getAngleDisappear();
	bool attenuable = false, firstKeepSize = false, infiniteDist = false, scaleDisappear = false, lookAt = false, inheritScaleRot = false, hasPos = false;
	std::string occlusionMesh;
	float sizes[MaxFlareNum], relPos[MaxFlareNum];
	bool hasSizes = false, hasRelPos = false;
	CVector pos;
	// the slots of the flare: MaxFlareNum sizes, positions and texture files
	std::vector<std::string> textures(MaxFlareNum);
	const CJsonValue *texs = checks.array(&e, "", "nel_flare_textures", true);
	if (texs && texs->size() != MaxFlareNum)
		checks.fail("nel_flare_textures", *texs, NLMISC::toString("a flare has %u slots", (uint)MaxFlareNum));
	for (uint k = 0; checks.ok() && k < MaxFlareNum; ++k)
		checks.textAt(*texs, "nel_flare_textures", k, textures[k]);
	if (!checks.ok() || !readColor(e, "nel_flare_color", color, checks) || !readFloat(e, "nel_flare_persistence", persistence, checks)
	    || !readFloat(e, "nel_flare_spacing", spacing, checks) || !checks.boolean(&e, "", "nel_flare_attenuable", attenuable)
	    || !readFloat(e, "nel_flare_atten_range", attenRange, checks) || !checks.boolean(&e, "", "nel_flare_first_keep_size", firstKeepSize)
	    || !readColor(e, "nel_flare_dazzle_color", dazzle, checks) || !readFloat(e, "nel_flare_dazzle_atten_range", dazzleRange, checks)
	    || !readFloat(e, "nel_flare_max_view_dist", maxViewDist, checks) || !readFloat(e, "nel_flare_max_view_dist_ratio", maxViewDistRatio, checks)
	    || !checks.boolean(&e, "", "nel_flare_infinite_dist", infiniteDist) || !checks.boolean(&e, "", "nel_flare_scale_disappear", scaleDisappear)
	    || !readFloat(e, "nel_flare_size_disappear", sizeDisappear, checks) || !readFloat(e, "nel_flare_angle_disappear", angleDisappear, checks)
	    || !checks.boolean(&e, "", "nel_flare_look_at", lookAt) || !checks.text(&e, "", "nel_flare_occlusion_mesh", occlusionMesh)
	    || !checks.boolean(&e, "", "nel_flare_occlusion_inherit_scale_rot", inheritScaleRot)
	    || !readFloats(e, "nel_flare_sizes", MaxFlareNum, sizes, hasSizes, checks) || !readFloats(e, "nel_flare_rel_pos", MaxFlareNum, relPos, hasRelPos, checks)
	    || !getVector(e, "nel_flare_def_pos", pos, hasPos, checks))
	{
		delete fs;
		return nullptr;
	}
	if (!hasSizes || !hasRelPos)
	{
		checks.failAbsent(hasSizes ? "nel_flare_rel_pos" : "nel_flare_sizes", "a flare has them");
		delete fs;
		return nullptr;
	}
	fs->setColor(color);
	fs->setPersistence(persistence);
	fs->setFlareSpacing(spacing);
	fs->setAttenuable(attenuable);
	fs->setAttenuationRange(attenRange);
	fs->setFirstFlareKeepSize(firstKeepSize);
	fs->setDazzleColor(dazzle);
	fs->setDazzleAttenuationRange(dazzleRange);
	fs->setMaxViewDist(maxViewDist);
	fs->setMaxViewDistRatio(maxViewDistRatio);
	fs->setFlareAtInfiniteDist(infiniteDist);
	fs->setScaleWhenDisappear(scaleDisappear);
	fs->setSizeDisappear(sizeDisappear);
	fs->setAngleDisappear(angleDisappear);
	fs->setLookAtMode(lookAt);
	if (!occlusionMesh.empty())
		fs->setOcclusionTestMeshName(occlusionMesh);
	fs->setOcclusionTestMeshInheritScaleRot(inheritScaleRot);
	for (uint k = 0; k < MaxFlareNum; ++k)
	{
		fs->setSize(k, sizes[k]);
		fs->setRelativePos(k, relPos[k]);
		if (!textures[k].empty())
			fs->setTexture(k, new CTextureFile(textures[k]));
		else
			fs->setTexture(k, nullptr);
	}
	if (hasPos)
		fs->getDefaultPos()->setDefaultValue(pos);
	return fs;
}

// ---------------------------------------------------------------------------------------------
// Dispatch + serialization

bool specialShapeToExtras(IShape *shape, CJsonValue &extras, std::string *classOut,
                          std::string *err)
{
	if (err) err->clear();
	if (CWaterShape *ws = dynamic_cast<CWaterShape *>(shape))
	{
		if (classOut) *classOut = "water";
		return waterToExtras(ws, extras, err);
	}
	if (CSegRemanenceShape *srs = dynamic_cast<CSegRemanenceShape *>(shape))
	{
		if (classOut) *classOut = "remanence";
		return remanenceToExtras(srs, extras, err);
	}
	if (CFlareShape *fs = dynamic_cast<CFlareShape *>(shape))
	{
		if (classOut) *classOut = "flare";
		return flareToExtras(fs, extras, err);
	}
	return false;
}

std::string remanenceTrailProblem(uint corners, uint32 slices)
{
	const uint64 points = (uint64)corners * ((uint64)slices + 1);
	if (points <= 65536)
		return std::string();
	return NLMISC::toString("its remanence of %u corners and %u slices has a trail of %" NL_I64 "u points (the corners times the slices plus one), and a "
	                        "remanence is drawn with 16-bit indices, which address 65536 points: give it fewer slices or corners",
	    corners, slices, points);
}

IShape *specialShapeFromExtras(const CJsonValue &extras, const std::string &shapeClass,
                               std::string *err)
{
	CJsonChecks checks;
	IShape *shape = nullptr;
	if (shapeClass == "water")
		shape = waterFromExtras(extras, checks);
	else if (shapeClass == "remanence")
		shape = remanenceFromExtras(extras, checks);
	else if (shapeClass == "flare")
		shape = flareFromExtras(extras, checks);
	else
		checks.fail("unknown structural shape class " + printableText(shapeClass));
	if (!shape && err)
		*err = checks.problem();
	return shape;
}

} /* namespace NLGLTF */

/* end of file */
