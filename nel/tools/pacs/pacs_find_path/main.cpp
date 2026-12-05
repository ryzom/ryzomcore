// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

// pacs_find_path: loads a retriever bank and its global retriever as the client does (the local retrievers streamed
// around a point) and finds paths between points with CGlobalRetriever::findPath, printing the surfaces crossed and
// the points of the path, then checks the path against the walls: the segments of the path that cross a wall line,
// and where a cylinder that follows the path is held up by the collision.
//
//   pacs_find_path [-all] [-radius r] [-load r] <directory> <name> <route>...
//
// A route is x0,y0[,z0]:x1,y1[,z1] in world metres (z 60 when not given). <name> is the prefix of name.rbank,
// name.gr and name_N.lr in the directory. -all loads every local retriever; by default those within -load metres of
// the start of each route are (400, as the client). -radius is the one of the cylinder that follows the path (0.5).
// -svg writes a picture of each route, prefix_N.svg; -verbose has the search dump the nodes it examines. -random n
// tries n routes between random points within the length of the first route around its start, and sums them up.

#include "nel/misc/types_nl.h"

#include "nel/misc/aabbox.h"
#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/line.h"
#include "nel/misc/path.h"
#include "nel/misc/report.h"
#include "nel/misc/time_nl.h"
#include "nel/misc/vectord.h"

#include "nel/pacs/collision_surface_temp.h"
#include "nel/pacs/global_retriever.h"
#include "nel/pacs/retriever_bank.h"
#include "nel/pacs/u_global_position.h"

#ifdef NL_OS_WINDOWS
#include <windows.h>
#include <crtdbg.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#include <signal.h>
#include <stdlib.h>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace std;
using namespace NLMISC;
using namespace NLPACS;

// the path search of nelpacs dumps the nodes it examines when this is set
extern uint PacsPathVerbose;

namespace {

#ifdef NL_OS_WINDOWS
// A tool run unattended: a failure ends the process with a code and a line on the standard error output, never with
// a dialog (the debug runtime's, the error reporting's or a just-in-time debugger's)
LONG WINAPI endOnException(EXCEPTION_POINTERS *e)
{
	fprintf(stderr, "pacs_find_path: unhandled exception 0x%08x\n", e != nullptr ? (uint)e->ExceptionRecord->ExceptionCode : 0u);
	fflush(stderr);
	TerminateProcess(GetCurrentProcess(), 3);
	return EXCEPTION_EXECUTE_HANDLER;
}

void endOnInvalidParameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t)
{
	std::string stack;
	getCallStack(stack, 0);
	fprintf(stderr, "pacs_find_path: invalid parameter\n%s\n", stack.c_str());
	fflush(stderr);
	TerminateProcess(GetCurrentProcess(), 3);
}

#ifdef _DEBUG
// the checked iterators of the debug runtime report there, then end the process at once (no handler sees it): the
// report says where, with the functions of the stack
int endOnReport(int type, char *message, int *)
{
	if (type == _CRT_WARN)
		return FALSE;
	std::string stack;
	HANDLE process = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	SymInitialize(process, nullptr, TRUE);
	void *frames[48];
	USHORT count = CaptureStackBackTrace(1, 48, frames, nullptr);
	for (USHORT i = 0; i < count; ++i)
	{
		char buffer[sizeof(SYMBOL_INFO) + 256];
		SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
		symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		symbol->MaxNameLen = 255;
		DWORD64 displacement = 0;
		IMAGEHLP_LINE64 line;
		line.SizeOfStruct = sizeof(line);
		DWORD lineDisplacement = 0;
		std::string where = SymFromAddr(process, (DWORD64)frames[i], &displacement, symbol) ? symbol->Name : "?";
		if (SymGetLineFromAddr64(process, (DWORD64)frames[i], &lineDisplacement, &line))
			where += toString(" (%s:%u)", CFile::getFilename(line.FileName).c_str(), (uint)line.LineNumber);
		stack += "  " + where + "\n";
	}
	fprintf(stderr, "pacs_find_path: %s\n%s\n", message, stack.c_str());
	fflush(stderr);
	TerminateProcess(GetCurrentProcess(), 3);
	return TRUE;
}
#endif

