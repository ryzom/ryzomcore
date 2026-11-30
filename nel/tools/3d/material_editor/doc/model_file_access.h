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
 * file in the folder of the model or below it, or elsewhere in the project's graphics folder once its path is
 * normalised. Refused: a network (UNC) path, a device path or name, an alternate data stream, and every path that
 * ends outside these folders (an absolute one, or one that leaves them through '..').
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
};

} // namespace NLMTLDOC

#endif // NL_MATERIAL_EDITOR_MODEL_FILE_ACCESS_H
