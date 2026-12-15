// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2019  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
#include "export_radial_normal.h"
#include "export_nel.h"
#include "nel/misc/common.h"

using namespace std;
using namespace NLMISC;

// ***************************************************************************

CRadialVertices::CRadialVertices ()
{
	_NodePtr = NULL;
	_MeshPtr = NULL;
}

// ***************************************************************************

// The nodes named name under node, depth first: a node, then the nodes below it, then its next sibling, the siblings in
// the order of the children of their parent. The name is compared without the case of its ASCII letters (lowerName is
// the name with those in lower case), as the headless exporters compare it; other letters are compared as they are
static void nodesOfName (INode *node, const std::string &lowerName, std::vector<INode *> &found)
{
	for (int i = 0; i < node->NumberOfChildren (); i++)
	{
		INode *child = node->GetChildNode (i);
		if (NLMISC::toLowerAscii (MaxTStrToUtf8 (child->GetName ())) == lowerName)
			found.push_back (child);
		nodesOfName (child, lowerName, found);
	}
}

// ***************************************************************************

void CRadialVertices::init (INode *node, Mesh *mesh, TimeValue time, Interface &ip, CExportNel &nelExport)
{
	// Reset the mask
	_SmoothingGroupMask = 0;

	// Set the pointer
	_NodePtr = node;
	_MeshPtr = mesh;

	// Get the node object matrix
	Matrix3 objectMatrix = _NodePtr->GetObjectTM (time);

	// Get a NeL matrix world to object space
	CMatrix nelMatrix;
	CExportNel::convertMatrix (nelMatrix, objectMatrix);
	nelMatrix.invert ();

	// For each appdata
	uint app;
	for (app=NEL3D_RADIAL_FIRST_SM; app<NEL3D_RADIAL_FIRST_SM+NEL3D_RADIAL_NORMAL_COUNT; app++)
	{
		// Get the appvalue
		string pivotName = CExportNel::getScriptAppData (_NodePtr, NEL3D_APPDATA_RADIAL_NORMAL_SM+app-NEL3D_RADIAL_FIRST_SM, "");

		// Active ?
		if (!pivotName.empty())
		{
			// Add the mask
			_SmoothingGroupMask |= (1<<app);

			// The nodes of that name. Which one a lookup by name gives when several have it is in nothing the file stores, so
			// the nearest of them to this node is taken, by the translations of their transforms at the time of the export
			// (time 0, CExportNel::getExportTime; the view takes the time slider's), and a warning says so. On a tie the
			// first of them depth first in the hierarchy is taken (nodesOfName). The headless exporters take the nearest as
			// well, by the transforms the controllers of the file give at time 0, but on a tie the first in the order the
			// file stores its nodes, which is not the depth first order in general
			std::vector<INode *> found;
			nodesOfName (ip.GetRootNode (), NLMISC::toLowerAscii (pivotName), found);
			CVector &nelPivot = _Pivot[app-NEL3D_RADIAL_FIRST_SM];
			if (!found.empty ())
			{
				INode *pivotNode = found[0];
				if (found.size () > 1)
				{
					Point3 nodePos = _NodePtr->GetNodeTM (time).GetTrans ();
					double bestSquared = 0.0;
					uint tied = 0;
					for (uint i = 0; i < found.size (); i++)
					{
						Point3 d = found[i]->GetNodeTM (time).GetTrans () - nodePos;
						double squared = (double)d.x * d.x + (double)d.y * d.y + (double)d.z * d.z;
						if (i == 0 || squared < bestSquared)
						{
							bestSquared = squared;
							pivotNode = found[i];
							tied = 0;
						}
						else if (squared == bestSquared)
						{
							tied++;
						}
					}
					std::string msg = NLMISC::toString ("Node '%s': its radial normals of smoothing group %u name the pivot '%s', and %u nodes of the scene have that name: "
						"the nearest of them is taken, at a distance of %.3f units from the node%s. Give each of those nodes a name of its own",
						MaxTStrToUtf8 (_NodePtr->GetName ()).c_str (), app + 1, pivotName.c_str (), (uint)found.size (), sqrt (bestSquared),
						tied ? " (several are at that distance: the first of them in the hierarchy of the scene, depth first, is taken)" : "");
					nelExport.outputWarningMessage (msg);
				}

				// Get the world Pivot point
				Point3 pivot = pivotNode->GetNodeTM (time).GetTrans ();

				// Nel vector
				nelPivot.set (pivot.x, pivot.y, pivot.z);

				// Object space pivot
				nelPivot = nelMatrix * nelPivot;
			}
			else
			{
				// No node of that name: the normals of the group are turned away from the origin of the object, as the
				// exports made before this pivot was set showed, and as the headless exporters do
				nelPivot.set (0.f, 0.f, 0.f);

				// Output error message
				char msg[512];
				smprintf (msg, 512, "Can't find pivot node named '%s' of length %u: the normals of its smoothing group are turned away from the origin of the object", pivotName.c_str(), (uint)pivotName.length());
				nelExport.outputErrorMessage (msg);
			}
		}
	}
}

// ***************************************************************************

bool CRadialVertices::isUsingRadialNormals (uint face)
{
	if (_MeshPtr)
	{
		// Get the smoothing group for this face
		uint32 sm = (uint32)_MeshPtr->faces[face].smGroup;

		// Does it use a radial normal smoothing group ?
		return (sm & _SmoothingGroupMask) != 0;
	}
	else
	{
		nlwarning ("CRadialVertices not initialized");
		return false;
	}
}

// ***************************************************************************

Point3 CRadialVertices::getLocalNormal (uint vertex, uint face)
{
	if (_MeshPtr)
	{
		// Result
		Point3 result (0, 0, 0);

		// For each smoothing group
		uint app;
		for (app=NEL3D_RADIAL_FIRST_SM; app<NEL3D_RADIAL_FIRST_SM+NEL3D_RADIAL_NORMAL_COUNT; app++)
		{
			// This smoothing group use radial normal ?
			if (_SmoothingGroupMask & (1<<app))
			{
				// Does this face belong to this smoothing group ?
				if ((uint32)_MeshPtr->faces[face].smGroup & (1<<app))
				{
					// Get the object vertex
					CVector vertex (_MeshPtr->verts[vertex].x, _MeshPtr->verts[vertex].y, _MeshPtr->verts[vertex].z);

					// Compute a normal
					vertex -= _Pivot[app-NEL3D_RADIAL_FIRST_SM];
					vertex.normalize ();

					// Add the vector
					result += Point3 (vertex.x, vertex.y, vertex.z);
				}
			}
		}

		// Return a normalize the result
		if (Length (result) > 0)
			return Normalize (result);
		else
			nlwarning ("No radial normal found for this vertex");
	}
	else
	{
		nlwarning ("CRadialVertices not initialized");
	}
	return Point3 (0,0,0);
}

// ***************************************************************************
