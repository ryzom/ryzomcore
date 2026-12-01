/**
 * \file gltf_files.h
 * \brief The files a glTF names besides itself (its buffers and images by a relative "uri"), and its buffers
 * named again for a copy of it under another name (Save As glTF).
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

#ifndef NLMTLDOC_GLTF_FILES_H
#define NLMTLDOC_GLTF_FILES_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <functional>
#include <string>
#include <vector>

namespace NLMTLDOC {

/// A buffer of a glTF that names a file by a relative "uri" (not a data URI, not an absolute one).
struct SGltfBufferFile
{
	/// Its index in "buffers".
	uint Index = 0;
	/// The relative path it names ('%20' and the like decoded), '/' separators as written.
	QString Path;
	/// The span of its "uri" string in the JSON text, the quotes included.
	size_t Begin = 0;
	size_t End = 0;
};

/// The buffers of the bytes of a glTF (a .gltf or a .glb) that name a file. False, with the reason, for bytes that
/// are not a glTF.
bool gltfBufferFiles(const std::string &bytes, std::vector<SGltfBufferFile> &buffers, std::string &error);
/// The relative paths the images of a glTF name.
QStringList gltfImageFiles(const std::string &bytes);
/// The bytes with the "uri" of each buffer of buffers replaced by the file name of the same place in names (every
/// other byte of the JSON as it was; a .glb with its JSON chunk written again).
bool renameGltfBufferFiles(const std::string &bytes, const std::vector<SGltfBufferFile> &buffers, const QStringList &names, std::string &out,
    std::string &error);
/// The file names a copy named stem gives its buffers: '<stem>.<suffix>' for one, '<stem>_<n>.<suffix>' for several
/// (the suffix of each, "bin" when it has none).
QStringList copyBufferNames(const std::vector<SGltfBufferFile> &buffers, const QString &stem);

/// Writes a glTF at target (absolute) from its bytes, whose buffers name files relative to sourceFolder: each buffer
/// file is copied beside the target under the name copyBufferNames gives it, its "uri" written again, every other byte
/// as in bytes. allow decides which buffer files may be read (false with the reason). Everything is written beside its
/// place first, then put in place (the buffers, then the glTF) and read back. Refused, with nothing written: a target
/// or buffer file that is read-only, a sidecar beside the target ('<name>.nel.gltf', whose entries would override the
/// NeL data in the glTF), a buffer copy that would replace a file it is read from. written receives the files in
/// place, the glTF first.
bool writeGltfCopyFiles(const std::string &bytes, const QString &sourceFolder, const QString &target,
    const std::function<bool(const QString &file, QString &why)> &allow, QStringList &written, QString &error);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_GLTF_FILES_H */

/* end of file */
