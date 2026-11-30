/**
 * \file panoply_variant.h
 * \brief One color variant of a texture as panoply_maker makes it: the masks it takes, the order the color
 * modifiers are applied in, the half size of the d4 folder and the file name of the variant.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * panoply_maker writes, for every texture of its input folder and every combination of the colors of the
 * masks the texture has, the texture colored by those masks. The material editor calculates the same
 * picture for one combination at a time; both go through these functions, so that the editor shows what
 * the build writes.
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

#ifndef NLPANOPLY_PANOPLY_VARIANT_H
#define NLPANOPLY_PANOPLY_VARIANT_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "color_modifier.h"

namespace NLMISC {
class CBitmap;
}

namespace NLPANOPLY {

/// The folder below the folder of the textures whose textures panoply_maker writes at half their size.
extern const char *DivideBy2Folder;

/// The file name of the mask of a texture for a mask extension, as panoply_maker looks it up in the folder
/// of the masks: "<name>_<mask extension>.<extension of the texture in lower case>".
std::string maskFileName(const std::string &textureFileName, const std::string &maskExtension);

/// A source texture as panoply_maker colors it (read with loadGrayscaleAsAlpha(false)): RGBA.
void prepareSource(NLMISC::CBitmap &source);
/// A mask as panoply_maker reads it (read with loadGrayscaleAsAlpha(false)): one channel, the luminance.
void prepareMask(NLMISC::CBitmap &mask);

/**
 * One variant of a texture: the source (prepareSource) with each color modifier applied through its mask
 * (prepareMask, the size of the source), in the order of the masks, each one on the result of the one
 * before (CColorModifier::convertBitmap, whose statistics are those of that result). Without masks the
 * variant is the source. deltaHues receives the hue shift each modifier applied, when it is not null.
 * masks and modifiers have the same count.
 */
void buildVariant(NLMISC::CBitmap &result, const NLMISC::CBitmap &source, const std::vector<const NLMISC::CBitmap *> &masks,
    const std::vector<const CColorModifier *> &modifiers, std::vector<float> *deltaHues);

/// A variant of a texture of the d4 folder as panoply_maker writes it: half its size, rounded up.
void divideBy2(NLMISC::CBitmap &variant);

/// The name panoply_maker gives a variant, without its extension: the name of the texture without its
/// extension, then for each mask the texture has, in the order of mask_extensions, the separator and the
/// color id.
std::string variantName(const std::string &textureName, const std::string &separator, const std::vector<std::string> &colorIds);

} // namespace NLPANOPLY

#endif // NLPANOPLY_PANOPLY_VARIANT_H

/* end of file */
