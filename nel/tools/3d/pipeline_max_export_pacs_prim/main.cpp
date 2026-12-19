/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 */
// Pacs_prim export: .max -> .pacs_prim, replicating the NelExportPACSPrimitives path of the
// export plugin (build_gamedata processes/pacs_prim) without the modelling program.
//
// The pacs_prim export script (processes/pacs_prim/maxscript/pacs_prim_export.ms) selects every
// `geometry` node whose class is the scripted "PACS Box" (nel_pacs_box, ClassId
// {0x7f374277,0x5d3971df}, extends:Box) or "PACS Cyl" (nel_pacs_cylinder, ClassId
// {0x62a56810,0x4b3d601c}, extends:Cylinder) plugin and calls NelExportPACSPrimitives once over
// the whole array -> ONE output file named after the SOURCE .max (not grouped by ig name, unlike
// ig/cmb). NelExportPACSPrimitives (nel_export/nel_export_collision.cpp) calls
// CExportNel::buildPrimitiveBlock (nel_mesh_lib/export_collision.cpp), which per node:
//   - reads 12 named ParamBlock2 params (Reaction, Obstacle, EnterTrigger, ExitTrigger,
//     OverlapTrigger, CollisionMask, OcclusionMask, UserData0-3, Absorbtion) — these plugins are
//     "extends" scripted plugins: reference 0 is the delegate Box/Cylinder GeomObject (a real Max
//     primitive with its own old-style ParamBlock, superclass 0x8), reference 1 is a ParamBlock2
//     with the 12 custom params above in that script declaration order (param id == index,
//     no explicit `id:` in nel_pacs_box.ms/nel_pacs_cylinder.ms) — corpus-confirmed byte-exact
//     against ~/pipeline_export/*/pacs_prim references (2026-07-08 session).
//   - reads the delegate's own dimension params (Box: index 0=length, 1=width, 2=height;
//     Cylinder: index 0=radius, 1=height — the parameter ids of istdplug.h, same index scheme
//     already established by pipeline_max_export_ig's buildParametricMesh) from the delegate's
//     parameter block at the time of the node matrix, the time of the file; the files this tool reads, saved
//     by program versions before 20, store them in the old ParamBlock.
//   - Position = the node's world transform (GetNodeTM) translation; Orientation = getZRot of
//     the world I-axis for boxes (the signed angle to global X, ignoring Z), always 0 for
//     cylinders (2D-oriented primitives only rotate about Z, and a cylinder's cross-section is
//     rotationally symmetric so the plugin never bothers to compute it).
// If the source .max has zero PACS-primitive nodes, no output file is written at all (matching
// the export script's `if (arrayNode.count != 0) then (Export...) else (WARNING, tag anyway)` — the
// "tag anyway" means the source is still marked done, just with no artifact).
//
// Output format: the real NLPACS::CPrimitiveBlock/CPrimitiveDesc (nel/pacs/primitive_block.h) —
// built and serialized exactly like the reference plugin (CPrimitiveBlock::serial over a real
// NLMISC::COXml stream), so the XML is exact by construction rather than a hand-reproduced
// format. Verified byte-identical against every ~/pipeline_export/*/pacs_prim reference.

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

#include <nel/misc/cmd_args.h>
#include <nel/misc/types_nl.h>
#include <nel/misc/file.h>
#include <nel/misc/o_xml.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/vector.h>
#include <nel/misc/matrix.h>
#include <nel/pacs/primitive_block.h>
#include <nel/pacs/u_move_primitive.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/builtin.h"
#include "../pipeline_max/update1/update1.h"
#include "../pipeline_max/epoly/epoly.h"
#include "../pipeline_max/biped/biped.h"
#include "../pipeline_max/nelpatch/nelpatch.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/nel_objects.h"

#include "../pipeline_max_export_common/max_scene.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/max_load.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_common/tool_contracts.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

