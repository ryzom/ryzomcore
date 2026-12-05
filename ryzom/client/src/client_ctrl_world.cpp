// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

// The world methods of the control endpoint: world.self, world.entities, world.target, world.go_to,
// world.stop, world.face, camera.get, camera.set, world.collision. They act as the player's input does:
// a target is a selection, a move turns and autowalks along a planned path (to an entity until a
// straight move reaches it, then the client's own move goes on; in a straight line with the collision's
// sliding when asked), the camera is the player's camera. Positions are world metres (x east, y north,
// z up); headings are degrees, counterclockwise from east, as atan2 gives them.

#include "stdpch.h"

#include "client_ctrl_methods.h"

#ifdef RYZOM_HAS_CLIENT_CTRL

#include "nel/gui/db_manager.h"
#include "nel/misc/aabbox.h"
#include "nel/misc/cdb_leaf.h"
#include "nel/misc/common.h"
#include "nel/misc/line.h"
#include "nel/pacs/global_retriever.h"
#include "nel/pacs/u_global_position.h"
#include "nel/pacs/u_global_retriever.h"
#include "nel/pacs/u_move_container.h"
#include "nel/pacs/u_move_primitive.h"

#include "client_cfg.h"
#include "continent_manager.h"
#include "entities.h"
#include "entity_cl.h"
#include "far_tp.h"
#include "game_share/mode_and_behaviour.h"
#include "motion/user_controls.h"
#include "pacs_client.h"
#include "user_entity.h"
#include "view.h"
#include "world_database_manager.h"

#include <cmath>
#include <queue>

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace NLMISC;

namespace ClientCtrl {

namespace {

const double s_Pi = 3.14159265358979323846;
// the bounds of the numbers the methods take: a value beyond them is a mistake of the caller, which the engine's
// floats and angles would carry on (a heading of infinity turns the character to NaN for good)
const double s_MaxCoordinate = 1e6; // metres: the world is some tens of kilometres across
const double s_MaxDegrees = 3600; // ten turns
// a jump of the character between two polls that no run makes: a teleport
const double s_TeleportJump = 100;

/// Reads a number of an object (the arguments, or an object among them) into value: absent or null leaves value as it
/// is; false with the call failed when it is not a number, not finite, or beyond limit either way
bool readNumber(CCtrlCall &call, const CJsonValue &object, const char *name, double limit, double &value)
{
	const CJsonValue &arg = object.get(name);
	if (arg.isNull())
		return true;
	if (!arg.isNumber() || !isValidDouble(arg.getNumber()) || fabs(arg.getNumber()) > limit)
	{
		call.fail(toString("%s is a number from %g to %g", name, -limit, limit));
		return false;
	}
	value = arg.getNumber();
	return true;
}

/// The point x, y of an object: false with the call failed unless both are there, as numbers within the world
bool readPoint(CCtrlCall &call, const CJsonValue &object, double &x, double &y)
{
	if (object.get("x").isNull() || object.get("y").isNull())
	{
		call.fail("a point needs both x and y");
		return false;
	}
	return readNumber(call, object, "x", s_MaxCoordinate, x) && readNumber(call, object, "y", s_MaxCoordinate, y);
}

double round2(double v)
{
	return floor(v * 100.0 + 0.5) / 100.0;
}

/// An angle in radians brought to -pi..pi, by fmod: a loop that adds or takes a turn never ends for a value far beyond
/// one, once a turn is below the precision of the double
double normaliseRadians(double a)
{
	a = fmod(a, 2 * s_Pi);
	if (a > s_Pi)
		a -= 2 * s_Pi;
	else if (a < -s_Pi)
		a += 2 * s_Pi;
	return a;
}

/// A heading in degrees from 0 to 360, to a tenth
double degrees(double radians)
{
	double d = fmod(radians * 180.0 / s_Pi, 360.0);
	if (d < 0)
		d += 360.0;
	d = floor(d * 10.0 + 0.5) / 10.0;
	return d >= 360.0 ? d - 360.0 : d;
}

CJsonValue posJson(const CVectorD &p)
{
	return CJsonValue::object().set("x", round2(p.x)).set("y", round2(p.y)).set("z", round2(p.z));
}

const char *typeName(const CEntityCL *e)
{
	switch (e->Type)
	{
	case CEntityCL::User: return "user";
	case CEntityCL::Player: return "player";
	case CEntityCL::NPC: return "npc";
	case CEntityCL::Fauna: return "fauna";
	case CEntityCL::ForageSource: return "forage_source";
	default: return "entity";
	}
}

CJsonValue entityJson(uint slot, CEntityCL *e)
{
	CJsonValue o = CJsonValue::object();
	o.set("slot", slot);
	std::string name = e->getDisplayName();
	o.set("name", name);
	// an entity without a name id has no name to wait for
	if (name.empty() && e->getNameId() != 0)
		o.set("name_arrived", false);
	o.set("type", typeName(e));
	o.set("sheet", e->sheetId().toString());
	o.set("dataset", (uint32)e->dataSetId());
	o.set("pos", posJson(e->pos()));
	o.set("heading", degrees(e->frontYaw()));
	o.set("mode", MBEHAV::modeToString(e->mode()));
	if (UserEntity != nullptr)
	{
		CVectorD d = e->pos() - UserEntity->pos();
		d.z = 0;
		o.set("distance", round2(d.norm()));
	}
	return o;
}

// The slots of the entity table: an entity can be in any of them (the frontend gives the slots), while
// CEntityManager::nbEntitiesAllocated is how many are in use, not where they end
uint slotCount()
{
	return (uint)EntitiesMngr.entities().size();
}

/// An entity by slot or name (as the target and move methods take it); nullptr with the call failed
CEntityCL *findEntity(CCtrlCall &call, uint &slot)
{
	const CJsonValue &args = call.getArgs();
	if (args.get("slot").isNumber())
	{
		slot = (uint)args.get("slot").getInt(0);
		CEntityCL *e = slot < slotCount() ? EntitiesMngr.entity(slot) : nullptr;
		if (e == nullptr)
			call.fail(toString("no entity in slot %u", slot));
		return e;
	}
	const std::string &name = args.get("name").getString();
	if (name.empty())
	{
		call.fail("slot or name is required");
		return nullptr;
	}
	// the nearest of that name
	CEntityCL *best = nullptr;
	double bestDistance = 1e30;
	for (uint i = 1; i < slotCount(); ++i)
	{
		CEntityCL *e = EntitiesMngr.entity(i);
		if (e == nullptr || toLowerAscii(e->getDisplayName()) != toLowerAscii(name))
			continue;
		double d = (e->pos() - UserEntity->pos()).norm();
		if (d < bestDistance)
		{
			bestDistance = d;
			best = e;
			slot = i;
		}
	}
	if (best == nullptr)
		call.fail(toString("no entity named '%s' in vision; world.entities lists them", name.c_str()));
	return best;
}

/// Whether the player could select the entity, as a click or /target does: false with the call failed and why
bool checkSelectable(CCtrlCall &call, uint slot, CEntityCL *e)
{
	if (!e->properties().selectable())
	{
		call.fail(toString("the entity in slot %u cannot be selected: a click or /target does not select it either", slot));
		return false;
	}
	if (slot == UserEntity->mount())
	{
		call.fail(toString("slot %u is the character's mount, which a click does not select", slot));
		return false;
	}
	return true;
}

void methodSelf(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	CJsonValue r = CJsonValue::object();
	r.set("name", UserEntity->getDisplayName());
	r.set("slot", (uint32)UserEntity->slot());
	r.set("dataset", (uint32)UserEntity->dataSetId());
	r.set("pos", posJson(UserEntity->pos()));
	r.set("heading", degrees(UserEntity->frontYaw()));
	r.set("mode", MBEHAV::modeToString(UserEntity->mode()));
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("autowalk", UserControls.autowalkState());
	CLFECOMMON::TCLEntityId target = UserEntity->selection();
	CEntityCL *t = target != CLFECOMMON::INVALID_SLOT ? EntitiesMngr.entity(target) : nullptr;
	r.set("target", t != nullptr ? entityJson(target, t) : CJsonValue());
	call.reply(r);
}

void methodEntities(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	double radius = 100.0;
	if (!readNumber(call, args, "radius", s_MaxCoordinate, radius))
		return;
	std::string type = args.get("type").getString();
	std::string contains = toLowerAscii(args.get("contains").getString());
	uint max = (uint)std::max((sint64)1, std::min((sint64)1000, args.get("max").getInt(100)));
	// distance and slot
	typedef std::pair<double, uint> TFound;
	std::vector<TFound> found;
	for (uint i = 1; i < slotCount(); ++i)
	{
		CEntityCL *e = EntitiesMngr.entity(i);
		if (e == nullptr)
			continue;
		CVectorD d = e->pos() - UserEntity->pos();
		d.z = 0;
		double distance = d.norm();
		if (distance > radius)
			continue;
		if (!type.empty() && type != typeName(e))
			continue;
		if (!contains.empty() && toLowerAscii(e->getDisplayName()).find(contains) == std::string::npos)
			continue;
		found.push_back(std::make_pair(distance, i));
	}
	std::sort(found.begin(), found.end());
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < found.size() && i < max; ++i)
		list.push(entityJson(found[i].second, EntitiesMngr.entity(found[i].second)));
	CJsonValue r = CJsonValue::object();
	r.set("entities", list);
	r.set("count", (uint32)found.size());
	r.set("truncated", found.size() > max);
	r.set("self", posJson(UserEntity->pos()));
	call.reply(r);
}

void methodTarget(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (call.getArgs().get("none").getBool(false))
	{
		UserEntity->selection(CLFECOMMON::INVALID_SLOT);
		call.reply(CJsonValue::object().set("target", CJsonValue()));
		return;
	}
	uint slot;
	CEntityCL *e = findEntity(call, slot);
	if (e == nullptr || !checkSelectable(call, slot, e))
		return;
	// what a click on the entity does
	UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
	call.reply(CJsonValue::object().set("target", entityJson(slot, e)));
}

// *** the path of a move ***
//
// A move to a point goes along a planned path, in two steps. PACS's path search over the surfaces of the loaded
// retrievers (CGlobalRetriever::findPath) gives the way around walls and cliffs; it knows nothing of the walls of
// buildings (the exterior meshes of interiors, through whose doors one enters them) nor of the static primitives
// (sacks, barrels, stalls), and its path runs along the walls it goes around. So the points of that path are then
// joined by the moves a cylinder of the character's size really makes there (the collision of the retrievers, which
// has the buildings, and the static primitives as circles and boxes): a point is joined to the farthest following one
// it reaches in a straight line, and where it reaches none, a search over a grid of such moves goes around what
// is in the way. Only the retrievers loaded around the character (400 m) are known: a far target is reached in legs.

const double s_PathCell = 1.0; // metres: the cell of the grid search
const double s_PathMargin = 30.0; // metres around the start and the goal that the grid search may use
const sint32 s_PathGridMax = 200; // cells: the side of the grid search at most
const uint s_PathExpandMax = 6000; // cells the grid search expands at most
const TTime s_PathBudget = 250; // ms that a plan may take at most
const double s_PathLeg = 250.0; // metres: a target farther away is reached in legs of this length
const double s_PathGridReach = 80.0; // metres: the goal of a grid search is at most this far
const double s_PathLookAhead = 80.0; // metres: how far a straight join may go
const double s_PathPointReach = 1.0; // metres: a point of the path is passed within this distance
const double s_PathSlack = 0.6; // metres: a straight join that stops this near its end reaches it (the points of
                                // PACS's path are on the walls it goes along)

/// A static primitive in the way, as the character's cylinder meets it: a circle, or a box (half sizes along its
/// angle), grown by the radius of the cylinder
struct CPathObstacle
{
	CVectorD Pos;
	bool IsBox;
	double Radius, HalfWidth, HalfDepth, Cos, Sin;
};

/// Whether a static primitive holds the character's primitive up, as the move container tests two primitives: both
/// obstacles, the collision mask of one in the occlusion mask of the other (their heights are the caller's)
bool stopsCharacter(const NLPACS::UMovePrimitive *self, const NLPACS::UMovePrimitive *prim)
{
	if (prim == self || !self->getObstacle() || !prim->isCollisionable() || !prim->getObstacle() || prim->getReactionType() != NLPACS::UMovePrimitive::DoNothing)
		return false;
	return (self->getCollisionMask() & prim->getOcclusionMask()) != 0 || (self->getOcclusionMask() & prim->getCollisionMask()) != 0;
}

/// The collision temporary of the plans, one as they run in the main thread (some 150 KB: not on the stack)
NLPACS::CCollisionSurfaceTemp &pathCst()
{
	static NLPACS::CCollisionSurfaceTemp s_Cst;
	return s_Cst;
}

/// Plans and checks the moves of the character's cylinder: what a move to a point needs
class CPathPlanner
{
public:
	CPathPlanner()
	    : m_Retriever(nullptr)
	    , m_Radius(0.5f)
	    , m_Deadline(0)
	    , m_Tests(0)
	{
	}

