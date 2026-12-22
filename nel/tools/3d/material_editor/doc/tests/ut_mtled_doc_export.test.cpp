/**
 * \file ut_mtled_doc_export.test.cpp
 * \brief Export Scene and Save As glTF in the document model: which exports apply to which content, the shape
 * options of the workspace, the job of the export tools (a missing tool, a read-only file in the folder, a cancel,
 * nothing left behind), the outputs against the tools run directly with the same arguments on files of the graphics
 * checkout (byte for byte, both commands), and the copy of a glTF with its NeL data inside.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>

#include <nel/pipeline/asset_paths.h>

#include <map>

#include "doc_test_util.h"

#include "doc/backend.h"
#include "doc/export_tools.h"
#include "doc/gltf_files.h"
#include "doc/scene_export.h"
#include "doc/sidecar.h"

#include "../../../nel_gltf/gltf_json_patch.h"
#include "../../../nel_gltf/json_value.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#endif

using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

const SToolStep *stepOf(const SExportPlan &plan, const char *id)
{
	for (const SToolStep &s : plan.Steps)
	{
		if (s.Id == id)
			return &s;
	}
	return nullptr;
}

const SExportKind *kindOf(const SExportPlan &plan, const char *id)
{
	for (const SExportKind &k : plan.Kinds)
	{
		if (k.Id == id)
			return &k;
	}
	return nullptr;
}

SExportContent maxContent(const QString &file)
{
	SExportContent c;
	c.File = file;
	c.Kind = DocumentMax;
	c.Graphics = "C:/project/graphics";
	return c;
}

/// Every file below a folder, relative, with its bytes.
std::map<QString, QByteArray> filesOf(const QString &folder)
{
	std::map<QString, QByteArray> files;
	QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		const QString file = it.next();
		QFile f(file);
		if (f.open(QIODevice::ReadOnly))
			files[QDir(folder).relativeFilePath(file)] = f.readAll();
	}
	return files;
}

/// A tool as a user starts it from a shell: no state of this process (NEL_SE_TRANS), no switches of experiments.
int runTool(const QString &tool, const QStringList &arguments, const QString &cwd, QString &output)
{
	QProcess process;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.remove("NEL_SE_TRANS");
	for (const QString &key : env.keys())
	{
		if (key.startsWith("PMB_", Qt::CaseInsensitive))
			env.remove(key);
	}
	env.insert("NL_REPORT_TOOL", "0");
	process.setProcessEnvironment(env);
	process.setProcessChannelMode(QProcess::MergedChannels);
	QDir().mkpath(cwd);
	process.setWorkingDirectory(cwd);
	process.start(exportToolPath(tool), arguments);
	if (!process.waitForStarted(30000) || !process.waitForFinished(1800000))
	{
		process.kill();
		process.waitForFinished(5000);
		return -1;
	}
	output = QString::fromUtf8(process.readAll());
	return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -2;
}

/// What the build pipeline's tools write for a scene, each run as the pipeline's corpus harnesses run it
/// (nel/tools/3d/pipeline_max_corpus_test: shape_corpus.py, lightmap_corpus.py, skel_corpus.py, anim_corpus.py,
/// swt_corpus.py, clod_corpus.py, veget_corpus.py, gltf_corpus.py for the instance groups, the collision meshes and a
/// converted glTF, ligo_ig_corpus.py, pacs_prim_corpus.py, zone_corpus.py), every tool on every scene whatever it holds (a
/// tool with nothing to do writes nothing), laid out one folder per kind, the lightmapped shapes over the plain ones. Nothing
/// of the export plan is used: what it decides is checked against this.
std::map<QString, QByteArray> pipelineOutputs(const SExportContent &c, bool lightmaps, const QString &workFolder, const QString &exportFolder, QString &log)
{
	std::map<QString, QByteArray> out;
	const QString work = QDir::cleanPath(workFolder);
	const QString g = QDir::toNativeSeparators(c.Graphics);
	const QString src = QDir::toNativeSeparators(c.File);
	const QString stem = QFileInfo(c.File).completeBaseName();
	const QString lowerStem = stem.toLower();
	const auto folder = [&work](const QString &name) {
		const QString f = work + "/" + name;
		QDir().mkpath(f);
		return f;
	};
	const auto run = [&](const QString &tool, const QStringList &arguments) {
		QString output;
		const int code = runTool(tool, arguments, folder("cwd"), output);
		log += QString("%1 %2 -> %3\n").arg(tool, arguments.join(' ')).arg(code);
		return code;
	};
	// the files of a folder into the kind's folder (with an extension only), the later over the earlier
	const auto take = [&](const QString &from, const QString &kind, const QString &extension) {
		for (const auto &f : filesOf(from))
		{
			if (extension.isEmpty() || QFileInfo(f.first).suffix().compare(extension, Qt::CaseInsensitive) == 0)
				out[kind + "/" + f.first] = f.second;
		}
	};
	const SShapeOptions options = shapeOptionsFor(c.File, c.Root, c.Graphics);
	const bool ligo = QFileInfo(c.File).fileName().toLower().startsWith("zonematerial-") || QFileInfo(c.File).fileName().toLower().startsWith("zonetransition-")
	    || QFileInfo(c.File).fileName().toLower().startsWith("zonespecial-");
	// the lightmapper on a lightmap scene, as lightmap_corpus.py runs it (its texture folders, the project's options)
	const auto lightmapper = [&](const QString &scene) {
		if (!QFileInfo::exists(scene))
			return;
		QStringList a;
		const QStringList parts = QDir(c.Graphics).relativeFilePath(c.File).split('/');
		QStringList textures;
		if (parts.size() > 2)
			textures << c.Graphics + "/" + parts[0] + "/" + parts[1] + "/decors/_textures";
		textures << c.Graphics + "/stuff/generique/decors/_textures" << QFileInfo(c.File).absolutePath();
		for (const QString &t : textures)
		{
			if (QFileInfo(t).isDir())
				a << "--texture-path" << QDir::toNativeSeparators(t);
		}
		if (options.Oversampling != 1)
			a << "--oversampling" << QString::number(options.Oversampling);
		if (options.LumelSize != "0.25")
			a << "--lumel-size" << options.LumelSize;
		if (!options.Shadow)
			a << "--no-shadow";
		if (options.LightingLimit != 0)
			a << "--lighting-limit" << QString::number(options.LightingLimit);
		if (options.LightmapLog)
			a << "--lightmap-log";
		const QString lm = folder("lightmap");
		run("shape_lightmapper", a << "--lightmaps" << QDir::toNativeSeparators(lm) << "--coarse-out" << QDir::toNativeSeparators(folder("lm_coarse")) << QDir::toNativeSeparators(scene) << QDir::toNativeSeparators(folder("lm_shape")));
		take(work + "/lm_shape", "shape", QString());
		take(work + "/lm_coarse", "shape_coarse", QString());
		// the light list log names the lightmaps by their folder: as a run into the export folder
		const QString from = QDir::cleanPath(lm) + "/";
		const QString to = QDir::cleanPath(exportFolder + "/lightmap") + "/";
		for (const auto &f : filesOf(lm))
		{
			QByteArray bytes = f.second;
			if (f.first.endsWith(".txt"))
				bytes.replace(from.toUtf8(), to.toUtf8());
			out["lightmap/" + f.first] = bytes;
		}
	};
	if (c.Kind == DocumentAssimp)
	{
		if (!c.ConverterGltf)
		{
			// the shape process on a model
			run("mesh_export", QStringList() << "-d" << QDir::toNativeSeparators(folder("out")) << src);
			take(work + "/out", "shape", "shape");
			take(work + "/out", "skel", "skel");
			return out;
		}
		// gltf_corpus.py
		run("mesh_export", QStringList() << "-d" << QDir::toNativeSeparators(folder("out")) << "--coarse-dst" << QDir::toNativeSeparators(folder("coarse")) << "--ig-dst" << QDir::toNativeSeparators(folder("ig")) << "--anim-dst" << QDir::toNativeSeparators(folder("anim")) << "--zone-dst" << QDir::toNativeSeparators(folder("zone")) << src);
		for (const char *kind : { "shape", "veget", "clod", "cmb", "swt", "pacs_prim", "skel" })
			take(work + "/out", kind, kind);
		take(work + "/coarse", "shape_coarse", "shape");
		take(work + "/ig", "ig", "ig");
		take(work + "/anim", "anim", "anim");
		take(work + "/zone/zones", "zone", "zone");
		take(work + "/zone/zoneligos", "zoneligo", "ligozone");
		if (lightmaps)
			lightmapper(work + "/out/" + c.LightmapSceneName + ".lmscene");
		return out;
	}
	// shape_corpus.py, with the lightmap scene of lightmap_corpus.py
	QStringList shape;
	shape << "--db" << g << "--coarse-out" << QDir::toNativeSeparators(folder("shape_coarse")) << "--anim-out" << QDir::toNativeSeparators(folder("shape_anim"));
	if (lightmaps && options.ExportLighting)
		shape << "--lm-scene" << QDir::toNativeSeparators(folder("lm"));
	if (!options.ExportLighting)
		shape << "--no-lighting";
	run("pipeline_max_export_shape", shape << src << QDir::toNativeSeparators(folder("shape")));
	take(work + "/shape", "shape", "shape");
	take(work + "/shape_coarse", "shape_coarse", "shape");
	take(work + "/shape_anim", "shape_anim", "anim");
	if (lightmaps && options.ExportLighting)
		lightmapper(work + "/lm/" + lowerStem + ".lmscene");
	// skel_corpus.py, anim_corpus.py, swt_corpus.py, pacs_prim_corpus.py: the file names
	run("pipeline_max_export_skel", QStringList() << src << QDir::toNativeSeparators(folder("skel") + "/" + stem + ".skel"));
	run("pipeline_max_export_anim", QStringList() << src << QDir::toNativeSeparators(folder("anim") + "/" + stem + ".anim"));
	run("pipeline_max_export_swt", QStringList() << src << QDir::toNativeSeparators(folder("swt") + "/" + stem + ".swt"));
	run("pipeline_max_export_pacs_prim", QStringList() << src << QDir::toNativeSeparators(folder("pacs_prim") + "/" + stem + ".pacs_prim"));
	// clod_corpus.py and veget_corpus.py
	run("pipeline_max_export_clod", QStringList() << "--db" << g << src << QDir::toNativeSeparators(folder("clod")));
	run("pipeline_max_export_veget", QStringList() << "--db" << g << src << QDir::toNativeSeparators(folder("veget")));
	// gltf_corpus.py, ligo_ig_corpus.py
	if (ligo)
		run("pipeline_max_export_ig", QStringList() << "--ligo" << QDir::toNativeSeparators(folder("ig")) << "--db" << g << src);
	else
		run("pipeline_max_export_ig", QStringList() << "--db" << g << src << QDir::toNativeSeparators(folder("ig")));
	QStringList cmb;
	cmb << "--db" << g;
	if (ligo)
		cmb << "--ligo";
	run("pipeline_max_export_cmb", cmb << src << QDir::toNativeSeparators(folder("cmb")));
	// zone_corpus.py (the bank of the ecosystem of the brick), else the zone process
	if (ligo)
	{
		static const QRegularExpression ecosystem("/landscape/ligo/([^/]+)/max/[^/]+$", QRegularExpression::CaseInsensitiveOption);
		const QRegularExpressionMatch m = ecosystem.match(c.File);
		const QString bank = m.hasMatch() ? QString("%1/landscape/_texture_tiles/%2/%2.bank").arg(c.Graphics, m.captured(1)) : QString();
		QStringList zone;
		zone << "--ligo" << QDir::toNativeSeparators(folder("ligo"));
		if (!bank.isEmpty() && QFileInfo(bank).isFile())
			zone << "--bank" << QDir::toNativeSeparators(bank);
		run("pipeline_max_export_zone", zone << src);
		take(work + "/ligo/zones", "zone", "zone");
		take(work + "/ligo/zoneligos", "zoneligo", "ligozone");
	}
	else
	{
		run("pipeline_max_export_zone", QStringList() << "--zone" << QDir::toNativeSeparators(folder("zone") + "/" + stem + ".zone") << src);
		take(work + "/zone", "zone", "zone");
	}
	for (const char *kind : { "skel", "anim", "swt", "pacs_prim", "clod", "veget", "ig", "cmb" })
		take(work + "/" + kind, kind, kind == std::string("pacs_prim") ? QString("pacs_prim") : QString(kind));
	return out;
}

/// A folder name in letters that no code page but UTF-8 holds together (Greek and Japanese).
const char *const s_ForeignName = "\xCE\xB1\xCE\xB2\xCE\xB3_\xE6\x97\xA5\xE6\x9C\xAC";

#ifdef _WIN32
/// The resource type of a manifest in its wide form, for the W resource functions: RT_MANIFEST is MAKEINTRESOURCE(24), narrow or
/// wide by whether UNICODE is defined, which depends on the Qt version the program links
const LPCWSTR s_ManifestResourceType = MAKEINTRESOURCEW(24);

BOOL CALLBACK onManifestLanguage(HMODULE, LPCWSTR, LPCWSTR, WORD language, LONG_PTR languages)
{
	reinterpret_cast<std::vector<WORD> *>(languages)->push_back(language);
	return TRUE;
}
#endif

/// Copies of the tools in a folder that run with the code page of en-US (1252) whatever the system's, on Windows by the
/// activeCodePage of their manifest: the code page main() gets its arguments in on most systems of Western Europe and the
/// Americas, in which the letters of s_ForeignName are not. Elsewhere plain copies.
bool copyToolsWithCodePage(const std::vector<SToolStep> &steps, const QString &folder, QString &error)
{
	QDir().mkpath(folder);
	for (const SToolStep &step : steps)
	{
		const QString from = exportToolPath(step.Tool);
		const QString to = QDir(folder).filePath(QFileInfo(from).fileName());
		if (QFileInfo::exists(to))
			continue;
		if (!QFile::copy(from, to))
		{
			error = QString("'%1' cannot be copied to '%2'").arg(from, to);
			return false;
		}
#ifdef _WIN32
		const std::wstring path = QDir::toNativeSeparators(to).toStdWString();
		// the manifest the copy has, in whatever language, makes way for one with the code page
		std::vector<WORD> languages;
		HMODULE module = LoadLibraryExW(path.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
		if (module)
		{
			EnumResourceLanguagesW(module, s_ManifestResourceType, MAKEINTRESOURCEW(1), onManifestLanguage, (LONG_PTR)&languages);
			FreeLibrary(module);
		}
		static const char manifest[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
		                               "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
		                               "<trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\"><security><requestedPrivileges>"
		                               "<requestedExecutionLevel level=\"asInvoker\" uiAccess=\"false\"/></requestedPrivileges></security></trustInfo>\n"
		                               "<application xmlns=\"urn:schemas-microsoft-com:asm.v3\"><windowsSettings>"
		                               "<activeCodePage xmlns=\"http://schemas.microsoft.com/SMI/2019/WindowsSettings\">en-US</activeCodePage>"
		                               "</windowsSettings></application>\n"
		                               "</assembly>\n";
		HANDLE update = BeginUpdateResourceW(path.c_str(), FALSE);
		bool updated = update != NULL;
		for (size_t i = 0; updated && i < languages.size(); ++i)
			updated = UpdateResourceW(update, s_ManifestResourceType, MAKEINTRESOURCEW(1), languages[i], NULL, 0) != FALSE;
		updated = updated
		    && UpdateResourceW(update, s_ManifestResourceType, MAKEINTRESOURCEW(1), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), (LPVOID)manifest, sizeof(manifest) - 1)
		        != FALSE;
		if (update != NULL && !EndUpdateResourceW(update, updated ? FALSE : TRUE))
			updated = false;
		if (!updated)
		{
			error = QString("'%1' cannot be given a manifest (error %2)").arg(to).arg((qulonglong)GetLastError());
			return false;
		}
#endif
	}
	return true;
}

/// The tools of the jobs come from a folder for as long as it lives.
struct SToolFolderScope
{
	explicit SToolFolderScope(const QString &folder) { setExportToolFolder(folder); }
	~SToolFolderScope() { setExportToolFolder(QString()); }
};

bool runJob(CToolJob &job, int msecs)
{
	QString error;
	if (!job.start(error))
	{
		ADD_FAILURE() << error.toStdString();
		return false;
	}
	return waitFor([&job]() { return !job.running(); }, msecs);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Which exports apply

TEST(CUTMtledDocExport, aPlainMaxSceneRunsTheShapeExportAndTheToolsThatTellThemselves)
{
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(maxContent("C:/project/graphics/stuff/a/crate.max"), false, plan, error)) << error.toStdString();
	EXPECT_TRUE(plan.Snapshot);
	ASSERT_TRUE(stepOf(plan, "shape"));
	const SToolStep &shape = *stepOf(plan, "shape");
	EXPECT_EQ("pipeline_max_export_shape", shape.Tool.toStdString());
	EXPECT_TRUE(shape.Arguments.contains("--db"));
	EXPECT_TRUE(shape.Arguments.contains("--coarse-out"));
	EXPECT_TRUE(shape.Arguments.contains("--anim-out"));
	EXPECT_FALSE(shape.Arguments.contains("--lm-scene")) << "no lightmap scene without the lightmaps";
	EXPECT_EQ("{source}", shape.Arguments[shape.Arguments.size() - 2].toStdString());
	// what only the tool can tell runs: animation, weight template, character LODs, vegetables
	for (const char *id : { "anim", "swt", "clod", "veget" })
		EXPECT_TRUE(stepOf(plan, id)) << id;
	// what the scene tells does not
	for (const char *id : { "skel", "ig", "cmb", "pacs_prim", "zone", "lightmap" })
		EXPECT_FALSE(stepOf(plan, id)) << id;
	ASSERT_TRUE(kindOf(plan, "skel"));
	EXPECT_FALSE(kindOf(plan, "skel")->Runs);
	EXPECT_EQ("The scene has no Bip01.", kindOf(plan, "skel")->Reason.toStdString());
	EXPECT_FALSE(kindOf(plan, "ig")->Runs);
	EXPECT_FALSE(kindOf(plan, "cmb")->Runs);
	EXPECT_FALSE(kindOf(plan, "pacs_prim")->Runs);
	EXPECT_FALSE(kindOf(plan, "zone")->Runs);
	// the names the tools give the files of the whole file: the stem as it is
	EXPECT_TRUE(stepOf(plan, "anim")->Arguments.contains("{stage:anim}/crate.anim"));
	EXPECT_EQ(3, stepOf(plan, "anim")->NothingCode);
	EXPECT_FALSE(stepOf(plan, "anim")->NothingLine.isEmpty()) << "exit code 3 is also the one of a program that stops";
	// one folder per kind
	for (const SToolStep &s : plan.Steps)
	{
		for (const SStepOutput &o : s.Outputs)
		{
			if (o.Keep)
				EXPECT_FALSE(o.Destination.isEmpty()) << s.Id.toStdString();
		}
	}
	EXPECT_EQ("shape", stepOf(plan, "shape")->Outputs[0].Destination.toStdString());
	EXPECT_EQ("shape_coarse", stepOf(plan, "shape")->Outputs[1].Destination.toStdString());
	EXPECT_EQ("shape_anim", stepOf(plan, "shape")->Outputs[2].Destination.toStdString());
	EXPECT_FALSE(stepOf(plan, "shape")->Outputs[3].Keep) << "the lightmap scene is no output";
}

TEST(CUTMtledDocExport, theSceneDecidesTheSkeletonInstanceGroupsCollisionAndPacs)
{
	SExportContent c = maxContent("C:/project/graphics/stuff/a/Fy_Hom_Skel.max");
	SExportPlan plan;
	QString error;
	c.Bip01Nodes << "'Bip01' at the top of the scene";
	c.InstanceGroup = true;
	c.Collision = true;
	c.Pacs = true;
	ASSERT_TRUE(planSceneExport(c, false, plan, error));
	ASSERT_TRUE(stepOf(plan, "skel"));
	EXPECT_TRUE(stepOf(plan, "skel")->Arguments.contains("{stage:skel}/Fy_Hom_Skel.skel"));
	EXPECT_EQ(3, stepOf(plan, "skel")->NothingCode);
	ASSERT_TRUE(stepOf(plan, "ig"));
	EXPECT_FALSE(stepOf(plan, "ig")->Arguments.contains("--ligo"));
	ASSERT_TRUE(stepOf(plan, "cmb"));
	EXPECT_FALSE(stepOf(plan, "cmb")->Arguments.contains("--ligo"));
	ASSERT_TRUE(stepOf(plan, "pacs_prim"));
	EXPECT_TRUE(stepOf(plan, "pacs_prim")->Arguments.contains("{stage:pacs_prim}/Fy_Hom_Skel.pacs_prim"));
	EXPECT_FALSE(stepOf(plan, "zone"));
}

// The skeleton and animation tools start from the one node named Bip01 wherever it is in the scene (an animated skeleton can
// be attached under a mount) and refuse a file with several nodes of the name: the plan runs the skeleton of a Bip01 under
// another node, and neither the skeleton nor the animation with several, with the reason of the tools and the nodes, which
// the result says as a warning
TEST(CUTMtledDocExport, theSkeletonIsOfTheOneBip01AtAnyDepthAndOfNoneOfSeveral)
{
	SExportContent c = maxContent("C:/project/graphics/stuff/a/Fy_Mount_Attack.max");
	c.Bip01Nodes << "'Bip01' under 'stick_1'";
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(c, false, plan, error)) << error.toStdString();
	ASSERT_TRUE(stepOf(plan, "skel")) << "a Bip01 under another node is the root of the skeleton";
	EXPECT_TRUE(stepOf(plan, "skel")->Arguments.contains("{stage:skel}/Fy_Mount_Attack.skel"));
	EXPECT_TRUE(kindOf(plan, "skel")->Runs);
	ASSERT_TRUE(stepOf(plan, "anim"));
	EXPECT_TRUE(kindOf(plan, "anim")->Runs);
	EXPECT_TRUE(plan.Problems.isEmpty());
	// a second one, anywhere: neither runs, and both say why
	c.Bip01Nodes << "'bip01' at the top of the scene";
	ASSERT_TRUE(planSceneExport(c, false, plan, error)) << error.toStdString();
	EXPECT_FALSE(stepOf(plan, "skel"));
	EXPECT_FALSE(stepOf(plan, "anim"));
	const std::string reason = "2 nodes are named Bip01 ('Bip01' under 'stick_1'; 'bip01' at the top of the scene): the skeleton and the animation start "
	                           "from the node of that name, and which of them 3ds Max finds is in nothing the file stores. Rename all of them but one.";
	ASSERT_TRUE(kindOf(plan, "skel") && kindOf(plan, "anim"));
	EXPECT_FALSE(kindOf(plan, "skel")->Runs);
	EXPECT_EQ(reason, kindOf(plan, "skel")->Reason.toStdString());
	EXPECT_FALSE(kindOf(plan, "anim")->Runs);
	EXPECT_EQ(reason, kindOf(plan, "anim")->Reason.toStdString());
	// the other tools run as for any scene
	for (const char *id : { "shape", "swt", "clod", "veget" })
		EXPECT_TRUE(stepOf(plan, id)) << id;
	// a mistake of the file, which the tools report as an error: the result says it as a warning, on a line of its own before
	// the kinds that are not exported, which stay notes
	EXPECT_EQ(QStringList() << QString::fromStdString(reason), plan.Problems);
	{
		std::vector<TSeverity> severities;
		const QStringList text = exportResultText(c.File, plan, SToolJobResult(), "C:/out", QStringList(), &severities).split('\n');
		ASSERT_EQ((size_t)text.size(), severities.size());
		const int problem = text.indexOf(QString::fromStdString(reason));
		ASSERT_NE(-1, problem) << text.join("\n").toStdString();
		EXPECT_EQ(SeverityWarning, severities[problem]);
		const int skipped = text.indexOf("Not exported for this file:");
		ASSERT_GT(skipped, problem) << text.join("\n").toStdString();
		for (const char *title : { "Skeleton", "Animation" })
		{
			const int line = text.indexOf(QString("    %1: %2").arg(QString::fromUtf8(title), QString::fromStdString(reason)));
			ASSERT_GT(line, skipped) << title << ": " << text.join("\n").toStdString();
			EXPECT_EQ(SeverityInfo, severities[line]) << title;
		}
	}
	// none: the animation runs (the nodes flagged to export theirs), the skeleton does not, and the file has no mistake
	c.Bip01Nodes.clear();
	ASSERT_TRUE(planSceneExport(c, false, plan, error)) << error.toStdString();
	EXPECT_FALSE(stepOf(plan, "skel"));
	EXPECT_EQ("The scene has no Bip01.", kindOf(plan, "skel")->Reason.toStdString());
	EXPECT_TRUE(stepOf(plan, "anim"));
	EXPECT_TRUE(plan.Problems.isEmpty());
}

TEST(CUTMtledDocExport, aLigoBrickRunsTheLigoZoneInstanceGroupAndCollisionExports)
{
	SExportContent c = maxContent("C:/project/graphics/landscape/ligo/desert/max/zonematerial-converted-151_dz.max");
	c.Patch = true;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(c, false, plan, error));
	ASSERT_TRUE(stepOf(plan, "zone"));
	const SToolStep &zone = *stepOf(plan, "zone");
	EXPECT_TRUE(zone.Arguments.contains("--ligo"));
	EXPECT_FALSE(zone.Arguments.contains("--zone"));
	ASSERT_EQ(2u, zone.Outputs.size());
	EXPECT_EQ("zone", zone.Outputs[0].Destination.toStdString());
	EXPECT_EQ("zoneligo", zone.Outputs[1].Destination.toStdString());
	// the bank of the ecosystem is not there: said, the tool runs without it
	EXPECT_FALSE(zone.Arguments.contains("--bank"));
	bool said = false;
	for (const QString &n : plan.Notes)
		said = said || n.contains("tile bank");
	EXPECT_TRUE(said);
	// by the ligo protocol, without a node of the scene asking for it
	ASSERT_TRUE(stepOf(plan, "ig"));
	EXPECT_TRUE(stepOf(plan, "ig")->Arguments.contains("--ligo"));
	EXPECT_EQ(-1, stepOf(plan, "ig")->NothingCode) << "the ligo mode never says nothing with 3";
	ASSERT_TRUE(stepOf(plan, "cmb"));
	EXPECT_TRUE(stepOf(plan, "cmb")->Arguments.contains("--ligo"));
	// a patch mesh in another file: the zone process
	c.File = "C:/project/graphics/landscape/zones/fyros/zone_a.max";
	ASSERT_TRUE(planSceneExport(c, false, plan, error));
	ASSERT_TRUE(stepOf(plan, "zone"));
	EXPECT_TRUE(stepOf(plan, "zone")->Arguments.contains("--zone"));
	EXPECT_TRUE(stepOf(plan, "zone")->Arguments.contains("{stage:zone}/zone_a.zone"));
	EXPECT_FALSE(kindOf(plan, "zoneligo")->Runs);
	EXPECT_FALSE(stepOf(plan, "ig"));
}

TEST(CUTMtledDocExport, theLightmapsFollowTheShapeExportWithTheProjectsOptions)
{
	SExportContent c = maxContent("C:/project/graphics/stuff/a/Hall.max");
	c.TextureFolders << "C:/project/graphics/stuff/_textures";
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(c, true, plan, error));
	ASSERT_TRUE(stepOf(plan, "shape"));
	EXPECT_TRUE(stepOf(plan, "shape")->Arguments.contains("--lm-scene"));
	ASSERT_TRUE(stepOf(plan, "lightmap"));
	const SToolStep &lm = *stepOf(plan, "lightmap");
	EXPECT_EQ("shape_lightmapper", lm.Tool.toStdString());
	EXPECT_EQ(0, lm.After);
	EXPECT_EQ("{stage-of:0:lm}/hall.lmscene", lm.Requires.toStdString()) << "the lightmap scene is named in lower case";
	EXPECT_TRUE(lm.KeepOnFailure);
	EXPECT_TRUE(lm.LightmapFiles);
	EXPECT_TRUE(lm.Arguments.contains("--texture-path"));
	EXPECT_TRUE(lm.Arguments.contains(QDir::toNativeSeparators("C:/project/graphics/stuff/_textures")));
	// the project says no lighting: plain shapes, no lightmaps
	plan.Options.ExportLighting = false;
	SShapeOptions off;
	parseShapeOptions("ShapeExportOptExportLighting = \"false\"\n", "process.py", off);
	EXPECT_FALSE(off.ExportLighting);
	// a model read through assimp has no lightmap scene
	SExportContent obj;
	obj.File = "C:/project/graphics/stuff/a/crate.obj";
	obj.Kind = DocumentAssimp;
	EXPECT_FALSE(planSceneExport(obj, true, plan, error));
	EXPECT_NE(-1, error.indexOf("no lightmap setup"));
	ASSERT_TRUE(planSceneExport(obj, false, plan, error));
	ASSERT_EQ(1u, plan.Steps.size());
	EXPECT_EQ("mesh_export", plan.Steps[0].Tool.toStdString());
	EXPECT_EQ("-d", plan.Steps[0].Arguments[0].toStdString()) << "as the shape process runs it";
	EXPECT_EQ("out/error.log", plan.Steps[0].Log.toStdString());
	EXPECT_FALSE(plan.Snapshot) << "a model names its other files relative to itself";
	// a glTF of the .max converter: the exact route, each kind into its folder, its lightmap scene for the lightmapper
	SExportContent gltf = obj;
	gltf.File = "C:/project/graphics/stuff/a/hall_copy.gltf";
	gltf.ConverterGltf = true;
	gltf.LightmapScene = true;
	gltf.LightmapSceneName = "hall";
	ASSERT_TRUE(planSceneExport(gltf, true, plan, error)) << error.toStdString();
	ASSERT_EQ(2u, plan.Steps.size());
	EXPECT_TRUE(plan.Steps[0].Arguments.contains("--coarse-dst"));
	EXPECT_TRUE(plan.Steps[0].KeepOnFailure);
	EXPECT_EQ("{stage-of:0:out}/hall.lmscene", plan.Steps[1].Requires.toStdString());
}

TEST(CUTMtledDocExport, theShapeOptionsAreReadFromProcessPy)
{
	SShapeOptions o;
	parseShapeOptions("# shape\nShapeExportOptExportLighting = \"true\"\nShapeExportOptShadow = \"false\"\nShapeExportOptLightingLimit = 1\n"
	                  "ShapeExportOptLumelSize = \"0.5\"\nShapeExportOptOversampling = 8 # lacustre\nShapeExportOpt8BitsLightmap = \"false\"\n"
	                  "ShapeExportOptLightmapLog = \"true\"\nShapeExportOptOversampling = 4\nShapeExportOptLightingLimit = SomeName\n",
	    "process.py", o);
	EXPECT_TRUE(o.ExportLighting);
	EXPECT_FALSE(o.Shadow);
	EXPECT_EQ(0, o.LightingLimit) << "the last assignment is what Python gives: one the reader does not follow is said, and the tool's default stays";
	EXPECT_EQ("0.5", o.LumelSize.toStdString());
	EXPECT_EQ(4, o.Oversampling) << "the last assignment wins, as Python runs the file";
	EXPECT_TRUE(o.LightmapLog);
	ASSERT_EQ(1, o.Notes.size());
	EXPECT_NE(-1, o.Notes[0].indexOf("Line 10")) << o.Notes[0].toStdString();
	EXPECT_NE(-1, o.Notes[0].indexOf("SomeName")) << o.Notes[0].toStdString();
	// and why the options are not all the project's, with the remedy (the lightmap preview says it)
	ASSERT_EQ(1, o.Problems.size());
	EXPECT_NE(-1, o.Problems[0].indexOf("Line 10")) << o.Problems[0].toStdString();
	EXPECT_NE(-1, o.Problems[0].indexOf("give it as a plain value")) << o.Problems[0].toStdString();
	const QStringList a = lightmapperArguments(o);
	EXPECT_EQ("--lumel-size 0.5 --oversampling 4 --no-shadow --lightmap-log", a.join(' ').toStdString());
	EXPECT_TRUE(lightmapperArguments(SShapeOptions()).isEmpty()) << "the tool's defaults are not given";
}

TEST(CUTMtledDocExport, theShapeOptionsComeFromTheProjectThatExportsTheFolder)
{
	CScratchProject project("doc_export_options");
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(root + "/leveldesign/workspace/continents/lake");
	QFile d(root + "/leveldesign/workspace/continents/lake/directories.py");
	ASSERT_TRUE(d.open(QIODevice::WriteOnly));
	d.write("ShapeSourceDirectories = [ ]\nShapeSourceDirectories += [ \"stuff/lake/decors\" ]\n");
	d.close();
	QFile p(root + "/leveldesign/workspace/continents/lake/process.py");
	ASSERT_TRUE(p.open(QIODevice::WriteOnly));
	p.write("ShapeExportOptOversampling = 8\nShapeExportOptLightingLimit = 0\n");
	p.close();
	SShapeOptions o = shapeOptionsFor(graphics + "/stuff/lake/decors/hut.max", root, graphics);
	EXPECT_EQ("continents/lake", o.Project.toStdString());
	EXPECT_EQ(8, o.Oversampling);
	EXPECT_TRUE(o.Problems.isEmpty()) << o.Problems.join("\n").toStdString();
	// a folder no project exports: the tool's own options, said, and why with the remedy
	o = shapeOptionsFor(graphics + "/stuff/other/hut.max", root, graphics);
	EXPECT_TRUE(o.Project.isEmpty());
	EXPECT_EQ(1, o.Oversampling);
	ASSERT_EQ(1, o.Notes.size());
	EXPECT_NE(-1, o.Notes[0].indexOf("No project of the build workspace"));
	ASSERT_EQ(1, o.Problems.size());
	EXPECT_NE(-1, o.Problems[0].indexOf("No project of the build workspace exports the folder 'stuff/other'")) << o.Problems[0].toStdString();
	EXPECT_NE(-1, o.Problems[0].indexOf("add it to the ShapeSourceDirectories")) << o.Problems[0].toStdString();
}

// ---------------------------------------------------------------------------------------------
// The job

TEST(CUTMtledDocExport, aMissingToolStopsTheJobBeforeAnythingIsWritten)
{
	CScratchProject project("doc_export_missing_tool");
	const QString empty = QString::fromStdString(project.scratch().mkdir("no_tools"));
	const QString out = QString::fromStdString(project.scratch().mkdir("out"));
	setExportToolFolder(empty);
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(maxContent(QString::fromStdString(project.graphics()) + "/a.max"), false, plan, error));
	CToolJob job(out, plan.Steps);
	EXPECT_FALSE(job.start(error));
	const QString expected = QDir::toNativeSeparators(exportToolPath("pipeline_max_export_shape"));
	const QString lightmapper = QDir::toNativeSeparators(exportToolPath("shape_lightmapper"));
	setExportToolFolder(QString());
	EXPECT_NE(-1, error.indexOf(expected)) << error.toStdString() << ": the expected path is named";
	EXPECT_NE(-1, error.indexOf("the editor looks for them at"));
	// one tool missing: that one
	setExportToolFolder(QString());
	std::vector<SToolStep> one(1, plan.Steps[0]);
	one[0].Tool = "shape_lightmapper_not_built";
	CToolJob single(out, one);
	EXPECT_FALSE(single.start(error));
	EXPECT_NE(-1, error.indexOf(QDir::toNativeSeparators(exportToolPath("shape_lightmapper_not_built")))) << error.toStdString();
	EXPECT_NE(-1, error.indexOf("The export tool shape_lightmapper_not_built is missing"));
	(void)lightmapper;
	EXPECT_TRUE(filesOf(out).empty());
	EXPECT_TRUE(QDir(out).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
}

TEST(CUTMtledDocExport, aFolderThatIsNotThereIsRefused)
{
	CScratchProject project("doc_export_no_folder");
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(maxContent(QString::fromStdString(project.graphics()) + "/a.max"), false, plan, error));
	CToolJob job(QString::fromStdString(project.scratch().dir()) + "not_there", plan.Steps);
	EXPECT_FALSE(job.start(error));
	EXPECT_NE(-1, error.indexOf("does not exist"));
}

TEST(CUTMtledDocExport, whatTheToolsReportIsKeptWithoutThePlaceInTheSources)
{
	QStringList errors, warnings, undone;
	classifyToolOutput("INF  1a2b lightmap_writer.cpp 129 SLMWRITER::writeLightmapFiles shape_lightmapper.exe : SAVE C:/x/m_door_0.tga\n"
	                   "WRN  1a2b lightmap_writer.cpp 136 SLMWRITER::writeLightmapFiles shape_lightmapper.exe : Failed to delete file C:/x/m_door_3.tga\r\n"
	                   "ERR  1a2b file.cpp 325 NLMISC::COFile::open mesh_export.exe : cannot open the file\n"
	                   "AST  1a2b debug.cpp 10 f tool.exe : an assertion\n"
	                   "\r\rDEFERRED multi-lod receiver 'tower' (3 geoms) - not lightmapped yet\n"
	                   "ERROR\tC:/x/model.gltf\t1700000000\tThe node 'a:b' gives no shape\n"
	                   "WRN  1a2b mesh_utils.cpp 186 buildNodeShape mesh_export.exe : The node 'a:b' gives no shape\n"
	                   "SKIPCLASS mesh-eval 1\nSKIPCLASS ambiguous-lod-name 0\nSKIPCLASS water 3\nEXPORTED 1 shapes\n",
	    errors, warnings, undone);
	EXPECT_EQ(QStringList({ "ERROR: cannot open the file", "ERROR: an assertion", "ERROR: The node 'a:b' gives no shape" }), errors);
	// (the nodes without a shape are counted in words, and nothing is said of a reason no node has)
	EXPECT_EQ(QStringList({ "WARNING: Failed to delete file C:/x/m_door_3.tga", "1 node gives no shape: its mesh is not evaluated",
	              "3 nodes give no shape: their water material does not make a water shape" }),
	    warnings)
	    << "a message both logged and written as an error is the error once";
	EXPECT_EQ(QStringList({ "DEFERRED multi-lod receiver 'tower' (3 geoms) - not lightmapped yet" }), undone);
}

TEST(CUTMtledDocExport, namesThatCannotNameTheirFilesStopTheExportBeforeAnyTool)
{
	SExportContent c = maxContent("C:/project/graphics/stuff/a/door.max");
	c.UnusableNames << "the object '..\\..\\esc' (it holds '\\', which a file name cannot hold on every system)";
	SExportPlan plan;
	QString error;
	EXPECT_FALSE(planSceneExport(c, false, plan, error));
	EXPECT_TRUE(plan.Steps.empty());
	EXPECT_NE(-1, error.indexOf("door.max is not exported: the names of this part cannot name its file: the object '..\\..\\esc'")) << error.toStdString();
	EXPECT_NE(-1, error.indexOf("Rename them in 3ds Max")) << error.toStdString();
	// a model whose nodes give no shape: their reasons
	SExportContent m;
	m.File = "C:/project/graphics/stuff/a/crate.obj";
	m.Kind = DocumentAssimp;
	m.NodeProblems << "The node 'a:b' gives no shape: its name cannot name the shape file.";
	EXPECT_FALSE(planSceneExport(m, false, plan, error));
	EXPECT_NE(-1, error.indexOf("crate.obj is not exported: The node 'a:b' gives no shape")) << error.toStdString();
	// the rule of the tools: dots, spaces and letters of any language are fine
	QString why;
	EXPECT_TRUE(usableExportName(QString::fromUtf8("Tour d'\xC3\xA9t\xC3\xA9.v2.shape"), why));
	EXPECT_FALSE(usableExportName("nul.shape", why));
	EXPECT_NE(-1, why.indexOf("device"));
}

TEST(CUTMtledDocExport, aConvertedGltfWithANameThatCannotNameItsFileIsNotExported)
{
	// a glTF saved from a .max file whose shape name and instance group climb out of the export's folders
	CScratchProject project("doc_export_converted_names");
	std::string text = gltfText("{\"name\":\"Plank\",\"mesh\":0,\"extras\":{\"nel_shape\":true,\"nel_shape_name\":\"../../../../escape_e2e\"}}",
	    "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0");
	const size_t at = text.find("{\"version\":\"2.0\"}");
	ASSERT_NE(std::string::npos, at);
	text.replace(at, 17, "{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"plank.max\",\"nel_igs\":[{\"name\":\"..\\\\up\",\"data\":\"00\"},{\"name\":\"fine one\",\"data\":\"00\"}]}}");
	const QString model = QString::fromStdString(project.write("stuff/conv/planche.gltf", text));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(model, OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	ASSERT_TRUE(content.ConverterGltf);
	ASSERT_EQ(2, content.UnusableNames.size()) << content.UnusableNames.join("; ").toStdString();
	EXPECT_NE(-1, content.UnusableNames[0].indexOf("the shape name of the object 'Plank': '../../../../escape_e2e' (it holds '/'")) << content.UnusableNames[0].toStdString();
	EXPECT_NE(-1, content.UnusableNames[1].indexOf("the instance group '..\\up' (it holds '\\'")) << content.UnusableNames[1].toStdString();
	SExportPlan plan;
	EXPECT_FALSE(planSceneExport(content, false, plan, error));
	EXPECT_NE(-1, error.indexOf("save the .max file as glTF again")) << error.toStdString();
}

TEST(CUTMtledDocExport, theConversionOfSaveAsGetsTheArgumentsOfTheExport)
{
	// a ligo brick of an ecosystem with its tile bank, particle systems in a particle folder of the workspace (and in a folder no
	// list names), a project without lighting. The tools are given no particle folder: the instance groups read the file of a
	// particle system where the system stores it, in the graphics folder
	CScratchProject project("doc_export_converter_arguments");
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	project.write("sfx/fx/fire.ps", "ps");
	project.write("sfx/unlisted/smoke.ps", "ps");
	project.write("landscape/_texture_tiles/desert/desert.bank", "bank");
	QDir().mkpath(root + "/leveldesign/workspace/ecosystems/desert");
	QFile d(root + "/leveldesign/workspace/ecosystems/desert/directories.py");
	ASSERT_TRUE(d.open(QIODevice::WriteOnly));
	d.write("ShapeSourceDirectories = [ \"landscape/ligo/desert/max\" ]\nPsSourceDirectories = [ \"sfx/fx\" ]\n");
	d.close();
	QFile p(root + "/leveldesign/workspace/ecosystems/desert/process.py");
	ASSERT_TRUE(p.open(QIODevice::WriteOnly));
	p.write("ShapeExportOptExportLighting = \"false\"\n");
	p.close();
	SExportContent c;
	c.File = graphics + "/landscape/ligo/desert/max/zonematerial-converted-151_dz.max";
	c.Kind = DocumentMax;
	c.Root = root;
	c.Graphics = graphics;
	const std::vector<SToolStep> steps = gltfConverterSteps(c);
	ASSERT_EQ(1u, steps.size());
	const QStringList &a = steps[0].Arguments;
	EXPECT_EQ("pipeline_max_export_gltf", steps[0].Tool.toStdString());
	EXPECT_FALSE(a.contains("--ps-path")) << a.join(' ').toStdString();
	EXPECT_FALSE(a.contains(QDir::toNativeSeparators(graphics + "/sfx/fx"))) << a.join(' ').toStdString();
	EXPECT_EQ(a.indexOf("--zone-bank") + 1, a.indexOf(QDir::toNativeSeparators(graphics + "/landscape/_texture_tiles/desert/desert.bank"))) << a.join(' ').toStdString();
	EXPECT_TRUE(a.contains("--no-lighting")) << a.join(' ').toStdString();
	EXPECT_EQ("{stage:gltf}", a.last().toStdString());
	// the export of the same file gives the tools the same bank, and no particle folder either
	c.Patch = true;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(c, false, plan, error)) << error.toStdString();
	EXPECT_FALSE(stepOf(plan, "ig")->Arguments.contains("--ps-path")) << stepOf(plan, "ig")->Arguments.join(' ').toStdString();
	EXPECT_FALSE(stepOf(plan, "ig")->Arguments.contains(QDir::toNativeSeparators(graphics + "/sfx/fx")));
	EXPECT_TRUE(stepOf(plan, "zone")->Arguments.contains(QDir::toNativeSeparators(graphics + "/landscape/_texture_tiles/desert/desert.bank")));
	EXPECT_TRUE(stepOf(plan, "shape")->Arguments.contains("--no-lighting"));
}

#ifdef NL_MTLED_WITH_MAX
TEST(CUTMtledDocExport, aMaxSceneWithRenamedObjectsIsRefusedAndTheToolWritesNothingOfThem)
{
	if (!QFileInfo(exportToolPath("pipeline_max_export_shape")).isFile())
		GTEST_SKIP() << "the export tools are not built beside the test";
	// the street sample with its eight spheres renamed (each name stored once, as UTF-16, of the same length) so that their
	// shapes would be written two folders up
	std::string bytes;
	ASSERT_TRUE(readFileBytes(std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", bytes));
	for (int i = 1; i <= 8; ++i)
	{
		const std::string from = NLMISC::toString("Sphere0%d", i), to = NLMISC::toString("..\\..\\e%d", i);
		std::string a, b;
		for (size_t k = 0; k < from.size(); ++k)
		{
			a += from[k];
			a += '\0';
			b += to[k];
			b += '\0';
		}
		const size_t at = bytes.find(a);
		ASSERT_NE(std::string::npos, at) << from;
		bytes.replace(at, a.size(), b);
	}
	CScratchProject project("doc_export_renamed");
	const QString file = QString::fromStdString(project.write("stuff/x/y/street.max", bytes));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(file, OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	// the editor: refused before any tool runs, the objects named
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	EXPECT_EQ(8, content.UnusableNames.size()) << content.UnusableNames.join("; ").toStdString();
	SExportPlan plan;
	EXPECT_FALSE(planSceneExport(content, false, plan, error));
	EXPECT_NE(-1, error.indexOf("the object '..\\..\\e1' (it holds '\\'")) << error.toStdString();
	// the tool itself, given the file all the same: an error per object, no file anywhere, and the step says so (and two
	// errors of Box02 of the sample, a Boolean object, whose mesh the file does not store: the asset error with its remedy,
	// and its shape not built, though the reference plugin builds it, the sample's shapes/box02.shape)
	content.UnusableNames.clear();
	ASSERT_TRUE(planSceneExport(content, false, plan, error)) << error.toStdString();
	const QString out = QString::fromStdString(project.scratch().mkdir("a/b/export"));
	CToolJob job(out, std::vector<SToolStep>(1, *stepOf(plan, "shape")));
	job.setSource(content.File, true);
	ASSERT_TRUE(runJob(job, 600000));
	const SStepResult &r = job.result().Steps[0];
	EXPECT_EQ(SStepResult::Failed, r.Status);
	EXPECT_NE(-1, r.Error.indexOf("the tool failed (exit code 1)")) << r.Error.toStdString();
	ASSERT_EQ(10, r.Errors.size()) << r.Errors.join("\n").toStdString();
	int names = 0, box = 0, asset = 0;
	for (const QString &e : r.Errors)
	{
		names += e.indexOf("its name cannot name its shape file") != -1 ? 1 : 0;
		box += e.indexOf("node 'Box02': its shape is not built: its object is not read as a mesh") != -1 ? 1 : 0;
		asset += e.startsWith("ASSET ERROR: node 'Box02' in ") && e.contains("Collapse the object to an Editable Mesh") ? 1 : 0;
	}
	EXPECT_EQ(8, names) << r.Errors.join("\n").toStdString();
	EXPECT_EQ(1, box) << r.Errors.join("\n").toStdString();
	EXPECT_EQ(1, asset) << r.Errors.join("\n").toStdString();
	const QString text = exportResultText(content.File, plan, job.result(), out, QStringList());
	EXPECT_NE(-1, text.indexOf("Shapes: failed, nothing of it was written")) << text.toStdString();
	EXPECT_EQ(-1, text.indexOf(CToolJob::stagingPrefix())) << "the lines name the scene, not its staged copy: " << text.toStdString();
	QDirIterator it(QString::fromStdString(project.scratch().dir()), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		const QString f = it.next();
		EXPECT_FALSE(QFileInfo(f).fileName().startsWith("e") && f.endsWith(".shape")) << f.toStdString();
	}
}
#endif

class CUTMtledDocExportCorpus : public testing::Test
{
protected:
	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		if (!QFileInfo(exportToolPath("pipeline_max_export_shape")).isFile())
			GTEST_SKIP() << "the export tools are not built beside the test";
		m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
		m_Session.setProbing(false);
		QString error;
		ASSERT_TRUE(m_Session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error)) << error.toStdString();
	}

	CDocument *open(const char *rel)
	{
		const QString file = QString::fromStdString(m_Graphics + rel);
		if (!QFileInfo(file).isFile())
			return nullptr;
		CDocument *doc = m_Session.open(file, OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// The export of a file against the tools run directly; what it wrote, by folder.
	void compare(const char *rel, bool lightmaps, const char *name, SToolJobResult *resultOut = nullptr, SExportPlan *planOut = nullptr)
	{
		CDocument *doc = open(rel);
		if (!doc)
		{
			if (!QFileInfo(QString::fromStdString(m_Graphics + rel)).isFile())
				GTEST_SKIP() << rel << " is not in the graphics checkout";
			return;
		}
		SExportContent content;
		SExportPlan plan;
		QString error;
		ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
		ASSERT_TRUE(planSceneExport(content, lightmaps, plan, error)) << error.toStdString();
		CScratchProject scratch(name);
		const QString out = QString::fromStdString(scratch.scratch().mkdir(m_ForeignFolders ? std::string("export_") + s_ForeignName : std::string("export")));
		CToolJob job(out, plan.Steps);
		job.setSource(content.File, plan.Snapshot);
		{
			std::unique_ptr<SToolFolderScope> codePage;
			if (m_ForeignFolders)
			{
				const QString tools = QString::fromStdString(scratch.scratch().mkdir("tools_cp1252"));
				ASSERT_TRUE(copyToolsWithCodePage(plan.Steps, tools, error)) << error.toStdString();
				codePage.reset(new SToolFolderScope(tools));
			}
			ASSERT_TRUE(runJob(job, 1800000)) << rel;
		}
		const SToolJobResult &result = job.result();
		EXPECT_FALSE(result.Cancelled);
		EXPECT_TRUE(result.Error.isEmpty()) << result.Error.toStdString();
		EXPECT_EQ(0, result.failedCount()) << exportResultText(content.File, plan, result, out, QStringList()).toStdString();
		EXPECT_TRUE(result.NotMoved.isEmpty()) << result.NotMoved.join("; ").toStdString();
		// nothing left of the staging folder
		EXPECT_TRUE(QDir(out).entryList(QStringList() << (CToolJob::stagingPrefix() + "*"), QDir::Dirs | QDir::Hidden).isEmpty());
		// the same files, byte for byte, as the pipeline's tools run on the file itself as its harnesses run them
		QString log;
		const std::map<QString, QByteArray> expected = pipelineOutputs(content, lightmaps, QString::fromStdString(scratch.scratch().mkdir("direct")), out, log);
		const std::map<QString, QByteArray> written = filesOf(out);
		QStringList missing, extra, differ;
		for (const auto &e : expected)
		{
			const auto w = written.find(e.first);
			if (w == written.end())
				missing << e.first;
			else if (w->second != e.second)
				differ << e.first;
		}
		for (const auto &w : written)
		{
			if (!expected.count(w.first))
				extra << w.first;
		}
		EXPECT_TRUE(missing.isEmpty()) << rel << ": not written: " << missing.join(", ").toStdString() << "\n"
		                               << log.toStdString();
		EXPECT_TRUE(extra.isEmpty()) << rel << ": written beyond the tools: " << extra.join(", ").toStdString();
		QString shown;
		for (const QString &d : differ)
		{
			if (d.endsWith(".txt") && expected.at(d).size() < 4096)
				shown += QString("\n%1, the tool's:\n%2\nthe export's:\n%3").arg(d, QString::fromUtf8(expected.at(d)), QString::fromUtf8(written.at(d)));
		}
		EXPECT_TRUE(differ.isEmpty()) << rel << ": not the tools' bytes: " << differ.join(", ").toStdString() << shown.toStdString();
		EXPECT_FALSE(written.empty()) << rel << ": the export wrote nothing";
		EXPECT_EQ((int)written.size(), result.Files.size());
		m_Last = written;
		if (resultOut)
			*resultOut = result;
		if (planOut)
			*planOut = plan;
		m_Session.close(doc);
	}

	bool has(const char *file) const
	{
		for (const auto &w : m_Last)
		{
			if (w.first == file)
				return true;
		}
		return false;
	}

	/// A file of the last export in the folder of a kind ("veget/"), with its extension.
	bool hasIn(const char *folder, const char *extension) const
	{
		for (const auto &w : m_Last)
		{
			if (w.first.startsWith(folder) && w.first.endsWith(extension))
				return true;
		}
		return false;
	}

	std::string m_Graphics;
	std::string m_Root;
	CSession m_Session;
	std::map<QString, QByteArray> m_Last;
	/// compare exports into a folder named in s_ForeignName with the tools in the code page of en-US (copyToolsWithCodePage)
	bool m_ForeignFolders = false;
};

TEST_F(CUTMtledDocExportCorpus, aBuildingWithLightmaps)
{
	SToolJobResult result;
	SExportPlan plan;
	compare("stuff/matis/decors/constructions/ma_acc_ascenseur.max", false, "doc_export_ascenseur", &result, &plan);
	EXPECT_TRUE(has("shape/ma_acc_ascenseur.shape"));
	// the shape process's options of the project that exports the folder
	EXPECT_FALSE(plan.Options.Project.isEmpty()) << plan.Options.Notes.join(" ").toStdString();
	compare("stuff/matis/decors/constructions/ma_acc_ascenseur.max", true, "doc_export_ascenseur_lm", &result, &plan);
	EXPECT_TRUE(has("shape/ma_acc_ascenseur.shape"));
	bool lightmap = false;
	for (const auto &w : m_Last)
		lightmap = lightmap || (w.first.startsWith("lightmap/") && w.first.endsWith(".tga"));
	EXPECT_TRUE(lightmap) << "the lightmaps of the receivers";
	const SToolStep *lm = stepOf(plan, "lightmap");
	ASSERT_TRUE(lm);
}

TEST_F(CUTMtledDocExportCorpus, onlyTheOlderLightmapsOfTheShapesPutInPlaceGo)
{
	CDocument *doc = open("stuff/matis/decors/constructions/ma_acc_ascenseur.max");
	if (!doc)
		GTEST_SKIP() << "ma_acc_ascenseur.max is not in the graphics checkout";
	SExportContent content;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	ASSERT_TRUE(planSceneExport(content, true, plan, error)) << error.toStdString();
	CScratchProject scratch("doc_export_older_lightmaps");
	const auto exportInto = [&](const QString &folder) {
		CToolJob *job = new CToolJob(folder, plan.Steps);
		job->setSource(content.File, plan.Snapshot);
		EXPECT_TRUE(runJob(*job, 1800000));
		return std::unique_ptr<CToolJob>(job);
	};
	// an object with lightmaps: '<p>_<object>_<n>.tga' beside 'shape/<object>.shape'
	const QString first = QString::fromStdString(scratch.scratch().mkdir("first"));
	ASSERT_EQ(0, exportInto(first)->result().failedCount());
	static const QRegularExpression lightmap("^(.)_(.+)_(\\d+)\\.tga$");
	QString prefix, object;
	for (const QString &tga : QDir(first + "/lightmap").entryList(QStringList() << "*.tga", QDir::Files))
	{
		const QRegularExpressionMatch m = lightmap.match(tga);
		if (m.hasMatch() && QFileInfo::exists(first + "/shape/" + m.captured(2) + ".shape"))
		{
			prefix = m.captured(1);
			object = m.captured(2);
			break;
		}
	}
	ASSERT_FALSE(object.isEmpty()) << "no lightmapped object in the export";
	const QString older = prefix + "_" + object + "_7.tga", locked = prefix + "_" + object + "_8.tga";
	const QStringList unrelated = { "v_7.tga", "v_42.tga", prefix + "_" + object + "x_7.tga", prefix + "_" + object + "_7.png", object + "_7.tga" };
	const auto prepare = [&](const QString &folder) {
		QDir().mkpath(folder + "/lightmap");
		// a list of its own: the one '<<' returns is the temporary's, gone before the loop reads it
		QStringList names = unrelated;
		names << older << locked;
		for (const QString &name : names)
		{
			QFile f(folder + "/lightmap/" + name);
			EXPECT_TRUE(f.open(QIODevice::WriteOnly));
			f.write("older");
		}
		QFile::setPermissions(folder + "/lightmap/" + locked, QFileDevice::ReadOwner | QFileDevice::ReadUser);
	};
	// the shape of the object put in place: its older lightmaps go, one that cannot be removed is said; no other file goes
	const QString second = QString::fromStdString(scratch.scratch().mkdir("second"));
	prepare(second);
	{
		std::unique_ptr<CToolJob> job = exportInto(second);
		const SToolJobResult &r = job->result();
		EXPECT_EQ(0, r.failedCount());
		EXPECT_FALSE(QFileInfo::exists(second + "/lightmap/" + older));
		EXPECT_TRUE(r.Removed.contains("lightmap/" + older)) << r.Removed.join(", ").toStdString();
		EXPECT_TRUE(QFileInfo::exists(second + "/lightmap/" + locked));
		ASSERT_EQ(1, r.NotRemoved.size()) << r.NotRemoved.join(", ").toStdString();
		EXPECT_TRUE(r.NotRemoved[0].startsWith("lightmap/" + locked + ": it cannot be removed")) << r.NotRemoved[0].toStdString();
		for (const QString &name : unrelated)
			EXPECT_TRUE(QFileInfo::exists(second + "/lightmap/" + name)) << name.toStdString();
		EXPECT_NE(-1, exportResultText(content.File, plan, r, second, QStringList()).indexOf("Older lightmaps of these objects, not removed:"));
	}
	QFile::setPermissions(second + "/lightmap/" + locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	// its shape not put in place (read-only): its older lightmaps stay with it
	const QString third = QString::fromStdString(scratch.scratch().mkdir("third"));
	prepare(third);
	QFile::setPermissions(third + "/lightmap/" + locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	QDir().mkpath(third + "/shape");
	{
		QFile shape(third + "/shape/" + object + ".shape");
		ASSERT_TRUE(shape.open(QIODevice::WriteOnly));
		shape.write("the user's");
	}
	QFile::setPermissions(third + "/shape/" + object + ".shape", QFileDevice::ReadOwner | QFileDevice::ReadUser);
	{
		std::unique_ptr<CToolJob> job = exportInto(third);
		const SToolJobResult &r = job->result();
		EXPECT_FALSE(r.NotMoved.isEmpty());
		EXPECT_TRUE(QFileInfo::exists(third + "/lightmap/" + older)) << "the shape that uses it stays";
		EXPECT_TRUE(QFileInfo::exists(third + "/lightmap/" + locked));
		EXPECT_FALSE(r.Removed.contains("lightmap/" + older)) << r.Removed.join(", ").toStdString();
		// nor are its new lightmaps put beside the shape that stays
		const QString layer0 = "lightmap/" + prefix + "_" + object + "_0.tga";
		EXPECT_FALSE(QFileInfo::exists(third + "/" + layer0));
		bool said = false;
		for (const QString &n : r.NotMoved)
			said = said || n.startsWith(layer0 + ": its lightmapped shape could not be put in place");
		EXPECT_TRUE(said) << r.NotMoved.join("\n").toStdString();
	}
	QFile::setPermissions(third + "/shape/" + object + ".shape", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	m_Session.close(doc);
}

TEST_F(CUTMtledDocExportCorpus, aSkeleton)
{
	compare("stuff/fyros/agents/actors/male/animation/skeletons/fy_hom_skel.max", false, "doc_export_skel");
	EXPECT_TRUE(has("skel/fy_hom_skel.skel"));
	compare("stuff/fyros/agents/actors/male/animation/skeletons/fy_hom_skel.max", true, "doc_export_skel_lm");
	EXPECT_TRUE(has("skel/fy_hom_skel.skel"));
}

// A Bip01 under another node (a rider's skeleton attached under its mount): the plan runs the skeleton tool, which writes the
// skeleton of it as it does run directly
TEST_F(CUTMtledDocExportCorpus, aSkeletonUnderAnotherNode)
{
	compare("stuff/fyros/agents/actors/female/animation/anims/fy_hof_monture_aquatique_demitour_gauche_attack.max", false, "doc_export_nested_skel");
	EXPECT_TRUE(has("skel/fy_hof_monture_aquatique_demitour_gauche_attack.skel"));
	EXPECT_TRUE(has("anim/fy_hof_monture_aquatique_demitour_gauche_attack.anim"));
}

// Two nodes named Bip01: the skeleton and animation tools refuse the file with an error line, and the plan runs neither and
// says the same of it, with the nodes
TEST_F(CUTMtledDocExportCorpus, twoNodesNamedBip01GiveNeitherASkeletonNorAnAnimation)
{
	const char *rel = "stuff/generique/agents/actors/male/wip/ge_hom_armor03_poor01.max";
	CDocument *doc = open(rel);
	if (!doc)
	{
		if (!QFileInfo(QString::fromStdString(m_Graphics + rel)).isFile())
			GTEST_SKIP() << rel << " is not in the graphics checkout";
		return;
	}
	SExportContent content;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	m_Session.close(doc);
	ASSERT_EQ(2, content.Bip01Nodes.size()) << content.Bip01Nodes.join("; ").toStdString();
	ASSERT_TRUE(planSceneExport(content, false, plan, error)) << error.toStdString();
	EXPECT_FALSE(stepOf(plan, "skel"));
	EXPECT_FALSE(stepOf(plan, "anim"));
	ASSERT_TRUE(kindOf(plan, "skel") && kindOf(plan, "anim"));
	EXPECT_FALSE(kindOf(plan, "skel")->Runs);
	EXPECT_FALSE(kindOf(plan, "anim")->Runs);
	const QString reason = kindOf(plan, "skel")->Reason;
	EXPECT_EQ(reason.toStdString(), kindOf(plan, "anim")->Reason.toStdString());
	EXPECT_EQ(QStringList() << reason, plan.Problems);
	// what the plan and the error lines of the tools both say: how many nodes, the rule and the remedy
	const QStringList same = { "2 nodes are named Bip01 (", "): the skeleton and the animation start from the node of that name, and which of them ",
		" finds is in nothing the file stores. Rename all of them but one." };
	for (const QString &part : same)
		EXPECT_NE(-1, reason.indexOf(part)) << reason.toStdString();
	CScratchProject scratch("doc_export_two_bip01");
	const QString work = QString::fromStdString(scratch.scratch().mkdir("direct"));
	for (const char *tool : { "skel", "anim" })
	{
		const QString out = work + "/" + QFileInfo(content.File).completeBaseName() + "." + tool;
		QString output;
		EXPECT_EQ(1, runTool(QString("pipeline_max_export_") + tool, QStringList() << QDir::toNativeSeparators(content.File) << QDir::toNativeSeparators(out), work + "/cwd", output))
		    << tool << ": " << output.toStdString();
		EXPECT_FALSE(QFileInfo::exists(out)) << tool;
		for (const QString &part : same)
			EXPECT_NE(-1, output.indexOf(part)) << tool << ": " << output.toStdString();
	}
	// Export Scene on the file, as the window runs it: the steps it runs (the shapes and the tools that tell themselves; no
	// skeleton, no animation) end without a failure, and the result says the mistake of the file as a warning
	const QString exported = QString::fromStdString(scratch.scratch().mkdir("export"));
	CToolJob job(exported, plan.Steps);
	job.setSource(content.File, plan.Snapshot);
	ASSERT_TRUE(runJob(job, 1800000));
	const SToolJobResult &result = job.result();
	ASSERT_EQ(plan.Steps.size(), (size_t)result.Steps.size());
	const auto statusName = [](SStepResult::TStatus status) {
		if (status == SStepResult::Written)
			return "written";
		if (status == SStepResult::Nothing)
			return "nothing";
		return status == SStepResult::Failed ? "failed" : "other";
	};
	for (size_t i = 0; i < plan.Steps.size(); ++i)
	{
		const SStepResult &r = result.Steps[i];
		std::cout << plan.Steps[i].Id.toStdString() << ": " << statusName(r.Status) << ", " << r.Files.size() << " files, " << r.Errors.size() << " error lines"
		          << std::endl;
		EXPECT_NE(SStepResult::Failed, r.Status) << plan.Steps[i].Id.toStdString() << ": " << r.Error.toStdString();
	}
	EXPECT_EQ(0, result.failedCount());
	std::vector<TSeverity> severities;
	const QStringList text = exportResultText(content.File, plan, result, exported, QStringList(), &severities).split('\n');
	ASSERT_EQ((size_t)text.size(), severities.size());
	const int problem = text.indexOf(reason);
	ASSERT_NE(-1, problem) << text.join("\n").toStdString();
	EXPECT_EQ(SeverityWarning, severities[problem]);
	std::cout << text.join("\n").toStdString() << std::endl;
}

TEST_F(CUTMtledDocExportCorpus, aCharacterWithItsSkin)
{
	compare("stuff/caravan/agents/actors/ship/ship_tank_karavan.max", false, "doc_export_character");
	compare("stuff/caravan/agents/actors/ship/ship_tank_karavan.max", true, "doc_export_character_lm");
}

TEST_F(CUTMtledDocExportCorpus, aSceneWithAnInstanceGroupAndCollision)
{
	compare("stuff/matis/decors/constructions/salle_npc/ma_salle_npc.max", false, "doc_export_ig");
	EXPECT_TRUE(has("ig/MA_salle_NPC.ig"));
	EXPECT_TRUE(has("cmb/MA_salle_NPC.cmb"));
	compare("stuff/matis/decors/constructions/salle_npc/ma_salle_npc.max", true, "doc_export_ig_lm");
}

TEST_F(CUTMtledDocExportCorpus, aFileWithCollision)
{
	compare("stuff/fyros/decors/constructions/fy_acc_ascenseur.max", false, "doc_export_cmb");
	EXPECT_TRUE(has("cmb/unknown_ig.cmb"));
	compare("stuff/fyros/decors/constructions/fy_acc_ascenseur.max", true, "doc_export_cmb_lm");
}

TEST_F(CUTMtledDocExportCorpus, aFileWithPacsPrimitives)
{
	compare("stuff/tryker/decors/vegetations/tr_asc_1porte.max", false, "doc_export_pacs");
	EXPECT_TRUE(has("pacs_prim/tr_asc_1porte.pacs_prim"));
	compare("stuff/tryker/decors/vegetations/tr_asc_1porte.max", true, "doc_export_pacs_lm");
}

#ifdef NL_MTLED_WITH_MAX
TEST(CUTMtledDocExport, aBrickWhoseNameCannotNameItsFilesGivesNoZone)
{
	// a special brick of the corpus under the name of a device of Windows ('con.zone'): the zone exporter's library refuses
	// the brick, so the Scene panel shows no zone of it, the plan runs no zone step, and the tool writes nothing
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_zone")).isFile())
		GTEST_SKIP() << "the zone exporter is not built beside the test";
	std::string bytes;
	if (!readFileBytes(graphics + "landscape/ligo/jungle/max/zonespecial-cj_9be.max", bytes))
		GTEST_SKIP() << "zonespecial-cj_9be.max is not in the graphics checkout";
	CScratchProject project("doc_export_brick_name");
	const QString file = QString::fromStdString(project.write("landscape/ligo/jungle/max/zonespecial-con.max", bytes));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(file, OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	bool said = false;
	for (const SProblem &p : doc->messages())
		said = said || p.Text.contains("the brick 'con' cannot name its files");
	EXPECT_TRUE(said) << "the load says why the patch gives no zone";
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	EXPECT_TRUE(content.PatchNodes);
	EXPECT_FALSE(content.Patch);
	SExportPlan plan;
	ASSERT_TRUE(planSceneExport(content, false, plan, error)) << error.toStdString();
	EXPECT_FALSE(stepOf(plan, "zone"));
	ASSERT_TRUE(kindOf(plan, "zone"));
	EXPECT_NE(-1, kindOf(plan, "zone")->Reason.indexOf("No patch of the scene gives a zone")) << kindOf(plan, "zone")->Reason.toStdString();
	// the tool, given the file all the same
	const QString out = QString::fromStdString(project.scratch().mkdir("out"));
	QString output;
	EXPECT_EQ(1, runTool("pipeline_max_export_zone", QStringList() << "--ligo" << QDir::toNativeSeparators(out) << QDir::toNativeSeparators(file), QString::fromStdString(project.scratch().mkdir("cwd")), output))
	    << output.toStdString();
	EXPECT_NE(-1, output.indexOf("the brick 'con' cannot name its files")) << output.toStdString();
	EXPECT_TRUE(filesOf(out).empty());
}
#endif

TEST_F(CUTMtledDocExportCorpus, aLigoZone)
{
	compare("landscape/ligo/desert/max/zonematerial-converted-151_dz.max", false, "doc_export_ligo");
	EXPECT_TRUE(has("zone/converted-151_dz.zone"));
	EXPECT_TRUE(has("zoneligo/converted-151_dz.ligozone"));
	compare("landscape/ligo/desert/max/zonematerial-converted-151_dz.max", true, "doc_export_ligo_lm");
}

TEST_F(CUTMtledDocExportCorpus, defaultAnimationsVegetablesCharacterLodsAndCoarseMeshes)
{
	compare("stuff/generique/decors/constructions/gen_bt_drapeau_revendication.max", false, "doc_export_anim");
	EXPECT_TRUE(has("shape_anim/Sun.anim"));
	compare("landscape/microveget/primes_racines/pr_web.max", false, "doc_export_veget");
	EXPECT_TRUE(hasIn("veget/", ".veget"));
	// (tr_mo_mektoub_hom_lod.max has no character LOD the tool exports: its node has no skinning, which the tool reports)
	compare("stuff/lod_actors/lod_characters/hom_lod.max", false, "doc_export_clod");
	EXPECT_TRUE(hasIn("clod/", ".clod"));
	compare("stuff/jungle/decors/vegetations/ma_milestone.max", false, "doc_export_coarse");
	EXPECT_TRUE(has("shape_coarse/ma_milestone.shape"));
}

// Save As glTF of a .max file keeps the nodes the file's own switches keep out of the export: a face flagged not to
// export, the collision meshes, portals and cluster of a building. The glTF, loaded as the window loads a scene, has
// the shapes of the .max file with what each is to the export: the same Exported and the same Everything.
TEST_F(CUTMtledDocExportCorpus, aGltfSavedFromAMaxFileHasTheSameExportedAndEverything)
{
	const char *files[] = { "stuff/fyros/agents/actors/male/fy_hom_armor00.max", "stuff/fyros/decors/constructions/fy_cn_smokehouse.max" };
	SDocumentOptions everything;
	everything.AllGeometryNodes = true;
	m_Session.setOptions(everything);
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CDocument *doc = open(files[f]);
		if (!doc)
			GTEST_SKIP() << files[f] << " is not in the graphics checkout";
		// what each shape of the .max file is to the export, by the name of its node. A water shape, a flare and
		// a remanence are in the glTF as their parameters, without a mesh a viewer reads: the editor builds the shapes
		// of the glTF by the export's own build, which builds them of their parameters (counted here).
		std::map<std::string, TShapeRole> ofMax;
		uint withoutMesh = 0;
		for (const SDocShape &shape : doc->shapes())
		{
			if (shape.ClassName == "water" || shape.ClassName == "flare" || shape.ClassName == "remanence")
				++withoutMesh;
			ofMax[NLMISC::toLowerAscii(shape.Name.toStdString())] = shape.Role;
		}
		// and what each node is, by its name (a name two nodes have is left out: the glTF renames the second)
		std::map<std::string, TSceneNodeKind> kindOfMax;
		std::set<std::string> twice;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const std::string name = doc->sceneNode(id)->Name.toStdString();
			if (!kindOfMax.insert(std::make_pair(name, doc->sceneNode(id)->Kind)).second)
				twice.insert(name);
		}
		for (const std::string &name : twice)
			kindOfMax.erase(name);
		SExportContent content;
		QString error;
		ASSERT_TRUE(exportContentOf(*doc, content, error));
		CScratchProject project(NLMISC::toString("doc_export_everything_%u", (uint)f).c_str());
		const QString folder = QString::fromStdString(project.graphics()) + "/saved";
		QDir().mkpath(folder);
		CToolJob convert(folder, gltfConverterSteps(content));
		convert.setSource(content.File, true);
		convert.setKeepStaging(true);
		ASSERT_TRUE(runJob(convert, 600000));
		ASSERT_EQ(SStepResult::Written, convert.result().Steps[0].Status) << convert.result().Steps[0].Error.toStdString();
		const QString staged = convert.stagePath(0, "gltf");
		const QString stem = QFileInfo(QString::fromUtf8(files[f])).completeBaseName().toLower();
		std::string bytes;
		ASSERT_TRUE(readFileBytes((staged + "/" + stem + ".gltf").toStdString(), bytes));
		const QString target = folder + "/" + stem + ".gltf";
		QStringList written;
		ASSERT_TRUE(writeGltfCopyFiles(bytes, staged, target, std::function<bool(const QString &, QString &)>(), written, error)) << error.toStdString();
		convert.discardStaging();
		m_Session.close(doc);

		CSession session;
		session.setOptions(everything);
		ASSERT_TRUE(project.initSession(session));
		CDocument *gltf = session.open(target, OpenBlocking);
		ASSERT_TRUE(gltf && gltf->isLoaded()) << (gltf ? gltf->lastMessage().toStdString() : std::string());
		std::map<std::string, TShapeRole> ofGltf;
		for (const SDocShape &shape : gltf->shapes())
			ofGltf[NLMISC::toLowerAscii(shape.Name.toStdString())] = shape.Role;
		uint exported = 0, others = 0;
		for (std::map<std::string, TShapeRole>::const_iterator it = ofMax.begin(); it != ofMax.end(); ++it)
		{
			std::map<std::string, TShapeRole>::const_iterator other = ofGltf.find(it->first);
			if (other == ofGltf.end())
			{
				ADD_FAILURE() << "the shape '" << it->first << "' of the .max file (role " << (int)it->second << ") is not in the glTF";
				continue;
			}
			EXPECT_EQ((int)it->second, (int)other->second) << "the shape '" << it->first << "' is another thing to the export in the glTF";
			if (it->second == ShapeExported)
				++exported;
			else
				++others;
		}
		for (std::map<std::string, TShapeRole>::const_iterator it = ofGltf.begin(); it != ofGltf.end(); ++it)
			EXPECT_TRUE(ofMax.count(it->first)) << "the glTF has the shape '" << it->first << "' (role " << (int)it->second << "), the .max file has none";
		EXPECT_GT(exported, 0u);
		EXPECT_GT(others, 0u) << "the file has no node its switches keep out of the export: it shows nothing here";
		std::cout << files[f] << ": " << exported << " exported shapes, " << others << " for Everything alone, " << withoutMesh
		          << " of them without a mesh in the glTF (water, flare, remanence)" << std::endl;
		// and the words of a node the export leaves out say why
		bool flaggedOrCollision = false;
		for (TSceneNodeId id : gltf->sceneNodeIds())
			flaggedOrCollision = flaggedOrCollision || (gltf->sceneNode(id)->Export & (ExportFlaggedOff | ExportCollision | ExportAccelerator)) != 0;
		EXPECT_TRUE(flaggedOrCollision);
		// a node of the glTF is what it is in the .max file: a light, a helper, a bone, a NeL object, with or
		// without a mesh
		std::map<std::string, TSceneNodeKind> kindOfGltf;
		for (TSceneNodeId id : gltf->sceneNodeIds())
			kindOfGltf[gltf->sceneNode(id)->Name.toStdString()] = gltf->sceneNode(id)->Kind;
		std::set<int> kinds;
		uint same = 0;
		for (std::map<std::string, TSceneNodeKind>::const_iterator it = kindOfMax.begin(); it != kindOfMax.end(); ++it)
		{
			std::map<std::string, TSceneNodeKind>::const_iterator other = kindOfGltf.find(it->first);
			if (other == kindOfGltf.end())
			{
				ADD_FAILURE() << "the node '" << it->first << "' of the .max file is not in the glTF";
				continue;
			}
			EXPECT_EQ((int)it->second, (int)other->second) << "the node '" << it->first << "' is of another kind in the glTF";
			kinds.insert((int)it->second);
			++same;
		}
		EXPECT_GT(kinds.size(), 1u) << "every node of the file is of one kind: it shows nothing here";
		std::cout << same << " nodes of " << kinds.size() << " kinds" << std::endl;
		session.close(gltf);
	}
	m_Session.setOptions(SDocumentOptions());
}

TEST_F(CUTMtledDocExportCorpus, aRadialPivotNameSeveralNodesHaveIsAWarningInBothStorages)
{
	// The trees of this ligo brick name the pivots of their radial normals by names two helpers have each: the export takes
	// the nearest of the two. The .max file and the glTF saved from it say so as warnings on the nodes (the problems of the
	// Node page, the same in both), and the .max file with its load; the converter says it in its log. It is no error.
	const char *file = "landscape/ligo/jungle/max/zonematerial-jungle-18_village_b.max";
	CDocument *doc = open(file);
	if (!doc)
		GTEST_SKIP() << file << " is not in the graphics checkout";
	auto problemsOf = [](const CDocument &d) {
		std::set<std::string> texts;
		for (TSceneNodeId id : d.sceneNodeIds())
		{
			for (const SNodePropProblem &p : d.nodePropProblems(id))
			{
				if (!p.Text.contains("nodes of the scene have that name"))
					continue;
				EXPECT_EQ((int)SeverityWarning, (int)p.Severity) << p.Text.toStdString();
				EXPECT_FALSE(p.Text.startsWith("ASSET ERROR")) << p.Text.toStdString();
				texts.insert(p.Text.toStdString());
			}
		}
		return texts;
	};
	const std::set<std::string> ofMax = problemsOf(*doc);
	EXPECT_EQ(6u, ofMax.size());
	ASSERT_FALSE(ofMax.empty());
	EXPECT_NE(std::string::npos, ofMax.begin()->find("names the node 'Bigzo_imm_TreeDummy")) << *ofMax.begin();
	EXPECT_NE(std::string::npos, ofMax.begin()->find("Radial Normals")) << *ofMax.begin();
	EXPECT_NE(std::string::npos, ofMax.begin()->find("takes the nearest of them")) << *ofMax.begin();
	// the load says each of them once, as a warning, and no mistake of the file
	uint loaded = 0;
	for (const SProblem &p : doc->messages())
	{
		EXPECT_FALSE(p.Text.contains("nodes of the scene have that name")) << p.Text.toStdString();
		if (p.Text.contains("nodes of the scene are named so"))
		{
			EXPECT_EQ((int)SeverityWarning, (int)p.Severity) << p.Text.toStdString();
			++loaded;
		}
	}
	EXPECT_EQ(6u, loaded);
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	CScratchProject project("doc_export_same_names");
	const QString folder = QString::fromStdString(project.graphics()) + "/saved";
	QDir().mkpath(folder);
	CToolJob convert(folder, gltfConverterSteps(content));
	convert.setSource(content.File, true);
	convert.setKeepStaging(true);
	ASSERT_TRUE(runJob(convert, 600000));
	ASSERT_EQ(SStepResult::Written, convert.result().Steps[0].Status) << convert.result().Steps[0].Error.toStdString();
	// the converter says the pivot it took for each group, once, as a warning of its log (it builds the meshes), and no error
	uint said = 0;
	for (const QString &e : convert.result().Steps[0].Errors)
		EXPECT_FALSE(e.contains("nodes of the scene have that name")) << e.toStdString();
	for (const QString &w : convert.result().Steps[0].Warnings)
		said += w.contains("the nearest of them is taken") ? 1 : 0;
	EXPECT_EQ(6u, said);
	const QString staged = convert.stagePath(0, "gltf");
	const QString stem = QFileInfo(QString::fromUtf8(file)).completeBaseName().toLower();
	std::string bytes;
	ASSERT_TRUE(readFileBytes((staged + "/" + stem + ".gltf").toStdString(), bytes));
	const QString target = folder + "/" + stem + ".gltf";
	QStringList written;
	ASSERT_TRUE(writeGltfCopyFiles(bytes, staged, target, std::function<bool(const QString &, QString &)>(), written, error)) << error.toStdString();
	convert.discardStaging();
	m_Session.close(doc);

	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *gltf = session.open(target, OpenBlocking);
	ASSERT_TRUE(gltf && gltf->isLoaded()) << (gltf ? gltf->lastMessage().toStdString() : std::string());
	EXPECT_EQ(ofMax, problemsOf(*gltf));
	// the two helpers of one name are shown by that name, as in the .max file: the converter writes the second
	// under another name, and the node keeps the name of the scene
	uint ofTheName = 0, withTheSuffix = 0;
	for (TSceneNodeId id : gltf->sceneNodeIds())
	{
		ofTheName += gltf->sceneNode(id)->Name == "Bigzo_imm_TreeDummy" ? 1 : 0;
		withTheSuffix += gltf->sceneNode(id)->Name.endsWith("_Second") ? 1 : 0;
	}
	EXPECT_EQ(2u, ofTheName);
	EXPECT_EQ(0u, withTheSuffix);
	session.close(gltf);
}

TEST_F(CUTMtledDocExportCorpus, aConverterGltfUnderAnotherNameExportsAsTheToolsWithItsLightmaps)
{
	// Save As glTF of a .max file: the converter's glTF, written under another name with its buffer named after it
	CDocument *doc = open("stuff/matis/decors/constructions/ma_acc_ascenseur.max");
	if (!doc)
		GTEST_SKIP() << "ma_acc_ascenseur.max is not in the graphics checkout";
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	CScratchProject project("doc_export_converter");
	const QString target = QString::fromStdString(project.graphics()) + "/stuff/Lift Copy.gltf";
	QDir().mkpath(QFileInfo(target).absolutePath());
	CToolJob convert(QFileInfo(target).absolutePath(), gltfConverterSteps(content));
	convert.setSource(content.File, true);
	convert.setKeepStaging(true);
	ASSERT_TRUE(runJob(convert, 600000));
	ASSERT_EQ(SStepResult::Written, convert.result().Steps[0].Status) << convert.result().Steps[0].Error.toStdString();
	const QString staged = convert.stagePath(0, "gltf");
	ASSERT_TRUE(QFileInfo::exists(staged + "/ma_acc_ascenseur.gltf")) << "the converter names it after the .max file in lower case";
	std::string bytes;
	ASSERT_TRUE(readFileBytes((staged + "/ma_acc_ascenseur.gltf").toStdString(), bytes));
	QStringList written;
	ASSERT_TRUE(writeGltfCopyFiles(bytes, staged, target, std::function<bool(const QString &, QString &)>(), written, error)) << error.toStdString();
	convert.discardStaging();
	ASSERT_EQ(2, written.size());
	EXPECT_TRUE(QFileInfo::exists(QFileInfo(target).absolutePath() + "/Lift Copy.bin"));
	const std::string copy = fileText(target.toStdString());
	EXPECT_NE(std::string::npos, copy.find("\"uri\":\"Lift Copy.bin\"")) << "the bare file name, as the converter writes it";
	// every other byte as the converter wrote it
	std::string renamed = copy;
	const size_t at = renamed.find("Lift Copy.bin");
	ASSERT_NE(std::string::npos, at);
	renamed.replace(at, std::string("Lift Copy.bin").size(), "ma_acc_ascenseur.bin");
	EXPECT_TRUE(renamed == bytes) << "only the uri of the buffer differs";
	EXPECT_TRUE(QDir(QFileInfo(target).absolutePath()).entryList(QStringList() << (CToolJob::stagingPrefix() + "*"), QDir::Dirs | QDir::Hidden).isEmpty());

	// the glTF in its project: the exact route of mesh_export, its lightmap scene for the lightmapper
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *gltf = session.open(target, OpenBlocking);
	ASSERT_TRUE(gltf && gltf->isLoaded()) << (gltf ? gltf->lastMessage().toStdString() : std::string());
	SExportContent gc;
	ASSERT_TRUE(exportContentOf(*gltf, gc, error)) << error.toStdString();
	EXPECT_TRUE(gc.ConverterGltf);
	EXPECT_TRUE(gc.LightmapScene);
	EXPECT_EQ("ma_acc_ascenseur", gc.LightmapSceneName.toStdString());
	for (bool lightmaps : { false, true })
	{
		SExportPlan plan;
		ASSERT_TRUE(planSceneExport(gc, lightmaps, plan, error)) << error.toStdString();
		const QString out = QString::fromStdString(project.scratch().mkdir(lightmaps ? "export_lm" : "export"));
		CToolJob job(out, plan.Steps);
		job.setSource(gc.File, plan.Snapshot);
		ASSERT_TRUE(runJob(job, 600000));
		EXPECT_EQ(0, job.result().failedCount()) << exportResultText(gc.File, plan, job.result(), out, QStringList()).toStdString();
		QString log;
		const std::map<QString, QByteArray> expected = pipelineOutputs(gc, lightmaps, QString::fromStdString(project.scratch().mkdir(lightmaps ? "direct_lm" : "direct")), out, log);
		const std::map<QString, QByteArray> files = filesOf(out);
		EXPECT_TRUE(files == expected) << log.toStdString();
		EXPECT_TRUE(files.count("shape/ma_acc_ascenseur.shape"));
		bool lightmap = false;
		for (const auto &f : files)
			lightmap = lightmap || f.first.startsWith("lightmap/");
		EXPECT_EQ(lightmaps, lightmap);
		for (const auto &f : files)
			EXPECT_FALSE(f.first.endsWith(".lmscene")) << "the lightmap scene is no output";
	}
}

// Save As glTF of a ligo brick. The instance group and collision tools have a flow of their own for a brick (their
// --ligo): the instance groups under their names in lower case, with the objects of other files first, and for a
// transition one per place of the brick. The glTF carries the groups of that flow: its export writes the instance
// groups and the collision meshes the tools write of the .max file, by name and by bytes.
TEST_F(CUTMtledDocExportCorpus, aGltfSavedFromALigoBrickExportsTheInstanceGroupsOfTheBrick)
{
	const char *const brick = "landscape/ligo/desert/max/zonematerial-converted-164_eg.max";
	CDocument *doc = open(brick);
	if (!doc)
		GTEST_SKIP() << brick << " is not in the graphics checkout";
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	CScratchProject project("doc_export_brick_gltf");
	// what the tools write of the .max file
	QString log;
	const std::map<QString, QByteArray> ofMax = pipelineOutputs(content, false, QString::fromStdString(project.scratch().mkdir("direct_max")),
	    QString::fromStdString(project.scratch().mkdir("direct_max_export")), log);
	ASSERT_TRUE(ofMax.count("ig/converted-164_eg.ig")) << log.toStdString();

	// its glTF, in a project, under the name of the brick
	const QString target = QString::fromStdString(project.graphics()) + "/landscape/ligo/desert/max/zonematerial-converted-164_eg.gltf";
	QDir().mkpath(QFileInfo(target).absolutePath());
	CToolJob convert(QFileInfo(target).absolutePath(), gltfConverterSteps(content));
	convert.setSource(content.File, true);
	convert.setKeepStaging(true);
	// (staged outside the brick's folder, as Save As glTF stages it in the per-user cache: the zone flow of the converter
	// writes its bricks in its temporary folder, and under the brick's folder of the scratch project the path of a
	// .ligozone there is longer than the file streams open on Windows, which fails the conversion)
	convert.setStagingParent(QString::fromStdString(project.scratch().mkdir("staging")));
	ASSERT_TRUE(runJob(convert, 600000));
	ASSERT_EQ(SStepResult::Written, convert.result().Steps[0].Status) << convert.result().Steps[0].Error.toStdString();
	const QString staged = convert.stagePath(0, "gltf");
	std::string bytes;
	ASSERT_TRUE(readFileBytes((staged + "/zonematerial-converted-164_eg.gltf").toStdString(), bytes));
	QStringList written;
	ASSERT_TRUE(writeGltfCopyFiles(bytes, staged, target, std::function<bool(const QString &, QString &)>(), written, error)) << error.toStdString();
	convert.discardStaging();

	// the export of the glTF
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *gltf = session.open(target, OpenBlocking);
	ASSERT_TRUE(gltf && gltf->isLoaded()) << (gltf ? gltf->lastMessage().toStdString() : std::string());
	SExportContent gc;
	ASSERT_TRUE(exportContentOf(*gltf, gc, error)) << error.toStdString();
	EXPECT_TRUE(gc.ConverterGltf);
	SExportPlan plan;
	ASSERT_TRUE(planSceneExport(gc, false, plan, error)) << error.toStdString();
	const QString out = QString::fromStdString(project.scratch().mkdir("export"));
	CToolJob job(out, plan.Steps);
	job.setSource(gc.File, plan.Snapshot);
	ASSERT_TRUE(runJob(job, 600000));
	EXPECT_EQ(0, job.result().failedCount()) << exportResultText(gc.File, plan, job.result(), out, QStringList()).toStdString();
	const std::map<QString, QByteArray> ofGltf = filesOf(out);
	for (const char *kind : { "ig/", "cmb/" })
	{
		QStringList missing, extra, differ;
		for (const auto &f : ofMax)
		{
			if (!f.first.startsWith(kind))
				continue;
			const auto g = ofGltf.find(f.first);
			if (g == ofGltf.end())
				missing << f.first;
			else if (g->second != f.second)
				differ << QString("%1 (%2 bytes of the .max file, %3 of the glTF)").arg(f.first).arg(f.second.size()).arg(g->second.size());
		}
		for (const auto &f : ofGltf)
		{
			if (f.first.startsWith(kind) && !ofMax.count(f.first))
				extra << f.first;
		}
		EXPECT_TRUE(missing.isEmpty()) << "the export of the glTF does not write: " << missing.join(", ").toStdString();
		EXPECT_TRUE(extra.isEmpty()) << "the export of the glTF writes beyond the tools: " << extra.join(", ").toStdString();
		EXPECT_TRUE(differ.isEmpty()) << "not the bytes the tools write of the .max file: " << differ.join(", ").toStdString();
	}
	session.close(gltf);
}

TEST_F(CUTMtledDocExportCorpus, theToolsTakePathsWithLettersTheirCodePageLacks)
{
	// R2 delta, M2: an export into a folder, and a Save As glTF staged in a per-user folder, whose names hold letters the code
	// page of the tools lacks (they run with the code page of en-US whatever the system's): the tools read and write their
	// paths whole, and write what they write into plain folders
	m_ForeignFolders = true;
	compare("stuff/matis/decors/constructions/ma_acc_ascenseur.max", true, "doc_export_code_page");
	EXPECT_TRUE(has("shape/ma_acc_ascenseur.shape"));
	CDocument *doc = open("stuff/matis/decors/constructions/ma_acc_ascenseur.max");
	if (!doc)
		return;
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	CScratchProject scratch("doc_export_code_page_save_as");
	const QString target = QString::fromStdString(scratch.scratch().mkdir(std::string("graphics_") + s_ForeignName));
	const QString cache = QString::fromStdString(scratch.scratch().mkdir(std::string("user_") + s_ForeignName + "/cache/save_as"));
	const std::vector<SToolStep> steps = gltfConverterSteps(content);
	const QString tools = QString::fromStdString(scratch.scratch().mkdir("tools_cp1252"));
	ASSERT_TRUE(copyToolsWithCodePage(steps, tools, error)) << error.toStdString();
	CToolJob convert(target, steps);
	convert.setSource(content.File, true);
	convert.setKeepStaging(true);
	convert.setStagingParent(cache);
	{
		SToolFolderScope codePage(tools);
		ASSERT_TRUE(runJob(convert, 600000));
	}
	const SStepResult &step = convert.result().Steps[0];
	ASSERT_EQ(SStepResult::Written, step.Status) << step.Error.toStdString() << "\n"
	                                             << step.Output.toStdString();
	const QString staged = convert.stagePath(0, "gltf");
	EXPECT_TRUE(staged.startsWith(QDir::cleanPath(cache) + "/")) << staged.toStdString();
	ASSERT_TRUE(QFileInfo::exists(staged + "/ma_acc_ascenseur.gltf")) << step.Output.toStdString();
	std::string bytes;
	ASSERT_TRUE(readFileBytes((staged + "/ma_acc_ascenseur.gltf").toStdString(), bytes));
	QStringList written;
	ASSERT_TRUE(writeGltfCopyFiles(bytes, staged, target + "/Lift Copy.gltf", std::function<bool(const QString &, QString &)>(), written, error))
	    << error.toStdString();
	convert.discardStaging();
	EXPECT_EQ(2, written.size());
	m_Session.close(doc);
}

TEST_F(CUTMtledDocExportCorpus, aCancelInTheMiddleWritesNothing)
{
	// the lightmaps of the forge take long: the cancel comes while they are calculated
	CDocument *doc = open("stuff/fyros/decors/constructions/fy_cn_forge_clusterized.max");
	if (!doc)
		GTEST_SKIP() << "fy_cn_forge_clusterized.max is not in the graphics checkout";
	SExportContent content;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	ASSERT_TRUE(planSceneExport(content, true, plan, error));
	CScratchProject scratch("doc_export_cancel");
	const QString out = QString::fromStdString(scratch.scratch().mkdir("export"));
	CToolJob job(out, plan.Steps);
	job.setSource(content.File, plan.Snapshot);
	int reached = -1;
	QObject::connect(&job, &CToolJob::progress, [&reached](int step, const QString &) { reached = step; });
	ASSERT_TRUE(job.start(error)) << error.toStdString();
	ASSERT_TRUE(waitFor([&reached]() { return reached >= 1; }, 300000)) << "the lightmapper did not start";
	// while the lightmapper runs, after the shapes were written into the staging folder
	const int running = job.currentStep();
	ASSERT_EQ(1, running);
	EXPECT_EQ(SStepResult::Written, job.result().Steps[0].Status);
	job.cancel();
	ASSERT_TRUE(waitFor([&job]() { return !job.running(); }, 30000));
	EXPECT_TRUE(job.result().Cancelled);
	EXPECT_EQ(SStepResult::Cancelled, job.result().Steps[1].Status);
	for (size_t i = 2; i < job.result().Steps.size(); ++i)
		EXPECT_EQ(SStepResult::NotRun, job.result().Steps[i].Status) << "nothing runs after a cancel";
	EXPECT_TRUE(job.result().Files.isEmpty());
	// nothing in the folder: no outputs, no staging folder
	EXPECT_TRUE(QDir(out).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty())
	    << QDir(out).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).join(", ").toStdString();
	const QString text = exportResultText(content.File, plan, job.result(), out, QStringList());
	EXPECT_NE(-1, text.indexOf("was cancelled: nothing was written"));
}

TEST_F(CUTMtledDocExportCorpus, aConversionStagedElsewhereLeavesNothingWhenItsJobGoesWhileItRuns)
{
	// as a Save As glTF of a .max file: the copy of the scene and the converter's work in a folder of their own
	CDocument *doc = open("stuff/fyros/decors/constructions/fy_cn_forge_clusterized.max");
	if (!doc)
		GTEST_SKIP() << "fy_cn_forge_clusterized.max is not in the graphics checkout";
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	CScratchProject scratch("doc_export_staged_elsewhere");
	const QString target = QString::fromStdString(scratch.scratch().mkdir("graphics_folder"));
	const QString cache = QString::fromStdString(scratch.scratch().mkdir("user/cache/save_as"));
	std::unique_ptr<CToolJob> job(new CToolJob(target, gltfConverterSteps(content)));
	job->setSource(content.File, true);
	job->setKeepStaging(true);
	job->setStagingParent(cache);
	ASSERT_TRUE(job->start(error)) << error.toStdString();
	EXPECT_TRUE(job->staging().startsWith(QDir::cleanPath(cache) + "/")) << job->staging().toStdString();
	EXPECT_TRUE(QFileInfo::exists(job->staging() + "/source/" + QFileInfo(content.File).fileName()));
	EXPECT_TRUE(QDir(target).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty()) << "nothing beside the target";
	ASSERT_TRUE(waitFor([&job]() { return job->currentStep() == 0; }, 60000)) << "the converter did not start";
	// the editor goes while the converter runs: the tool is stopped and the staging folder removed
	job.reset();
	EXPECT_TRUE(QDir(cache).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty())
	    << QDir(cache).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).join(", ").toStdString();
	EXPECT_TRUE(QDir(target).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
}

TEST_F(CUTMtledDocExportCorpus, aReadOnlyFileInTheFolderIsNotReplacedAndSaid)
{
	CDocument *doc = open("stuff/tryker/decors/vegetations/tr_asc_1porte.max");
	if (!doc)
		GTEST_SKIP() << "tr_asc_1porte.max is not in the graphics checkout";
	SExportContent content;
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error));
	ASSERT_TRUE(planSceneExport(content, false, plan, error));
	CScratchProject scratch("doc_export_read_only");
	const QString out = QString::fromStdString(scratch.scratch().mkdir("export"));
	QDir().mkpath(out + "/pacs_prim");
	const QString locked = out + "/pacs_prim/tr_asc_1porte.pacs_prim";
	{
		QFile f(locked);
		ASSERT_TRUE(f.open(QIODevice::WriteOnly));
		f.write("an older export");
	}
	ASSERT_TRUE(QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::ReadUser));
	CToolJob job(out, plan.Steps);
	job.setSource(content.File, plan.Snapshot);
	ASSERT_TRUE(runJob(job, 600000));
	QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	ASSERT_EQ(1, job.result().NotMoved.size()) << job.result().NotMoved.join("; ").toStdString();
	EXPECT_NE(-1, job.result().NotMoved[0].indexOf("read-only"));
	EXPECT_EQ("an older export", fileText(locked.toStdString()));
	EXPECT_FALSE(job.result().Files.contains("pacs_prim/tr_asc_1porte.pacs_prim"));
	EXPECT_NE(-1, exportResultText(content.File, plan, job.result(), out, QStringList()).indexOf("Not written:"));
}

// ---------------------------------------------------------------------------------------------
// Save As glTF: the copy of a glTF with its NeL data inside

#ifdef NL_MTLED_WITH_ASSIMP
TEST(CUTMtledDocExport, aGltfCopiesWithItsNelDataInsideAndItsBufferNamedAfterIt)
{
	CScratchProject project("doc_export_gltf_copy");
	// a glTF whose buffer is a file beside it
	std::string text = gltfText("{\"name\":\"Box\",\"mesh\":0}", "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0");
	const std::string marker = "data:application/octet-stream;base64,";
	const size_t at = text.find(marker);
	ASSERT_NE(std::string::npos, at);
	const size_t end = text.find('"', at);
	const QByteArray bin = QByteArray::fromBase64(QByteArray::fromStdString(text.substr(at + marker.size(), end - at - marker.size())));
	text.replace(at, end - at, "box.bin");
	const std::string model = project.write("stuff/box.gltf", text);
	project.write("stuff/box.bin", std::string(bin.constData(), bin.size()));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	// an edit that is not saved goes into the copy; the model and its sidecar stay as they are
	ASSERT_FALSE(doc->topLevel().empty());
	ASSERT_TRUE(doc->backend());
	const TNodeId wood = doc->topLevel()[0];
	QString error;
	ASSERT_TRUE(doc->setParam(wood, NLMTL::CParamKey(NLMTL::P_bUnlighted), NLMTL::CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	const std::string modelBefore = fileText(model);
	const QString target = QString::fromStdString(project.graphics()) + "/other/copy.gltf";
	QDir().mkpath(QFileInfo(target).absolutePath());
	QStringList written;
	SSaveNotes notes;
	ASSERT_TRUE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error)) << error.toStdString();
	ASSERT_EQ(2, written.size());
	EXPECT_EQ(target.toStdString(), written[0].toStdString());
	EXPECT_EQ((QFileInfo(target).absolutePath() + "/copy.bin").toStdString(), written[1].toStdString());
	EXPECT_EQ(modelBefore, fileText(model)) << "the model is as it was";
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(sidecarPathOf(model)))) << "no sidecar was written for the model";
	EXPECT_TRUE(doc->isDirty()) << "the document keeps its edits";
	// the copy: the buffer named after it, the NeL data of the edited material in its own extras
	const std::string copy = fileText(target.toStdString());
	EXPECT_NE(std::string::npos, copy.find("\"uri\":\"copy.bin\""));
	EXPECT_EQ(std::string(bin.constData(), bin.size()), fileText((QFileInfo(target).absolutePath() + "/copy.bin").toStdString()));
	EXPECT_NE(std::string::npos, copy.find("nel_material_script")) << "the record of the edited material";
	// it opens with the data in the file, the edit there
	CSession other;
	ASSERT_TRUE(project.initSession(other));
	CDocument *opened = other.open(target, OpenBlocking);
	ASSERT_TRUE(opened && opened->isLoaded()) << (opened ? opened->lastMessage().toStdString() : std::string());
	EXPECT_TRUE(opened->metadataStorage().InFile);
	ASSERT_FALSE(opened->topLevel().empty());
	ASSERT_TRUE(opened->node(opened->topLevel()[0]));
	EXPECT_TRUE(opened->node(opened->topLevel()[0])->params().bUnlighted);
	// the questions of a target: a sidecar beside it, a read-only one
	const QString second = QString::fromStdString(project.graphics()) + "/other/second.gltf";
	project.write("other/second.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[]}");
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, second, written, notes, error));
	EXPECT_NE(-1, error.indexOf("would override")) << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(second));
	ASSERT_TRUE(QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::ReadUser));
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error));
	EXPECT_NE(-1, error.indexOf("read-only")) << error.toStdString();
	QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	// an earlier copy is replaced with its own buffer
	ASSERT_TRUE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error)) << error.toStdString();
	// a sidecar's name is never a model's: the model's sidecar stays
	const QString sidecarName = QString::fromStdString(project.graphics()) + "/stuff/box.nel.gltf";
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, sidecarName, written, notes, error));
	EXPECT_NE(-1, error.indexOf("name of a sidecar")) << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(sidecarName));
	// a buffer name taken by a file that is no buffer of the target: refused, the file as it was
	project.write("other/third.bin", "someone else's buffer");
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, QString::fromStdString(project.graphics()) + "/other/third.gltf", written, notes, error));
	EXPECT_NE(-1, error.indexOf("is no buffer of the file it replaces")) << error.toStdString();
	EXPECT_EQ("someone else's buffer", fileText(project.graphics() + "/other/third.bin"));
	// a copy whose buffer would replace the source's own buffer: refused, the source as it was
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, QString::fromStdString(model), written, notes, error));
	EXPECT_NE(-1, error.indexOf("would replace a buffer it is copied from")) << error.toStdString();
	EXPECT_EQ(modelBefore, fileText(model));
	EXPECT_EQ(std::string(bin.constData(), bin.size()), fileText(project.graphics() + "/stuff/box.bin"));
}

TEST(CUTMtledDocExport, aSidecarWithNodePropertiesIsNotCopiedIntoTheGltf)
{
	CScratchProject project("doc_export_gltf_nodes");
	const std::string model = project.write("stuff/box.gltf", gltfText("{\"name\":\"Box\",\"mesh\":0}", "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0"));
	project.write("stuff/box.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Wood\"}],\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":false}}]}");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	QStringList written;
	SSaveNotes notes;
	QString error;
	const QString target = QString::fromStdString(project.graphics()) + "/stuff/copy.gltf";
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error));
	EXPECT_NE(-1, error.indexOf("holds more than the NeL data of materials (nodes)")) << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(target));
}

TEST(CUTMtledDocExport, aSidecarEntryWithDataOfAnotherToolIsNotCopiedIntoTheGltf)
{
	CScratchProject project("doc_export_gltf_foreign");
	const std::string model = project.write("stuff/box.gltf", gltfText("{\"name\":\"Box\",\"mesh\":0}", "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0"));
	project.write("stuff/box.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Wood\",\"extras\":{\"other_tool\":{\"x\":1}},\"pbrMetallicRoughness\":{}}]}");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	QStringList written;
	SSaveNotes notes;
	QString error;
	const QString target = QString::fromStdString(project.graphics()) + "/stuff/copy.gltf";
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error));
	EXPECT_NE(-1, error.indexOf("The entry of the material 'Wood' in the sidecar 'box.nel.gltf' holds data of another tool (extras.other_tool, pbrMetallicRoughness)"))
	    << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(target));
}

TEST(CUTMtledDocExport, aBufferThatAnotherModelOfTheFolderNamesIsNotReplaced)
{
	// rock.gltf and a hand copy of it name the same buffer: Save As over rock.gltf would change the copy too
	CScratchProject project("doc_export_gltf_shared_buffer");
	std::string text = gltfText("{\"name\":\"Box\",\"mesh\":0}", "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0");
	const std::string marker = "data:application/octet-stream;base64,";
	const size_t at = text.find(marker);
	ASSERT_NE(std::string::npos, at);
	const size_t end = text.find('"', at);
	const QByteArray bin = QByteArray::fromBase64(QByteArray::fromStdString(text.substr(at + marker.size(), end - at - marker.size())));
	text.replace(at, end - at, "rock.bin");
	project.write("stuff/rock.gltf", text);
	project.write("stuff/rock_v2.gltf", text);
	project.write("stuff/rock.bin", std::string(bin.constData(), bin.size()));
	const std::string model = project.write("other/box.gltf", gltfText("{\"name\":\"Box\",\"mesh\":0}", "{\"name\":\"Wood\"}", std::vector<int>(1, 0), "0"));
	std::string boxText = fileText(model);
	const size_t boxAt = boxText.find(marker);
	ASSERT_NE(std::string::npos, boxAt);
	boxText.replace(boxAt, boxText.find('"', boxAt) - boxAt, "box.bin");
	project.write("other/box.gltf", boxText);
	project.write("other/box.bin", std::string(bin.constData(), bin.size()));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	QStringList written;
	SSaveNotes notes;
	QString error;
	const QString target = QString::fromStdString(project.graphics()) + "/stuff/rock.gltf";
	EXPECT_FALSE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error));
	EXPECT_NE(-1, error.indexOf("'rock.bin' is also a file of the model 'rock_v2.gltf'")) << error.toStdString();
	EXPECT_EQ(text, fileText(target.toStdString())) << "rock.gltf as it was";
	// without the other model, the glTF it replaces takes its buffer with it
	ASSERT_TRUE(QFile::remove(QString::fromStdString(project.graphics()) + "/stuff/rock_v2.gltf"));
	EXPECT_TRUE(doc->backend()->writeGltfCopy(*doc, target, written, notes, error)) << error.toStdString();
}
#endif

TEST(CUTMtledDocExport, aFolderWhoseNameLooksLikeAPlaceholderGetsTheFilesItself)
{
	if (!QFileInfo(exportToolPath("mesh_export")).isFile())
		GTEST_SKIP() << "mesh_export is not built beside the test";
	CScratchProject project("doc_export_odd_folder");
	const std::string model = project.write("stuff/crate.obj", objText(false));
	project.write("stuff/crate.mtl", mtlText(false));
	SExportContent c;
	c.File = QString::fromStdString(model);
	c.Kind = DocumentAssimp;
	c.Graphics = QString::fromStdString(project.graphics());
	SExportPlan plan;
	QString error;
	ASSERT_TRUE(planSceneExport(c, false, plan, error)) << error.toStdString();
	// (a colon, as in "{stage:x}", is no part of a folder name on Windows)
	const QString out = QString::fromStdString(project.scratch().dir()) + "out %1 %2 {source}";
	QDir().mkpath(out);
	CToolJob job(out, plan.Steps);
	job.setSource(c.File, plan.Snapshot);
	ASSERT_TRUE(runJob(job, 120000));
	EXPECT_EQ(0, job.result().failedCount()) << job.result().Steps[0].Error.toStdString() << job.result().Steps[0].Command.toStdString();
	EXPECT_FALSE(job.result().Files.isEmpty());
	for (const QString &f : job.result().Files)
		EXPECT_TRUE(QFileInfo::exists(out + "/" + f)) << f.toStdString();
	// nothing beside the folder: every entry of the scratch folder is the project or the folder
	const QStringList entries = QDir(QString::fromStdString(project.scratch().dir())).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
	for (const QString &e : entries)
		EXPECT_TRUE(e == "root" || e == QFileInfo(out).fileName()) << e.toStdString();
	EXPECT_TRUE(QDir(out).entryList(QStringList() << (CToolJob::stagingPrefix() + "*"), QDir::Dirs | QDir::Hidden).isEmpty());
}

/// The result of an export gives each line its severity, for the window: what failed, what the tools reported as errors and what
/// was not written an error, what the tools said besides a warning, the rest a note; a message of several lines keeps them in step
TEST(CUTMtledDocExport, theResultTextGivesEachLineItsSeverity)
{
	SExportPlan plan;
	SToolStep shapes;
	shapes.Title = "Shapes";
	plan.Steps.push_back(shapes);
	SToolStep groups;
	groups.Title = "Instance groups";
	plan.Steps.push_back(groups);
	SToolJobResult result;
	result.Finished = true;
	SStepResult written;
	written.Status = SStepResult::Written;
	written.Files << "shape/crate.shape";
	written.Errors << "node 'Box02': no mesh to export";
	written.Warnings << "texture 'bark.dds' not found\nin the texture folders";
	SStepResult failed;
	failed.Status = SStepResult::Failed;
	failed.Error = "the tool ended with the code 1";
	result.Steps.push_back(written);
	result.Steps.push_back(failed);
	result.NotMoved << "shape/barrel.shape: in use by another program";
	std::vector<TSeverity> severities;
	const QString text = exportResultText("C:/project/graphics/crate.max", plan, result, "C:/out", QStringList(), &severities);
	const QStringList lines = text.split(QChar('\n'));
	ASSERT_EQ((size_t)lines.size(), severities.size()) << text.toStdString();
	const auto severityOf = [&lines, &severities](const QString &start) {
		for (int i = 0; i < lines.size(); ++i)
			if (lines[i].trimmed().startsWith(start))
				return (int)severities[i];
		return -1;
	};
	EXPECT_EQ(severityOf("crate.max exported"), (int)SeverityError) << "a step failed";
	EXPECT_EQ(severityOf("Shapes:"), (int)SeverityError) << "its tool reported errors";
	EXPECT_EQ(severityOf("shape/crate.shape"), (int)SeverityInfo);
	EXPECT_EQ(severityOf("node 'Box02': no mesh to export"), (int)SeverityError);
	EXPECT_EQ(severityOf("Instance groups:"), (int)SeverityError);
	EXPECT_EQ(severityOf("What the tools said"), (int)SeverityWarning);
	EXPECT_EQ(severityOf("texture 'bark.dds' not found"), (int)SeverityWarning);
	EXPECT_EQ(severityOf("in the texture folders"), (int)SeverityWarning) << "the second line of a message keeps its severity";
	EXPECT_EQ(severityOf("Not written:"), (int)SeverityError);
	EXPECT_EQ(severityOf("shape/barrel.shape: in use"), (int)SeverityError);
	// the same words without the severities
	EXPECT_EQ(exportResultText("C:/project/graphics/crate.max", plan, result, "C:/out", QStringList()).toStdString(), text.toStdString());
}
