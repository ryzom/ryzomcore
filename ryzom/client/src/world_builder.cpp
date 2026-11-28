// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2021  Winch Gate Property Limited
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



#include "stdpch.h"
#include "world_builder.h"

#include "nel/misc/command.h"
#include "nel/misc/file.h"
#include "nel/misc/path.h"
#include "nel/3d/u_camera.h"
#include "nel/3d/u_driver.h"
#include "nel/3d/u_instance_group.h"
#include "nel/3d/landscapeig_manager.h"
#include "nel/3d/shape.h"
#include "nel/3d/mesh_base.h"
#include "nel/pacs/u_global_retriever.h"
#include "nel/gui/action_handler.h"
#include "nel/gui/lua_manager.h"
#include "nel/gui/lua_object.h"

#include "global.h"
#include "client_cfg.h"
#include "entities.h"
#include "view.h"
#include "connection.h"
#include "user_entity.h"
#include "pacs_client.h"
#include "continent_manager.h"
#include "door_manager.h"
#include "world_database_manager.h"
#include "motion/user_controls.h"
#include "interface_v3/interface_manager.h"
#include "r2/tool.h"

using namespace std;
using namespace NLMISC;
using namespace NL3D;
using namespace NLGUI;

CWorldBuilder WorldBuilder;

// Gizmo arms are this fraction of the camera distance, so they keep their size on screen.
static const float GizmoScreenRatio = 0.15f;
static const uint GizmoRingSegments = 48;
// Handle boxes, as a fraction of the arm length.
static const float GizmoHandleRatio = 0.05f;
static const float GizmoCenterRatio = 0.07f;
// Dragging a scale handle by one arm length doubles the size; the center handle does so for half a screen width.
static const float ScreenScaleFactor = 2.f;
// A scale drag stops at this fraction of the size it started with.
static const float MinScaleFactor = 0.01f;
// Screen width of the gizmo arms and rings, in pixels.
static const float GizmoLinePixels = 3.f;
// One wheel notch changes the fly speed by this factor, within these multiples of ClientCfg.Fly.
static const float FlySpeedWheelFactor = 1.25f;
static const float MinFlySpeedFactor = 1.f / 16.f;
static const float MaxFlySpeedFactor = 16.f;
// Pointer distances, in pixels, under which a gizmo handle or a snap point is hit.
static const float GizmoPickPixels = 8.f;
static const float ObjectSnapPixels = 12.f;
// The vertex snap shows the nearest pair of vertices within this distance; they join at ObjectSnapPixels.
static const float VertexPreviewPixels = 3.f * ObjectSnapPixels;
// Size of the boxes that mark the pair.
static const float VertexMarkerPixels = 4.f;
// A left button press that moves less than this is a click, not a box selection.
static const sint32 BoxSelectPixels = 4;
// Pixel offset of the extra rays that measure the surface normal.
static const sint32 NormalSamplePixels = 3;
static const float FocusDistanceFactor = 3.f;
// A surface hit counts as a hit on an object when it lies this close to the object's box.
static const float BoxHitMargin = 0.1f;
// Half the thickness of the box of a flat shape: a dropped one rests this far (times its scale) above the ground.
static const float FlatBoxHalfSize = 0.005f;
// A ground search starts this far above the height it looks for, so a floor at exactly that height is met.
static const float GroundSearchMargin = 0.1f;
// Positions are written with centimeters; a stored position matches up to this distance.
static const float PositionMatch = 0.01f;
// Changes below these count as none: the Euler, quaternion and text round trips are not exact.
static const float TransformMatch = 0.001f;
static const float AngleMatch = 0.001f; // radians

static const char *DecorChangesFile = "save/decor-changes.tsv";
static const char *DecorChangesHeader = "continent\tig\tig_pos x y z\tinstance_index\tshape\taction\tx y z\tnew x y z\trot x y z\tscale";
static const uint DecorChangesColumns = 10;
static const char *LinksFile = "save/world-builder-links.tsv";
static const char *LinksHeader = "child\tparent\tchild_shape\tparent_shape\tchild_pos x y z\tparent_pos x y z\tscene_id";
static const uint LinksColumns = 7;

// ***************************************************************************
// math and screen helpers
// ***************************************************************************

// Scene editor shapes are in RotEuler mode with the default ZXY order (addShape, lua_ihm_ryzom.cpp),
// so M = Rz * Rx * Ry.
CVector CWorldBuilder::toEulerZXY(const CQuat &rot)
{
	CMatrix m;
	m.setRot(rot);
	CVector i, j, k;
	m.getRot(i, j, k);
	CVector euler;
	euler.x = (float)asin(std::max(-1.f, std::min(1.f, j.z)));
	if (fabs(j.z) < 0.9999f)
	{
		euler.y = (float)atan2(-i.z, k.z);
		euler.z = (float)atan2(-j.x, j.y);
	}
	else
	{
		euler.y = 0.f;
		euler.z = (float)atan2(i.y, i.x);
	}
	return euler;
}

static CQuat fromEulerZXY(const CVector &euler)
{
	CMatrix m;
	m.setRot(euler, CMatrix::ZXY);
	CQuat q;
	m.getRot(q);
	return q;
}

static CVector rotateVector(const CQuat &q, const CVector &v)
{
	CMatrix m;
	m.setRot(q);
	return m.mulVector(v);
}

// heading of the local X axis; the Euler z jumps by pi when x passes +-90 degrees
static float getHeading(const CVector &euler)
{
	CVector x = rotateVector(fromEulerZXY(euler), CVector::I);
	return (float)atan2(x.y, x.x);
}

static CWorldBuilder::CTransform decompose(const CMatrix &m)
{
	CWorldBuilder::CTransform t;
	CVector i, j, k;
	m.getRot(i, j, k);
	t.Pos = m.getPos();
	t.Scale.set(i.norm(), j.norm(), k.norm());
	// a mirrored instance keeps its mirror in the scale
	if (((i ^ j) * k) < 0.f)
		t.Scale.z = -t.Scale.z;
	CMatrix rot;
	rot.setRot(i / t.Scale.x, j / t.Scale.y, k / t.Scale.z);
	rot.getRot(t.Rot);
	return t;
}

// World length of a screen pixel at this distance in front of the camera.
static float pixelSize(const CVector &pos)
{
	const CMatrix &cam = MainCam.getMatrix();
	const CFrustum &frustum = MainCam.getFrustum();
	uint32 w, h;
	R2::CTool::getScreenSize(w, h);
	float depth = std::max(frustum.Near, (pos - cam.getPos()) * cam.getJ());
	return (frustum.Right - frustum.Left) / frustum.Near / (float)w * depth;
}

class CScreenProjection
{
public:
	CScreenProjection()
	{
		_InvCam = MainCam.getMatrix().inverted();
		_Frustum = MainCam.getFrustum();
		R2::CTool::getScreenSize(_W, _H);
	}
	bool project(const CVector &pos, CVector &screen) const
	{
		CVector inCam = _InvCam * pos;
		// NL3D camera space: Y is the view direction
		if (inCam.y <= _Frustum.Near)
			return false;
		screen = _Frustum.projectZ(inCam);
		screen.x *= (float)_W;
		screen.y *= (float)_H;
		return true;
	}
private:
	CMatrix		_InvCam;
	CFrustum	_Frustum;
	uint32		_W, _H;
};

// The view ray through a screen pixel with a unit direction, and its distance to the far plane:
// CTool::computeWorldViewRay gives it a depth of one, so off the screen center the far plane is further than Far.
static bool viewRay(sint32 x, sint32 y, R2::CTool::CWorldViewRay &ray, float *farDist = NULL)
{
	R2::CTool::computeWorldViewRay(x, y, ray);
	if (!ray.Valid || ray.OnMiniMap)
		return false;
	if (farDist)
		*farDist = ray.Dir.norm() * MainCam.getFrustum().Far;
	ray.Dir.normalize();
	return true;
}

static float distToSegment(float x, float y, const CVector &a, const CVector &b)
{
	CVector2f ab(b.x - a.x, b.y - a.y);
	CVector2f ap(x - a.x, y - a.y);
	float len2 = ab.sqrnorm();
	float t = len2 > 0.f ? std::max(0.f, std::min(1.f, (ap * ab) / len2)) : 0.f;
	return (ap - ab * t).norm();
}

// Entry distance of a ray into an oriented box mapped from the unit cube [-1, 1].
// A ray starting inside the box misses it: the camera cannot pick what it stands in.
static bool rayBox(const CMatrix &box, const CVector &origin, const CVector &dir, float &dist)
{
	CMatrix inv = box.inverted();
	CVector localOrigin = inv * origin;
	CVector localDir = inv.mulVector(dir);
	const float o[3] = { localOrigin.x, localOrigin.y, localOrigin.z };
	const float d[3] = { localDir.x, localDir.y, localDir.z };
	float tMin = 0.f, tMax = FLT_MAX;
	for (uint axis = 0; axis < 3; ++axis)
	{
		float oa = o[axis], da = d[axis];
		if (fabs(da) < 1e-8f)
		{
			if (oa < -1.f || oa > 1.f)
				return false;
			continue;
		}
		float t0 = (-1.f - oa) / da;
		float t1 = (1.f - oa) / da;
		if (t0 > t1)
			std::swap(t0, t1);
		tMin = std::max(tMin, t0);
		tMax = std::min(tMax, t1);
		if (tMin > tMax)
			return false;
	}
	if (tMin == 0.f)
		return false;
	dist = tMin;
	return true;
}

static bool boxContains(const CMatrix &box, const CVector &point)
{
	CVector i, j, k;
	box.getRot(i, j, k);
	CVector local = box.inverted() * point;
	return fabs(local.x) <= 1.f + BoxHitMargin / i.norm() && fabs(local.y) <= 1.f + BoxHitMargin / j.norm() &&
		fabs(local.z) <= 1.f + BoxHitMargin / k.norm();
}

// addShape puts a shape in the cluster system of the character; in fly mode the shape may be inside
// another building, so it is resolved from its own place as the camera does (main_loop.cpp)
static void setShapeCluster(UInstance inst, const CVector &pos)
{
	if (GR)
		inst.setClusterSystem(getCluster(GR->retrievePosition(pos)));
}

static std::string vectorToString(const CVector &v)
{
	return toString("%.3f %.3f %.3f", v.x, v.y, v.z);
}

static bool vectorFromString(const std::string &s, CVector &dest)
{
	return sscanf(s.c_str(), "%f %f %f", &dest.x, &dest.y, &dest.z) == 3;
}

static const std::string &currentContinent()
{
	static const std::string none;
	return ContinentMngr.cur() ? ContinentMngr.getCurrentContinentSelectName() : none;
}

// ***************************************************************************
// Lua side: the SceneEditor tables and the WorldBuilder windows
// ***************************************************************************

static CLuaObject getLuaGlobal(CLuaState &lua, const char *name)
{
	lua.pushGlobalTable();
	CLuaObject env(lua);
	return env[name];
}

// a SceneEditor group table, open for editing
static bool isGroupInEdit(CLuaObject &group)
{
	return group["props"].isTable() && group["props"]["edit"].toBoolean();
}

static void callWorldBuilderLua(const char *method)
{
	CLuaState *lua = CLuaManager::getInstance().getLuaState();
	if (!lua)
		return;
	CLuaStackRestorer restorer(lua, lua->getTop());
	CLuaObject wb = getLuaGlobal(*lua, "WorldBuilder");
	wb.callMethodByNameNoThrow(method, 0, 0);
}

// Calls a method with one argument; returns the string it returns, empty when there is none.
template <class T>
static std::string callWorldBuilderLua(const char *method, const T &arg)
{
	CLuaState *lua = CLuaManager::getInstance().getLuaState();
	if (!lua)
		return std::string();
	CLuaStackRestorer restorer(lua, lua->getTop());
	CLuaObject wb = getLuaGlobal(*lua, "WorldBuilder");
	lua->push(arg);
	if (!wb.callMethodByNameNoThrow(method, 1, 1) || !lua->isString(-1))
		return std::string();
	return lua->toString(-1);
}

// ***************************************************************************
// CObjectId, CTransform
// ***************************************************************************

// IG places are compared in centimeters and written from the same value, so a place read back matches its IG
static sint32 toCentimeters(float v)
{
	return (sint32)floor(v * 100.0 + 0.5);
}

static std::string placeToString(const CVector &place)
{
	return toString("%.2f %.2f %.2f", toCentimeters(place.x) / 100.0, toCentimeters(place.y) / 100.0, toCentimeters(place.z) / 100.0);
}

bool CWorldBuilder::CObjectId::operator<(const CObjectId &other) const
{
	if (Type != other.Type)
		return Type < other.Type;
	if (Scene != other.Scene)
		return Scene < other.Scene;
	if (Group != other.Group)
		return Group < other.Group;
	if (Index != other.Index)
		return Index < other.Index;
	// the file keeps the place with centimeters
	if (toCentimeters(Place.x) != toCentimeters(other.Place.x))
		return toCentimeters(Place.x) < toCentimeters(other.Place.x);
	if (toCentimeters(Place.y) != toCentimeters(other.Place.y))
		return toCentimeters(Place.y) < toCentimeters(other.Place.y);
	return toCentimeters(Place.z) < toCentimeters(other.Place.z);
}

bool CWorldBuilder::CObjectId::operator==(const CObjectId &other) const
{
	return !(*this < other) && !(other < *this);
}

CMatrix CWorldBuilder::CTransform::getMatrix() const
{
	CMatrix m;
	m.identity();
	m.translate(Pos);
	m.rotate(Rot);
	m.scale(Scale);
	return m;
}

static std::string idToString(const CWorldBuilder::CObjectId &id)
{
	if (id.Type == CWorldBuilder::SceneShape)
		return toString("scene|%s|%u", id.Group.c_str(), id.Index);
	return toString("decor|%s|%s|%u", id.Group.c_str(), placeToString(id.Place).c_str(), id.Index);
}