	/** False when there is no collision data (no continent) or no character's primitive: no plan then. ignore is a
	 * primitive the moves go through: the entity moved to, which an NPC standing still or a prop has as a static one.
	 */
	bool init(const CVectorD &from, const CVectorD &to, const NLPACS::UMovePrimitive *ignore = nullptr)
	{
		// the client's global retriever is the one of PACS (UGlobalRetriever::createGlobalRetriever makes it): the
		// path search and the moves of a cylinder are not in the interface
		m_Retriever = static_cast<NLPACS::CGlobalRetriever *>(GR);
		const NLPACS::UMovePrimitive *self = UserEntity != nullptr ? UserEntity->getPrimitive() : nullptr;
		if (m_Retriever == nullptr || self == nullptr)
			return false;
		// a little more than the character, which the collision then does not hold up at every corner
		m_Radius = self->getRadius() + 0.1f;
		m_Deadline = CTime::getLocalTime() + s_PathBudget;
		m_Tests = 0;
		collectObstacles(self, ignore, from, to);
		return true;
	}

	/// Where the character is for the collision
	NLPACS::UGlobalPosition selfPosition() const
	{
		NLPACS::UGlobalPosition gp;
		UserEntity->getPrimitive()->getGlobalPosition(gp, dynamicWI);
		return gp;
	}

	CVectorD world(const NLPACS::UGlobalPosition &gp) const { return m_Retriever->getDoubleGlobalPosition(gp); }

	bool late() const { return CTime::getLocalTime() >= m_Deadline; }
	float radius() const { return m_Radius; }
	uint tests() const { return m_Tests; }
	uint obstacles() const { return (uint)m_Obstacles.size(); }

	/** Whether the cylinder goes from gp straight to the point to (x, y): reached is where it stops, at to unless held
	 * up by a wall, a surface too steep or a static primitive. A move held up within slack of its end reaches it.
	 */
	bool moveClear(const NLPACS::UGlobalPosition &gp, const CVectorD &to, double slack, NLPACS::UGlobalPosition &reached)
	{
		++m_Tests;
		NLPACS::CCollisionSurfaceTemp &cst = pathCst();
		CVectorD here = world(gp);
		CVectorD delta(to.x - here.x, to.y - here.y, 0);
		double length = delta.norm();
		reached = gp;
		if (length < 0.001)
			return true;
		// the static primitives: where the first one in the way is met, as a part of the move
		double limit = obstacleHit(here, to);
		// in steps of 2 m at most, as the move container moves an entity a frame at a time
		uint steps = (uint)(length * limit / 2.0) + 1;
		CVector step((float)(delta.x * limit / steps), (float)(delta.y * limit / steps), 0.0f);
		bool held = limit < 1.0;
		for (uint s = 0; s < steps; ++s)
		{
			const NLPACS::TCollisionSurfaceDescVector *cols = m_Retriever->testCylinderMove(reached, step, m_Radius, cst);
			// the first collision that stops a move as the move container takes them: no surface (a wall) or one
			// neither floor nor ceiling; the others are surfaces the move goes into
			float t = 1.0f;
			for (uint c = 0; cols != nullptr && c < cols->size(); ++c)
			{
				const NLPACS::CRetrievableSurface *surface = m_Retriever->getSurfaceById((*cols)[c].ContactSurface);
				if (surface == nullptr || !(surface->isFloor() || surface->isCeiling()))
				{
					t = (float)(*cols)[c].ContactTime;
					break;
				}
			}
			reached = m_Retriever->doMove(reached, step, t, cst);
			if (t < 1.0f)
			{
				held = true;
				break;
			}
		}
		if (!held)
			return true;
		CVectorD stop = world(reached);
		return (CVectorD(to.x, to.y, 0) - CVectorD(stop.x, stop.y, 0)).norm() <= slack;
	}

	/** Joins the points from with straight moves: each point to the farthest following one it reaches (within the
	 * look-ahead). joined gets the points reached after from; false where a point reaches not even the next one, then
	 * index is that one, and at the position joined ends.
	 */
	bool join(const std::vector<CVectorD> &points, uint &index, NLPACS::UGlobalPosition &at, std::vector<CVectorD> &joined)
	{
		while (index < points.size())
		{
			CVectorD here = world(at);
			sint best = -1;
			NLPACS::UGlobalPosition bestAt;
			for (uint j = index; j < points.size(); ++j)
			{
				if (j > index && (CVectorD(points[j].x, points[j].y, 0) - CVectorD(here.x, here.y, 0)).norm() > s_PathLookAhead)
					break;
				NLPACS::UGlobalPosition reached;
				if (!moveClear(at, points[j], s_PathSlack, reached))
					break;
				best = (sint)j;
				bestAt = reached;
			}
			if (best < 0)
				return false;
			at = bestAt;
			joined.push_back(world(at));
			index = (uint)best + 1;
		}
		return true;
	}

	/** The grid search from at to goal: the moves of the cylinder from cell to cell (the 8 neighbours). path gets the
	 * cells from at to the one nearest the goal, then the goal if a straight move reaches it; true then. When the
	 * search ends on its bounds first (cells, time), path goes to the cell nearest to the goal and partial is set.
	 */
	bool gridSearch(const NLPACS::UGlobalPosition &start, const CVectorD &goal, std::vector<CVectorD> &path, NLPACS::UGlobalPosition &end, bool &partial)
	{
		partial = false;
		CVectorD from = world(start);
		double minX = std::min(from.x, goal.x) - s_PathMargin, minY = std::min(from.y, goal.y) - s_PathMargin;
		sint32 width = std::min(s_PathGridMax, (sint32)((std::max(from.x, goal.x) + s_PathMargin - minX) / s_PathCell) + 1);
		sint32 height = std::min(s_PathGridMax, (sint32)((std::max(from.y, goal.y) + s_PathMargin - minY) / s_PathCell) + 1);
		std::vector<sint32> cells(width * height, -1);
		std::vector<CGridNode> nodes;
		typedef std::pair<double, sint32> TOpen;
		std::priority_queue<TOpen, std::vector<TOpen>, std::greater<TOpen> > open;

		sint32 sx = (sint32)((from.x - minX) / s_PathCell), sy = (sint32)((from.y - minY) / s_PathCell);
		if (sx < 0 || sy < 0 || sx >= width || sy >= height)
			return false;
		CGridNode first;
		first.X = sx;
		first.Y = sy;
		first.Parent = -1;
		first.G = 0;
		first.Closed = false;
		first.Pos = start;
		first.World = from;
		nodes.push_back(first);
		cells[sy * width + sx] = 0;
		open.push(TOpen(heuristic(from, goal), 0));

		sint32 best = 0, found = -1;
		double bestH = heuristic(from, goal);
		uint expanded = 0;
		static const sint32 dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const sint32 dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		while (!open.empty())
		{
			sint32 n = open.top().second;
			open.pop();
			if (nodes[n].Closed)
				continue;
			nodes[n].Closed = true;
			CVectorD here = nodes[n].World;
			double h = heuristic(here, goal);
			if (h < bestH)
			{
				bestH = h;
				best = n;
			}
			// near enough: the goal in a straight move
			NLPACS::UGlobalPosition reached;
			if (h <= 4.0 * s_PathCell && moveClear(nodes[n].Pos, goal, s_PathSlack, reached))
			{
				found = n;
				end = reached;
				break;
			}
			if (++expanded > s_PathExpandMax || late())
				break;
			for (uint k = 0; k < 8; ++k)
			{
				sint32 x = nodes[n].X + dx[k], y = nodes[n].Y + dy[k];
				if (x < 0 || y < 0 || x >= width || y >= height)
					continue;
				sint32 m = cells[y * width + x];
				if (m >= 0 && nodes[m].Closed)
					continue;
				double g = nodes[n].G + ((dx[k] != 0 && dy[k] != 0) ? 1.41421356 : 1.0) * s_PathCell;
				if (m >= 0 && g >= nodes[m].G)
					continue;
				CVectorD centre(minX + (x + 0.5) * s_PathCell, minY + (y + 0.5) * s_PathCell, here.z);
				if (!moveClear(nodes[n].Pos, centre, 0.0, reached))
					continue;
				if (m < 0)
				{
					CGridNode node;
					node.X = x;
					node.Y = y;
					node.Closed = false;
					m = (sint32)nodes.size();
					nodes.push_back(node);
					cells[y * width + x] = m;
				}
				nodes[m].Parent = n;
				nodes[m].G = g;
				nodes[m].Pos = reached;
				nodes[m].World = world(reached);
				open.push(TOpen(g + heuristic(nodes[m].World, goal), m));
			}
		}
		sint32 last = found >= 0 ? found : best;
		partial = found < 0;
		if (partial)
			end = nodes[best].Pos;
		std::vector<CVectorD> reversed;
		for (sint32 n = last; n >= 0; n = nodes[n].Parent)
			reversed.push_back(nodes[n].World);
		path.assign(reversed.rbegin(), reversed.rend());
		if (!partial)
			path.push_back(world(end));
		return !partial || last != 0;
	}

private:
	struct CGridNode
	{
		sint32 X, Y, Parent;
		double G;
		bool Closed;
		NLPACS::UGlobalPosition Pos;
		CVectorD World;
	};

	static double heuristic(const CVectorD &a, const CVectorD &b)
	{
		// the octile distance, which the 8 moves make
		double dx = fabs(a.x - b.x), dy = fabs(a.y - b.y);
		return std::max(dx, dy) + (1.41421356 - 1.0) * std::min(dx, dy);
	}

