// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "std3d.h"

#include "nel/3d/lightmap_scene.h"
#include "nel/3d/mesh_multi_lod.h"

#include "nel/misc/common.h"
#include "nel/misc/file.h"
#include "nel/misc/mem_stream.h"

#include <algorithm>
#include <map>

using namespace NLMISC;

namespace NL3D
{

// ***************************************************************************
// CLightmapLight
// ***************************************************************************

CLightmapLight::CLightmapLight()
{
	LightGroup = 0;
	Type = LightPoint;
	Position.set(0.f, 0.f, 0.f);
	Direction.set(1.f, 0.f, 0.f);
	rRadiusMin = 1.f;
	rRadiusMax = 2.f;
	rHotspot = 0.f;
	rFallof = 0.f;
	Ambient.set(0, 0, 0, 0);
	Diffuse.set(0, 0, 0, 0);
	Specular.set(0, 0, 0, 0);
	bCastShadow = false;
	bAmbientOnly = false;
	rMult = 1.f;
	mProj.identity();
	rSoftShadowRadius = 1.4f;
	rSoftShadowConeLength = 15.f;
}

// ***************************************************************************
void CLightmapLight::serial(NLMISC::IStream &f)
{
	(void)f.serialVersion(0);

	f.serial(Name);
	f.serial(AnimatedLight);
	f.serial(LightGroup);
	f.serialEnum(Type);
	f.serial(Position);
	f.serial(Direction);
	f.serial(rRadiusMin);
	f.serial(rRadiusMax);
	f.serial(rHotspot);
	f.serial(rFallof);
	f.serial(Ambient);
	f.serial(Diffuse);
	f.serial(Specular);
	f.serial(bCastShadow);
	f.serial(bAmbientOnly);
	f.serial(rMult);

	// Projector bitmap: raw RGBA pixels (mipmaps rebuilt on read)
	{
		uint32 w, h;
		if (f.isReading())
		{
			f.serial(w);
			f.serial(h);
			if (w && h)
			{
				// a damaged file must not overflow the size of the pixels nor ask for gigabytes
				if (w > MaxProjectorSize || h > MaxProjectorSize)
					throw NLMISC::EStream(f, NLMISC::toString("lightmap scene: the projector of the light '%s' is %u x %u pixels, more than %u on a side (a damaged file?)", Name.c_str(), w, h, MaxProjectorSize));
				ProjBitmap.resize(w, h, CBitmap::RGBA);
				f.serialBuffer(&ProjBitmap.getPixels()[0], w * h * 4);
				ProjBitmap.buildMipMaps();
			}
			else
			{
				ProjBitmap.reset();
			}
		}
		else
		{
			// Only an RGBA projector is ever stored (empty when no projector)
			bool haveProj = (ProjBitmap.getWidth() != 0 && ProjBitmap.getHeight() != 0
				&& ProjBitmap.PixelFormat == CBitmap::RGBA);
			w = haveProj ? ProjBitmap.getWidth() : 0;
			h = haveProj ? ProjBitmap.getHeight() : 0;
			f.serial(w);
			f.serial(h);
			if (w && h)
				f.serialBuffer(&ProjBitmap.getPixels()[0], w * h * 4);
		}
	}
	f.serial(mProj);

	f.serialCont(setExclusion);

	f.serial(rSoftShadowRadius);
	f.serial(rSoftShadowConeLength);
}

// ***************************************************************************
// CLightmapSceneMesh
// ***************************************************************************

void CLightmapSceneMesh::serial(NLMISC::IStream &f)
{
	(void)f.serialVersion(0);

	f.serial(NodeName);
	f.serial(MeshBuild);
	f.serial(BaseBuild);
}

// ***************************************************************************
// CLightmapReceiverGeom
// ***************************************************************************

CLightmapReceiverGeom::CLightmapReceiverGeom()
{
	DistMax = 1000.f;
	BlendLength = 0.f;
	SlotFlags = 0;
	GeomMrm = false;
	MrmNLods = 11;
	MrmDivisor = 20;
	MrmSkinReduction = 1; // CMRMParameters::SkinReductionMax
	MrmDistanceFinest = 5.f;
	MrmDistanceMiddle = 30.f;
	MrmDistanceCoarsest = 200.f;
	LumelSizeMul = 1.f;
	LmcEnabled = false;
	for (uint i = 0; i < 3; ++i)
	{
		LmcAmbient[i] = NLMISC::CRGBA::Black;
		LmcDiffuse[i] = NLMISC::CRGBA::White;
	}
	FirstMaterial = 0;
	NumMaterials = 0;
	CastShadows = false;
	RcvShadows = false;
}

// ***************************************************************************
void CLightmapReceiverGeom::serial(NLMISC::IStream &f)
{
	// Version 1: NumMaterials
	sint ver = f.serialVersion(1);

	f.serial(NodeName);
	f.serial(MeshBuild);

	f.serial(DistMax);
	f.serial(BlendLength);
	f.serial(SlotFlags);
	f.serial(GeomMrm);
	f.serial(MrmNLods);
	f.serial(MrmDivisor);
	f.serial(MrmSkinReduction);
	f.serial(MrmDistanceFinest);
	f.serial(MrmDistanceMiddle);
	f.serial(MrmDistanceCoarsest);

	f.serial(LumelSizeMul);
	f.serial(LmcEnabled);
	for (uint i = 0; i < 3; ++i)
	{
		f.serial(LmcAmbient[i]);
		f.serial(LmcDiffuse[i]);
	}

	f.serial(FirstMaterial);
	if (ver >= 1)
		f.serial(NumMaterials);
	else
		NumMaterials = 0;

	f.serialCont(ExcludeOccluders);
}

// ***************************************************************************
// CLightmapReceiver
// ***************************************************************************

CLightmapReceiver::CLightmapReceiver()
{
	MultiLod = false;
	StaticLod = true;
	WantMrm = false;
	MrmNLods = 11;
	MrmDivisor = 20;
	MrmSkinReduction = 1; // CMRMParameters::SkinReductionMax
	MrmDistanceFinest = 5.f;
	MrmDistanceMiddle = 30.f;
	MrmDistanceCoarsest = 200.f;
	AnimatedMaterials = false;
	AutoAnim = false;
	DistMax = 1000.f;
	CoarseOutput = false;
}

// ***************************************************************************
void CLightmapReceiver::serial(NLMISC::IStream &f)
{
	/*
	Version 1:
	    - the shadow flags of each geometry (CLightmapReceiverGeom::CastShadows and RcvShadows), after
	      the other fields
	Version 0:
	    - base version
	*/
	sint ver = f.serialVersion(1);

	f.serial(NodeName);
	f.serial(BaseBuild);
	f.serialCont(Geoms);

	f.serial(MultiLod);
	f.serial(StaticLod);
	f.serial(WantMrm);
	f.serial(MrmNLods);
	f.serial(MrmDivisor);
	f.serial(MrmSkinReduction);
	f.serial(MrmDistanceFinest);
	f.serial(MrmDistanceMiddle);
	f.serial(MrmDistanceCoarsest);

	f.serialCont(MaterialNames);
	f.serial(AnimatedMaterials);
	f.serial(AutoAnim);
	f.serial(DistMax);

	f.serial(CoarseOutput);

	if (ver >= 1)
	{
		for (size_t i = 0; i < Geoms.size(); ++i)
		{
			f.serial(Geoms[i].CastShadows);
			f.serial(Geoms[i].RcvShadows);
		}
	}
	else if (f.isReading())
	{
		for (size_t i = 0; i < Geoms.size(); ++i)
		{
			Geoms[i].CastShadows = BaseBuild.bCastShadows;
			Geoms[i].RcvShadows = BaseBuild.bRcvShadows;
		}
	}
}

// ***************************************************************************
// CLightmapScene
// ***************************************************************************

// The state of a mesh's materials CMaterial::serial does not store, which the lightmap
// computation reads. Block version 0: the stained glass window flag of each material.
static void serialMaterialState(NLMISC::IStream &f, CMeshBase::CMeshBaseBuild &baseBuild)
{
	uint32 count = (uint32)baseBuild.Materials.size();
	f.serial(count);
	if (f.isReading() && count != baseBuild.Materials.size())
		throw NLMISC::EStream(f, NLMISC::toString("lightmap scene: state of %u materials for a mesh of %u", count, (uint32)baseBuild.Materials.size()));
	for (uint32 i = 0; i < count; ++i)
	{
		bool stainedGlassWindow = baseBuild.Materials[i].getStainedGlassWindow();
		f.serial(stainedGlassWindow);
		if (f.isReading())
			baseBuild.Materials[i].setStainedGlassWindow(stainedGlassWindow);
	}
}

// ***************************************************************************
void CLightmapScene::serial(NLMISC::IStream &f)
{
	/*
	Version 1:
	    - the material state CMaterial::serial does not store, after the receivers: a block
	      version, then the state of the materials of each occluder, then of each receiver
	Version 0:
	    - base version
	*/

	// File magic + container version
	f.serialCheck(NELID("SMLN")); // "NLMS" on disk
	sint ver = f.serialVersion(1);

	f.serial(ProjectName);
	f.serialCont(Lights);
	f.serialCont(Occluders);
	f.serialCont(Receivers);

	if (ver >= 1)
	{
		(void)f.serialVersion(0);
		for (size_t i = 0; i < Occluders.size(); ++i)
			serialMaterialState(f, Occluders[i].BaseBuild);
		for (size_t i = 0; i < Receivers.size(); ++i)
			serialMaterialState(f, Receivers[i].BaseBuild);
	}
}

// ***************************************************************************
void CLightmapScene::save(const std::string &path)
{
	COFile f;
	if (!f.open(path))
		throw EFileNotOpened(path);
	serial(f);
	// what the close writes last may fail too: the file is not complete
	if (!f.close())
		throw EWriteError(path);
}

// ***************************************************************************
void CLightmapScene::load(const std::string &path)
{
	CIFile f;
	if (!f.open(path))
		throw EFileNotOpened(path);
	serial(f);
	// the scene is all the file holds: bytes after it are a damaged file or a later version read with
	// an earlier header (a version 1 file whose version reads 0 would lose its material state)
	const sint32 pos = f.getPos();
	const uint32 size = f.getFileSize();
	f.close();
	if (pos < 0 || (uint32)pos != size)
		throw NLMISC::EStream(NLMISC::toString("lightmap scene '%s': %u bytes follow the scene (%u of %u read)", path.c_str(),
		    size - (uint32)std::max(pos, (sint32)0), (uint32)std::max(pos, (sint32)0), size));
}

// ***************************************************************************
void CLightmapScene::fromBytes(const std::vector<uint8> &bytes)
{
	if (bytes.empty())
		throw NLMISC::EStream(std::string("lightmap scene: no bytes"));
	NLMISC::CMemStream stream(true);
	stream.fill(&bytes[0], (uint32)bytes.size());
	serial(stream);
	const sint32 pos = stream.getPos();
	if (pos < 0 || (uint32)pos != (uint32)bytes.size())
		throw NLMISC::EStream(NLMISC::toString("lightmap scene: %u bytes follow the scene (%u of %u read)",
		    (uint32)bytes.size() - (uint32)std::max(pos, (sint32)0), (uint32)std::max(pos, (sint32)0), (uint32)bytes.size()));
}

// ***************************************************************************
// The part of the names of a geometry's lightmaps that is its node (CMeshLightmapper names them so)
static std::string lightmapNodeName(const std::string &node)
{
	std::string name = NLMISC::toLowerAscii(node);
	for (std::string::size_type i = 0; i < name.size(); ++i)
	{
		if (name[i] == ' ')
			name[i] = '_';
	}
	return name;
}

void findLightmapNameClashes(const CLightmapScene &scene, std::vector<CLightmapNameClash> &out)
{
	out.clear();
	std::map<std::string, uint32> clashOfName;
	std::vector<CLightmapNameClash> all;
	for (uint32 r = 0; r < scene.Receivers.size(); ++r)
	{
		const CLightmapReceiver &receiver = scene.Receivers[r];
		for (uint32 g = 0; g < receiver.Geoms.size(); ++g)
		{
			// (a coarse level has no lightmaps)
			if (receiver.Geoms[g].SlotFlags & CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh)
				continue;
			const std::string name = lightmapNodeName(receiver.Geoms[g].NodeName);
			std::map<std::string, uint32>::const_iterator it = clashOfName.find(name);
			if (it == clashOfName.end())
			{
				it = clashOfName.insert(std::make_pair(name, (uint32)all.size())).first;
				all.push_back(CLightmapNameClash());
				all.back().Name = name;
			}
			all[it->second].Geoms.push_back(std::make_pair(r, g));
		}
	}
	for (uint32 i = 0; i < all.size(); ++i)
	{
		if (all[i].Geoms.size() > 1)
			out.push_back(all[i]);
	}
}

std::string lightmapNameClashText(const CLightmapScene &scene, const CLightmapNameClash &clash)
{
	std::string geoms;
	for (uint32 i = 0; i < clash.Geoms.size(); ++i)
	{
		const CLightmapReceiver &receiver = scene.Receivers[clash.Geoms[i].first];
		const CLightmapReceiverGeom &geom = receiver.Geoms[clash.Geoms[i].second];
		if (i)
			geoms += i + 1 == clash.Geoms.size() ? " and " : ", ";
		if (receiver.MultiLod)
			geoms += NLMISC::toString("'%s' (level %u of '%s')", geom.NodeName.c_str(), clash.Geoms[i].second + 1, receiver.NodeName.c_str());
		else
			geoms += NLMISC::toString("'%s'", geom.NodeName.c_str());
	}
	const std::string prefix = scene.ProjectName.empty() ? std::string() : NLMISC::toLowerAscii(scene.ProjectName.substr(0, 1));
	return NLMISC::toString("the lightmaps of %s are named alike (%s_%s_<n>.tga), and so are their logs: the files written last replace the "
	                        "others, and the removal of the older lightmaps of a shape may remove layers another of them uses. Give each level "
	                        "a node of its own",
	    geoms.c_str(), prefix.c_str(), clash.Name.c_str());
}

} // NL3D

/* End of lightmap_scene.cpp */
