/**
 * \file interface_build.cpp
 * \brief See interface_build.h.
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

#include "interface_build.h"

#include <algorithm>
#include <cstdio>
#include <list>
#include <map>
#include <set>

#include <nel/misc/aabbox.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/quad_grid.h>

#include "mesh_eval.h"
#include "../pipeline_max_export_common/biped_anim.h"
#include "../pipeline_max_export_common/biped_rig.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/scene.h"

using namespace NLMISC;
using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;

namespace IFACEBUILD {

// ---------------------------------------------------------------------------------------------

MAXSCENE::SPluginMatrix interfaceToWorldMat(INode &node, SNodeTMCache &tmCache, bool skinned, const MAXSCENE::SPluginMatrix *newBasis)
{
	if (skinned)
		return MAXSCENE::SPluginMatrix();
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	Matrix3M nodeTM = getNodeTM(&node, tmCache);
	Point3M opos;
	QuatM orot;
	ScaleValueM oscale;
	readObjectOffset(n, opos, orot, oscale);
	Matrix3M objectTM = objectMatrix(nodeTM, opos, orot, oscale);
	Matrix3M objectToLocal = objectTM * inverseNodeTM(&node, tmCache);
	// `toWorld * FromExportSpace` (export_mesh.cpp:1120), the export space as MESHBUILD::buildMeshInterface makes it, in
	// the plugin's arithmetic
	const MAXSCENE::SPluginMatrix toExportSpace = MAXSCENE::pluginMul(
	    MAXSCENE::pluginMul(newBasis ? *newBasis : MAXSCENE::SPluginMatrix(), MAXSCENE::pluginMatrix(objectToLocal)), MAXSCENE::SPluginMatrix());
	return MAXSCENE::pluginMul(MAXSCENE::pluginMatrix(objectTM), MAXSCENE::pluginInverted(toExportSpace));
}

// ---------------------------------------------------------------------------------------------

// One interface polygon (SMeshInterface): WORLD-space ordered border vertices + per-vertex edge normals — the
// exact structure the reference's CMeshInterface holds (export_mesh_interface.cpp:48-130).

void SMeshInterface::buildBBox(CAABBox &dest) const
{
	CVector minV = Verts[0].Pos, maxV = Verts[0].Pos;
	for (uint k = 1; k < Verts.size(); ++k)
	{
		minV.minof(minV, Verts[k].Pos);
		maxV.maxof(maxV, Verts[k].Pos);
	}
	dest.setMinMax(minV, maxV);
}

bool findWeld(const std::vector<SMeshInterface> &interfaces, const CVector &pos, float threshold, uint &interfaceId,
    uint &vertexId)
{
	// The nearest below the threshold; a later vertex replaces it only when strictly nearer, so that of equal distances
	// the first one is kept
	bool found = false;
	float nearest = threshold;
	for (uint m = 0; m < interfaces.size(); ++m)
	{
		const std::vector<SInterfaceVert> &verts = interfaces[m].Verts;
		for (uint k = 0; k < verts.size(); ++k)
		{
			const float dist = MAXSCENE::pluginNorm(pos - verts[k].Pos);
			if (dist < nearest)
			{
				nearest = dist;
				interfaceId = m;
				vertexId = k;
				found = true;
			}
		}
	}
	return found;
}

// ---------------------------------------------------------------------------------------------
// Border-polygon extraction — CExportNel::maxPolygonMeshToOrderedPoly (export_misc.cpp:1020):
// segments referenced by exactly one triangle are border segments; order them into a loop
// starting from the FIRST border segment's V0 (std::map order = (minV, maxV) lexicographic),
// advancing with find_if from the list head. avgNormal = normalized sum of face normals.

struct SSeg
{
	uint V0, V1;
	SSeg(uint v0, uint v1) : V0(v0), V1(v1) { }
	bool operator<(const SSeg &o) const
	{
		uint lv0 = std::min(V0, V1), lv1 = std::max(V0, V1);
		uint rv0 = std::min(o.V0, o.V1), rv1 = std::max(o.V0, o.V1);
		if (lv0 != rv0) return lv0 < rv0;
		return lv1 < rv1;
	}
};

// World-space corner of an interface polygon: the plugin's CMatrix * CVector of the object matrix (export_misc.cpp:1068)
static inline CVector worldVert(const SEvalMesh &mesh, uint vi, const MAXSCENE::SPluginMatrix &toWorld)
{
	const MAXMATH::Point3M &p = mesh.Verts[vi];
	return MAXSCENE::pluginTransformPoint(toWorld, CVector(p.x, p.y, p.z));
}

static void meshToOrderedPoly(const SEvalMesh &mesh, const MAXSCENE::SPluginMatrix &toWorld,
    std::vector<CVector> &dest, CVector &avgNormal)
{
	avgNormal.set(0, 0, 0);
	typedef std::map<SSeg, uint> TSegMap;
	TSegMap segs;
	for (uint k = 0; k < mesh.Faces.size(); ++k)
	{
		// face normal in world (reference getMaxFaceNormal: (c1-c0)^(c2-c1), normalized), in the plugin's arithmetic
		CVector c0 = worldVert(mesh, mesh.Faces[k].V[0], toWorld);
		CVector c1 = worldVert(mesh, mesh.Faces[k].V[1], toWorld);
		CVector c2 = worldVert(mesh, mesh.Faces[k].V[2], toWorld);
		avgNormal += MAXSCENE::pluginNormed(MAXSCENE::pluginCross(c1 - c0, c2 - c1));
		for (uint l = 0; l < 3; ++l)
		{
			SSeg seg(mesh.Faces[k].V[l], mesh.Faces[k].V[(l + 1) % 3]);
			TSegMap::iterator it = segs.find(seg);
			if (it != segs.end())
				++it->second;
			else
				segs[seg] = 1;
		}
	}
	avgNormal = MAXSCENE::pluginNormed(avgNormal);

	std::list<SSeg> borderSegs;
	for (TSegMap::const_iterator it = segs.begin(); it != segs.end(); ++it)
		if (it->second == 1)
			borderSegs.push_back(it->first);

	dest.clear();
	if (borderSegs.empty()) return;

	dest.push_back(worldVert(mesh, borderSegs.begin()->V0, toWorld));
	uint nextToFind = borderSegs.begin()->V1;
	borderSegs.pop_front();
	for (;;)
	{
		std::list<SSeg>::iterator nextSeg = borderSegs.begin();
		for (; nextSeg != borderSegs.end(); ++nextSeg)
			if (nextSeg->V0 == nextToFind || nextSeg->V1 == nextToFind)
				break;
		if (nextSeg == borderSegs.end()) return;
		dest.push_back(worldVert(mesh, nextSeg->V0 == nextToFind ? nextSeg->V0 : nextSeg->V1, toWorld));
		nextToFind = (nextSeg->V0 == nextToFind) ? nextSeg->V1 : nextSeg->V0;
		borderSegs.erase(nextSeg);
	}
}

// ---------------------------------------------------------------------------------------------
// Interface-file loading (cached): every geometry node of the interface .max contributes one
// border polygon, verts in WORLD space of the INTERFACE scene, per-vertex normals from the
// prev/next border edges × the polygon's average normal (export_mesh_interface.cpp:134-189).

typedef std::map<std::string, std::vector<SMeshInterface> > TInterfaceCache;
static TInterfaceCache s_interfaceCache;

void clearInterfaceCache()
{
	s_interfaceCache.clear();
}

// The interface file is read at the time it was saved at, or at the frame the scene of the node using it was given
// (CScene::setGivenFrame), as an object shown from another file; the cache holds each file at each of these
static const std::vector<SMeshInterface> *loadInterfaces(const std::string &authoredPath, const INode &user)
{
	// Strip at NUL (some appdata strings carry uninitialized tail bytes past the terminator),
	// append .max when the extension is missing, resolve through the database root.
	std::string path = authoredPath.c_str(); // NUL strip
	if (NLMISC::CFile::getExtension(path).empty())
		path += ".max";
	std::string resolved;
	if (!resolveDbPath(path, resolved))
	{
		fprintf(stderr, "WARNING: node '%s' is not welded: its interface file '%s' %s\n", ucstring(user.userName()).toUtf8().c_str(),
		    path.c_str(), DBPATH::notResolved(path).c_str());
		return nullptr;
	}
	uint32 frame = 0;
	const CSceneClass *userClass = dynamic_cast<const CSceneClass *>(&user);
	const bool given = userClass && userClass->givenFrame(frame);
	const std::string key = given ? resolved + NLMISC::toString("\t%u", frame) : resolved;
	TInterfaceCache::iterator it = s_interfaceCache.find(key);
	if (it != s_interfaceCache.end())
		return it->second.empty() ? nullptr : &it->second;
	std::vector<SMeshInterface> &out = s_interfaceCache[key];

	SLoadedMax *lm = loadMaxFileCached(resolved);
	if (!lm || !lm->Scene)
	{
		fprintf(stderr, "WARNING: cannot load interface file '%s'\n", resolved.c_str());
		return nullptr;
	}
	std::string why;
	if (!given)
	{
		lm->Scene->clearGivenFrame();
	}
	else if (!lm->Scene->setGivenFrame(frame, why))
	{
		fprintf(stderr, "WARNING: interface file '%s' is not read at the given frame: %s\n", resolved.c_str(), why.c_str());
		return nullptr;
	}
	CSceneClassContainer *ssc = lm->Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;
	// The meshes and shapes that give no polygon, by name and why: the authoring of the file, and what is not evaluated here
	std::string noPolygon, notEvaluated;
	for (CStorageContainer::TStorageObjectConstIt nit = ssc->chunks().begin();
	     nit != ssc->chunks().end(); ++nit)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(nit->second);
		if (!node) continue;
		CSceneClass *base = baseObjectOf(*node, nullptr, nullptr);
		if (!base) continue;
		// The corpus interface files draw their border polygons as SplineShape/Line nodes
		// (+ Edit Mesh) — the reference's ConvertToType handles those transparently, and so
		// does evalNodeMesh via the spline-cap path (closed spline → capped mesh whose border
		// ring is exactly the interface polygon). Accept both superclasses.
		TSClassId scid = base->classDesc()->superClassId();
		if (scid != SCLASS_GEOMOBJECT && scid != 0x40 /* SHAPE */) continue;
		SEvalMesh mesh;
		if (!evalNodeMesh(*node, mesh, nullptr))
		{
			notEvaluated += (notEvaluated.empty() ? "'" : ", '") + nodeName(*node) + "'";
			continue;
		}
		if (mesh.Faces.empty())
		{
			noPolygon += (noPolygon.empty() ? "'" : ", '") + nodeName(*node) + "' (it has no faces)";
			continue;
		}
		// object → world of the INTERFACE scene: objectTM = offsetTM * nodeTM
		Matrix3M nodeTM = getNodeTM(node, tmCache);
		MAXMATH::Point3M opos;
		MAXMATH::QuatM orot;
		MAXMATH::ScaleValueM oscale;
		readObjectOffset(node, opos, orot, oscale);
		Matrix3M objectTM = objectMatrix(nodeTM, opos, orot, oscale);
		const MAXSCENE::SPluginMatrix toWorld = MAXSCENE::pluginMatrix(objectTM);

		std::vector<CVector> poly;
		CVector polyNormal;
		meshToOrderedPoly(mesh, toWorld, poly, polyNormal);
		if (poly.empty())
		{
			noPolygon += (noPolygon.empty() ? "'" : ", '") + nodeName(*node) + "' (its faces are closed, without an open border)";
			continue;
		}

		SMeshInterface mi;
		uint numVerts = (uint)poly.size();
		mi.Verts.resize(numVerts);
		for (uint k = 0; k < numVerts; ++k)
			mi.Verts[k].Pos = poly[k];
		for (uint k = 0; k < numVerts; ++k)
		{
			CVector prevNorm = MAXSCENE::pluginCross(mi.Verts[k].Pos - mi.Verts[(k + numVerts - 1) % numVerts].Pos, polyNormal);
			CVector nextNorm = MAXSCENE::pluginCross(mi.Verts[(k + 1) % numVerts].Pos - mi.Verts[k].Pos, polyNormal);
			mi.Verts[k].Normal = MAXSCENE::pluginNormed(prevNorm + nextNorm);
		}
		out.push_back(mi);
	}
	if (!noPolygon.empty())
		fprintf(stderr, "ASSET ERROR: the interface file '%s' has nodes that give no polygon: %s. No mesh is welded at them: the polygon of a "
		                "node is the open border of its faces, so cap the ring, or take the node out of the file\n",
		    resolved.c_str(), noPolygon.c_str());
	if (!notEvaluated.empty())
		fprintf(stderr, "WARNING: the interface file '%s' has nodes the export does not evaluate: %s. No mesh is welded at them: make them "
		                "editable meshes\n",
		    resolved.c_str(), notEvaluated.c_str());
	if (out.empty())
	{
		fprintf(stderr, "WARNING: no interface polygons in '%s'\n", resolved.c_str());
		return nullptr;
	}
	return &out;
}