void endOnAbort(int)
{
	fprintf(stderr, "pacs_find_path: abort\n");
	fflush(stderr);
	TerminateProcess(GetCurrentProcess(), 3);
}

void noDialogs()
{
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	_CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#ifdef _DEBUG
	static bool hooked = false;
	if (!hooked)
		_CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, endOnReport);
	hooked = true;
#endif
	_set_invalid_parameter_handler(endOnInvalidParameter);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	signal(SIGABRT, endOnAbort);
	SetUnhandledExceptionFilter(endOnException);
}
#else
void noDialogs()
{
}
#endif

struct CRoute
{
	CVectorD From, To;
};

bool parsePoint(const string &s, CVectorD &p)
{
	vector<string> parts;
	explode(s, string(","), parts, false);
	if (parts.size() < 2 || parts.size() > 3)
		return false;
	double v[3] = { 0, 0, 60 };
	for (uint i = 0; i < parts.size(); ++i)
		if (!fromString(parts[i], v[i]))
			return false;
	p = CVectorD(v[0], v[1], v[2]);
	return true;
}

bool parseRoute(const string &s, CRoute &r)
{
	string::size_type colon = s.find(':');
	return colon != string::npos && parsePoint(s.substr(0, colon), r.From) && parsePoint(s.substr(colon + 1), r.To);
}

string positionText(const CGlobalRetriever &gr, const UGlobalPosition &p)
{
	if (p.InstanceId < 0)
		return "not retrieved";
	CVectorD g = gr.getDoubleGlobalPosition(p);
	return toString("instance %d surface %d at (%.2f, %.2f, %.2f)", (int)p.InstanceId, (int)p.LocalPosition.Surface, g.x, g.y, g.z);
}

/// Whether the segments a-b and c-d cross in x, y, and where along a-b (0 to 1)
bool segmentsCross(const CVectorD &a, const CVectorD &b, const CVectorD &c, const CVectorD &d, double &t)
{
	double rx = b.x - a.x, ry = b.y - a.y, sx = d.x - c.x, sy = d.y - c.y;
	double den = rx * sy - ry * sx;
	if (fabs(den) < 1e-12)
		return false;
	double qx = c.x - a.x, qy = c.y - a.y;
	t = (qx * sy - qy * sx) / den;
	double u = (qx * ry - qy * rx) / den;
	// touching at an end is not crossing: a path that goes along a wall has its points on it, to the precision of the
	// packed vertices (1/128 m)
	double length = sqrt(rx * rx + ry * ry), margin = length > 0 ? 0.02 / length : 1;
	return t > margin && t < 1 - margin && u > 1e-4 && u < 1 - 1e-4;
}

/// Whether a move goes over the surface: CMoveContainer stops at one that is neither floor nor ceiling, as at a wall
bool walkable(const CRetrievableSurface &surface)
{
	return surface.isFloor() || surface.isCeiling();
}

string surfaceText(const CGlobalRetriever &gr, sint32 instanceId, sint32 surfaceId)
{
	const CRetrievableSurface *s = gr.getSurfaceById(CSurfaceIdent(instanceId, surfaceId));
	if (s == nullptr)
		return "no surface";
	return toString("%s%s%s, flags 0x%08x", s->isFloor() ? "floor" : (s->isCeiling() ? "ceiling" : "steep"), s->isUnderWater() ? ", under water" : "",
	    walkable(*s) ? "" : " (stops a move)", s->getFlags());
}

struct CEdgeLine
{
	CLine Line;
	uint8 Type; // 0 wall, 1 boundary between surfaces, 2 border of the retriever, 4 boundary of a surface that stops a move
	sint32 Instance;
};

