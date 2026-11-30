/**
 * \file landscape.h
 * \brief The tile bank of the zones of a scene, found in the graphics folder as the Zone Painter finds it.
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

#ifndef NL_MATERIAL_EDITOR_DOC_LANDSCAPE_H
#define NL_MATERIAL_EDITOR_DOC_LANDSCAPE_H

#include <QString>
#include <QStringList>

#include <nel/3d/zone.h>

#include <vector>

namespace NL3D {
class CTileBank;
}

namespace NLMTLDOC {

/**
 * Where the tile bank of the zones of a scene is. The zone scenes of an ecosystem lie in
 * landscape/ligo/<ecosystem>/max of the graphics folder; the bank of the ecosystem is the source the
 * pipeline's smallbank and far bank are made from, landscape/_texture_tiles/<ecosystem>/<ecosystem>.bank, its
 * tile textures in the season folders landscape/_texture_tiles/<ecosystem>_sp, _su, _au and _wi beside it (the
 * rule of the Zone Painter's workspace discovery, zone_painter/workspace_discovery.cpp). Nothing of the
 * pipeline's outputs is read.
 */
struct SZoneBankPlace
{
	/// The ecosystem the file's folder names; empty when the file is not in landscape/ligo/<ecosystem>/max.
	QString Ecosystem;
	/// The bank file, empty when it is not found.
	QString Path;
	/// The folders of the tile textures of each season (those that exist), and of the displacement maps.
	QStringList TileFolders;
	QString DisplaceFolder;
	/// Why there is no bank: what was looked for and where, and the remedy.
	QString Problem;
};

/// The bank of a file of the graphics folder (both absolute, with '/').
SZoneBankPlace findZoneBank(const QString &graphics, const QString &file);

/// The season whose tile textures the view shows (the first of the pipeline's MultipleTilesPostfix).
const char *const ZoneSeason = "_sp";

/**
 * The bank of a place made for the view from its source, as the pipeline makes the smallbank and the tile
 * textures of a season from it: every tile texture named by the file of the season folder the tiles process
 * converts (the bank's name with the season postfix, looked up by name in the folder, as the game looks up the
 * converted textures), every displacement map by its file in the bank's folder, the absolute path cleared. The
 * micro-vegetation sets are not loaded (their shapes are an export of the micro-vegetation .max files). False
 * with the reason when the bank does not read; missing lists the textures not found.
 */
bool loadZoneBank(const SZoneBankPlace &place, NL3D::CTileBank &bank, QStringList &missing, QString &error);

/// Whether NeL's landscape takes the patches of a zone of id zoneId: the values CZone::build, CZone::compile and
/// CPatch::compile assert on (tile orders 2, 4, 8 or 16, the counts of tiles and tile colors, the bindings of the
/// edges and the patches and edges they name, the point lights of the tile light influences, none here). False with
/// what is wrong (patch numbers from 1).
bool checkZonePatches(const std::vector<NL3D::CPatchInfo> &patches, sint32 zoneId, QString &problem);

} // namespace NLMTLDOC

#endif // NL_MATERIAL_EDITOR_DOC_LANDSCAPE_H
