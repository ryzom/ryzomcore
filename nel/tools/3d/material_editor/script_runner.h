/**
 * \file script_runner.h
 * \brief --script: commands run on the main window without showing it, for the integration tests.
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

#ifndef NL_MATERIAL_EDITOR_SCRIPT_RUNNER_H
#define NL_MATERIAL_EDITOR_SCRIPT_RUNNER_H

#include <QImage>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

#include "ui/session_controller.h"

class CMainWindow;

/**
 * One command per line, `#` starts a comment; paths are relative to the graphics folder unless
 * absolute. Each command answers one line `ok: <command>` or `error: <command>: <reason>`; the first
 * error ends the run with exit code 1, the end of the file or `quit` with 0.
 *
 *   open <path>               a model file, as on the command line or File > Open: it replaces the scene
 *   close-scene               File > Close Scene
 *   resize <width> <height>   the window
 *   expect-nodes <count>      the number of nodes of the scene
 *   select-node <name>        selects the first node of that name, as a click in the Scene panel
 *   node-prop <key> <value>   gives the selected nodes a NeL property as the Node page does: a key of the property
 *                             table and its value as JSON (true, 150.0, "name", [255, 128, 0], ["a", "b"], the
 *                             number of an item); prints `node-prop: <key>: stored`, or `node-prop: <key>: unchanged:
 *                             <why>` when the edit is taken and changes nothing; a refusal is an error of the script
 *   try-node-prop <key> <value>, try-node-prop-reset <key>  the same, where a refusal is the answer line
 *                             `node-prop: <key>: refused: <reason>` and no error (a script that asks which rows a file
 *                             takes)
 *   node-prop-reset <key>     takes the property out of the selected nodes; the same answer lines
 *   node-rename <name>        renames the one selected node as the name field of the Node page does (the references
 *                             by name follow it), without its question; prints `node-rename: renamed`, or
 *                             `node-rename: unchanged: <why>` for the name the node has, then a line
 *                             `node-rename: consequence: <sentence>` for each thing the rename changes for the export
 *                             beyond the name; a refusal is an error of the script
 *   try-node-rename <name>    the same, where a refusal is the answer line `node-rename: refused: <reason>` and no
 *                             error
 *   convert                   makes the edited material a NeL Material, as the button Convert to NeL Material of the
 *                             Material page; prints `convert: converted`, then a line `convert: consequence:
 *                             <sentence>` for each thing the conversion changes besides; a refusal is an error of the
 *                             script
 *   try-convert               the same, where a refusal is the answer line `convert: refused: <reason>` and no error
 *   layout                    prints `layout: <splitter> <size> <size> ...` and
 *                             `window: <width> <height> <device pixel ratio>`
 *   grab <png file>           the window as an image, the frame of the 3D view in its place (never
 *                             into the graphics folder)
 *   grab-view <png file>      the frame of the 3D view alone
 *   wait-loaded               waits until the scene opened is shown; prints `loaded: <ms>`
 *   wait-failed               waits until the scene opened failed to open
 *   list-materials            prints `material: <name> (<kind>)` per material of the shown model,
 *                             sub-materials included, and `  problem: <text>` under it
 *   select-material <name>    selects a material of the shown model, a sub-material included
 *   expect-material <name>    the material of the Material panel
 *   edit <param> <value>      an edit of the selected material: a catalogue name and a value
 *                             (true/false, a number, r,g,b for a colour in 0..1)
 *   expect-param <param> <value>  the selected material's value, as edit writes it
 *   undo, redo                Edit > Undo and Edit > Redo of the window
 *   expect-undo <text>        the text of Edit > Undo ("Undo Diffuse color"); `-` when disabled
 *   save, revert              the actions of the window
 *   expect-dirty <yes|no>     the shown model has unsaved edits, or not
 *   expect-file <path>        the file exists
 *   open-rollouts             opens every rollout of the Material panel
 *   remember-view <name>      keeps the frame of the 3D view under a name
 *   expect-view <same|different> <name>  the frame of the 3D view against a kept one
 *   frame                     the view on the whole scene, as View > Frame All; prints
 *                             `frame: target <x> <y> <z>, distance <d>`, the point the view turns about and how far
 *                             the camera is from it
 *   frame selection           the view on the selected nodes, as View > Frame Selection, with the same line; an error
 *                             of the script when no node is selected or they draw nothing
 *   play <on|off>             View > Play Animation
 *   play-<check> <on|off>     a check of View > While Playing by its name: play-water, the water moves while the
 *                             animation plays
 *   show <category> <on|off>  a category of the view filter (View > Show) by its word (showCategoryNames: exported,
 *                             other, lights, ...); prints `show: <what is shown>`
 *   show-preset <exported|everything>  a preset of the view filter: the exported shapes alone, or every category
 *   lod <finest|distance|n>   the level of detail of the shapes that have several (the LOD button, View > LOD Level): the
 *                             first level of every shape, the level the game chooses by the distance of the camera, or
 *                             level n of every shape that has it (the scene shown must have it); prints `lod: <word>`
 *   animation-time <seconds>  evaluates the default animations at a time
 *   close-answer <save|discard|cancel>  the answer to the question about unsaved models when the
 *                             window closes (discard by default); never a dialog
 *   close                     closes the window as its close button does; prints `closed: <yes|no>`
 *   quit
 *
 * The window and session signals are printed too: `scene: <none|loading|open|failed> <path>`,
 * `document-ready: <path>`, `document-failed: <path>: <reason>`, and `close-question: <files>` when
 * closing or replacing the scene asks about its unsaved edits.
 */
class CScriptRunner : public QObject
{
	Q_OBJECT

public:
	explicit CScriptRunner(CMainWindow *window, QObject *parent = nullptr);

	bool load(const QString &path, QString &error);
	void setCommands(const QStringList &lines) { m_Lines = lines; }
	/// Where the answer lines go; stdout by default.
	void setOutput(const std::function<void(const QString &)> &output) { m_Output = output; }

	/// Runs one command per turn of the event loop, then finished().
	void start();

signals:
	void finished(int exitCode);

private:
	void step();
	bool run(const QString &command, QString &error);
	void print(const QString &line);
	QString resolve(const QString &path) const;

	bool waitForModel(bool loaded, QString &error);

	CMainWindow *m_Window;
	QStringList m_Lines;
	int m_Next = 0;
	std::function<void(const QString &)> m_Output;
	CSessionController::TCloseAnswer m_CloseAnswer = CSessionController::CloseDiscard;
	QMap<QString, QImage> m_Views;
	int m_SceneState = 0;
	QString m_ScenePath;
};

#endif // NL_MATERIAL_EDITOR_SCRIPT_RUNNER_H