/// The ordered chains of the loaded instances in lo-hi, as the path search reads them
void gatherEdges(const CGlobalRetriever &gr, const CVectorD &lo, const CVectorD &hi, vector<CEdgeLine> &edges)
{
	edges.clear();
	for (uint n = 0; n < gr.getInstances().size(); ++n)
	{
		const CRetrieverInstance &inst = gr.getInstance(n);
		if (inst.getRetrieverId() < 0 || !gr.getRetriever(inst.getRetrieverId()).isLoaded())
			continue;
		const CAABBox &ib = inst.getBBox();
		if (ib.getMax().x < lo.x || ib.getMin().x > hi.x || ib.getMax().y < lo.y || ib.getMin().y > hi.y)
			continue;
		const CLocalRetriever &lr = gr.getRetriever(inst.getRetrieverId());
		for (uint c = 0; c < lr.getOrderedChains().size(); ++c)
		{
			const COrderedChain &oc = lr.getOrderedChains()[c];
			const CChain &parent = lr.getChains()[oc.getParentId()];
			CEdgeLine e;
			e.Type = parent.getRight() >= 0 ? 1 : (parent.isBorderChain() ? 2 : 0);
			// a surface that is neither floor nor ceiling stops a move as a wall does (CMoveContainer)
			if (e.Type == 1 && (!walkable(lr.getSurface(parent.getLeft())) || !walkable(lr.getSurface(parent.getRight()))))
				e.Type = 4;
			e.Instance = (sint32)n;
			for (uint v = 0; v + 1 < oc.getVertices().size(); ++v)
			{
				e.Line.V0 = inst.getGlobalPosition(oc[v].unpack3f());
				e.Line.V1 = inst.getGlobalPosition(oc[v + 1].unpack3f());
				if ((e.Line.V0.x < lo.x && e.Line.V1.x < lo.x) || (e.Line.V0.x > hi.x && e.Line.V1.x > hi.x) || (e.Line.V0.y < lo.y && e.Line.V1.y < lo.y)
				    || (e.Line.V0.y > hi.y && e.Line.V1.y > hi.y))
					continue;
				edges.push_back(e);
			}
		}
	}
}

/// A top-down picture of the borders around the route (north up), the path on them, the start (green) and the end
void writeSvg(CGlobalRetriever &gr, const CRoute &route, const vector<CVectorD> &points, const string &fileName)
{
	CVectorD lo(std::min(route.From.x, route.To.x), std::min(route.From.y, route.To.y), 0), hi(std::max(route.From.x, route.To.x), std::max(route.From.y, route.To.y), 0);
	for (uint i = 0; i < points.size(); ++i)
	{
		lo.x = std::min(lo.x, points[i].x);
		lo.y = std::min(lo.y, points[i].y);
		hi.x = std::max(hi.x, points[i].x);
		hi.y = std::max(hi.y, points[i].y);
	}
	lo -= CVectorD(15, 15, 0);
	hi += CVectorD(15, 15, 0);
	// orange: a boundary of a surface that stops a move
	vector<CEdgeLine> edges;
	gatherEdges(gr, lo, hi, edges);
	static const char *colors[] = { "#d22", "#3a3", "#888", "#28c", "#c80", "#e0e" };
	double w = hi.x - lo.x, h = hi.y - lo.y, stroke = std::max(w, h) / 600.0;
	string svg = toString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='%.2f %.2f %.2f %.2f' width='1200' height='%d'>\n", lo.x, -hi.y, w, h, (int)(1200 * h / w));
	svg += toString("<rect x='%.2f' y='%.2f' width='%.2f' height='%.2f' fill='white'/>\n", lo.x, -hi.y, w, h);
	for (uint e = 0; e < edges.size(); ++e)
	{
		const CLine &l = edges[e].Line;
		svg += toString("<line x1='%.2f' y1='%.2f' x2='%.2f' y2='%.2f' stroke='%s' stroke-width='%.3f'/>\n", l.V0.x, -l.V0.y, l.V1.x, -l.V1.y, colors[edges[e].Type < 6 ? edges[e].Type : 2],
		    stroke * (edges[e].Type == 0 ? 2 : 1));
	}
	if (!points.empty())
	{
		svg += toString("<polyline fill='none' stroke='#06f' stroke-width='%.3f' points='", stroke * 2);
		for (uint i = 0; i < points.size(); ++i)
			svg += toString("%.2f,%.2f ", points[i].x, -points[i].y);
		svg += "'/>\n";
		for (uint i = 0; i < points.size(); ++i)
			svg += toString("<circle cx='%.2f' cy='%.2f' r='%.3f' fill='#06f'/>\n", points[i].x, -points[i].y, stroke * 2.5);
	}
	svg += toString("<circle cx='%.2f' cy='%.2f' r='%.3f' fill='#0a0'/>\n", route.From.x, -route.From.y, stroke * 6);
	svg += toString("<circle cx='%.2f' cy='%.2f' r='%.3f' fill='#000'/>\n", route.To.x, -route.To.y, stroke * 6);
	svg += "</svg>\n";
	FILE *f = nlfopen(fileName, "wb");
	if (f == nullptr)
	{
		printf("cannot write %s\n", fileName.c_str());
		return;
	}
	fwrite(svg.data(), 1, svg.size(), f);
	fclose(f);
	printf("picture: %s\n", fileName.c_str());
}

