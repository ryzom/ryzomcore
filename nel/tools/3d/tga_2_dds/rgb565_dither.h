// Copyright (C) 2026 Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
// SPDX-License-Identifier: BSD-3-Clause
#ifndef NEL_TOOLS_RGB565_DITHER_H
#define NEL_TOOLS_RGB565_DITHER_H

#include <nel/misc/bitmap.h>

// cra-web/port's BoonStandard defaults, adapted to linear lightmaps and
// NeL's scaled DDS decode grid. Dithers each existing mip independently.
// Assumes the input colorspace is linear RGB: both error accumulation and
// distance evaluation use the stored values directly, with no gamma conversion.
void ditherRGB565(NLMISC::CBitmap &bitmap);

#endif
