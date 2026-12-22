/**
 * \file scene_export.h
 * \brief File > Export Scene and Export Scene and Lightmaps: what the build pipeline's export tools make
 * of the file of a scene, as steps of a CToolJob; and the step of the .max converter for Save As glTF.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The export reads the file on disk (a .max file through a copy of it, so that every tool reads one
 * version), with the tools installed beside the editor, each with the arguments the pipeline gives it:
 * - a .max file: the shape process (pipeline_max_export_shape, with the folders of the shapes with a
 *   coarse mesh and of the default animations; for the lightmaps with the lightmap scene, then
 *   shape_lightmapper with the shape options of the workspace project that exports the file), the
 *   skeleton (one node Bip01, at any depth of the scene), the animation, the skeleton weight template, the
 *   character LODs, the vegetables, the instance groups (a node in one), the collision meshes (a node
 *   flagged for collision), the PACS primitives (a PACS object), and the zone (a patch mesh: a ligo
 *   brick by its file name, its instance groups and collision meshes with it, else a zone of the zone
 *   process). A kind the scene says nothing about runs and tells itself whether the file has any;
 * - a model read through assimp: mesh_export as the shape process runs it, and for a glTF of the .max
 *   converter every file of the exact route (its lightmap scene for the lightmapper).
 *
 * The outputs go into one folder per kind of the chosen folder (exportFolderOf).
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

#ifndef NLMTLDOC_SCENE_EXPORT_H
#define NLMTLDOC_SCENE_EXPORT_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <vector>

#include "doc_types.h"
#include "export_tools.h"

namespace NLMTLDOC {

class CDocument;

/// What an export of a model needs to know of it.
struct SExportContent
{
	/// The model file, absolute, '/' separators.
	QString File;
	TDocumentKind Kind = DocumentMax;
	/// A .max file shown at frame 0 instead of the time it was saved at (CDocument::shownAtFrame0): the tools that read
	/// the scene at a time read it there too (--frame 0)
	bool AtFrame0 = false;
	/// The project: its root (may be empty) and graphics folder, and the texture folders of its build workspace.
	QString Root;
	QString Graphics;
	QStringList TextureFolders;
	/// A glTF written by the .max converter (asset.extras.nel_source, as mesh_export tells one: a .gltf or a .glb), and
	/// whether it carries a lightmap scene.
	bool ConverterGltf = false;
	bool LightmapScene = false;
	/// Of such a glTF: what mesh_export cannot read of it (its container, its buffers), which makes the export refuse
	/// it; empty when it reads it.
	QString ConverterProblem;
	/// Of such a glTF: the layout of its NeL data (asset.extras.nel_layout, 1 for a file without it), and whether it
	/// carries default animations of its objects (nel_shape_anims). A converter of the third layout writes them for
	/// every object flagged for automatic animation; one of before wrote none, whatever the scene has.
	int ConverterLayout = 1;
	bool ShapeAnimations = false;
	/// The name mesh_export gives the lightmap scene it writes ('<name>.lmscene': the name of its blob, the stem of
	/// the .max file in lower case).
	QString LightmapSceneName;
	/// What the scene of a .max file holds (SSceneNode): the nodes named Bip01 at any depth, each in words ("'Bip01' at
	/// the top of the scene", "'bip01' under 'stick_1'": the skeleton and animation exports start from the one node of the
	/// name, and refuse several, PMAX_RIG::findSkeletonRoot), nodes of the collision process, PACS primitives, nodes in an
	/// instance group, a patch the zone export writes a zone of (ExportZone, as the document read its zones with the zone
	/// exporter's library), patch meshes at all.
	QStringList Bip01Nodes;
	bool Collision = false;
	bool Pacs = false;
	bool InstanceGroup = false;
	bool Patch = false;
	bool PatchNodes = false;
	/// The names the tools would name files after and cannot (NLMISC::CFile::isUsableFileName), each with its reason, in
	/// words: the objects of the shapes and the instance groups of a .max file, the objects and the entries of the NeL
	/// data of a converted glTF. The export refuses the scene while there is one.
	QStringList UnusableNames;
	/// A model of the modelling tool: why its nodes give no shape (SSceneNode::Problem), which makes the export refuse it.
	QStringList NodeProblems;
};

/// The facts of a loaded document; false with the reason (not loaded, no project).
bool exportContentOf(const CDocument &document, SExportContent &content, QString &error);

/// Whether a file can be named name (NLMISC::CFile::isUsableFileName, the rule of the export tools); false with the
/// reason in words.
bool usableExportName(const QString &name, QString &why);

/// The shape options of the build pipeline for a file (ShapeExportOpt* of the process.py of the workspace project
/// whose ShapeSourceDirectories hold the file's folder), as the lightmapper takes them.
struct SShapeOptions
{
	bool ExportLighting = true;
	bool Shadow = true;
	int LightingLimit = 0;
	QString LumelSize = "0.25";
	int Oversampling = 1;
	bool LightmapLog = false;
	/// The project they come from ("continents/fyros") and its process.py; empty when no project exports the
	/// folder (the tools' own defaults then).
	QString Project;
	QString File;
	/// What to know: the other projects that export the folder, lines of process.py that were not understood.
	QStringList Notes;
	/// The other projects that export the folder, whose options are not taken.
	QStringList OtherProjects;
	/// Why the options are not all the project's, each a sentence with its remedy, without what the export makes of it
	/// (Notes say that): no root folder or no build workspace, no project that exports the folder, a process.py that
	/// cannot be read or not to its end, an option it gives that the editor does not read. Empty when every option is the
	/// project's (an option process.py does not set keeps the tool's default).
	QStringList Problems;
};
/// The options for file of the project at root (the workspace '<root>/leveldesign/workspace'). graphics is the
/// project's graphics folder. Always gives options; Project tells where they come from.
SShapeOptions shapeOptionsFor(const QString &file, const QString &root, const QString &graphics);
/// Reads the ShapeExportOpt* assignments of the text of a process.py into options (a value the reader does not
/// understand is a note, the option keeps its value).
void parseShapeOptions(const QByteArray &text, const QString &file, SShapeOptions &options);
/// The arguments of shape_lightmapper for the options (only those that differ from the tool's defaults, as the
/// pipeline's corpus harness gives them).
QStringList lightmapperArguments(const SShapeOptions &options);
/// The option of the tools that read a scene at a time, for the frame a .max file is shown at: "--frame 0" where it is
/// shown at frame 0 (SExportContent::AtFrame0), else none (the tools read the frame the file was saved at)
QStringList frameArguments(const SExportContent &content);

/// One kind of output and whether the export makes it for this file.
struct SExportKind
{
	/// As the endpoint names it ("shape", "skel"...), and for the user.
	QString Id;
	QString Title;
	/// The folder of the chosen folder its files go into.
	QString Folder;
	/// The export runs its tool for the file (Reason says what decides then); false: why it does not apply.
	bool Runs = false;
	QString Reason;
};

/// What an export of a model runs.
struct SExportPlan
{
	std::vector<SToolStep> Steps;
	/// Every kind of output of the model's kind, those that do not apply with the reason.
	std::vector<SExportKind> Kinds;
	bool Lightmaps = false;
	SShapeOptions Options;
	/// The source is copied into the staging folder first (CToolJob::setSource).
	bool Snapshot = false;
	/// What the user needs beside the outputs to look at them, and what to know about the export.
	QStringList Notes;
	/// The mistakes of the file that keep kinds of output from being exported, each with its reason and the remedy (several
	/// nodes named Bip01, which the skeleton and animation tools refuse with an error): the result says them as warnings,
	/// before the kinds that are not exported.
	QStringList Problems;
};

/// The export of the content; lightmaps for Export Scene and Lightmaps. False with the reason when the model cannot
/// be exported so (a model read through assimp without a lightmap scene asked for lightmaps).
bool planSceneExport(const SExportContent &content, bool lightmaps, SExportPlan &plan, QString &error);

/// The folder of the chosen folder the files of a kind go into: one per kind, as the build pipeline keeps one export
/// folder per kind of output ("shape", "shape_coarse", "shape_anim", "lightmap", "skel", "anim", "swt", "clod",
/// "veget", "ig", "cmb", "pacs_prim", "zone", "zoneligo").
QString exportFolderOf(const QString &kind);

/// What an export did, in words for the user: a line of the whole, per step what it wrote (the files by folder), why it
/// wrote nothing or failed, what it left undone, and the error lines of its tool (per node where it names them), the
/// mistakes of the file that keep kinds from being exported (SExportPlan::Problems), the kinds that do not apply and why,
/// the tools' warnings, the files not put in place and the older lightmaps removed or
/// not, the notes of the plan, and the staging folders an export that did not end left in the folder. folder is the
/// folder as the text names it (an endpoint with untrusted content gives it relative to the graphics folder); the leftovers
/// are named by their folder names.
/// severities, when given, gets the severity of each line of the text: an error (what failed, what the tools reported as errors and
/// what was not written), a warning (the mistakes of the file, what the tools said besides, what was left undone or not removed,
/// the folders left), else
/// a note; the window colours them.
QString exportResultText(const QString &source, const SExportPlan &plan, const SToolJobResult &result, const QString &folder, const QStringList &leftovers,
    std::vector<TSeverity> *severities = nullptr);

/// The tile bank of the ecosystem of a ligo brick, the one the document draws its zones with (findZoneBank:
/// 'landscape/_texture_tiles/<ecosystem>/<ecosystem>.bank' of the graphics folder, for a file of
/// 'landscape/ligo/<ecosystem>/max'), when it is there; empty otherwise, problem saying what was looked for.
QString ligoTileBank(const SExportContent &content, QString *problem = nullptr);

/// Save As glTF of a .max file: the step of the converter (pipeline_max_export_gltf), with the arguments the export plan
/// gives the tools for the same file: the project's graphics folder as its database root (where the instance groups read
/// the files of the particle systems), the ecosystem's tile bank of a ligo brick, and no lighting where the project's shape
/// options say so. It writes '<file stem, lower case>.gltf' and its '.bin' into the step's folder "gltf" (inputs of the save, not
/// moved into place by the job: Keep false).
std::vector<SToolStep> gltfConverterSteps(const SExportContent &content);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_SCENE_EXPORT_H */

/* end of file */
