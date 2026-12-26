// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2021  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include <nel/misc/file.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h> 
#include <nel/3d/mesh_mrm_skinned.h> 
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/scene.h> 
#include <nel/3d/register_3d.h>
#include <nel/misc/app_context.h>
#include <nel/misc/o_xml.h>
#include <nel/misc/i_xml.h>

#include <fstream>
#include <iostream>

using namespace NLMISC;
using namespace NL3D;
using namespace std;

struct CVertex
{
	CVector vertex;
	CVector normal;
	CUV uv;
};

bool operator == (const CVertex &v1, const CVertex &v2)
{
	return (v1.vertex == v2.vertex) && (v1.normal == v2.normal) && (v1.uv == v2.uv);
}

bool operator < (const CVertex &v1, const CVertex &v2)
{
	/*
	if (v1.vertex == v2.vertex)
	{
		if (v1.normal == v2.normal)
		{
			return (v1.uv < v2.uv);
		}
		return (v1.normal < v1.normal);
	}
	*/
	return (v1.vertex < v2.vertex);
}

const CIndexBuffer *getRdrPassPrimitiveBlock(const CMeshGeom *mesh, uint lodId, uint renderPass)
{
	return &(mesh->getRdrPassPrimitiveBlock(lodId, renderPass));
}

const CIndexBuffer *getRdrPassPrimitiveBlock(const CMeshMRMGeom *mesh, uint lodId, uint renderPass)
{
	return &(mesh->getRdrPassPrimitiveBlock(lodId, renderPass));
}

// ***************************************************************************

const CIndexBuffer *getRdrPassPrimitiveBlock(const CMeshMRMSkinnedGeom *mesh, uint lodId, uint renderPass)
{
	static CIndexBuffer block;
	mesh->getRdrPassPrimitiveBlock(lodId, renderPass, block);
	return &block;
}

// ***************************************************************************

// Says what the OBJ file of a mesh without normals or without texture coordinates has in their place
void sayMissing(const std::string &filename, const CVertexBuffer &vertexBuffer)
{
	if (!(vertexBuffer.getVertexFormat() & CVertexBuffer::NormalFlag))
		cout << "Note : " << filename << ".obj: the mesh has no normals, written as 0 0 0" << endl;
	if (!(vertexBuffer.getVertexFormat() & CVertexBuffer::TexCoord0Flag))
		cout << "Note : " << filename << ".obj: the mesh has no texture coordinates, written as 0 0" << endl;
}

// ***************************************************************************

// An MRM mesh built from a mesh without faces has no level to write: says so, and that no object is written for it
bool sayNoLevels(const std::string &filename)
{
	cout << "Error : " << filename << ".obj: the MRM mesh has no levels (it was built from a mesh without faces), so no object is written for it: export the shape from a mesh that has faces" << endl;
	return false;
}

// ***************************************************************************

// A mesh built without faces has no matrix block to read: says so, and that no object is written for it
bool sayNoFaces(const std::string &filename)
{
	cout << "Error : " << filename << ".obj: the mesh has no faces, so no object is written for it" << endl;
	return false;
}

// ***************************************************************************

bool ProcessMeshMRMSkinned(const std::string &filename, IShape *shapeMesh);
bool ProcessMeshMRM(const std::string &filename, IShape *shapeMesh);
bool ProcessMesh(const std::string &filename, IShape *shapeMesh);
bool ProcessMeshMultiLod(const std::string &filename, IShape *shapeMesh);
bool ProcessMeshMRMGeom(const std::string &filename, CMeshMRMGeom *meshIn);
bool ProcessMeshGeom(const std::string &filename, const CMeshGeom *meshIn);

