/**
 * \file landscape.cpp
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

#include "landscape.h"

#include <QDir>
#include <QFileInfo>

namespace NLMTLDOC {

SZoneBankPlace findZoneBank(const QString &graphics, const QString &file)
{
	SZoneBankPlace place;
	QString root = QDir::cleanPath(graphics);
	const QString path = QDir::cleanPath(file);
	const QString relative = path.startsWith(root + "/", Qt::CaseInsensitive) ? path.mid(root.size() + 1) : QString();
	const QStringList parts = relative.split('/');
	// landscape/ligo/<ecosystem>/max/<file>.max
	if (parts.size() != 5 || parts[0].compare("landscape", Qt::CaseInsensitive) != 0 || parts[1].compare("ligo", Qt::CaseInsensitive) != 0
	    || parts[3].compare("max", Qt::CaseInsensitive) != 0)
	{
		place.Problem = QString("The tile bank of its zones is not known: the zone scenes of an ecosystem lie in landscape/ligo/<ecosystem>/max of the "
		                        "graphics folder, whose ecosystem names the bank, and this file is not there. Open the zone from that folder.");
		return place;
	}
	place.Ecosystem = parts[2];
	const QString tiles = root + "/landscape/_texture_tiles/" + place.Ecosystem;
	const QString bank = tiles + "/" + place.Ecosystem + ".bank";
	if (!QFileInfo(bank).isFile())
	{
		place.Problem = QString("The tile bank of the ecosystem '%1' is not found: landscape/_texture_tiles/%1/%1.bank is not in the graphics folder. "
		                        "Update the graphics folder, or make the bank with the tile editor.")
		                    .arg(place.Ecosystem);
		return place;
	}
	place.Path = bank;
	const char *seasons[] = { "_sp", "_su", "_au", "_wi" };
	for (const char *season : seasons)
	{
		const QString folder = tiles + season;
		if (QFileInfo(folder).isDir())
			place.TileFolders << folder;
	}
	if (QFileInfo(tiles + "/displace").isDir())
		place.DisplaceFolder = tiles + "/displace";
	return place;
}

} // namespace NLMTLDOC
