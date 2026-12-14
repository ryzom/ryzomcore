/**
 * \file main.cpp
 * \brief Standalone shape lightmapper — the 2_build half of the standalone-lightmapper design
 * (pipeline_max_design.md §11-lm). Reads a lightmap scene-graph intermediate (.lmscene, written
 * at 1_export by the headless .max exporter / the reference exporter plugin / the assimp exporter), runs
 * the CMeshLightmapper library (the calc_lm port) on every receiver, finishes the shape build
 * from the recipe carried in the file, and emits the lightmapped .shape files plus the packed
 * lightmap textures — the content the export stage used to produce in the modelling program, feeding the same
 * downstream lightmap_optimizer.
 *
 * Project options (lumel size, oversampling, shadows) come from the command line — they are
 * build configuration, never baked into the scene file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 5.5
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

#include <nel/misc/cmd_args.h>
#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/common.h>
#include <nel/misc/time_nl.h>

#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh_lightmapper.h>
#include <nel/3d/mesh_multi_lod.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "lightmap_writer.h"

#ifdef NL_OS_WINDOWS
#include <process.h>
#define SLM_GETPID _getpid
#else
#include <unistd.h>
#define SLM_GETPID getpid
#endif

using namespace NLMISC;
using namespace NL3D;

// ---------------------------------------------------------------------------------------------
// Writes each receiver's files as its result comes (in receiver order)
class CToolSink : public CMeshLightmapper::IResultSink
{
public:
	const CLightmapScene *Scene;
	std::string OutDir, OutDirCoarse, LightmapDir, TempPath;
	bool Log;
	bool Verbose;
	bool Timing;
	uint Exported, Failed;
	double Totals[CMeshLightmapper::StatCount + 2];

	CToolSink()
	    : Scene(nullptr)
	    , Log(false)
	    , Verbose(false)
	    , Timing(false)
	    , Exported(0)
	    , Failed(0)
	{
		for (uint i = 0; i < CMeshLightmapper::StatCount + 2; ++i)
			Totals[i] = 0.0;
	}

	virtual void receiverDone(CMeshLightmapper::CReceiverResult &result) NL_OVERRIDE
	{
		const CLightmapReceiver &recv = Scene->Receivers[result.Receiver];
		switch (result.Status)
		{
		case CMeshLightmapper::StatusNoGeometry:
			return;
		case CMeshLightmapper::StatusFailed:
			fprintf(stderr, "ERROR: lightmap computation failed for '%s': %s\n",
			    recv.NodeName.c_str(), result.Error.c_str());
			++Failed;
			return;
		case CMeshLightmapper::StatusCancelled:
			fprintf(stderr, "ERROR: lightmap computation cancelled for '%s'\n", recv.NodeName.c_str());
			++Failed;
			return;
		default:
			break;
		}

		// its files are named after the node (the name read from the scene file): a name that cannot name a file in
		// its output folder is the receiver's error, and nothing of it is written
		std::string unusable;
		if (!SLMWRITER::usableReceiverNames(recv, result, Scene->ProjectName, Log, unusable))
		{
			fprintf(stderr, "ERROR: receiver '%s': %s: rename the node\n", recv.NodeName.c_str(), unusable.c_str());
			++Failed;
			return;
		}

		bool lit = result.Status == CMeshLightmapper::StatusLit;
		TTicks t0 = CTime::getPerformanceTime();
		try
		{
			std::string error;
			if (!SLMWRITER::writeLightmapFiles(result, LightmapDir, Scene->ProjectName, Log, error))
			{
				fprintf(stderr, "ERROR: the lightmaps of '%s' cannot be written: %s\n", recv.NodeName.c_str(), error.c_str());
				++Failed;
				return;
			}
		}
		catch (const NLMISC::Exception &e)
		{
			fprintf(stderr, "ERROR: lightmap computation failed for '%s': %s\n",
			    recv.NodeName.c_str(), e.what());
			++Failed;
			return;
		}
		double tFiles = CTime::ticksToSecond(CTime::getPerformanceTime() - t0);
		if (Verbose)
			printf("%s '%s'\n", lit ? "LIT" : "UNLIT", recv.NodeName.c_str());

		t0 = CTime::getPerformanceTime();
		std::string error;
		IShape *shape = SLMWRITER::buildReceiverShape(recv, result, error);
		if (!shape)
		{
			fprintf(stderr, "ERROR: shape build failed for '%s': %s\n", recv.NodeName.c_str(), error.c_str());
			++Failed;
			return;
		}
		std::string outPath = SLMWRITER::receiverShapePath(recv, OutDir, OutDirCoarse);
		try
		{
			if (SLMWRITER::writeShapeCompat(shape, outPath, TempPath))
			{
				++Exported;
				if (Verbose)
					printf("OK %s\n", outPath.c_str());
				// the shape that used the lightmaps of an earlier run is replaced: those it no longer uses go
				SLMWRITER::removeOlderLightmaps(result, LightmapDir);
			}
			else
				++Failed;
		}
		catch (const NLMISC::Exception &e)
		{
			fprintf(stderr, "ERROR: shape serialization failed for %s: %s\n", outPath.c_str(), e.what());
			++Failed;
		}
		delete shape;
		double tShape = CTime::ticksToSecond(CTime::getPerformanceTime() - t0);

		if (Timing)
		{
			const CMeshLightmapper::CStats &s = result.Stats;
			std::string line = toString("TIMING '%s' status=%s faces=%u lights=%u layers=%u planes=%u atlas=%ux%u world_meshes=%u rays=%" NL_I64 "u tested=%" NL_I64 "u calc=%.4f",
			    recv.NodeName.c_str(), CMeshLightmapper::statusName(result.Status), s.Faces, s.Lights, s.Layers, s.Planes,
			    s.AtlasWidth, s.AtlasHeight, s.WorldMeshes, s.Rays, s.Tested, s.Total);
			for (uint p = 0; p < CMeshLightmapper::StatCount; ++p)
			{
				line += toString(" %s=%.4f", CMeshLightmapper::CStats::name((CMeshLightmapper::TStat)p), s.Seconds[p]);
				Totals[p] += s.Seconds[p];
			}
			line += toString(" files=%.4f shape=%.4f", tFiles, tShape);
			Totals[CMeshLightmapper::StatCount] += tFiles;
			Totals[CMeshLightmapper::StatCount + 1] += tShape;
			printf("%s\n", line.c_str());
			fflush(stdout);
		}
	}
};

// ---------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	NL3D::registerSerial3d();

	// Export-era stream versions (the reference corpus predates the buffer-usage refactor)
	NL3D::CVertexBuffer::SerialOldPreferredMemory = true;
	NL3D::CIndexBuffer::SerialOldPreferredMemory = true;

	std::string scenePath, outDir, outDirCoarse, lightmapDir;
	CMeshLightmapper::COptions options;
	options.bShadow = true; // ShapeExportOptShadow — the full-quality reference setting
	options.rLumelSize = 0.25f;
	options.nOverSampling = 1;
	bool verbose = false;
	bool timing = false;
	bool lightmapLog = false;
	uint32 threads = 1;

	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (arg == "-v" || arg == "--verbose")
			verbose = true;
		else if (arg == "--timing")
			timing = true;
		else if (arg == "--threads" && i + 1 < argc)
			NLMISC::fromString(std::string(argv[++i]), threads);
		else if (arg == "--lumel-size" && i + 1 < argc)
			NLMISC::fromString(std::string(argv[++i]), options.rLumelSize);
		else if (arg == "--oversampling" && i + 1 < argc)
			NLMISC::fromString(std::string(argv[++i]), options.nOverSampling);
		else if (arg == "--no-shadow")
			options.bShadow = false;
		else if (arg == "--lighting-limit" && i + 1 < argc)
			NLMISC::fromString(std::string(argv[++i]), options.nExportLighting);
		else if (arg == "--lightmap-log")
			lightmapLog = true;
		else if (arg == "--show-lumel")
			options.bShowLumel = true;
		else if (arg == "--lightmaps" && i + 1 < argc)
			lightmapDir = argv[++i];
		else if (arg == "--coarse-out" && i + 1 < argc)
			outDirCoarse = argv[++i];
		else if (arg == "--texture-path" && i + 1 < argc)
			CPath::addSearchPath(argv[++i], true, false);
		else if (scenePath.empty())
			scenePath = arg;
		else if (outDir.empty())
			outDir = arg;
		else
		{
			fprintf(stderr, "unexpected argument: %s\n", arg.c_str());
			return 2;
		}
	}

	if (scenePath.empty() || outDir.empty())
	{
		fprintf(stderr,
		    "usage: shape_lightmapper [options] <scene.lmscene> <out-shapes-dir>\n"
		    "  --lightmaps <dir>      lightmap texture output (default: <out-shapes-dir>)\n"
		    "  --coarse-out <dir>     with-coarse-mesh shape output (default: <out-shapes-dir>)\n"
		    "  --lumel-size <f>       lumel size in world units (default 0.25)\n"
		    "  --oversampling <n>     oversampling factor (default 1)\n"
		    "  --no-shadow            disable raytraced shadows\n"
		    "  --lighting-limit <n>   0 = normal, 1 = soft shadows on directionals\n"
		    "  --lightmap-log         write the per-lightmap light list log\n"
		    "  --texture-path <dir>   search path for occluder transparency textures\n"
		    "  --threads <n>          receivers calculated at the same time (default 1)\n"
		    "  --timing               print the time of each phase per receiver\n");
		return 2;
	}
	if (outDirCoarse.empty())
		outDirCoarse = outDir;
	if (lightmapDir.empty())
		lightmapDir = outDir;

	CLightmapScene scene;
	try
	{
		scene.load(scenePath);
	}
	catch (const NLMISC::Exception &e)
	{
		fprintf(stderr, "ERROR: cannot load %s: %s\n", scenePath.c_str(), e.what());
		return 1;
	}
	if (verbose)
		printf("scene '%s': %u receivers, %u occluders, %u lights\n", scene.ProjectName.c_str(),
		       (uint)scene.Receivers.size(), (uint)scene.Occluders.size(), (uint)scene.Lights.size());

	if (getenv("SLM_DUMP_SCENE"))
	{
		for (uint i = 0; i < scene.Lights.size(); ++i)
		{
			const CLightmapLight &l = scene.Lights[i];
			printf("LIGHT '%s' type=%d grp=%u anim='%s' pos=(%g %g %g) dir=(%g %g %g) rmin=%g rmax=%g"
			       " hot=%g fall=%g mult=%g shadow=%d ambOnly=%d diff=(%u %u %u)\n",
			       l.Name.c_str(), (int)l.Type, l.LightGroup, l.AnimatedLight.c_str(),
			       l.Position.x, l.Position.y, l.Position.z, l.Direction.x, l.Direction.y, l.Direction.z,
			       l.rRadiusMin, l.rRadiusMax, l.rHotspot, l.rFallof, l.rMult,
			       (int)l.bCastShadow, (int)l.bAmbientOnly, l.Diffuse.R, l.Diffuse.G, l.Diffuse.B);
		}
		for (uint i = 0; i < scene.Receivers.size(); ++i)
		{
			const CLightmapReceiver &recv = scene.Receivers[i];
			for (uint g = 0; g < recv.Geoms.size(); ++g)
			{
				const CLightmapReceiverGeom &geom = recv.Geoms[g];
				NLMISC::CMatrix m = CMeshLightmapper::getObjectToWorldMatrix(&geom.MeshBuild, &recv.BaseBuild);
				NLMISC::CAABBox box;
				if (!geom.MeshBuild.Vertices.empty())
				{
					box.setCenter(m * geom.MeshBuild.Vertices[0]);
					for (uint v = 1; v < geom.MeshBuild.Vertices.size(); ++v)
						box.extend(m * geom.MeshBuild.Vertices[v]);
				}
				printf("RECV '%s' geom '%s' verts=%u bbox=(%g %g %g)-(%g %g %g) cast=%d rcv=%d base_cast=%d base_rcv=%d coarse=%d\n",
				    recv.NodeName.c_str(), geom.NodeName.c_str(), (uint)geom.MeshBuild.Vertices.size(),
				    box.getMin().x, box.getMin().y, box.getMin().z,
				    box.getMax().x, box.getMax().y, box.getMax().z, (int)geom.CastShadows, (int)geom.RcvShadows,
				    (int)recv.BaseBuild.bCastShadows, (int)recv.BaseBuild.bRcvShadows,
				    (geom.SlotFlags & CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh) ? 1 : 0);
			}
		}
		fflush(stdout);
		return 0; // dump-only mode
	}

	// Geometries whose lightmaps are named alike: written as the export plugin wrote them, said here
	{
		std::vector<CLightmapNameClash> clashes;
		findLightmapNameClashes(scene, clashes);
		for (size_t i = 0; i < clashes.size(); ++i)
			fprintf(stderr, "WARNING: %s: %s\n", scenePath.c_str(), lightmapNameClashText(scene, clashes[i]).c_str());
	}

	// The calculation, in memory; the files are written here as each receiver's result comes
	CLightmapContext context;
	if (!context.swapScene(scene))
	{
		fprintf(stderr, "ERROR: cannot give %s to the lightmap context\n", scenePath.c_str());
		return 1;
	}
	context.setOptions(options);
	context.setThreadCount(threads);
	TTicks tPrepare = CTime::getPerformanceTime();
	if (!context.prepare())
	{
		fprintf(stderr, "ERROR: cannot prepare %s\n", scenePath.c_str());
		return 1;
	}
	double prepareSeconds = CTime::ticksToSecond(CTime::getPerformanceTime() - tPrepare);

	CToolSink sink;
	sink.Scene = &context.scene();
	sink.OutDir = outDir;
	sink.OutDirCoarse = outDirCoarse;
	sink.LightmapDir = lightmapDir;
	sink.TempPath = CPath::getTemporaryDirectory() + toString("shape_lightmapper.%d.tmp", (int)SLM_GETPID());
	sink.Log = lightmapLog;
	sink.Verbose = verbose;
	sink.Timing = timing;
	// a receiver that fails comes as a failed result (counted by the sink); what else stops the
	// calculation is reported here
	try
	{
		context.calculateAll(sink);
	}
	catch (const std::exception &e)
	{
		fprintf(stderr, "ERROR: the lightmap calculation of %s stopped after %u shapes: %s\n", scenePath.c_str(), sink.Exported, e.what());
		return 1;
	}
	catch (...)
	{
		fprintf(stderr, "ERROR: the lightmap calculation of %s stopped after %u shapes on an exception of an unknown type\n", scenePath.c_str(),
		    sink.Exported);
		return 1;
	}

	if (timing)
	{
		std::string line = toString("TIMING_TOTAL prepare=%.4f", prepareSeconds);
		for (uint p = 0; p < CMeshLightmapper::StatCount; ++p)
			line += toString(" %s=%.4f", CMeshLightmapper::CStats::name((CMeshLightmapper::TStat)p), sink.Totals[p]);
		line += toString(" files=%.4f shape=%.4f", sink.Totals[CMeshLightmapper::StatCount], sink.Totals[CMeshLightmapper::StatCount + 1]);
		printf("%s\n", line.c_str());
	}
	printf("LIGHTMAPPED %u shapes, %u failed\n", sink.Exported, sink.Failed);
	return sink.Failed ? 1 : 0;
}

/* end of file */