static bool idFromString(const std::string &s, CWorldBuilder::CObjectId &dest)
{
	std::vector<std::string> parts;
	explode(s, std::string("|"), parts, false);
	if (parts.size() == 3 && parts[0] == "scene" && fromString(parts[2], dest.Index))
	{
		dest = CWorldBuilder::CObjectId(CWorldBuilder::SceneShape, parts[1], CVector::Null, dest.Index);
		return true;
	}
	CVector place;
	if (parts.size() == 4 && parts[0] == "decor" && vectorFromString(parts[2], place) && fromString(parts[3], dest.Index))
	{
		dest = CWorldBuilder::CObjectId(CWorldBuilder::Decor, parts[1], place, dest.Index);
		return true;
	}
	return false;
}

// ***************************************************************************
// CWorldBuilder
// ***************************************************************************

CWorldBuilder::CWorldBuilder()
	: _Active(false), _PrevFlyMode(false), _OwnsClick(false), _GizmoMode(Move), _LocalSpace(false), _Snap(false),
	  _MoveStep(1.f), _RotateStep(15.f), _SurfaceSnap(false), _AlignToNormal(false), _ObjectSnap(false),
	  _VertexSnap(false), _Placing(false), _FlySpeed(1.f), _DecorLoaded(false), _LinksLoaded(false), _EditGroupTable(NULL),
	  _VillageIGCount(0), _VillageIGSum(0), _IGAdded(false),
	  _IGStreamed(false), _Drag(NoDrag), _DragAxis(-1), _DragStartX(0), _DragStartY(0), _DragGizmoSize(0.f), _DragStartParam(0.f),
	  _VertexRadius(0.f), _VertexPair(false), _VertexJoined(false)
{
}

bool CWorldBuilder::isAllowed()
{
	return hasPrivilegeDEV() || hasPrivilegeSGM() || hasPrivilegeGM() || hasPrivilegeEM();
}

// the Ring editor takes the same mouse events and the camera (input_handler_manager.cpp); update() closes on death
bool CWorldBuilder::canOpen() const
{
	return !_Active && isAllowed() && !ClientCfg.R2EDEnabled && UserControls.mode() != CUserControls::DeathMode;
}

void CWorldBuilder::open()
{
	if (!canOpen())
		return;

	if (_LineMat.empty())
	{
		_LineMat = Driver->createMaterial();
		_LineMat.initUnlit();
		_LineMat.setZFunc(UMaterial::always);
		_LineMat.setZWrite(false);
		// the thick gizmo lines are quads seen from either side
		_LineMat.setDoubleSided(true);
	}

	if (!_DecorLoaded)
	{
		loadDecorChanges();
		_DecorLoaded = true;
	}

	_Active = true;
	_PrevFlyMode = UserControls.mode() == CUserControls::AIMode;
	if (!_PrevFlyMode)
		UserControls.mode(CUserControls::AIMode);

	readSceneEditor();
	if (!_LinksLoaded)
	{
		loadLinks();
		_LinksLoaded = true;
	}
	// as for a streamed ig (updateStreamedIGs): at the start switch no scene traversal ran yet
	_IGAdded = true;
	_FlySpeed = 1.f;
	callWorldBuilderLua("setFlySpeed", ClientCfg.Fly);
	callWorldBuilderLua("onOpen");
}

// as CWidgetManager::hideAllWindows, keeping the ids: the interface is saved with the windows the player had open
void CWorldBuilder::openWithoutWindows()
{
	if (!canOpen())
		return;
	std::vector<CInterfaceGroup *> windows;
	std::vector<CWidgetManager::SMasterGroup> &masterGroups = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint i = 0; i < masterGroups.size(); ++i)
	{
		if (!masterGroups[i].Group->getActive())
			continue;
		for (uint8 priority = 0; priority < WIN_PRIORITY_MAX; ++priority)
		{
			const std::list<CInterfaceGroup *> &list = masterGroups[i].PrioritizedWindows[priority];
			for (std::list<CInterfaceGroup *>::const_iterator it = list.begin(); it != list.end(); ++it)
			{
				if ((*it)->getActive())
					windows.push_back(*it);
			}
		}
	}
	// setActive changes the window lists
	for (uint i = 0; i < windows.size(); ++i)
	{
		_HiddenWindows.push_back(windows[i]->getId());
		windows[i]->setActive(false);
	}
	open();
}

void CWorldBuilder::close()
{
	if (!_Active)
		return;
	stopDrag();
	// layers and previews are for the builder only; the game shows the decor as the patch has it
	while (!_HiddenGroups.empty())
	{
		// a copy: setGroupVisible erases the name from the set
		std::string group = *_HiddenGroups.begin();
		setGroupVisible(group, true);
	}
	applyDecorPreviews(false);
	_Active = false;
	_OwnsClick = false;
	_Placing = false;
	_Selection.clear();
	_ShapeVertices.clear();
	for (uint i = 0; i < _HiddenWindows.size(); ++i)
	{
		CInterfaceGroup *window = dynamic_cast<CInterfaceGroup *>(CWidgetManager::getInstance()->getElementFromId(_HiddenWindows[i]));
		if (window)
			window->setActive(true);
	}
	_HiddenWindows.clear();
	// same way back as the "toggle_fly" action handler
	if (!_PrevFlyMode && UserControls.mode() == CUserControls::AIMode && UserEntity)
		UserEntity->viewMode(UserEntity->viewMode());

	callWorldBuilderLua("onClose");
}

void CWorldBuilder::toggle()
{
	if (_Active)
		close();
	else
		open();
}

// Also on character reselect, where the interface and its Lua state are built again.
void CWorldBuilder::release()
{
	if (!_LineMat.empty())
		Driver->deleteMaterial(_LineMat);
	clearShapes();
	_GroupTables.clear();
	_StaleGroupTables.clear();
	_EditGroupTable = NULL;
	_HiddenGroups.clear();
	_HiddenWindows.clear();
	_OwnsClick = false;
	_Active = false;
}

// the objects already stand where a gizmo drag put them: it is kept as an edit, as on button release
void CWorldBuilder::stopDrag()
{
	if (_Drag == GizmoDrag)
		endDrag();
	cancelDrag();
}

void CWorldBuilder::cancelDrag()
{
	if (_Drag != NoDrag)
		R2::CTool::releaseMouse();
	_Drag = NoDrag;
	_DragAxis = -1;
	_DragStart.clear();
	_DragFollowers.clear();
	_DragFollowStart.clear();
	_VertexTargets.clear();
	_VertexGrid.clear();
	_VertexPair = false;
	_VertexJoined = false;
}

// ***************************************************************************
// scene editor shapes
// ***************************************************************************

// corner c of the unit box, one bit per axis
static CVector boxCorner(uint c)
{
	return CVector(c & 1 ? 1.f : -1.f, c & 2 ? 1.f : -1.f, c & 4 ? 1.f : -1.f);
}

static bool isSceneShapeInstance(uint32 idx, const std::string &file)
{
	UInstance inst = EntitiesMngr.getInstance(idx);
	return !inst.empty() && toLowerAscii(CFile::getFilename(inst.getShapeName())) == toLowerAscii(CFile::getFilename(file));
}

/** Group and db_id come from the SceneEditor tables (sceneedit.lua), not from calls placed in its functions,
  * which the Ark page may replace. Only the shapes of a group in edit can be edited.
  */
bool CWorldBuilder::readSceneEditor()
{
	std::map<uint32, CObjectId> oldShapeIds;
	oldShapeIds.swap(_ShapeIds);
	std::set<CObjectId> oldMissingShapes;
	oldMissingShapes.swap(_MissingShapes);
	_ShapeIdx.clear();

	CLuaState *lua = CLuaManager::getInstance().getLuaState();
	if (!lua)
		return false;
	CLuaStackRestorer restorer(lua, lua->getTop());
	CLuaObject sceneEditor = getLuaGlobal(*lua, "SceneEditor");
	if (!sceneEditor.isTable())
		return false;
	CLuaObject groups = sceneEditor["Groups"];
	CLuaObject shapes = sceneEditor["Shapes"];
	if (!groups.isTable() || !shapes.isTable())
		return false;
	// set by the Ark page (SceneEditor:init), none on the local shard
	std::string sceneId = sceneEditor["sceneId"].isNil() ? std::string() : sceneEditor["sceneId"].toString();

	std::map<std::string, const void *> tables;
	ENUM_LUA_TABLE(groups, it)
	{
		std::string name = it.nextKey().toString();
		CLuaObject group = it.nextValue();
		if (!group.isTable())
			continue;
		tables[name] = group.toPointer();
		if (!isGroupInEdit(group))
			continue;
		bool stale = _StaleGroupTables.count(group.toPointer()) != 0;
		ENUM_LUA_TABLE(group, shapeIt)
		{
			if (!shapeIt.nextKey().isNumber())
				continue;
			double idx = shapeIt.nextValue().toNumber();
			CLuaObject shape = shapes[idx];
			if (!shape.isTable() || !shape["db_id"].isNumber())
				continue;
			CObjectId id(SceneShape, name, CVector::Null, (uint32)shape["db_id"].toInteger());
			id.Scene = sceneId;
			// a failed load has the runtime id -1 (entities.cpp createInstance); other scripts remove shapes and
			// take their ids again (RyzhomeBar:spawnItems) while the SceneEditor tables keep them
			if (stale || idx < 0 || !isSceneShapeInstance((uint32)idx, shape["file"].toString()))
			{
				_MissingShapes.insert(id);
				continue;
			}
			// a shape new to the builder: placed, restored, loaded from the scene file or by Ark
			std::map<uint32, CObjectId>::const_iterator old = oldShapeIds.find((uint32)idx);
			if (old == oldShapeIds.end() || !(old->second == id))
			{
				UInstance inst = EntitiesMngr.getInstance((uint32)idx);
				setShapeCluster(inst, inst.getPos());
			}
			_ShapeIds[(uint32)idx] = id;
			_ShapeIdx[id] = (uint32)idx;
		}
	}

	// a stale table that is gone may be freed, and its address taken by a new one
	for (std::set<const void *>::iterator it = _StaleGroupTables.begin(); it != _StaleGroupTables.end(); )
	{
		bool present = false;
		for (std::map<std::string, const void *>::const_iterator t = tables.begin(); t != tables.end() && !present; ++t)
			present = t->second == *it;
		if (present)
			++it;
		else
			_StaleGroupTables.erase(it++);
	}

	// removeGroup and addGroup replace the group table: the group was reloaded or saved;
	// in another scene the same group name and db_id are other shapes
	bool sceneChanged = sceneId != _SceneId;
	bool changed = sceneChanged || tables != _GroupTables;
	for (std::map<std::string, const void *>::const_iterator it = _GroupTables.begin(); it != _GroupTables.end(); ++it)
	{
		std::map<std::string, const void *>::const_iterator now = tables.find(it->first);
		if (sceneChanged || now == tables.end() || now->second != it->second)
			groupReloaded(it->first);
	}
	_GroupTables.swap(tables);
	_SceneId = sceneId;
	// Ark may add the shapes after their group table
	bool shapesChanged = _ShapeIds != oldShapeIds || _MissingShapes != oldMissingShapes;
	if ((changed || shapesChanged) && !_Links.empty())
		resolveLinks();
	return changed || shapesChanged;
}

// db_ids are given again from the highest one still present (sceneedit.lua addFromDb), so after a reload
// an old undo entry could hit a new shape.
void CWorldBuilder::dropEdits(TObjectType type, const std::string &group)
{
	std::vector<CEdit> *stacks[2] = { &_Undo, &_Redo };
	for (uint s = 0; s < 2; ++s)
	{
		std::vector<CEdit> &stack = *stacks[s];
		for (sint i = (sint)stack.size() - 1; i >= 0; --i)
		{
			// the other objects of an edit keep their undo
			CEdit &edit = stack[i];
			for (sint k = (sint)edit.Objects.size() - 1; k >= 0; --k)
			{
				if (edit.Objects[k].Type != type || (!group.empty() && edit.Objects[k].Group != group))
					continue;
				edit.Objects.erase(edit.Objects.begin() + k);
				if (edit.Kind == CEdit::Transform)
				{
					edit.Before.erase(edit.Before.begin() + k);
					edit.After.erase(edit.After.begin() + k);
				}
				else
				{
					edit.Records.erase(edit.Records.begin() + k);
				}
			}
			if (edit.Objects.empty())
				stack.erase(stack.begin() + i);
		}
	}
}

void CWorldBuilder::groupReloaded(const std::string &group)
{
	dropEdits(SceneShape, group);
	for (sint i = (sint)_Selection.size() - 1; i >= 0; --i)
	{
		if (_Selection[i].Type != SceneShape || _Selection[i].Group != group)
			continue;
		_Selection.erase(_Selection.begin() + i);
		// a drag goes on with the other objects
		if (i < (sint)_DragStart.size())
			_DragStart.erase(_DragStart.begin() + i);
	}
}

/** A link holds while both ends are the same shape at the same place as when it was made. An end that is not
  * loaded (group not in edit, .ig not streamed in) keeps the link pending; a loaded end that differs drops it,
  * so a replacement shape that got the same db_id and file elsewhere is not moved.
  */
void CWorldBuilder::resolveLinks()
{
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	bool dropped = false;
	for (std::map<CObjectId, CLink>::iterator it = _Links.begin(); it != _Links.end(); )
	{
		CLink &link = it->second;
		// changed decor has a transform also while its .ig is not loaded, but no shape name
		CObjectRef childRef = resolve(igs, it->first);
		CObjectRef parentRef = resolve(igs, link.Parent);
		CTransform child, parent;
		if (childRef.Instance.empty() || parentRef.Instance.empty() || !getTransform(childRef, child) || !getTransform(parentRef, parent))
		{
			link.Pending = true;
			++it;
			continue;
		}
		if (childRef.Instance.getShapeName() != link.Shape || parentRef.Instance.getShapeName() != link.ParentShape ||
			(child.Pos - link.Pos).norm() > PositionMatch || (parent.Pos - link.ParentPos).norm() > PositionMatch)
		{
			_Links.erase(it++);
			dropped = true;
			continue;
		}
		if (link.Pending)
		{
			link.Offset = parent.getMatrix().inverted() * child.getMatrix();
			link.Pending = false;
		}
		++it;
	}
	if (dropped)
		saveLinks();
}

