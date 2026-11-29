/**
 * \file file_lights.cpp
 * \brief The lights stored in an open model (the File set of the view's lighting): the interface a
 * document provides, and the provider of a document of the window.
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

#include "viewport/file_lights.h"
#include "ui/document_binding.h"

#include "doc/document.h"

#ifdef NL_MTLED_WITH_ASSIMP
#include "viewport/file_lights_assimp.h"
#endif
#ifdef NL_MTLED_WITH_MAX
#include "viewport/file_lights_max.h"
#endif

std::unique_ptr<IFileLights> createFileLights(IEditorDocument *document)
{
	CDocumentBindingDocument *bound = dynamic_cast<CDocumentBindingDocument *>(document);
	NLMTLDOC::CDocument *model = bound ? bound->document() : nullptr;
	if (!model || !model->isLoaded())
		return std::unique_ptr<IFileLights>();
	switch (model->kind())
	{
#ifdef NL_MTLED_WITH_MAX
	case NLMTLDOC::DocumentMax:
		return std::unique_ptr<IFileLights>(new CMaxFileLights(model));
#endif
#ifdef NL_MTLED_WITH_ASSIMP
	case NLMTLDOC::DocumentAssimp:
		return std::unique_ptr<IFileLights>(new CAssimpFileLights(model->path().toUtf8().constData()));
#endif
	default:
		return std::unique_ptr<IFileLights>();
	}
}
