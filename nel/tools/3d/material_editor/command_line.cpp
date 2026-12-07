/**
 * \file command_line.cpp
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

#include "command_line.h"

#include <nel/misc/ctrl_protocol.h>

#include <cstring>

const char *const DefaultCtrlName = "nl_material_editor";

namespace {

/// The options that take a value, and where the value goes.
QString *valueOption(SCommandLine &result, const QString &name)
{
	if (name == "--root")
		return &result.Root;
	if (name == "--graphics")
		return &result.Graphics;
	if (name == "--driver")
		return &result.Driver;
	if (name == "--probe")
		return &result.Probe;
	if (name == "--zone-light")
		return &result.ZoneLight;
	if (name == "--script")
		return &result.Script;
	if (name == "--write-icon")
		return &result.WriteIcon;
	if (name == "--settings")
		return &result.Settings;
	return nullptr;
}

} // namespace

bool parseCommandLine(const QStringList &arguments, SCommandLine &result, QString &error)
{
	result = SCommandLine();
	for (int i = 1; i < arguments.size(); ++i)
	{
		const QString &argument = arguments[i];
		if (!argument.startsWith("--"))
		{
			if (!result.Open.isEmpty())
			{
				error = QString("Only one file can be opened (one scene at a time): '%1' and '%2' were given.").arg(result.Open, argument);
				return false;
			}
			result.Open = argument;
			continue;
		}
		if (argument == "--offscreen")
		{
			result.Offscreen = true;
			continue;
		}
		if (argument == "--help")
		{
			result.Help = true;
			continue;
		}
		if (argument == "--probe-all-nodes")
		{
			result.ProbeAllNodes = true;
			continue;
		}
		if (argument == "--unique-program-sources")
		{
			result.UniqueProgramSources = true;
			continue;
		}
		// the endpoint's name only with '=': the argument after the option is the file to open
		if (argument == "--ctrl-listen" || argument.startsWith("--ctrl-listen="))
		{
			result.CtrlListen = true;
			result.CtrlName = argument == "--ctrl-listen" ? QString::fromLatin1(DefaultCtrlName) : argument.mid(14);
			if (result.CtrlName.isEmpty())
			{
				error = QString("--ctrl-listen= has an empty name: give --ctrl-listen=<name>, or --ctrl-listen alone for the name %1.").arg(QString::fromLatin1(DefaultCtrlName));
				return false;
			}
			if (!NLMISC::CCtrlRegistry::isValidName(result.CtrlName.toUtf8().constData()))
			{
				error = QString("'%1' is not a name for the control endpoint (--ctrl-listen): letters, digits, '_', '-' and '.', 64 at most.").arg(result.CtrlName);
				return false;
			}
			continue;
		}
		if (argument == "--ctrl-trusted")
		{
			result.CtrlTrustedContent = true;
			continue;
		}
		if (argument.startsWith("--ctrl-trusted="))
		{
			error = "--ctrl-trusted takes no value: give it alone when the files of the project come from authors you trust, or leave it out.";
			return false;
		}
		// --name value and --name=value
		QString name = argument;
		QString value;
		bool hasValue = false;
		const int equals = argument.indexOf('=');
		if (equals > 0)
		{
			name = argument.left(equals);
			value = argument.mid(equals + 1);
			hasValue = true;
		}
		QString *target = valueOption(result, name);
		if (!target)
		{
			error = QString("Unknown option '%1'. See --help.").arg(argument);
			return false;
		}
		if (!hasValue)
		{
			if (i + 1 >= arguments.size())
			{
				error = QString("The option '%1' needs a value. See --help.").arg(name);
				return false;
			}
			value = arguments[++i];
		}
		if (value.isEmpty())
		{
			error = QString("The option '%1' was given an empty value.").arg(name);
			return false;
		}
		*target = value;
	}
	if (!result.Driver.isEmpty() && result.Driver != "opengl" && result.Driver != "opengl3" && result.Driver != "direct3d")
	{
		error = QString("Unknown driver '%1': the drivers are opengl, opengl3 and direct3d.").arg(result.Driver);
		return false;
	}
	// the option is the OpenGL 3 driver's alone, and the driver saved for the next start may be another one
	if (result.UniqueProgramSources && result.Driver != "opengl3")
	{
		error = "--unique-program-sources is about the programs of the OpenGL 3 driver: give --driver opengl3 too, or leave it out.";
		return false;
	}
	if (result.CtrlTrustedContent && !result.CtrlListen)
	{
		error = "--ctrl-trusted is about the control endpoint: give --ctrl-listen too, or leave it out.";
		return false;
	}
	if (result.CtrlListen && (!result.Script.isEmpty() || !result.Probe.isEmpty() || !result.WriteIcon.isEmpty()))
	{
		error = "--ctrl-listen runs with the window and its event loop: it does not go with --script, --probe or --write-icon.";
		return false;
	}
	// the statement is about the files of one project: the one the command line names, never one a file to open brings in
	if (result.CtrlTrustedContent && result.Root.isEmpty() && result.Graphics.isEmpty())
	{
		error = "--ctrl-trusted says that the files of the project come from authors you trust: name that project on the command line (--root or --graphics), so "
		        "that a file to open never brings in another one.";
		return false;
	}
	return true;
}

QString commandLineUsage()
{
	return QString(
	    "nl_material_editor [options] [file]\n"
	    "\n"
	    "Edits the NeL materials of a scene of a project, one scene at a time: a .max file, or a model of\n"
	    "another format. The project is found from each file that is opened: its root is the nearest folder\n"
	    "above the file that contains a '.nel' folder, and its graphics folder <root>/graphics. Without a\n"
	    "file the window opens empty.\n"
	    "\n"
	    "  --root <dir>        one project for every file of this run: the nearest folder from <dir>\n"
	    "                      upward that contains '.nel'\n"
	    "  --graphics <dir>    one graphics folder for every file of this run (a layout without '.nel')\n"
	    "  --driver <name>     the 3D driver of this run: opengl, opengl3 or direct3d\n"
	    "  --unique-program-sources  with --driver opengl3: the graphics driver compiles the programs of\n"
	    "                      the view anew, as at the first start after it was installed (to time a\n"
	    "                      first start: the log says how long the programs took until the first frame)\n"
	    "  --probe <file>      load one file and report on it (the editor runs this itself)\n"
	    "  --probe-all-nodes   with --probe: build every geometry node, not only the exported ones\n"
	    "  --zone-light <file> light the landscape zones of a request (the editor runs this itself)\n"
	    "  --script <file>     run the commands of a file without showing the window (tests)\n"
	    "  --offscreen         use the offscreen Qt platform (tests)\n"
	    "  --settings <file>   keep the settings in this ini file, not in the user's (tests)\n"
	    "  --ctrl-listen[=<name>]  listen for a control tool on this machine (nel_mcp) on a local pipe of the\n"
	    "                      user, under this name (nl_material_editor by default); whoever opens it acts\n"
	    "                      as you in this editor\n"
	    "  --ctrl-trusted      the files of the project (--root or --graphics) come from authors you trust:\n"
	    "                      what the editor shows cannot steer the control tool, which may then save,\n"
	    "                      drop edits and use every control of the window (with --ctrl-listen)\n"
	    "  --write-icon <dir>  write the application icon as PNG files\n"
	    "  --help              show this text\n");
}

bool hasOffscreenArgument(int argc, char *argv[])
{
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--offscreen") == 0)
			return true;
	}
	return false;
}