void CWorldBuilder::clearShapes()
{
	cancelDrag();
	// the SceneEditor tables keep the runtime ids of the removed instances, and new shapes take these ids
	// again: a group is loaded again only once the scene editor replaces its table
	// other accounts never edit, so they are spared the reads that drop stale tables (update)
	if (isAllowed())
	{
		readSceneEditor();
		for (std::map<std::string, const void *>::const_iterator it = _GroupTables.begin(); it != _GroupTables.end(); ++it)
			_StaleGroupTables.insert(it->second);
	}
	_ShapeIds.clear();
	_ShapeIdx.clear();
	_MissingShapes.clear();
	// decor ids are per continent and shapes are reloaded with the next scene
	_Selection.clear();
	_Undo.clear();
	_Redo.clear();
	_VillageIGCount = 0;
	_VillageIGSum = 0;
}

void CWorldBuilder::addedShapes(const std::vector<uint32> &shapeIdx)
{
	readSceneEditor();
	CEdit edit;
	edit.Kind = CEdit::Add;
	_Selection.clear();
	for (uint i = 0; i < shapeIdx.size(); ++i)
	{
		std::map<uint32, CObjectId>::const_iterator it = _ShapeIds.find(shapeIdx[i]);
		if (it == _ShapeIds.end())
			continue;
		edit.Objects.push_back(it->second);
		edit.Records.push_back(std::string());
		_Selection.push_back(it->second);
	}
	if (!edit.Objects.empty())
		pushEdit(edit);
	onChange();
}

bool CWorldBuilder::isGroupStale(const std::string &group) const
{
	std::map<std::string, const void *>::const_iterator it = _GroupTables.find(group);
	return it != _GroupTables.end() && _StaleGroupTables.count(it->second) != 0;
}

bool CWorldBuilder::hasMissingShapes() const
{
	return !_MissingShapes.empty();
}

bool CWorldBuilder::getPlacePos(CVector &dest) const
{
	uint32 w, h;
	R2::CTool::getScreenSize(w, h);
	return raySurface((sint32)w / 2, (sint32)h / 2, dest);
}

bool CWorldBuilder::getPointerPlacePos(CVector &dest) const
{
	sint32 x, y;
	R2::CTool::getMousePos(x, y);
	return raySurface(x, y, dest);
}

// The scene editor moves a shape with the pointer through an onDraw script on one of its windows (sceneedit.lua
// add, move, rotate, scale; Ark's shape list), which waits for the next click.
static bool isSceneEditorMoving()
{
	static const char *windows[] = { "ui:interface:ark_scene_editor", "ui:interface:arkpowo_preview_shape" };
	for (uint i = 0; i < sizeofarray(windows); ++i)
	{
		CInterfaceGroup *window = dynamic_cast<CInterfaceGroup *>(CWidgetManager::getInstance()->getElementFromId(windows[i]));
		// the script only runs while its window is shown: a window closed during a move ends it
		if (window && window->getActive() && !window->getLuaScriptOnDraw().empty())
			return true;
	}
	return false;
}

// Group table of the scene editor group in edit, NULL when none is.
static const void *getEditGroupTable()
{
	CLuaState *lua = CLuaManager::getInstance().getLuaState();
	if (!lua)
		return NULL;
	CLuaStackRestorer restorer(lua, lua->getTop());
	CLuaObject sceneEditor = getLuaGlobal(*lua, "SceneEditor");
	if (!sceneEditor.isTable() || !sceneEditor["Groups"].isTable())
		return NULL;
	CLuaObject groups = sceneEditor["Groups"];
	ENUM_LUA_TABLE(groups, it)
	{
		CLuaObject group = it.nextValue();
		if (group.isTable() && isGroupInEdit(group))
			return group.toPointer();
	}
	return NULL;
}

void CWorldBuilder::setGroupVisible(const std::string &group, bool visible)
{
	if (visible)
		_HiddenGroups.erase(group);
	else
		_HiddenGroups.insert(group);
	for (std::map<uint32, CObjectId>::const_iterator it = _ShapeIds.begin(); it != _ShapeIds.end(); ++it)
	{
		if (it->second.Group != group)
			continue;
		UInstance inst = EntitiesMngr.getInstance(it->first);
		if (inst.empty())
			continue;
		if (visible)
			inst.show();
		else
			inst.hide();
	}
	// decor layers are the .ig files
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	for (uint i = 0; i < igs.size(); ++i)
	{
		if (igs[i].Name == group)
			updateDecorLayer(igs[i]);
	}
	onChange();
}

// A frozen instance is out of the HRC traversal, which applies a visibility change (CTransform::update), so the
// instance is shown or hidden on the scene root and frozen again, as restoreDecor does.
void CWorldBuilder::updateDecorLayer(const CDecorIG &ig) const
{
	for (uint k = 0; k < ig.IG->getNumInstance(); ++k)
	{
		if (ig.IG->getInstance(k).empty())
			continue;
		CObjectId id(Decor, ig.Name, ig.Place, k);
		// the door manager moves door parts: only their visibility follows the layer
		if (getDoorManager().isDoorInstance(ig.IG, k))
		{
			showDecor(ig.IG, k, !_HiddenGroups.count(id.Group));
			continue;
		}
		const CDecorChange *change = findDecorChange(id);
		if (change)
			applyDecorChange(ig.IG, id, *change);
		else
			restoreDecor(ig.IG, id);
	}
}

// ***************************************************************************
// decor
// ***************************************************************************

static std::string decorIGName(const std::string &fileName)
{
	return toLowerAscii(CFile::getFilenameWithoutExtension(fileName)) + ".ig";
}

/// Landscape igs added to the scene and the village igs of the continent.
void CWorldBuilder::getDecorIGs(std::vector<CDecorIG> &dest) const
{
	dest.clear();
	std::vector<std::pair<UInstanceGroup *, std::string> > all, igs;
	LandscapeIGManager.getAllIGWithNames(all);
	for (uint i = 0; i < all.size(); ++i)
	{
		if (all[i].first && LandscapeIGManager.isIGAddedToScene(CFile::getFilenameWithoutExtension(all[i].second)))
			igs.push_back(all[i]);
	}
	if (ContinentMngr.cur())
		ContinentMngr.cur()->getIGsWithNames(igs);
	for (uint i = 0; i < igs.size(); ++i)
	{
		CDecorIG ig;
		ig.IG = igs[i].first;
		ig.Name = decorIGName(igs[i].second);
		ig.Place = ig.IG->getPos();
		dest.push_back(ig);
	}
}

UInstanceGroup *CWorldBuilder::findIG(const std::vector<CDecorIG> &igs, const CObjectId &id)
{
	for (uint i = 0; i < igs.size(); ++i)
	{
		if (igs[i].Name == id.Group && CObjectId(Decor, igs[i].Name, igs[i].Place, id.Index) == id)
			return igs[i].IG;
	}
	return NULL;
}

CWorldBuilder::CObjectRef CWorldBuilder::resolve(const CObjectId &id) const
{
	std::vector<CDecorIG> igs;
	if (id.Type == Decor)
		getDecorIGs(igs);
	return resolve(igs, id);
}

CWorldBuilder::CObjectRef CWorldBuilder::resolve(const std::vector<CDecorIG> &igs, const CObjectId &id) const
{
	CObjectRef ref;
	ref.Id = id;
	ref.IG = NULL;
	if (id.Type == SceneShape)
	{
		sint32 idx = getShapeIdx(id);
		if (idx >= 0)
			ref.Instance = EntitiesMngr.getInstance((uint32)idx);
		return ref;
	}
	ref.IG = findIG(igs, id);
	if (ref.IG && id.Index < ref.IG->getNumInstance())
		ref.Instance = ref.IG->getInstance(id.Index);
	return ref;
}

sint32 CWorldBuilder::getShapeIdx(const CObjectId &id) const
{
	std::map<CObjectId, uint32>::const_iterator it = _ShapeIdx.find(id);
	return it == _ShapeIdx.end() ? -1 : (sint32)it->second;
}

// World matrix of an ig instance as the .ig places it: root of the ig, then the parent instances.
static CMatrix getDecorOriginalMatrix(UInstanceGroup *ig, sint32 index)
{
	CMatrix m;
	if (index < 0)
	{
		m.identity();
		m.setRot(ig->getRotQuat());
		m.setPos(ig->getPos());
		return m;
	}
	ig->getInstanceMatrix((uint)index, m);
	return getDecorOriginalMatrix(ig, ig->getInstanceParent((uint)index)) * m;
}

static bool getDecorOriginal(UInstanceGroup *ig, uint index, CWorldBuilder::CTransform &dest)
{
	if (!ig || index >= ig->getNumInstance())
		return false;
	dest = decompose(getDecorOriginalMatrix(ig, (sint32)index));
	return true;
}

/** Once the .ig is loaded its transform is the original, and the action is computed again.
  * A patched .ig may hold another object at the index, also an equal one at another place; the change then
  * waits in the list untouched.
  */
bool CWorldBuilder::matchDecor(UInstanceGroup *ig, uint index, CDecorChange &change)
{
	CTransform original;
	change.Unmatched = index >= ig->getNumInstance() || ig->getShapeName(index) != change.Shape || !getDecorOriginal(ig, index, original) ||
		(original.Pos - change.Original.Pos).norm() > PositionMatch;
	if (change.Unmatched)
		return false;
	change.Original = original;
	change.LoadedAction.clear();
	return true;
}

bool CWorldBuilder::getTransform(const CObjectId &id, CTransform &dest) const
{
	return getTransform(resolve(id), dest);
}

bool CWorldBuilder::getTransform(const CObjectRef &object, CTransform &dest) const
{
	if (object.Id.Type == SceneShape)
	{
		// the NL3D getters are not const
		UInstance inst = object.Instance;
		if (inst.empty())
			return false;
		dest.Pos = inst.getPos();
		dest.Rot = fromEulerZXY(inst.getRotEuler());
		dest.Scale = inst.getScale();
		return true;
	}
	const CDecorChange *change = findDecorChange(object.Id);
	if (change)
	{
		dest = change->Current;
		return true;
	}
	return getDecorOriginal(object.IG, object.Id.Index, dest);
}

// ig instances are frozen after addToScene (scene_group.cpp addToScene). Freezing unlinks an instance from its
// parent, and unfreezing links it to the scene root (transform.cpp unfreezeHRC), while an instance added this
// frame is still linked to its parent: on the root, its matrix is the world matrix in both cases.
static void setDecorWorldMatrix(UInstance inst, const CMatrix &world)
{
	inst.unfreezeHRC();
	inst.parent(UTransform());
	inst.setTransformMode(UTransformable::DirectMatrix);
	inst.setMatrix(world);
}

void CWorldBuilder::applyDecorChange(UInstanceGroup *ig, const CObjectId &id, const CDecorChange &change) const
{
	if (!ig || id.Index >= ig->getNumInstance())
		return;
	UInstance inst = ig->getInstance(id.Index);
	if (inst.empty())
		return;
	setDecorWorldMatrix(inst, change.Current.getMatrix());
	showDecor(ig, id.Index, !change.Removed && !_HiddenGroups.count(id.Group));
}

// an instance the .ig adds hidden stays hidden
void CWorldBuilder::showDecor(UInstanceGroup *ig, uint index, bool show)
{
	UInstance inst = ig->getInstance(index);
	if (show && ig->getInstanceVisible(index))
		inst.show();
	else
		inst.hide();
}

void CWorldBuilder::restoreDecor(UInstanceGroup *ig, const CObjectId &id) const
{
	UInstance inst = ig->getInstance(id.Index);
	if (inst.empty())
		return;
	// frozen again where the .ig places it, as after CInstanceGroup::addToScene
	setDecorWorldMatrix(inst, getDecorOriginalMatrix(ig, (sint32)id.Index));
	showDecor(ig, id.Index, !_HiddenGroups.count(id.Group));
	inst.freezeHRC();
}

void CWorldBuilder::applyDecorPreviews(bool apply)
{
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	TDecorChanges &changes = getContinentDecorChanges();
	for (TDecorChanges::iterator it = changes.begin(); it != changes.end(); ++it)
	{
		const CObjectId &id = it->first;
		UInstanceGroup *ig = findIG(igs, id);
		if (!ig || !matchDecor(ig, id.Index, it->second))
			continue;
		if (apply)
			applyDecorChange(ig, id, it->second);
		else
			restoreDecor(ig, id);
	}
}

class CVillageIGSignature : public IIGEnum
{
public:
	uint	Count;
	size_t	Sum;
	CVillageIGSignature() : Count(0), Sum(0) {}
	virtual bool enumIG(UInstanceGroup *ig)
	{
		++Count;
		Sum += (size_t)ig;
		return true;
	}
};

// Village igs are created and deleted when they stream, so a changed pointer set means one was added.
// An ig added this frame is not rendered yet: its instances are still linked to their parents and not frozen
// (CInstanceGroup::addToScene) until the scene traversals freeze them. So previews and hidden layers wait a frame.
void CWorldBuilder::updateStreamedIGs()
{
	if (!ContinentMngr.cur())
		return;
	CVillageIGSignature signature;
	ContinentMngr.cur()->enumIGs(&signature);
	bool villagesChanged = signature.Count != _VillageIGCount || signature.Sum != _VillageIGSum;
	_VillageIGCount = signature.Count;
	_VillageIGSum = signature.Sum;
	bool streamed = _IGStreamed;
	_IGStreamed = villagesChanged || _IGAdded;
	_IGAdded = false;
	if (!streamed)
		return;
	if (findContinentDecorChanges())
		applyDecorPreviews(true);
	// addToScene shows every instance, also those of a hidden layer
	if (!_HiddenGroups.empty())
	{
		std::vector<CDecorIG> igs;
		getDecorIGs(igs);
		for (uint i = 0; i < igs.size(); ++i)
		{
			if (_HiddenGroups.count(igs[i].Name))
				updateDecorLayer(igs[i]);
		}
	}
	if (!_Links.empty())
		resolveLinks();
}

void CWorldBuilder::instanceGroupAdded(UInstanceGroup * /* ig */)
{
	if (_Active)
		_IGAdded = true;
}

