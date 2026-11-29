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

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class CMainWindow;

/**
 * One command per line, `#` starts a comment; paths are relative to the graphics folder unless
 * absolute. Each command answers one line `ok: <command>` or `error: <command>: <reason>`; the first
 * error ends the run with exit code 1, the end of the file or `quit` with 0.
 *
 *   open <path>             a folder or a model file, as on the command line
 *   select-model <name>     a model of the current folder, by file name
 *   resize <width> <height> the window
 *   expect-models <count>   the number of models listed for the current folder
 *   list-models             prints `model: <file name> <state>` per model
 *   layout                  prints `layout: <splitter> <size> <size> ...` and
 *                           `window: <width> <height> <device pixel ratio>`
 *   grab <png file>         renders the window into an image (never into the graphics folder)
 *   demo-model <path>       prepares the demo document of the memory session for a model path
 *                           (the editor without loaders, the tests); select the model to open it
 *   wait-loaded             waits until the selected model is shown (or failed to open)
 *   select-material <name>  selects a material of the shown model, a sub-material included
 *   expect-material <name>  the material of the Material panel
 *   edit <param> <value>    an edit of the selected material: a catalogue name and a value
 *                           (true/false, a number, r,g,b for a colour in 0..1)
 *   undo, redo              on the shown model's stack
 *   save                    saves the shown model
 *   expect-dirty <yes|no>   the shown model has unsaved edits, or not
 *   open-rollouts           opens every rollout of the Material panel
 *   quit
 *
 * The window and session signals are printed too: `model-activated: <path>`,
 * `folder-activated: <path>`, `document-ready: <path>`, `document-failed: <path>: <reason>`.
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

	CMainWindow *m_Window;
	QStringList m_Lines;
	int m_Next = 0;
	std::function<void(const QString &)> m_Output;
};

#endif // NL_MATERIAL_EDITOR_SCRIPT_RUNNER_H
