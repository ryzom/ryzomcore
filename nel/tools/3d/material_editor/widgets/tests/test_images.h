/**
 * \file test_images.h
 * \brief Writes small image files of every kind the thumbnail cache has to read, for the tests.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#ifndef MTLED_TEST_IMAGES_H
#define MTLED_TEST_IMAGES_H

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QString>

namespace NLMTLTEST {

/// A 32 bit RGBA picture of a diagonal gradient; the seed shifts the colours so that files differ
bool writePng(const QString &path, int width, int height, int seed = 0);
bool writeTga(const QString &path, int width, int height, int seed = 0);
/// An 8 bit grey picture
bool writeGrayPng(const QString &path, int width, int height, int value);
bool writeGrayTga(const QString &path, int width, int height, int value);
/// A DXT1 compressed DDS picture that is one colour (RGB565)
bool writeDxt1Dds(const QString &path, int width, int height, quint16 color565);
/// A DXTC compressed DDS picture of one block repeated: "DXT1" (8 bytes a block), "DXT3" or "DXT5" (16 bytes).
/// alphaBits is the alpha bit depth of the header's pixel format, which marks a DXT1 that has alpha.
bool writeDxtDds(const QString &path, int width, int height, const char *fourCC, const QByteArray &block, quint32 alphaBits = 0);
/// A picture of 8 bit RGBA with straight alpha, written by NeL as a TGA or a PNG of 24 bits (the alpha left out)
/// or 32 bits
bool writeRgbaPicture(const QString &path, const QImage &image, bool png, int depth);
/// A PNG of 8 bit grey with an 8 bit alpha channel
bool writeGrayAlphaPng(const QString &path, int width, int height, int gray, int alpha);

bool writeBytes(const QString &path, const QByteArray &bytes);
QByteArray readBytes(const QString &path);
/// Sets the modification time of a file
bool setModificationTime(const QString &path, const QDateTime &time);

} // namespace NLMTLTEST

#endif // MTLED_TEST_IMAGES_H
