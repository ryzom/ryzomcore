/**
 * \file lightmap_source.cpp
 * \brief The lightmap scene of an open model for the lightmap preview: the source its document
 * gives, or why there is none.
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

#include <QPointer>

#include "viewport/lightmap_source.h"
#include "ui/document_binding.h"

#include "doc/backend.h"
#include "doc/document.h"
#include "doc/session.h"

SLightmapSource createLightmapSceneSource(IEditorDocument *document)
{
	SLightmapSource result;
	CDocumentBindingDocument *bound = dynamic_cast<CDocumentBindingDocument *>(document);
	NLMTLDOC::CDocument *model = bound ? bound->document() : nullptr;
	if (!model)
	{
		result.Reason = "This model gives no lightmap scene (it is not a model file the editor loaded).";
		return result;
	}
	QString reason;
	std::unique_ptr<NLMTLDOC::ILightmapSceneSource> source = model->lightmapSceneSource(reason);
	if (!source)
	{
		result.Reason = reason;
		return result;
	}
	result.Source.reset(source.release());
	QPointer<NLMTLDOC::CSession> session(bound->docSession());
	result.SharedBuildReleased = [session]() {
		if (session)
			session->sharedBuildReleased();
	};
	return result;
}
