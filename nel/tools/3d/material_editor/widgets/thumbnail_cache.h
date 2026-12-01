/**
 * \file thumbnail_cache.h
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

#ifndef MTLED_THUMBNAIL_CACHE_H
#define MTLED_THUMBNAIL_CACHE_H

#include <QImage>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QString>

namespace NLMTLUI {

/// The thumbnail of one texture file
struct SThumbnail
{
	/// The thumbnail, 8 bit RGBA with straight alpha (not multiplied into the color), at most the thumbnail size on its
	/// long side with the aspect of the source (a source smaller than that is not enlarged). The color and the alpha
	/// are resampled apart, as NeL builds the mipmaps of a texture, so the color under transparent texels is the
	/// stored one. A texture without an alpha channel is opaque. A grey picture of 8 bits is read as NeL reads it for
	/// a material, as an alpha texture: its grey is the alpha, and its color is black, as the OpenGL and Direct3D
	/// drivers draw such a texture. For a file that could not be read, the image of a broken thumbnail.
	QImage Image;
	/// The file stores an alpha channel: a TGA or PNG of 32 bits, a PNG of grey and alpha, a PNG with a transparency
	/// chunk, a grey TGA, PNG or JPEG of 8 bits (its grey), a DDS of DXT1 with alpha, DXT3 or DXT5. False for a TGA or
	/// PNG of 24 or 16 bits, a color JPEG and a DXT1 without alpha.
	bool HasAlpha = false;
	/// The file stores color channels: false for a grey picture of 8 bits, which holds an alpha channel only
	bool HasColor = true;
	/// The file could not be read as an image; Error says why
	bool Broken = false;
	QString Error;
	/// The thumbnail came from the cache file and the source was not decoded
	bool FromCache = false;
	/// The size of the source image in pixels; empty when it is not known (a broken file)
	QSize SourceSize;
};

/// Makes the thumbnails of texture files and keeps them in a cache of PNG files, as the 2016 texture browser did.
///
///  - The cache is a folder the application names (the per-user NeL application directory plus `cache/thumbnails/`).
///    A thumbnail is the file `<SHA-1 of the absolute path>.png` in it, RGBA with straight alpha. The size and the
///    modification time of the source file, the size of the thumbnail, the version of this format and whether the
///    source has an alpha channel and color channels are stored in the text chunks of the PNG and are checked every time a cache file is
///    used; a thumbnail that does not match (a file of an older version among them), or a cache file that cannot be
///    read, is made again and replaced. Cache files are written whole or not at all.
///  - A cache folder that cannot be created or written is reported once through cacheError() with the path, what
///    failed and the remedy. From then on thumbnails are made in memory only; no other location is tried. An empty
///    folder name means no cache, which is no error. One cache file that cannot be written (another program holds
///    it) is reported with its name, and the cache stays on for the others.
///  - Pictures are read with NLMISC::CBitmap::loadUntrusted(), so a corrupt file is refused instead of ending the
///    process. Compressed (DDS) and 8 bit pictures are converted to RGBA before they are resampled. A file that cannot
///    be read gets a broken thumbnail and the reason; broken thumbnails are not cached.
///
/// thumbnail() may be called from any number of threads at once. The application has a NeL context
/// (NLMISC::CApplicationContext) as every NeL tool has; the NeL path and file functions need it.
class CThumbnailCache : public QObject
{
	Q_OBJECT

public:
	static const int DefaultSize = 128;
	/// The largest width or height of a source picture that is read; more is refused as broken
	static const int MaxSourceSize = 8192;
	/// Version of the cache file format: bump it when the look of the thumbnails changes. 2: the color resampled apart
	/// from the alpha, and the alpha channel of the source recorded; 3: a grey picture read as an alpha texture, and
	/// the color channels of the source recorded.
	static const int FormatVersion = 3;

	explicit CThumbnailCache(const QString &cacheDirectory, int thumbnailSize = DefaultSize, QObject *parent = nullptr);

	QString cacheDirectory() const { return m_Directory; }
	int thumbnailSize() const { return m_Size; }
	/// \return false when there is no cache folder or it failed: the thumbnails are made in memory
	bool isCacheUsable() const;

	/// The key of a source file in the cache: the SHA-1 of its absolute path in lower case hexadecimal. The path is
	/// made absolute and clean (separators, `..`), and on Windows lower case, so that one file has one key.
	static QString cacheKey(const QString &sourceFile);
	/// The cache file of a source file
	QString cacheFilePath(const QString &sourceFile) const;

	/// Makes the thumbnail of a file: from the cache when it is up to date, else from the picture
	SThumbnail thumbnail(const QString &sourceFile);

	/// The picture of a broken thumbnail
	static QImage brokenImage(int size);

	/// A picture of 8 bit RGBA with straight alpha at most `size` pixels on its long side, with its aspect: the color
	/// channels and the alpha are resampled apart, so that the color under transparent texels is kept and the alpha
	/// does not darken the color. A picture that is not larger is copied as it is.
	static QImage resample(const QImage &picture, int size);
	/// The color channels of a thumbnail as stored, opaque (RGBX, the alpha taken away, not multiplied in)
	static QImage colorPicture(const QImage &thumbnail);
	/// The alpha channel of a thumbnail as a grey picture (8 bit grey: 0 transparent, 255 opaque)
	static QImage alphaPicture(const QImage &thumbnail);

signals:
	/// The cache folder is not usable (emitted once, possibly from a worker thread); thumbnails are made in memory only
	void cacheError(const QString &message);

private:
	enum TState
	{
		Unchecked,
		Ready,
		Disabled
	};

	bool prepareCache();
	void fail(const QString &message);
	SThumbnail generate(const QString &sourceFile) const;
	bool readCached(const QString &cacheFile, const QString &sourceSize, const QString &sourceTime, SThumbnail &result) const;
	void writeCached(const QString &cacheFile, const SThumbnail &thumbnail, const QString &sourceSize, const QString &sourceTime);

	QString m_Directory;
	int m_Size;
	mutable QMutex m_Mutex;
	TState m_State = Unchecked;
	bool m_ErrorReported = false;
};

} // namespace NLMTLUI

Q_DECLARE_METATYPE(NLMTLUI::SThumbnail)

#endif // MTLED_THUMBNAIL_CACHE_H