	/// The static primitives near the way that hold the character up (stopsCharacter), at the height of the way
	void collectObstacles(const NLPACS::UMovePrimitive *self, const NLPACS::UMovePrimitive *ignore, const CVectorD &from, const CVectorD &to)
	{
		m_Obstacles.clear();
		if (PACS == nullptr)
			return;
		double minX = std::min(from.x, to.x) - s_PathMargin - RYZOM_PACS_PRIMITIVE_SIZE_MAX, maxX = std::max(from.x, to.x) + s_PathMargin + RYZOM_PACS_PRIMITIVE_SIZE_MAX;
		double minY = std::min(from.y, to.y) - s_PathMargin - RYZOM_PACS_PRIMITIVE_SIZE_MAX, maxY = std::max(from.y, to.y) + s_PathMargin + RYZOM_PACS_PRIMITIVE_SIZE_MAX;
		std::vector<const NLPACS::UMovePrimitive *> prims;
		PACS->getPrimitives(prims);
		for (uint i = 0; i < prims.size(); ++i)
		{
			const NLPACS::UMovePrimitive *prim = prims[i];
			if (prim == ignore || !stopsCharacter(self, prim))
				continue;
			uint8 wi = prim->getFirstWorldImageV();
			CVectorD p = prim->getFinalPosition(wi);
			if (p.x < minX || p.x > maxX || p.y < minY || p.y > maxY)
				continue;
			// below the feet or above the head (with some room for the ground going up or down on the way)
			if (p.z + prim->getHeight() < from.z - 0.5 || p.z > from.z + self->getHeight() + 0.5)
				continue;
			CPathObstacle o;
			o.Pos = p;
			o.IsBox = prim->getPrimitiveType() == NLPACS::UMovePrimitive::_2DOrientedBox;
			o.Radius = prim->getRadius() + m_Radius;
			float width = 0, depth = 0;
			if (o.IsBox)
				prim->getSize(width, depth);
			o.HalfWidth = width * 0.5 + m_Radius;
			o.HalfDepth = depth * 0.5 + m_Radius;
			double angle = prim->getOrientation(wi);
			o.Cos = cos(angle);
			o.Sin = sin(angle);
			m_Obstacles.push_back(o);
		}
	}

	/// How far (0 to 1) the move a-b goes before a static primitive holds it up: 1 for none. One the move starts in
	/// is left out, as the move container pushes the character out of it.
	double obstacleHit(const CVectorD &a, const CVectorD &b) const
	{
		double first = 1.0;
		for (uint i = 0; i < m_Obstacles.size(); ++i)
		{
			const CPathObstacle &o = m_Obstacles[i];
			double ax = a.x - o.Pos.x, ay = a.y - o.Pos.y, dx = b.x - a.x, dy = b.y - a.y;
			double t = 1.0;
			if (o.IsBox)
			{
				// in the frame of the box: where the move enters it (the slabs of its two axes)
				double lax = ax * o.Cos + ay * o.Sin, lay = -ax * o.Sin + ay * o.Cos;
				double ldx = dx * o.Cos + dy * o.Sin, ldy = -dx * o.Sin + dy * o.Cos;
				if (fabs(lax) < o.HalfWidth && fabs(lay) < o.HalfDepth)
					continue;
				double t0 = 0.0, t1 = 1.0;
				if (!slab(lax, ldx, o.HalfWidth, t0, t1) || !slab(lay, ldy, o.HalfDepth, t0, t1))
					continue;
				t = t0;
			}
			else
			{
				double c = ax * ax + ay * ay - o.Radius * o.Radius;
				if (c < 0)
					continue;
				double qa = dx * dx + dy * dy, qb = 2 * (ax * dx + ay * dy);
				double disc = qb * qb - 4 * qa * c;
				if (qa <= 0 || disc < 0)
					continue;
				t = (-qb - sqrt(disc)) / (2 * qa);
				if (t < 0 || t > 1)
					continue;
			}
			first = std::min(first, t);
		}
		return first;
	}

	static bool slab(double start, double delta, double half, double &t0, double &t1)
	{
		if (fabs(delta) < 1e-9)
			return fabs(start) < half;
		double ta = (-half - start) / delta, tb = (half - start) / delta;
		if (ta > tb)
			std::swap(ta, tb);
		t0 = std::max(t0, ta);
		t1 = std::min(t1, tb);
		return t0 <= t1;
	}

	NLPACS::CGlobalRetriever *m_Retriever;
	float m_Radius;
	TTime m_Deadline;
	uint m_Tests;
	std::vector<CPathObstacle> m_Obstacles;
};

/// A planned path: its points (after the character's position) and how it was made
struct CPathPlan
{
	std::vector<CVectorD> Points;
	// where the character was, and the end of this plan: the target, or the end of a leg toward a far one
	CVectorD Start, End;
	bool Leg;
	// "surfaces" (PACS's path search found one), "straight" (none, or no need), "none" (no collision data)
	std::string Search;
	// the points reach the end of the plan; else they end where the moves found were held up
	bool Complete;
	uint GridSearches;
	TTime Ms;
	uint Tests;
	uint Obstacles;

	CPathPlan()
	    : Leg(false)
	    , Complete(false)
	    , GridSearches(0)
	    , Ms(0)
	    , Tests(0)
	    , Obstacles(0)
	{
	}
};

/** Moves the corners of a path away from what it goes around, by offset: PACS's path goes along the walls, where the
 * character's cylinder cannot be. At a corner the path turns around something on the inner side of the turn; the
 * point goes the other way, along the bisector. The last point is the end of the path and stays.
 */
void offsetCorners(const CVectorD &from, std::vector<CVectorD> &points, double offset)
{
	std::vector<CVectorD> moved = points;
	for (uint i = 0; i + 1 < points.size(); ++i)
	{
		const CVectorD &prev = i > 0 ? points[i - 1] : from;
		CVectorD a(prev.x - points[i].x, prev.y - points[i].y, 0), b(points[i + 1].x - points[i].x, points[i + 1].y - points[i].y, 0);
		if (a.norm() < 0.01 || b.norm() < 0.01)
			continue;
		a.normalize();
		b.normalize();
		CVectorD inner = a + b;
		// nearly straight on: no corner
		if (inner.norm() < 0.1)
			continue;
		inner.normalize();
		moved[i] = points[i] - inner * offset;
	}
	points.swap(moved);
}

/** Plans the way of the character to target (x, y): see "the path of a move" above. Without collision data the plan
 * is the straight line. ignore: the primitive of the entity moved to (CPathPlanner::init).
 */
void planPath(const CVectorD &target, CPathPlan &plan, const NLPACS::UMovePrimitive *ignore)
{
	TTime start = CTime::getLocalTime();
	CVectorD from = UserEntity->pos();
	CVectorD flat(target.x - from.x, target.y - from.y, 0);
	double distance = flat.norm();
	plan = CPathPlan();
	plan.Start = from;
	plan.End = CVectorD(target.x, target.y, from.z);
	if (distance > s_PathLeg)
	{
		plan.End = from + flat * (s_PathLeg / distance);
		plan.End.z = from.z;
		plan.Leg = true;
	}
	CPathPlanner planner;
	if (!planner.init(from, plan.End, ignore))
	{
		plan.Search = "none";
		plan.Points.push_back(plan.End);
		plan.Complete = true;
		return;
	}
	NLPACS::UGlobalPosition at = planner.selfPosition();
	NLPACS::CGlobalRetriever *gr = static_cast<NLPACS::CGlobalRetriever *>(GR);

	// the way over the surfaces, if PACS finds one: its points, the character's position first
	std::vector<CVectorD> points;
	NLPACS::UGlobalPosition end = gr->retrievePosition(plan.End);
	NLPACS::CGlobalRetriever::CGlobalPath surfaces;
	if (at.InstanceId >= 0 && end.InstanceId >= 0 && gr->findPath(at, end, surfaces))
	{
		plan.Search = "surfaces";
		for (uint i = 0; i < surfaces.size(); ++i)
		{
			const NLPACS::CRetrieverInstance &instance = gr->getInstance(surfaces[i].InstanceId);
			for (uint j = 0; j < surfaces[i].Path.size(); ++j)
			{
				CVectorD p = instance.getDoubleGlobalPosition(surfaces[i].Path[j].unpack3f());
				if (points.empty() || (CVectorD(p.x, p.y, 0) - CVectorD(points.back().x, points.back().y, 0)).norm() > 0.05)
					points.push_back(p);
			}
		}
		// the first is where the character is, the last is the end
		if (!points.empty())
			points.erase(points.begin());
		if (!points.empty())
			points.pop_back();
	}
	else
	{
		plan.Search = "straight";
	}
	points.push_back(plan.End);
	offsetCorners(from, points, planner.radius() + 0.2);

	// the points joined by the moves the cylinder makes, around what is in the way where it reaches no next point
	uint index = 0;
	for (uint round = 0; index < points.size() && round < 16; ++round)
	{
		if (planner.join(points, index, at, plan.Points))
			break;
		if (planner.late())
			break;
		// the farthest point within the reach of a grid search, or the way to the next one cut there
		CVectorD here = planner.world(at);
		uint goalIndex = index;
		for (uint j = index + 1; j < points.size() && (CVectorD(points[j].x, points[j].y, 0) - CVectorD(here.x, here.y, 0)).norm() <= s_PathGridReach; ++j)
			goalIndex = j;
		CVectorD goal = points[goalIndex];
		CVectorD toGoal(goal.x - here.x, goal.y - here.y, 0);
		bool cut = toGoal.norm() > s_PathGridReach;
		if (cut)
			goal = here + toGoal * (s_PathGridReach / toGoal.norm());
		std::vector<CVectorD> detour;
		NLPACS::UGlobalPosition detourEnd;
		bool partial = false;
		++plan.GridSearches;
		if (!planner.gridSearch(at, goal, detour, detourEnd, partial))
			break;
		// the cells of the detour joined again by straight moves (the first is where it starts)
		uint detourIndex = 1;
		NLPACS::UGlobalPosition detourAt = at;
		if (!planner.join(detour, detourIndex, detourAt, plan.Points))
		{
			// the cells are moves of the cylinder: they join, but for a slack
			for (uint j = detourIndex; j < detour.size(); ++j)
				plan.Points.push_back(detour[j]);
		}
		at = detourEnd;
		if (partial)
			break;
		if (!cut)
			index = goalIndex + 1;
	}
	CVectorD last = plan.Points.empty() ? from : plan.Points.back();
	plan.Complete = (CVectorD(last.x, last.y, 0) - CVectorD(plan.End.x, plan.End.y, 0)).norm() <= s_PathSlack + 0.1;
	plan.Ms = CTime::getLocalTime() - start;
	plan.Tests = planner.tests();
	plan.Obstacles = planner.obstacles();
}

CJsonValue pathJson(const CPathPlan &plan, uint replans, uint legs)
{
	CJsonValue o = CJsonValue::object();
	o.set("search", plan.Search);
	o.set("complete", plan.Complete);
	if (plan.Leg)
		o.set("leg_end", posJson(plan.End));
	CJsonValue points = CJsonValue::array();
	double length = 0;
	CVectorD prev = plan.Start;
	for (uint i = 0; i < plan.Points.size(); ++i)
	{
		const CVectorD &p = plan.Points[i];
		length += (CVectorD(p.x, p.y, 0) - CVectorD(prev.x, prev.y, 0)).norm();
		prev = p;
		if (i < 64)
		{
			CJsonValue xy = CJsonValue::array();
			xy.push(CJsonValue(round2(p.x)));
			xy.push(CJsonValue(round2(p.y)));
			points.push(xy);
		}
	}
	o.set("point_count", (uint32)plan.Points.size());
	o.set("points", points);
	o.set("length", round2(length));
	o.set("grid_searches", plan.GridSearches);
	o.set("moves_tested", plan.Tests);
	o.set("static_primitives", plan.Obstacles);
	o.set("plan_ms", (sint64)plan.Ms);
	o.set("replans", replans);
	o.set("legs_before", legs);
	return o;
}

class CMoveData;
/// The go_to under way: one at a time, as the character has one move
CMoveData *s_Move = nullptr;

/// A move under way: to an entity through the client's move, or to a point by turning and walking
class CMoveData : public ICtrlCallData
{
public:
	CCtrlCall *Call;
	bool ToEntity;
	uint Slot;
	CVectorD Point;
	double Distance;
	// to an entity: stop within this many metres of it (0: go to the client's stop place)
	double Range;
	TTime Deadline;
	TTime LastProgress;
	double BestDistance;
	// where the character was at the last poll
	CVectorD LastPos;
	// the autowalk is this move's: a move that never started, or that ended, leaves the player's own alone
	bool Walking;
	// the move may go along a planned path ("path" of the call); it does while Pathing: to a point always, to an
	// entity until a straight move reaches it, then the client's move takes over
	bool UsePath;
	bool Pathing;
	CPathPlan Plan;
	// the point of the plan walked to, how near the character came to it and when
	uint Next;
	double BestToNext;
	TTime NextProgress;
	// when the character last looked for a later point it reaches straight, and for the entity
	TTime LastLook;
	TTime LastEntityLook;
	uint Replans;
	// the legs walked to the end before the one planned last
	uint Legs;
	// where the entity was when its path was planned, when it was planned again for the entity's moves, and the
	// nearest the character came to it then
	CVectorD PlannedFor;
	TTime LastEntityReplan;
	double BestToEntity;
	// the move ends when something starts fighting the character ("stop_when_attacked"); those fighting it when the
	// move began, and still now, do not end it (a move away from them); the slot of the one that ended it
	bool StopWhenAttacked;
	std::vector<uint> Attackers;
	uint Attacker;