CWorldBuilder::TDecorChanges &CWorldBuilder::getContinentDecorChanges()
{
	return _DecorChanges[currentContinent()];
}

const CWorldBuilder::TDecorChanges *CWorldBuilder::findContinentDecorChanges() const
{
	std::map<std::string, TDecorChanges>::const_iterator it = _DecorChanges.find(currentContinent());
	return it == _DecorChanges.end() || it->second.empty() ? NULL : &it->second;
}

const CWorldBuilder::CDecorChange *CWorldBuilder::findDecorChange(const CObjectId &id) const
{
	const TDecorChanges *changes = findContinentDecorChanges();
	if (!changes)
		return NULL;
	TDecorChanges::const_iterator it = changes->find(id);
	return it == changes->end() || it->second.Unmatched ? NULL : &it->second;
}

CWorldBuilder::CDecorChange *CWorldBuilder::getDecorChange(const std::vector<CDecorIG> &igs, const CObjectId &id)
{
	TDecorChanges &changes = getContinentDecorChanges();
	TDecorChanges::iterator it = changes.find(id);
	if (it != changes.end() && !it->second.Unmatched)
		return &it->second;

	// an unmatched row is for an object the patch moved elsewhere; an edit of the object now at the index replaces it
	UInstanceGroup *ig = findIG(igs, id);
	CDecorChange change;
	if (!getDecorOriginal(ig, id.Index, change.Original))
		return NULL;
	change.Shape = ig->getShapeName(id.Index);
	change.Current = change.Original;
	CDecorChange &dest = changes[id];
	dest = change;
	return &dest;
}

bool CWorldBuilder::setTransform(const std::vector<CDecorIG> &igs, const CObjectId &id, const CTransform &transform)
{
	if (id.Type == SceneShape)
	{
		sint32 idx = getShapeIdx(id);
		if (idx < 0)
			return false;
		UInstance inst = EntitiesMngr.getInstance((uint32)idx);
		if (inst.empty())
			return false;
		CVector rotBefore = inst.getRotEuler();
		CVector rot = toEulerZXY(transform.Rot);
		EntitiesMngr.setInstancePos((uint32)idx, transform.Pos);
		EntitiesMngr.setInstanceRot((uint32)idx, rot);
		inst.setScale(transform.Scale);

		// the collision is a separate primitive with only a heading: it turns with the heading of the shape
		float turn = getHeading(rot) - getHeading(rotBefore);
		if (fabs(turn) > AngleMatch && EntitiesMngr.getInstanceColScale((uint32)idx) != CVector::Null)
		{
			CVector colPos = EntitiesMngr.getInstanceColPos((uint32)idx);
			float c = cosf(turn), s = sinf(turn);
			CVector turned(colPos.x * c - colPos.y * s, colPos.x * s + colPos.y * c, colPos.z);
			std::vector<std::string> keys, values;
			keys.push_back("col pos x");
			values.push_back(toString("%.3f", transform.Pos.x + turned.x));
			keys.push_back("col pos y");
			values.push_back(toString("%.3f", transform.Pos.y + turned.y));
			keys.push_back("col orientation");
			values.push_back(toString("%.4f", EntitiesMngr.getInstanceColOrient((uint32)idx) + turn));
			EntitiesMngr.setupInstance((uint32)idx, keys, values);
		}
		setShapeCluster(inst, transform.Pos);
		return true;
	}
	CDecorChange *change = getDecorChange(igs, id);
	if (!change)
		return false;
	change->Current = transform;
	applyDecorChange(findIG(igs, id), id, *change);
	return true;
}

bool CWorldBuilder::setTransformWithChildren(const std::vector<CDecorIG> &igs, const CObjectId &id, const CTransform &transform,
	const std::vector<CObjectId> &moved)
{
	if (!setTransform(igs, id, transform))
		return false;
	CMatrix parent = transform.getMatrix();
	for (std::map<CObjectId, CLink>::iterator it = _Links.begin(); it != _Links.end(); ++it)
	{
		if (!(it->second.Parent == id))
			continue;
		it->second.ParentPos = transform.Pos;
		// a child that is not loaded cannot follow; its link is matched again from the new place
		if (it->second.Pending || std::find(moved.begin(), moved.end(), it->first) != moved.end())
			continue;
		// a child whose .ig streamed out without a change stays where the link knows it
		CTransform child = decompose(parent * it->second.Offset);
		if (!setTransformWithChildren(igs, it->first, child, moved))
			continue;
		it->second.Pos = child.Pos;
	}
	std::map<CObjectId, CLink>::iterator self = _Links.find(id);
	if (self != _Links.end())
		self->second.Pos = transform.Pos;
	return true;
}

void CWorldBuilder::setDecorRemoved(const std::vector<CDecorIG> &igs, const CObjectId &id, bool removed)
{
	CDecorChange *change = getDecorChange(igs, id);
	if (!change)
		return;
	change->Removed = removed;
	applyDecorChange(findIG(igs, id), id, *change);
}

bool CWorldBuilder::getWorldBox(const CObjectId &id, CMatrix &boxMatrix) const
{
	return getWorldBox(resolve(id), boxMatrix);
}

bool CWorldBuilder::getWorldBox(const CObjectRef &object, CMatrix &boxMatrix) const
{
	CTransform t;
	UInstance inst = object.Instance;
	if (inst.empty() || !getTransform(object, t))
		return false;
	CAABBox bbox;
	inst.getShapeAABBox(bbox);
	CVector half = bbox.getHalfSize();
	// shapes without a bounding box get the half meter box the scene editor uses for them; a flat shape gets some
	// thickness, its box could not be inverted for picking
	if (half == CVector::Null)
		half.set(0.5f, 0.5f, 0.5f);
	if (half.x == 0.f)
		half.x = FlatBoxHalfSize;
	if (half.y == 0.f)
		half.y = FlatBoxHalfSize;
	if (half.z == 0.f)
		half.z = FlatBoxHalfSize;
	// a scene shape is on the scene root: its matrix is its world matrix, with the pivot the transform leaves out
	boxMatrix = object.Id.Type == SceneShape ? inst.getMatrix() : t.getMatrix();
	boxMatrix.translate(bbox.getCenter());
	boxMatrix.scale(half);
	return true;
}

std::string CWorldBuilder::getShapeName(const CObjectId &id) const
{
	UInstance inst = resolve(id).Instance;
	if (inst.empty())
		return std::string();
	return inst.getShapeName();
}

bool CWorldBuilder::isSelected(const CObjectId &id) const
{
	return std::find(_Selection.begin(), _Selection.end(), id) != _Selection.end();
}

void CWorldBuilder::onChange()
{
	callWorldBuilderLua("refresh");
}

// ***************************************************************************
// selection and outliner data
// ***************************************************************************

void CWorldBuilder::select(const CObjectId &object, bool add)
{
	// the windows know the scene shapes of the scene open now only
	CObjectId id = object;
	if (id.Type == SceneShape)
		id.Scene = _SceneId;
	if (!add)
		_Selection.clear();
	std::vector<CObjectId>::iterator it = std::find(_Selection.begin(), _Selection.end(), id);
	if (it != _Selection.end())
		_Selection.erase(it);
	else
		_Selection.push_back(id);
	onChange();
}

void CWorldBuilder::getSelection(std::vector<CObjectInfo> &dest) const
{
	dest.clear();
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CObjectInfo info;
		info.Id = _Selection[i];
		if (!getTransform(info.Id, info.Transform))
			continue;
		info.Shape = getShapeName(info.Id);
		const CDecorChange *change = findDecorChange(info.Id);
		info.Removed = change && change->Removed;
		if (info.Shape.empty() && change)
			info.Shape = change->Shape;
		dest.push_back(info);
	}
}

/// The editable scene shapes and the changed decor; unchanged decor is reached by picking.
void CWorldBuilder::getObjects(std::vector<CObjectInfo> &dest) const
{
	dest.clear();
	for (std::map<CObjectId, uint32>::const_iterator it = _ShapeIdx.begin(); it != _ShapeIdx.end(); ++it)
	{
		CObjectInfo info;
		info.Id = it->first;
		info.Removed = false;
		if (!getTransform(info.Id, info.Transform))
			continue;
		info.Shape = getShapeName(info.Id);
		dest.push_back(info);
	}
	for (std::set<CObjectId>::const_iterator it = _MissingShapes.begin(); it != _MissingShapes.end(); ++it)
	{
		CObjectInfo info;
		info.Id = *it;
		info.Removed = true;
		info.Transform.Pos = CVector::Null;
		info.Transform.Scale = CVector::Null;
		dest.push_back(info);
	}
	const TDecorChanges *changes = findContinentDecorChanges();
	if (!changes)
		return;
	for (TDecorChanges::const_iterator it = changes->begin(); it != changes->end(); ++it)
	{
		// its id now names another object
		if (it->second.Unmatched)
			continue;
		CObjectInfo info;
		info.Id = it->first;
		info.Shape = it->second.Shape;
		info.Transform = it->second.Current;
		info.Removed = it->second.Removed;
		dest.push_back(info);
	}
}

// ***************************************************************************
// picking
// ***************************************************************************

// Every visible object with its instance resolved once: a continent holds thousands of decor instances.
void CWorldBuilder::getCandidates(std::vector<CObjectRef> &dest) const
{
	dest.clear();
	CObjectRef ref;
	ref.IG = NULL;
	for (std::map<CObjectId, uint32>::const_iterator it = _ShapeIdx.begin(); it != _ShapeIdx.end(); ++it)
	{
		if (_HiddenGroups.count(it->first.Group))
			continue;
		ref.Id = it->first;
		ref.Instance = EntitiesMngr.getInstance(it->second);
		dest.push_back(ref);
	}
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	for (uint i = 0; i < igs.size(); ++i)
	{
		if (_HiddenGroups.count(igs[i].Name))
			continue;
		ref.IG = igs[i].IG;
		for (uint k = 0; k < igs[i].IG->getNumInstance(); ++k)
		{
			// the door manager sets the matrix of door parts while they open and close; an instance the .ig does
			// not create or adds hidden is nothing to pick
			ref.Instance = igs[i].IG->getInstance(k);
			if (ref.Instance.empty() || !igs[i].IG->getInstanceVisible(k) || getDoorManager().isDoorInstance(igs[i].IG, k))
				continue;
			ref.Id = CObjectId(Decor, igs[i].Name, igs[i].Place, k);
			dest.push_back(ref);
		}
	}
}

/** The camera collision meshes and the landscape give the surface under the pointer. Mesh-based instances
  * are tested exactly where NeL supports it (R2 does the same, displayer_visual_shape.cpp); otherwise the object
  * is the one whose box holds the mesh hit, so an arch opening shows what is behind it. Scene shapes have no
  * camera collision mesh and are taken by their box in front of the surface.
  */
bool CWorldBuilder::pickObject(sint32 x, sint32 y, CObjectId &dest) const
{
	R2::CTool::CWorldViewRay ray;
	float farDist;
	if (!viewRay(x, y, ray, &farDist))
		return false;

	CVector hit = CVector::Null;
	bool meshHit = false;
	float surface = R2::CTool::raytraceGround(ray.Origin, ray.Origin + ray.Dir * farDist, hit, &meshHit) ? (hit - ray.Origin).norm() : FLT_MAX;

	std::vector<CObjectRef> candidates;
	getCandidates(candidates);
	float best = FLT_MAX;
	float bestVolume = FLT_MAX;
	CMatrix box;
	float entry;
	for (uint i = 0; i < candidates.size(); ++i)
	{
		const CObjectId &id = candidates[i].Id;
		if (!getWorldBox(candidates[i], box) || !rayBox(box, ray.Origin, ray.Dir, entry))
			continue;
		float dist;
		UInstance inst = candidates[i].Instance;
		float dist2D, distZ;
		if (inst.supportFastIntersect() && inst.fastIntersect(ray.Origin, ray.Dir, dist2D, distZ, false))
		{
			// an exact hit behind the ground or another mesh is hidden
			if (dist2D != 0.f || distZ > surface + BoxHitMargin)
				continue;
			dist = distZ;
		}
		// the camera collision mesh of changed decor stays at the .ig place
		else if (id.Type == SceneShape || !meshHit || findDecorChange(id))
		{
			if (entry > surface)
				continue;
			dist = entry;
		}
		else
		{
			if (!boxContains(box, hit))
				continue;
			// of nested boxes around the hit, the smallest is the object hit
			CVector i0, j0, k0;
			box.getRot(i0, j0, k0);
			float volume = i0.norm() * j0.norm() * k0.norm();
			if (volume >= bestVolume && surface >= best)
				continue;
			bestVolume = volume;
			dist = surface;
		}
		if (dist <= best)
		{
			best = dist;
			dest = id;
		}
	}
	return best != FLT_MAX;
}

void CWorldBuilder::boxSelect(sint32 x0, sint32 y0, sint32 x1, sint32 y1, bool add)
{
	if (!add)
		_Selection.clear();
	if (x0 > x1) std::swap(x0, x1);
	if (y0 > y1) std::swap(y0, y1);

	CScreenProjection proj;
	std::vector<CObjectRef> candidates;
	getCandidates(candidates);
	for (uint i = 0; i < candidates.size(); ++i)
	{
		CTransform t;
		CVector screen;
		if (!getTransform(candidates[i], t) || !proj.project(t.Pos, screen))
			continue;
		if (screen.x >= x0 && screen.x <= x1 && screen.y >= y0 && screen.y <= y1 && !isSelected(candidates[i].Id))
			_Selection.push_back(candidates[i].Id);
	}
	onChange();
}

// the selection and the linked children that move with it
bool CWorldBuilder::movesWithSelection(const CObjectId &id) const
{
	if (isSelected(id))
		return true;
	std::map<CObjectId, CLink>::const_iterator link = _Links.find(id);
	return link != _Links.end() && !link->second.Pending && movesWithSelection(link->second.Parent);
}

// a removed decor object stays pickable, to restore it, but is nothing to snap to
bool CWorldBuilder::isDecorRemoved(const CObjectId &id) const
{
	const CDecorChange *change = findDecorChange(id);
	return change && change->Removed;
}