// ---------------------------------------------------------------------------------------------
// MRM bookkeeping — ApplyMeshInterfacesForMRM (export_mesh_interface.cpp:199): store the
// interface polys in OBJECT space on the build, link every in-threshold vertex to its nearest interface vertex, and
// align each linked vertex through the CMeshMRMSkinned packed-vertex round-trip.

void applyForMRM(const std::vector<SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild,
    const MAXSCENE::SPluginMatrix &toWorldMat, float threshold)
{
	// the matrices and the products in the plugin's arithmetic (export_mesh_interface.cpp:202-223)
	const MAXSCENE::SPluginMatrix toObjectMat = MAXSCENE::pluginInverted(toWorldMat);
	const MAXSCENE::SPluginMatrix toObjectMatNormal = MAXSCENE::pluginTransposed33(MAXSCENE::pluginInverted(MAXSCENE::pluginWithoutPos(toObjectMat)));

	mbuild.Interfaces.resize(interfaces.size());
	for (uint m = 0; m < interfaces.size(); ++m)
	{
		mbuild.Interfaces[m].Vertices.resize(interfaces[m].Verts.size());
		for (uint k = 0; k < mbuild.Interfaces[m].Vertices.size(); ++k)
		{
			mbuild.Interfaces[m].Vertices[k].Pos = MAXSCENE::pluginTransformPoint(toObjectMat, interfaces[m].Verts[k].Pos);
			mbuild.Interfaces[m].Vertices[k].Normal = MAXSCENE::pluginNormed(MAXSCENE::pluginTransformPoint(toObjectMatNormal, interfaces[m].Verts[k].Normal));
		}
	}

	mbuild.InterfaceLinks.resize(mbuild.Vertices.size());
	for (uint k = 0; k < mbuild.Vertices.size(); ++k)
	{
		mbuild.InterfaceLinks[k].InterfaceId = -1;
		uint interfaceId, snapTo;
		if (findWeld(interfaces, MAXSCENE::pluginTransformPoint(toWorldMat, mbuild.Vertices[k]), threshold, interfaceId, snapTo))
		{
			mbuild.InterfaceLinks[k].InterfaceId = interfaceId;
			mbuild.InterfaceLinks[k].InterfaceVertexId = snapTo;
			mbuild.InterfaceVertexFlag.set(k);

			// Force pack / unpack to be aligned with CMeshMRMSkinned vertices — the
			// reference's exact round-trip, so interface vertices of separately-exported
			// meshes land on identical packed positions.
			NL3D::CMeshMRMSkinnedGeom::CPackedVertexBuffer::CPackedVertex vertex;
			vertex.setPos(mbuild.Vertices[k], NL3D_MESH_MRM_SKINNED_DEFAULT_POS_SCALE);
			vertex.getPos(mbuild.Vertices[k], NL3D_MESH_MRM_SKINNED_DEFAULT_POS_SCALE);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Normal correction, variant 0 — ApplyMeshInterfacesUsingInterfaceNormals: welding corners
// SNAP position to their nearest interface vertex and take its normal (both back in object space).

void applyUsingInterfaceNormals(const std::vector<SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild,
    const MAXSCENE::SPluginMatrix &toWorldMat, float threshold)
{
	const MAXSCENE::SPluginMatrix invMat = MAXSCENE::pluginInverted(toWorldMat);
	for (uint k = 0; k < mbuild.Faces.size(); ++k)
	{
		for (uint l = 0; l < 3; ++l)
		{
			CVector &vert = mbuild.Vertices[mbuild.Faces[k].Corner[l].Vertex];
			uint interfaceId, snapTo;
			if (findWeld(interfaces, MAXSCENE::pluginTransformPoint(toWorldMat, vert), threshold, interfaceId, snapTo))
			{
				const SInterfaceVert &to = interfaces[interfaceId].Verts[snapTo];
				vert = MAXSCENE::pluginTransformPoint(invMat, to.Pos);
				mbuild.Faces[k].Corner[l].Normal = MAXSCENE::pluginTransformVector(invMat, to.Normal);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Normal correction, variant 1 (corpus-dominant) — ApplyMeshInterfacesUsingSceneNormals: for
// each welding corner, area-weighted normal of every scene face sharing a smoothing group and
// having any vertex within threshold, in the sweep of the interface the corner welds to (findWeld). Faces come from the
// whole CURRENT scene, put into a quad grid in tree order and taken in the order its selection gives them, as the plugin
// takes them.

struct SNodeFace
{
	CVector P[3];
	uint32 SmoothGroup;
	// (in the plugin's arithmetic)
	CVector getNormal() const { return MAXSCENE::pluginNormed(MAXSCENE::pluginCross(P[1] - P[0], P[2] - P[1])); }
	float getArea() const { return 0.5f * MAXSCENE::pluginNorm(MAXSCENE::pluginCross(P[1] - P[0], P[2] - P[0])); }
	void buildBBox(CAABBox &dest) const
	{
		CVector minV(P[0]), maxV(P[0]);
		minV.minof(minV, P[1]); minV.minof(minV, P[2]);
		maxV.maxof(maxV, P[1]); maxV.maxof(maxV, P[2]);
		dest.setMinMax(minV, maxV);
	}
};

typedef NL3D::CQuadGrid<SNodeFace> TNodeFaceQG;

// The helpers of the program, none of which converts to a mesh: the dummy, the bone of its first versions (a helper), the tape
// measure, the grid, the point and the protractor
static bool isHelperOfTheProgram(const NLMISC::CClassId &cid)
{
	static const uint32 s_Helpers[] = { 0x00876234, 0x008a63c0, 0x00002011, 0x00002010, 0x00002013, 0x00002014 };
	for (uint i = 0; i < sizeof(s_Helpers) / sizeof(s_Helpers[0]); ++i)
		if (cid == NLMISC::CClassId(s_Helpers[i], 0x00000000))
			return true;
	return false;
}

TSweepRule sweepRule(INode &node)
{
	const CNodeImpl *n = dynamic_cast<const CNodeImpl *>(&node);
	CSceneClass *object = n ? XREFRESOLVE::baseObjectOf(node) : nullptr;
	if (!object)
		return SweepNoMesh;
	const NLMISC::CClassId cid = object->classDesc()->classId();
	const TSClassId scid = object->classDesc()->superClassId();
	if (cid == PMAX_EXPORT_IDS::CLASSID_BIPED_OBJECT)
		return SweepBipedObject;
	if (scid == SCLASS_HELPER)
	{
		if (!n->isRenderable())
			return SweepHelperNotRenderable;
		return isHelperOfTheProgram(cid) ? SweepNoMesh : SweepTaken;
	}
	// A geometry and a shape convert to a mesh, but for the target of a light or a camera (MAXSCENE::isMesh); the object of an
	// XRef object whose source is not found may
	if ((scid == SCLASS_GEOMOBJECT && cid != CLASSID_TARGET) || scid == SCLASS_SHAPE || XREFRESOLVE::isXRefObject(object))
		return SweepTaken;
	return SweepNoMesh;
}

// Whether the node is linked under a part of a biped
static bool isUnderBiped(INode &node)
{
	for (INode *p = node.parent(); p && dynamic_cast<CNodeImpl *>(p); p = p->parent())
		if (PMAX_RIG::isBipedBoneNode(p) || PMAX_RIG::isBipedComNode(p))
			return true;
	return false;
}

// Where the nodes linked under the parts of the bipeds are: getNodeTM reads no controller of a biped, so these are placed by a
// cache of their own, in which the parts stand as they do at the time the scene is read at (BIPANIM::bipedPoseAt). The pose is
// not the program's to the bit, but within 0.31 mm and a turn of 0.0008 of the 33 matrices the program listed of the arm and
// the spine of three animated bipeds. In the files of the graphics folder that weld from the scene, no mesh under a biped has a
// vertex nearer than 16 mm to a welded corner, at a threshold of 5 mm: which faces a corner takes does not hang on it.
class CBipedPlaces
{
public:
	CBipedPlaces(CSceneClassContainer *ssc, const SNodeTMCache &tmCache)
	    : m_Container(ssc)
	    , m_Posed(false)
	{
		m_TMCache.SceneRoot = tmCache.SceneRoot;
		m_TMCache.Sink = tmCache.Sink;
		m_TMCache.KeyValue = tmCache.KeyValue;
	}

	/// The places, made when they are first asked for
	SNodeTMCache &tmCache()
	{
		sint32 ticks = 0;
		std::string why;
		if (!m_Posed && (m_TMCache.KeyValue == MAXSCENE::KeyValueAtTick0 || m_Container->scene()->readTime(ticks, why)))
			BIPANIM::bipedPoseAt(m_Container, ticks, m_TMCache.TM);
		m_Posed = true;
		return m_TMCache;
	}

private:
	CSceneClassContainer *m_Container;
	SNodeTMCache m_TMCache;
	bool m_Posed;
};

// What keeps the place of a node from being read: its own transform or that of a node it is linked under (SNodeTMCache::Gaps,
// which getNodeTM fills). Empty for a node whose place is read.
static std::string placeNotRead(INode &node, const SNodeTMCache &tmCache)
{
	for (INode *p = &node; p && dynamic_cast<CNodeImpl *>(p); p = p->parent())
		if (tmCache.Gaps.find(p) != tmCache.Gaps.end())
			return p == &node ? std::string("its transform is not read") : "its parent '" + nodeName(*p) + "' has a transform that is not read";
	return std::string();
}

// The faces of the scene in world space, in tree order (the reference's AddNodeToQuadGrid, whose tests against the bounding box
// of the interface are made when the faces go into the quad grid): of every node the rule takes (sweepRule). The corners as the
// modelling program transforms a point. A node the rule takes whose mesh or place is not evaluated, or not at the time of the
// file, is left out and added to notEvaluated, by its name and why; the welded node itself is taken where its corners are, whatever was read of its place.
static void collectSceneFaces(INode *node, const INode &welded, CSceneClassContainer *ssc, SNodeTMCache &tmCache, CBipedPlaces &underBipeds,
    std::vector<SNodeFace> &faces, std::vector<std::string> &notEvaluated)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(node);
	if (n && sweepRule(*n) == SweepTaken)
	{
		Matrix3M nodeTM;
		SEvalMesh mesh;
		std::string problem;
		try
		{
			SNodeTMCache &places = n != &welded && isUnderBiped(*n) ? underBipeds.tmCache() : tmCache;
			nodeTM = getNodeTM(n, places);
			if (n != &welded)
				problem = placeNotRead(*n, places);
			if (problem.empty() && !evalNodeMesh(*n, mesh, nullptr))
				problem = "its mesh is not evaluated";
		}
		catch (const EValueAtTime &e)
		{
			problem = MAXSCENE::valueNotReadText(e, nodeName(*n));
		}
		if (!problem.empty())
		{
			notEvaluated.push_back("'" + nodeName(*n) + "' (" + problem + ")");
		}
		else
		{
			MAXMATH::Point3M opos;
			MAXMATH::QuatM orot;
			MAXMATH::ScaleValueM oscale;
			readObjectOffset(n, opos, orot, oscale);
			const Matrix3M objectTM = objectMatrix(nodeTM, opos, orot, oscale);
			faces.reserve(faces.size() + mesh.Faces.size());
			for (uint k = 0; k < mesh.Faces.size(); ++k)
			{
				SNodeFace f;
				for (uint m = 0; m < 3; ++m)
				{
					// `Point3 pos = nodeMat * mesh.getVert(...)` (AddNodeToQuadGrid)
					const Point3M p = transformPoint(mesh.Verts[mesh.Faces[k].V[m]], objectTM);
					f.P[m].set(p.x, p.y, p.z);
				}
				f.SmoothGroup = mesh.Faces[k].SmGroup;
				faces.push_back(f);
			}
		}
	}
	std::vector<INode *> kids = PMAX_RIG::orderedChildrenOf(node, ssc);
	for (uint i = 0; i < kids.size(); ++i)
		collectSceneFaces(kids[i], welded, ssc, tmCache, underBipeds, faces, notEvaluated);
}

void applyUsingSceneNormals(INode &node, const std::vector<SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild,
    const MAXSCENE::SPluginMatrix &toWorldMat, float threshold, SNodeTMCache &tmCache)
{
	CSceneClassContainer *ssc = node.container();
	INode *root = ssc ? (INode *)ssc->scene()->rootNode() : nullptr;
	if (!root)
		return;
	std::vector<SNodeFace> sceneFaces;
	std::vector<std::string> notEvaluated;
	CBipedPlaces underBipeds(ssc, tmCache);
	collectSceneFaces(root, node, ssc, tmCache, underBipeds, sceneFaces, notEvaluated);
	if (!notEvaluated.empty())
	{
		std::string names;
		for (uint i = 0; i < notEvaluated.size(); ++i)
			names += (i ? ", " : "") + notEvaluated[i];
		fprintf(stderr, "WARNING: node '%s': the normals of its interface weld are taken without the faces of nodes of the scene the "
		                "export does not evaluate: %s; one of them that is part of the seam has to be an editable mesh, without keys "
		                "and not linked under a node whose transform is not read\n",
		    nodeName(node).c_str(), names.c_str());
	}

	const MAXSCENE::SPluginMatrix toWorldMatInv = MAXSCENE::pluginInverted(toWorldMat);
	std::vector<const SNodeFace *> candidateFaces;
	TNodeFaceQG sceneQG;
	for (uint k = 0; k < interfaces.size(); ++k)
	{
		CAABBox iBBox;
		interfaces[k].buildBBox(iBBox);
		// The reference extends the delimiter by adding ONLY the (max + threshold) point —
		// the min corner is NOT extended (export_mesh_interface.cpp:432 `iBBox.extend(
		// iBBox.getMax() + CVector(threshold,...))`). Replicated as-is.
		iBBox.extend(iBBox.getMax() + CVector(threshold, threshold, threshold));
		// The faces of the scene in a quad grid made as BuildNodeFacesQuadGrid makes it (16 cells across the largest side
		// of the delimiter, in the plane x z), whose selection gives the candidate faces of a corner, and the order the
		// normal of the corner sums them in
		sceneQG.clear();
		NLMISC::CMatrix qgBasis;
		qgBasis.identity();
		qgBasis.setRot(NLMISC::CVector::I, NLMISC::CVector::K, -NLMISC::CVector::J, true);
		sceneQG.changeBase(qgBasis);
		const NLMISC::CVector halfSize = iBBox.getHalfSize();
		float width = 2.f * NLMISC::maxof(halfSize.x, halfSize.y, halfSize.z);
		if (width == 0.f)
			width = 0.1f;
		const uint numQuads = 16;
		sceneQG.create(numQuads, width / numQuads);
		for (uint i = 0; i < sceneFaces.size(); ++i)
		{
			CAABBox faceBBox;
			sceneFaces[i].buildBBox(faceBBox);
			if (faceBBox.intersect(iBBox))
				sceneQG.insert(faceBBox.getMin(), faceBBox.getMax(), sceneFaces[i]);
		}

		for (uint l = 0; l < mbuild.Faces.size(); ++l)
		{
			for (uint m = 0; m < 3; ++m)
			{
				candidateFaces.clear();
				const CVector vert = MAXSCENE::pluginTransformPoint(toWorldMat, mbuild.Vertices[mbuild.Faces[l].Corner[m].Vertex]);
				// a corner takes its normal in the sweep of the interface it welds to
				uint interfaceId, vertexId;
				if (findWeld(interfaces, vert, threshold, interfaceId, vertexId) && interfaceId == k)
				{
					sceneQG.select(vert - CVector(threshold, threshold, threshold), vert + CVector(threshold, threshold, threshold));
					for (TNodeFaceQG::CIterator it = sceneQG.begin(); it != sceneQG.end(); ++it)
					{
						const SNodeFace &face = *it;
						if ((face.SmoothGroup & mbuild.Faces[l].SmoothGroup) == 0)
							continue;
						for (uint n2 = 0; n2 < 3; ++n2)
						{
							if (MAXSCENE::pluginNorm(face.P[n2] - vert) <= threshold)
							{
								candidateFaces.push_back(&face);
								break;
							}
						}
					}
					if (!candidateFaces.empty())
					{
						// BuildNormalFromNodeFaces: each area times the normal, added, normalised; back by the inverse
						CVector dest = CVector::Null;
						for (uint c = 0; c < candidateFaces.size(); ++c)
							dest += candidateFaces[c]->getArea() * candidateFaces[c]->getNormal();
						mbuild.Faces[l].Corner[m].Normal = MAXSCENE::pluginTransformVector(toWorldMatInv, MAXSCENE::pluginNormed(dest));
					}
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------

bool useInterfaceMesh(INode &node)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	std::string f = getScriptAppDataStr(n, NEL3D_APPDATA_INTERFACE_FILE, "");
	return !std::string(f.c_str()).empty();
}

void applyInterfaceToMeshBuild(INode &node, NL3D::CMesh::CMeshBuild &buildMesh,
    const MAXSCENE::SPluginMatrix &toWorldMat, SNodeTMCache &tmCache)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	std::string interfaceFile = getScriptAppDataStr(n, NEL3D_APPDATA_INTERFACE_FILE, "");
	interfaceFile = interfaceFile.c_str(); // NUL strip (uninitialized appdata tails)
	if (interfaceFile.empty()) return;

	float threshold = getScriptAppDataFloat(n, NEL3D_APPDATA_INTERFACE_THRESHOLD, -1.f);
	if (threshold < 0.f)
	{
		fprintf(stderr, "WARNING: invalid interface threshold on '%s'\n", nodeName(node).c_str());
		return;
	}

	const std::vector<SMeshInterface> *interfaces = loadInterfaces(interfaceFile, node);
	if (!interfaces) return;

	buildMesh.InterfaceVertexFlag.resize((uint)buildMesh.Vertices.size());

	applyForMRM(*interfaces, buildMesh, toWorldMat, threshold);

	bool useSceneNodeNormals =
		getScriptAppDataInt(n, NEL3D_APPDATA_GET_INTERFACE_NORMAL_FROM_SCENE_OBJECTS, 0) != 0;
	if (!useSceneNodeNormals)
	{
		applyUsingInterfaceNormals(*interfaces, buildMesh, toWorldMat, threshold);
	}
	else
	{
		applyUsingSceneNormals(node, *interfaces, buildMesh, toWorldMat, threshold, tmCache);
	}
}

} /* namespace IFACEBUILD */

/* end of file */