	CMoveData(CCtrlCall &call)
	    : Call(&call)
	    , ToEntity(false)
	    , Slot(0)
	    , Distance(0)
	    , Range(0)
	    , Deadline(0)
	    , LastProgress(0)
	    , BestDistance(0)
	    , Walking(false)
	    , UsePath(false)
	    , Pathing(false)
	    , Next(0)
	    , BestToNext(0)
	    , NextProgress(0)
	    , LastLook(0)
	    , LastEntityLook(0)
	    , Replans(0)
	    , Legs(0)
	    , LastEntityReplan(0)
	    , BestToEntity(0)
	    , StopWhenAttacked(true)
	    , Attacker(CLFECOMMON::INVALID_SLOT)
	{
	}

	~CMoveData()
	{
		if (s_Move == this)
			s_Move = nullptr;
		if (Walking && UserEntity != nullptr)
			UserControls.autowalkState(false);
	}
};

// a path walked that gains on none of its points this long is planned again from where the character is
const TTime s_PathStall = 2000;
// and so many times at most: then the move is blocked
const uint s_PathReplansMax = 4;
// ms between two looks for a later point of the path the character reaches straight
const TTime s_PathLookEvery = 500;
// a path to an entity that moved this far is planned again, at most this often (ms); one that brought the character
// no nearer to the entity counts with the replans of the move
const double s_PathEntityMoved = 5.0;
const TTime s_PathEntityReplanEvery = 3000;
// metres from an entity within which a straight move counts as reaching it: the moves of the cylinder meet no
// moving primitive, so one that is not held up reaches the entity's centre
const double s_PathEntityReach = 1.0;

CEntityCL *moveEntity(const CMoveData &data)
{
	return data.Slot < slotCount() ? EntitiesMngr.entity(data.Slot) : nullptr;
}

double moveDistance(const CMoveData &data)
{
	CVectorD target = data.Point;
	if (data.ToEntity)
	{
		CEntityCL *e = moveEntity(data);
		if (e == nullptr)
			return -1;
		target = e->pos();
	}
	CVectorD d = target - UserEntity->pos();
	d.z = 0;
	return d.norm();
}

/// The distance from the character to where the client's move to an entity stops (CUserEntity::applyMotion): the place
/// a melee attacker takes, the size of the entity and the reach of the character away from it
double distanceToStop(CEntityCL *e)
{
	CVectorD toEntity = e->pos() - UserEntity->pos();
	toEntity.z = 0;
	if (toEntity == CVectorD::Null)
		toEntity = UserEntity->front();
	CVectorD stop = e->getAttackerPos(atan2(toEntity.y, toEntity.x), UserEntity->attackRadius() + ClientCfg.AttackDist);
	CVectorD d = stop - UserEntity->pos();
	d.z = 0;
	return d.norm();
}

void turnToward(const CVectorD &point)
{
	CVectorD d = point - UserEntity->pos();
	if (d.x == 0 && d.y == 0)
		return;
	UserEntity->rotate((float)normaliseRadians(atan2(d.y, d.x) - UserEntity->frontYaw()));
}

double flatDistance(const CVectorD &a, const CVectorD &b)
{
	return (CVectorD(a.x, a.y, 0) - CVectorD(b.x, b.y, 0)).norm();
}

/// Whether a straight move of the character reaches the entity within slack (true without collision data)
bool straightReaches(CEntityCL *e, double slack)
{
	CPathPlanner planner;
	CVectorD to = e->pos();
	if (!planner.init(UserEntity->pos(), to, e->getPrimitive()))
		return true;
	NLPACS::UGlobalPosition reached;
	return planner.moveClear(planner.selfPosition(), to, slack, reached);
}

/// Plans the path of the move again from where the character is, to its point or its entity
void replanMove(CMoveData &data, TTime now)
{
	CVectorD target = data.Point;
	const NLPACS::UMovePrimitive *ignore = nullptr;
	if (data.ToEntity)
	{
		CEntityCL *e = moveEntity(data);
		if (e != nullptr)
		{
			target = e->pos();
			ignore = e->getPrimitive();
		}
	}
	planPath(target, data.Plan, ignore);
	// nothing found at all: the straight line, which the stall then ends
	if (data.Plan.Points.empty())
		data.Plan.Points.push_back(data.Plan.End);
	data.PlannedFor = target;
	data.Next = 0;
	data.BestToNext = flatDistance(UserEntity->pos(), data.Plan.Points[0]);
	data.NextProgress = now;
	data.LastLook = now;
}

/// Walks the path of the move a poll further: passes the points reached, takes a later point the character reaches
/// straight, plans again when the walk stalls or comes to the end of a leg. A result word when the move ends, else
/// nullptr.
const char *walkPath(CMoveData &data, TTime now)
{
	CVectorD pos = UserEntity->pos();
	std::vector<CVectorD> &points = data.Plan.Points;
	while (data.Next + 1 < points.size() && flatDistance(pos, points[data.Next]) <= s_PathPointReach)
	{
		++data.Next;
		data.BestToNext = flatDistance(pos, points[data.Next]);
		data.NextProgress = now;
	}
	// at the end of a plan that is a leg, or that was held up short of its end: the next plan sees farther, as the
	// retrievers around the character are loaded where it now is
	bool atLast = data.Next + 1 == points.size() && flatDistance(pos, points[data.Next]) <= s_PathPointReach;
	if (atLast && (data.Plan.Leg || !data.Plan.Complete))
	{
		// a plan held up short of its end gives the same plan from there: that counts as a stall
		if (!data.Plan.Complete && ++data.Replans > s_PathReplansMax)
			return "blocked";
		if (data.Plan.Complete)
			++data.Legs;
		replanMove(data, now);
		pos = UserEntity->pos();
	}
	if (now - data.LastLook >= s_PathLookEvery && data.Next + 1 < points.size())
	{
		data.LastLook = now;
		CPathPlanner planner;
		CEntityCL *e = data.ToEntity ? moveEntity(data) : nullptr;
		if (planner.init(pos, points.back(), e != nullptr ? e->getPrimitive() : nullptr))
		{
			NLPACS::UGlobalPosition self = planner.selfPosition(), reached;
			for (uint j = std::min((uint)points.size() - 1, data.Next + 4); j > data.Next; --j)
				if (flatDistance(pos, points[j]) <= s_PathLookAhead && planner.moveClear(self, points[j], s_PathSlack, reached))
				{
					data.Next = j;
					data.BestToNext = flatDistance(pos, points[j]);
					data.NextProgress = now;
					break;
				}
		}
	}
	double toNext = flatDistance(pos, points[data.Next]);
	if (toNext < data.BestToNext - 0.2)
	{
		data.BestToNext = toNext;
		data.NextProgress = now;
	}
	else if (now - data.NextProgress > s_PathStall)
	{
		if (++data.Replans > s_PathReplansMax)
			return "blocked";
		replanMove(data, now);
	}
	turnToward(data.Plan.Points[data.Next]);
	return nullptr;
}

/// The move to an entity goes on with the client's move: what a click and a double click on it do. select makes the
/// entity the target first, at the start of a move; a path hands over with the target as it is (the entity, or the
/// move has ended on a target changed)
void startEntityMove(CMoveData &data, bool select)
{
	if (data.Walking && UserControls.autowalkState())
		UserControls.autowalkState(false);
	data.Walking = false;
	data.Pathing = false;
	if (select && UserEntity->selection() != data.Slot)
		UserEntity->selection((CLFECOMMON::TCLEntityId)data.Slot);
	UserEntity->moveTo((CLFECOMMON::TCLEntityId)data.Slot, data.Distance, CUserEntity::None);
	data.BestDistance = moveDistance(data);
	data.LastProgress = CTime::getLocalTime();
}

/// Whether the client's move to an entity is still the one of this go_to: the move goes to the target, so a move the
/// player started to another target is not
bool ownEntityMove(const CMoveData &data)
{
	return data.ToEntity && !data.Pathing && UserEntity->moveTo() && UserEntity->targetSlot() == data.Slot;
}

/// The entities that fight the character: in a fight with it as their target; a player in a fight who selects it (a
/// team mate healing it) only when hostile (PvP, a duel); an NPC or a creature whether it can be attacked or not
void listAttackers(std::vector<uint> &slots)
{
	slots.clear();
	if (UserEntity == nullptr)
		return;
	for (uint slot = 0; slot < slotCount(); ++slot)
	{
		if (slot == UserEntity->slot())
			continue;
		CEntityCL *e = EntitiesMngr.entity(slot);
		if (e == nullptr || e->isDead() || e->targetSlot() != UserEntity->slot())
			continue;
		if (e->isPlayer() && !e->isEnemy())
			continue;
		if (e->mode() != MBEHAV::COMBAT && e->mode() != MBEHAV::COMBAT_FLOAT)
			continue;
		slots.push_back(slot);
	}
}

/// Answers a go_to and ends its move: only its own, as one the player started since (another target, the autowalk
/// turned off) is theirs
void finishMove(CCtrlCall &call, CMoveData &data, const char *result)
{
	if (ownEntityMove(data))
		UserEntity->resetAnyMoveTo();
	else if (data.Walking && UserControls.autowalkState())
		UserControls.autowalkState(false);
	data.Walking = false;
	if (s_Move == &data)
		s_Move = nullptr;
	CJsonValue r = CJsonValue::object();
	r.set("result", result);
	r.set("pos", posJson(UserEntity->pos()));
	double distance = moveDistance(data);
	if (distance >= 0)
		r.set("distance", round2(distance));
	CEntityCL *e = data.ToEntity ? moveEntity(data) : nullptr;
	if (e != nullptr)
		r.set("distance_to_stop", round2(distanceToStop(e)));
	if (data.Attacker != CLFECOMMON::INVALID_SLOT)
	{
		CEntityCL *a = EntitiesMngr.entity(data.Attacker);
		r.set("attacker", a != nullptr ? entityJson(data.Attacker, a) : CJsonValue::object().set("slot", data.Attacker));
	}
	if (!data.Plan.Search.empty())
		r.set("path", pathJson(data.Plan, data.Replans, data.Legs));
	else if (data.UsePath && data.ToEntity)
		r.set("path", "not needed: a straight move reached the entity");
	r.set("elapsed_ms", (sint64)call.getElapsed());
	call.reply(r);
}

void methodGoTo(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (UserEntity->isDead())
	{
		call.fail("the character is dead: it respawns or is revived first");
		return;
	}
	const CJsonValue &args = call.getArgs();
	double distance = 2.0, timeout = 60.0, range = 0.0;
	if (!readNumber(call, args, "distance", 1000, distance) || !readNumber(call, args, "timeout_seconds", 1e6, timeout)
	    || !readNumber(call, args, "range", 1000, range))
		return;
	const CJsonValue &pathArg = args.get("path");
	if (!pathArg.isNull() && !pathArg.isBool())
	{
		call.fail("path is true (the default: a planned path around what is in the way) or false (straight)");
		return;
	}
	bool usePath = pathArg.getBool(true);
	const CJsonValue &attackedArg = args.get("stop_when_attacked");
	if (!attackedArg.isNull() && !attackedArg.isBool())
	{
		call.fail("stop_when_attacked is true (the default: the move ends when something starts fighting the character) or false");
		return;
	}
	bool stopWhenAttacked = attackedArg.getBool(true);
	bool toPoint = !args.get("x").isNull() || !args.get("y").isNull();
	double x = 0, y = 0;
	uint slot = 0;
	if (toPoint)
	{
		if (!readPoint(call, args, x, y))
			return;
	}
	else
	{
		CEntityCL *e = findEntity(call, slot);
		if (e == nullptr)
			return;
		if (e == UserEntity)
		{
			call.fail("that is the character itself");
			return;
		}
		if (!checkSelectable(call, slot, e))
			return;
	}
	// one move at a time, as the character has one: the open one ends here
	if (s_Move != nullptr)
		finishMove(*s_Move->Call, *s_Move, "replaced by another world.go_to");
	CMoveData *data = new CMoveData(call);
	TTime now = CTime::getLocalTime();
	data->Distance = std::max(0.5, distance);
	data->Range = std::max(0.0, range);
	data->Deadline = now + (TTime)(std::max(1.0, std::min(600.0, timeout)) * 1000.0);
	data->LastProgress = now;
	data->LastPos = UserEntity->pos();
	data->UsePath = usePath;
	data->StopWhenAttacked = stopWhenAttacked;
	listAttackers(data->Attackers);
	if (toPoint)
	{
		data->Point = CVectorD(x, y, UserEntity->pos().z);
		if (usePath)
		{
			data->Pathing = true;
			replanMove(*data, now);
			turnToward(data->Plan.Points[0]);
		}
		else
		{
			turnToward(data->Point);
		}
		UserControls.autowalkState(true);
		data->Walking = true;
	}
	else
	{
		data->ToEntity = true;
		data->Slot = slot;
		// already within the range asked for: the entity becomes the target, as a click makes it, and the character
		// stays where it is
		if (data->Range > 0 && moveDistance(*data) >= 0 && moveDistance(*data) <= data->Range)
		{
			if (UserEntity->selection() != slot)
				UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
			finishMove(call, *data, "arrived");
			delete data;
			return;
		}
		CEntityCL *e = EntitiesMngr.entity(slot);
		// a path while a straight move does not reach the entity; then, or at once, the client's move
		if (usePath && !straightReaches(e, s_PathEntityReach))
		{
			data->Pathing = true;
			if (UserEntity->selection() != slot)
				UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
			replanMove(*data, now);
			data->LastEntityReplan = now;
			data->BestToEntity = moveDistance(*data);
			turnToward(data->Plan.Points[0]);
			UserControls.autowalkState(true);
			data->Walking = true;
		}
		else
		{
			startEntityMove(*data, true);
		}
	}
	data->BestDistance = moveDistance(*data);
	call.setData(data);
	s_Move = data;
}

void pollGoTo(CCtrlCall &call)
{
	CMoveData &data = *static_cast<CMoveData *>(call.getData());
	if (UserEntity == nullptr || !FarTP.isIngame())
	{
		call.fail("the character left the game during the move");
		return;
	}
	// a loading screen, or a jump between two polls that no run makes, is a teleport: the move asked for has no
	// meaning at the new place
	CVectorD moved = UserEntity->pos() - data.LastPos;
	moved.z = 0;
	if (!isInterfaceAvailable() || moved.norm() > s_TeleportJump)
	{
		finishMove(call, data, "teleported");
		return;
	}
	data.LastPos = UserEntity->pos();
	if (UserEntity->isDead())
	{
		finishMove(call, data, "the character died");
		return;
	}
	// something that starts fighting the character ends the move, so the caller answers it at once; the entity the
	// move goes to does not (the move is to reach it)
	if (data.StopWhenAttacked)
	{
		std::vector<uint> attackers;
		listAttackers(attackers);
		for (uint i = 0; i < attackers.size(); ++i)
		{
			if (data.ToEntity && attackers[i] == data.Slot)
				continue;
			if (std::find(data.Attackers.begin(), data.Attackers.end(), attackers[i]) == data.Attackers.end())
			{
				data.Attacker = attackers[i];
				finishMove(call, data, "attacked");
				return;
			}
		}
		// one that stops fighting and starts again ends the move then
		data.Attackers.swap(attackers);
	}
	double distance = moveDistance(data);
	if (distance < 0)
	{
		finishMove(call, data, "the entity left the vision");
		return;
	}
	TTime now = CTime::getLocalTime();
	if (data.ToEntity && data.Pathing)
	{
		if (!UserControls.autowalkState())
		{
			finishMove(call, data, "interrupted");
			return;
		}
		// the move is to the target it was given: another one selected since is the player's
		if (UserEntity->selection() != data.Slot)
		{
			finishMove(call, data, "target changed");
			return;
		}
		// within the range asked for, the move ends there, as with the client's move
		if (data.Range > 0 && distance <= data.Range)
		{
			finishMove(call, data, "arrived");
			return;
		}
		// at the client's stop place for the entity (a merchant across his counter), or with the entity in reach of a
		// straight move: the client's move takes over, and ends at once in the first case, there
		CEntityCL *e = moveEntity(data);
		bool handOver = distanceToStop(e) <= data.Distance + 0.3;
		if (!handOver && now - data.LastEntityLook >= s_PathLookEvery)
		{
			data.LastEntityLook = now;
			handOver = straightReaches(e, s_PathEntityReach);
		}
		if (handOver)
		{
			startEntityMove(data, false);
			return;
		}
		if (flatDistance(e->pos(), data.PlannedFor) > s_PathEntityMoved && now - data.LastEntityReplan >= s_PathEntityReplanEvery)
		{
			// an entity the character comes no nearer to (out of reach, or faster) ends in a blocked move
			if (distance < data.BestToEntity - 1.0)
				data.BestToEntity = distance;
			else if (++data.Replans > s_PathReplansMax)
			{
				finishMove(call, data, "blocked");
				return;
			}
			data.LastEntityReplan = now;
			replanMove(data, now);
		}
	}
	else if (data.ToEntity)
	{
		// the client's move ends by itself where it stops for that entity (distanceToStop), or held up within distance
		// of it; a movement key or another action ends it too
		if (!UserEntity->moveTo())
		{
			bool there = distanceToStop(moveEntity(data)) <= data.Distance + 0.3 || (data.Range > 0 && distance <= data.Range);
			finishMove(call, data, there ? "arrived" : "interrupted");
			return;
		}
		if (UserEntity->targetSlot() != data.Slot)
		{
			finishMove(call, data, "target changed");
			return;
		}
		// within the range asked for (a spell's reach), the move ends there, before the client's stop place
		if (data.Range > 0 && distance <= data.Range)
		{
			finishMove(call, data, "arrived");
			return;
		}
	}
	else
	{
		if (!UserControls.autowalkState())
		{
			finishMove(call, data, "interrupted");
			return;
		}
		if (distance <= data.Distance + 0.3)
		{
			finishMove(call, data, "arrived");
			return;
		}
	}
	if (data.Pathing)
	{
		// a path stalls on its points (walkPath): the distance to the target may grow on the way around
		const char *result = walkPath(data, now);
		if (result != nullptr)
		{
			finishMove(call, data, result);
			return;
		}
	}
	else
	{
		// a move that gains nothing for three seconds is stuck against something
		if (distance < data.BestDistance - 0.2)
		{
			data.BestDistance = distance;
			data.LastProgress = now;
		}
		else if (now - data.LastProgress > 3000)
		{
			finishMove(call, data, "blocked");
			return;
		}
	}
	if (now >= data.Deadline)
	{
		finishMove(call, data, "timed out");
		return;
	}
	if (!data.ToEntity && !data.Pathing)
		turnToward(data.Point);
}

void cancelGoTo(CCtrlCall &call)
{
	// the autowalk of a move to a point stops with the data
	CMoveData *data = static_cast<CMoveData *>(call.getData());
	if (data != nullptr && UserEntity != nullptr && ownEntityMove(*data))
		UserEntity->resetAnyMoveTo();
}

void methodStop(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	bool ended = s_Move != nullptr;
	if (ended)
		finishMove(*s_Move->Call, *s_Move, "stopped by world.stop");
	UserEntity->resetAnyMoveTo();
	UserControls.autowalkState(false);
	call.reply(CJsonValue::object().set("pos", posJson(UserEntity->pos())).set("ended_go_to", ended));
}

CJsonValue cameraJson();

class CTurnData;
/// The turn under way: one at a time, as the character and the camera have one heading each
CTurnData *s_Turn = nullptr;

/// A turn of the character and the camera spread over a time, as a player's mouse makes it, eased in and out: from
/// where they were when the call came to where it asks (world.face, camera.set); the call answers at its end
class CTurnData : public ICtrlCallData
{
public:
	CCtrlCall *Call;
	// the answer is world.face's (the heading) or camera.set's (the camera)
	bool Face;
	TTime Duration;
	bool TurnCharacter;
	double Yaw0, YawDelta;
	bool TurnCamera;
	double CameraYaw0, CameraYawTarget;
	bool Pitch;
	double Pitch0, PitchTarget;
	bool Distance;
	double Distance0, DistanceTarget;
	// what the last frame of the turn left, to see the player's mouse or keys, or a teleport, in the next one
	bool Applied;
	double LastYaw, LastCameraYaw, LastPitch, LastDistance;
	CVectorD LastPos;

