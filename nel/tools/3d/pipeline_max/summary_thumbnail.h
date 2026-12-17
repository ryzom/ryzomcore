/**
 * \file summary_thumbnail.h
 * \brief The thumbnail of a .max file, in the form the modelling program writes it
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The summary information stream of a .max file holds a picture of the scene (property 17,
 * PIDSI_THUMBNAIL): a clipboard value (VT_CF) of format CF_METAFILEPICT, whose metafile holds one
 * META_STRETCHDIB record of a 24-bit picture, rows from the bottom, 2834 pixels a metre, drawn at
 * its own size, and the end record. The width is 128 pixels, the height that of the view it was
 * taken from. The file dialogs and the system's views of files show it. A tool that has a view of
 * the scene writes a picture of its own in that form (setSummaryThumbnail); the others leave the
 * stream as it is. Most files of the graphics repository, saved under Wine, give the value a size
 * that counts its own type and size too: they are read as well, and written in the program's form.
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_SUMMARY_THUMBNAIL_H
#define PIPELINE_SUMMARY_THUMBNAIL_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

namespace PIPELINE {
namespace MAX {

/// The size of the thumbnail of a file that has none: the commonest in the files of the graphics
/// repository the modelling program wrote (128 x 115)
extern const uint DefaultThumbnailWidth;
extern const uint DefaultThumbnailHeight;

/// The size of the thumbnail of a summary information stream. False when it has none, or one of
/// another form than the program's (then why says which).
bool summaryThumbnailSize(const std::vector<uint8> &summary, uint &width, uint &height, std::string &why);

/// The picture of the thumbnail of a summary information stream, rows from the top, three bytes a
/// pixel (red, green, blue). False as summaryThumbnailSize.
bool summaryThumbnailPixels(const std::vector<uint8> &summary, uint &width, uint &height, std::vector<uint8> &rgb, std::string &why);

/// Put a picture (rows from the top, three bytes a pixel: red, green, blue) as the thumbnail of a
/// summary information stream, in the program's form: in place of the one it has (every other byte
/// of the stream as it was, the offsets after it moved), as a property added when it has none, and,
/// for an empty stream, in a stream of its own (the code page and the thumbnail). False with err,
/// and summary unchanged, when the stream is not a property set this function reads.
bool setSummaryThumbnail(std::vector<uint8> &summary, uint width, uint height, const std::vector<uint8> &rgb, std::string &err);

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_SUMMARY_THUMBNAIL_H */

/* end of file */