int main(int argc, char* argv[])
{
	if (argc < 2)
	{
		cout << "Syntax : shape2obj <NeL .shape file>" << endl;
		cout << "Writes <file>.obj; of a multi-LOD shape its first level, and each further level as <file>.lod<N>.obj" << endl;

		return 1;
	}

	if (!NLMISC::INelContext::isContextInitialised()) new NLMISC::CApplicationContext();

	registerSerial3d();
	CScene::registerBasics();

	IShape *shapeMesh = nullptr;

	CIFile ifile;

	// Sream a shape
	CShapeStream streamShape;

	string filename = argv[1];

	if (!ifile.open(filename)) return 1;

	try
	{
		// Stream it
		streamShape.serial(ifile);

		// Add the shape
		shapeMesh = streamShape.getShapePointer();
	}
	catch (const Exception& e)
	{
		cout << "Error : " << e.what() << endl;

		return 1;
	}

	if (ProcessMeshMRMSkinned(filename, shapeMesh)) return 0;
	if (ProcessMeshMRM(filename, shapeMesh)) return 0;
	if (ProcessMesh(filename, shapeMesh)) return 0;
	if (ProcessMeshMultiLod(filename, shapeMesh)) return 0;

	return 1;
}

// A multi-LOD shape: each level is written as a mesh of its own, the first (the most detailed) as <file>.obj and
// the level N after it as <file>.lod<N>.obj. False when the shape is of another class, or a level is of a kind
// that is not written.
bool ProcessMeshMultiLod(const std::string &filename, IShape *shapeMesh)
{
	CMeshMultiLod *mesh = dynamic_cast<CMeshMultiLod*>(shapeMesh);

	if (!mesh) return false;

	bool ok = mesh->getNumSlotMesh() > 0;
	for (uint slot = 0; slot < mesh->getNumSlotMesh(); ++slot)
	{
		bool coarse = false;
		IMeshGeom *geom = mesh->getSlotMesh(slot, coarse);
		const std::string name = slot == 0 ? filename : filename + ".lod" + toString(slot);
		if (!geom)
		{
			cout << "Error : level " << slot << " of the multi-LOD shape has no mesh" << endl;
			ok = false;
		}
		else if (CMeshMRMGeom *mrm = dynamic_cast<CMeshMRMGeom *>(geom))
			ok = ProcessMeshMRMGeom(name, mrm) && ok;
		else if (CMeshGeom *plain = dynamic_cast<CMeshGeom*>(geom))
			ok = ProcessMeshGeom(name, plain) && ok;
		else
		{
			cout << "Error : level " << slot << " of the multi-LOD shape is of a kind that is not written" << endl;
			ok = false;
		}
	}
	return ok;
}