	CTurnData(CCtrlCall &call, bool face)
	    : Call(&call)
	    , Face(face)
	    , Duration(0)
	    , TurnCharacter(false)
	    , Yaw0(0)
	    , YawDelta(0)
	    , TurnCamera(false)
	    , CameraYaw0(0)
	    , CameraYawTarget(0)
	    , Pitch(false)
	    , Pitch0(0)
	    , PitchTarget(0)
	    , Distance(false)
	    , Distance0(0)
	    , DistanceTarget(0)
	    , Applied(false)
	    , LastYaw(0)
	    , LastCameraYaw(0)
	    , LastPitch(0)
	    , LastDistance(0)
	{
	}

	~CTurnData()
	{
		if (s_Turn == this)
			s_Turn = nullptr;
	}
};

/// The duration_ms argument of a turn: 300 ms by default, 0 for at once (a picture taken right after)
bool readTurnDuration(CCtrlCall &call, TTime &duration)
{
	double ms = 300.0;
	if (!readNumber(call, call.getArgs(), "duration_ms", 10000, ms))
		return false;
	if (ms < 0)
	{
		call.fail("duration_ms is from 0 to 10000");
		return false;
	}
	duration = (TTime)ms;
	return true;
}

/// Puts the character and the camera where the turn is at t (0 to 1), at 1 exactly where it asks; the axes that skip
/// sets are left to it (a turn that replaces this one)
void applyTurn(CTurnData &d, double t, const CTurnData *skip)
{
	const bool atEnd = t >= 1.0;
	const double e = atEnd ? 1.0 : t * t * (3.0 - 2.0 * t);
	// during a world.go_to the character's heading is the move's
	const bool character = d.TurnCharacter && s_Move == nullptr && (skip == nullptr || !skip->TurnCharacter);
	if (character)
		UserEntity->rotate((float)normaliseRadians(d.Yaw0 + d.YawDelta * e - UserEntity->frontYaw()));
	if (d.TurnCamera && (skip == nullptr || !skip->TurnCamera))
	{
		// at the end the offset as asked, as an offset is kept as it is given; while the character turns too, the
		// camera's heading in the world is eased the shorter way and the offset follows from the character's
		double offset;
		if (atEnd)
		{
			offset = d.CameraYawTarget;
		}
		else if (character)
		{
			double from = d.Yaw0 + d.CameraYaw0, to = d.Yaw0 + d.YawDelta + d.CameraYawTarget;
			offset = normaliseRadians(from + normaliseRadians(to - from) * e - UserEntity->frontYaw());
		}
		else
		{
			offset = d.CameraYaw0 + normaliseRadians(d.CameraYawTarget - d.CameraYaw0) * e;
		}
		UserControls.resetCameraDeltaYaw();
		UserControls.appendCameraDeltaYaw((float)offset);
	}
	if (d.Pitch && (skip == nullptr || !skip->Pitch))
		UserEntity->setHeadPitch(atEnd ? d.PitchTarget : d.Pitch0 + (d.PitchTarget - d.Pitch0) * e);
	if (d.Distance && (skip == nullptr || !skip->Distance))
		View.cameraDistance((float)(atEnd ? d.DistanceTarget : d.Distance0 + (d.DistanceTarget - d.Distance0) * e));
	d.Applied = true;
	d.LastYaw = UserEntity->frontYaw();
	d.LastCameraYaw = UserControls.getCameraDeltaYaw();
	d.LastPitch = UserEntity->getHeadPitch();
	d.LastDistance = ClientCfg.CameraDistance;
	d.LastPos = UserEntity->pos();
}

/// Whether the player's mouse or keys turned what the turn turns since its last frame (more than the game's own small
/// corrections): the turn gives way to them
bool turnedByPlayer(const CTurnData &d)
{
	const double angle = 0.03, metres = 0.05;
	if (d.TurnCharacter && s_Move == nullptr && fabs(normaliseRadians(UserEntity->frontYaw() - d.LastYaw)) > angle)
		return true;
	if (d.TurnCamera && fabs(normaliseRadians(UserControls.getCameraDeltaYaw() - d.LastCameraYaw)) > angle)
		return true;
	if (d.Pitch && fabs(UserEntity->getHeadPitch() - d.LastPitch) > angle)
		return true;
	return d.Distance && fabs(ClientCfg.CameraDistance - d.LastDistance) > metres;
}

/// Answers a turn with where the character or the camera ended
void finishTurn(CCtrlCall &call, CTurnData &d, const char *interrupted)
{
	if (s_Turn == &d)
		s_Turn = nullptr;
	CJsonValue r = d.Face ? CJsonValue::object().set("heading", degrees(UserEntity->frontYaw())) : cameraJson();
	if (interrupted != nullptr)
		r.set("interrupted", interrupted);
	call.reply(r);
}

/// Starts a turn: at once without a duration, else over it, the call answered at its end; a turn under way ends, the
/// axes the new one turns where they got to and the others where it was going
void startTurn(CCtrlCall &call, CTurnData *d)
{
	if (s_Turn != nullptr)
	{
		applyTurn(*s_Turn, 1.0, d);
		finishTurn(*s_Turn->Call, *s_Turn, "replaced by another world.face or camera.set");
	}
	if (d->Duration <= 0)
	{
		applyTurn(*d, 1.0, nullptr);
		finishTurn(call, *d, nullptr);
		delete d;
		return;
	}
	d->LastPos = UserEntity->pos();
	call.setData(d);
	s_Turn = d;
}

void pollTurn(CCtrlCall &call)
{
	CTurnData &d = *static_cast<CTurnData *>(call.getData());
	if (UserEntity == nullptr || !FarTP.isIngame() || !isInterfaceAvailable())
	{
		if (s_Turn == &d)
			s_Turn = nullptr;
		call.fail("the character left the game during the turn");
		return;
	}
	// a jump no run makes is a teleport: the turn asked for has no meaning at the new place
	CVectorD moved = UserEntity->pos() - d.LastPos;
	moved.z = 0;
	if (moved.norm() > s_TeleportJump)
	{
		finishTurn(call, d, "teleported");
		return;
	}
	if (d.Applied && turnedByPlayer(d))
	{
		finishTurn(call, d, "interrupted by the player's mouse or keys");
		return;
	}
	double t = (double)call.getElapsed() / (double)d.Duration;
	applyTurn(d, std::min(1.0, t), nullptr);
	if (t >= 1.0)
		finishTurn(call, d, nullptr);
}

/// The heading toward a point, false when the character stands on it
bool headingToward(const CVectorD &point, double &heading)
{
	CVectorD d = point - UserEntity->pos();
	if (d.x == 0 && d.y == 0)
		return false;
	heading = atan2(d.y, d.x);
	return true;
}

void methodFace(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	TTime duration = 0;
	if (!readTurnDuration(call, duration))
		return;
	double wanted = 0;
	bool turn = true;
	if (!args.get("heading").isNull())
	{
		double heading = 0;
		if (!readNumber(call, args, "heading", s_MaxDegrees, heading))
			return;
		wanted = heading * s_Pi / 180.0;
	}
	else if (!args.get("x").isNull() || !args.get("y").isNull())
	{
		double x = 0, y = 0;
		if (!readPoint(call, args, x, y))
			return;
		turn = headingToward(CVectorD(x, y, 0), wanted);
	}
	else
	{
		uint slot;
		CEntityCL *e = findEntity(call, slot);
		if (e == nullptr)
			return;
		turn = headingToward(e->pos(), wanted);
	}
	CTurnData *d = new CTurnData(call, true);
	d->Duration = duration;
	d->TurnCharacter = turn;
	d->Yaw0 = UserEntity->frontYaw();
	d->YawDelta = normaliseRadians(wanted - d->Yaw0);
	// the camera looks where the character does
	if (!args.get("keep_camera").getBool(false))
	{
		d->TurnCamera = true;
		d->CameraYaw0 = UserControls.getCameraDeltaYaw();
		d->CameraYawTarget = 0;
	}
	startTurn(call, d);
}

CJsonValue cameraJson()
{
	CJsonValue r = CJsonValue::object();
	r.set("heading", degrees(UserEntity->frontYaw() + UserControls.getCameraDeltaYaw()));
	r.set("camera_offset", round2(normaliseRadians(UserControls.getCameraDeltaYaw()) * 180.0 / s_Pi));
	r.set("pitch", round2(UserEntity->getHeadPitch() * 180.0 / s_Pi));
	r.set("distance", round2(ClientCfg.CameraDistance));
	r.set("first_person", UserEntity->viewMode() == CUserEntity::FirstPV);
	r.set("position", posJson(CVectorD(View.currentViewPos())));
	return r;
}

void methodCameraGet(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	call.reply(cameraJson());
}

void methodCameraSet(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	// everything is checked before anything changes
	bool hasPitch = !args.get("pitch").isNull(), hasDistance = !args.get("distance").isNull(), hasOffset = !args.get("offset").isNull(),
	     hasLookAt = !args.get("look_at").isNull();
	double pitch = 0, distance = 0, offset = 0, lookX = 0, lookY = 0;
	if (!readNumber(call, args, "pitch", 90, pitch) || !readNumber(call, args, "distance", 1000, distance) || !readNumber(call, args, "offset", s_MaxDegrees, offset))
		return;
	if (hasDistance && distance < 0)
	{
		call.fail("distance is from 0 to 1000 metres");
		return;
	}
	// as the mouse wheel and /camera: inside a building that keeps the view from the eyes the distance does not change
	if (hasDistance && UserEntity->forceIndoorFPV())
	{
		call.fail("the character is inside a building that keeps the view from the eyes: the distance does not change there, as with the mouse wheel; leave distance out");
		return;
	}
	if (hasLookAt)
	{
		if (!args.get("look_at").isObject())
		{
			call.fail("look_at is an object with x and y");
			return;
		}
		if (!readPoint(call, args.get("look_at"), lookX, lookY))
			return;
	}
	TTime duration = 0;
	if (!readTurnDuration(call, duration))
		return;
	bool reset = args.get("reset").getBool(false);
	CTurnData *d = new CTurnData(call, false);
	d->Duration = duration;
	// reset puts the camera behind the character and level; a pitch, an offset or a point given with it win
	if (hasPitch || reset)
	{
		d->Pitch = true;
		d->Pitch0 = UserEntity->getHeadPitch();
		d->PitchTarget = hasPitch ? pitch * s_Pi / 180.0 : 0.0;
	}
	// as /camera: never below the shortest view from behind, so that the same arguments give the same view; the
	// longest is the one of the place (the view clamps to it)
	if (hasDistance)
	{
		d->Distance = true;
		// from the view from the eyes (zoomed in below the shortest view from behind) the camera starts at that view,
		// as the mouse wheel does, or every frame of the turn would switch between the two views
		d->Distance0 = std::max(ClientCfg.CameraDistance, ClientCfg.CameraDistMin);
		d->DistanceTarget = std::max(distance, (double)ClientCfg.CameraDistMin);
	}
	// the offset is brought to a half turn either way first: the yaw the camera adds is kept as it is given; a point
	// to look at turns the character and puts the camera behind it
	if (hasOffset || hasLookAt || reset)
	{
		d->TurnCamera = true;
		d->CameraYaw0 = UserControls.getCameraDeltaYaw();
		d->CameraYawTarget = hasLookAt || !hasOffset ? 0.0 : normaliseRadians(offset * s_Pi / 180.0);
	}
	if (hasLookAt)
	{
		double wanted = 0;
		d->TurnCharacter = headingToward(CVectorD(lookX, lookY, 0), wanted);
		d->Yaw0 = UserEntity->frontYaw();
		d->YawDelta = normaliseRadians(wanted - d->Yaw0);
	}
	startTurn(call, d);
}

// *** the collision view ***

const char *const s_EdgeNames[] = { "wall", "surface_boundary", "cell_border", "water_edge", "exterior_edge", "door" };
const char *const s_EdgeColors[] = { "#d22", "#3a3", "#888", "#28c", "#c80", "#e0e" };

void methodCollision(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (GR == nullptr)
	{
		call.fail("no collision data: no continent is loaded");
		return;
	}
	const CJsonValue &args = call.getArgs();
	double radius = 30.0;
	if (!readNumber(call, args, "radius", s_MaxCoordinate, radius))
		return;
	radius = std::max(2.0, std::min(200.0, radius));
	CVectorD centre = UserEntity->pos();
	if (!args.get("x").isNull() || !args.get("y").isNull())
	{
		double x = 0, y = 0;
		if (!readPoint(call, args, x, y))
			return;
		centre = CVectorD(x, y, centre.z);
	}
	std::string format = args.get("format").getString("svg");
	if (format != "svg" && format != "json")
	{
		call.fail("format is svg or json");
		return;
	}
	bool asSvg = format == "svg";
	// each of the edges, the primitives and the entities: at most this many
	uint max = (uint)std::max((sint64)1, std::min((sint64)50000, args.get("max").getInt(5000)));
	bool wantBorders = true, wantPrimitives = true, wantEntities = true;
	const CJsonValue &layers = args.get("layers");
	if (!layers.isNull() && !layers.isArray())
	{
		call.fail("layers is a list: borders, primitives, entities");
		return;
	}
	if (layers.size() > 0)
	{
		wantBorders = wantPrimitives = wantEntities = false;
		for (uint i = 0; i < layers.size(); ++i)
		{
			const std::string &l = layers.at(i).getString();
			if (l != "borders" && l != "primitives" && l != "entities")
			{
				call.fail(toString("layers are borders, primitives and entities: '%s' is none of them", l.c_str()));
				return;
			}
			wantBorders = wantBorders || l == "borders";
			wantPrimitives = wantPrimitives || l == "primitives";
			wantEntities = wantEntities || l == "entities";
		}
	}
	bool typeWanted[6] = { true, true, true, true, true, true };
	const CJsonValue &types = args.get("types");
	if (!types.isNull() && !types.isArray())
	{
		call.fail("types is a list of edge types: numbers 0 to 5 or their names");
		return;
	}
	if (types.size() > 0)
	{
		for (uint t = 0; t < 6; ++t)
			typeWanted[t] = false;
		for (uint i = 0; i < types.size(); ++i)
		{
			const CJsonValue &type = types.at(i);
			sint64 t = -1;
			if (type.isNumber() && floor(type.getNumber()) == type.getNumber())
				t = type.getInt(-1);
			for (uint k = 0; k < 6 && t < 0; ++k)
				if (type.getString() == s_EdgeNames[k])
					t = k;
			if (t < 0 || t >= 6)
			{
				call.fail(toString("type %s is none of the edge types: 0 to 5, or wall, surface_boundary, cell_border, water_edge, exterior_edge, door", type.toString().c_str()));
				return;
			}
			typeWanted[t] = true;
		}
	}
	uint omittedEdges = 0, omittedPrimitives = 0, omittedEntities = 0;

	// the borders of the retrievers that are loaded around the centre
	typedef std::pair<CLine, uint8> TEdge;
	std::vector<TEdge> edges;
	if (wantBorders)
	{
		CAABBox box;
		box.setCenter(CVector((float)centre.x, (float)centre.y, (float)centre.z));
		box.setHalfSize(CVector((float)radius, (float)radius, 50.f));
		GR->getBorders(box, edges);
	}
	uint counts[6] = { 0, 0, 0, 0, 0, 0 };
	uint shown = 0;
	std::string paths[6];
	CJsonValue lines = CJsonValue::array();
	uint heightsKnown = 0, heightsUnknown = 0;
	for (uint i = 0; i < edges.size(); ++i)
	{
		uint8 t = edges[i].second;
		if (t >= 6 || !typeWanted[t])
			continue;
		const CLine &l = edges[i].first;
		// both ends outside the square: not shown. The exterior mesh edges and the doors come for the whole retriever,
		// so most of them go here.
		if ((fabs(l.V0.x - centre.x) > radius && fabs(l.V1.x - centre.x) > radius && (l.V0.x - centre.x) * (l.V1.x - centre.x) > 0)
		    || (fabs(l.V0.y - centre.y) > radius && fabs(l.V1.y - centre.y) > radius && (l.V0.y - centre.y) * (l.V1.y - centre.y) > 0))
			continue;
		if (shown >= max)
		{
			++omittedEdges;
			continue;
		}
		++shown;
		++counts[t];
		// SVG has y down: north is up in the picture
		if (asSvg)
		{
			paths[t] += toString("M%.2f %.2fL%.2f %.2f", l.V0.x, -l.V0.y, l.V1.x, -l.V1.y);
			paths[t] += ' ';
		}
		// where the retriever has no ordered chains, both heights of a chain edge are the centre of the box; the exterior
		// mesh edges and the doors always have their own
		bool known = t >= 4 || !(fabs(l.V0.z - centre.z) < 0.001 && fabs(l.V1.z - centre.z) < 0.001);
		if (known)
			++heightsKnown;
		else
			++heightsUnknown;
		if (!asSvg)
		{
			CJsonValue o = CJsonValue::object();
			o.set("type", s_EdgeNames[t]);
			CJsonValue from = CJsonValue::array();
			from.push(CJsonValue(round2(l.V0.x)));
			from.push(CJsonValue(round2(l.V0.y)));
			o.set("from", from);
			CJsonValue to = CJsonValue::array();
			to.push(CJsonValue(round2(l.V1.x)));
			to.push(CJsonValue(round2(l.V1.y)));
			o.set("to", to);
			if (known)
			{
				CJsonValue z = CJsonValue::array();
				z.push(CJsonValue(round2(l.V0.z)));
				z.push(CJsonValue(round2(l.V1.z)));
				o.set("z", z);
			}
			lines.push(o);
		}
	}

	std::string shapes;
	CJsonValue primitives = CJsonValue::array();
	if (wantPrimitives && PACS != nullptr)
	{
		std::vector<const NLPACS::UMovePrimitive *> prims;
		PACS->getPrimitives(prims);
		const NLPACS::UMovePrimitive *self = UserEntity->getPrimitive();
		for (uint i = 0; i < prims.size(); ++i)
		{
			const NLPACS::UMovePrimitive *prim = prims[i];
			uint8 wi = prim->getFirstWorldImageV();
			CVectorD p = prim->getFinalPosition(wi);
			if (fabs(p.x - centre.x) > radius || fabs(p.y - centre.y) > radius)
				continue;
			if (primitives.size() >= max)
			{
				++omittedPrimitives;
				continue;
			}
			const char *kind = !prim->isCollisionable() ? "trigger" : (prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing ? "static" : "moving");
			const char *color = !prim->isCollisionable() ? "#bbb" : (prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing ? "#d22" : "#cc0");
			CJsonValue o = CJsonValue::object();
			o.set("kind", kind);
			o.set("pos", posJson(p));
			// what a planned path goes around (the move container's test, the heights aside)
			if (self != nullptr && prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing && prim->isCollisionable())
				o.set("stops_character", stopsCharacter(self, prim));
			if (prim->getPrimitiveType() == NLPACS::UMovePrimitive::_2DOrientedBox)
			{
				float width, depth;
				prim->getSize(width, depth);
				double angle = prim->getOrientation(wi);
				o.set("box", CJsonValue::object().set("width", round2(width)).set("depth", round2(depth)).set("angle", degrees(angle)));
				shapes += toString("<rect x='%.2f' y='%.2f' width='%.2f' height='%.2f' transform='rotate(%.1f %.2f %.2f)' fill='none' stroke='%s' stroke-width='0.1'/>", p.x - width / 2,
				    -p.y - depth / 2, width, depth, -angle * 180.0 / s_Pi, p.x, -p.y, color);
			}
			else
			{
				o.set("radius", round2(prim->getRadius()));
				shapes += toString("<circle cx='%.2f' cy='%.2f' r='%.2f' fill='none' stroke='%s' stroke-width='0.1'/>", p.x, -p.y, prim->getRadius(), color);
			}
			primitives.push(o);
		}
	}

	CJsonValue entities = CJsonValue::array();
	if (wantEntities)
	{
		for (uint i = 1; i < slotCount(); ++i)
		{
			CEntityCL *e = EntitiesMngr.entity(i);
			if (e == nullptr || fabs(e->pos().x - centre.x) > radius || fabs(e->pos().y - centre.y) > radius)
				continue;
			if (entities.size() >= max)
			{
				++omittedEntities;
				continue;
			}
			std::string name = e->getDisplayName();
			// a name is text of the picture: its markup characters are escaped
			std::string label = name.empty() ? toString("#%u", i) : name;
			std::string escaped;
			for (uint k = 0; k < label.size(); ++k)
			{
				char c = label[k];
				escaped += c == '<' ? std::string("&lt;") : c == '>' ? std::string("&gt;")
				    : c == '&'                                       ? std::string("&amp;")
				    : c == '\''                                      ? std::string("&apos;")
				                                                     : std::string(1, c);
			}
			shapes += toString("<circle cx='%.2f' cy='%.2f' r='0.4' fill='#06c'/><text x='%.2f' y='%.2f' font-size='%.2f' fill='#036'>", e->pos().x, -e->pos().y, e->pos().x + 0.6, -e->pos().y,
			    radius / 40.0);
			shapes += escaped + "</text>";
			entities.push(CJsonValue::object().set("slot", i).set("name", name).set("type", typeName(e)).set("pos", posJson(e->pos())));
		}
	}

	// the character as a triangle along its heading
	CVectorD self = UserEntity->pos();
	double yaw = UserEntity->frontYaw();
	shapes += toString("<path d='M%.2f %.2fL%.2f %.2fL%.2f %.2fZ' fill='#000'/>", self.x + cos(yaw) * 1.2, -(self.y + sin(yaw) * 1.2), self.x + cos(yaw + 2.5) * 0.7,
	    -(self.y + sin(yaw + 2.5) * 0.7), self.x + cos(yaw - 2.5) * 0.7, -(self.y + sin(yaw - 2.5) * 0.7));

	CJsonValue r = CJsonValue::object();
	r.set("centre", posJson(centre));
	r.set("radius", radius);
	CJsonValue countJson = CJsonValue::object();
	for (uint t = 0; t < 6; ++t)
		countJson.set(s_EdgeNames[t], counts[t]);
	r.set("edges", countJson);
	r.set("heights", toString("%u lines with real heights, %u without (no ordered chains loaded there; exterior mesh edges and doors always have theirs)", heightsKnown, heightsUnknown));
	r.set("covers", "the retrievers loaded around the centre: the streamed zones, not the whole radius far from the character");
	r.set("primitives", primitives);
	r.set("entities", entities);
	bool truncated = omittedEdges > 0 || omittedPrimitives > 0 || omittedEntities > 0;
	r.set("truncated", truncated);
	if (truncated)
		r.set("omitted", CJsonValue::object().set("edges", omittedEdges).set("primitives", omittedPrimitives).set("entities", omittedEntities).set("max", max));
	if (!asSvg)
	{
		r.set("lines", lines);
		call.reply(r);
		return;
	}
	std::string svg = toString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='%.2f %.2f %.2f %.2f'>", centre.x - radius, -centre.y - radius, radius * 2, radius * 2);
	svg += "<!-- world metres, x east, north up (y is negated); ";
	for (uint t = 0; t < 6; ++t)
		svg += toString("%s %s%s", s_EdgeNames[t], s_EdgeColors[t], t < 5 ? ", " : "");
	svg += " -->";
	for (uint t = 0; t < 6; ++t)
		if (!paths[t].empty())
		{
			// the path data is long: it does not go through a format, which caps what it writes
			svg += toString("<path class='%s' stroke='%s' stroke-width='%.2f' fill='none' d='", s_EdgeNames[t], s_EdgeColors[t], radius / 300.0);
			svg += paths[t];
			svg += "'/>";
		}
	svg += shapes;
	svg += "</svg>";
	r.set("svg", call.attach("image/svg+xml", svg));
	call.reply(r);
}

} // anonymous namespace

