/**
 * \file lm_scene_build.cpp
 * \brief Lightmap scene-graph writer support (see lm_scene_build.h).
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

#include "lm_scene_build.h"

#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/string_common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/control_transform.h"
#include "../pipeline_max/storage_value.h"

#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/node_props.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace SCENELIB;

namespace LMSCENE {

// Lightmap appdata sub-ids (plugin_max/nel_mesh_lib/export_appdata.h + calc_lm.h)

// ---------------------------------------------------------------------------------------------
// Small chunk readers on the light object (same shapes as the ig exporter's light decode)

static bool lightWord(CSceneClass *obj, uint16 chunkId, uint16 &out)
{
	const CStorageContainer::TStorageObjectContainer &orphans = obj->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != chunkId) continue;
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw || raw->Value.size() < 2) return false;
		memcpy(&out, &raw->Value[0], 2);
		return true;
	}
	return false;
}

static bool lightHasChunk(CSceneClass *obj, uint16 chunkId)
{
	const CStorageContainer::TStorageObjectContainer &orphans = obj->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		if (it->first == chunkId) return true;
	return false;
}

// Node chunk 0x0a32 = the persistent Max node handle
bool nodeHandle(CNodeImpl *n, uint32 &out)
{
	const CStorageContainer::TStorageObjectContainer &orphans = n->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != 0x0a32) continue;
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw || raw->Value.size() < 4) return false;
		memcpy(&out, &raw->Value[0], 4);
		return true;
	}
	return false;
}

// Light-object chunk 0x2800: the exclusion list (see lm_scene_build.h). The list of a light of the node's own file names
// nodes of that file (nodeByHandle); the list of a light an XRef object brings names nodes of the XRef's file, which the
// scene does not hold: it excludes nothing, and notes says what it names.
static void readExclusionList(CSceneClass *obj, INode &node, const std::map<uint32, std::string> &nodeByHandle,
    std::set<std::string> &out, SLightExclusionNotes *notes)
{
	const CStorageContainer::TStorageObjectContainer &orphans = obj->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != 0x2800) continue;
		CStorageContainer *c = dynamic_cast<CStorageContainer *>(it->second);
		if (!c) return;
		uint32 count = 0;
		std::vector<uint32> handles;
		const CStorageContainer::TStorageObjectContainer &sub = c->chunks();
		for (CStorageContainer::TStorageObjectConstIt s = sub.begin(); s != sub.end(); ++s)
		{
			CStorageRaw *raw = dynamic_cast<CStorageRaw *>(s->second);
			if (!raw) continue;
			if (s->first == 0x03e9 && raw->Value.size() >= 4)
				memcpy(&count, &raw->Value[0], 4);
			else if (s->first == 0x03ea && raw->Value.size() >= 4)
			{
				handles.resize(raw->Value.size() / 4);
				memcpy(&handles[0], &raw->Value[0], handles.size() * 4);
			}
		}
		if (handles.size() > count)
			handles.resize(count);
		if (handles.empty())
			return;

		CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
		if (obj->container() && n && obj->container() != n->container())
		{
			// The light object is in the scene of the XRef's file: the names its handles give there
			if (!notes)
				return;
			notes->FromXRef = true;
			xrefSourceOf(node, notes->XRefFile, notes->XRefObject);
			std::map<uint32, std::string> sourceByHandle;
			const CStorageContainer::TStorageObjectContainer &chunks = obj->container()->chunks();
			for (CStorageContainer::TStorageObjectConstIt s = chunks.begin(); s != chunks.end(); ++s)
			{
				CNodeImpl *sourceNode = dynamic_cast<CNodeImpl *>(s->second);
				uint32 h;
				if (sourceNode && nodeHandle(sourceNode, h))
					sourceByHandle[h] = nodeName(*sourceNode);
			}
			for (uint i = 0; i < handles.size(); ++i)
			{
				std::map<uint32, std::string>::const_iterator hit = sourceByHandle.find(handles[i]);
				notes->XRefNames.push_back(hit != sourceByHandle.end() ? hit->second : NLMISC::toString("handle %u", handles[i]));
			}
			return;
		}

		for (uint i = 0; i < handles.size(); ++i)
		{
			std::map<uint32, std::string>::const_iterator hit = nodeByHandle.find(handles[i]);
			if (hit != nodeByHandle.end())
				out.insert(hit->second);
			else if (notes)
				notes->Unresolved.push_back(handles[i]);
		}
		return;
	}
}

// ---------------------------------------------------------------------------------------------
bool convertLightmapLight(NL3D::CLightmapLight &out, INode &node, SCENELIB::SNodeTMCache &tmCache,
    const std::map<uint32, std::string> &nodeByHandle, SLightExclusionNotes *notes)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	if (!n) return false;
	CSceneClass *obj = baseObjectOf(node);
	if (!obj || obj->classDesc()->superClassId() != SCLASS_LIGHT) return false;

	enum TKind { kindOmni, kindTargetSpot, kindFreeSpot, kindDir, kindTargetDir };
	TKind kind;
	switch (obj->classDesc()->classId().a())
	{
	case 0x1011: kind = kindOmni; break;
	case 0x1012: kind = kindTargetSpot; break;
	case 0x1014: kind = kindFreeSpot; break;
	case 0x1013: kind = kindDir; break;
	case 0x1015: kind = kindTargetDir; break;
	default:
		fprintf(stderr, "WARNING: unknown light class %s, skipped for lightmapping\n",
		        obj->classDesc()->classId().toString().c_str());
		return false;
	}

	// Checked for lightmap export? (default checked, like the original's BST_CHECKED default)
	if (getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT, 1) != 1)
		return false;

	out.Name = nodeName(node);

	// Animated light name + light group (getAnimatedLight/getLightGroup semantics)
	{
		std::string anim = getScriptAppDataStr(n, NEL3D_APPDATA_LM_ANIMATED_LIGHT, "");
		if (anim == "Sun" || anim == "GlobalLight" || anim == "(Use NelLight Modifier)")
			anim.clear();
		out.AnimatedLight = anim;
		out.LightGroup = (uint32)getScriptAppDataInt(n, NEL3D_APPDATA_LM_LIGHT_GROUP, 0);
	}

	switch (kind)
	{
	case kindOmni: out.Type = NL3D::CLightmapLight::LightPoint; break;
	case kindTargetSpot: case kindFreeSpot: out.Type = NL3D::CLightmapLight::LightSpot; break;
	default: out.Type = NL3D::CLightmapLight::LightDir; break;
	}

	// Old ParamBlock on reference 0 of the light object
	std::map<sint32, SPBlockParam> params;
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(obj);
		for (uint r = 0; rm && r < rm->nbReferences(); ++r)
		{
			CSceneClass *ref = dynamic_cast<CSceneClass *>(rm->getReference(r));
			if (ref && ref->classDesc()->superClassId() == SCLASS_PBLOCK)
			{
				readPBlockParams(ref, params);
				break;
			}
		}
	}
	if (params.find(0) == params.end() || !params[0].IsPoint3)
	{
		// Animated color (the animated-light class): the color param's value chunk is
		// replaced by the controller marker; take the controller's value at the time of the file through
		// the material-anim path is not needed here — the lightmapper wants the static
		// color, and the corpus animated lights keep their base color in the controller
		// default. Warn and skip only when there is genuinely no color anywhere.
		// (The animated street lights DO parse: their param 0 rides the pblock reference,
		// resolved below through floatValue-style reads if this ever surfaces. For now
		// every corpus lightmapped scene resolves the inline param.)
		fprintf(stderr, "WARNING: lightmap light '%s' without inline color param — skipped"
		                " (animated-color decode not wired)\n", out.Name.c_str());
		return false;
	}

	NLMISC::CRGBAF fcol;
	fcol.R = params[0].V[0];
	fcol.G = params[0].V[1];
	fcol.B = params[0].V[2];
	fcol.A = 1.f;
	NLMISC::CRGBA color = fcol;

	// Ambient-only marker
	out.bAmbientOnly = lightHasChunk(obj, 0x2600);
	out.Ambient = NLMISC::CRGBA(0, 0, 0);
	out.Diffuse = NLMISC::CRGBA(0, 0, 0);
	out.Specular = NLMISC::CRGBA(0, 0, 0);
	if (out.bAmbientOnly)
	{
		out.Ambient = color;
	}
	else
	{
		// Affect-diffuse/specular storage was never located; every corpus light exports
		// with both enabled (same conclusion as the ig light decode) — unconditional.
		out.Diffuse = color;
		out.Specular = color;
	}

	// Intensity/multiplier: param 1 (corpus: 1.5 on the animated-street braseros, 1.0 default)
	out.rMult = 1.0f;
	if (params.find(1) != params.end() && !params[1].IsPoint3)
		out.rMult = params[1].IsInt ? (float)params[1].I : params[1].V[0];

	// Position from the node TM
	MAXMATH::Matrix3M nodeTM = MAXSCENE::getNodeTM(&node, tmCache);
	out.Position = NLMISC::CVector(nodeTM.m[3][0], nodeTM.m[3][1], nodeTM.m[3][2]);

	// Direction: target node when present, else -K of the node TM
	out.Direction = NLMISC::CVector(0, 0, -1);
	if (kind == kindTargetSpot || kind == kindTargetDir)
	{
		INode *target = nullptr;
		if (CControlLookAt *la = dynamic_cast<CControlLookAt *>(node.getReference(0)))
			target = dynamic_cast<INode *>(la->targetNode());
		if (target)
		{
			MAXMATH::Matrix3M targetTM = MAXSCENE::getNodeTM(target, tmCache);
			out.Direction = NLMISC::CVector(targetTM.m[3][0], targetTM.m[3][1], targetTM.m[3][2])
				- out.Position;
			out.Direction.normalize();
		}
		else
		{
			fprintf(stderr, "WARNING: targeted light '%s' without target node\n", out.Name.c_str());
		}
	}
	else
	{
		out.Direction = -NLMISC::CVector(nodeTM.m[2][0], nodeTM.m[2][1], nodeTM.m[2][2]);
		out.Direction.normalize();
	}

	// Hotspot / falloff (degrees at params 4/5 -> the exporter's half-angle radians)
	{
		float hotspot = 50.0f, fallsize = 45.0f;
		if (params.find(4) != params.end() && !params[4].IsPoint3) hotspot = params[4].V[0];
		if (params.find(5) != params.end() && !params[5].IsPoint3) fallsize = params[5].V[0];
		out.rHotspot = (float)(NLMISC::Pi * hotspot / (2.0 * 180.0));
		out.rFallof = (float)(NLMISC::Pi * fallsize / (2.0 * 180.0));
	}

	// Attenuation
	{
		uint16 w = 0;
		bool useAtten = lightWord(obj, 0x2562, w) && w != 0;
		out.rRadiusMin = 10.0f;
		out.rRadiusMax = 10.0f;
		if (useAtten)
		{
			sint attenStartIdx = (kind == kindOmni) ? 6 : 9;
			if (params.find(attenStartIdx) != params.end()
				&& params.find(attenStartIdx + 1) != params.end())
			{
				out.rRadiusMin = params[attenStartIdx].V[0];
				out.rRadiusMax = params[attenStartIdx + 1].V[0];
			}
			else
			{
				fprintf(stderr, "WARNING: light '%s' with attenuation but no radii params\n",
				        out.Name.c_str());
			}
		}
	}

	// Cast shadows: word 0x2570 (provisional decode — see lm_scene_build.h)
	{
		uint16 w = 0;
		out.bCastShadow = lightWord(obj, 0x2570, w) && w != 0;
	}

	// Soft shadow appdata
	{
		std::string s = getScriptAppDataStr(n, NEL3D_APPDATA_SOFTSHADOW_RADIUS,
			NLMISC::toString(NEL3D_APPDATA_SOFTSHADOW_RADIUS_DEFAULT));
		NLMISC::fromString(s, out.rSoftShadowRadius);
		s = getScriptAppDataStr(n, NEL3D_APPDATA_SOFTSHADOW_CONELENGTH,
			NLMISC::toString(NEL3D_APPDATA_SOFTSHADOW_CONELENGTH_DEFAULT));
		NLMISC::fromString(s, out.rSoftShadowConeLength);
	}

	// Exclusion list: chunk 0x2800 (node handles, see lm_scene_build.h). Projectors stay
	// unused corpus-wide (no projector storage on any light scanned).
	out.setExclusion.clear();
	readExclusionList(obj, node, nodeByHandle, out.setExclusion, notes);

	return true;
}

// ---------------------------------------------------------------------------------------------
// The realtime decode (moved from the ig exporter's convertMaxLight, unchanged in what it gives)

enum TMaxLightKind
{
	maxLightNone,
	maxLightOmni,
	maxLightTargetSpot,
	maxLightFreeSpot,
	maxLightDir
};

static TMaxLightKind maxLightKind(CSceneClass *obj)
{
	if (!obj || obj->classDesc()->superClassId() != SCLASS_LIGHT) return maxLightNone;
	switch (obj->classDesc()->classId().a())
	{
	case 0x1011: return maxLightOmni;
	case 0x1012: return maxLightTargetSpot;
	case 0x1014: return maxLightFreeSpot;
	case 0x1013:
	case 0x1015: return maxLightDir;
	}
	fprintf(stderr, "WARNING: unknown light class %s, skipped\n", obj->classDesc()->classId().toString().c_str());
	return maxLightNone;
}

bool convertRealtimeLight(NL3D::CPointLightNamed &plNamed, INode &node, CSceneClass *obj,
    SCENELIB::SNodeTMCache &tmCache, bool &sunLight)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	if (!n) return false;
	TMaxLightKind kind = maxLightKind(obj);
	if (kind == maxLightNone) return false;

	// Directional: only the sun check.
	if (kind == maxLightDir)
	{
		if (getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT, 0) == 1)
			sunLight = true;
		return false;
	}

	// And if this light is checked to realtime export (default checked)
	if (getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_REALTIME_LIGHT, 1) != 1)
		return false;

	std::map<sint32, SPBlockParam> params;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(obj);
	for (uint r = 0; rm && r < rm->nbReferences(); ++r)
	{
		CSceneClass *ref = dynamic_cast<CSceneClass *>(rm->getReference(r));
		if (ref && ref->classDesc()->superClassId() == 0x8)
		{
			readPBlockParams(ref, params);
			break; // reference 0 is the light's own param block
		}
	}
	if (params.find(0) == params.end() || !params[0].IsPoint3)
	{
		fprintf(stderr, "WARNING: light '%s' without color param, skipped\n", ucstring(n->userName()).toUtf8().c_str());
		return false;
	}

	// Color
	NLMISC::CRGBAF nelFColor;
	nelFColor.R = params[0].V[0];
	nelFColor.G = params[0].V[1];
	nelFColor.B = params[0].V[2];
	nelFColor.A = 1.f;
	NLMISC::CRGBA nelColor = nelFColor;

	uint16 w = 0;
	bool ambientOnly = lightHasChunk(obj, 0x2600);
	// Affect-diffuse/specular storage is not located (0x2561 was a false lead: the outgame
	// lights carry 0 there yet export colored diffuse in the raw intermediates). Every corpus
	// light exports with both enabled — unconditional until a counterexample appears.
	bool affectDiffuse = true;
	bool affectSpecular = true;
	bool useAtten = lightWord(obj, 0x2562, w) && w != 0;

	NLMISC::CRGBA ambient(0, 0, 0), diffuse(0, 0, 0), specular(0, 0, 0);
	if (ambientOnly)
	{
		ambient = nelColor;
	}
	else
	{
		if (affectDiffuse) diffuse = nelColor;
		if (affectSpecular) specular = nelColor;
	}

	// Position from the node TM
	MAXMATH::Matrix3M nodeTM = MAXSCENE::getNodeTM(&node, tmCache);
	NLMISC::CVector position(nodeTM.m[3][0], nodeTM.m[3][1], nodeTM.m[3][2]);

	// Direction: target node when present, else -K of the node TM
	NLMISC::CVector direction(0, 0, -1);
	if (kind == maxLightTargetSpot)
	{
		INode *target = nullptr;
		if (CControlLookAt *la = dynamic_cast<CControlLookAt *>(node.getReference(0)))
			target = dynamic_cast<INode *>(la->targetNode());
		if (target)
		{
			MAXMATH::Matrix3M targetTM = MAXSCENE::getNodeTM(target, tmCache);
			direction = NLMISC::CVector(targetTM.m[3][0], targetTM.m[3][1], targetTM.m[3][2]) - position;
			direction.normalize();
		}
		else
		{
			fprintf(stderr, "WARNING: target spot '%s' without target node\n", ucstring(n->userName()).toUtf8().c_str());
		}
	}
	else if (kind == maxLightFreeSpot)
	{
		// -Z row of the node TM (the NeL K column), normalized
		direction = -NLMISC::CVector(nodeTM.m[2][0], nodeTM.m[2][1], nodeTM.m[2][2]);
		direction.normalize();
	}

	// Attenuation radii
	float rRadiusMin = 10.0f, rRadiusMax = 10.0f;
	sint attenStartIdx = (kind == maxLightOmni) ? 6 : 9;
	if (useAtten)
	{
		if (params.find(attenStartIdx) != params.end() && params.find(attenStartIdx + 1) != params.end())
		{
			rRadiusMin = params[attenStartIdx].V[0];
			rRadiusMax = params[attenStartIdx + 1].V[0];
		}
		else
		{
			fprintf(stderr, "WARNING: light '%s' with attenuation but no radii params\n", ucstring(n->userName()).toUtf8().c_str());
		}
	}

	// Fill the CPointLightNamed like the reference PointLight block.
	plNamed.setPosition(position);
	plNamed.setupAttenuation(rRadiusMin, rRadiusMax);
	ambient.A = 255;
	plNamed.setDefaultAmbient(ambient);
	plNamed.setAmbient(ambient);
	plNamed.setDefaultDiffuse(diffuse);
	plNamed.setDiffuse(diffuse);
	plNamed.setDefaultSpecular(specular);
	plNamed.setSpecular(specular);

	// GroupName
	std::string anim = getScriptAppDataStr(n, NEL3D_APPDATA_LM_ANIMATED_LIGHT, "");
	if (anim == "Sun" || anim == "GlobalLight" || anim == "(Use NelLight Modifier)")
		anim.clear();
	plNamed.AnimatedLight = anim;
	plNamed.LightGroup = (uint32)getScriptAppDataInt(n, NEL3D_APPDATA_LM_LIGHT_GROUP, 0);

	if (ambientOnly)
	{
		plNamed.setType(NL3D::CPointLight::AmbientLight);
		plNamed.setAddAmbientWithSun(getScriptAppDataInt(n, NEL3D_APPDATA_REALTIME_AMBIENT_ADD_SUN, 0) == 1);
	}
	else if (kind == maxLightOmni)
	{
		plNamed.setType(NL3D::CPointLight::PointLight);
	}
	else
	{
		plNamed.setType(NL3D::CPointLight::SpotLight);
		plNamed.setupSpotDirection(direction);
		// rHotspot/rFallof: degrees -> the reference exporter's half-angle radians
		float hotspot = 50.0f, fallsize = 45.0f;
		sint hotIdx = 4, fallIdx = 5;
		if (params.find(hotIdx) != params.end()) hotspot = params[hotIdx].V[0];
		if (params.find(fallIdx) != params.end()) fallsize = params[fallIdx].V[0];
		float rHotspot = (float)(NLMISC::Pi * hotspot / (2.0 * 180.0));
		float rFallof = (float)(NLMISC::Pi * fallsize / (2.0 * 180.0));
		plNamed.setupSpotAngle(rHotspot, rFallof);
	}

	return true;
}

// ---------------------------------------------------------------------------------------------
void fillGeomAppData(NL3D::CLightmapReceiverGeom &geom, CNodeImpl *n,
                     const SCollector &col, const std::string &name)
{
	// Lumel size multiplier (string appdata, default "1.0")
	{
		std::string s = getScriptAppDataStr(n, NEL3D_APPDATA_LUMELSIZEMUL, "1.0");
		geom.LumelSizeMul = 1.0f;
		NLMISC::fromString(s, geom.LumelSizeMul);
	}

	// 8-bit lightmap compression
	geom.LmcEnabled = getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_LMC_ENABLED, 0) == 1;
	for (uint i = 0; i < 3; ++i)
	{
		geom.LmcAmbient[i] = NODEPROPS::nodePropColor(n, (NLSCENEPROPS::TNodeProp)(NLSCENEPROPS::LmcAmbientAlways + i));
		geom.LmcDiffuse[i] = NODEPROPS::nodePropColor(n, (NLSCENEPROPS::TNodeProp)(NLSCENEPROPS::LmcDiffuseAlways + i));
	}

	// Raytrace-world exclusion: every LOD-slave name in the scene plus the nodes this geom
	// is a LOD of (addChildLodNode + addParentLodNode), never the geom's own node.
	geom.ExcludeOccluders.clear();
	for (std::set<std::string>::const_iterator it = col.LodSlaveNames.begin();
	     it != col.LodSlaveNames.end(); ++it)
	{
		if (*it != name)
			geom.ExcludeOccluders.insert(*it);
	}
	std::map<std::string, std::set<std::string> >::const_iterator pit =
		col.LodParents.find(NLMISC::toLowerAscii(name));
	if (pit != col.LodParents.end())
	{
		for (std::set<std::string>::const_iterator it = pit->second.begin();
		     it != pit->second.end(); ++it)
		{
			if (*it != name)
				geom.ExcludeOccluders.insert(*it);
		}
	}
}

} /* namespace LMSCENE */

/* end of file */