// what runRoute prints, which the random routes leave out
bool s_Quiet = false;

void say(const char *format, ...)
{
	if (s_Quiet)
		return;
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
}

struct CRouteResult
{
	bool Retrieved, Found, HeldUp;
	uint Crossings;
	double Ms, Length, Straight;
	CRouteResult()
	    : Retrieved(false)
	    , Found(false)
	    , HeldUp(false)
	    , Crossings(0)
	    , Ms(0)
	    , Length(0)
	    , Straight(0)
	{
	}
};

CRouteResult runRoute(CGlobalRetriever &gr, const CRoute &route, bool loadAll, float loadRadius, float radius, const string &svgName)
{
	CRouteResult result;
	result.Straight = (CVectorD(route.To.x, route.To.y, 0) - CVectorD(route.From.x, route.From.y, 0)).norm();
	say("\n=== route (%.2f, %.2f, %.2f) -> (%.2f, %.2f, %.2f), %.1f m straight\n", route.From.x, route.From.y, route.From.z, route.To.x, route.To.y, route.To.z,
	    (CVectorD(route.To.x, route.To.y, 0) - CVectorD(route.From.x, route.From.y, 0)).norm());
	if (!loadAll)
		gr.refreshLrAroundNow(CVector((float)route.From.x, (float)route.From.y, (float)route.From.z), loadRadius);

	UGlobalPosition begin = gr.retrievePosition(route.From);
	UGlobalPosition end = gr.retrievePosition(route.To);
	say("begin: %s, %s\n", positionText(gr, begin).c_str(), surfaceText(gr, begin.InstanceId, begin.LocalPosition.Surface).c_str());
	say("end:   %s, %s\n", positionText(gr, end).c_str(), surfaceText(gr, end.InstanceId, end.LocalPosition.Surface).c_str());
	if (begin.InstanceId < 0 || end.InstanceId < 0)
	{
		say("RESULT: a point is not on a retrieved surface\n");
		return result;
	}

	result.Retrieved = true;
	CGlobalRetriever::CGlobalPath path;
	TTicks start = CTime::getPerformanceTime();
	gr.findPath(begin, end, path);
	double ms = CTime::ticksToSecond(CTime::getPerformanceTime() - start) * 1000.0;
	result.Ms = ms;
	say("findPath: %u local paths in %.2f ms\n", (uint)path.size(), ms);
	if (path.empty())
	{
		if (!svgName.empty())
			writeSvg(gr, route, vector<CVectorD>(), svgName);
		say("RESULT: no path\n");
		return result;
	}

	// the points of the path in world coordinates, without repeats
	vector<CVectorD> points;
	uint surfaceChanges = 0;
	for (uint i = 0; i < path.size(); ++i)
	{
		const CGlobalRetriever::CLocalPath &lp = path[i];
		const CRetrieverInstance &inst = gr.getInstance(lp.InstanceId);
		say("  [%u] instance %d (retriever %d) surface %d (%s), %u points\n", i, (int)lp.InstanceId, (int)inst.getRetrieverId(), (int)lp.Start.Surface,
		    surfaceText(gr, lp.InstanceId, lp.Start.Surface).c_str(), (uint)lp.Path.size());
		if (i > 0 && (lp.InstanceId != path[i - 1].InstanceId || lp.Start.Surface != path[i - 1].Start.Surface))
			++surfaceChanges;
		for (uint j = 0; j < lp.Path.size(); ++j)
		{
			CVectorD g = inst.getDoubleGlobalPosition(lp.Path[j].unpack3f());
			say("      (%.2f, %.2f)\n", g.x, g.y);
			if (points.empty() || (CVectorD(g.x, g.y, 0) - CVectorD(points.back().x, points.back().y, 0)).norm() > 0.01)
				points.push_back(g);
		}
	}
	double length = 0;
	for (uint i = 1; i < points.size(); ++i)
		length += (CVectorD(points[i].x, points[i].y, 0) - CVectorD(points[i - 1].x, points[i - 1].y, 0)).norm();
	say("path: %u points, %.1f m, %u surface changes\n", (uint)points.size(), length, surfaceChanges);
	if (!svgName.empty())
		writeSvg(gr, route, points, svgName);

	// the wall lines the path's segments cross
	uint crossings = 0;
	for (uint i = 1; i < points.size(); ++i)
	{
		CVectorD lo(std::min(points[i - 1].x, points[i].x) - 1, std::min(points[i - 1].y, points[i].y) - 1, 0);
		CVectorD hi(std::max(points[i - 1].x, points[i].x) + 1, std::max(points[i - 1].y, points[i].y) + 1, 0);
		vector<CEdgeLine> edges;
		gatherEdges(gr, lo, hi, edges);
		for (uint e = 0; e < edges.size(); ++e)
		{
			if (edges[e].Type != 0 && edges[e].Type != 4)
				continue;
			double t;
			if (segmentsCross(points[i - 1], points[i], CVectorD(edges[e].Line.V0), CVectorD(edges[e].Line.V1), t))
			{
				CVectorD at = points[i - 1] + (points[i] - points[i - 1]) * t;
				const CRetrieverInstance &inst = gr.getInstance(edges[e].Instance);
				say("  segment %u crosses the %s (%.2f, %.2f)-(%.2f, %.2f) of instance %d (%s) at (%.2f, %.2f)\n", i, edges[e].Type == 0 ? "wall" : "steep boundary",
				    edges[e].Line.V0.x, edges[e].Line.V0.y, edges[e].Line.V1.x, edges[e].Line.V1.y, (int)edges[e].Instance,
				    inst.getType() == CLocalRetriever::Interior ? "interior" : "landscape", at.x, at.y);
				++crossings;
			}
		}
	}

	// a cylinder that follows the path, as the move container moves an entity: where the collision holds it up
	CCollisionSurfaceTemp cst;
	UGlobalPosition pos = begin;
	uint holds = 0, touches = 0;
	for (uint i = 1; i < points.size(); ++i)
	{
		CVectorD here = gr.getDoubleGlobalPosition(pos);
		CVector delta((float)(points[i].x - here.x), (float)(points[i].y - here.y), 0.0f);
		// walked in steps of at most 2 m, as the move container moves an entity a frame at a time
		uint steps = (uint)(delta.norm() / 2.0f) + 1;
		CVector step = delta / (float)steps;
		for (uint s = 0; s < steps; ++s)
		{
			const TCollisionSurfaceDescVector *cols = gr.testCylinderMove(pos, step, radius, cst);
			// the first that stops a move, as CMoveContainer takes them: no surface (a wall) or one neither floor nor
			// ceiling; the others are surfaces the move goes into
			float t = 1.0f;
			CSurfaceIdent stoppedBy(-1, -1);
			for (uint c = 0; cols != nullptr && c < cols->size(); ++c)
			{
				const CRetrievableSurface *s = gr.getSurfaceById((*cols)[c].ContactSurface);
				if (s == nullptr || !walkable(*s))
				{
					t = (float)(*cols)[c].ContactTime;
					stoppedBy = (*cols)[c].ContactSurface;
					break;
				}
			}
			pos = gr.doMove(pos, step, t, cst);
			if (t < 1.0f)
			{
				CVectorD g = gr.getDoubleGlobalPosition(pos);
				// the points of a path that goes along a wall are on it: the cylinder stops its radius short of them
				if ((CVectorD(points[i].x, points[i].y, 0) - CVectorD(g.x, g.y, 0)).norm() < radius + 0.1)
				{
					++touches;
					break;
				}
				say("  the cylinder is held up on segment %u at (%.2f, %.2f), contact time %.2f, by %s\n", i, g.x, g.y, t,
				    stoppedBy.SurfaceId < 0 ? "a wall" : toString("instance %d surface %d (%s)", (int)stoppedBy.RetrieverInstanceId, (int)stoppedBy.SurfaceId, surfaceText(gr, stoppedBy.RetrieverInstanceId, stoppedBy.SurfaceId).c_str()).c_str());
				++holds;
				break;
			}
		}
		if (holds > 0)
			break;
	}
	CVectorD reached = gr.getDoubleGlobalPosition(pos);
	double left = (CVectorD(route.To.x, route.To.y, 0) - CVectorD(reached.x, reached.y, 0)).norm();
	result.Found = true;
	result.Length = length;
	result.Crossings = crossings;
	result.HeldUp = holds > 0;
	say("RESULT: path of %u points, %.1f m, %u surface changes, %u wall crossings; the cylinder (radius %.2f) reached (%.2f, %.2f), %.2f m from the end%s, %u points "
	    "reached only up to its radius (on a wall)\n",
	    (uint)points.size(), length, surfaceChanges, crossings, radius, reached.x, reached.y, left, holds > 0 ? ", held up" : "", touches);
	return result;
}

} // anonymous namespace