std::string worldAttention()
{
	// as requireInGame: out of the game, in a far TP or a loading in the game, the entities are not to be read
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
		return std::string();
	std::string text;
	// dead counts the death in water too (CCharacterCL::isDead)
	if (UserEntity->isDead())
		text = "the character is dead";
	// a dead target stays selected, while a fight or a spell on it goes nowhere (one that leaves is unselected by
	// CUserEntity::slotRemoved; the gone case is only a guard)
	CLFECOMMON::TCLEntityId target = UserEntity->selection();
	if (target != CLFECOMMON::INVALID_SLOT && target != UserEntity->slot())
	{
		CEntityCL *t = EntitiesMngr.entity(target);
		std::string about;
		if (t == nullptr)
			about = toString("the target (slot %u) is gone", (uint)target);
		else if (t->isDead())
			about = "the target " + (t->getDisplayName().empty() ? toString("(slot %u)", (uint)target) : t->getDisplayName()) + " is dead";
		if (!about.empty())
			text += (text.empty() ? "" : "; ") + about;
	}
	// what fights the character: a creature hitting it from behind is otherwise only seen in its hit points
	std::vector<uint> attackerSlots;
	listAttackers(attackerSlots);
	std::string attackers;
	uint attackerCount = (uint)attackerSlots.size();
	for (uint i = 0; i < attackerCount && i < 3; ++i)
	{
		CEntityCL *e = EntitiesMngr.entity(attackerSlots[i]);
		attackers += (attackers.empty() ? "" : ", ") + (e->getDisplayName().empty() ? std::string("?") : e->getDisplayName()) + toString(" (slot %u)", attackerSlots[i]);
	}
	if (attackerCount > 3)
		attackers += toString(" and %u more", attackerCount - 3);
	if (!attackers.empty())
		text += std::string(text.empty() ? "" : "; ") + "attacked by " + attackers;
	// the hit points when they matter: under attack, or below three quarters
	CCDBNodeLeaf *hp = NLGUI::CDBManager::getInstance()->getDbProp("UI:VARIABLES:USER:HP", false);
	CCDBNodeLeaf *hpMax = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:CHARACTER_INFO:SCORES0:Max", false);
	if (hp != nullptr && hpMax != nullptr && hpMax->getValue32() > 0 && !UserEntity->isDead())
	{
		sint32 value = hp->getValue32(), maximum = hpMax->getValue32();
		if (attackerCount > 0 || value * 4 < maximum * 3)
			text += (text.empty() ? "" : "; ") + toString("HP %d/%d", value, maximum);
	}
	return text;
}

