/**
 * \file mesh_build.cpp
 * \brief See mesh_build.h.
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
#include "mesh_build.h"

#include <cstdio>
#include <cstring>
#include <cmath>

#include <nel/misc/plane.h>
#include <nel/3d/mrm_parameters.h>
#include <nel/3d/coarse_mesh_manager.h>

#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/node_props.h"
#include "../nel_gltf/mesh_shape_build.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMISC;
using namespace NL3D;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;
using namespace MATBUILD;

// The transform helpers of the modelling program now live in pipeline_max_export_common/max_scene.h; the getLocalMatrix
// public API is re-exported through mesh_build.h (SCENELIB provides getNodeTM / SNodeTMCache /
// readObjectOffset), decompMatrix / convertMatrix resolve here.
using MAXSCENE::decompMatrix;
using MAXSCENE::convertMatrix;

namespace MESHBUILD {

// Morpher modifier (Morpher.dlm) — refs 101+i are the blend-shape target nodes (design §10d).
static const NLMISC::CClassId CLASSID_MORPHER(0x17bb6854, 0xa5cba2a3);

// Rendering-control flag bits (chunk 0x099c, read via the typed CNodeImpl renderFlags overlay).
#define NODE_RENDERFLAG_CASTSHADOW 0x00000200
#define NODE_RENDERFLAG_RCVSHADOW 0x00000400

// ---------------------------------------------------------------------------------------------
// The render normals of the modelling program (its buildRenderNormals), replicated.
//
// Per face: face normal = Normalize(cross(v1 - v0, v2 - v1)) in float.
// Per vertex: an RNormal list; for each adjacent face (in face order) with a non-zero smoothing
// group, the first RNormal sharing a smoothing bit accumulates (normal += faceNormal, smGroup
// |= face.smGroup); otherwise a new RNormal is appended. The groups a face joins so bring their
// RNormals together: an RNormal whose group then shares a bit with the grown one is added into it
// and removed (the faces of a vertex smooth together when their groups are linked by shared bits,
// through any number of faces). getLocalNormal picks the first RNormal sharing a bit with the
// face's group (face normal for group 0), then the exporter normalizes.

struct SRNormal
{
	float N[3];
	uint32 SmGroup;
};

struct SRenderNormals
{
	std::vector<float> FaceNormals; // 3 per face
	std::vector<std::vector<SRNormal> > VertexNormals;
};

// Single precision operations, rounded once from their exact value in double precision
static float floatMul(float a, float b)
{
	return (float)((double)a * (double)b);
}

static float floatSub(float a, float b)
{
	return (float)((double)a - (double)b);
}

static float floatAdd(float a, float b)
{
	return (float)((double)a + (double)b);
}

// A vector normalized as the modelling program normalizes a face normal: multiplied with the reciprocal of its length
// (the length from the sum of the squares in double precision, rounded to float, and its reciprocal rounded to float),
// each product rounded to float. A vector of length zero stays as it is.
static void normalizeAsTheProgram(float &x, float &y, float &z)
{
	const float len = (float)sqrt((double)x * x + (double)y * y + (double)z * z);
	if (len > 0.f)
	{
		const float inv = (float)(1.0 / (double)len);
		x = floatMul(x, inv);
		y = floatMul(y, inv);
		z = floatMul(z, inv);
	}
}

static void computeFaceNormal(const SEvalMesh &mesh, uint face, float out[3], bool normalize)
{
	const SEvalFace &f = mesh.Faces[face];
	const Point3M &v0 = mesh.Verts[f.V[0]];
	const Point3M &v1 = mesh.Verts[f.V[1]];
	const Point3M &v2 = mesh.Verts[f.V[2]];
	// The face normal of the modelling program, rounded as it rounds it: the edges v2 - v1 and v0 - v1 and their cross
	// product in single precision, each product and each difference rounded to float; normalized by multiplying with
	// the reciprocal of the length (the length from the sum of the squares in double precision, rounded to float, and
	// its reciprocal rounded to float). The edges v1 - v0 and v2 - v1 give the same numbers but not always the same
	// signs of zero. Each operation is done in double and rounded to float explicitly, so that extended registers do
	// not change the result, and the product of two floats is exact in double, so that a fused multiply-add does not
	// either. A normal one ulp off splits the vertices of two faces of a plane, or joins those the program split.
	const float ax = floatSub(v2.x, v1.x), ay = floatSub(v2.y, v1.y), az = floatSub(v2.z, v1.z);
	const float bx = floatSub(v0.x, v1.x), by = floatSub(v0.y, v1.y), bz = floatSub(v0.z, v1.z);
	float nx = floatSub(floatMul(ay, bz), floatMul(az, by));
	float ny = floatSub(floatMul(az, bx), floatMul(ax, bz));
	float nz = floatSub(floatMul(ax, by), floatMul(ay, bx));
	if (normalize)
		normalizeAsTheProgram(nx, ny, nz);
	out[0] = nx;
	out[1] = ny;
	out[2] = nz;
}

// Corner angle of face at corner c: acos of the dot of the two normalized edges leaving the
// corner (the angle-weighted render normals of the modelling program; discriminated against the reference exports:
// plain and area-weighted sums both fail, the angle weighting matches).
static float cornerAngle(const SEvalMesh &mesh, const SEvalFace &f, uint c)
{
	const Point3M &a = mesh.Verts[f.V[c]];
	const Point3M &b = mesh.Verts[f.V[(c + 1) % 3]];
	const Point3M &d = mesh.Verts[f.V[(c + 2) % 3]];
	// In the arithmetic of the modelling program: the edges in single precision, each normalized as a face normal is;
	// their dot product with each product and each sum rounded to float, the products of y and of z added first and
	// that of x added to their sum; the arc cosine rounded to float. A cosine one ulp off moves the angle by about
	// 1e-6 at a corner of 4 degrees, and where the faces of a vertex nearly cancel (the tip of a spear: four faces with
	// such corners, whose weighted sum is a 28th of its weights) that turns the normal by 2e-4. The extended precision
	// angle, or the sums taken from x to z, give normals some ulps off the reference's at most vertices.
	float e1x = floatSub(b.x, a.x), e1y = floatSub(b.y, a.y), e1z = floatSub(b.z, a.z);
	float e2x = floatSub(d.x, a.x), e2y = floatSub(d.y, a.y), e2z = floatSub(d.z, a.z);
	normalizeAsTheProgram(e1x, e1y, e1z);
	normalizeAsTheProgram(e2x, e2y, e2z);
	float cosine = floatAdd(floatMul(e1x, e2x), floatAdd(floatMul(e1y, e2y), floatMul(e1z, e2z)));
	if (cosine > 1.f)
		cosine = 1.f;
	if (cosine < -1.f)
		cosine = -1.f;
	return (float)acos((double)cosine);
}

static void buildRenderNormals(const SEvalMesh &mesh, SRenderNormals &out)
{
	uint nf = (uint)mesh.Faces.size();
	uint nv = (uint)mesh.Verts.size();
	out.FaceNormals.resize(nf * 3);
	out.VertexNormals.clear();
	out.VertexNormals.resize(nv);
	for (uint f = 0; f < nf; ++f)
		computeFaceNormal(mesh, f, &out.FaceNormals[f * 3], true);
	for (uint f = 0; f < nf; ++f)
	{
		const SEvalFace &face = mesh.Faces[f];
		if (!face.SmGroup) continue;
		const float *fn = &out.FaceNormals[f * 3];
		for (uint c = 0; c < 3; ++c)
		{
			uint32 v = face.V[c];
			if (v >= nv) continue;
			const float w = cornerAngle(mesh, face, c);
			std::vector<SRNormal> &rns = out.VertexNormals[v];
			bool merged = false;
			// PMB_SMOOTH_MODE experiment: 0 = first-match on shared bit, OR groups in (default);
			// 1 = first-match, no OR; 2 = exact-equality match.
			static int smMode = -1;
			if (smMode < 0)
			{
				const char *env = getenv("PMB_SMOOTH_MODE");
				smMode = env ? atoi(env) : 0;
			}
			// The weighted contribution materializes as a FLOAT Point3 before the add (the modelling
			// program's Point3 operator* returns a float struct; operator+= then adds float to float) —
			// exact-opposite doubled faces (a two-sided fin, same triangle both windings) must
			// cancel to EXACTLY zero: fl(w·n) + (-fl(w·n)) == 0, where an unrounded long-double
			// delta leaves a rounding residual that normalizes into a garbage unit normal
			// (clapclap/sagass_selle clod class — the reference lands the (1,0,0) zero-normalize
			// fallback below).
			float dwx = floatMul(fn[0], w);
			float dwy = floatMul(fn[1], w);
			float dwz = floatMul(fn[2], w);
			for (uint r = 0; r < rns.size(); ++r)
			{
				bool match = smMode == 2 ? (rns[r].SmGroup == face.SmGroup)
				                         : ((rns[r].SmGroup & face.SmGroup) != 0);
				if (match)
				{
					rns[r].N[0] = (float)((long double)rns[r].N[0] + dwx);
					rns[r].N[1] = (float)((long double)rns[r].N[1] + dwy);
					rns[r].N[2] = (float)((long double)rns[r].N[2] + dwz);
					if (smMode != 1)
						rns[r].SmGroup |= face.SmGroup;
					merged = true;
					// The groups the face joined: the RNormals they share a bit with come into this one
					if (smMode == 0)
					{
						for (uint k = 0; k < rns.size();)
						{
							if (k == r || !(rns[k].SmGroup & rns[r].SmGroup))
							{
								++k;
								continue;
							}
							rns[r].N[0] = (float)((long double)rns[r].N[0] + rns[k].N[0]);
							rns[r].N[1] = (float)((long double)rns[r].N[1] + rns[k].N[1]);
							rns[r].N[2] = (float)((long double)rns[r].N[2] + rns[k].N[2]);
							rns[r].SmGroup |= rns[k].SmGroup;
							rns.erase(rns.begin() + k);
							if (k < r)
								--r;
							// the grown group may now share a bit with one already passed
							k = 0;
						}
					}
					break;
				}
			}
			if (!merged)
			{
				SRNormal rn;
				rn.N[0] = dwx;
				rn.N[1] = dwy;
				rn.N[2] = dwz;
				rn.SmGroup = face.SmGroup;
				rns.push_back(rn);
			}
		}
	}
	// Normalize accumulated normals (the modelling program normalizes RNormals at the end of buildRenderNormals).
	// Zero-length (exact cancellation of a two-sided fin's doubled faces) falls back to
	// (1,0,0) — the documented zero-length result of its Point3::Normalize, corpus-pinned by the
	// clapclap/sagass_selle clod references carrying exactly (1,0,0) on those corners.
	for (uint v = 0; v < nv; ++v)
	{
		for (uint r = 0; r < out.VertexNormals[v].size(); ++r)
		{
			float *n = out.VertexNormals[v][r].N;
			long double len = sqrtl((long double)n[0] * n[0] + (long double)n[1] * n[1] + (long double)n[2] * n[2]);
			if (len > 0.0)
			{
				n[0] = (float)(n[0] / len);
				n[1] = (float)(n[1] / len);
				n[2] = (float)(n[2] / len);
			}
			else
			{
				n[0] = 1.f;
				n[1] = 0.f;
				n[2] = 0.f;
			}
		}
	}
}

// CExportNel::getLocalNormal
static void getLocalNormal(const SEvalMesh &mesh, const SRenderNormals &rn, uint face, uint corner, float out[3])
{
	const SEvalFace &f = mesh.Faces[face];
	uint32 v = f.V[corner];
	if (!f.SmGroup || v >= rn.VertexNormals.size())
	{
		memcpy(out, &rn.FaceNormals[face * 3], 12);
		return;
	}
	const std::vector<SRNormal> &rns = rn.VertexNormals[v];
	if (rns.size() == 1)
	{
		memcpy(out, rns[0].N, 12);
		return;
	}
	for (uint r = 0; r < rns.size(); ++r)
	{
		if (rns[r].SmGroup & f.SmGroup)
		{
			memcpy(out, rns[r].N, 12);
			return;
		}
	}
	memcpy(out, &rn.FaceNormals[face * 3], 12);
}

void localCornerNormals(const SEvalMesh &mesh, std::vector<float> &out)
{
	SRenderNormals rn;
	buildRenderNormals(mesh, rn);
	out.resize(mesh.Faces.size() * 9);
	for (uint face = 0; face < (uint)mesh.Faces.size(); ++face)
		for (uint corner = 0; corner < 3; ++corner)
			getLocalNormal(mesh, rn, face, corner, &out[(face * 3 + corner) * 3]);
}

// ---------------------------------------------------------------------------------------------
// Radial normals: CRadialVertices of the reference exporter plugin (nel_mesh_lib/export_radial_normal.cpp).
//
// A node names a pivot node for each of the smoothing groups 29 to 32 it wants radial (the rows RadialNormal28
// to RadialNormal31, the bits 28 to 31 of the group of a face). A face in one of those groups takes at each
// corner, in place of the normal of its smoothing groups, the sum over its radial groups of the direction from
// the pivot to the vertex, normalized. The pivot and the vertex are in the object space of the node, and the
// normal then goes through the export matrix as every other. So the normal is one of the vertex: the corners
// of a vertex in the same radial groups have the same normal, whatever face they are of. The other faces keep
// the normals of their smoothing groups, which are computed over the whole mesh, the radial faces included.

static const uint RadialFirstGroupBit = 28;
static const uint RadialGroupCount = 4;

struct SRadialNormals
{
	/// The bits of the smoothing groups whose faces take radial normals
	uint32 Mask;
	/// The pivot of each group, in the object space of the node
	NLMISC::CVector Pivot[RadialGroupCount];

	SRadialNormals()
	    : Mask(0)
	{
		for (uint k = 0; k < RadialGroupCount; ++k)
			Pivot[k] = NLMISC::CVector::Null;
	}
};

/// The row of the pivot of a radial group (0 for the smoothing group 29)
static NLSCENEPROPS::TNodeProp radialPivotRow(uint k)
{
	return (NLSCENEPROPS::TNodeProp)(NLSCENEPROPS::RadialNormal28 + k);
}

/// The nodes of the scene of a node that have a name, in the order the file stores them, the case of the ASCII letters
/// aside (the modelling program finds a node by its name without the case of its letters; the export plugin compares
/// the ASCII letters without their case as well, but walks the hierarchy depth first)
static void nodesOfName(INode &node, const std::string &name, std::vector<INode *> &found)
{
	found.clear();
	CSceneClassContainer *container = node.container();
	if (!container)
		return;
	const std::string lower = NLMISC::toLowerAscii(name);
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *other = dynamic_cast<CNodeImpl *>(it->second);
		if (other && NLMISC::toLowerAscii(nodeName(*other)) == lower)
			found.push_back(other);
	}
}

size_t nearestOfSquaredDistances(const std::vector<double> &squared, uint &tied)
{
	size_t nearest = 0;
	tied = 0;
	for (size_t i = 1; i < squared.size(); ++i)
	{
		if (squared[i] < squared[nearest])
		{
			nearest = i;
			tied = 0;
		}
		else if (squared[i] == squared[nearest])
		{
			++tied;
		}
	}
	return nearest;
}

/// The radial groups of a node and their pivots (CRadialVertices::init): the pivot is the translation of the transform
/// of the node of its name, taken into object space by the inverse of the object transform of the node, as NeL matrices.
/// Of several nodes of the name, the one nearest to the node (by the translations of the transforms at the time of the
/// file, in world space) is the pivot, the first in the order the file stores its nodes on a tie, and the warning says so.
/// The export plugin measures with the transforms at the time it exports at and takes on a tie the first depth first in the
/// hierarchy, which is not the order the file stores the nodes in general
static void buildRadialNormals(INode &node, SNodeTMCache &tmCache, const Matrix3M &objectTM, SRadialNormals &radial)
{
	radial = SRadialNormals();
	NLMISC::CMatrix worldToObject;
	bool haveWorldToObject = false;
	for (uint k = 0; k < RadialGroupCount; ++k)
	{
		const std::string pivot = NODEPROPS::nodePropString(&node, radialPivotRow(k));
		if (pivot.empty())
			continue;
		std::vector<INode *> found;
		nodesOfName(node, pivot, found);
		radial.Mask |= 1u << (RadialFirstGroupBit + k);
		if (found.empty())
		{
			// The reference says it cannot find the node and keeps the group radial around a pivot it never sets; its
			// exports of such nodes have the normals of the group point away from the origin of the object
			// (said once per file: the node is built in more than one pass of a tool)
			const std::string source = MATBUILD::messageSource();
			const std::string line = NLMISC::toString(
			    "WARNING: node '%s'%s: its radial normals of smoothing group %u (%s) name the pivot '%s', and no node of the scene has that name: the "
			    "normals of that group point away from the origin of the object. Name an existing node as the pivot, or take the faces out of that "
			    "smoothing group",
			    nodeName(node).c_str(), source.empty() ? "" : (" in " + source).c_str(), RadialFirstGroupBit + k + 1,
			    NLSCENEPROPS::nodePropDesc(radialPivotRow(k)).Key, pivot.c_str());
			if (MATBUILD::firstSaid(line))
				fprintf(stderr, "%s\n", line.c_str());
			continue;
		}
		if (!haveWorldToObject)
		{
			convertMatrix(worldToObject, objectTM);
			worldToObject.invert();
			haveWorldToObject = true;
		}
		INode *pivotNode = found[0];
		if (found.size() > 1)
		{
			// Which of them the modelling program takes is in nothing the file stores: the nearest one is taken
			const Matrix3M nodeTM = getNodeTM(&node, tmCache);
			std::vector<double> squared;
			for (size_t i = 0; i < found.size(); ++i)
			{
				const Matrix3M tm = getNodeTM(found[i], tmCache);
				double sum = 0.0;
				for (uint c = 0; c < 3; ++c)
				{
					const double d = (double)tm.m[3][c] - (double)nodeTM.m[3][c];
					sum += d * d;
				}
				squared.push_back(sum);
			}
			uint tied = 0;
			const size_t nearest = nearestOfSquaredDistances(squared, tied);
			pivotNode = found[nearest];
			// (said once per file: the node is built in more than one pass of a tool)
			const std::string source = MATBUILD::messageSource();
			const std::string line = NLMISC::toString(
			    "WARNING: node '%s'%s: its radial normals of smoothing group %u (%s) name the pivot '%s', and %u nodes of the scene have that name: the "
			    "nearest of them is taken, '%s' %s, at a distance of %.3f units from the node%s. Give each of those nodes a name of its own",
			    nodeName(node).c_str(), source.empty() ? "" : (" in " + source).c_str(), RadialFirstGroupBit + k + 1,
			    NLSCENEPROPS::nodePropDesc(radialPivotRow(k)).Key, pivot.c_str(), (uint)found.size(), nodeName(*pivotNode).c_str(),
			    NODEPROPS::CMaxNodeProps(pivotNode).whereInScene().c_str(), sqrt(squared[nearest]),
			    tied ? NLMISC::toString(" (%u nodes are at that distance: the first of them in the order the file stores its nodes is taken)", tied + 1).c_str()
			         : "");
			if (MATBUILD::firstSaid(line))
				fprintf(stderr, "%s\n", line.c_str());
		}
		const Matrix3M pivotTM = getNodeTM(pivotNode, tmCache);
		radial.Pivot[k] = worldToObject * NLMISC::CVector(pivotTM.m[3][0], pivotTM.m[3][1], pivotTM.m[3][2]);
	}
}

/// The radial normal of a vertex for a face of the smoothing groups \a smGroup, in object space
/// (CRadialVertices::getLocalNormal). False for a sum without a length (a vertex at its pivot, or groups whose
/// directions cancel): the normal is zero then, as the reference gives it.
static bool radialLocalNormal(const SEvalMesh &mesh, const SRadialNormals &radial, uint32 vertex, uint32 smGroup, float out[3])
{
	const Point3M &v = mesh.Verts[vertex];
	float sum[3] = { 0.f, 0.f, 0.f };
	for (uint k = 0; k < RadialGroupCount; ++k)
	{
		const uint32 bit = 1u << (RadialFirstGroupBit + k);
		if (!(radial.Mask & bit) || !(smGroup & bit))
			continue;
		// CVector arithmetic: the difference in float, divided by its norm through the inverse (CVector::normalize);
		// the sum of the squares at extended precision, as the x87 build of the reference has it
		float dx = v.x - radial.Pivot[k].x;
		float dy = v.y - radial.Pivot[k].y;
		float dz = v.z - radial.Pivot[k].z;
		const float norm = (float)sqrtl((long double)dx * dx + (long double)dy * dy + (long double)dz * dz);
		if (norm != 0.f)
		{
			const float inverse = 1.f / norm;
			dx *= inverse;
			dy *= inverse;
			dz *= inverse;
		}
		sum[0] += dx;
		sum[1] += dy;
		sum[2] += dz;
	}
	// the normalization of the sum, as the smoothing group normals take theirs (buildRenderNormals)
	const long double length = sqrtl((long double)sum[0] * sum[0] + (long double)sum[1] * sum[1] + (long double)sum[2] * sum[2]);
	if (length > 0.0)
	{
		out[0] = (float)(sum[0] / length);
		out[1] = (float)(sum[1] / length);
		out[2] = (float)(sum[2] / length);
		return true;
	}
	out[0] = out[1] = out[2] = 0.f;
	return false;
}

void buildBaseMeshInterface(CMeshBase::CMeshBaseBuild &buildMesh, SMaxMeshBaseBuild &maxBaseBuild,
                            INode &node, SNodeTMCache &tmCache, const Matrix3M &nodeBasis,
                            bool exportLighting)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);

	// Shadow flags from the rendering-control dword (typed CNodeImpl overlay)
	uint32 renderFlags = 0;
	bool found = n && n->renderFlags(renderFlags);
	if (!found) renderFlags = NODE_RENDERFLAG_CASTSHADOW | NODE_RENDERFLAG_RCVSHADOW;
	buildMesh.bCastShadows = (renderFlags & NODE_RENDERFLAG_CASTSHADOW) != 0;
	buildMesh.bRcvShadows = (renderFlags & NODE_RENDERFLAG_RCVSHADOW) != 0;

	// RealTime lighting info
	NL3D::CMaterial::TShader shader;
	bool needVp = hasMaterialWithShaderForVP(node, shader);
	if (!needVp)
		buildMesh.UseLightingLocalAttenuation = getScriptAppDataInt(n, NEL3D_APPDATA_USE_LIGHT_LOCAL_ATTENUATION, 0) == 1;
	else
		buildMesh.UseLightingLocalAttenuation = false;

	// Camera collision
	sint appDataCameraCol = getScriptAppDataInt(n, NEL3D_APPDATA_CAMERA_COLLISION_MESH_GENERATION, 0);
	if (appDataCameraCol >= 3)
		buildMesh.CollisionMeshGeneration = NL3D::CMeshBase::ForceCameraCol;
	else
		buildMesh.CollisionMeshGeneration = (NL3D::CMeshBase::TCameraCollisionGenerate)appDataCameraCol;

	// Materials
	buildMaterials(buildMesh.Materials, maxBaseBuild, node, exportLighting);

	// WindTree vertex program forces vertex color
	int vpId = getScriptAppDataInt(n, NEL3D_APPDATA_VERTEXPROGRAM_ID, 0);
	if (vpId == 1)
		maxBaseBuild.NeedVertexColor = true;

	// Default transformation
	NLMISC::CVector pos, scale;
	NLMISC::CQuat rot;
	decompMatrix(scale, rot, pos, nodeBasis);
	buildMesh.DefaultScale = scale;
	buildMesh.DefaultRotQuat = rot;
	buildMesh.DefaultRotEuler = NLMISC::CVector(0, 0, 0);
	buildMesh.DefaultPivot = NLMISC::CVector(0, 0, 0);
	buildMesh.DefaultPos = pos;

	// Morpher target names (modifier refs 101+i are the target nodes; reference
	// buildBaseMeshInterface pushes factor 0.0 + the target node's name per channel).
	{
		std::vector<CSceneClass *> mods;
		baseObjectOf(node, &mods, nullptr);
		for (uint mi = 0; mi < mods.size(); ++mi)
		{
			if (mods[mi]->classDesc()->classId() != CLASSID_MORPHER) continue;
			CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(mods[mi]);
			for (uint i = 0; rm && i < 100; ++i)
			{
				if (101 + i >= rm->nbReferences()) break;
				INode *target = dynamic_cast<INode *>(rm->getReference(101 + i));
				if (!target) continue;
				buildMesh.DefaultBSFactors.push_back(0.0f);
				buildMesh.BSNames.push_back(nodeName(*target));
			}
			break;
		}
	}
	(void)tmCache;
}

void buildMeshInterface(const SEvalMesh &mesh, CMesh::CMeshBuild &buildMesh,
    const CMeshBase::CMeshBaseBuild &buildBaseMesh,
    const SMaxMeshBaseBuild &maxBaseBuild,
    INode &node, SNodeTMCache &tmCache, bool skinned,
    const MAXSCENE::SPluginMatrix *morphFinalSpace, const MAXSCENE::SPluginMatrix *newBasis)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);

	// Normals
	SRenderNormals renderNormals;
	buildRenderNormals(mesh, renderNormals);

	buildMesh.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag;

	// Export matrix (reference export_mesh.cpp:671): a SKINNED mesh exports its vertices in
	// WORLD space (ToExportSpace = objectTM — skinning overrides the node transform at
	// runtime, so the bind-pose world positions are what the skin weights deform); a
	// non-skinned mesh exports in the node-offset local space, objectToLocal =
	// objectTM * Inverse(nodeTM). DefaultPos/Rot/Scale stay the node's local transform in
	// both cases (buildBaseMeshInterface is unconditional in the reference too).
	MAXSCENE::SPluginMatrix toExportSpace;
	MAXSCENE::SPluginInverse33 fromExportSpace;
	SRadialNormals radial;
	{
		Matrix3M nodeTM = getNodeTM(&node, tmCache);
		Point3M opos;
		QuatM orot;
		ScaleValueM oscale;
		readObjectOffset(n, opos, orot, oscale);
		Matrix3M objectTM = objectMatrix(nodeTM, opos, orot, oscale);
		buildRadialNormals(node, tmCache, objectTM, radial);
		if (skinned)
		{
			toExportSpace = MAXSCENE::pluginMatrix(objectTM);
		}
		else
		{
			Matrix3M objectToLocal = objectTM * inverseNodeTM(&node, tmCache);
			// `ToExportSpace=newBasis*ToExportSpace*finalSpace` (export_mesh.cpp:723) in the plugin's arithmetic: the basis
			// of a level of a multi-LOD shape (newBasis) and the space of the node a morph target is built for
			// (finalSpace), each the identity where the caller gives none, as the plugin's default arguments are
			toExportSpace = MAXSCENE::pluginMul(MAXSCENE::pluginMul(newBasis ? *newBasis : MAXSCENE::SPluginMatrix(),
			                                        MAXSCENE::pluginMatrix(objectToLocal)),
			    morphFinalSpace ? *morphFinalSpace : MAXSCENE::SPluginMatrix());
		}
		// the normals turn through the inverse as the plugin inverts the matrix (FromExportSpace.invert())
		MAXSCENE::pluginRows33(MAXSCENE::pluginInverted(toExportSpace), fromExportSpace);
	}

	// RGB vertices
	if (mesh.mapSupport(0) && maxBaseBuild.NeedVertexColor)
		buildMesh.VertexFlags |= CVertexBuffer::PrimaryColorFlag;

	// UV channel routing
	uint mappingChannelUsed = 0;
	uint i;
	for (i = 0; i < MAX_MAX_TEXTURE; i++)
	{
		if (maxBaseBuild.UVRouting[i] == i)
			mappingChannelUsed |= 1 << i;
	}
	buildMesh.VertexFlags |= mappingChannelUsed << CVertexBuffer::TexCoord0;

	const uint count = std::min((uint)MAX_MAX_TEXTURE, (uint)CVertexBuffer::MaxStage);
	for (i = 0; i < count; i++)
	{
		if (maxBaseBuild.UVRouting[i] == 0xff)
			buildMesh.UVRouting[i] = (uint8)i;
		else
			buildMesh.UVRouting[i] = maxBaseBuild.UVRouting[i];
	}
	for (; i < CVertexBuffer::MaxStage; i++)
		buildMesh.UVRouting[i] = (uint8)i;

	// Vertices
	uint nNumVertices = (uint)mesh.Verts.size();
	buildMesh.Vertices.resize(nNumVertices);
	for (uint vertex = 0; vertex < nNumVertices; vertex++)
	{
		NLMISC::CVector v(mesh.Verts[vertex].x, mesh.Verts[vertex].y, mesh.Verts[vertex].z);
		buildMesh.Vertices[vertex] = MAXSCENE::pluginTransformPoint(toExportSpace, v);
	}

	// Does this object use a vertex program that needs vertex colors?
	bool vpColorVertex = false;
	if (getScriptAppDataInt(n, NEL3D_APPDATA_VERTEXPROGRAM_ID, 0) == 1)
		vpColorVertex = true;

	// Faces
	uint nNumFaces = (uint)mesh.Faces.size();
	buildMesh.Faces.resize(nNumFaces);
	uint zeroRadialNormals = 0;
	for (uint face = 0; face < nNumFaces; face++)
	{
		const SEvalFace &pFace = mesh.Faces[face];
		// A face in a radial group takes radial normals (CRadialVertices::isUsingRadialNormals)
		const bool useRadialNormal = (pFace.SmGroup & radial.Mask) != 0;

		// Material ID
		sint nMaterialID = (sint)pFace.matID();
		if (maxBaseBuild.NumMaterials > 0)
			nMaterialID %= maxBaseBuild.NumMaterials;
		else
			nMaterialID = 0;
		nMaterialID += maxBaseBuild.FirstMaterial;

		buildMesh.Faces[face].MaterialId = nMaterialID;
		buildMesh.Faces[face].SmoothGroup = pFace.SmGroup;

		const CMaterial &material = buildBaseMesh.Materials[nMaterialID];
		CRGBA diffuse = material.getDiffuse();
		CRGBA color = material.getColor();
		uint8 opacity = material.getOpacity();
		bool isLighted = material.isLighted();

		const SMaterialInfo &matInfo = maxBaseBuild.MaterialInfo[nMaterialID - maxBaseBuild.FirstMaterial];

		for (uint corner = 0; corner < 3; corner++)
		{
			CMesh::CCorner &pCorner = buildMesh.Faces[face].Corner[corner];
			pCorner.Vertex = pFace.V[corner];

			// Normal: transform through the inverted matrix as a plane (see the reference)
			float vNormal[3];
			if (useRadialNormal)
			{
				if (!radialLocalNormal(mesh, radial, pCorner.Vertex, pFace.SmGroup, vNormal))
					++zeroRadialNormals;
			}
			else
			{
				getLocalNormal(mesh, renderNormals, face, corner, vNormal);
			}
			pCorner.Normal = MAXSCENE::pluginTransformNormal(fromExportSpace, vNormal);

			// UVs
			uint nNumChannelUsed = (uint)matInfo.RemapChannel.size();
			uint uv;
			for (uv = 0; uv < nNumChannelUsed && uv < CVertexBuffer::MaxStage; uv++)
			{
				pCorner.Uvws[uv].U = 0.f;
				pCorner.Uvws[uv].V = 0.f;
				pCorner.Uvws[uv].W = 0.f;

				sint nMaxChan = matInfo.RemapChannel[uv].IndexInMaxMaterial;
				if (nMaxChan >= 0)
				{
					if (!mesh.mapSupport(nMaxChan))
						nMaxChan = matInfo.RemapChannel[uv].IndexInMaxMaterialAlternative;

					// UV transform matrix: identity when TextureMatrixEnabled (the runtime
					// applies it), else the placement of the map (NLMTL::placementMatrix), baked
					// into the UVs here as the reference exporter plugin bakes it. (The original
					// exports lack the placement of a map that a texture slot holds alone: the
					// defect of the plugin told at readUVGen in material_build.cpp.)
					float fCropU = matInfo.RemapChannel[uv].CropU;
					float fCropV = matInfo.RemapChannel[uv].CropV;
					float fCropW = matInfo.RemapChannel[uv].CropW;
					float fCropH = matInfo.RemapChannel[uv].CropH;

					if (nMaxChan >= 0 && mesh.mapSupport(nMaxChan))
					{
						const SMapChannel &mc = mesh.Maps.find(nMaxChan)->second;
						uint32 nMapVert = mc.Faces[face].T[corner];
						if (nMapVert < mc.Verts.size())
						{
							const Point3M &mapVert = mc.Verts[nMapVert];
							// uvTransformed = mapVert * uvMatrix, the identity where the material exports its texture
							// matrix: every map vertex goes through the product, as the plugin computes it. The identity
							// leaves a finite coordinate as it is stored (after the crop below, a zero of either sign too),
							// and a coordinate that is not a number reaches the other two through its product with zero:
							// a map vertex (0, 0, NaN) gives (NaN, NaN), whose vertex the build then merges with any of the
							// same position and normal, as in the reference export.
							const NLMTL::CUVMatrix &m = matInfo.TextureMatrixEnabled ? NLMTL::CUVMatrix::identity() : matInfo.RemapChannel[uv].UVMatrix;
							float u = mapVert.x * m.m[0][0] + mapVert.y * m.m[1][0] + mapVert.z * m.m[2][0] + m.m[3][0];
							float v = mapVert.x * m.m[0][1] + mapVert.y * m.m[1][1] + mapVert.z * m.m[2][1] + m.m[3][1];
							u = u * fCropW + fCropU;
							v = (1.f - v) * fCropH + fCropV;
							pCorner.Uvws[uv].U = u;
							pCorner.Uvws[uv].V = v;
							pCorner.Uvws[uv].W = 0;
						}
					}
				}
			}
			for (; uv < nNumChannelUsed && uv < CVertexBuffer::MaxStage; uv++)
			{
				pCorner.Uvws[uv].U = 0.f;
				pCorner.Uvws[uv].V = 0.f;
				pCorner.Uvws[uv].W = 0.f;
			}

			// Alpha
			pCorner.Color.A = 255;
			if (matInfo.AlphaVertex && (buildMesh.VertexFlags & CVertexBuffer::PrimaryColorFlag))
			{
				uint channel = matInfo.AlphaVertexChannel;
				if (mesh.mapSupport(channel))
				{
					const SMapChannel &mc = mesh.Maps.find(channel)->second;
					uint32 nMapVert = mc.Faces[face].T[corner];
					if (nMapVert < mc.Verts.size())
					{
						const Point3M &colorVert = mc.Verts[nMapVert];
						float fR = colorVert.x * 255.f + 0.5f;
						float fG = colorVert.y * 255.f + 0.5f;
						float fB = colorVert.z * 255.f + 0.5f;
						float fA = (fR + fG + fB) / 3;
						clamp(fA, 0.f, 255.f);
						pCorner.Color.A = (uint8)fA;
					}
				}
			}
			pCorner.Color.A = (uint8)((pCorner.Color.A * opacity) / 255);

			// Color
			pCorner.Color.R = 255;
			pCorner.Color.G = 255;
			pCorner.Color.B = 255;
			if ((matInfo.ColorVertex && (buildMesh.VertexFlags & CVertexBuffer::PrimaryColorFlag)) || vpColorVertex)
			{
				if (mesh.mapSupport(0))
				{
					const SMapChannel &mc = mesh.Maps.find(0)->second;
					uint32 nMapVert = mc.Faces[face].T[corner];
					if (nMapVert < mc.Verts.size())
					{
						const Point3M &colorVert = mc.Verts[nMapVert];
						float fR = colorVert.x * 255.f + 0.5f;
						float fG = colorVert.y * 255.f + 0.5f;
						float fB = colorVert.z * 255.f + 0.5f;
						clamp(fR, 0.f, 255.f);
						clamp(fG, 0.f, 255.f);
						clamp(fB, 0.f, 255.f);
						pCorner.Color.R = (uint8)fR;
						pCorner.Color.G = (uint8)fG;
						pCorner.Color.B = (uint8)fB;
					}
				}
			}

			// Modulate the color
			if (!vpColorVertex)
			{
				uint8 alphaBackup = pCorner.Color.A;
				pCorner.Color.modulateFromColor(pCorner.Color, isLighted ? diffuse : color);
				pCorner.Color.A = alphaBackup;
			}
		}
	}

	if (zeroRadialNormals)
		fprintf(stderr, "WARNING: node '%s': %u corners of its radial normals have a vertex at the pivot, or radial groups whose directions "
		                "cancel there: their normal is zero, as in the reference export. Move the pivot off the mesh\n",
		    nodeName(node).c_str(), zeroRadialNormals);

	// Interfaces (MRM normal correction): none until the interface-mesh decode lands.
	buildMesh.Interfaces.clear();
	buildMesh.InterfaceLinks.clear();

	// Vertex program: the wind tree program of the node's properties (NLGLTF::nodeVertexProgram, which the build from a
	// glTF reads the same properties with), none where a material takes the program of its shader (per-pixel lighting;
	// that program is not built)
	{
		NL3D::CMaterial::TShader shader;
		std::string problem;
		buildMesh.MeshVertexProgram = NLGLTF::nodeVertexProgram(NODEPROPS::CMaxNodeProps(n), hasMaterialWithShaderForVP(node, shader), &problem);
		if (!problem.empty())
		{
			// (said once per file: the node is built in more than one pass of a tool)
			const std::string source = MATBUILD::messageSource();
			const std::string line = NLMISC::toString("WARNING: node '%s'%s: %s", nodeName(node).c_str(), source.empty() ? "" : (" in " + source).c_str(), problem.c_str());
			if (MATBUILD::firstSaid(line))
				fprintf(stderr, "%s\n", line.c_str());
		}
	}
}

MAXSCENE::SPluginMatrix lodNodeBasis(const Matrix3M &lodLocal, const Matrix3M &lodNodeTM, const NLMISC::CVector &listerScale,
    const NLMISC::CQuat &listerRot, const NLMISC::CVector &listerPos, bool listerSkinned)
{
	// The parent matrix of the slot (reference export_mesh.cpp:283-297): the LOD node's node matrix, else the default
	// transform of the node with the list composed again as buildNeLMatrix does (export_mesh.cpp:53-63)
	const MAXSCENE::SPluginMatrix parent = listerSkinned ? MAXSCENE::pluginMatrix(lodNodeTM)
	                                                     : MAXSCENE::pluginComposeMatrix(listerScale, listerRot, listerPos);
	// The LOD node's local matrix, as a matrix (export_mesh.cpp:1351-1354), into the parent (:1358), in the plugin's
	// arithmetic
	return MAXSCENE::pluginMul(MAXSCENE::pluginInverted(parent), MAXSCENE::pluginMatrix(lodLocal));
}

MAXSCENE::SPluginMatrix lodNodeBasis(INode &lodNode, INode &lister, SNodeTMCache &tmCache, bool listerSkinned)
{
	// the default transform of the node with the list is that of its base (buildBaseMeshInterface)
	NLMISC::CVector scale, pos;
	NLMISC::CQuat rot;
	decompMatrix(scale, rot, pos, getLocalMatrix(lister, tmCache));
	return lodNodeBasis(getLocalMatrix(lodNode, tmCache), getNodeTM(&lodNode, tmCache), scale, rot, pos, listerSkinned);
}

MAXSCENE::SPluginMatrix listerBasis(INode &lister, SNodeTMCache &tmCache)
{
	// buildMeshGeom of the first slot, with the node's own local matrix as the parent (export_mesh.cpp:240, :1358)
	const MAXSCENE::SPluginMatrix local = MAXSCENE::pluginMatrix(getLocalMatrix(lister, tmCache));
	return MAXSCENE::pluginMul(MAXSCENE::pluginInverted(local), local);
}

bool isCoarseMeshSlot(CSceneClass *node)
{
	return NODEPROPS::nodePropBool(node, NLSCENEPROPS::LodCoarseMesh);
}

sint32 coarseMeshVertexFormat()
{
	return NL3D_COARSEMESH_VERTEX_FORMAT_EXPORT;
}

void buildMRMParameters(CSceneClass *node, CMRMParameters &params)
{
	params.NLods = getScriptAppDataInt(node, NEL3D_APPDATA_LOD_NB_LOD, 11);
	params.Divisor = getScriptAppDataInt(node, NEL3D_APPDATA_LOD_DIVISOR, 20);
	switch (getScriptAppDataInt(node, NEL3D_APPDATA_LOD_SKIN_REDUCTION, 1))
	{
	case 0:
		params.SkinReduction = CMRMParameters::SkinReductionMin;
		break;
	case 1:
		params.SkinReduction = CMRMParameters::SkinReductionMax;
		break;
	case 2:
		params.SkinReduction = CMRMParameters::SkinReductionBest;
		break;
	}
	params.DistanceFinest = getScriptAppDataFloat(node, NEL3D_APPDATA_LOD_DISTANCE_FINEST, 5.f);
	params.DistanceMiddle = getScriptAppDataFloat(node, NEL3D_APPDATA_LOD_DISTANCE_MIDDLE, 30.f);
	params.DistanceCoarsest = getScriptAppDataFloat(node, NEL3D_APPDATA_LOD_DISTANCE_COARSEST, 200.f);
}

void buildBSList(INode &node, SNodeTMCache &tmCache,
                 const std::vector<CSceneClass *> &mods,
                 const NL3D::CMesh::CMeshBuild &exportMesh, bool skinned,
                 bool exportLighting,
                 std::vector<NL3D::CMesh::CMeshBuild *> &bsList)
{
	static const NLMISC::CClassId CLASSID_MORPHER(0x17bb6854, 0xa5cba2a3);
	CReferenceMaker *morph = nullptr;
	for (uint i = 0; i < mods.size() && !morph; ++i)
		if (mods[i]->classDesc()->classId() == CLASSID_MORPHER)
			morph = dynamic_cast<CReferenceMaker *>(mods[i]);
	if (!morph)
		return;

	MAXSCENE::SPluginMatrix finalSpace;
	if (skinned)
		finalSpace = MAXSCENE::pluginMatrix(getNodeTM(&node, tmCache));

	for (uint i = 0; i < 100; ++i)
	{
		if (101 + i >= morph->nbReferences())
			break;
		INode *target = dynamic_cast<INode *>(morph->getReference(101 + i));
		if (!target)
			continue;
		SEvalMesh tmesh;
		if (!MESHEVAL::evalNodeMesh(*target, tmesh, nullptr))
		{
			fprintf(stderr, "WARNING: morph target '%s' of '%s' failed mesh eval; channel dropped\n",
			        nodeName(*target).c_str(), nodeName(node).c_str());
			continue;
		}
		SMaxMeshBaseBuild tMax;
		NL3D::CMeshBase::CMeshBaseBuild tBase;
		buildBaseMeshInterface(tBase, tMax, *target, tmCache, getLocalMatrix(*target, tmCache),
		                       exportLighting);
		// (the list holds it from here: a read that throws leaves it to the caller, which deletes the list)
		NL3D::CMesh::CMeshBuild *mb = new NL3D::CMesh::CMeshBuild;
		bsList.push_back(mb);
		buildMeshInterface(tmesh, *mb, tBase, tMax, *target, tmCache, false, &finalSpace);
		if (mb->Vertices.size() != exportMesh.Vertices.size())
		{
			fprintf(stderr, "WARNING: morph target '%s' of '%s' has %u verts vs base %u; channel dropped\n",
			        nodeName(*target).c_str(), nodeName(node).c_str(),
			        (uint)mb->Vertices.size(), (uint)exportMesh.Vertices.size());
			bsList.pop_back();
			delete mb;
			continue;
		}
		// Interface-vert corner normals come from the (welded) base.
		if (exportMesh.InterfaceVertexFlag.size() != 0)
		{
			for (uint k = 0; k < mb->Faces.size() && k < exportMesh.Faces.size(); ++k)
				for (uint l = 0; l < 3; ++l)
				{
					uint vert = mb->Faces[k].Corner[l].Vertex;
					if (vert < exportMesh.InterfaceVertexFlag.size() && exportMesh.InterfaceVertexFlag.get(vert))
						mb->Faces[k].Corner[l].Normal = exportMesh.Faces[k].Corner[l].Normal;
				}
		}
	}
}

} /* namespace MESHBUILD */

/* end of file */