/** Nearest hit closer than dist with the objects the camera collision does not know at their place: placed
  * scene shapes have no collision mesh, and a moved decor object's mesh stays where the .ig puts it. What moves
  * with a dragged selection is left out, so a free move does not climb on itself. Decor without a fast intersect
  * is skipped: its box is no surface to stand on.
  */
bool CWorldBuilder::rayObjects(const std::vector<CDecorIG> &igs, const CVector &origin, const CVector &dir, float &dist) const
{
	std::vector<CObjectId> ids;
	for (std::map<CObjectId, uint32>::const_iterator it = _ShapeIdx.begin(); it != _ShapeIdx.end(); ++it)
		ids.push_back(it->first);
	const TDecorChanges *changes = findContinentDecorChanges();
	if (changes)
	{
		for (TDecorChanges::const_iterator it = changes->begin(); it != changes->end(); ++it)
		{
			if (!it->second.Removed && !it->second.Unmatched)
				ids.push_back(it->first);
		}
	}
	bool found = false;
	for (uint i = 0; i < ids.size(); ++i)
	{
		CObjectRef object = resolve(igs, ids[i]);
		CMatrix box;
		float entry, hit, dist2D;
		if (object.Instance.empty() || _HiddenGroups.count(ids[i].Group) || (_Drag == GizmoDrag && movesWithSelection(ids[i])) ||
			!getWorldBox(object, box) || !rayBox(box, origin, dir, entry) || entry >= dist)
			continue;
		if (object.Instance.supportFastIntersect())
		{
			if (!object.Instance.fastIntersect(origin, dir, dist2D, hit, false) || dist2D != 0.f)
				continue;
		}
		else if (ids[i].Type == SceneShape)
		{
			hit = entry;
		}
		else
		{
			continue;
		}
		if (hit < dist)
		{
			dist = hit;
			found = true;
		}
	}
	return found;
}

bool CWorldBuilder::raySurface(sint32 x, sint32 y, CVector &pos, CVector *normal, bool *onObject) const
{
	if (onObject)
		*onObject = false;
	CVector hits[3];
	const sint32 dx[3] = { 0, NormalSamplePixels, 0 };
	const sint32 dy[3] = { 0, 0, NormalSamplePixels };
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	CVector dir;
	bool sides = true;
	// the rays beside the pointer only measure the normal
	uint rays = normal ? 3 : 1;
	for (uint i = 0; i < rays; ++i)
	{
		R2::CTool::CWorldViewRay ray;
		float farDist = 0.f;
		bool rayValid = viewRay(x + dx[i], y + dy[i], ray, &farDist);
		bool meshHit = false;
		bool hit = rayValid && R2::CTool::raytraceGround(ray.Origin, ray.Origin + ray.Dir * farDist, hits[i], &meshHit);
		if (i == 0 && onObject)
			*onObject = meshHit;
		float dist = hit ? (hits[i] - ray.Origin).norm() : farDist;
		if (rayValid && rayObjects(igs, ray.Origin, ray.Dir, dist))
		{
			hits[i] = ray.Origin + ray.Dir * dist;
			hit = true;
			if (i == 0 && onObject)
				*onObject = true;
		}
		// at an edge a side ray may see the sky: the place stays, the normal is up
		if (i == 0 && !hit)
			return false;
		if (i == 0)
			dir = ray.Dir;
		sides = sides && hit;
	}
	pos = hits[0];
	if (!normal)
		return true;
	*normal = sides ? (hits[1] - hits[0]) ^ (hits[2] - hits[0]) : CVector::K;
	if (normal->norm() == 0.f)
		*normal = CVector::K;
	normal->normalize();
	if (*normal * dir > 0.f)
		*normal = -*normal;
	return true;
}

// the pivots and box face centers of the objects that stay in place during a drag
void CWorldBuilder::getSnapPoints(std::vector<CVector> &dest) const
{
	dest.clear();
	std::vector<CObjectRef> candidates;
	getCandidates(candidates);
	static const CVector faces[6] = { CVector::I, -CVector::I, CVector::J, -CVector::J, CVector::K, -CVector::K };
	for (uint i = 0; i < candidates.size(); ++i)
	{
		CMatrix box;
		CTransform t;
		if (movesWithSelection(candidates[i].Id) || isDecorRemoved(candidates[i].Id) || !getWorldBox(candidates[i], box) || !getTransform(candidates[i], t))
			continue;
		dest.push_back(t.Pos);
		for (uint f = 0; f < 6; ++f)
			dest.push_back(box * faces[f]);
	}
}

bool CWorldBuilder::snapToObject(sint32 x, sint32 y, CVector &dest) const
{
	CScreenProjection proj;
	float best = ObjectSnapPixels;
	bool found = false;
	for (uint i = 0; i < _SnapPoints.size(); ++i)
	{
		CVector screen;
		if (!proj.project(_SnapPoints[i], screen))
			continue;
		float d = CVector2f(screen.x - x, screen.y - y).norm();
		if (d < best)
		{
			best = d;
			dest = _SnapPoints[i];
			found = true;
		}
	}
	return found;
}

/** The scene's own copy of a shape has its vertex buffer in the driver, where it cannot be read back
  * (UShape::getMeshTriangles): a private copy is read from the file, as for the hat clip (hairstyle_hat_clip.cpp).
  */
const std::vector<CVector> &CWorldBuilder::getShapeVertices(const std::string &shape)
{
	std::map<std::string, std::vector<CVector> >::iterator it = _ShapeVertices.find(shape);
	if (it != _ShapeVertices.end())
		return it->second;
	std::vector<CVector> &vertices = _ShapeVertices[shape];
	std::string path = CPath::lookup(toLowerAscii(shape), false, false);
	CIFile file;
	if (path.empty() || !file.open(path))
		return vertices;
	CShapeStream stream;
	file.serial(stream);
	file.close();
	IShape *copy = stream.getShapePointer();
	if (!copy)
		return vertices;
	// a mesh, mrm or multi lod mesh; other shapes have no system geometry
	copy->buildSystemGeometry();
	CMeshBase *mesh = dynamic_cast<CMeshBase *>(copy);
	if (mesh)
	{
		vertices = mesh->getSystemGeometry().Vertices;
		std::sort(vertices.begin(), vertices.end());
		vertices.erase(std::unique(vertices.begin(), vertices.end()), vertices.end());
	}
	delete copy;
	return vertices;
}

static uint64 vertexCell(const CVector &pos, float size)
{
	// 21 bits per axis: cells of a few decimeters still cover any continent
	uint64 x = (uint64)(sint64)floor(pos.x / size) & 0x1FFFFF;
	uint64 y = (uint64)(sint64)floor(pos.y / size) & 0x1FFFFF;
	uint64 z = (uint64)(sint64)floor(pos.z / size) & 0x1FFFFF;
	return (x << 42) | (y << 21) | z;
}

void CWorldBuilder::startVertexSnap()
{
	// fixed for the drag, also when the camera flies meanwhile
	_VertexRadius = pixelSize(_DragGizmo.getPos()) * VertexPreviewPixels;
	std::vector<CObjectRef> candidates;
	getCandidates(candidates);
	for (uint i = 0; i < candidates.size(); ++i)
	{
		UInstance inst = candidates[i].Instance;
		if (movesWithSelection(candidates[i].Id) || isDecorRemoved(candidates[i].Id) || inst.empty())
			continue;
		// in the space of the target vertices: the world matrix holds the ig parents and the pivot
		CAABBox bbox;
		inst.getShapeAABBox(bbox);
		CMatrix box = inst.getLastWorldMatrixComputed();
		box.translate(bbox.getCenter());
		box.scale(bbox.getHalfSize());
		CVector i0, j0, k0;
		box.getRot(i0, j0, k0);
		CVector half(fabs(i0.x) + fabs(j0.x) + fabs(k0.x), fabs(i0.y) + fabs(j0.y) + fabs(k0.y), fabs(i0.z) + fabs(j0.z) + fabs(k0.z));
		CVertexTarget target;
		target.Id = candidates[i].Id;
		target.Min = box.getPos() - half;
		target.Max = box.getPos() + half;
		target.Loaded = false;
		_VertexTargets.push_back(target);
	}
}

bool CWorldBuilder::findVertexPair(const std::vector<CDecorIG> &igs, CVector &from, CVector &to)
{
	// the selection and the linked children moving with it are on the root once moved, so their local matrix is
	// their world matrix
	std::vector<CVector> dragged;
	CVector lo(FLT_MAX, FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	const std::vector<CObjectId> *moving[2] = { &_Selection, &_DragFollowers };
	for (uint s = 0; s < 2; ++s)
	for (uint i = 0; i < moving[s]->size(); ++i)
	{
		UInstance inst = resolve(igs, (*moving[s])[i]).Instance;
		if (inst.empty() || isDecorRemoved((*moving[s])[i]))
			continue;
		CMatrix m = inst.getMatrix();
		const std::vector<CVector> &vertices = getShapeVertices(inst.getShapeName());
		for (uint v = 0; v < vertices.size(); ++v)
		{
			dragged.push_back(m * vertices[v]);
			lo.minof(lo, dragged.back());
			hi.maxof(hi, dragged.back());
		}
	}
	if (dragged.empty())
		return false;
	CVector grow(_VertexRadius, _VertexRadius, _VertexRadius);
	lo -= grow;
	hi += grow;

	// a target's vertices are read when it first comes near; it does not move during the drag
	for (uint i = 0; i < _VertexTargets.size(); ++i)
	{
		CVertexTarget &target = _VertexTargets[i];
		if (target.Loaded || target.Max.x < lo.x || target.Min.x > hi.x || target.Max.y < lo.y || target.Min.y > hi.y ||
			target.Max.z < lo.z || target.Min.z > hi.z)
			continue;
		target.Loaded = true;
		UInstance inst = resolve(igs, target.Id).Instance;
		if (inst.empty())
			continue;
		// the parents of an ig instance and its pivot are in the world matrix, not in its local one
		CMatrix m = inst.getLastWorldMatrixComputed();
		const std::vector<CVector> &vertices = getShapeVertices(inst.getShapeName());
		for (uint v = 0; v < vertices.size(); ++v)
		{
			CVector pos = m * vertices[v];
			_VertexGrid[vertexCell(pos, _VertexRadius)].push_back(pos);
		}
	}

	float best = _VertexRadius * _VertexRadius;
	bool found = false;
	for (uint i = 0; i < dragged.size(); ++i)
	{
		for (sint dx = -1; dx <= 1; ++dx)
		for (sint dy = -1; dy <= 1; ++dy)
		for (sint dz = -1; dz <= 1; ++dz)
		{
			CVector cell = dragged[i] + CVector((float)dx, (float)dy, (float)dz) * _VertexRadius;
			TVertexGrid::const_iterator it = _VertexGrid.find(vertexCell(cell, _VertexRadius));
			if (it == _VertexGrid.end())
				continue;
			for (uint k = 0; k < it->second.size(); ++k)
			{
				float d = (it->second[k] - dragged[i]).sqrnorm();
				if (d < best)
				{
					best = d;
					from = dragged[i];
					to = it->second[k];
					found = true;
				}
			}
		}
	}
	return found;
}

// ***************************************************************************
// gizmo
// ***************************************************************************

bool CWorldBuilder::getGizmo(const std::vector<CDecorIG> &igs, CMatrix &gizmo, float &size) const
{
	// the last selected object is the pivot, as in common editors
	for (sint i = (sint)_Selection.size() - 1; i >= 0; --i)
	{
		CTransform t;
		if (!getTransform(resolve(igs, _Selection[i]), t))
			continue;
		gizmo.identity();
		gizmo.setPos(t.Pos);
		if (_LocalSpace || _GizmoMode == Scale)
			gizmo.setRot(t.Rot);
		size = (t.Pos - MainCam.getMatrix().getPos()).norm() * GizmoScreenRatio;
		return true;
	}
	return false;
}

static void getRingBasis(const CMatrix &gizmo, uint axis, CVector &u, CVector &v)
{
	CVector i, j, k;
	gizmo.getRot(i, j, k);
	if (axis == 0) { u = j; v = k; }
	else if (axis == 1) { u = k; v = i; }
	else { u = i; v = j; }
}

static CVector getAxis(const CMatrix &gizmo, uint axis)
{
	CVector i, j, k;
	gizmo.getRot(i, j, k);
	return axis == 0 ? i : (axis == 1 ? j : k);
}

sint CWorldBuilder::pickGizmoAxis(const std::vector<CDecorIG> &igs, sint32 x, sint32 y) const
{
	CMatrix gizmo;
	float size;
	if (!getGizmo(igs, gizmo, size))
		return -1;
	CScreenProjection proj;
	CVector origin;
	if (!proj.project(gizmo.getPos(), origin))
		return -1;

	float best = GizmoPickPixels;
	sint axis = -1;
	if (_GizmoMode != Rotate && CVector2f(origin.x - x, origin.y - y).norm() < best)
		return 3;
	for (uint a = 0; a < 3; ++a)
	{
		if (_GizmoMode == Rotate)
		{
			CVector u, v, prev;
			getRingBasis(gizmo, a, u, v);
			bool prevValid = false;
			for (uint s = 0; s <= GizmoRingSegments; ++s)
			{
				float angle = 2.f * (float)Pi * s / GizmoRingSegments;
				CVector screen;
				bool valid = proj.project(gizmo.getPos() + (u * cosf(angle) + v * sinf(angle)) * size, screen);
				if (valid && prevValid)
				{
					float d = distToSegment((float)x, (float)y, prev, screen);
					if (d < best)
					{
						best = d;
						axis = a;
					}
				}
				prev = screen;
				prevValid = valid;
			}
		}
		else
		{
			CVector end;
			if (!proj.project(gizmo.getPos() + getAxis(gizmo, a) * size, end))
				continue;
			float d = distToSegment((float)x, (float)y, origin, end);
			if (d < best)
			{
				best = d;
				axis = a;
			}
		}
	}
	return axis;
}

// Parameter along the axis line of the point closest to the pointer ray.
bool CWorldBuilder::axisParam(const CVector &origin, const CVector &axis, sint32 x, sint32 y, float &param) const
{
	R2::CTool::CWorldViewRay ray;
	if (!viewRay(x, y, ray))
		return false;
	CVector w = origin - ray.Origin;
	float b = axis * ray.Dir;
	float denom = 1.f - b * b;
	if (fabs(denom) < 1e-6f)
		return false;
	param = (b * (ray.Dir * w) - (axis * w)) / denom;
	return true;
}

bool CWorldBuilder::screenAngle(const CVector &origin, sint32 x, sint32 y, float &angle) const
{
	CScreenProjection proj;
	CVector screen;
	if (!proj.project(origin, screen))
		return false;
	angle = (float)atan2((float)y - screen.y, (float)x - screen.x);
	return true;
}

void CWorldBuilder::startDrag(const std::vector<CDecorIG> &igs, sint axis, sint32 x, sint32 y)
{
	if (!getGizmo(igs, _DragGizmo, _DragGizmoSize))
		return;
	CVector origin = _DragGizmo.getPos();
	if (_GizmoMode == Rotate)
	{
		if (!screenAngle(origin, x, y, _DragStartParam))
			return;
	}
	else if (axis < 3 && !axisParam(origin, getAxis(_DragGizmo, axis), x, y, _DragStartParam))
		return;
	_DragAxis = axis;
	_DragStartX = x;
	_DragStartY = y;
	_DragStart.clear();
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CTransform t;
		if (!getTransform(resolve(igs, _Selection[i]), t))
			t.Scale = CVector::Null;
		_DragStart.push_back(t);
	}
	getFollowers(igs, _DragFollowers, _DragFollowStart);
	// the other objects do not move during the drag
	_SnapPoints.clear();
	if (_GizmoMode == Move && axis == 3 && _ObjectSnap)
		getSnapPoints(_SnapPoints);
	if (_GizmoMode == Move && axis == 3 && _VertexSnap)
		startVertexSnap();
	_Drag = GizmoDrag;
}

