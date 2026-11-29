/**
 * \file backend.cpp
 * \brief See backend.h.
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

#include "backend.h"

#include <QFileInfo>

#include <algorithm>
#include <string>
#include <vector>

#include "sidecar.h"

#ifdef NL_MTLED_WITH_MAX
#include "backend_max.h"
#endif
#ifdef NL_MTLED_WITH_ASSIMP
#include "backend_assimp.h"
#endif

namespace NLMTLDOC {

namespace {

#ifdef NL_MTLED_WITH_ASSIMP
const std::vector<std::string> &assimpExtensions()
{
	static std::vector<std::string> s_Extensions;
	static bool s_Read = false;
	if (!s_Read)
	{
		getImportExtensions(s_Extensions);
		s_Read = true;
	}
	return s_Extensions;
}
#endif

} // namespace

bool modelFileKind(const QString &path, TDocumentKind &kind)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	if (suffix == "max")
	{
		kind = DocumentMax;
		return true;
	}
	if (isSidecarFileName(toUtf8(path)))
		return false;
#ifdef NL_MTLED_WITH_ASSIMP
	const std::vector<std::string> &extensions = assimpExtensions();
	if (std::find(extensions.begin(), extensions.end(), toUtf8(suffix)) != extensions.end())
	{
		kind = DocumentAssimp;
		return true;
	}
#endif
	return false;
}

std::unique_ptr<IBackend> createBackend(const QString &path, QString *error)
{
	TDocumentKind kind;
	if (!modelFileKind(path, kind))
	{
		if (error)
			*error = QString("'%1' is not a model file: the editor opens .max files and the formats assimp reads.").arg(path);
		return std::unique_ptr<IBackend>();
	}
	if (kind == DocumentMax)
	{
#ifdef NL_MTLED_WITH_MAX
		return std::unique_ptr<IBackend>(new CMaxBackend());
#else
		if (error)
			*error = "This build of the editor reads no .max files (the .max library was not built).";
		return std::unique_ptr<IBackend>();
#endif
	}
#ifdef NL_MTLED_WITH_ASSIMP
	return std::unique_ptr<IBackend>(new CAssimpBackend());
#else
	if (error)
		*error = "This build of the editor has no assimp importer.";
	return std::unique_ptr<IBackend>();
#endif
}

} /* namespace NLMTLDOC */

/* end of file */
