/**
 * \file particle_preview.h
 * \brief The particle system the view draws of a particle system shape a file holds, with exactly the texture files the
 * project's path rules find.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * NeL makes the system of an instance from the prototype its shape holds, and a texture file of a particle finds its file
 * by its name on the search paths of the process. The view makes the system once, replaces every texture file its
 * particles hold by the file the path rules of the project give (CPreviewTextureFile, the placeholder for a name they find
 * no file of), and makes the shape again from it: every instance NeL makes of that shape reads exactly those files. A
 * system NeL deletes once the camera is farther than its view distance (the spells of the game) is kept, so that it is
 * drawn again when the camera comes nearer: in the game its instance group is loaded again then.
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

#ifndef NL_MATERIAL_EDITOR_PARTICLE_PREVIEW_H
#define NL_MATERIAL_EDITOR_PARTICLE_PREVIEW_H

#include <nel/misc/types_nl.h>
#include <nel/misc/smart_ptr.h>

#include <functional>
#include <string>

#include <QString>
#include <QStringList>

#include "doc/particle_system.h"

namespace NL3D {
class IShape;
}

/// The particle system shape the view draws, what its system needs, and the texture files it reads.
struct SParticlePreview
{
	/// Null when its system does not read (Error says why).
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	QString Error;
	NLMTLDOC::SParticleNeeds Needs;
	/// The texture files it reads, absolute, each once.
	QStringList TextureFiles;
	/// The texture names the path rules find no file of, each once, and why (the rule's message), in the same order.
	QStringList MissingTextures;
	QStringList MissingReasons;
};

/// The file of a texture name by the project's path rules: false with why there is none.
typedef std::function<bool(const std::string &name, std::string &path, QString &message)> TParticleTextureResolver;

/// The shape the view draws of a particle system shape (doc/particle_system.h: readParticleShape). The thread of the window.
SParticlePreview buildParticlePreview(NL3D::IShape &source, const TParticleTextureResolver &resolve);

#endif // NL_MATERIAL_EDITOR_PARTICLE_PREVIEW_H
