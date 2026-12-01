// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "stdpch.h"
#include "system.h"

#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>

CSystem::CSystem()
{
}

CSystem::~CSystem()
{
}

void CSystem::detectHardware()
{
	Hardware.detect();

	if (CLIENT_CONFIG::CHardware::readsOpenGLInfo())
		return;

	// An OpenGL context of Qt on a surface that is never shown. The extensions are those of OpenGL: Qt does not
	// tell the ones of the window system.
	QOffscreenSurface surface;
	surface.create();
	QOpenGLContext context;
	if (!surface.isValid() || !context.create() || !context.makeCurrent(&surface))
	{
		nlwarning("OpenGL information: can't create an OpenGL context");
		return;
	}

	QOpenGLFunctions *functions = context.functions();
	std::string strings[3];
	const GLenum names[3] = { GL_VENDOR, GL_RENDERER, GL_VERSION };
	for (int i = 0; i < 3; ++i)
	{
		const char *value = reinterpret_cast<const char *>(functions->glGetString(names[i]));
		if (value != nullptr)
			strings[i] = value;
	}

	std::vector<std::string> extensions;
	const QSet<QByteArray> contextExtensions = context.extensions();
	for (const QByteArray &extension : contextExtensions)
	{
		if (!extension.isEmpty())
			extensions.push_back(std::string(extension.constData(), (size_t)extension.size()));
	}

	context.doneCurrent();

	Hardware.setOpenGLInfo(strings[0], strings[1], strings[2], extensions);
}
