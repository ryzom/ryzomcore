/**
 * \file thumbnail_cache.cpp
 * \brief Thumbnails of texture files, with the PNG cache of the 2016 texture browser.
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

#include "widgets/thumbnail_cache.h"

#include <algorithm>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>
#include <QPainter>
#include <QSaveFile>
#include <QThread>

#include <nel/misc/types_nl.h>

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/sha1.h>

namespace NLMTLUI {

const int CThumbnailCache::DefaultSize = 128;
const int CThumbnailCache::MaxSourceSize = 8192;
const int CThumbnailCache::FormatVersion = 3;

namespace {

const char *const s_KeySize = "NL_ASSET_SIZE";
const char *const s_KeyModification = "NL_ASSET_MODIFICATION";
const char *const s_KeyThumbnailSize = "NL_THUMBNAIL_SIZE";
const char *const s_KeyVersion = "NL_THUMBNAIL_VERSION";
const char *const s_KeySourceSize = "NL_SOURCE_SIZE";
const char *const s_KeyAlpha = "NL_SOURCE_ALPHA";
const char *const s_KeyColor = "NL_SOURCE_COLOR";

/// Whether a picture NeL read stores an alpha channel, from its format before any conversion and the depth the reader
/// gave: a 24 bit TGA or PNG is read as RGBA too, with its alpha at 255
bool storesAlpha(NLMISC::CBitmap::TType format, uint8 depth)
{
	switch (format)
	{
	case NLMISC::CBitmap::RGBA:
		return depth == 32;
	case NLMISC::CBitmap::Alpha:
	case NLMISC::CBitmap::AlphaLuminance:
	case NLMISC::CBitmap::DXTC1Alpha:
	case NLMISC::CBitmap::DXTC3:
	case NLMISC::CBitmap::DXTC5:
		return true;
	default:
		// Luminance, and a DXTC1 whose header gives no alpha depth (the OpenGL drivers upload it as RGB)
		return false;
	}
}

SThumbnail brokenThumbnail(int size, const QString &error)
{
	SThumbnail result;
	result.Broken = true;
	result.Error = error;
	result.Image = CThumbnailCache::brokenImage(size);
	return result;
}

} // namespace

CThumbnailCache::CThumbnailCache(const QString &cacheDirectory, int thumbnailSize, QObject *parent)
    : QObject(parent)
    , m_Directory(cacheDirectory)
    , m_Size(thumbnailSize)
{
}

bool CThumbnailCache::isCacheUsable() const
{
	QMutexLocker lock(&m_Mutex);
	return m_State != Disabled && !m_Directory.isEmpty();
}

QString CThumbnailCache::cacheKey(const QString &sourceFile)
{
	QString path = QDir::cleanPath(QFileInfo(sourceFile).absoluteFilePath());
#ifdef Q_OS_WIN
	// the file system does not tell upper case from lower case
	path = path.toLower();
#endif
	const QByteArray utf8 = path.toUtf8();
	const NLMISC::CHashKey key = NLMISC::getSHA1(reinterpret_cast<const uint8 *>(utf8.constData()), uint32(utf8.size()));
	return QString::fromLatin1(key.toString().c_str()).toLower();
}

QString CThumbnailCache::cacheFilePath(const QString &sourceFile) const
{
	return QDir(m_Directory).filePath(cacheKey(sourceFile) + QStringLiteral(".png"));
}

QImage CThumbnailCache::brokenImage(int size)
{
	QImage image(size, size, QImage::Format_RGBA8888);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRectF box(size * 0.12, size * 0.12, size * 0.76, size * 0.76);
	painter.setPen(QPen(QColor(150, 150, 150), qMax(1.0, size / 64.0)));
	painter.setBrush(QColor(60, 60, 60, 200));
	painter.drawRoundedRect(box, size * 0.06, size * 0.06);
	painter.setPen(QPen(QColor(205, 60, 60), qMax(2.0, size / 24.0), Qt::SolidLine, Qt::RoundCap));
	const QRectF cross = box.adjusted(size * 0.16, size * 0.16, -size * 0.16, -size * 0.16);
	painter.drawLine(cross.topLeft(), cross.bottomRight());
	painter.drawLine(cross.topRight(), cross.bottomLeft());
	return image;
}

void CThumbnailCache::fail(const QString &message)
{
	{
		QMutexLocker lock(&m_Mutex);
		m_State = Disabled;
		if (m_ErrorReported)
			return;
		m_ErrorReported = true;
	}
	emit cacheError(message);
}

bool CThumbnailCache::prepareCache()
{
	QString problem;
	{
		QMutexLocker lock(&m_Mutex);
		if (m_State == Ready)
			return true;
		if (m_State == Disabled)
			return false;
		if (m_Directory.isEmpty())
		{
			// the application asked for no cache
			m_State = Disabled;
			return false;
		}
		const std::string directory = m_Directory.toUtf8().constData();
		// createDirectoryTree() reports false for a folder that exists already, so the test is whether the folder is
		// there and takes a new file
		NLMISC::CFile::createDirectoryTree(directory);
		if (!NLMISC::CFile::isDirectoryWritable(directory))
			problem = tr("The folder cannot be created or written.");
		else
		{
			m_State = Ready;
			return true;
		}
	}
	fail(tr("The thumbnail cache folder '%1' is not usable: %2 The thumbnails are made in memory only, and again at every start, until this is fixed. Make the folder writable.").arg(QDir::toNativeSeparators(m_Directory), problem));
	return false;
}

bool CThumbnailCache::readCached(const QString &cacheFile, const QString &sourceSize, const QString &sourceTime, SThumbnail &result) const
{
	if (!QFileInfo::exists(cacheFile))
		return false;
	QImage image;
	if (!image.load(cacheFile, "PNG") || image.isNull())
		return false;
	if (image.text(QString::fromLatin1(s_KeySize)) != sourceSize || image.text(QString::fromLatin1(s_KeyModification)) != sourceTime)
		return false;
	if (image.text(QString::fromLatin1(s_KeyThumbnailSize)) != QString::number(m_Size) || image.text(QString::fromLatin1(s_KeyVersion)) != QString::number(FormatVersion))
		return false;
	const QStringList dimensions = image.text(QString::fromLatin1(s_KeySourceSize)).split(QLatin1Char('x'));
	if (dimensions.size() != 2)
		return false;
	const QString alpha = image.text(QString::fromLatin1(s_KeyAlpha));
	if (alpha != QLatin1String("0") && alpha != QLatin1String("1"))
		return false;
	const QString color = image.text(QString::fromLatin1(s_KeyColor));
	if (color != QLatin1String("0") && color != QLatin1String("1"))
		return false;
	if (std::max(image.width(), image.height()) > m_Size)
		return false;

	result.Image = image.convertToFormat(QImage::Format_RGBA8888);
	result.HasAlpha = alpha == QLatin1String("1");
	result.HasColor = color == QLatin1String("1");
	result.Broken = false;
	result.FromCache = true;
	result.SourceSize = QSize(dimensions[0].toInt(), dimensions[1].toInt());
	return true;
}

void CThumbnailCache::writeCached(const QString &cacheFile, const SThumbnail &thumbnail, const QString &sourceSize, const QString &sourceTime)
{
	QImage image = thumbnail.Image;
	image.setText(QString::fromLatin1(s_KeySize), sourceSize);
	image.setText(QString::fromLatin1(s_KeyModification), sourceTime);
	image.setText(QString::fromLatin1(s_KeyThumbnailSize), QString::number(m_Size));
	image.setText(QString::fromLatin1(s_KeyVersion), QString::number(FormatVersion));
	image.setText(QString::fromLatin1(s_KeySourceSize), QStringLiteral("%1x%2").arg(thumbnail.SourceSize.width()).arg(thumbnail.SourceSize.height()));
	image.setText(QString::fromLatin1(s_KeyAlpha), thumbnail.HasAlpha ? QStringLiteral("1") : QStringLiteral("0"));
	image.setText(QString::fromLatin1(s_KeyColor), thumbnail.HasColor ? QStringLiteral("1") : QStringLiteral("0"));

	// whole or not at all: the file appears under its name when it is complete. A scanner or an indexer may hold the
	// new file for a moment, so a failed write is tried again a few times before it counts.
	QString problem;
	for (int attempt = 0; attempt < 3; ++attempt)
	{
		problem.clear();
		QSaveFile file(cacheFile);
		if (!file.open(QIODevice::WriteOnly))
			problem = file.errorString();
		else if (!image.save(&file, "PNG"))
		{
			file.cancelWriting();
			problem = tr("the image could not be encoded");
		}
		else if (!file.commit())
		{
			problem = file.errorString();
			// another thread may have made the same thumbnail at the same moment and replaced the file first
			SThumbnail other;
			if (readCached(cacheFile, sourceSize, sourceTime, other))
				problem.clear();
		}
		if (problem.isEmpty())
			return;
		QThread::msleep(25);
	}
	// One file held by another program says nothing of the others: the cache stays on, the file is named
	emit cacheError(tr("The thumbnail cache file '%1' cannot be written: %2. This thumbnail is made again when it is shown next; "
	                   "if the file stays locked, close the program that holds it.")
	        .arg(QDir::toNativeSeparators(cacheFile), problem));
}

SThumbnail CThumbnailCache::generate(const QString &sourceFile) const
{
	NLMISC::CIFile stream;
	if (!stream.open(sourceFile.toUtf8().constData()))
		return brokenThumbnail(m_Size, tr("The file cannot be opened."));

	NLMISC::CBitmap bitmap;
	// a grey picture as a material gets it: the texture of a NeL Material (CTextureFile, the view's textures) keeps
	// the default of CBitmap, which reads a grey picture of 8 bits as an alpha texture
	bitmap.loadGrayscaleAsAlpha(true);
	uint8 depth = 0;
	if (!bitmap.loadUntrusted(stream, MaxSourceSize, 0, &depth))
		return brokenThumbnail(m_Size, tr("The file cannot be read as a tga, png, dds or jpg picture: it is damaged, cut short, of another format, or larger than %1 pixels. The log has the details.").arg(MaxSourceSize));
	const bool hasAlpha = storesAlpha(bitmap.getPixelFormat(), depth);
	const bool hasColor = bitmap.getPixelFormat() != NLMISC::CBitmap::Alpha;

	// the compressed and the 8 bit formats are turned into RGBA before anything else is done to them
	if (!bitmap.convertToType(NLMISC::CBitmap::RGBA))
		return brokenThumbnail(m_Size, tr("The pixel format of the picture is not supported."));
	const int width = int(bitmap.getWidth());
	const int height = int(bitmap.getHeight());
	if (width <= 0 || height <= 0 || bitmap.getPixels().size() < size_t(width) * size_t(height) * 4)
		return brokenThumbnail(m_Size, tr("The picture is empty."));
	if (!hasColor)
	{
		// an alpha texture has no color: the OpenGL driver uploads it as GL_ALPHA8 and Direct3D as D3DFMT_A8, whose
		// color reads black (CBitmap's conversion made it white)
		uint8 *pixels = bitmap.getPixels().getPtr();
		for (size_t i = 0; i < size_t(width) * size_t(height); ++i)
			pixels[i * 4 + 0] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = 0;
	}

	// NeL keeps the pixels as the bytes red, green, blue, alpha
	const QImage view(bitmap.getPixels().getPtr(), width, height, width * 4, QImage::Format_RGBA8888);
	SThumbnail result;
	result.SourceSize = QSize(width, height);
	result.HasAlpha = hasAlpha;
	result.HasColor = hasColor;
	// a picture without an alpha channel is opaque, whatever its reader left there (the fourth color of a DXT1 block)
	result.Image = resample(hasAlpha ? view : colorPicture(view), m_Size).convertToFormat(QImage::Format_RGBA8888);
	return result;
}

QImage CThumbnailCache::resample(const QImage &picture, int size)
{
	const QImage rgba = picture.convertToFormat(QImage::Format_RGBA8888);
	if (std::max(rgba.width(), rgba.height()) <= size)
		return rgba.copy();
	// each part scaled as an opaque picture: smooth scaling weights the color by the alpha otherwise, which loses the
	// color where the alpha is low
	const QImage color = colorPicture(rgba).scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBX8888);
	const QImage alpha = alphaPicture(rgba).scaled(color.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBX8888);
	QImage result(color.size(), QImage::Format_RGBA8888);
	for (int y = 0; y < result.height(); ++y)
	{
		const uchar *c = color.constScanLine(y);
		const uchar *a = alpha.constScanLine(y);
		uchar *out = result.scanLine(y);
		for (int x = 0; x < result.width(); ++x)
		{
			out[x * 4 + 0] = c[x * 4 + 0];
			out[x * 4 + 1] = c[x * 4 + 1];
			out[x * 4 + 2] = c[x * 4 + 2];
			// the grey of the scaled alpha, in its red channel
			out[x * 4 + 3] = a[x * 4 + 0];
		}
	}
	return result;
}

QImage CThumbnailCache::colorPicture(const QImage &thumbnail)
{
	// the conversion may give the same pixels back: the first write copies them
	QImage color = thumbnail.convertToFormat(QImage::Format_RGBA8888);
	for (int y = 0; y < color.height(); ++y)
	{
		uchar *line = color.scanLine(y);
		for (int x = 0; x < color.width(); ++x)
			line[x * 4 + 3] = 255;
	}
	color.reinterpretAsFormat(QImage::Format_RGBX8888);
	return color;
}

QImage CThumbnailCache::alphaPicture(const QImage &thumbnail)
{
	const QImage rgba = thumbnail.convertToFormat(QImage::Format_RGBA8888);
	QImage alpha(rgba.size(), QImage::Format_Grayscale8);
	for (int y = 0; y < rgba.height(); ++y)
	{
		const uchar *in = rgba.constScanLine(y);
		uchar *out = alpha.scanLine(y);
		for (int x = 0; x < rgba.width(); ++x)
			out[x] = in[x * 4 + 3];
	}
	return alpha;
}

SThumbnail CThumbnailCache::thumbnail(const QString &sourceFile)
{
	const QFileInfo info(sourceFile);
	if (!info.isFile())
		return brokenThumbnail(m_Size, tr("The file does not exist."));

	// what the source is now, taken before it is read: a file that changes meanwhile does not match next time
	const QString sourceSize = QString::number(info.size());
	const QString sourceTime = QString::number(info.lastModified().toSecsSinceEpoch());

	QString cacheFile;
	if (prepareCache())
	{
		cacheFile = cacheFilePath(sourceFile);
		SThumbnail cached;
		if (readCached(cacheFile, sourceSize, sourceTime, cached))
			return cached;
	}

	SThumbnail result = generate(sourceFile);
	if (!result.Broken && !cacheFile.isEmpty() && isCacheUsable())
		writeCached(cacheFile, result, sourceSize, sourceTime);
	return result;
}

} // namespace NLMTLUI
