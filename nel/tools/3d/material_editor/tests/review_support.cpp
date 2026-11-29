/**
 * \file review_support.cpp
 * \brief The demo model of the review pictures and where the pictures go.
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

#include <QDir>
#include <QFileInfo>

#include "review_support.h"
#include "test_tree.h"
#include "ui/memory_document.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>

#include <algorithm>

QString reviewDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

void saveReview(const QImage &image, const QString &name)
{
	image.save(reviewDir() + "/" + name);
}

bool writeTestTexture(const QString &path, const QColor &a, const QColor &b, int size, int checks)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	NLMISC::CBitmap bitmap;
	bitmap.resize((uint32)size, (uint32)size, NLMISC::CBitmap::RGBA);
	NLMISC::CRGBA *pixels = (NLMISC::CRGBA *)&bitmap.getPixels()[0];
	const int check = std::max(1, size / checks);
	for (int y = 0; y < size; ++y)
	{
		for (int x = 0; x < size; ++x)
		{
			const QColor &c = (((x / check) + (y / check)) & 1) ? b : a;
			pixels[y * size + x] = NLMISC::CRGBA((uint8)c.red(), (uint8)c.green(), (uint8)c.blue(), 255);
		}
	}
	NLMISC::COFile file;
	if (!file.open(path.toUtf8().constData()))
		return false;
	bitmap.writeTGA(file, 32);
	return true;
}

CMemoryDocument *createReviewDocument(const CScratchDir &scratch, const QString &modelRelativePath)
{
	makeTestProject(scratch);
	const QString graphics = scratch.filePath("project/graphics");
	const QString textures = graphics + "/stuff/decors/_textures";
	writeTestTexture(textures + "/stone_wall.tga", QColor(150, 140, 125), QColor(110, 104, 96));
	writeTestTexture(textures + "/door_spring.tga", QColor(120, 90, 50), QColor(80, 120, 60));
	writeTestTexture(textures + "/door_winter.tga", QColor(200, 210, 230), QColor(150, 160, 190));
	const QString model = scratch.filePath("project/graphics/" + modelRelativePath);
	QDir().mkpath(QFileInfo(model).absolutePath());
	CMemoryDocument *document = createDemoDocument(model);
	QString error;
	document->setGraphicsFolder(graphics, QStringList() << "stuff/decors/_textures", error);
	return document;
}
