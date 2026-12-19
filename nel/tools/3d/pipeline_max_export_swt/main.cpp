/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */
// Swt export: .max -> .swt, replicating the NelExportSkeletonWeight path of the export
// plugin (build_gamedata processes/swt) without the modelling program.
//
// The swt export script does `max select all` and calls the plugin's exportSWT over the whole
// selection; exportSWT (plugin_max/nel_export/nel_export_swt.cpp) keeps every node whose
// NEL3D_APPDATA_EXPORT_SWT appdata is checked, reads one float from
// NEL3D_APPDATA_EXPORT_SWT_WEIGHT, and emits three CSkeletonWeight entries per node —
// "<name>.rotquat", "<name>.pos", "<name>.scale" — all carrying that weight. Node order is
// scene (container) order, matching the Max selection enumeration of `max select all`
// (byte-validated against the reference export of max_top.max).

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
#include <nel/misc/mem_stream.h>
#include <nel/3d/skeleton_weight.h>
#include <nel/3d/transformable.h>

#include "../pipeline_max/storage_ole.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <set>
#include <string>
#include <vector>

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
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/max_load.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_common/tool_contracts.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

// NeL export AppData sub-ids: pipeline_max_export_common/export_ids.h

// String-valued NeL AppData script entry (SubId match; same convention as export_anim/skel).
static bool getNodeScriptAppDataString(CNodeImpl *node, uint32 subId, std::string &out)
{
	STORAGE::CAppData *ad = node->appData();
	if (!ad) return false;
	for (STORAGE::CAppData::TMap::const_iterator it = ad->entries().begin(); it != ad->entries().end(); ++it)
	{
		if (it->first.SubId != subId) continue;
		CStorageRaw *raw = it->second->value<CStorageRaw>();
		if (!raw) return false;
		std::string s(raw->Value.begin(), raw->Value.end());
		while (!s.empty() && (s[s.size() - 1] == '\0' || s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.resize(s.size() - 1);
		out = s;
		return true;
	}
	return false;
}

// Whole-file flow shared by the standalone tool and the max2gltf writer (PMB_SWT_NO_MAIN +
// nel_swt blob): returns 1 with the serialized CSkeletonWeight bytes, 3 when nothing is
// flagged, -1 on error. One code path — the tool's file and the blob cannot drift. A file with no
// node flagged is said by the tool, which was asked for its skeleton weights, not by the flow: the
// conversion of a file to a glTF takes every kind of output, and a kind the file has none of is no
// warning of it.
int pmbExportSwtForGltf(PMAXLOAD::SLoadedMax &lm, std::vector<uint8> &out)
{
	// Walk nodes in scene-container order (the `max select all` enumeration) and collect the
	// flagged ones, three channels each: rotquat, pos, scale (reference emission order).
	// The export script (processes/swt/maxscript/swt_export.ms) unhides the first node of each category
	// of the scene (geometry, shapes, lights, cameras, helpers), shows each category, and gives the plugin
	// what `max select all` selects: every node that is neither hidden nor frozen, whatever its category.
	// The plugin keeps the flagged ones. So a flagged helper is taken (max_top.max holds sixteen,
	// Dummy01..14, Dummy23 and name, which the reference export holds), and a hidden or frozen node is
	// not, but for the first node of its category, which the script unhides: such a node is taken with
	// a warning, the scene order standing for the order of the program's category lists. A node on a
	// hidden layer is hidden as well; the library does not read layers.
	NL3D::CSkeletonWeight::TNodeArray nodes;
	std::set<uint32> categoriesSeen;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		uint32 category = 0;
		bool firstOfCategory = false;
		if (node->objectCategory(category) && category >= 0x10 && category <= 0x50)
			firstOfCategory = categoriesSeen.insert(category).second;
		const bool frozen = node->isFrozen();
		std::string flag;
		if (!getNodeScriptAppDataString(node, NEL3D_APPDATA_EXPORT_SWT, flag)) continue;
		if (atoi(flag.c_str()) == 0) continue; // BST_UNCHECKED
		if (frozen) continue; // `max select all` passes over frozen nodes
		if (node->isHidden())
		{
			if (!firstOfCategory) continue; // nor does it take hidden ones
			std::cerr << "WARNING: node '" << ucstring(node->userName()).toUtf8()
			          << "' is hidden and is taken as the first node of its category, which the export script unhides "
			             "(the order of the scene stands for the order of the category)\n";
		}
		std::string weightStr;
		float weight = 0.f;
		if (getNodeScriptAppDataString(node, NEL3D_APPDATA_EXPORT_SWT_WEIGHT, weightStr))
			weight = (float)atof(weightStr.c_str());
		std::string name = ucstring(node->userName()).toUtf8();
		NL3D::CSkeletonWeight::CNode entry;
		entry.Name = name + "." + NL3D::ITransformable::getRotQuatValueName();
		entry.Weight = weight;
		nodes.push_back(entry);
		entry.Name = name + "." + NL3D::ITransformable::getPosValueName();
		nodes.push_back(entry);
		entry.Name = name + "." + NL3D::ITransformable::getScaleValueName();
		nodes.push_back(entry);
	}

	if (nodes.empty())
		return 3;

	try
	{
		NL3D::CSkeletonWeight sw;
		sw.build(nodes);
		NLMISC::CMemStream ms;
		sw.serial(ms);
		out.assign(ms.buffer(), ms.buffer() + ms.length());
	}
	catch (const NLMISC::Exception &e)
	{
		std::cerr << "ERROR: serial failed: " << e.what() << "\n";
		return -1;
	}

	return 1;
}

#ifndef PMB_SWT_NO_MAIN
static const char *const s_Tool = "pipeline_max_export_swt";

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_swt [--frame <n>] <input.max> <output.swt>\n");
	fprintf(f, "       pipeline_max_export_swt --help\n");
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(true));
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	// the options, its input and its output
	static const char *const valueOptions[] = { "--frame", NULL };
	bool frameGiven = false;
	uint32 givenFrame = 0;
	std::vector<std::string> args;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (TOOLARGS::isHelp(a))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		if (a == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				std::cerr << why << "\n";
				return TOOLARGS::ExitUsage;
			}
			frameGiven = true;
		}
		else if (TOOLARGS::refused(s_Tool, a, valueOptions))
			return TOOLARGS::ExitUsage;
		else if (args.size() == 2)
		{
			TOOLARGS::sayUnexpected(s_Tool, a);
			return TOOLARGS::ExitUsage;
		}
		else
			args.push_back(a);
	}
	if (args.size() < 2)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	const std::string input = args[0];
	std::vector<uint8> bytes;
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(input, lm))
		return 1;
	if (frameGiven && !PMAXLOAD::giveFrame(*lm.Scene, givenFrame, input))
		return 1;
	int rc = pmbExportSwtForGltf(lm, bytes);
	if (rc == 3)
	{
		std::cerr << "WARNING: " << TOOLCONTRACTS::SwtNothing.Text << " in " << input << "\n";
		return TOOLCONTRACTS::SwtNothing.Code;
	}
	if (rc != 1) return 1;
	NLMISC::COFile file;
	if (!file.open(args[1])) { std::cerr << "ERROR: cannot open output " << args[1] << "\n"; return 1; }
	try
	{
		file.serialBuffer(&bytes[0], (uint)bytes.size());
		if (!file.close())
		{
			std::cerr << "ERROR: " << args[1] << " is not written completely\n";
			return 1;
		}
	}
	catch (const NLMISC::Exception &e)
	{
		std::cerr << "ERROR: write failed for " << args[1] << ": " << e.what() << "\n";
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

#endif /* PMB_SWT_NO_MAIN */

/* end of file */
