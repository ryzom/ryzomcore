/**
 * \file model_formats.cpp
 * \brief Which files are models the editor opens.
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

#include "ui/model_formats.h"

QStringList modelFileExtensions()
{
	// provisional importer list (see the header): the common interchange formats
	static const QStringList s_Extensions = QStringList() << "max"
	                                                      << "3ds"
	                                                      << "ase"
	                                                      << "blend"
	                                                      << "dae"
	                                                      << "fbx"
	                                                      << "glb"
	                                                      << "gltf"
	                                                      << "lwo"
	                                                      << "obj"
	                                                      << "ply"
	                                                      << "stl"
	                                                      << "x";
	return s_Extensions;
}

QString materialSidecarSuffix()
{
	return QString(".materials.gltf");
}

bool isModelFileName(const QString &fileName)
{
	if (fileName.endsWith(materialSidecarSuffix(), Qt::CaseInsensitive))
		return false;
	const int dot = fileName.lastIndexOf('.');
	if (dot <= 0)
		return false;
	return modelFileExtensions().contains(fileName.mid(dot + 1).toLower());
}