// Decode one PACS primitive node. Returns false (logging why) on any missing piece — the
// reference exporter's buildPrimitiveBlock clears the WHOLE output block if any single node
// fails this decode (§ design), so a hard failure here should abort the whole file, not just
// skip the node.
bool decodePrimitive(INode &node, MAXSCENE::SNodeTMCache &tmCache, NLPACS::CPrimitiveDesc &desc, std::string &err)
{
	// What the export reads of the primitive, and what it stops on: the object of the node, its twelve parameters,
	// then where the primitive is and how large, at the time of the file (MAXSCENE::pacsPrimitive: the Material Editor asks the same
	// function what the export does with a node, and draws the primitive from the same placement)
	MAXSCENE::SPacsPrimitive primitive;
	if (!MAXSCENE::pacsPrimitive(node, tmCache, primitive, err)) return false;
	const CNelPacsPrimitive::SValues &values = primitive.Values;
	const MAXSCENE::SPacsPlacement &placement = primitive.Placement;
	const bool isBox = placement.Box;

	const sint32 reaction = values.Reaction;
	const bool enterTrigger = values.EnterTrigger, exitTrigger = values.ExitTrigger, overlapTrigger = values.OverlapTrigger;
	const sint32 collisionMask = values.CollisionMask, occlusionMask = values.OcclusionMask;
	const bool obstacle = values.Obstacle;
	const float absorbtion = values.Absorbtion;
	const sint32 userData0 = values.UserData[0], userData1 = values.UserData[1], userData2 = values.UserData[2], userData3 = values.UserData[3];

	if (placement.SizeAnimated)
	{
		// (in a file saved at tick 0, the key table is read there: of a Bezier track the key at or before it)
		sint32 ticks = 0;
		std::string noTime;
		const bool atTick0 = node.readTime(ticks, noTime) && ticks == 0;
		fprintf(stderr, "WARNING: PACS primitive '%s': its size is animated; the size at %s is exported%s\n", ucstring(node.userName()).toUtf8().c_str(),
		    atTick0 ? "tick 0" : node.timeText(ticks).c_str(), atTick0 ? " (of a Bezier track the key at or before it)" : "");
	}
	const float height = placement.Height, length0 = placement.Length[0], length1 = placement.Length[1], orientation = placement.Orientation;

	desc.Length[0] = length0;
	desc.Length[1] = length1;
	desc.Height = height;
	desc.Attenuation = absorbtion;
	desc.Type = isBox ? NLPACS::UMovePrimitive::_2DOrientedBox : NLPACS::UMovePrimitive::_2DOrientedCylinder;
	// MaxScript radiobuttons are 1-based (1..4); the reference exporter's own cast, reproduced
	// verbatim (note this does NOT reproduce UMovePrimitive::TReaction's own enumerator values
	// for "Stop" — (4-1)<<4 = 0x30, not the named Stop=0x40 — a quirk of the reference tool we
	// match bit-for-bit rather than "fix").
	desc.Reaction = (NLPACS::UMovePrimitive::TReaction)((reaction - 1) << 4);
	desc.Trigger = (NLPACS::UMovePrimitive::TTrigger)(
		(enterTrigger ? NLPACS::UMovePrimitive::EnterTrigger : 0)
		| (exitTrigger ? NLPACS::UMovePrimitive::ExitTrigger : 0)
		| (overlapTrigger ? NLPACS::UMovePrimitive::OverlapTrigger : 0));
	desc.Obstacle = obstacle;
	desc.OcclusionMask = (uint32)occlusionMask;
	desc.CollisionMask = (uint32)collisionMask;
	desc.Position = placement.Position;
	desc.Orientation = orientation;
	desc.UserData = ((uint64)(uint16)userData0) | (((uint64)(uint16)userData1) << 16)
		| (((uint64)(uint16)userData2) << 32) | (((uint64)(uint16)userData3) << 48);
	return true;
}

} /* anonymous namespace */

