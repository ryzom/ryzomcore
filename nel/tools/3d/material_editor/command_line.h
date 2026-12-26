/**
 * \file command_line.h
 * \brief The command line of the NeL Material Editor.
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

#ifndef NL_MATERIAL_EDITOR_COMMAND_LINE_H
#define NL_MATERIAL_EDITOR_COMMAND_LINE_H

#include <QString>
#include <QStringList>

/// The command line of the editor, parsed. Every value is as given; paths are not resolved here.
struct SCommandLine
{
	/// --root <dir>: one project for every file of the run, the nearest folder from there upward that holds '.nel'
	/// (CProject::stated); a file outside it is refused. Without --root and --graphics each file opened says its project
	QString Root;
	/// --graphics <dir>: one graphics folder for every file of the run, for a layout without a project root
	QString Graphics;
	/// The file to open (the one positional argument)
	QString Open;
	/// --driver <opengl|opengl3|direct3d>: the 3D driver of this run; empty takes the saved choice
	QString Driver;
	/// --probe <file>: load one file in this process and report on it (the child process of the editor)
	QString Probe;
	/// --zone-light <request>: light the zones of a request (the child process of the lightmap preview of zones)
	QString ZoneLight;
	/// --script <file>: run the commands of the file without showing the window
	QString Script;
	/// --write-icon <dir>: write the application icon as PNG files and exit
	QString WriteIcon;
	/// --settings <ini file>: keep the settings in this file instead of the per-user store (tests)
	QString Settings;
	/// --probe-all-nodes: the probe builds every geometry node, not only the exporter's selection
	bool ProbeAllNodes = false;
	/// --unique-program-sources: the OpenGL 3 driver gives the graphics driver shader texts of this run alone, which it
	/// compiles as at a first start (NL3D::IDriver::DiagnosticUniqueProgramSources); it goes with --driver opengl3
	bool UniqueProgramSources = false;
	/// --ctrl-listen[=<name>]: the control endpoint for a tool on this machine (ctrl/editor_ctrl.h), under
	/// CtrlName; the name is taken with '=' only, so the file to open is never read as it
	bool CtrlListen = false;
	QString CtrlName;
	/// --ctrl-trusted: the files of the project the command line names (--root, --graphics) come from authors the user
	/// trusts, so what the editor shows cannot steer a tool that reads it, and the endpoint runs its privileged methods
	/// (saving, dropping edits, input to every control); nothing but this option says so
	bool CtrlTrustedContent = false;
	/// --offscreen: the offscreen Qt platform; read from the raw arguments before the application exists
	bool Offscreen = false;
	/// --help
	bool Help = false;
};

/// The name of the control endpoint when --ctrl-listen has none.
extern const char *const DefaultCtrlName;

/// Parses the arguments (the first one is the program). False with a message naming the argument
/// when the command line cannot be used.
bool parseCommandLine(const QStringList &arguments, SCommandLine &result, QString &error);

/// The text --help prints.
QString commandLineUsage();

/// Whether --offscreen is among the raw arguments; the platform is chosen before QApplication exists.
bool hasOffscreenArgument(int argc, char *argv[]);

#endif // NL_MATERIAL_EDITOR_COMMAND_LINE_H
