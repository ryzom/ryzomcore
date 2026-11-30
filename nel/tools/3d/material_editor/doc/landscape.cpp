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
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>

#include <nel/misc/file.h>
#include <nel/3d/tile_bank.h>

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
		place.Problem = QString("a tile bank is found only for a scene in landscape/ligo/<ecosystem>/max of the graphics folder.");
		return place;
	}
	place.Ecosystem = parts[2];
	const QString tiles = root + "/landscape/_texture_tiles/" + place.Ecosystem;
	const QString bank = tiles + "/" + place.Ecosystem + ".bank";
	if (!QFileInfo(bank).isFile())
	{
		place.Problem = QString("the tile bank landscape/_texture_tiles/%1/%1.bank of the ecosystem '%1' is not in the graphics folder; update the "
		                        "graphics folder, or make the bank with the tile editor.")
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

bool loadZoneBank(const SZoneBankPlace &place, NL3D::CTileBank &bank, QStringList &missing, QString &error)
{
	missing.clear();
	if (place.Path.isEmpty())
	{
		error = place.Problem;
		return false;
	}
	try
	{
		NLMISC::CIFile f;
		if (!f.open(place.Path.toUtf8().constData()))
		{
			error = QString("The tile bank '%1' cannot be opened.").arg(place.Path);
			return false;
		}
		bank.clear();
		bank.serial(f);
		bank.computeXRef();
	}
	catch (const NLMISC::Exception &e)
	{
		error = QString("The tile bank '%1' cannot be read: %2.").arg(place.Path, QString::fromUtf8(e.what()));
		return false;
	}
	// the season folder by file name (the tiles process flattens it; the game looks the converted files up by name)
	const QString season = QString::fromLatin1(ZoneSeason);
	const QString tiles = QFileInfo(place.Path).absolutePath();
	QHash<QString, QString> byName;
	const QString seasonFolder = tiles + season;
	if (QFileInfo(seasonFolder).isDir())
	{
		QDirIterator it(seasonFolder, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			const QString file = it.next();
			const QString key = QFileInfo(file).fileName().toLower();
			if (!byName.contains(key))
				byName.insert(key, file);
		}
	}
	const NL3D::CTile::TBitmap types[] = { NL3D::CTile::diffuse, NL3D::CTile::additive, NL3D::CTile::alpha };
	for (int t = 0; t < bank.getTileCount(); ++t)
	{
		NL3D::CTile *tile = bank.getTile(t);
		if (!tile)
			continue;
		for (NL3D::CTile::TBitmap type : types)
		{
			const QString name = QString::fromUtf8(tile->getRelativeFileName(type).c_str()).replace('\\', '/');
			if (name.isEmpty())
				continue;
			const QFileInfo info(name);
			const QString stem = info.completeBaseName() + season;
			QString found;
			const char *extensions[] = { "png", "tga", "dds" };
			for (const char *ext : extensions)
			{
				const QString key = (stem + "." + ext).toLower();
				if (byName.contains(key))
				{
					found = byName.value(key);
					break;
				}
			}
			if (found.isEmpty())
			{
				if (!missing.contains(stem + "." + info.suffix()))
					missing << stem + "." + info.suffix();
				// the engine shows its own stand-in for a texture it does not find
				found = seasonFolder + "/" + stem + "." + info.suffix();
			}
			tile->setFileName(type, found.toUtf8().constData());
		}
	}
	for (uint d = 0; d < bank.getDisplacementMapCount(); ++d)
	{
		const QString name = QString::fromUtf8(bank.getDisplacementMap(d)).replace('\\', '/');
		if (name.isEmpty())
			continue;
		// only a file of the bank's folder is opened (the bank is data of the project)
		QString file = QDir::cleanPath(tiles + "/" + name);
		if (!file.startsWith(tiles + "/"))
			file = tiles + "/" + QFileInfo(name).fileName();
		if (!QFileInfo(file).isFile() && !missing.contains(name))
			missing << name;
		bank.setDisplacementMap(d, file.toUtf8().constData());
	}
	bank.setAbsPath("");
	return true;
}

bool checkZonePatches(const std::vector<NL3D::CPatchInfo> &patches, sint32 zoneId, QString &problem)
{
	for (size_t i = 0; i < patches.size(); ++i)
	{
		const NL3D::CPatchInfo &p = patches[i];
		const auto order = [](uint8 o) { return o == 2 || o == 4 || o == 8 || o == 16; };
		if (!order(p.OrderS) || !order(p.OrderT))
		{
			problem = QString("patch %1 has %2 x %3 tiles (2, 4, 8 or 16 each way)").arg(i + 1).arg(p.OrderS).arg(p.OrderT);
			return false;
		}
		if (p.Tiles.size() != (size_t)p.OrderS * p.OrderT || p.TileColors.size() != (size_t)(p.OrderS + 1) * (p.OrderT + 1))
		{
			problem = QString("patch %1 has %2 tiles and %3 tile colors for its %4 x %5 tiles")
			              .arg(i + 1)
			              .arg(p.Tiles.size())
			              .arg(p.TileColors.size())
			              .arg(p.OrderS)
			              .arg(p.OrderT);
			return false;
		}
		for (const NL3D::CTileLightInfluence &influence : p.TileLightInfluences)
		{
			for (uint l = 0; l < NL3D::CTileLightInfluence::NumLightPerCorner; ++l)
			{
				if (influence.Light[l] != 0xFF)
				{
					problem = QString("patch %1 names a point light the zone does not have").arg(i + 1);
					return false;
				}
			}
		}
		for (uint e = 0; e < 4; ++e)
		{
			const NL3D::CPatchInfo::CBindInfo &bind = p.BindEdges[e];
			if (bind.NPatchs != 0 && bind.NPatchs != 1 && bind.NPatchs != 2 && bind.NPatchs != 4 && bind.NPatchs != 5)
			{
				problem = QString("edge %1 of patch %2 binds %3 patches (0, 1, 2, 4 or 5)").arg(e + 1).arg(i + 1).arg(bind.NPatchs);
				return false;
			}
			const uint named = bind.NPatchs == 5 ? 1 : bind.NPatchs;
			for (uint k = 0; k < named && bind.ZoneId == zoneId; ++k)
			{
				if (bind.Next[k] >= patches.size() || bind.Edge[k] >= 4)
				{
					problem = QString("edge %1 of patch %2 binds to a patch or an edge the zone does not have").arg(e + 1).arg(i + 1);
					return false;
				}
			}
		}
	}
	return true;
}

} // namespace NLMTLDOC