// Whole-file flow shared by the standalone tool and the max2gltf writer (PMB_PACS_PRIM_NO_MAIN
// + nel_pacs_prim blob): returns 1 with the serialized XML bytes, 3 when the scene has no PACS
// primitives, -1 on error. One code path — the tool's file and the blob cannot drift. A scene
// without PACS primitives is said by the tool, which was asked for them, not by the flow: the
// conversion of a file to a glTF takes every kind of output, and a kind the file has none of is no
// warning of it.
int pmbExportPacsPrimForGltf(PMAXLOAD::SLoadedMax &lm, std::vector<uint8> &out)
{
	// Walk nodes in scene-container order (the `geometry` MaxScript category enumeration,
	// same precedent as pipeline_max_export_ig/_swt), collecting PACS-primitive nodes
	// (MAXSCENE::pacsPrimitiveNodes: the nodes whose own object is a PACS box or cylinder).
	std::vector<INode *> candidates;
	MAXSCENE::pacsPrimitiveNodes(lm.Scene->container(), candidates);

	if (candidates.empty())
		return 3;

	MAXSCENE::SNodeTMCache tmCache;
	NLPACS::CPrimitiveBlock primitiveBlock;
	primitiveBlock.Primitives.resize(candidates.size());
	for (size_t i = 0; i < candidates.size(); ++i)
	{
		std::string err;
		if (!decodePrimitive(*candidates[i], tmCache, primitiveBlock.Primitives[i], err))
		{
			std::cerr << "ERROR: \"" << ucstring(candidates[i]->userName()).toUtf8() << "\": " << err << "\n";
			return -1;
		}
	}

	try
	{
		NLMISC::CMemStream ms;
		NLMISC::COXml output;
		if (!output.init(&ms, "1.0")) { std::cerr << "ERROR: cannot init XML stream\n"; return -1; }
		primitiveBlock.serial(output);
		output.flush();
		out.assign(ms.buffer(), ms.buffer() + ms.length());
	}
	catch (const NLMISC::Exception &e)
	{
		std::cerr << "ERROR: serial failed: " << e.what() << "\n";
		return -1;
	}

	return 1;
}

#ifndef PMB_PACS_PRIM_NO_MAIN
static const char *const s_Tool = "pipeline_max_export_pacs_prim";
// The options of the tool that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--frame", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_pacs_prim [--frame <n>] <input.max> <output.pacs_prim>\n");
	fprintf(f, "       pipeline_max_export_pacs_prim --help\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(true));
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	bool frameGiven = false;
	uint32 givenFrame = 0;
	std::vector<std::string> args;
	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (TOOLARGS::isHelp(arg))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		else if (arg == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				std::cerr << why << "\n";
				return TOOLARGS::ExitUsage;
			}
			frameGiven = true;
		}
		else if (TOOLARGS::refused(s_Tool, arg, s_ValueOptions))
		{
			return TOOLARGS::ExitUsage;
		}
		else if (args.size() == 2)
		{
			TOOLARGS::sayUnexpected(s_Tool, arg);
			return TOOLARGS::ExitUsage;
		}
		else
		{
			args.push_back(arg);
		}
	}
	if (args.size() < 2)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	const std::string &input = args[0], &output = args[1];
	std::vector<uint8> bytes;
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(input, lm))
		return 1;
	if (frameGiven && !PMAXLOAD::giveFrame(*lm.Scene, givenFrame, input))
		return 1;
	int rc = pmbExportPacsPrimForGltf(lm, bytes);
	if (rc == 3)
	{
		std::cerr << "WARNING: " << TOOLCONTRACTS::PacsPrimNothing.Text << " in " << input << "\n";
		return TOOLCONTRACTS::PacsPrimNothing.Code;
	}
	if (rc != 1) return 1;
	NLMISC::COFile file;
	if (!file.open(output))
	{
		std::cerr << "ERROR: cannot open output " << output << "\n";
		return 1;
	}
	try
	{
		file.serialBuffer(&bytes[0], (uint)bytes.size());
		if (!file.close())
		{
			std::cerr << "ERROR: " << output << " is not written completely\n";
			return 1;
		}
	}
	catch (const NLMISC::Exception &e)
	{
		std::cerr << "ERROR: write failed for " << output << ": " << e.what() << "\n";
		return 1;
	}
	return 0;
}
// A value of the scene that the file does not give at the time it was saved at fails the run with its error, which names the
// controller and the time, and the node where the reader knows it (PIPELINE::MAX::BUILTIN::EValueAtTime), rather than an
// output made of a value of another time
int main(int argc, char **argv)
{
	try
	{
		return exportMain(argc, argv);
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		fprintf(stderr, "ERROR: %s; nothing more of the file is written\n", e.what());
		return 1;
	}
}

#endif /* PMB_PACS_PRIM_NO_MAIN */

/* end of file */
