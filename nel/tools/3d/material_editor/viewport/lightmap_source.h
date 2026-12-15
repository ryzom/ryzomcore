/**
 * \file lightmap_source.h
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

#ifndef NL_MATERIAL_EDITOR_LIGHTMAP_SOURCE_H
#define NL_MATERIAL_EDITOR_LIGHTMAP_SOURCE_H

#include <QString>
#include <QStringList>

#include <nel/3d/mesh_lightmapper.h>

#include <functional>
#include <memory>

namespace NLMTLDOC {
class ILightmapSceneSource;
}

class IEditorDocument;

/// The lightmap scene of a model as it is now.
struct SLightmapSource
{
	/// Null when the model gives none: Reason says why.
	std::shared_ptr<NLMTLDOC::ILightmapSceneSource> Source;
	QString Reason;
	/// Called on the thread of the window after a collection that held the shared shape build: what
	/// waited for it runs again (CSession::sharedBuildReleased). May be empty.
	std::function<void()> SharedBuildReleased;
};

/// The source of a document of the window (CDocumentBindingDocument: a .max scene, the lightmap scene a
/// glTF of the .max converter carries); none, with the reason, for another document.
SLightmapSource createLightmapSceneSource(IEditorDocument *document);

/// The lightmap settings the build gives a model: the options the shape process gives the lightmapper for the workspace
/// project that exports the model's folder (NLMTLDOC::shapeOptionsFor: ShapeExportOpt* of its process.py, as Export Scene
/// and Lightmaps gives them to shape_lightmapper).
struct SLightmapProjectSettings
{
	/// Every option is the project's: Options are those of the build. False: Problems say why, each with its remedy.
	bool Known = false;
	NL3D::CMeshLightmapper::COptions Options;
	/// The project exports the model with lighting (ShapeExportOptExportLighting): without, its export has no lightmaps.
	bool ExportLighting = true;
	/// The project ("continents/fyros"), its process.py, and the other projects that export the folder.
	QString Project;
	QString File;
	QStringList OtherProjects;
	QStringList Problems;
};

/// The settings of a document of the window, read now (its file in its project); not known, with why, for another document.
SLightmapProjectSettings lightmapProjectSettings(IEditorDocument *document);

#endif // NL_MATERIAL_EDITOR_LIGHTMAP_SOURCE_H
