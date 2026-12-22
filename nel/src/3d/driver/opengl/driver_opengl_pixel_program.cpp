/** \file driver_opengl_pixel_program.cpp
 * OpenGL driver implementation for pixel program manipulation.
 *
 * \todo manage better the init/release system (if a throw occurs in the init, we must release correctly the driver)
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2000-2007  Nevrax Ltd.
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl.h"

#include "driver_opengl.h"
#include "nel/3d/index_buffer.h"
#include "nel/3d/pixel_program.h"
#include <algorithm>

// tmp
#include "nel/misc/file.h"

using namespace std;
using namespace NLMISC;
 
#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{
	
#ifdef NL_STATIC
#ifdef USE_OPENGLES
namespace NLDRIVERGLES {
#else
namespace NLDRIVERGL {
#endif
#endif

// ***************************************************************************

CPixelProgamDrvInfosGL::CPixelProgamDrvInfosGL (CDriverGL *drv, ItGPUPrgDrvInfoPtrList it) : IProgramDrvInfos (drv, it) 
{
	H_AUTO_OGL(CPixelProgamDrvInfosGL_CPixelProgamDrvInfosGL)

	m_Owner = drv;
	ID = 0;

#ifndef USE_OPENGLES
	// Extension must exist
	nlassert(drv->_Extensions.ARBFragmentProgram);

	if (drv->_Extensions.ARBFragmentProgram) // ARB implementation
	{
		nglGenProgramsARB(1, &ID);
	}
#endif
}

// ***************************************************************************

CPixelProgamDrvInfosGL::~CPixelProgamDrvInfosGL()
{
	H_AUTO_OGL(CPixelProgamDrvInfosGL_CPixelProgamDrvInfosGLDtor)
	CDriverGL::CContextScope scope(*m_Owner);
#ifndef USE_OPENGLES
	if (ID)
		nglDeleteProgramsARB(1, &ID);
#endif
}

// ***************************************************************************

bool CDriverGL::supportPixelProgram(CPixelProgram::TProfile profile) const
{
	H_AUTO_OGL(CPixelProgamDrvInfosGL_supportPixelProgram_profile);

	switch (profile)
	{
	case CPixelProgram::arbfp1:
		return _Extensions.ARBFragmentProgram;
	case CPixelProgram::fp40:
		return _Extensions.NVFragmentProgram2;
	default:
		break;
	}
	return false;
}

// ***************************************************************************

bool CDriverGL::activePixelProgram(CPixelProgram *program)
{
	H_AUTO_OGL(CDriverGL_activePixelProgram)

	if (_Extensions.ARBFragmentProgram)
	{
		return activeARBPixelProgram(program);
	}

	// a display without pixel programs refuses a program as one with no source of a profile it takes, and says it once
	if (program)
		compilePixelProgram(program);
	return false;
}

// ***************************************************************************

bool CDriverGL::compilePixelProgram(NL3D::CPixelProgram *program)
{
#ifndef USE_OPENGLES
	// Program setuped ?
	if (program->m_DrvInfo == nullptr)
	{
		if (program->m_CompileFailed)
			return false;

		// a source of a profile this display takes (setupPixelProgram builds the first)
		bool sourceTaken = false;
		for (uint i = 0; i < program->getSourceNb(); ++i)
			sourceTaken = sourceTaken || supportPixelProgram(program->getSource(i)->Profile);
		if (!sourceTaken)
		{
			IProgram::TProfile taken[2];
			uint count = 0;
			if (supportPixelProgram(CPixelProgram::arbfp1))
				taken[count++] = CPixelProgram::arbfp1;
			if (supportPixelProgram(CPixelProgram::fp40))
				taken[count++] = CPixelProgram::fp40;
			setNoSourceTaken(program, PixelProgram, taken, count);
			return false;
		}

		glDisable(GL_FRAGMENT_PROGRAM_ARB);
		_PixelProgramEnabled = false;

		// Insert into driver list. (so it is deleted when driver is deleted).
		ItGPUPrgDrvInfoPtrList it = _GPUPrgDrvInfos.insert(_GPUPrgDrvInfos.end(), (NL3D::IProgramDrvInfos*)nullptr);

		// Create a driver info
		CPixelProgamDrvInfosGL *drvInfo;
		*it = drvInfo = new CPixelProgamDrvInfosGL(this, it);
		// Set the pointer
		program->m_DrvInfo = drvInfo;

		if (!setupPixelProgram(program, drvInfo->ID))
		{
			delete drvInfo;
			program->m_DrvInfo = nullptr;
			//_GPUPrgDrvInfos.erase(it); // not needed as ~IProgramDrvInfos() already does it
			setCompileFailed(program);
			return false;
		}
	}

	return true;
#else
	return false;
#endif
}

// ***************************************************************************

bool CDriverGL::activeARBPixelProgram(CPixelProgram *program)
{
	H_AUTO_OGL(CDriverGL_activeARBPixelProgram)

#ifndef USE_OPENGLES
	// Setup or unsetup ?
	if (program)
	{
		// Program setuped ? One that is refused leaves none active
		if (!CDriverGL::compilePixelProgram(program))
		{
			activeARBPixelProgram(nullptr);
			return false;
		}

		// Cast the driver info pointer
		CPixelProgamDrvInfosGL *drvInfo = safe_cast<CPixelProgamDrvInfosGL*>((IProgramDrvInfos*)program->m_DrvInfo);

		glEnable(GL_FRAGMENT_PROGRAM_ARB);
		_PixelProgramEnabled = true;
		nglBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, drvInfo->ID);
				
		_LastSetuppedPP = program;
	}
	else
	{		
		glDisable(GL_FRAGMENT_PROGRAM_ARB);
		_PixelProgramEnabled = false;
	}
	
	return true;
#else
	return false;
#endif
}

// ***************************************************************************

bool CDriverGL::setupPixelProgram(CPixelProgram *program, GLuint id/*, bool &specularWritten*/)
{
	H_AUTO_OGL(CDriverGL_setupARBPixelProgram);
	
#ifndef USE_OPENGLES
	CPixelProgamDrvInfosGL *drvInfo = static_cast<CPixelProgamDrvInfosGL *>((IProgramDrvInfos *)program->m_DrvInfo);

	// Find a supported pixel program profile
	IProgram::CSource *source = nullptr;
	for (uint i = 0; i < program->getSourceNb(); ++i)
	{
		if (supportPixelProgram(program->getSource(i)->Profile))
		{
			source = program->getSource(i);
			break;
		}
	}
	if (!source)
	{
		nlwarning("No supported source profile for pixel program");
		return false;
	}

	// Compile the program
	nglBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, id);
	glGetError();
	nglProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, source->SourceLen, source->SourcePtr);
	GLenum err = glGetError();
	if (err != GL_NO_ERROR)
	{
		// refused as a vertex program whose source does not build: one warning, which says where the error is and what
		// the context says of it, and compilePixelProgram releases the info and marks the program for this display
		std::string error;
		if (err == GL_INVALID_OPERATION)
		{
			GLint position = -1;
			glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &position);
			const GLubyte *errorMsg = glGetString(GL_PROGRAM_ERROR_STRING_ARB);
			if (position >= 0 && (size_t)position <= source->SourceLen)
			{
				// the line and the character of the position, from 1, and the text of that line
				uint line = 1;
				uint character = 1;
				size_t lineStart = 0;
				for (size_t k = 0; k < (size_t)position; ++k)
				{
					if (source->SourcePtr[k] == '\n')
					{
						++line;
						character = 1;
						lineStart = k + 1;
					}
					else
						++character;
				}
				size_t lineEnd = lineStart;
				while (lineEnd < source->SourceLen && source->SourcePtr[lineEnd] != '\n' && source->SourcePtr[lineEnd] != '\r')
					++lineEnd;
				error = NLMISC::toString("an error at line %u, character %u ('%s')", line, character,
				    std::string(source->SourcePtr + lineStart, lineEnd - lineStart).c_str());
			}
			else
				error = "an error";
			// what the context says, on the line of the warning
			std::string said = errorMsg ? (const char *)errorMsg : "";
			std::replace(said.begin(), said.end(), '\n', ' ');
			std::replace(said.begin(), said.end(), '\r', ' ');
			while (!said.empty() && said[said.size() - 1] == ' ')
				said.resize(said.size() - 1);
			if (!said.empty())
				error += ": " + said;
		}
		else
			error = NLMISC::toString("GL error 0x%x", (uint)err);
		nlwarning("OpenGL driver: the pixel program '%s' (%s) is not built, its source has %s", source->DisplayName.c_str(),
		    source->Profile == CPixelProgram::fp40 ? "fp40" : "arbfp1", error.c_str());
		return false;
	}

	// Set parameters for assembly programs
	drvInfo->ParamIndices = source->ParamIndices;

	// Build the feature info
	program->buildInfo(source);

	return true;
#else
	return false;
#endif
}

#ifdef NL_STATIC
} // NLDRIVERGL/ES
#endif

} // NL3D
