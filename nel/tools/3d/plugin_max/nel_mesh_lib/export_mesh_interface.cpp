// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010-2019  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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


#include "stdafx.h"
#include "export_nel.h"
#include <modstack.h> // class IDerivedObject

#include <set>
#include <vector>
#include <iterator>

#include "nel/misc/line.h"
#include "nel/misc/polygon.h"
#include "nel/misc/path.h"
#include "nel/3d/quad_grid.h"
#include "nel/3d/mesh_mrm_skinned.h"
#include "export_appdata.h"



using namespace NLMISC;
using namespace NL3D;
using namespace std;




///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// a vertice of a mesh interface, private use
struct CMeshInterfaceVertex
{
	CVector Pos;
	CVector Normal;
};

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// a mesh Interface, private use
struct CMeshInterface
{
	std::vector<CMeshInterfaceVertex> Verts;

	// build a bbox from this interface
	void	buildBBox(NLMISC::CAABBox &dest)
	{
		nlassert(!Verts.empty());
		CVector minV = Verts[0].Pos;
		CVector maxV = Verts[0].Pos;		
		for(uint k = 1; k < Verts.size(); ++k)
		{
			minV.minof(minV, Verts[k].Pos);
			maxV.maxof(maxV, Verts[k].Pos);			
		}
		dest.setMinMax(minV, maxV);
	}

	// build this Interface from a max mesh (usually a polygon converted to a mesh)
	bool buildFromMaxMesh(INode &node, TimeValue tvTime);
};