int main(int argc, char **argv)
{
	noDialogs();
	// what is printed is there even when a failure ends the process
	setvbuf(stdout, nullptr, _IONBF, 0);
	setReportToolEnabled(false);
	createDebug();
	INelContext::getInstance().getAssertLog()->removeDisplayer("DEFAULT_MBD");
	INelContext::getInstance().getErrorLog()->removeDisplayer("DEFAULT_MBD");
	// NeL's own handlers come with createDebug: ours come after them
	noDialogs();

	bool loadAll = false;
	float loadRadius = 400.0f, radius = 0.5f;
	string svgPrefix;
	uint randomCount = 0;
	string loadAt;
	vector<string> args;
	for (int i = 1; i < argc; ++i)
	{
		string a = argv[i];
		if (a == "-all")
			loadAll = true;
		else if (a == "-radius" && i + 1 < argc)
			fromString(argv[++i], radius);
		else if (a == "-load" && i + 1 < argc)
			fromString(argv[++i], loadRadius);
		else if (a == "-svg" && i + 1 < argc)
			svgPrefix = argv[++i];
		else if (a == "-verbose")
			PacsPathVerbose = 1;
		else if (a == "-random" && i + 1 < argc)
			fromString(argv[++i], randomCount);
		else if (a == "-at" && i + 1 < argc)
			loadAt = argv[++i];
		else
			args.push_back(a);
	}
	if (args.size() < 3)
	{
		printf("pacs_find_path [-all] [-radius r] [-load r] [-svg prefix] [-verbose] [-random n] <directory> <name> <x0,y0[,z0]:x1,y1[,z1]>...\n");
		return 1;
	}
	vector<CRoute> routes;
	for (uint i = 2; i < args.size(); ++i)
	{
		CRoute r;
		if (!parseRoute(args[i], r))
		{
			printf("not a route: %s\n", args[i].c_str());
			return 1;
		}
		routes.push_back(r);
	}

	CPath::addSearchPath(args[0], false, false);
	string name = args[1];
	URetrieverBank *bank = URetrieverBank::createRetrieverBank((name + ".rbank").c_str(), loadAll);
	if (bank == nullptr)
	{
		printf("cannot load %s.rbank\n", name.c_str());
		return 1;
	}
	UGlobalRetriever *ugr = UGlobalRetriever::createGlobalRetriever((name + ".gr").c_str(), bank);
	if (ugr == nullptr)
	{
		printf("cannot load %s.gr\n", name.c_str());
		return 1;
	}
	CGlobalRetriever &gr = *static_cast<CGlobalRetriever *>(ugr);
	printf("%u instances, %u retrievers\n", (uint)gr.getInstances().size(), (uint)gr.getRetrieverBank()->getRetrievers().size());

	if (randomCount > 0)
	{
		// routes between random points within the distance of the first route's length around its start, each
		// point where a surface is: what fails, and how
		srand(1);
		const CRoute &base = routes[0];
		double range = (CVectorD(base.To.x, base.To.y, 0) - CVectorD(base.From.x, base.From.y, 0)).norm();
		if (!loadAll)
			gr.refreshLrAroundNow(CVector((float)base.From.x, (float)base.From.y, (float)base.From.z), loadRadius);
		s_Quiet = true;
		uint tried = 0, retrieved = 0, found = 0, crossed = 0, heldUp = 0;
		double totalMs = 0, maxMs = 0, ratio = 0;
		while (tried < randomCount)
		{
			CRoute r;
			r.From = CVectorD(base.From.x + (rand() / (double)RAND_MAX * 2 - 1) * range, base.From.y + (rand() / (double)RAND_MAX * 2 - 1) * range, base.From.z);
			r.To = CVectorD(base.From.x + (rand() / (double)RAND_MAX * 2 - 1) * range, base.From.y + (rand() / (double)RAND_MAX * 2 - 1) * range, base.From.z);
			++tried;
			// loaded once around the start: each route keeps what is loaded
			CRouteResult res = runRoute(gr, r, true, loadRadius, radius, string());
			if (!res.Retrieved)
				continue;
			++retrieved;
			totalMs += res.Ms;
			maxMs = std::max(maxMs, res.Ms);
			if (!res.Found)
			{
				// after the warnings of the search, if it had any
				printf("no path: %.2f,%.2f:%.2f,%.2f\n", r.From.x, r.From.y, r.To.x, r.To.y);
				continue;
			}
			++found;
			if (res.Straight > 1)
				ratio += res.Length / res.Straight;
			if (res.Crossings > 0)
			{
				++crossed;
				printf("crossing walls: %.2f,%.2f:%.2f,%.2f\n", r.From.x, r.From.y, r.To.x, r.To.y);
			}
			if (res.HeldUp)
				++heldUp;
		}
		s_Quiet = false;
		printf("random routes: %u tried, %u with both points on surfaces, %u with a path (%.2f times the straight length on average), %u crossing walls in 2D, %u held up a "
		       "cylinder; %.2f ms on average, %.2f at most\n",
		    tried, retrieved, found, found > 0 ? ratio / found : 0.0, crossed, heldUp, retrieved > 0 ? totalMs / retrieved : 0.0, maxMs);
	}
	else
	{
		// -at x,y loads around that point once, as the random routes do
		CVectorD at;
		if (!loadAt.empty() && parsePoint(loadAt, at))
		{
			gr.refreshLrAroundNow(CVector((float)at.x, (float)at.y, (float)at.z), loadRadius);
			loadAll = true;
		}
		for (uint i = 0; i < routes.size(); ++i)
			runRoute(gr, routes[i], loadAll, loadRadius, radius, svgPrefix.empty() ? string() : toString("%s_%u.svg", svgPrefix.c_str(), i + 1));
	}

	UGlobalRetriever::deleteGlobalRetriever(ugr);
	URetrieverBank::deleteRetrieverBank(bank);
	return 0;
}
