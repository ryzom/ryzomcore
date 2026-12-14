/**
 * \file particle_preview.cpp
 * \brief The particle system the view draws of a particle system shape a file holds, with exactly the texture files the
 * project's path rules find.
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

#include "viewport/particle_preview.h"

#include <memory>

#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/texture_file.h>

#include "viewport/preview_material.h"

SParticlePreview buildParticlePreview(NL3D::IShape &source, const TParticleTextureResolver &resolve)
{
	SParticlePreview preview;
	NL3D::CParticleSystemShape *shape = dynamic_cast<NL3D::CParticleSystemShape *>(&source);
	if (!shape)
	{
		preview.Error = "the shape is no particle system";
		return preview;
	}
	// (the prototype of the shape made again holds the editor's textures, which NeL reads back for each instance)
	registerPreviewTextures();
	QString error;
	std::unique_ptr<NL3D::CParticleSystem> system(NLMTLDOC::instanciateParticleSystem(*shape, error));
	if (!system)
	{
		preview.Error = error;
		return preview;
	}
	NLMTLDOC::describeParticleSystem(*system, preview.Needs);
	NLMTLDOC::replaceParticleTextures(*system, [&preview, &resolve](NL3D::CTextureFile &file) -> NL3D::ITexture * {
		const std::string &name = file.getFileName();
		std::string path;
		QString message;
		NL3D::ITexture *replaced;
		if (!name.empty() && resolve(name, path, message))
		{
			replaced = new CPreviewTextureFile(path);
			const QString found = QString::fromUtf8(path.c_str());
			if (!preview.TextureFiles.contains(found))
				preview.TextureFiles << found;
		}
		else
		{
			replaced = new CPlaceholderTexture();
			const QString missing = QString::fromUtf8(name.c_str());
			if (!preview.MissingTextures.contains(missing))
			{
				preview.MissingTextures << missing;
				preview.MissingReasons << (name.empty() ? QString("a particle names no texture file") : message);
			}
		}
		// (the wrap, the filter and the format the particle set on it)
		(NL3D::ITexture &)*replaced = (NL3D::ITexture &)file;
		return replaced;
	});
	// drawn again when the camera comes nearer than its view distance, as when the game loads its instance group again
	system->setDestroyModelWhenOutOfRange(false);
	preview.Shape = NLMTLDOC::particleShapeFrom(*shape, *system);
	return preview;
}
