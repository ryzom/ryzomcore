/**
 * \file review_support.h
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

#ifndef NL_MATERIAL_EDITOR_REVIEW_SUPPORT_H
#define NL_MATERIAL_EDITOR_REVIEW_SUPPORT_H

#include <QColor>
#include <QImage>
#include <QString>

class CMemoryDocument;
class CScratchDir;

/// The review folder of the build tree, made on first use.
QString reviewDir();
void saveReview(const QImage &image, const QString &name);

/// Writes a TGA picture of checks of two colours (a texture of the tests).
bool writeTestTexture(const QString &path, const QColor &a, const QColor &b, int size = 64, int checks = 8);

/// The test project in the scratch folder with the textures of the demo document, and the demo
/// document (createDemoDocument) of a model there, with the project's texture rules. The caller
/// owns the document.
CMemoryDocument *createReviewDocument(const CScratchDir &scratch, const QString &modelRelativePath);

#endif // NL_MATERIAL_EDITOR_REVIEW_SUPPORT_H
