/**
 * \file panoply_variant.cpp
 * \brief One color variant of a texture as panoply_maker makes it: the masks it takes, the order the color
 * modifiers are applied in, the half size of the d4 folder and the file name of the variant.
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

#include <nel/misc/types_nl.h>

#include "panoply_variant.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>

namespace NLPANOPLY {

const char *DivideBy2Folder = "d4";

std::string maskFileName(const std::string &textureFileName, const std::string &maskExtension)
{
	const std::string name = NLMISC::CFile::getFilenameWithoutExtension(textureFileName);
	const std::string extension = NLMISC::toLowerAscii(NLMISC::CFile::getExtension(textureFileName));
	return name + "_" + maskExtension + "." + extension;
}

void prepareSource(NLMISC::CBitmap &source)
{
	if (source.PixelFormat != NLMISC::CBitmap::RGBA)
		source.convertToType(NLMISC::CBitmap::RGBA);
}

void prepareMask(NLMISC::CBitmap &mask)
{
	if (mask.PixelFormat != NLMISC::CBitmap::Luminance)
		mask.convertToType(NLMISC::CBitmap::Luminance);
}

void buildVariant(NLMISC::CBitmap &result, const NLMISC::CBitmap &source, const std::vector<const NLMISC::CBitmap *> &masks,
    const std::vector<const CColorModifier *> &modifiers, std::vector<float> *deltaHues)
{
	nlassert(masks.size() == modifiers.size());
	result = source;
	if (deltaHues)
		deltaHues->resize(masks.size());
	for (uint i = 0; i < masks.size(); ++i)
	{
		float deltaHue;
		modifiers[i]->convertBitmap(result, result, *masks[i], deltaHue);
		if (deltaHues)
			(*deltaHues)[i] = deltaHue;
	}
}

void divideBy2(NLMISC::CBitmap &variant)
{
	variant.resample((variant.getWidth() + 1) / 2, (variant.getHeight() + 1) / 2);
}

std::string variantName(const std::string &textureName, const std::string &separator, const std::vector<std::string> &colorIds)
{
	std::string name = textureName;
	for (uint i = 0; i < colorIds.size(); ++i)
		name += separator + colorIds[i];
	return name;
}

} // namespace NLPANOPLY

/* end of file */
