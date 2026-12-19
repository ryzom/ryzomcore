/**
 * \file scene_export.cpp
 * \brief What the build pipeline's export tools make of the file of a scene.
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

#include "scene_export.h"
#include "doc/path_text.h"

#include <nel/misc/common.h>
#include <nel/misc/path.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include "document.h"
#include "scene_node.h"
#include "session.h"
#include "sidecar.h"
#include "workspace.h"

#include "../../nel_gltf/gltf_json_patch.h"
#include "../../nel_gltf/json_value.h"
#include "../../pipeline_max_export_common/tool_contracts.h"

#ifdef NL_MTLED_WITH_ASSIMP
#include "model_file_access.h"

#include "../../mesh_utils/gltf_nel_scene.h"
#endif

#ifdef NL_MTLED_WITH_MAX
#include "landscape.h"

#include "../../pipeline_max_export_zone/zone_export.h"
#endif

namespace NLMTLDOC {

namespace {

QString native(const QString &path)
{
	return pathInText(path);
}

/// The key of a path as the system compares them.
QString pathKey(const QString &path)
{
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	return clean.toLower();
#else
	return clean;
#endif
}

/// A ligo brick by the protocol of the ligo process, as the zone exporter's library reads the file name
/// (MAXZONE::ligoProtocol: zonematerial-<a>-<b>, zonetransition-<a>-<b>-<c>, zonespecial-<a>), the reading the
/// document's zones and the Scene panel follow.
bool isLigoFile(const QString &file)
{
#ifdef NL_MTLED_WITH_MAX
	return MAXZONE::ligoProtocol(QFileInfo(file).completeBaseName().toUtf8().constData()) != MAXZONE::LigoNone;
#else
	(void)file;
	return false;
#endif
}

SStepOutput output(const QString &staged, const QString &kind, const QStringList &extensions = QStringList())
{
	SStepOutput o;
	o.Staged = staged;
	o.Destination = kind.isEmpty() ? QString() : exportFolderOf(kind);
	o.Keep = !kind.isEmpty();
	o.Extensions = extensions;
	return o;
}

SExportKind kind(const QString &id, const QString &title, bool runs, const QString &reason)
{
	SExportKind k;
	k.Id = id;
	k.Title = title;
	k.Folder = exportFolderOf(id);
	k.Runs = runs;
	k.Reason = reason;
	return k;
}

/// The text in lower case as the tools put a name in lower case (ASCII letters only).
QString asciiLower(const QString &text)
{
	QString r = text;
	for (QChar &c : r)
	{
		if (c.unicode() >= 'A' && c.unicode() <= 'Z')
			c = QChar(c.unicode() + ('a' - 'A'));
	}
	return r;
}

/// A name the tools name a file after: refused when it cannot name it, into names with what it is and why.
void checkName(const QString &what, const QString &name, const QString &file, QStringList &names)
{
	QString why;
	if (!usableExportName(file, why))
	{
		const QString entry = QString("%1 '%2' (%3)").arg(what, name, why);
		if (!names.contains(entry))
			names << entry;
	}
}

/// The names of the NeL data of a converted glTF that become file names in the export (as mesh_export takes them).
void checkConvertedNames(const NLGLTF::CJsonValue &root, QStringList &names)
{
	const NLGLTF::CJsonValue *nodes = root.get("nodes");
	for (size_t i = 0; nodes && nodes->isArray() && i < nodes->size(); ++i)
	{
		const NLGLTF::CJsonValue *node = nodes->at(i);
		const NLGLTF::CJsonValue *extras = node ? node->get("extras") : nullptr;
		if (!extras || !extras->isObject() || !extras->getBool("nel_shape", false))
			continue;
		const QString name = QString::fromUtf8(node->getString("name", std::string()).c_str());
		const NLGLTF::CJsonValue *shapeName = extras->get("nel_shape_name");
		const QString shape = shapeName ? QString::fromUtf8(extras->getString("nel_shape_name", std::string()).c_str()) : asciiLower(name);
		checkName(shape == asciiLower(name) ? QString("the object") : QString("the shape name of the object '%1':").arg(name), shape, shape + TOOLCONTRACTS::ShapeExtension, names);
	}
	const NLGLTF::CJsonValue *asset = root.get("asset");
	const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
	if (!extras || !extras->isObject())
		return;
	// clang-format off
	static const struct { const char *Key; const char *Ext; const char *What; bool List; } s_Entries[] = {
		{ "nel_igs", TOOLCONTRACTS::IgExtension, "the instance group", true },
		{ "nel_vegets", TOOLCONTRACTS::VegetExtension, "the vegetable", true },
		{ "nel_clods", TOOLCONTRACTS::ClodExtension, "the character LOD", true },
		{ "nel_cmbs", TOOLCONTRACTS::CmbExtension, "the collision mesh", true },
		{ "nel_anim", TOOLCONTRACTS::AnimExtension, "the animation", false },
		{ "nel_swt", TOOLCONTRACTS::SwtExtension, "the skeleton weight template", false },
		{ "nel_pacs_prim", TOOLCONTRACTS::PacsPrimExtension, "the PACS primitives", false },
		{ "nel_skel", TOOLCONTRACTS::SkelExtension, "the skeleton", false },
		{ "nel_lmscene", TOOLCONTRACTS::LmsceneExtension, "the lightmap setup", false },
	};
	// clang-format on
	for (const auto &e : s_Entries)
	{
		const NLGLTF::CJsonValue *value = extras->get(e.Key);
		if (!value)
			continue;
		const size_t count = e.List ? (value->isArray() ? value->size() : 0) : 1;
		for (size_t i = 0; i < count; ++i)
		{
			const NLGLTF::CJsonValue *entry = e.List ? value->at(i) : value;
			if (!entry || !entry->isObject())
				continue;
			const QString name = QString::fromUtf8(entry->getString("name", std::string()).c_str());
			checkName(e.What, name, name + e.Ext, names);
		}
	}
	// the zones carry the folder of their kind in their names
	const NLGLTF::CJsonValue *zones = extras->get("nel_zones");
	for (size_t i = 0; zones && zones->isArray() && i < zones->size(); ++i)
	{
		const NLGLTF::CJsonValue *entry = zones->at(i);
		if (!entry || !entry->isObject())
			continue;
		const QString name = QString::fromUtf8(entry->getString("name", std::string()).c_str());
		const int slash = name.indexOf('/');
		const QString folder = slash < 0 ? QString() : name.left(slash);
		const QString file = slash < 0 ? name : name.mid(slash + 1);
		const QString ext = QFileInfo(file).suffix().toLower();
		if ((folder == "zones" && ext == "zone") || (folder == "zoneligos" && ext == "ligozone"))
			checkName("the zone", name, file, names);
		else if (!names.contains(QString("the zone '%1' (it is neither zones/<name>.zone nor zoneligos/<name>.ligozone)").arg(name)))
			names << QString("the zone '%1' (it is neither zones/<name>.zone nor zoneligos/<name>.ligozone)").arg(name);
	}
}

bool parseSwitch(const QString &value, bool &out)
{
	if (value == "true" || value == "True" || value == "1")
		out = true;
	else if (value == "false" || value == "False" || value == "0")
		out = false;
	else
		return false;
	return true;
}

} // namespace

QString exportFolderOf(const QString &kind)
{
	return kind;
}

bool usableExportName(const QString &name, QString &why)
{
	std::string reason;
	if (NLMISC::CFile::isUsableFileName(name.toUtf8().constData(), &reason))
		return true;
	why = QString::fromUtf8(reason.c_str());
	return false;
}

bool exportContentOf(const CDocument &document, SExportContent &content, QString &error)
{
	content = SExportContent();
	if (!document.isLoaded())
	{
		error = "The scene is not loaded.";
		return false;
	}
	const CSession *session = document.session();
	if (!session || !session->initialised())
	{
		error = "The scene is in no project: the export tools need its graphics folder.";
		return false;
	}
	content.File = document.path();
	content.Kind = document.kind();
	content.AtFrame0 = document.shownAtFrame0();
	content.Root = session->root();
	content.Graphics = session->graphics();
	content.TextureFolders = session->textureFolders();
	if (content.Kind == DocumentAssimp)
	{
		// a glTF of the .max converter takes the exact route of mesh_export: told by the check mesh_export goes by (a
		// .gltf or a .glb, by its bytes)
#ifdef NL_MTLED_WITH_ASSIMP
		const QString suffix = QFileInfo(content.File).suffix().toLower();
		std::string bytes;
		SNelGltfCheck check;
		if ((suffix == "gltf" || suffix == "glb") && readFileBytes(content.File.toUtf8().constData(), bytes))
		{
			// (the buffer files a .gltf names looked for through the rule of the import, as at the load)
			const CModelFileAccess access(content.File, content.Graphics);
			checkNelGltfBytes(content.File.toUtf8().constData(), bytes, check, &access);
		}
		if (check.Mark == NelGltfMarked)
		{
			std::string json, err;
			NLGLTF::CJsonValue root;
			content.ConverterGltf = true;
			content.ConverterProblem = QString::fromUtf8(check.Problem.c_str());
			// (the JSON the check read, with the mark in its asset extras)
			const NLGLTF::CJsonValue *asset = NLGLTF::gltfJsonText(bytes, json, err) && root.parse(json, &err) ? root.get("asset") : nullptr;
			const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
			if (extras && extras->isObject())
			{
				const NLGLTF::CJsonValue *scene = extras->get("nel_lmscene");
				content.LightmapScene = scene && scene->isObject();
				content.ConverterLayout = (int)extras->getInt("nel_layout", 1);
				const NLGLTF::CJsonValue *shapeAnims = extras->get("nel_shape_anims");
				content.ShapeAnimations = shapeAnims && shapeAnims->isArray() && shapeAnims->size() != 0;
				if (content.LightmapScene)
					content.LightmapSceneName = QString::fromUtf8(scene->getString("name", std::string()).c_str());
				checkConvertedNames(root, content.UnusableNames);
			}
		}
#endif
		// a node that gives no shape makes mesh_export refuse the model (a converted glTF takes another route)
		if (!content.ConverterGltf)
		{
			for (TSceneNodeId id : document.sceneNodeIds())
			{
				const SSceneNode *n = document.sceneNode(id);
				if (n && !n->Problem.isEmpty() && !content.NodeProblems.contains(n->Problem))
					content.NodeProblems << n->Problem;
			}
		}
		return true;
	}
	// the names of the files the tools write after the scene's objects and instance groups (the instance groups of a ligo
	// brick in lower case)
	const bool ligo = isLigoFile(content.File);
	for (TSceneNodeId id : document.sceneNodeIds())
	{
		const SSceneNode *n = document.sceneNode(id);
		if (!n)
			continue;
		if (n->Export & ExportShape)
			checkName("the object", n->Name, asciiLower(n->Name) + TOOLCONTRACTS::ShapeExtension, content.UnusableNames);
		if ((n->Export & ExportInstanceGroup) && !n->InstanceGroup.isEmpty())
		{
			const QString ig = ligo ? asciiLower(n->InstanceGroup) : n->InstanceGroup;
			checkName("the instance group", ig, ig + TOOLCONTRACTS::IgExtension, content.UnusableNames);
		}
		// (the root of a skeleton by its name, as the skeleton and animation exports find it)
		if (nodeNameIsSkeletonRoot(n->Name.toStdString()))
		{
			const SSceneNode *parent = document.sceneNode(n->Parent);
			content.Bip01Nodes << QString("'%1' %2").arg(n->Name, parent ? QString("under '%1'").arg(parent->Name) : QString("at the top of the scene"));
		}
		content.Collision = content.Collision || (n->Export & ExportCollision) != 0;
		content.Pacs = content.Pacs || (n->Export & ExportPacs) != 0;
		content.InstanceGroup = content.InstanceGroup || (n->Export & ExportInstanceGroup) != 0;
		// a zone the export writes, as the document read the zones with the zone exporter's library (the Scene panel says
		// what it makes of each patch)
		content.Patch = content.Patch || (n->Export & ExportZone) != 0;
		content.PatchNodes = content.PatchNodes || n->Kind == SceneNodePatch;
	}
	return true;
}

void parseShapeOptions(const QByteArray &bytes, const QString &file, SShapeOptions &options)
{
	// the reader of the build workspace, within its bounds: a plain literal is taken, nothing else is guessed
	SWorkspaceProcess process;
	QString error;
	if (!parseWorkspaceProcess(bytes, process, error))
	{
		options.Notes << QString("'%1' is not read to its end (%2): the shape options it sets after that are not known.").arg(native(file), error);
		options.Problems << QString("'%1' is not read to its end (%2), so the shape options it sets after that are not known: keep the file to what "
		                            "the editor reads (assignments of strings, numbers and lists).")
		                        .arg(native(file), error);
	}
	// each option and where it goes: a switch, a whole number, a number kept as written
	const struct
	{
		const char *Name;
		bool *Switch;
		int *Whole;
		QString *Written;
	} s_Options[] = {
		{ "ShapeExportOptExportLighting", &options.ExportLighting, nullptr, nullptr },
		{ "ShapeExportOptShadow", &options.Shadow, nullptr, nullptr },
		{ "ShapeExportOptLightmapLog", &options.LightmapLog, nullptr, nullptr },
		{ "ShapeExportOptLightingLimit", nullptr, &options.LightingLimit, nullptr },
		{ "ShapeExportOptOversampling", nullptr, &options.Oversampling, nullptr },
		{ "ShapeExportOptLumelSize", nullptr, nullptr, &options.LumelSize },
	};
	for (const auto &o : s_Options)
	{
		const std::map<QString, SWorkspaceValue>::const_iterator it = process.Values.find(o.Name);
		if (it == process.Values.end())
			continue;
		const SWorkspaceValue &v = it->second;
		const bool literal = v.Kind == SWorkspaceValue::String || v.Kind == SWorkspaceValue::Number;
		bool ok = literal;
		if (ok && o.Switch)
		{
			ok = parseSwitch(v.Text, *o.Switch);
		}
		else if (ok && o.Whole)
		{
			const int value = v.Text.toInt(&ok);
			if (ok)
				*o.Whole = value;
		}
		else if (ok && o.Written)
		{
			v.Text.toFloat(&ok);
			if (ok)
				*o.Written = v.Text;
		}
		if (!ok)
		{
			const QString given = literal ? QString("'%1'").arg(v.Text) : v.Reason;
			options.Notes << QString("Line %1 of '%2' gives %3 what the editor does not read (%4): the export uses the tools' default for it.")
			                     .arg(v.Line)
			                     .arg(native(file), QLatin1String(o.Name), given);
			options.Problems << QString("Line %1 of '%2' gives %3 what the editor does not read (%4): give it as a plain value, as %5.")
			                        .arg(v.Line)
			                        .arg(native(file), QLatin1String(o.Name), given,
			                            QLatin1String(o.Switch ? "ShapeExportOptShadow = \"true\"" : (o.Whole ? "ShapeExportOptOversampling = 8" : "ShapeExportOptLumelSize = \"0.25\"")));
		}
	}
}

SShapeOptions shapeOptionsFor(const QString &file, const QString &root, const QString &graphics)
{
	SShapeOptions options;
	const QString folder = QFileInfo(file).absolutePath();
	const QString relative = QDir(graphics).relativeFilePath(folder);
	const QString defaults = "the default lightmap options are used (shadows, lumels of 0.25 m, no oversampling, lighting limit 0, no log)";
	if (root.isEmpty())
	{
		options.Notes << QString("The project has no root folder, so no build workspace: %1.").arg(defaults);
		options.Problems << QString("The project is given by its graphics folder alone, so it has no build workspace: give its root folder too "
		                            "(--root, the folder with .nel and leveldesign).");
		return options;
	}
	const SWorkspace workspace = readWorkspace(workspaceFolderOfRoot(root));
	if (!workspace.Exists)
	{
		options.Notes << QString("The project has no build workspace ('%1'): %2.").arg(native(workspace.Folder), defaults);
		options.Problems << QString("The project has no build workspace ('%1'): put the leveldesign checkout of the project there.").arg(native(workspace.Folder));
		return options;
	}
	QStringList projects;
	const SWorkspaceProject *first = nullptr;
	for (const SWorkspaceProject &p : workspace.Projects)
	{
		for (const SWorkspaceEntry &e : p.Entries)
		{
			if (e.List == WorkspaceShape && pathKey(e.Folder) == pathKey(relative))
			{
				if (!first)
					first = &p;
				else if (!projects.contains(p.Name))
					projects << p.Name;
				break;
			}
		}
	}
	if (!first)
	{
		options.Notes << QString("No project of the build workspace exports the folder '%1' (ShapeSourceDirectories): %2.").arg(relative, defaults);
		options.Problems << QString("No project of the build workspace exports the folder '%1': add it to the ShapeSourceDirectories of the "
		                            "directories.py of the project that builds it.")
		                        .arg(relative);
		return options;
	}
	options.Project = first->Name;
	options.File = QFileInfo(first->File).absolutePath() + "/process.py";
	QFile process(options.File);
	if (!process.open(QIODevice::ReadOnly))
	{
		options.Notes << QString("The project '%1' exports the folder, but its '%2' cannot be read: %3.").arg(first->Name, native(options.File), defaults);
		options.Problems << QString("The project '%1' exports the folder, but its '%2' cannot be read: put it there, readable.").arg(first->Name, native(options.File));
		options.Project.clear();
		options.File.clear();
		return options;
	}
	// one byte past the reader's bound, which it then refuses with the reason
	parseShapeOptions(process.read(WorkspaceFileBytes + 1), options.File, options);
	options.OtherProjects = projects;
	if (!projects.isEmpty())
		options.Notes << QString("The projects %1 export the folder too: the options of '%2' are used.").arg(projects.join(", "), first->Name);
	return options;
}

QStringList frameArguments(const SExportContent &content)
{
	return content.AtFrame0 ? QStringList() << "--frame" << "0" : QStringList();
}

QStringList lightmapperArguments(const SShapeOptions &options)
{
	QStringList a;
	if (options.LumelSize.toFloat() != 0.25f)
		a << "--lumel-size" << options.LumelSize;
	if (options.Oversampling != 1)
		a << "--oversampling" << QString::number(options.Oversampling);
	if (!options.Shadow)
		a << "--no-shadow";
	if (options.LightingLimit != 0)
		a << "--lighting-limit" << QString::number(options.LightingLimit);
	if (options.LightmapLog)
		a << "--lightmap-log";
	return a;
}

bool planSceneExport(const SExportContent &content, bool lightmaps, SExportPlan &plan, QString &error)
{
	plan = SExportPlan();
	plan.Lightmaps = lightmaps;
	const QFileInfo info(content.File);
	const QString stem = info.completeBaseName();
	const QString lowerStem = QString::fromUtf8(NLMISC::toLowerAscii(std::string(stem.toUtf8().constData())).c_str());
	const QString textures = "The shapes name their textures by file name and the export does not copy them: to look at the shapes in a NeL viewer, "
	                         "give it the project's texture folders (DatabaseTextureSearchPaths of graphics/nel.cfg)";
	// the names the tools would name files after: one that cannot name its file is never handed to them
	if (!content.UnusableNames.isEmpty())
	{
		error = QString("%1 is not exported: the names of %2 cannot name %3: %4. %5")
		            .arg(info.fileName(), content.UnusableNames.size() == 1 ? QString("this part") : QString("these parts"),
		                content.UnusableNames.size() == 1 ? QString("its file") : QString("their files"), content.UnusableNames.join("; "),
		                content.Kind == DocumentMax ? QString("Rename them in 3ds Max, save, then export again.")
		                                            : QString("Rename them in 3ds Max, then save the .max file as glTF again."));
		return false;
	}
	if (!content.NodeProblems.isEmpty())
	{
		error = QString("%1 is not exported: %2").arg(info.fileName(), content.NodeProblems.join(" "));
		return false;
	}
	if (!content.ConverterProblem.isEmpty())
	{
		error = QString("%1 is not exported: the export cannot read it: %2.").arg(info.fileName(), content.ConverterProblem);
		return false;
	}
	if (content.Kind == DocumentAssimp)
	{
		if (lightmaps && !content.LightmapScene)
		{
			error = content.ConverterGltf ? QString("Nothing in this glTF takes lightmaps: use Export Scene.")
			                              : QString("This model has no lightmap setup (which surfaces take lightmaps, their UV channel, the lights): use Export Scene, "
			                                        "or export its .max file with its lightmaps.");
			return false;
		}
		if (lightmaps)
			plan.Options = shapeOptionsFor(content.File, content.Root, content.Graphics);
		SToolStep mesh;
		mesh.Id = "mesh";
		mesh.Title = "Shapes";
		mesh.Tool = "mesh_export";
		if (!content.ConverterGltf)
		{
			// as the shape process runs it; its logs stay in the staging folder, error.log read into the messages
			mesh.Arguments << "-d" << "{stage:out}" << "{source}";
			mesh.Outputs.push_back(output("out", "shape", QStringList() << "shape"));
			mesh.Outputs.push_back(output("out", "skel", QStringList() << "skel"));
			mesh.Log = "out/error.log";
			plan.Kinds.push_back(kind("shape", "Shapes", true, "One shape per object with meshes, named after it."));
			plan.Kinds.push_back(kind("skel", "Skeleton", true, "The skeleton of the bones of the model, when it has one."));
		}
		else
		{
			// the exact route writes every process's files: each kind into its folder
			mesh.Arguments << "-d" << "{stage:out}" << "--coarse-dst" << "{stage:coarse}" << "--ig-dst" << "{stage:ig}" << "--anim-dst" << "{stage:anim}"
			               << "--shape-anim-dst" << "{stage:shape_anim}" << "--zone-dst" << "{stage:zone}" << "{source}";
			const char *kinds[][3] = { { "shape", "shape", "Shapes" }, { "veget", "veget", "Vegetables" }, { "clod", "clod", "Character LODs" },
				{ "cmb", "cmb", "Collision meshes" }, { "swt", "swt", "Skeleton weight template" }, { "pacs_prim", "pacs_prim", "PACS primitives" },
				{ "skel", "skel", "Skeleton" } };
			for (const auto &k : kinds)
			{
				mesh.Outputs.push_back(output("out", k[0], QStringList() << k[1]));
				plan.Kinds.push_back(kind(k[0], k[2], true, "From the glTF."));
			}
			mesh.Outputs.push_back(output("coarse", "shape_coarse", QStringList() << "shape"));
			mesh.Outputs.push_back(output("ig", "ig", QStringList() << "ig"));
			mesh.Outputs.push_back(output("anim", "anim", QStringList() << "anim"));
			mesh.Outputs.push_back(output("shape_anim", "shape_anim", QStringList() << "anim"));
			mesh.Outputs.push_back(output("zone/zones", "zone", QStringList() << "zone"));
			mesh.Outputs.push_back(output("zone/zoneligos", "zoneligo", QStringList() << "ligozone"));
			mesh.Outputs.push_back(output("out", QString(), QStringList() << "lmscene"));
			plan.Kinds.push_back(kind("shape_coarse", "Shapes with a coarse mesh", true, "From the glTF."));
			plan.Kinds.push_back(kind("ig", "Instance groups", true, "From the glTF."));
			plan.Kinds.push_back(kind("anim", "Animation", true, "From the glTF."));
			plan.Kinds.push_back(kind("zone", "Zones", true, "From the glTF."));
			plan.Kinds.push_back(kind("zoneligo", "Ligo zones", true, "From the glTF."));
			if (content.ShapeAnimations)
				plan.Kinds.push_back(kind("shape_anim", "Default animations of the objects", true, "From the glTF."));
			else if (content.ConverterLayout >= 3)
				plan.Kinds.push_back(kind("shape_anim", "Default animations of the objects", false,
				    "The glTF holds none: no object was flagged for automatic animation, and exported, when it was saved from the .max file."));
			else
				plan.Kinds.push_back(kind("shape_anim", "Default animations of the objects", false,
				    "This glTF was saved by an earlier version of the editor, which did not keep the default animations of the objects: "
				    "save the .max file as glTF again for them."));
		}
		mesh.KeepOnFailure = content.ConverterGltf;
		plan.Steps.push_back(mesh);
		if (lightmaps)
		{
			SToolStep lm;
			lm.Id = "lightmap";
			lm.Title = "Lightmaps";
			lm.Tool = "shape_lightmapper";
			lm.After = 0;
			lm.Arguments << lightmapperArguments(plan.Options) << "--lightmaps" << "{stage:lightmap}" << "--coarse-out" << "{stage:shape_coarse}";
			for (const QString &f : content.TextureFolders)
				lm.Arguments << "--texture-path" << native(f);
			lm.Arguments << "--texture-path" << native(info.absolutePath());
			const QString scene = QString("{stage-of:0:out}/%1.lmscene").arg(content.LightmapSceneName);
			lm.Arguments << scene << "{stage:shape}";
			lm.Requires = scene;
			lm.RequiresMissing = "The lightmap setup of this glTF could not be read: save the .max file as glTF again.";
			lm.KeepOnFailure = true;
			lm.LightmapFiles = true;
			lm.Outputs.push_back(output("shape", "shape"));
			lm.Outputs.push_back(output("shape_coarse", "shape_coarse"));
			lm.Outputs.push_back(output("lightmap", "lightmap"));
			plan.Steps.push_back(lm);
			plan.Kinds.push_back(kind("lightmap", "Lightmaps", true, "The lightmaps of the objects that take them; their lightmapped shapes replace the plain ones."));
			plan.Notes << textures + " and the folder 'lightmap'.";
		}
		else
		{
			plan.Notes << textures + ".";
		}
		plan.Notes << plan.Options.Notes;
		return true;
	}

	// A .max file: every tool reads the same copy of it
	plan.Snapshot = true;
	plan.Options = shapeOptionsFor(content.File, content.Root, content.Graphics);
	const bool ligo = isLigoFile(content.File);
	const QString db = native(content.Graphics);
	// the tools that read the scene at a time read it at the frame it is shown at (the animation and the skeleton weight
	// template do not depend on it)
	const QStringList frame = frameArguments(content);
	if (!frame.isEmpty())
		plan.Notes << "The tools read the scene at frame 0 (--frame 0), where it is shown, not at the frame the file was saved at.";

	// 0. The shapes, the coarse ones and the default animations; the lightmap scene for the lightmaps
	SToolStep shape;
	shape.Id = "shape";
	shape.Title = "Shapes";
	shape.Tool = "pipeline_max_export_shape";
	shape.Arguments << frame << "--db" << db << "--coarse-out" << "{stage:shape_coarse}" << "--anim-out" << "{stage:shape_anim}";
	const bool lighting = plan.Options.ExportLighting;
	if (lightmaps && lighting)
		shape.Arguments << "--lm-scene" << "{stage:lm}";
	if (!lighting)
		shape.Arguments << "--no-lighting";
	shape.Arguments << "{source}" << "{stage:shape}";
	shape.Outputs.push_back(output("shape", "shape", QStringList() << "shape"));
	shape.Outputs.push_back(output("shape_coarse", "shape_coarse", QStringList() << "shape"));
	shape.Outputs.push_back(output("shape_anim", "shape_anim", QStringList() << "anim"));
	shape.Outputs.push_back(output("lm", QString()));
	plan.Steps.push_back(shape);
	plan.Kinds.push_back(kind("shape", "Shapes", true, "One shape per exported object, named after it in lower case."));
	plan.Kinds.push_back(kind("shape_coarse", "Shapes with a coarse mesh", true, "The shapes of the objects whose LODs hold a coarse mesh."));
	plan.Kinds.push_back(kind("shape_anim", "Default animations of the objects", true, "The objects flagged for automatic animation, one .anim each."));

	// 1. The lightmaps, with the project's options
	if (lightmaps)
	{
		if (!lighting)
		{
			plan.Kinds.push_back(kind("lightmap", "Lightmaps", false, QString("The project '%1' exports this file without lighting, so it has no lightmaps.").arg(plan.Options.Project)));
		}
		else
		{
			SToolStep lm;
			lm.Id = "lightmap";
			lm.Title = "Lightmaps";
			lm.Tool = "shape_lightmapper";
			lm.After = 0;
			lm.Arguments << lightmapperArguments(plan.Options) << "--lightmaps" << "{stage:lightmap}" << "--coarse-out" << "{stage:shape_coarse}";
			for (const QString &f : content.TextureFolders)
				lm.Arguments << "--texture-path" << native(f);
			lm.Arguments << "--texture-path" << native(info.absolutePath());
			const QString scene = QString("{stage-of:0:lm}/%1.lmscene").arg(lowerStem);
			lm.Arguments << scene << "{stage:shape}";
			lm.Requires = scene;
			lm.RequiresMissing = "No exported object has a LightMap material (skinned objects never take lightmaps).";
			lm.KeepOnFailure = true;
			lm.LightmapFiles = true;
			lm.Outputs.push_back(output("shape", "shape"));
			lm.Outputs.push_back(output("shape_coarse", "shape_coarse"));
			lm.Outputs.push_back(output("lightmap", "lightmap"));
			plan.Steps.push_back(lm);
			plan.Kinds.push_back(kind("lightmap", "Lightmaps", true, "The lightmaps of the objects with LightMap materials; their lightmapped shapes replace the plain ones."));
		}
	}

	// 2. The skeleton: the tool takes the one node named Bip01, at any depth of the scene, and refuses several, as the
	// animation tool does (the words of their error line)
	QString severalBip01;
	if (content.Bip01Nodes.size() > 1)
	{
		severalBip01 = QString("%1 nodes are named Bip01 (%2): the skeleton and the animation start from the node of that name, and which of them 3ds Max "
		                       "finds is in nothing the file stores. Rename all of them but one.")
		                   .arg(content.Bip01Nodes.size())
		                   .arg(content.Bip01Nodes.join("; "));
		// a mistake of the file, which the tools report as an error: the result says it as a warning
		plan.Problems << severalBip01;
	}
	if (content.Bip01Nodes.size() == 1)
	{
		SToolStep skel;
		skel.Id = "skel";
		skel.Title = "Skeleton";
		skel.Tool = "pipeline_max_export_skel";
		skel.Arguments << frame << "{source}" << QString("{stage:skel}/%1.skel").arg(stem);
		skel.NothingCode = TOOLCONTRACTS::SkelNothing.Code;
		skel.NothingLine = TOOLCONTRACTS::SkelNothing.Text;
		skel.Outputs.push_back(output("skel", "skel"));
		plan.Steps.push_back(skel);
		plan.Kinds.push_back(kind("skel", "Skeleton", true, "The skeleton of the node Bip01, wherever it is in the scene, and the bones below it."));
	}
	else
	{
		plan.Kinds.push_back(kind("skel", "Skeleton", false, severalBip01.isEmpty() ? QString("The scene has no Bip01.") : severalBip01));
	}

	// 3. The animation of the file: Bip01 and the nodes flagged to export theirs (the tool tells), none with several Bip01
	if (!severalBip01.isEmpty())
	{
		plan.Kinds.push_back(kind("anim", "Animation", false, severalBip01));
	}
	else
	{
		SToolStep anim;
		anim.Id = "anim";
		anim.Title = "Animation";
		anim.Tool = "pipeline_max_export_anim";
		anim.Arguments << "{source}" << QString("{stage:anim}/%1.anim").arg(stem);
		anim.NothingCode = TOOLCONTRACTS::AnimNothing.Code;
		anim.NothingLine = TOOLCONTRACTS::AnimNothing.Text;
		anim.Outputs.push_back(output("anim", "anim"));
		plan.Steps.push_back(anim);
		plan.Kinds.push_back(kind("anim", "Animation", true, "The animation of Bip01 and of the objects flagged to export their animation, when the scene has them."));
	}

	// 4. The skeleton weight template (the tool tells)
	{
		SToolStep swt;
		swt.Id = "swt";
		swt.Title = "Skeleton weight template";
		swt.Tool = "pipeline_max_export_swt";
		swt.Arguments << "{source}" << QString("{stage:swt}/%1.swt").arg(stem);
		swt.NothingCode = TOOLCONTRACTS::SwtNothing.Code;
		swt.NothingLine = TOOLCONTRACTS::SwtNothing.Text;
		swt.Outputs.push_back(output("swt", "swt"));
		plan.Steps.push_back(swt);
		plan.Kinds.push_back(kind("swt", "Skeleton weight template", true, "The visible objects flagged for the skeleton weight template, when the scene has them."));
	}

	// 5, 6. The character LODs and the vegetables (the tools tell)
	{
		SToolStep clod;
		clod.Id = "clod";
		clod.Title = "Character LODs";
		clod.Tool = "pipeline_max_export_clod";
		clod.Arguments << frame << "--db" << db << "{source}" << "{stage:clod}";
		clod.Outputs.push_back(output("clod", "clod"));
		plan.Steps.push_back(clod);
		plan.Kinds.push_back(kind("clod", "Character LODs", true, "The objects at the top of the scene flagged as character LODs, when the scene has them."));
		SToolStep veget;
		veget.Id = "veget";
		veget.Title = "Vegetables";
		veget.Tool = "pipeline_max_export_veget";
		veget.Arguments << frame << "--db" << db << "{source}" << "{stage:veget}";
		veget.Outputs.push_back(output("veget", "veget"));
		plan.Steps.push_back(veget);
		plan.Kinds.push_back(kind("veget", "Vegetables", true, "The objects at the top of the scene flagged as vegetables, when the scene has them."));
	}

	// 7. The instance groups: of a ligo brick by its protocol, else of the nodes that name one (the file of a particle
	// system is read where the system stores it, in the graphics folder)
	if (ligo || content.InstanceGroup)
	{
		SToolStep ig;
		ig.Id = "ig";
		ig.Title = "Instance groups";
		ig.Tool = "pipeline_max_export_ig";
		ig.Arguments << frame << "--db" << db;
		if (ligo)
			ig.Arguments << "--ligo" << "{stage:ig}" << "{source}";
		else
		{
			ig.Arguments << "{source}" << "{stage:ig}";
			ig.NothingCode = TOOLCONTRACTS::IgNothing.Code;
			ig.NothingLine = TOOLCONTRACTS::IgNothing.Text;
		}
		ig.Outputs.push_back(output("ig", "ig"));
		plan.Steps.push_back(ig);
		plan.Kinds.push_back(kind("ig", "Instance groups", true,
		    ligo ? QString("The instance groups of the ligo brick.") : QString("One per instance group of the scene's objects.")));
	}
	else
	{
		plan.Kinds.push_back(kind("ig", "Instance groups", false, "No object of the scene is in an instance group."));
	}

	// 8. The collision meshes
	if (ligo || content.Collision)
	{
		SToolStep cmb;
		cmb.Id = "cmb";
		cmb.Title = "Collision meshes";
		cmb.Tool = "pipeline_max_export_cmb";
		cmb.Arguments << frame;
		if (ligo)
			cmb.Arguments << "--ligo";
		cmb.Arguments << "--db" << db << "{source}" << "{stage:cmb}";
		cmb.NothingCode = TOOLCONTRACTS::CmbNothing.Code;
		cmb.NothingLine = TOOLCONTRACTS::CmbNothing.Text;
		cmb.Outputs.push_back(output("cmb", "cmb"));
		plan.Steps.push_back(cmb);
		plan.Kinds.push_back(kind("cmb", "Collision meshes", true, "One per instance group of the objects flagged for collision."));
	}
	else
	{
		plan.Kinds.push_back(kind("cmb", "Collision meshes", false, "No object of the scene is flagged for collision."));
	}

	// 9. The PACS primitives
	if (content.Pacs)
	{
		SToolStep pacs;
		pacs.Id = "pacs_prim";
		pacs.Title = "PACS primitives";
		pacs.Tool = "pipeline_max_export_pacs_prim";
		pacs.Arguments << frame << "{source}" << QString("{stage:pacs_prim}/%1.pacs_prim").arg(stem);
		pacs.NothingCode = TOOLCONTRACTS::PacsPrimNothing.Code;
		pacs.NothingLine = TOOLCONTRACTS::PacsPrimNothing.Text;
		pacs.Outputs.push_back(output("pacs_prim", "pacs_prim"));
		plan.Steps.push_back(pacs);
		plan.Kinds.push_back(kind("pacs_prim", "PACS primitives", true, "The PACS boxes and cylinders of the scene, in one file."));
	}
	else
	{
		plan.Kinds.push_back(kind("pacs_prim", "PACS primitives", false, "The scene has no PACS box or cylinder."));
	}

	// 10. The zone: a ligo brick, else a zone of the zone process
	if (content.Patch)
	{
		SToolStep zone;
		zone.Id = "zone";
		zone.Title = "Zones";
		zone.Tool = "pipeline_max_export_zone";
		zone.Arguments << frame;
		if (ligo)
		{
			// the tile bank of the ecosystem, for the bricks with symmetry or rotation (the one the view draws the zones with)
			QString problem;
			const QString bank = ligoTileBank(content, &problem);
			zone.Arguments << "--ligo" << "{stage:ligo}";
			if (!bank.isEmpty())
			{
				zone.Arguments << "--bank" << native(bank);
				plan.Notes << QString("The zone uses the tile bank '%1'.").arg(QDir(content.Graphics).relativeFilePath(bank));
			}
			else
			{
				plan.Notes << QString("No tile bank for this brick, so a brick with symmetry or rotation is not exported: %1").arg(problem);
			}
			zone.Arguments << "{source}";
			zone.Outputs.push_back(output("ligo/zones", "zone", QStringList() << "zone"));
			zone.Outputs.push_back(output("ligo/zoneligos", "zoneligo", QStringList() << "ligozone"));
			plan.Kinds.push_back(kind("zone", "Zones", true, "The zone of the ligo brick."));
			plan.Kinds.push_back(kind("zoneligo", "Ligo zones", true, "The ligo description of the brick."));
		}
		else
		{
			zone.Arguments << "--zone" << QString("{stage:zone}/%1.zone").arg(stem) << "{source}";
			zone.NothingCode = TOOLCONTRACTS::ZoneNothing.Code;
			zone.NothingLine = TOOLCONTRACTS::ZoneNothing.Text;
			zone.Outputs.push_back(output("zone", "zone", QStringList() << "zone"));
			plan.Kinds.push_back(kind("zone", "Zones", true, "The zone of the first patch mesh of the scene."));
			plan.Kinds.push_back(kind("zoneligo", "Ligo zones", false, "The file name is not one of a ligo brick (zonematerial-, zonetransition-, zonespecial-)."));
		}
		plan.Steps.push_back(zone);
	}
	else
	{
		const QString why = content.PatchNodes ? QString("No patch of the scene gives a zone: the Scene panel says why for each one.") : QString("The scene has no patch mesh.");
		plan.Kinds.push_back(kind("zone", "Zones", false, why));
		plan.Kinds.push_back(kind("zoneligo", "Ligo zones", false, why));
	}

	if (lightmaps && lighting)
		plan.Notes << textures + " and the folder 'lightmap'.";
	else
		plan.Notes << textures + "."
		           << (lightmaps ? QString() : QString("The shapes with LightMap materials are written without their lightmaps: Export Scene and Lightmaps calculates them."));
	plan.Notes.removeAll(QString());
	plan.Notes << plan.Options.Notes;
	return true;
}

QString exportResultText(const QString &source, const SExportPlan &plan, const SToolJobResult &result, const QString &folder, const QStringList &leftovers,
    std::vector<TSeverity> *severities)
{
	QStringList lines;
	std::vector<TSeverity> marks;
	// a message of several lines: each with its severity, so the lines of the text and their severities stay in step
	const auto add = [&lines, &marks](const QString &line, TSeverity severity) {
		for (const QString &part : line.split(QChar('\n')))
		{
			lines << part;
			marks.push_back(severity);
		}
	};
	const auto addAll = [&add](const QStringList &more, TSeverity severity) {
		for (const QString &line : more)
			add(line, severity);
	};
	const QString name = QFileInfo(source).fileName();
	const int failed = result.failedCount();
	const double seconds = (double)result.Milliseconds / 1000.0;
	if (result.Cancelled)
		add(QString("The export of %1 was cancelled: nothing was written into '%2'.").arg(name, native(folder)), SeverityWarning);
	else if (!result.Error.isEmpty())
		add(QString("%1 was not exported: %2").arg(name, result.Error), SeverityError);
	else
		add(QString("%1 exported into '%2' in %3 s: %4 %5 written%6.")
		        .arg(name, native(folder), QString::number(seconds, 'f', 1), QString::number(result.Files.size()),
		            result.Files.size() == 1 ? QString("file") : QString("files"),
		            failed ? QString(", %1 of its %2 steps failed").arg(failed).arg(result.Steps.size()) : QString()),
		    failed ? SeverityError : SeverityInfo);
	add(QString(), SeverityInfo);
	const int maxListed = 40;
	const auto count = [](int n, const char *one, const char *many) { return QString("%1 %2").arg(n).arg(n == 1 ? one : many); };
	for (size_t i = 0; i < plan.Steps.size() && i < result.Steps.size(); ++i)
	{
		const SToolStep &step = plan.Steps[i];
		const SStepResult &r = result.Steps[i];
		QString head = QString("%1: ").arg(step.Title);
		TSeverity headSeverity = SeverityInfo;
		switch (r.Status)
		{
		case SStepResult::Written:
			if (!r.NotMoved.isEmpty())
				head += QString("%1, %2 not put in place (below).").arg(count(r.Files.size(), "file", "files")).arg(r.NotMoved.size());
			else
				head += r.Files.isEmpty() ? QString("its files were replaced by a later step.") : count(r.Files.size(), "file.", "files.");
			if (!r.Errors.isEmpty())
			{
				// (an ASSET ERROR line is a mistake in the scene that the tool tells: what it does about it is in
				// the line, and it may leave nothing out)
				int inScene = 0;
				for (const QString &e : r.Errors)
					inScene += e.startsWith("ASSET ERROR") ? 1 : 0;
				const int other = r.Errors.size() - inScene;
				if (other)
					head += QString(" The tool reported %1 (below): what they name is not written.").arg(count(other, "error", "errors"));
				if (inScene)
					head += QString(" The tool found %1 in the scene (below): each says what is wrong and what the export does about it.")
					            .arg(count(inScene, "mistake", "mistakes"));
			}
			if (!r.NotMoved.isEmpty() || !r.Errors.isEmpty())
				headSeverity = SeverityError;
			break;
		case SStepResult::Nothing:
			head += r.Error.isEmpty() ? QString("nothing of this kind in the file.") : QString("nothing of this kind in the file (%1).").arg(r.Error);
			break;
		case SStepResult::Failed:
			head += r.Partial ? QString("failed for some objects, %1 written: %2").arg(count(r.Files.size(), "file", "files"), r.Error)
			                  : QString("failed, nothing of it was written: %1").arg(r.Error);
			headSeverity = SeverityError;
			break;
		case SStepResult::Cancelled:
			head += "cancelled.";
			break;
		default:
			head += r.Error.isEmpty() ? QString("not run.") : QString("not run: %1").arg(r.Error);
			break;
		}
		// what the step left undone
		if (!r.Undone.isEmpty())
			head += QString(" %1 (below).").arg(count(r.Undone.size(), "thing was left undone", "things were left undone"));
		if (!r.Undone.isEmpty() && headSeverity == SeverityInfo)
			headSeverity = SeverityWarning;
		add(head, headSeverity);
		for (int f = 0; f < r.Files.size() && f < maxListed; ++f)
			add("    " + r.Files[f], SeverityInfo);
		if (r.Files.size() > maxListed)
			add(QString("    and %1 more").arg(r.Files.size() - maxListed), SeverityInfo);
		// the errors the tool reported, then what it left undone
		const QStringList problems = r.Errors + r.Undone;
		for (int e = 0; e < problems.size() && e < maxListed; ++e)
			add("    " + problems[e], e < r.Errors.size() ? SeverityError : SeverityWarning);
		if (problems.size() > maxListed)
			add(QString("    and %1 more (the log of the editor has them all)").arg(problems.size() - maxListed), r.Errors.isEmpty() ? SeverityWarning : SeverityError);
	}
	// the mistakes of the file that keep kinds from being exported, which the user fixes in the file
	if (!plan.Problems.isEmpty())
	{
		add(QString(), SeverityInfo);
		addAll(plan.Problems, SeverityWarning);
	}
	QStringList skipped;
	for (const SExportKind &k : plan.Kinds)
	{
		if (!k.Runs)
			skipped << QString("    %1: %2").arg(k.Title, k.Reason);
	}
	if (!skipped.isEmpty())
	{
		add(QString(), SeverityInfo);
		add("Not exported for this file:", SeverityInfo);
		addAll(skipped, SeverityInfo);
	}
	QStringList warnings;
	for (const SStepResult &r : result.Steps)
	{
		for (const QString &w : r.Warnings)
			warnings << "    " + w;
	}
	if (!warnings.isEmpty())
	{
		add(QString(), SeverityInfo);
		add(QString("What the tools said (%1):").arg(warnings.size()), SeverityWarning);
		addAll(warnings.mid(0, 200), SeverityWarning);
		if (warnings.size() > 200)
			add(QString("    and %1 more (the log of the editor has them all)").arg(warnings.size() - 200), SeverityWarning);
	}
	if (!result.NotMoved.isEmpty())
	{
		add(QString(), SeverityInfo);
		add("Not written:", SeverityError);
		addAll(result.NotMoved, SeverityError);
	}
	if (!result.Removed.isEmpty())
	{
		add(QString(), SeverityInfo);
		add("Older lightmaps of these objects, removed:", SeverityInfo);
		addAll(result.Removed, SeverityInfo);
	}
	if (!result.NotRemoved.isEmpty())
	{
		add(QString(), SeverityInfo);
		add("Older lightmaps of these objects, not removed:", SeverityWarning);
		addAll(result.NotRemoved, SeverityWarning);
	}
	if (!plan.Notes.isEmpty())
	{
		add(QString(), SeverityInfo);
		addAll(plan.Notes, SeverityInfo);
	}
	if (!leftovers.isEmpty())
	{
		add(QString(), SeverityInfo);
		add("Folders left in it by an export that did not finish (they hold no output: remove them):", SeverityWarning);
		for (const QString &l : leftovers)
			add("    " + QFileInfo(l).fileName(), SeverityWarning);
	}
	if (severities)
		severities->swap(marks);
	return lines.join('\n');
}

QString ligoTileBank(const SExportContent &content, QString *problem)
{
#ifdef NL_MTLED_WITH_MAX
	// the bank the document draws the zones with (doc/landscape.h)
	const SZoneBankPlace place = findZoneBank(QDir::cleanPath(content.Graphics), QDir::cleanPath(QDir::fromNativeSeparators(content.File)));
	if (problem)
		*problem = place.Problem;
	return place.Path;
#else
	if (problem)
		*problem = "this build of the editor reads no .max files.";
	return QString();
#endif
}

std::vector<SToolStep> gltfConverterSteps(const SExportContent &content)
{
	SToolStep convert;
	convert.Id = "gltf";
	convert.Title = "glTF";
	convert.Tool = "pipeline_max_export_gltf";
	// what the export plan gives the tools for the same file: the graphics folder, the ecosystem's tile bank of a ligo
	// brick, no lighting where the project says so, and the frame the scene is shown at
	convert.Arguments << frameArguments(content) << "--db" << native(content.Graphics);
	if (isLigoFile(content.File))
	{
		const QString bank = ligoTileBank(content);
		if (!bank.isEmpty())
			convert.Arguments << "--zone-bank" << native(bank);
	}
	if (!shapeOptionsFor(content.File, content.Root, content.Graphics).ExportLighting)
		convert.Arguments << "--no-lighting";
	convert.Arguments << "{source}" << "{stage:gltf}";
	SStepOutput o;
	o.Staged = "gltf";
	o.Keep = false;
	convert.Outputs.push_back(o);
	return std::vector<SToolStep>(1, convert);
}

} /* namespace NLMTLDOC */

/* end of file */