bool ProcessMeshMRMSkinned(const std::string &filename, IShape *shapeMesh)
{
	CMeshMRMSkinned *mesh = dynamic_cast<CMeshMRMSkinned*>(shapeMesh);

	if (!mesh) return false;

	COFile ofile;

	CMeshMRMSkinnedGeom* meshIn = (CMeshMRMSkinnedGeom*)&mesh->getMeshGeom();

	if (meshIn->getNbLod() == 0) return sayNoLevels(filename);

	std::vector<CMesh::CSkinWeight>	skinWeights;
	meshIn->getSkinWeights(skinWeights);
	CVertexBuffer vertexBuffer;
	meshIn->getVertexBuffer(vertexBuffer);
	sayMissing(filename, vertexBuffer);

	CVertexBufferRead vba;
	vertexBuffer.lock (vba);
	uint	i, j;

	// **** Select the Lod.
	uint	numLods= meshIn->getNbLod();

	// get the max tris displayed
	float	numMeshFacesMin= (float)meshIn->getLevelDetail().MinFaceUsed;
	float	numMeshFacesMax= (float)meshIn->getLevelDetail().MaxFaceUsed;
	// find the lod
	sint lodId = numLods-1;

	// **** First, for the best lod indicate what vertex is used or not. Also index geomorphs to know what real vertex is used
	vector<sint>		vertexUsed;
	// -1 means "not used"
	vertexUsed.resize(skinWeights.size(), -1);
	// Parse all triangles.
	for(i=0;i<meshIn->getNbRdrPass(lodId); ++i)
	{
		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, lodId, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
	}
	// Special for Geomorphs: must take The End target vertex.
	const std::vector<CMRMWedgeGeom>	&geomorphs= meshIn->getGeomorphs(lodId);
	for(i=0;i<geomorphs.size(); ++i)
	{
		uint	trueIdx= geomorphs[i].End;
		// map to the Geomorph Target.
		vertexUsed[i]= trueIdx;
		// mark also the real vertex used as used.
		vertexUsed[trueIdx]= trueIdx;
	}


	// **** For all vertices used (not geomorphs), compute vertex Skins.
	vector<CVertex>		shadowVertices;
	vector<sint>		vertexToVSkin;
	vertexToVSkin.resize(vertexUsed.size());
	shadowVertices.reserve(vertexUsed.size());
	// use a map to remove duplicates (because of UV/normal discontinuities before!!)
	map<CVertex, uint>	shadowVertexMap;
	uint						numMerged= 0;
	// Skip Geomorphs.
	for(i=geomorphs.size();i<vertexUsed.size(); ++i)
	{
		// If this vertex is used.
		if(vertexUsed[i]!=-1)
		{
			// Build the vertex
			CVertex shadowVert;
			CUV uv;
			shadowVert.vertex = *(CVector*)vba.getVertexCoordPointer(i);
			// (a mesh without normals, as a coarse mesh is, or without texture coordinates has zeros there)
			shadowVert.normal = (vertexBuffer.getVertexFormat() & CVertexBuffer::NormalFlag) ? *(CVector*)vba.getNormalCoordPointer(i) : CVector::Null;
			shadowVert.uv = (vertexBuffer.getVertexFormat() & CVertexBuffer::TexCoord0Flag) ? *(CUV*)vba.getTexCoordPointer(i) : CUV(0.f, 0.f);
/*
			// Select the best Matrix.
			CMesh::CSkinWeight		sw= skinWeights[i];
			float	maxW= 0;
			uint	matId= 0;
			for(j=0;j<NL3D_MESH_SKINNING_MAX_MATRIX;j++)
			{
				// if no more matrix influenced, stop
				if(sw.Weights[j]==0)
					break;
				if(sw.Weights[j]>maxW)
				{
					matId= sw.MatrixId[j];
					maxW= sw.Weights[j];
				}
			}
//			shadowVert.MatrixId= matId;
*/
			// If dont find the shadowVertex in the map.
			map<CVertex, uint>::iterator		it= shadowVertexMap.find(shadowVert);
			if(it==shadowVertexMap.end())
			{
				// Append
				uint	index= shadowVertices.size();
				vertexToVSkin[i]= index;
				shadowVertices.push_back(shadowVert);
				shadowVertexMap.insert(make_pair(shadowVert, index));
			}
			else
			{
				// Ok, map.
				vertexToVSkin[i]= it->second;
				numMerged++;
			}

		}
	}

	ofstream ofs(string(filename + ".obj").c_str());

	for(size_t y = 0; y < shadowVertices.size(); ++y)
	{
		CVector v = shadowVertices[y].vertex;
		CVector vn = shadowVertices[y].normal;
		CUV vt = shadowVertices[y].uv;

		ofs << "v " << v.x << " " << v.y << " " << v.z << endl;
		ofs << "vn " << vn.x << " " << vn.y << " " << vn.z << endl;
		ofs << "vt " << vt.U << " " << (1.0f - vt.V) << endl;
	}

	// **** Get All Faces 
	// Final List Of Triangles that match the bone.
	vector<uint32>			shadowTriangles;
	shadowTriangles.reserve(1000);
	// Parse all input tri of the mesh.
	for(i=0; i<meshIn->getNbRdrPass(lodId); ++i)
	{
		ofs << "g pass" << i << endl;

		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, lodId, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();

			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}

		for(size_t pass = 0; pass<shadowTriangles.size(); pass += 3)
		{
			ofs << "f " << shadowTriangles[pass]+1 << "/" << shadowTriangles[pass]+1 << "/" << shadowTriangles[pass]+1 << " ";
			ofs << shadowTriangles[pass+1]+1 << "/" << shadowTriangles[pass+1]+1 << "/" << shadowTriangles[pass+1]+1 << " ";
			ofs << shadowTriangles[pass+2]+1 << "/" << shadowTriangles[pass+2]+1 << "/" << shadowTriangles[pass+2]+1 << endl;
		}

		shadowTriangles.clear();
	}

	ofs.close();

	return true;
}

