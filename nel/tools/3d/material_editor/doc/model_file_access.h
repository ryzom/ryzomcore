/**
 * \file model_file_access.h
 * \brief The files an import of a model may open besides the model file: the folder of the model and below it, the
 * project's graphics folder.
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

#ifndef NL_MATERIAL_EDITOR_MODEL_FILE_ACCESS_H
#define NL_MATERIAL_EDITOR_MODEL_FILE_ACCESS_H

// (mesh_utils.h holds smart pointers of shapes)
#include <nel/3d/shape.h>

#include "../../mesh_utils/mesh_utils.h"

#include <QString>

namespace NLMTLDOC {

/**
 * The rule for the files a model names itself (a glTF its buffers, an OBJ its material library, a format its parts),
 * which the import of assimp opens through it (CMeshUtilsSettings::FileAccess), in the load and in the probe child: a
 * file in the folder of the model or below it, or elsewhere in the project's graphics folder, where the system finds
 * it. The path is taken as the system takes it: doubled separators inside it are one (the importer's fallback for a
 * reference that is not where it says gives '<folder>/' + '/' + name), and on Windows the trailing dots and spaces of
 * a part are dropped. A file that exists is judged by its real location (QFileInfo::canonicalFilePath: short names,
 * links), one that does not by its path once '.' and '..' are resolved.
 *
 * Refused: a path that starts with two separators (a network share, a device namespace '\\.\' or '\\?\'), a part
 * whose name before its first dot is a device name (CON, NUL, COM1... with or without an extension, after the
 * trimming of the system), a part with a colon but the drive of an absolute path (a stream, a drive-relative path
 * 'C:name'), a part that names nothing once trimmed ('...'), and every path that ends outside these folders.
 */
class CModelFileAccess : public IMeshUtilsFileAccess
{
public:
	/// model: the model file; graphics: the project's graphics folder (empty: the folder of the model alone).
	CModelFileAccess(const QString &model, const QString &graphics);

	bool allowFile(const std::string &path, std::string &reason) const override;
	/// The rule for a path; false with the reason.
	bool allowed(const QString &path, QString &reason) const;

private:
	QString m_Folder;
	QString m_Graphics;
	/// The real locations of the two folders (empty for a folder that is not there).
	QString m_RealFolder;
	QString m_RealGraphics;
};

} // namespace NLMTLDOC

#endif // NL_MATERIAL_EDITOR_MODEL_FILE_ACCESS_H