void registerWorldMethods(CCtrlEndpoint &endpoint)
{
	endpoint.addMethod(new CCtrlFunctionMethod("world.self", "The character: name, slot, dataset id, position, heading, mode, continent, autowalk, and its target.", CCtrlSchema(), true, methodSelf));
	endpoint.addMethod(new CCtrlFunctionMethod("world.entities",
	    "The entities in vision, nearest first: slot, name (name_arrived false while its string is on its way), type (player, npc, fauna, forage_source), sheet, position, distance, heading, mode.",
	    CCtrlSchema()
	        .number("radius", "Metres around the character (100 by default).")
	        .choice("type", "player|npc|fauna|forage_source|entity", "Only this type.")
	        .str("contains", "Only names containing this.")
	        .integer("max", "At most this many (100 by default)."),
	    true, methodEntities));
	endpoint.addMethod(new CCtrlFunctionMethod("world.target",
	    "Targets an entity by slot or name (the nearest of that name), as a click on it does: only one a player can select, not the character's mount. none clears the target.",
	    CCtrlSchema().integer("slot", "The slot.").str("name", "Or the name.").boolean("none", "Clear the target."), false, methodTarget));
	endpoint.addMethod(new CCtrlFunctionMethod("world.go_to",
	    "Moves the character to a point (x, y) or an entity (slot or name). To a point it walks along a planned path: PACS's path search over the surfaces of the collision (around walls and "
	    "cliffs), its points joined by the moves the character's cylinder really makes (which meet the walls of buildings, whose doors lead in, and the static primitives: sacks, barrels, "
	    "stalls), with a search over a grid of such moves where a straight one is held up. The character turns toward each point and walks (the autowalk), takes a later point it reaches "
	    "straight, and plans again from where it is when it gains on no point for 2 s, or when a plan ends short of its end: 4 replans at most for the whole move, all legs together, "
	    "then blocked. Only the collision loaded around the character (400 m) is known: a target farther than 250 m is reached in legs, each planned at the end of the one before. To "
	    "an entity it walks such a path while a straight move does not reach the entity and the character is not at the client's stop place for it (planned again when the entity "
	    "moved 5 m, at most every 3 s; such a replan that brought the character no nearer counts with the 4), then the client's own move takes over: the entity becomes the target, as "
	    "a click makes it, and the client's move stops where it puts the character for that entity: its size and the character's reach away (distance_to_stop in the answer), not "
	    "nearer. path false walks in a straight line instead, sliding along what it meets, and to an entity uses only the client's move. Hostile creatures are not avoided. One move at "
	    "a time: a second go_to or world.stop ends the first. Answers with the final position, the path and the result. path is an object when a path was planned: search (surfaces: "
	    "PACS found one; straight: it did not, or the move needed none; none: no collision data), complete (it reaches its end), points (at most 64), point_count, length, "
	    "grid_searches, moves_tested (the moves of the cylinder the plan tried), static_primitives (those it went around), plan_ms, replans, leg_end for a leg and legs_before (the "
	    "legs walked before it); it is a text when a straight move reached the entity and no path was needed. The result: arrived, attacked (something started fighting the "
	    "character: attacker describes it as world.entities does), the character died, blocked (no progress for 3 s, or for a path its replans used up), timed out, "
	    "interrupted (a key or another action ended the move), target changed, teleported, the entity left the vision, replaced by another world.go_to, stopped by world.stop. "
	    "A dead character does not move: the call fails.",
	    CCtrlSchema()
	        .integer("slot", "The entity's slot.")
	        .str("name", "Or its name.")
	        .number("x", "Or a point: x in metres.")
	        .number("y", "And y.")
	        .number("distance", "To a point: how close to stop (2 m by default). To an entity: how near its stop place a move that something holds up counts as there.")
	        .number("range", "To an entity: stop as soon as the character is within this many metres of it, centre to centre on the ground (a spell's range), before the client's stop place; "
	                         "the answer's distance is the one to compare with it. 0 or absent: the client's stop place. Not used for a point.")
	        .number("timeout_seconds", "How long at most (60 by default, 600 at most).")
	        .boolean("path", "Plan a path around what is in the way (true, the default) or go straight (false).")
	        .boolean("stop_when_attacked", "End the move with attacked when an NPC, a creature or a hostile player starts fighting the character (true, the default); "
	                                       "those fighting it when the move began, while they go on fighting, and the entity the move goes to do not end it. false: walk on "
	                                       "regardless."),
	    false, methodGoTo, pollGoTo, cancelGoTo));
	endpoint.addMethod(new CCtrlFunctionMethod("world.stop", "Stops a move and the autowalk, and ends a world.go_to under way.", CCtrlSchema(), false, methodStop));
	endpoint.addMethod(new CCtrlFunctionMethod("world.face",
	    "Turns the character toward an entity (slot or name), a point (x, y) or a heading in degrees, and the camera with it unless keep_camera. The turn takes duration_ms "
	    "(300 by default, eased in and out as a player's mouse turns it; 0 for at once) and the call answers when it is done. Another world.face or camera.set ends it (interrupted); "
	    "so do the player's mouse or keys turning the character or the camera, and a teleport; during a world.go_to the character's heading is the move's (the camera still turns). "
	    "Fails when the character leaves the game during the turn.",
	    CCtrlSchema()
	        .integer("slot", "The entity's slot.")
	        .str("name", "Or its name.")
	        .number("x", "Or a point.")
	        .number("y", "Its y.")
	        .number("heading", "Or a heading, degrees counterclockwise from east.")
	        .boolean("keep_camera", "Leave the camera where it looks.")
	        .number("duration_ms", "How long the turn takes: 300 by default, 0 for at once (a picture taken right after), 10000 at most."),
	    false, methodFace, pollTurn));
	endpoint.addMethod(new CCtrlFunctionMethod("camera.get", "The camera: heading, its offset from the character's heading, pitch, distance, first person, position.", CCtrlSchema(), true,
	    methodCameraGet));
	endpoint.addMethod(new CCtrlFunctionMethod("camera.set",
	    "Sets the camera as the player moves it: pitch (degrees, up positive), distance (metres), offset from the character's heading (degrees), look_at {x, y} (turns the character), or reset "
	    "(behind the character, level: for a camera that started pitched up). The distance follows the mouse wheel's rules: the view from behind, from the shortest the configuration allows "
	    "to the longest the place allows, and refused inside a building that keeps the view from the eyes. The change takes duration_ms (300 by default, eased in and out; 0 for at once) "
	    "and the call answers when it is done. Another world.face or camera.set ends it (interrupted: the axes it does not change are put where they were going); so do the player's "
	    "mouse or keys, and a teleport. Fails when the character leaves the game during the change.",
	    CCtrlSchema()
	        .number("pitch", "Degrees, -90 to 90 (the client stops just short of either).")
	        .number("distance", "Metres.")
	        .number("offset", "Degrees from the character's heading.")
	        .object("look_at", "x, y: a point to look at.")
	        .boolean("reset", "Behind the character, level.")
	        .number("duration_ms", "How long the change takes: 300 by default, 0 for at once (a picture taken right after), 10000 at most."),
	    false, methodCameraSet, pollTurn));
	endpoint.addMethod(new CCtrlFunctionMethod("world.collision",
	    "A top-down picture of the collision around the character, what Ctrl+Alt+O draws, as SVG in world metres (north up): walls (red), boundaries between walkable surfaces (green), retriever cell borders (gray), "
	    "water edges (blue), exterior mesh edges (orange), doors (magenta); move primitives (static red, moving yellow, triggers gray; a static one says in json whether it stops the character, as "
	    "the move container tests two primitives); entities with names; the character as a triangle along its heading. "
	    "layers and types filter it; format json gives the lines with their heights where known. Only loaded retrievers are covered; exterior mesh edges and doors come for a whole retriever "
	    "and are cut to the square here. max bounds each of edges, primitives and entities, and truncated with omitted says what was left out.",
	    CCtrlSchema()
	        .number("radius", "Metres around the centre (30 by default, 200 at most).")
	        .number("x", "The centre, x (the character by default).")
	        .number("y", "Its y.")
	        .strings("layers", "borders, primitives, entities (all by default).")
	        .any("types", "Edge types to keep: numbers 0-5 or names (wall, surface_boundary, cell_border, water_edge, exterior_edge, door).")
	        .choice("format", "svg|json", "svg (the default) or json.")
	        .integer("max", "At most this many edges, and as many primitives and entities (5000 by default, 50000 at most)."),
	    true, methodCollision));
}

} // ClientCtrl

#endif // RYZOM_HAS_CLIENT_CTRL

/* End of client_ctrl_world.cpp */