///////////////////////
bool CMeshInterface::buildFromMaxMesh(INode &node, TimeValue tvTime)
{
	// Get a pointer on the object's node
	ObjectState os = node.EvalWorldState(tvTime);
    Object *obj = os.obj;

	// Check if there is an object
	if (!obj) return false;
	
	if (obj->CanConvertToType(Class_ID(TRIOBJ_CLASS_ID, 0))) 
	{ 
		// Get a triobject from the node
		TriObject *tri = (TriObject*)obj->ConvertToType(tvTime, Class_ID(TRIOBJ_CLASS_ID, 0));
		
		if (!tri) return false;

		// Note that the TriObject should only be deleted
		// if the pointer to it is not equal to the object
		// pointer that called ConvertToType()
		bool deleteIt=false;
		if (obj != tri) 
			deleteIt = true;
		Mesh &mesh = tri->GetMesh();

		// build a local to world matrix
		Matrix3 localToWorld = node.GetObjectTM(tvTime);
		CMatrix nelMatLocalToWorld;
		CExportNel::convertMatrix(nelMatLocalToWorld, localToWorld);

		// Build the vertices, setup in world
		CPolygon	poly;
		CVector		polyNormal;
		CExportNel::maxPolygonMeshToOrderedPoly(mesh, poly.Vertices, nelMatLocalToWorld, polyNormal);

		// copy to dst
		uint numVerts = poly.Vertices.size();
		Verts.resize(numVerts);
		uint k;
		for(k = 0; k < numVerts; ++k)
		{
			Verts[k].Pos= poly.Vertices[k];
		}

		// compute normals
		for(k = 0; k < numVerts; ++k)
		{
			CVector prevNorm = (Verts[k].Pos - Verts[(k + numVerts - 1) % numVerts].Pos) ^ polyNormal;
			CVector nextNorm = (Verts[(k + 1) % numVerts].Pos - Verts[k].Pos) ^ polyNormal;
			Verts[k].Normal = (prevNorm + nextNorm).normed();				
		}
		//
		if (deleteIt)
			tri->DeleteThis();
		tri = NULL;
		return true;						
	}
	return false;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** private func : the interface vertex a vertex at pos (world space) welds to: of the vertices of all the interfaces,
 * the nearest one whose distance to pos is below the threshold; of two at the same distance, the one of the first
 * interface, then the first of that interface. Two vertices of an interface may be closer to each other than the
 * threshold: a vertex on the second welds to the second. Returns false when no vertex is within the threshold.
 */
static bool FindInterfaceWeld(const std::vector<CMeshInterface> &interfaces, const NLMISC::CVector &pos, float threshold, uint &interfaceId, uint &vertexId)
{
	// The nearest below the threshold; a later vertex replaces it only when strictly nearer, so that of equal distances
	// the first one is kept
	bool found = false;
	float nearest = threshold;
	for (uint m = 0; m < interfaces.size(); ++m)
	{
		const std::vector<CMeshInterfaceVertex> &verts = interfaces[m].Verts;
		for (uint k = 0; k < verts.size(); ++k)
		{
			const float dist = (pos - verts[k].Pos).norm();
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

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// private func to apply a set of mesh Interface to a meshbuild
static void ApplyMeshInterfacesForMRM(std::vector<CMeshInterface> &interfaces, CMesh::CMeshBuild &mbuild, const NLMISC::CMatrix &toWorldMat, float threshold)
{	
	// get the mat from worldSpace to objectMat.
	CMatrix	toObjectMat= toWorldMat;
	toObjectMat.invert();
	// get the correct mat to apply to normals
	CMatrix	toObjectMatNormal= toObjectMat;
	toObjectMatNormal.setPos(CVector::Null);
	toObjectMatNormal.invert();
	toObjectMatNormal.transpose();


	// **** build Mesh Interfaces info in meshbuild
	mbuild.Interfaces.resize(interfaces.size());
	for(uint m = 0; m < interfaces.size(); ++m)
	{
		// Copy the polygon vertices/normals
		mbuild.Interfaces[m].Vertices.resize( interfaces[m].Verts.size() );
		for(uint k = 0; k < mbuild.Interfaces[m].Vertices.size(); ++k)
		{
			// back in object Space, because the CMeshInterface is in WorldSpace
			mbuild.Interfaces[m].Vertices[k].Pos= toObjectMat * interfaces[m].Verts[k].Pos;

			mbuild.Interfaces[m].Vertices[k].Normal= toObjectMatNormal * interfaces[m].Verts[k].Normal;
			mbuild.Interfaces[m].Vertices[k].Normal.normalize();
		}
	}

	// **** for every vertices, link to the nearest interface vertex
	mbuild.InterfaceLinks.resize(mbuild.Vertices.size());
	for(uint k = 0; k < mbuild.Vertices.size(); ++k)
	{
		// reset
		mbuild.InterfaceLinks[k].InterfaceId= -1;

		uint interfaceId, snapTo;
		if (::FindInterfaceWeld(interfaces, toWorldMat * mbuild.Vertices[k], threshold, interfaceId, snapTo))
		{
			mbuild.InterfaceLinks[k].InterfaceId = interfaceId;
			mbuild.InterfaceLinks[k].InterfaceVertexId = snapTo;
			mbuild.InterfaceVertexFlag.set(k);

			// Force pack / unpack to be aligned with CMeshMRMSkinned vertices
			CMeshMRMSkinnedGeom::CPackedVertexBuffer::CPackedVertex vertex;
			vertex.setPos(mbuild.Vertices[k], NL3D_MESH_MRM_SKINNED_DEFAULT_POS_SCALE);
			vertex.getPos(mbuild.Vertices[k], NL3D_MESH_MRM_SKINNED_DEFAULT_POS_SCALE);
		}
	}
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// private func to apply a set of mesh Interface to a meshbuild
static void ApplyMeshInterfacesUsingInterfaceNormals(std::vector<CMeshInterface> &interfaces, CMesh::CMeshBuild &mbuild, const NLMISC::CMatrix &toWorldMat, float threshold)
{
	// The pos of the interface vertex is in world space, so we put it back in object space
	const NLMISC::CMatrix invMat = toWorldMat.inverted();
	// for every faces
	for(uint k = 0; k < mbuild.Faces.size(); ++k)
	{
		// test each corner
		for(uint l = 0; l < 3; ++l)
		{
			// snap to the pos and the normal of the nearest interface vertex
			NLMISC::CVector &vert = mbuild.Vertices[mbuild.Faces[k].Corner[l].Vertex];
			uint interfaceId, snapTo;
			if (::FindInterfaceWeld(interfaces, toWorldMat * vert, threshold, interfaceId, snapTo))
			{
				const CMeshInterfaceVertex &to = interfaces[interfaceId].Verts[snapTo];
				vert = invMat * to.Pos;
				mbuild.Faces[k].Corner[l].Normal = invMat.mulVector(to.Normal);
			}
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// a face of a node, used in a quad tree
struct CNodeFace
{
	CVector P[3];			// vertices;
	uint32  SmoothGroup;    // smoothgroup;
	void	buildBBox(NLMISC::CAABBox &dest)
	{
		CVector minV(P[0]);
		CVector maxV(P[0]);
		minV.minof(minV, P[1]);
		minV.minof(minV, P[2]);
		maxV.maxof(maxV, P[1]);
		maxV.maxof(maxV, P[2]);
		dest.setMinMax(minV, maxV);
	}
	CVector getNormal() const
	{
		return ((P[1] - P[0]) ^ (P[2] - P[1])).normed();
	}

	float getArea() const
	{
		return 0.5f * ((P[1] - P[0]) ^ (P[2] - P[0])).norm();
	}
};

typedef NL3D::CQuadGrid<CNodeFace> TNodeFaceQG;

/** private func : whether the sweep of the scene leaves a node out of the normals of a weld. The sweep takes the faces of
 * every node whose object converts to a triangle mesh, except of:
 * - a Biped Object: what a biped shows of its parts, its center of mass and its footsteps, no surface of the character;
 * - a helper that is not renderable.
 * Everything else is taken. A mesh flagged not to export is: a file keeps the other side of a seam in it for its normals.
 * So is a mesh that is not renderable, and a geometry whose transform is that of a biped but whose object is another one.
 * The object is the one at the bottom of the stack: under a modifier a Biped Object evaluates to an object of another class.
 * The shape export makes the same choice (IFACEBUILD::sweepRule, pipeline_max_export_shape/interface_build.cpp).
 */
static bool IsLeftOutOfSceneNormals(INode &node)
{
	Object *obj = node.GetObjectRef();
	while (obj && obj->SuperClassID() == GEN_DERIVOB_CLASS_ID)
		obj = ((IDerivedObject *)obj)->GetObjRef();
	if (!obj)
		return false;
	return obj->ClassID() == SKELOBJ_CLASS_ID || (obj->SuperClassID() == HELPER_CLASS_ID && !node.Renderable());
}

/** Append faces from a node tree to the given quadgrid, but those of the nodes the rule leaves out (IsLeftOutOfSceneNormals)
  * The faces are taken with the modifiers of each node as they are when this runs: with their skin, or in their bind
  * pose when the caller disabled the skins of the scene (applyInterfaceToMeshBuild)
  */ 
static void AddNodeToQuadGrid(const NLMISC::CAABBox &delimiter, TNodeFaceQG &destQuadGrid, INode &node, TimeValue time)
{	 
	CAABBox nodeBBox;
	if (!::IsLeftOutOfSceneNormals(node) && CExportNel::buildMeshAABBox(node, nodeBBox, time))
	{
		if (delimiter.intersect(nodeBBox))
		{
			nldebug("Adding %s to mesh interface quad grid", MCharStrToUtf8(node.GetName()).c_str());
			// add this node tris
			ObjectState os = node.EvalWorldState(time);
			Object *obj = os.obj;	
			if (obj)
			{			
				if (obj->CanConvertToType(Class_ID(TRIOBJ_CLASS_ID, 0)))
				{				
					 // Get a triobject from the node
					TriObject *tri = (TriObject*)obj->ConvertToType(time, Class_ID(TRIOBJ_CLASS_ID, 0));
					if (tri)
					{
						// Note that the TriObject should only be deleted
						// if the pointer to it is not equal to the object
						// pointer that called ConvertToType()
						bool deleteIt = false;
						if (obj != tri) 
							deleteIt = true;
						Mesh &mesh = tri->GetMesh();

						Matrix3   nodeMat = node.GetObjectTM(time);
						CNodeFace nodeFace;

						NLMISC::CAABBox faceBBox;

						uint numFaceAdded = 0;
						for(sint l = 0; l < mesh.getNumFaces(); ++l)
						{
							for(uint m = 0; m < 3; ++m)
							{
								Point3 pos = nodeMat * mesh.getVert(mesh.faces[l].v[m]);
								CExportNel::convertVector(nodeFace.P[m], pos);
							}
							// test if we must insert in quadgrid
							nodeFace.buildBBox(faceBBox);
							if (faceBBox.intersect(delimiter))
							{
								nodeFace.SmoothGroup = mesh.faces[l].smGroup;
								destQuadGrid.insert(faceBBox.getMin(), faceBBox.getMax(), nodeFace);
								++ numFaceAdded;
							}
							
						}	
						nldebug("%d faces where added", numFaceAdded);
						//
						if (deleteIt)
							tri->DeleteThis();
						tri = NULL;
					}
				}
			}
		}
	}

	// deals with sons
	for(sint k = 0; k < node.NumberOfChildren(); ++k)
	{
		::AddNodeToQuadGrid(delimiter, destQuadGrid, *node.GetChildNode(k), time);
	}
}


/** Build a quadgrid of all the faces in a node and its sons that are inside the given BBox    
  * The quad grid is arbitrarily oriented in the X-Z plane (has this will mainly be used with characters)
  */ 
static void BuildNodeFacesQuadGrid(const NLMISC::CAABBox &delimiter, TNodeFaceQG &destQuadGrid, INode &baseNode, TimeValue time)
{	 
	const uint numQuads = 16;
	NLMISC::CMatrix	qgBasis;	
	qgBasis.identity();
	qgBasis.setRot(NLMISC::CVector::I, NLMISC::CVector::K, - NLMISC::CVector::J, true);
	destQuadGrid.changeBase (qgBasis);
	NLMISC::CVector halfSize = delimiter.getHalfSize();
	float width = 2.f * NLMISC::maxof(halfSize.x, halfSize.y, halfSize.z);
	if (width == 0.f) width = 0.1f;
	destQuadGrid.create(numQuads, width / numQuads);
	::AddNodeToQuadGrid(delimiter, destQuadGrid, baseNode, time);
}


/// Build a normal from a list of node faces. It is assumes that all faces share at least one smoothing group
static void BuildNormalFromNodeFaces(const std::vector<const CNodeFace *> &faces, NLMISC::CVector &dest)
{
	nlassert(!faces.empty());
	dest = CVector::Null;
	for(uint k = 0; k < faces.size(); ++k)
	{
		dest += faces[k]->getArea() * faces[k]->getNormal();
	}	
	dest.normalize();
}
 


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void ApplyMeshInterfacesUsingSceneNormals(INode &sceneBaseNode, std::vector<CMeshInterface> &interfaces, CMesh::CMeshBuild &mbuild, const NLMISC::CMatrix &toWorldMat, float threshold, TimeValue time)
{
	NLMISC::CMatrix toWorldMatInv = toWorldMat.inverted();
	std::vector<const CNodeFace *> candidateFaces;
	TNodeFaceQG sceneQG;
    // for each interface
	for(uint k = 0; k < interfaces.size(); ++k)
	{
		NLMISC::CAABBox iBBox;
		interfaces[k].buildBBox(iBBox);
		// extend bbox from threshold
		iBBox.extend(iBBox.getMax() + NLMISC::CVector(threshold, threshold, threshold));
		sceneQG.clear();
		::BuildNodeFacesQuadGrid(iBBox, sceneQG, sceneBaseNode, time);

		uint numWelds = 0;
		// test each corner of the meshbuild faces
		for(uint l = 0; l < mbuild.Faces.size(); ++l)
		{
			for(uint m = 0; m < 3; ++m)
			{
				candidateFaces.clear();
				const CVector &vert = toWorldMat * mbuild.Vertices[mbuild.Faces[l].Corner[m].Vertex];
				// a corner takes its normal in the sweep of the interface it welds to
				uint interfaceId, vertexId;
				if (::FindInterfaceWeld(interfaces, vert, threshold, interfaceId, vertexId) && interfaceId == k)
				{
					// find all candidate faces
					sceneQG.select(vert - NLMISC::CVector(threshold, threshold, threshold),
								   vert + NLMISC::CVector(threshold, threshold, threshold)
								  );
					TNodeFaceQG::CIterator faceIt = sceneQG.begin();
					while (faceIt != sceneQG.end())
					{
						uint32 sg = (*faceIt).SmoothGroup;
						// the face must have at least a smoothing group in common with this one
						if (((*faceIt).SmoothGroup & mbuild.Faces[l].SmoothGroup) != 0)
						{						
							// test each vertex to see if it can weld with the current corner
							for(uint n = 0; n < 3; ++n)
							{
								if (((*faceIt).P[n] - vert).norm() <= threshold)
								{
									candidateFaces.push_back(&(*faceIt));
									break;
								}
							}							
						}
						++faceIt;
					}
					if (!candidateFaces.empty()) 
					{
						::BuildNormalFromNodeFaces(candidateFaces, mbuild.Faces[l].Corner[m].Normal);
						 mbuild.Faces[l].Corner[m].Normal = toWorldMatInv.mulVector(mbuild.Faces[l].Corner[m].Normal);
						 ++ numWelds;
					}
				}
			}						
		}
		nldebug("%d vertices have been welded for interface %d", numWelds, k);
		
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** private func : Select vertices in a max mesh that match a CMeshInterface
  * It returns true if the operation was done properly
  */
static bool SelectVerticesInMeshFromInterfaces(const std::vector<CMeshInterface> &inters, float threshold, INode &node, TimeValue tvTime)
{	
	ObjectState os = node.EvalWorldState(tvTime);
    Object *obj = os.obj;
	// Check if there is an object
	if (!obj) return false;
	if (obj->CanConvertToType(Class_ID(TRIOBJ_CLASS_ID, 0))) 
	{ 
		// Get a triobject from the node
		TriObject *tri = (TriObject*)obj->ConvertToType(tvTime, Class_ID(TRIOBJ_CLASS_ID, 0));			
		if (!tri) return false;
		if (obj != tri) 
		{
			// not a mesh object, so do nothing
			tri->DeleteThis();			
			tri = NULL;
			return false;
		}
		
		Mesh &mesh = tri->GetMesh();
		// unselect all vertices
		mesh.VertSel().ClearAll();

		// build the local to wordl matrix
		Matrix3 localToWorld = node.GetObjectTM(tvTime);
		CMatrix nelMatLocalToWorld;
		CExportNel::convertMatrix(nelMatLocalToWorld, localToWorld);

		mesh.selLevel = DISP_SELVERTS ;
				
		// test each vertices against the junctions
		for(uint k = 0; k < (uint) mesh.getNumVerts(); ++k)
		{
			CVector pos;
			Point3  maxPos = mesh.getVert(k);
			CExportNel::convertVector(pos, maxPos);

			uint interfaceId, vertexId;
			if (::FindInterfaceWeld(inters, nelMatLocalToWorld * pos, threshold, interfaceId, vertexId))
			{
				mesh.VertSel().Set(k);
			}
		}
		mesh.SetDispFlag(DISP_SELVERTS);	
	}
	return true;				
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** private func to build a vector of meshs interface from a max file  
  * The max file is merged to this one 
  */
static bool BuildMeshInterfaces(const char *cMaxFileName, std::vector<CMeshInterface> &meshInterfaces, CExportNel &exportNel, TimeValue tvTime)
{
	// The merge of the interface file and the deletion of its nodes leave the scene as it was, the meshes the lightmap
	// worlds took stay right; unless something fails before the nodes are deleted
	CLightmapWorldCache::CRestoredSceneChange sceneChange;

	std::string maxFileName(cMaxFileName);
	// make a set of current scene nodes	
	std::vector<INode *> nodes;
	exportNel.getObjectNodes(nodes, tvTime);	
	std::set<INode *> firstNodes(nodes.begin(), nodes.end());

	if  (CFile::getExtension(maxFileName).empty())
	{
		maxFileName += ".max";
	}

	// Before merging, rename the materials if in non-echec export mode and backup there original names in a map
	map<string, string> renameMap;
	nlassert (exportNel.getInterface ());
	MtlBaseLib *lib = exportNel.getInterface ()->GetSceneMtls ();
	nlassert (lib);
	uint size = lib->Count ();
	uint i;
	for (i=0; i<size; i++)
	{
		// Rename the material
		string newName = "NelAutoMergeRenamedTmp" + toString(i);
		string originalName = MaxTStrToUtf8((*lib)[i]->GetName());
		renameMap.insert (map<string, string>::value_type (newName, originalName));
		(*lib)[i]->SetName (MaxTStrFromUtf8(newName));
	}

	/** Merge the interface project. don't know why, but a call to Interface::MergeFromFile freeze the application, so we
	 * use a function of the program's script instead, given the path as its value
	 */
	bool mergeSuccess = true;
	if (!CExportNel::scriptCall("fn nelExportMergeInterfaceFile f = (mergeMAXFile f #noRedraw #mergeDups)", maxFileName, NULL, scriptNothing))
	{
		nlwarning("Unable to merge %s", maxFileName.c_str());
		mprintf(_M("Failed to load mesh interfaces %s\n"), MaxTStrFromUtf8(maxFileName).data());
		mergeSuccess = false;
	}

	// Rename the new material name with a generics names
	nlassert (exportNel.getInterface ());
	lib = exportNel.getInterface ()->GetSceneMtls ();
	nlassert (lib);
	size = lib->Count ();

	// First, rename all the new materials in the scene
	for (i=0; i<size; i++)
	{
		// Find the name in the map ?
		string key = MaxTStrToUtf8((*lib)[i]->GetName());
		map<string, string>::iterator ite = renameMap.find (key);

		// Not found ? This is a merged material
		if (ite == renameMap.end ())
		{
			// Rename the material
			string newName = "NelAutoMergeRenamed" + toString (i);
			string originalName = MaxTStrToUtf8((*lib)[i]->GetName());
			renameMap.insert (map<string, string>::value_type (newName, originalName));
			(*lib)[i]->SetName (MaxTStrFromUtf8(newName));
		}
	}

	// Now, rename all the old materials in the scene with there original names
	for (i=0; i<size; i++)
	{
		// Find the name
		string key = MaxTStrToUtf8((*lib)[i]->GetName());
		map<string, string>::iterator ite = renameMap.find (key);
		if (ite != renameMap.end ())
		{
			// Rename the material with its original name
			(*lib)[i]->SetName (MaxTStrFromUtf8(ite->second));
		}
	}

	// Continue ?
	if (!mergeSuccess)
		return false;

	// make a set of current scene nodes + merged nodes
	nodes.clear();
	exportNel.getObjectNodes(nodes, tvTime);		
	std::set<INode *> allNodes(nodes.begin(), nodes.end());
	std::set<INode *> mergedNodes;


	// compute difference to get merged nodes
	std::set_difference(allNodes.begin(), allNodes.end(),
						firstNodes.begin(), firstNodes.end(),						
						std::inserter(mergedNodes, mergedNodes.begin())
					   );

	if (mergedNodes.empty())
	{
		nlwarning("Couldn't find interface : %s", maxFileName.c_str());
	}
	
	// build meshs interfaces set from merged nodes
	std::set<INode *>::iterator it;
	for(it = mergedNodes.begin(); it != mergedNodes.end(); ++it)
	{
		CMeshInterface meshInterface;
		if (meshInterface.buildFromMaxMesh(**it, tvTime))
		{
			if (!meshInterface.Verts.empty())
			{			
				nldebug("adding interface %u from %s", (uint)meshInterfaces.size(), exportNel.getNelObjectName(**it).c_str());
				// well we could avoid a vector copy
				meshInterfaces.push_back(meshInterface);
			}
		}
		else
		{
			nlwarning("unable to build interface from %s", exportNel.getNelObjectName(**it).c_str());
		}
	}
	

	// remove loaded nodes from scene
	for(it = mergedNodes.begin(); it != mergedNodes.end(); ++it)
	{
		exportNel.getInterface()->DeleteNode(*it, FALSE);
	}
	sceneChange.restored();

	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CExportNel::applyInterfaceToMeshBuild(INode &node, CMesh::CMeshBuild &mbuild, const NLMISC::CMatrix &toWorldMat, TimeValue time)
{
	nldebug("===============================================");
	nldebug("Applying interface on : %s", MCharStrToUtf8(node.GetName()).c_str());
	std::string interfaceFile = CExportNel::getScriptAppData(&node, NEL3D_APPDATA_INTERFACE_FILE, "");
	if (interfaceFile.empty()) return;

	// get the threshold
	float threshold = CExportNel::getScriptAppData(&node, NEL3D_APPDATA_INTERFACE_THRESHOLD, -1.f);

	if (threshold < 0.f)
	{
		nlwarning("Invalid threshold used for interface merging, in node %s", CExportNel::getNelObjectName(node).c_str() );
		return;
	}

	std::vector<CMeshInterface> meshInterface;
	if (! ::BuildMeshInterfaces(interfaceFile.c_str(), meshInterface, *this, time))
	{
		return;
	}

	mbuild.InterfaceVertexFlag.resize(mbuild.Vertices.size());

	// store interface info in mesh for MRM, & mark vertices that are on an interface
	::ApplyMeshInterfacesForMRM(meshInterface, mbuild, toWorldMat, threshold);

	// process the mesh build to correct normal
	bool useSceneNodeNormals = (CExportNel::getScriptAppData(&node, NEL3D_APPDATA_GET_INTERFACE_NORMAL_FROM_SCENE_OBJECTS, 0) != 0);
	if (!useSceneNodeNormals)
	{	
		::ApplyMeshInterfacesUsingInterfaceNormals(meshInterface, mbuild, toWorldMat, threshold);
	}
	else
	{
		// The faces of the scene are taken in the pose of the mesh that is exported. A mesh in its bind pose (its skin
		// disabled by the caller for a skinned export, or no skin on it) takes them in the bind pose, as the headless
		// exporters do: the skins of the scene are disabled once for the sweeps of all the interfaces, and the ones
		// disabled here are enabled again when this block ends, also on an exception; a skin that is disabled already is
		// left as it is. A mesh whose skin is enabled keeps its deformation in the export (a mesh of a scene or an instance
		// group, the view, a skin without a skeleton root): the faces of the scene are taken as they are, in the one pose
		// the scene has at the time of the export.
		INode *rootNode = CExportNel::getRootNode();
		CSkinsDisabled sceneSkins;
		Modifier *skin = getSkinModifier(node);
		if (!skin || !skin->IsEnabled())
			sceneSkins.disableTree(*rootNode);
		::ApplyMeshInterfacesUsingSceneNormals(*rootNode, meshInterface, mbuild, toWorldMat, threshold, time);
	}	
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

bool	CExportNel::useInterfaceMesh(INode &node)
{
	std::string interfaceFile = CExportNel::getScriptAppData(&node, NEL3D_APPDATA_INTERFACE_FILE, "");
	return !interfaceFile.empty();
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////

bool	CExportNel::selectInterfaceVertices(INode &node, TimeValue time)
{
	std::string interfaceFile = CExportNel::getScriptAppData(&node, NEL3D_APPDATA_INTERFACE_FILE, "");
	if (interfaceFile.empty()) 
	{
		nlwarning("SelectInterfaceVertices : This node has no mesh interface : %s", this->getNelObjectName(node).c_str() );
		return false;
	}

	// get the threshold
	float threshold = CExportNel::getScriptAppData(&node, NEL3D_APPDATA_INTERFACE_THRESHOLD, -1.f);

	if (threshold < 0.f)
	{
		nlwarning("Invalid threshold used for interface merging, in node %s", CExportNel::getNelObjectName(node).c_str() );
		return false;
	}

	std::vector<CMeshInterface> meshInterfaces;
	if (!::BuildMeshInterfaces(interfaceFile.c_str(), meshInterfaces, *this, time))
	{
		return false;
	}

	return ::SelectVerticesInMeshFromInterfaces(meshInterfaces, threshold, node, time );			
}

