bool ProcessMeshMRM(const std::string &filename, IShape *shapeMesh)
{
	CMeshMRM *mesh = dynamic_cast<CMeshMRM*>(shapeMesh);

	if (!mesh) return false;

	return ProcessMeshMRMGeom(filename, (CMeshMRMGeom*)&mesh->getMeshGeom());
}

bool ProcessMeshMRMGeom(const std::string &filename, CMeshMRMGeom *meshIn)
{
	COFile ofile;

	if (meshIn->getNbLod() == 0) return sayNoLevels(filename);

	std::vector<CMesh::CSkinWeight>	skinWeights = meshIn->getSkinWeights();
	CVertexBuffer vertexBuffer = meshIn->getVertexBuffer();
	sayMissing(filename, vertexBuffer);

	CVertexBufferRead vba;
	vertexBuffer.lock (vba);
	uint	i, j;

	// **** Select the Lod.
	uint	numLods= meshIn->getNbLod();

	// get the max tris displayed
	float	numMeshFacesMin= (float)meshIn->getLevelDetail().MinFaceUsed;
	float	numMeshFacesMax= (float)meshIn->getLevelDetail().MaxFaceUsed;
	// find the lod
	sint lodId = numLods-1;

	// **** First, for the best lod indicate what vertex is used or not. Also index geomorphs to know what real vertex is used
	vector<sint>		vertexUsed;
	// -1 means "not used" (one per vertex of the buffer: a mesh without skinning, as a level of a multi-LOD
	// shape is, has no skin weights to count them by)
	vertexUsed.resize(vertexBuffer.getNumVertices(), -1);
	// Parse all triangles.
	for(i=0;i<meshIn->getNbRdrPass(lodId); ++i)
	{
		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, lodId, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
	}
	// Special for Geomorphs: must take The End target vertex.
	const std::vector<CMRMWedgeGeom>	&geomorphs= meshIn->getGeomorphs(lodId);
	for(i=0;i<geomorphs.size(); ++i)
	{
		uint	trueIdx= geomorphs[i].End;
		// map to the Geomorph Target.
		vertexUsed[i]= trueIdx;
		// mark also the real vertex used as used.
		vertexUsed[trueIdx]= trueIdx;
	}


	// **** For all vertices used (not geomorphs), compute vertex Skins.
	vector<CVertex>		shadowVertices;
	vector<sint>		vertexToVSkin;
	vertexToVSkin.resize(vertexUsed.size());
	shadowVertices.reserve(vertexUsed.size());
	// use a map to remove duplicates (because of UV/normal discontinuities before!!)
	map<CVertex, uint>	shadowVertexMap;
	uint						numMerged= 0;
	// Skip Geomorphs.
	for(i=geomorphs.size();i<vertexUsed.size(); ++i)
	{
		// If this vertex is used.
		if(vertexUsed[i]!=-1)
		{
			// Build the vertex
			CVertex shadowVert;
			CUV uv;
			shadowVert.vertex = *(CVector*)vba.getVertexCoordPointer(i);
			// (a mesh without normals, as a coarse mesh is, or without texture coordinates has zeros there)
			shadowVert.normal = (vertexBuffer.getVertexFormat() & CVertexBuffer::NormalFlag) ? *(CVector*)vba.getNormalCoordPointer(i) : CVector::Null;
			shadowVert.uv = (vertexBuffer.getVertexFormat() & CVertexBuffer::TexCoord0Flag) ? *(CUV*)vba.getTexCoordPointer(i) : CUV(0.f, 0.f);
/*
			// Select the best Matrix.
			CMesh::CSkinWeight		sw= skinWeights[i];
			float	maxW= 0;
			uint	matId= 0;
			for(j=0;j<NL3D_MESH_SKINNING_MAX_MATRIX;j++)
			{
				// if no more matrix influenced, stop
				if(sw.Weights[j]==0)
					break;
				if(sw.Weights[j]>maxW)
				{
					matId= sw.MatrixId[j];
					maxW= sw.Weights[j];
				}
			}
//			shadowVert.MatrixId= matId;
*/
			// If dont find the shadowVertex in the map.
			map<CVertex, uint>::iterator		it= shadowVertexMap.find(shadowVert);
			if(it==shadowVertexMap.end())
			{
				// Append
				uint	index= shadowVertices.size();
				vertexToVSkin[i]= index;
				shadowVertices.push_back(shadowVert);
				shadowVertexMap.insert(make_pair(shadowVert, index));
			}
			else
			{
				// Ok, map.
				vertexToVSkin[i]= it->second;
				numMerged++;
			}

		}
	}

	ofstream ofs(string(filename + ".obj").c_str());

	for(size_t y = 0; y < shadowVertices.size(); ++y)
	{
		CVector v = shadowVertices[y].vertex;
		CVector vn = shadowVertices[y].normal;
		CUV vt = shadowVertices[y].uv;

		ofs << "v " << v.x << " " << v.y << " " << v.z << endl;
		ofs << "vn " << vn.x << " " << vn.y << " " << vn.z << endl;
		ofs << "vt " << vt.U << " " << (1.0f - vt.V) << endl;
	}

	// **** Get All Faces 
	// Final List Of Triangles that match the bone.
	vector<uint32>			shadowTriangles;
	shadowTriangles.reserve(1000);
	// Parse all input tri of the mesh.
	for(i=0; i<meshIn->getNbRdrPass(lodId); ++i)
	{
		ofs << "g pass" << i << endl;

		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, lodId, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();

			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}

		for(size_t pass = 0; pass<shadowTriangles.size(); pass += 3)
		{
			ofs << "f " << shadowTriangles[pass]+1 << "/" << shadowTriangles[pass]+1 << "/" << shadowTriangles[pass]+1 << " ";
			ofs << shadowTriangles[pass+1]+1 << "/" << shadowTriangles[pass+1]+1 << "/" << shadowTriangles[pass+1]+1 << " ";
			ofs << shadowTriangles[pass+2]+1 << "/" << shadowTriangles[pass+2]+1 << "/" << shadowTriangles[pass+2]+1 << endl;
		}

		shadowTriangles.clear();
	}

	ofs.close();

	return true;
}


