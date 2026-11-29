/**
 * \file test_images.cpp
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

#include "test_images.h"

#include <algorithm>

#include <QFile>

#include <nel/misc/types_nl.h>

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>

namespace NLMTLTEST {

namespace {

bool writeBitmap(const QString &path, NLMISC::CBitmap &bitmap, bool png, uint32 depth)
{
	NLMISC::COFile file;
	if (!file.open(path.toUtf8().constData()))
		return false;
	const bool written = png ? bitmap.writePNG(file, depth) : bitmap.writeTGA(file, depth);
	file.close();
	return written;
}

void makeGradient(NLMISC::CBitmap &bitmap, int width, int height, int seed)
{
	bitmap.resize(width, height, NLMISC::CBitmap::RGBA);
	uint8 *pixels = bitmap.getPixels().getPtr();
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			uint8 *pixel = pixels + (y * width + x) * 4;
			pixel[0] = uint8((x * 255 / std::max(1, width - 1) + seed * 37) & 255);
			pixel[1] = uint8((y * 255 / std::max(1, height - 1) + seed * 91) & 255);
			pixel[2] = uint8(((x + y) * 255 / std::max(1, width + height - 2) + seed * 13) & 255);
			pixel[3] = 255;
		}
}

void makeGray(NLMISC::CBitmap &bitmap, int width, int height, int value)
{
	// the 8 bit format the writers know is the alpha one
	bitmap.resize(width, height, NLMISC::CBitmap::Alpha);
	uint8 *pixels = bitmap.getPixels().getPtr();
	for (int i = 0; i < width * height; ++i)
		pixels[i] = uint8(value);
}

} // namespace

bool writePng(const QString &path, int width, int height, int seed)
{
	NLMISC::CBitmap bitmap;
	makeGradient(bitmap, width, height, seed);
	return writeBitmap(path, bitmap, true, 32);
}

bool writeTga(const QString &path, int width, int height, int seed)
{
	NLMISC::CBitmap bitmap;
	makeGradient(bitmap, width, height, seed);
	return writeBitmap(path, bitmap, false, 32);
}

bool writeGrayPng(const QString &path, int width, int height, int value)
{
	NLMISC::CBitmap bitmap;
	makeGray(bitmap, width, height, value);
	return writeBitmap(path, bitmap, true, 8);
}

bool writeGrayTga(const QString &path, int width, int height, int value)
{
	NLMISC::CBitmap bitmap;
	makeGray(bitmap, width, height, value);
	return writeBitmap(path, bitmap, false, 8);
}

bool writeDxt1Dds(const QString &path, int width, int height, quint16 color565)
{
	QByteArray dds(4 + 124, 0);
	dds.replace(0, 4, "DDS ");
	auto put32 = [&dds](int pos, quint32 value) {
		for (int i = 0; i < 4; ++i)
			dds[pos + i] = char((value >> (8 * i)) & 255);
	};
	const int blocks = ((width + 3) / 4) * ((height + 3) / 4);
	put32(4, 124); // header size
	put32(4 + 1 * 4, 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000); // caps, height, width, pixel format, linear size
	put32(4 + 2 * 4, quint32(height));
	put32(4 + 3 * 4, quint32(width));
	put32(4 + 4 * 4, quint32(blocks * 8));
	put32(4 + 6 * 4, 1); // one level
	put32(4 + 18 * 4, 32); // size of the pixel format
	put32(4 + 19 * 4, 0x4); // it is a four character code
	dds.replace(4 + 20 * 4, 4, "DXT1");
	put32(4 + 26 * 4, 0x1000); // texture
	QByteArray data;
	for (int i = 0; i < blocks; ++i)
	{
		// both colours the same, every texel the first: one flat colour
		char block[8] = { char(color565 & 255), char(color565 >> 8), char(color565 & 255), char(color565 >> 8), 0, 0, 0, 0 };
		data.append(block, 8);
	}
	return writeBytes(path, dds + data);
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	return file.write(bytes) == bytes.size();
}

QByteArray readBytes(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return QByteArray();
	return file.readAll();
}

bool setModificationTime(const QString &path, const QDateTime &time)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadWrite))
		return false;
	return file.setFileTime(time, QFileDevice::FileModificationTime);
}

} // namespace NLMTLTEST