static float snapValue(float v, float step)
{
	return step > 0.f ? (float)floor(v / step + 0.5f) * step : v;
}

void CWorldBuilder::updateDrag(sint32 x, sint32 y)
{
	bool snap = _Snap != R2::CTool::isCtrlDown();
	CVector origin = _DragGizmo.getPos();

	// free move: the pivot follows the pointer on the surface under it; over the sky it keeps its last place
	// a pivot snap is applied after the vertex snap, which it must not preempt
	CVector surfacePos, pivotPos, normal = CVector::K;
	bool pivotHit = false;
	if (_GizmoMode == Move && _DragAxis == 3)
	{
		pivotHit = _ObjectSnap && snapToObject(x, y, pivotPos);
		bool onObject;
		if (raySurface(x, y, surfacePos, _SurfaceSnap && _AlignToNormal ? &normal : NULL, &onObject))
		{
			if (snap && !_SurfaceSnap)
			{
				CVector grid(snapValue(surfacePos.x, _MoveStep), snapValue(surfacePos.y, _MoveStep), surfacePos.z);
				// On an object or a mesh the grid point keeps the height under the pointer. On the ground a slope up
				// to 45 degrees rises at most the distance to the grid point, while past an edge the ground may lie a
				// whole step lower; of a floor above in that reach and the one at the pointer's height, the nearer is
				// taken.
				if (!onObject)
				{
					float reach = (grid - surfacePos).norm() + GroundSearchMargin;
					CVector bottom = grid - CVector::K * std::max(reach, _MoveStep);
					CVector ground, below;
					bool hit = R2::CTool::raytraceGround(grid + CVector::K * reach, bottom, ground);
					if (R2::CTool::raytraceGround(grid + CVector::K * GroundSearchMargin, bottom, below)
						&& (!hit || fabs(below.z - grid.z) < fabs(ground.z - grid.z)))
					{
						ground = below;
						hit = true;
					}
					if (hit)
						grid.z = ground.z;
				}
				surfacePos = grid;
			}
		}
		else if (pivotHit)
			surfacePos = pivotPos;
		else
			return;
	}
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	// the pointer along the dragged axis, or its angle around the pivot; without a view ray (over the world map)
	// the objects keep their last place
	float param = 0.f;
	if (_GizmoMode == Rotate)
	{
		if (!screenAngle(origin, x, y, param))
			return;
	}
	else if (_DragAxis < 3 && !axisParam(origin, getAxis(_DragGizmo, _DragAxis), x, y, param))
		return;

	std::vector<CTransform> moved(_Selection.size());
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		const CTransform &start = _DragStart[i];
		if (start.Scale == CVector::Null)
			continue;
		CTransform &t = moved[i];
		t = start;

		if (_GizmoMode == Move)
		{
			if (_DragAxis < 3)
			{
				CVector axis = getAxis(_DragGizmo, _DragAxis);
				float delta = param - _DragStartParam;
				if (snap)
					delta = snapValue(delta, _MoveStep);
				t.Pos = start.Pos + axis * delta;
			}
			else
			{
				t.Pos = start.Pos + (surfacePos - origin);
				if (_SurfaceSnap && _AlignToNormal)
				{
					// from the up of the object as the drag started, so an aligned object does not tilt again
					CVector up = rotateVector(start.Rot, CVector::K);
					CVector axis = up ^ normal;
					float angle = (float)acos(std::max(-1.f, std::min(1.f, up * normal)));
					if (axis.norm() > 0.f)
						t.Rot = CQuat(CAngleAxis(axis.normed(), angle)) * start.Rot;
				}
			}
		}
		else if (_GizmoMode == Rotate)
		{
			CVector axis = getAxis(_DragGizmo, _DragAxis);
			float angle = param - _DragStartParam;
			// the screen angle turns the other way when the axis points away from the camera
			if (axis * (MainCam.getMatrix().getPos() - origin) < 0.f)
				angle = -angle;
			if (snap)
				angle = snapValue(angle, _RotateStep * (float)Pi / 180.f);
			CQuat q(CAngleAxis(axis, angle));
			t.Pos = origin + rotateVector(q, start.Pos - origin);
			t.Rot = q * start.Rot;
		}
		else
		{
			float factor;
			if (_DragAxis < 3)
			{
				factor = 1.f + (param - _DragStartParam) / _DragGizmoSize;
			}
			else
			{
				uint32 w, h;
				R2::CTool::getScreenSize(w, h);
				factor = 1.f + (float)(x - _DragStartX) / (float)w * ScreenScaleFactor;
			}
			factor = std::max(MinScaleFactor, factor);
			if (_DragAxis == 0 || _DragAxis == 3)
				t.Scale.x = start.Scale.x * factor;
			if (_DragAxis == 1 || _DragAxis == 3)
				t.Scale.y = start.Scale.y * factor;
			if (_DragAxis == 2 || _DragAxis == 3)
				t.Scale.z = start.Scale.z * factor;
		}
		setTransformWithChildren(igs, _Selection[i], t, _Selection);
	}

	// the vertices are taken as the objects stand now, after the surface, the grid and the slope
	if (_GizmoMode != Move || _DragAxis != 3)
		return;
	CVector correction;
	if (_VertexSnap)
	{
		_VertexPair = findVertexPair(igs, _PairFrom, _PairTo);
		_VertexJoined = _VertexPair && (_PairTo - _PairFrom).norm() < _VertexRadius * ObjectSnapPixels / VertexPreviewPixels;
	}
	if (_VertexJoined)
		correction = _PairTo - _PairFrom;
	else if (pivotHit)
		correction = pivotPos - surfacePos;
	else
		return;
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		if (_DragStart[i].Scale == CVector::Null)
			continue;
		moved[i].Pos += correction;
		setTransformWithChildren(igs, _Selection[i], moved[i], _Selection);
	}
	_PairFrom += correction;
}

// the linked children that move with the selection, and their transforms now
void CWorldBuilder::getFollowers(const std::vector<CDecorIG> &igs, std::vector<CObjectId> &ids, std::vector<CTransform> &transforms) const
{
	ids.clear();
	transforms.clear();
	for (std::map<CObjectId, CLink>::const_iterator it = _Links.begin(); it != _Links.end(); ++it)
	{
		CTransform t;
		if (!isSelected(it->first) && movesWithSelection(it->first) && getTransform(resolve(igs, it->first), t))
		{
			ids.push_back(it->first);
			transforms.push_back(t);
		}
	}
}

/** A move of the selection is kept with the children that moved along, so undo and redo do not depend on the
  * links made later. A click on the gizmo without a move is no edit.
  */
void CWorldBuilder::pushTransformEdit(CEdit &edit, const std::vector<CObjectId> &followers, const std::vector<CTransform> &followStart)
{
	for (uint i = 0; i < edit.Objects.size(); ++i)
		updateLinkOffset(edit.Objects[i]);
	for (uint i = 0; i < followers.size() && !edit.Objects.empty(); ++i)
	{
		CTransform t;
		if (!getTransform(followers[i], t) || t == followStart[i])
			continue;
		edit.Objects.push_back(followers[i]);
		edit.Before.push_back(followStart[i]);
		edit.After.push_back(t);
	}
	if (edit.Objects.empty())
		return;
	pushEdit(edit);
	for (uint i = 0; i < edit.Objects.size(); ++i)
		shapeEdited(edit.Objects[i]);
	callWorldBuilderLua("updateForm");
	saveLinks();
}

// a child moved on its own keeps its new place relative to its parent
void CWorldBuilder::updateLinkOffset(const CObjectId &child)
{
	std::map<CObjectId, CLink>::iterator link = _Links.find(child);
	CTransform t, parent;
	if (link != _Links.end() && getTransform(child, t) && getTransform(link->second.Parent, parent))
	{
		link->second.Offset = parent.getMatrix().inverted() * t.getMatrix();
		link->second.Pending = false;
	}
}

void CWorldBuilder::endDrag()
{
	CEdit edit;
	edit.Kind = CEdit::Transform;
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CTransform t;
		if (_DragStart[i].Scale == CVector::Null || !getTransform(_Selection[i], t) || t == _DragStart[i])
			continue;
		edit.Objects.push_back(_Selection[i]);
		edit.Before.push_back(_DragStart[i]);
		edit.After.push_back(t);
	}
	pushTransformEdit(edit, _DragFollowers, _DragFollowStart);
	onChange();
}

// ***************************************************************************
// undo
// ***************************************************************************

// the scene form reads a shape from its instance, so the Lua side only marks its group for the save
void CWorldBuilder::shapeEdited(const CObjectId &id) const
{
	sint32 idx = getShapeIdx(id);
	if (id.Type == SceneShape && idx >= 0)
		callWorldBuilderLua("shapeEdited", idx);
}

void CWorldBuilder::pushEdit(const CEdit &edit)
{
	_Undo.push_back(edit);
	_Redo.clear();
}

void CWorldBuilder::applyEdit(CEdit &edit, bool undo)
{
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	// the children that moved along are objects of the edit; one linked later stays where it is
	std::vector<CObjectId> fixed = edit.Objects;
	for (std::map<CObjectId, CLink>::const_iterator it = _Links.begin(); it != _Links.end() && edit.Kind == CEdit::Transform; ++it)
	{
		if (std::find(edit.Objects.begin(), edit.Objects.end(), it->second.Parent) != edit.Objects.end() &&
			std::find(fixed.begin(), fixed.end(), it->first) == fixed.end())
			fixed.push_back(it->first);
	}
	for (uint i = 0; i < edit.Objects.size(); ++i)
	{
		const CObjectId &id = edit.Objects[i];
		if (edit.Kind == CEdit::Transform)
		{
			setTransformWithChildren(igs, id, undo ? edit.Before[i] : edit.After[i], fixed);
			shapeEdited(id);
			continue;
		}
		bool remove = (edit.Kind == CEdit::Remove) != undo;
		if (id.Type == Decor)
		{
			setDecorRemoved(igs, id, remove);
		}
		else if (remove)
		{
			sint32 idx = getShapeIdx(id);
			// the record lets undo create the shape again with all its properties
			if (idx >= 0)
				edit.Records[i] = callWorldBuilderLua("removeShape", idx);
		}
		else if (!edit.Records[i].empty())
		{
			callWorldBuilderLua("restoreShape", edit.Records[i]);
		}
	}
	readSceneEditor();
	// once every object of the edit stands at its place
	if (edit.Kind == CEdit::Transform)
	{
		for (uint i = 0; i < fixed.size(); ++i)
			updateLinkOffset(fixed[i]);
	}
	callWorldBuilderLua("updateForm");
	// the links file holds the places a link is matched by after a restart
	if (edit.Kind == CEdit::Transform && !_Links.empty())
		saveLinks();
	onChange();
}

void CWorldBuilder::undo()
{
	if (_Undo.empty() || _Drag == GizmoDrag)
		return;
	CEdit edit = _Undo.back();
	_Undo.pop_back();
	applyEdit(edit, true);
	_Redo.push_back(edit);
}

void CWorldBuilder::redo()
{
	if (_Redo.empty() || _Drag == GizmoDrag)
		return;
	CEdit edit = _Redo.back();
	_Redo.pop_back();
	applyEdit(edit, false);
	_Undo.push_back(edit);
}

// ***************************************************************************
// commands
// ***************************************************************************

void CWorldBuilder::deleteSelection()
{
	// a removed decor object is restored by deleting it again
	CEdit remove, restore;
	remove.Kind = CEdit::Remove;
	restore.Kind = CEdit::Add;
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		const CObjectId &id = _Selection[i];
		if (isDecorRemoved(id))
		{
			restore.Objects.push_back(id);
			restore.Records.push_back(std::string());
		}
		else if (id.Type == Decor || getShapeIdx(id) >= 0)
		{
			remove.Objects.push_back(id);
			remove.Records.push_back(std::string());
		}
	}
	_Selection.clear();
	if (!remove.Objects.empty())
	{
		applyEdit(remove, false);
		pushEdit(remove);
	}
	if (!restore.Objects.empty())
	{
		applyEdit(restore, false);
		pushEdit(restore);
	}
	// applyEdit refreshes the windows; a selection of nothing editable still has to show as cleared
	if (remove.Objects.empty() && restore.Objects.empty())
		onChange();
}