bool ProcessMesh(const std::string &filename, IShape *shapeMesh)
{
	CMesh *mesh = dynamic_cast<CMesh*>(shapeMesh);

	if (!mesh) return false;

	return ProcessMeshGeom(filename, &mesh->getMeshGeom());
}

bool ProcessMeshGeom(const std::string &filename, const CMeshGeom *meshIn)
{
	COFile ofile;

	if (meshIn->getNbMatrixBlock() == 0) return sayNoFaces(filename);

	CVertexBuffer vertexBuffer = meshIn->getVertexBuffer();
	sayMissing(filename, vertexBuffer);

	CVertexBufferRead vba;
	vertexBuffer.lock (vba);
	uint	i, j;

	// **** First, for the best lod indicate what vertex is used or not. Also index geomorphs to know what real vertex is used
	vector<sint>		vertexUsed;
	// -1 means "not used"
	vertexUsed.resize(vertexBuffer.capacity(), -1);
	// Parse all triangles.
	for(i=0;i<meshIn->getNbRdrPass(0); ++i)
	{
		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, 0, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0;j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Flag the vertex with its own index => used.
				vertexUsed[idx]= idx;
				triPtr++;
			}
		}
	}


	// **** For all vertices used (not geomorphs), compute vertex Skins.
	vector<CVertex>		shadowVertices;
	vector<sint>		vertexToVSkin;
	vertexToVSkin.resize(vertexUsed.size());
	shadowVertices.reserve(vertexUsed.size());
	
	for(i=0;i<vertexUsed.size(); ++i)
	{
		// If this vertex is used.
		if(vertexUsed[i]!=-1)
		{
			// Build the vertex
			CVertex shadowVert;
			CUV uv;
			shadowVert.vertex = *(CVector*)vba.getVertexCoordPointer(i);
			// (a mesh without normals, as a coarse mesh is, or without texture coordinates has zeros there)
			shadowVert.normal = (vertexBuffer.getVertexFormat() & CVertexBuffer::NormalFlag) ? *(CVector*)vba.getNormalCoordPointer(i) : CVector::Null;
			shadowVert.uv = (vertexBuffer.getVertexFormat() & CVertexBuffer::TexCoord0Flag) ? *(CUV*)vba.getTexCoordPointer(i) : CUV(0.f, 0.f);

			// Append
			uint	index= shadowVertices.size();
			vertexToVSkin[i]= index;
			shadowVertices.push_back(shadowVert);
		}
	}

	ofstream ofs(string(filename + ".obj").c_str());

	map<CVector, sint> weldedVerticesToId;
	vector<CVector> weldedVertices;
	vector<sint> shadowToWelded;
	weldedVertices.reserve(shadowVertices.size());
	shadowToWelded.resize(shadowVertices.size());

	for (i = 0; i < shadowVertices.size(); ++i)
	{
		CVector v = shadowVertices[i].vertex;
		map<CVector, sint>::iterator it = weldedVerticesToId.find(v);
		if (it == weldedVerticesToId.end())
		{
			weldedVerticesToId[v] = weldedVertices.size();
			shadowToWelded[i] = weldedVertices.size();
			weldedVertices.push_back(v);
		}
		else
		{
			shadowToWelded[i] = it->second;
		}
	}

	for(size_t y = 0; y < weldedVertices.size(); ++y)
	{
		CVector v = weldedVertices[y];
		ofs << "v " << v.x << " " << v.y << " " << v.z << endl;
	}

	for(size_t y = 0; y < shadowVertices.size(); ++y)
	{
		CVector vn = shadowVertices[y].normal;
		CUV vt = shadowVertices[y].uv;
		ofs << "vn " << vn.x << " " << vn.y << " " << vn.z << endl;
		ofs << "vt " << vt.U << " " << (1.0f - vt.V) << endl;
	}

	// **** Get All Faces 
	// Final List Of Triangles that match the bone.
	vector<uint32>			shadowTriangles;
	shadowTriangles.reserve(1000);
	// Parse all input tri of the mesh.
	for(i=0; i<meshIn->getNbRdrPass(0); ++i)
	{
		ofs << "g " << filename << endl;

		const CIndexBuffer *pb = getRdrPassPrimitiveBlock(meshIn, 0, i);
		CIndexBufferRead iba;
		pb->lock (iba);
		if (iba.getFormat() == CIndexBuffer::Indices32)
		{
			const uint32	*triPtr= (const uint32 *) iba.getPtr();

			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}
		else
		{
			const uint16	*triPtr= (const uint16 *) iba.getPtr();
			for(j=0; j<pb->getNumIndexes(); ++j)
			{
				uint	idx= *triPtr;
				// Get the real Vertex (ie not the geomporhed one).
				idx= vertexUsed[idx];
				// Get the ShadowVertex associated
				idx= vertexToVSkin[idx];

				shadowTriangles.push_back(idx);
				triPtr++;
			}
		}

		for(size_t pass = 0; pass<shadowTriangles.size(); pass += 3)
		{
			ofs << "f " << shadowToWelded[shadowTriangles[pass]]+1 << "/" << shadowTriangles[pass]+1 << "/" << shadowTriangles[pass]+1 << " ";
			ofs << shadowToWelded[shadowTriangles[pass+1]]+1 << "/" << shadowTriangles[pass+1]+1 << "/" << shadowTriangles[pass+1]+1 << " ";
			ofs << shadowToWelded[shadowTriangles[pass+2]]+1 << "/" << shadowTriangles[pass+2]+1 << "/" << shadowTriangles[pass+2]+1 << endl;
		}

		shadowTriangles.clear();
	}

	ofs.close();

	return true;
}