void CWorldBuilder::dropSelectionToGround()
{
	CEdit edit;
	edit.Kind = CEdit::Transform;
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CTransform t;
		CMatrix box;
		if (!getTransform(_Selection[i], t) || !getWorldBox(_Selection[i], box))
			continue;
		// rest the lowest corner of the box on the ground; the search starts at the top of the box, so a floor or
		// the terrain the object is sunk into lifts it, and one wholly above it does not
		float bottom = FLT_MAX;
		float top = -FLT_MAX;
		for (uint c = 0; c < 8; ++c)
		{
			float z = (box * boxCorner(c)).z;
			bottom = std::min(bottom, z);
			top = std::max(top, z);
		}
		CVector start(t.Pos.x, t.Pos.y, top + GroundSearchMargin);
		CVector ground;
		if (!R2::CTool::raytraceGround(start, start - CVector::K * MainCam.getFrustum().Far, ground))
			continue;
		CTransform dropped = t;
		dropped.Pos.z += ground.z - bottom;
		edit.Objects.push_back(_Selection[i]);
		edit.Before.push_back(t);
		edit.After.push_back(dropped);
	}
	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	std::vector<CObjectId> followers;
	std::vector<CTransform> followStart;
	getFollowers(igs, followers, followStart);
	for (uint i = 0; i < edit.Objects.size(); ++i)
		setTransformWithChildren(igs, edit.Objects[i], edit.After[i], edit.Objects);
	pushTransformEdit(edit, followers, followStart);
	onChange();
}

// no loop: a new parent must not be the child or hang below it
bool CWorldBuilder::reachesChild(const CObjectId &parent, const CObjectId &child) const
{
	if (parent == child)
		return true;
	for (std::map<CObjectId, CLink>::const_iterator p = _Links.find(parent); p != _Links.end(); p = _Links.find(p->second.Parent))
	{
		if (p->second.Parent == child)
			return true;
	}
	return false;
}

void CWorldBuilder::parentSelection()
{
	if (_Selection.size() < 2)
		return;
	const CObjectId &parent = _Selection.back();
	CTransform parentTransform;
	if (!getTransform(parent, parentTransform))
		return;
	CMatrix inv = parentTransform.getMatrix().inverted();
	for (uint i = 0; i + 1 < _Selection.size(); ++i)
	{
		CTransform t;
		if (reachesChild(parent, _Selection[i]) || !getTransform(_Selection[i], t))
			continue;
		CLink &link = _Links[_Selection[i]];
		link.Parent = parent;
		link.Offset = inv * t.getMatrix();
		link.Pending = false;
		link.Shape = getShapeName(_Selection[i]);
		link.ParentShape = getShapeName(parent);
		link.Pos = t.Pos;
		link.ParentPos = parentTransform.Pos;
	}
	saveLinks();
	onChange();
}

void CWorldBuilder::unparentSelection()
{
	for (uint i = 0; i < _Selection.size(); ++i)
		_Links.erase(_Selection[i]);
	saveLinks();
	onChange();
}

void CWorldBuilder::focusSelection()
{
	CVector center = CVector::Null;
	float radius = 0.f;
	uint count = 0;
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CMatrix box;
		if (!getWorldBox(_Selection[i], box))
			continue;
		center += box.getPos();
		CVector i0, j0, k0;
		box.getRot(i0, j0, k0);
		radius = std::max(radius, (i0 + j0 + k0).norm());
		++count;
	}
	if (count == 0)
		return;
	center /= (float)count;
	View.viewPos(center - View.view().normed() * radius * FocusDistanceFactor);
}

void CWorldBuilder::moveCharacterHere()
{
	CVector target;
	CTransform t;
	if (!_Selection.empty() && getTransform(_Selection.back(), t))
		target = t.Pos;
	else if (!getPlacePos(target))
		return;
	// a normal teleport inside the continent, checked by the EGS like any /a Position
	ICommand::execute(toString("a Position %.2f,%.2f,%.2f", target.x, target.y, target.z), *InfoLog);
}

// the tool buttons of the window show the mode and the space through these leaves, also after a hotkey
void CWorldBuilder::setGizmoMode(TGizmoMode mode)
{
	_GizmoMode = mode;
	NLGUI::CDBManager::getInstance()->getDbProp("UI:TEMP:WORLD_BUILDER:GIZMO_MODE")->setValue32(mode);
}

void CWorldBuilder::setLocalSpace(bool local)
{
	_LocalSpace = local;
	NLGUI::CDBManager::getInstance()->getDbProp("UI:TEMP:WORLD_BUILDER:LOCAL_SPACE")->setValue32(local ? 1 : 0);
}

void CWorldBuilder::setSnap(bool snap, float moveStep, float rotateStep)
{
	_Snap = snap;
	_MoveStep = moveStep;
	_RotateStep = rotateStep;
}

void CWorldBuilder::setSurfaceSnap(bool surface, bool alignToNormal)
{
	_SurfaceSnap = surface;
	_AlignToNormal = alignToNormal;
}

void CWorldBuilder::setObjectSnap(bool objectSnap, bool vertexSnap)
{
	_ObjectSnap = objectSnap;
	_VertexSnap = vertexSnap;
}

// ***************************************************************************
// files: decor change list and links
// ***************************************************************************

static bool readTextFile(const char *fileName, std::string &text)
{
	if (!CFile::fileExists(fileName))
		return false;
	CIFile f;
	if (!f.open(fileName) || !f.readAll(text))
	{
		nlwarning("WorldBuilder: can't read '%s'", fileName);
		return false;
	}
	return true;
}

static bool readTextFile(const char *fileName, std::vector<std::string> &lines)
{
	std::string text;
	if (!readTextFile(fileName, text))
		return false;
	explode(text, std::string("\n"), lines, true);
	return true;
}

// line is the index in the file's lines, the first one being the column names
static void warnBadLine(uint line, const char *fileName)
{
	nlwarning("WorldBuilder: skipping bad line %u of '%s'", line + 1, fileName);
}

// the messages name the file in the client folder
static void displayFileMessage(const char *key, const char *fileName)
{
	std::string msg = CI18N::get(key);
	strFindReplace(msg, "%s", fileName);
	CInterfaceManager::getInstance()->displaySystemInfo(msg);
}

static bool writeTextFile(const char *fileName, const std::string &text)
{
	CFile::createDirectoryTree(CFile::getPath(fileName));
	// as saveLandmarks: through a temporary file, so a failed write keeps the last good file
	try
	{
		COFile f;
		if (f.open(fileName, false, false, true))
		{
			f.serialBuffer((uint8 *)text.c_str(), (uint)text.size());
			f.close();
			return true;
		}
		nlwarning("WorldBuilder: can't write '%s'", fileName);
	}
	catch (const Exception &e)
	{
		nlwarning("WorldBuilder: error while writing '%s': %s", fileName, e.what());
	}
	return false;
}

static std::string decorAction(const CWorldBuilder::CTransform &original, const CWorldBuilder::CTransform &current, bool removed)
{
	if (removed)
		return "remove";
	std::vector<std::string> actions;
	if ((current.Pos - original.Pos).norm() > TransformMatch)
		actions.push_back("move");
	// q and -q are the same rotation; Euler angles of a heading of 180 degrees jump between +pi and -pi
	const CQuat &a = current.Rot, &b = original.Rot;
	double dot = std::min(1.0, fabs((double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z + (double)a.w * b.w));
	if (2.0 * acos(dot) > AngleMatch)
		actions.push_back("rotate");
	if ((current.Scale - original.Scale).norm() > TransformMatch)
		actions.push_back("scale");
	std::string result;
	join(actions, ",", result);
	return result;
}

bool CWorldBuilder::exportDecorChanges(bool &copied)
{
	std::string text = std::string(DecorChangesHeader) + "\n";
	for (std::map<std::string, TDecorChanges>::const_iterator changes = _DecorChanges.begin(); changes != _DecorChanges.end(); ++changes)
	{
		for (TDecorChanges::const_iterator it = changes->second.begin(); it != changes->second.end(); ++it)
		{
			const CDecorChange &change = it->second;
			std::string action = change.LoadedAction.empty() ? decorAction(change.Original, change.Current, change.Removed) : change.LoadedAction;
			if (action.empty())
				continue;
			const CObjectId &id = it->first;
			CVector rot = toEulerZXY(change.Current.Rot) * (float)(180.0 / Pi);
			text += toString("%s\t%s\t%s\t%u\t%s\t%s\t%s\t%s\t%s\t%s\n", changes->first.c_str(), id.Group.c_str(),
				placeToString(id.Place).c_str(), id.Index, change.Shape.c_str(), action.c_str(),
				vectorToString(change.Original.Pos).c_str(), vectorToString(change.Current.Pos).c_str(),
				vectorToString(rot).c_str(), vectorToString(change.Current.Scale).c_str());
		}
	}

	if (!writeTextFile(DecorChangesFile, text))
		return false;
	copied = Driver->copyTextToClipboard(text);
	return true;
}

// The list is read back so earlier changes stay visible and are kept in the next export.
// The original transform always comes from the .ig, which only a patch changes.
void CWorldBuilder::loadDecorChanges()
{
	std::vector<std::string> lines;
	if (!readTextFile(DecorChangesFile, lines))
		return;
	for (uint i = 1; i < lines.size(); ++i)
	{
		std::vector<std::string> cols;
		explode(lines[i], std::string("\t"), cols, false);
		uint32 index;
		CVector place, rot;
		CDecorChange change;
		if (cols.size() != DecorChangesColumns || !vectorFromString(cols[2], place) || !fromString(cols[3], index) ||
			!vectorFromString(cols[6], change.Original.Pos) || !vectorFromString(cols[7], change.Current.Pos) ||
			!vectorFromString(cols[8], rot) || !vectorFromString(cols[9], change.Current.Scale))
		{
			warnBadLine(i, DecorChangesFile);
			continue;
		}
		change.Shape = cols[4];
		change.Removed = cols[5] == "remove";
		change.LoadedAction = cols[5];
		change.Current.Rot = fromEulerZXY(rot * (float)(Pi / 180.0));
		// the list has no original rotation and scale; they come with the .ig (matchDecor)
		change.Original.Rot = change.Current.Rot;
		change.Original.Scale = change.Current.Scale;
		_DecorChanges[cols[0]][CObjectId(Decor, cols[1], place, index)] = change;
	}
}

// the list file goes first: the changes would come back with it at the next start
void CWorldBuilder::clearDecorChanges()
{
	if (CFile::fileExists(DecorChangesFile) && !CFile::deleteFile(DecorChangesFile))
	{
		displayFileMessage("uiWbClearFailed", DecorChangesFile);
		return;
	}
	applyDecorPreviews(false);
	_DecorChanges.clear();
	dropEdits(Decor, std::string());
	onChange();
}

// Every link is kept, the ones of objects not loaded too; resolveLinks matches them when their ends load.
void CWorldBuilder::loadLinks()
{
	std::vector<std::string> lines;
	if (!readTextFile(LinksFile, lines))
		return;
	for (uint i = 1; i < lines.size(); ++i)
	{
		std::vector<std::string> cols;
		explode(lines[i], std::string("\t"), cols, false);
		CObjectId child;
		CLink link;
		if (cols.size() != LinksColumns || !idFromString(cols[0], child) || !idFromString(cols[1], link.Parent) ||
			!vectorFromString(cols[4], link.Pos) || !vectorFromString(cols[5], link.ParentPos))
		{
			warnBadLine(i, LinksFile);
			continue;
		}
		link.Shape = cols[2];
		link.ParentShape = cols[3];
		if (child.Type == SceneShape)
			child.Scene = cols[6];
		if (link.Parent.Type == SceneShape)
			link.Parent.Scene = cols[6];
		link.Pending = true;
		if (reachesChild(link.Parent, child))
		{
			nlwarning("WorldBuilder: skipping looped link in line %u of '%s'", i + 1, LinksFile);
			continue;
		}
		_Links[child] = link;
	}
	resolveLinks();
}

void CWorldBuilder::saveLinks() const
{
	std::string text = std::string(LinksHeader) + "\n";
	for (std::map<CObjectId, CLink>::const_iterator it = _Links.begin(); it != _Links.end(); ++it)
	{
		// a link joins shapes of one scene only: parentSelection takes them from the selection
		const std::string &scene = it->first.Type == SceneShape ? it->first.Scene : it->second.Parent.Scene;
		text += idToString(it->first) + "\t" + idToString(it->second.Parent) + "\t" + it->second.Shape + "\t" +
			it->second.ParentShape + "\t" + vectorToString(it->second.Pos) + "\t" + vectorToString(it->second.ParentPos) + "\t" +
			scene + "\n";
	}
	// the links stay in memory and go with the next save
	if (!writeTextFile(LinksFile, text))
		displayFileMessage("uiWbLinksFailed", LinksFile);
}

// ***************************************************************************
// input
// ***************************************************************************

bool CWorldBuilder::handleEvent(const CEventDescriptor &event, bool repeat)
{
	if (!_Active)
		return false;

	if (event.getType() == CEventDescriptor::system)
	{
		const CEventDescriptorSystem &system = (const CEventDescriptorSystem &)event;
		// the button release does not come while the window has no focus
		if (system.getEventTypeExtended() == CEventDescriptorSystem::setfocus && !((const CEventDescriptorSetFocus &)system).hasFocus())
			stopDrag();
		return false;
	}

	if (event.getType() == CEventDescriptor::key)
	{
		const CEventDescriptorKey &key = (const CEventDescriptorKey &)event;
		// an edit box only takes the keys of its own key set, so Delete while typing would delete the selection
		if (key.getKeyEventType() != CEventDescriptorKey::keydown || CWidgetManager::getInstance()->getCaptureKeyboard())
			return false;
		// during a drag the selection must stay as the drag started, and the keys do not reach the game actions
		TKey k = key.getKey();
		bool ctrlKey = k == KeyZ || k == KeyY || k == KeyD;
		bool builderKey = k == KeyDELETE || k == KeyEND || k == Key1 || k == Key2 || k == Key3 || (k == KeyF && !key.getKeyCtrl());
		if (!(builderKey || (ctrlKey && key.getKeyCtrl())))
			return false;
		// a held Ctrl+D would duplicate again on every repeat, like Ctrl+Z undo again
		if (_Drag == GizmoDrag || repeat)
			return true;
		switch (k)
		{
		case KeyZ:
			undo();
			break;
		case KeyY:
			redo();
			break;
		case KeyD:
			callWorldBuilderLua("duplicate");
			break;
		case KeyDELETE:
			deleteSelection();
			break;
		case KeyEND:
			dropSelectionToGround();
			break;
		case KeyF:
			focusSelection();
			break;
		case Key1:
			setGizmoMode(Move);
			break;
		case Key2:
			setGizmoMode(Rotate);
			break;
		default:
			setGizmoMode(Scale);
			break;
		}
		return true;
	}

	if (event.getType() != CEventDescriptor::mouse)
		return false;
	const CEventDescriptorMouse &mouse = (const CEventDescriptorMouse &)event;
	sint32 x, y;
	R2::CTool::getMousePos(x, y);

	switch (mouse.getEventTypeExtended())
	{
	case CEventDescriptorMouse::mousewheel:
		_FlySpeed *= mouse.getWheel() > 0 ? FlySpeedWheelFactor : 1.f / FlySpeedWheelFactor;
		clamp(_FlySpeed, MinFlySpeedFactor, MaxFlySpeedFactor);
		callWorldBuilderLua("setFlySpeed", ClientCfg.Fly * _FlySpeed);
		return true;
	case CEventDescriptorMouse::mouseleftdown:
	{
		// the shape the scene editor moves is placed by this click, as without the builder
		if (isSceneEditorMoving())
		{
			_OwnsClick = false;
			return false;
		}
		// a step typed into the window is applied when its edit box loses the keyboard, and the hotkeys work again
		CWidgetManager::getInstance()->setCaptureKeyboard(NULL);
		readSceneEditor();
		std::vector<CDecorIG> igs;
		getDecorIGs(igs);
		// while the palette has a shape armed, the click places it, also over the gizmo
		sint axis = (_Selection.empty() || _Placing) ? -1 : pickGizmoAxis(igs, x, y);
		if (axis < 0 && !_Placing)
		{
			// a shape with its own action (shown-only groups, zone shapes) keeps it while the builder is open
			uint32 w, h;
			R2::CTool::getScreenSize(w, h);
			sint32 idx;
			CShapeInstanceReference ref = EntitiesMngr.getShapeInstanceUnderPos((float)x / (float)w, (float)y / (float)h, idx);
			if (!ref.Instance.empty() && !ref.ContextURL.empty() && idx >= 0 && !_ShapeIds.count((uint32)idx))
			{
				_OwnsClick = false;
				return false;
			}
		}
		_OwnsClick = true;
		if (axis >= 0)
			startDrag(igs, axis, x, y);
		if (_Drag != GizmoDrag)
		{
			_Drag = ClickPending;
			_DragStartX = x;
			_DragStartY = y;
		}
		R2::CTool::captureMouse();
		return true;
	}
	case CEventDescriptorMouse::mousemove:
		if (_Drag == GizmoDrag)
		{
			updateDrag(x, y);
			return true;
		}
		if (_Drag == ClickPending && (abs(x - _DragStartX) > BoxSelectPixels || abs(y - _DragStartY) > BoxSelectPixels))
			_Drag = BoxSelect;
		return _Drag != NoDrag;
	case CEventDescriptorMouse::mouseleftup:
	{
		TDrag drag = _Drag;
		if (drag == NoDrag)
			return false;
		stopDrag();
		bool add = R2::CTool::isShiftDown() || R2::CTool::isCtrlDown();
		if (drag == BoxSelect)
		{
			boxSelect(_DragStartX, _DragStartY, x, y, add);
		}
		else if (drag == ClickPending && _Placing)
		{
			callWorldBuilderLua("clickPlace", R2::CTool::isShiftDown());
		}
		else if (drag == ClickPending)
		{
			CObjectId id;
			if (pickObject(x, y, id))
				select(id, add);
			else if (!add)
			{
				_Selection.clear();
				onChange();
			}
		}
		return true;
	}
	default:
		return false;
	}
}

bool CWorldBuilder::openContextMenu()
{
	if (!_Active || _Selection.empty())
		return false;
	sint32 x, y;
	R2::CTool::getMousePos(x, y);
	CObjectId id;
	if (!pickObject(x, y, id) || !isSelected(id))
		return false;
	callWorldBuilderLua("contextMenu");
	return true;
}

// ***************************************************************************
// display
// ***************************************************************************

void CWorldBuilder::drawBox(const CMatrix &box, CRGBA color)
{
	CVector corners[8];
	for (uint c = 0; c < 8; ++c)
		corners[c] = box * boxCorner(c);
	static const uint edges[12][2] = { {0,1}, {2,3}, {4,5}, {6,7}, {0,2}, {1,3}, {4,6}, {5,7}, {0,4}, {1,5}, {2,6}, {3,7} };
	CLineColor line;
	line.Color0 = line.Color1 = color;
	for (uint e = 0; e < 12; ++e)
	{
		line.V0 = corners[edges[e][0]];
		line.V1 = corners[edges[e][1]];
		Driver->drawLine(line, _LineMat);
	}
}

// The driver has no line width: the line is a quad across the view ray to it, as wide as GizmoLinePixels at each
// end. Only a line pointing at the eye is a point.
void CWorldBuilder::drawThickLine(const CVector &v0, const CVector &v1, CRGBA color)
{
	CVector across = (v1 - v0) ^ ((v0 + v1) * 0.5f - MainCam.getMatrix().getPos());
	if (across.isNull())
		return;
	across.normalize();
	CVector side0 = across * (pixelSize(v0) * GizmoLinePixels / 2.f);
	CVector side1 = across * (pixelSize(v1) * GizmoLinePixels / 2.f);
	CQuadColor quad;
	quad.V0 = v0 - side0;
	quad.V1 = v1 - side1;
	quad.V2 = v1 + side1;
	quad.V3 = v0 + side0;
	quad.Color0 = quad.Color1 = quad.Color2 = quad.Color3 = color;
	Driver->drawQuad(quad, _LineMat);
}

void CWorldBuilder::drawGizmo(const CMatrix &gizmo, float size, sint hoverAxis)
{
	static const CRGBA axisColors[3] = { CRGBA::Red, CRGBA::Green, CRGBA::Blue };
	CVector origin = gizmo.getPos();
	for (uint a = 0; a < 3; ++a)
	{
		CRGBA color = ((sint)a == hoverAxis || (sint)a == _DragAxis) ? CRGBA::Yellow : axisColors[a];
		CVector axis = getAxis(gizmo, a);
		if (_GizmoMode == Rotate)
		{
			CVector u, v;
			getRingBasis(gizmo, a, u, v);
			for (uint s = 0; s < GizmoRingSegments; ++s)
			{
				float a0 = 2.f * (float)Pi * s / GizmoRingSegments;
				float a1 = 2.f * (float)Pi * (s + 1) / GizmoRingSegments;
				drawThickLine(origin + (u * cosf(a0) + v * sinf(a0)) * size, origin + (u * cosf(a1) + v * sinf(a1)) * size, color);
			}
			continue;
		}
		CVector end = origin + axis * size;
		drawThickLine(origin, end, color);
		CMatrix head;
		head.identity();
		head.setPos(end);
		head.setRot(gizmo);
		head.scale(size * GizmoHandleRatio);
		drawBox(head, color);
	}
	if (_GizmoMode != Rotate)
	{
		CMatrix center;
		center.identity();
		center.setPos(origin);
		center.scale(size * GizmoCenterRatio);
		drawBox(center, (hoverAxis == 3 || _DragAxis == 3) ? CRGBA::Yellow : CRGBA::White);
	}
}

void CWorldBuilder::update()
{
	// followed while open too, so a group put in edit from the builder does not open it again after a close;
	// for other accounts the scene editor keeps its own menu
	const void *editGroup = isAllowed() ? getEditGroupTable() : NULL;
	bool started = editGroup && editGroup != _EditGroupTable;
	_EditGroupTable = editGroup;
	if (!_Active)
	{
		// stale tables are dropped as soon as they are gone, also while closed
		if (!_StaleGroupTables.empty())
			readSceneEditor();
		if (started)
			open();
		return;
	}

	// the builder needs the free camera: only in fly mode does a click stay out of the game actions (ai_mode.cpp);
	// a teleport, also "move character here", goes back to the interface mode (CUserEntity::tp), so fly mode is
	// taken again until the builder is closed; death ends it
	if (UserControls.mode() == CUserControls::DeathMode)
	{
		close();
		return;
	}
	if (UserControls.mode() != CUserControls::AIMode)
		UserControls.mode(CUserControls::AIMode);

	// the SceneEditor tables change from Lua and Ark at any time; while editing they are read once a frame
	if (readSceneEditor())
		onChange();
	updateStreamedIGs();
}

void CWorldBuilder::display()
{
	// with nothing selected, no decor change and no box selection there is nothing to draw
	if (!_Active || (_Selection.empty() && !findContinentDecorChanges() && _Drag != BoxSelect))
		return;
	H_AUTO(RZ_Client_World_Builder_Display)

	std::vector<CDecorIG> igs;
	getDecorIGs(igs);
	for (uint i = 0; i < _Selection.size(); ++i)
	{
		CMatrix box;
		if (!getWorldBox(resolve(igs, _Selection[i]), box))
			continue;
		CRGBA color = _Selection[i].Type == SceneShape ? CRGBA::Green : CRGBA(0, 255, 255);
		if (isDecorRemoved(_Selection[i]))
			color = CRGBA::Red;
		drawBox(box, color);
	}
	// removed decor stays visible as a box, so it can be selected and restored
	const TDecorChanges *changes = findContinentDecorChanges();
	if (changes)
	{
		for (TDecorChanges::const_iterator it = changes->begin(); it != changes->end(); ++it)
		{
			CMatrix box;
			if (it->second.Removed && !it->second.Unmatched && !isSelected(it->first) && getWorldBox(resolve(igs, it->first), box))
				drawBox(box, CRGBA(128, 0, 0));
		}
	}

	CMatrix gizmo;
	float size;
	if (getGizmo(igs, gizmo, size))
	{
		sint32 x, y;
		R2::CTool::getMousePos(x, y);
		drawGizmo(gizmo, size, _Drag == NoDrag ? pickGizmoAxis(igs, x, y) : -1);
	}

	// the pair the vertex snap would join, yellow once joined
	if (_Drag == GizmoDrag && _VertexPair)
	{
		const CVector *ends[2] = { &_PairFrom, &_PairTo };
		for (uint i = 0; i < 2; ++i)
		{
			CMatrix marker;
			marker.identity();
			marker.setPos(*ends[i]);
			marker.scale(pixelSize(*ends[i]) * VertexMarkerPixels);
			drawBox(marker, _VertexJoined ? CRGBA::Yellow : CRGBA::White);
		}
	}

	if (_Drag == BoxSelect)
	{
		sint32 x, y;
		R2::CTool::getMousePos(x, y);
		uint32 w, h;
		R2::CTool::getScreenSize(w, h);
		Driver->setMatrixMode2D11();
		float x0 = (float)_DragStartX / w, y0 = (float)_DragStartY / h;
		float x1 = (float)x / w, y1 = (float)y / h;
		Driver->drawLine(x0, y0, x1, y0, CRGBA::White);
		Driver->drawLine(x1, y0, x1, y1, CRGBA::White);
		Driver->drawLine(x1, y1, x0, y1, CRGBA::White);
		Driver->drawLine(x0, y1, x0, y0, CRGBA::White);
		Driver->setMatrixMode3D(MainCam);
	}
}

// ***************************************************************************
// action handlers and command
// ***************************************************************************

class CAHWorldBuilder : public IActionHandler
{
	virtual void execute(CCtrlBase * /* pCaller */, const std::string & /* params */)
	{
		WorldBuilder.toggle();
	}
};
REGISTER_ACTION_HANDLER(CAHWorldBuilder, "world_builder");

class CAHWorldBuilderGizmo : public IActionHandler
{
	virtual void execute(CCtrlBase * /* pCaller */, const std::string &params)
	{
		if (!WorldBuilder.isActive())
			return;
		std::string mode = getParam(params, "mode");
		if (mode == "move") WorldBuilder.setGizmoMode(CWorldBuilder::Move);
		else if (mode == "rotate") WorldBuilder.setGizmoMode(CWorldBuilder::Rotate);
		else if (mode == "scale") WorldBuilder.setGizmoMode(CWorldBuilder::Scale);
		std::string space = getParam(params, "space");
		if (!space.empty())
			WorldBuilder.setLocalSpace(space == "local");
	}
};
REGISTER_ACTION_HANDLER(CAHWorldBuilderGizmo, "world_builder_gizmo");

class CAHWorldBuilderEdit : public IActionHandler
{
	virtual void execute(CCtrlBase * /* pCaller */, const std::string &params)
	{
		if (!WorldBuilder.isActive())
			return;
		if (params == "undo") WorldBuilder.undo();
		else if (params == "redo") WorldBuilder.redo();
		else if (params == "delete") WorldBuilder.deleteSelection();
		else if (params == "drop") WorldBuilder.dropSelectionToGround();
		else if (params == "parent") WorldBuilder.parentSelection();
		else if (params == "unparent") WorldBuilder.unparentSelection();
		else if (params == "focus") WorldBuilder.focusSelection();
		else if (params == "move_character") WorldBuilder.moveCharacterHere();
		else if (params == "clear_decor") WorldBuilder.clearDecorChanges();
		else if (params == "export")
		{
			bool copied;
			const char *key = "uiWbExportFailed";
			if (WorldBuilder.exportDecorChanges(copied))
				key = copied ? "uiWbExported" : "uiWbExportedNoClipboard";
			displayFileMessage(key, DecorChangesFile);
		}
	}
};
REGISTER_ACTION_HANDLER(CAHWorldBuilderEdit, "world_builder_edit");

// In every build (no FINAL_VERSION block): open() tests the privilege like the other entry points.
NLMISC_COMMAND(builder, "Open or close the world builder (DEV, SGM, GM and EM only)", "")
{
	if (!args.empty())
		return false;
	WorldBuilder.toggle();
	return true;
}
