/**
 * \file path_text.h
 * \brief A path as a message of the editor writes it, noted as a path: the rule of the control endpoint for a session whose
 * content is untrusted finds it in a text by its exact spelling, without guessing where it ends.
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

#ifndef NL_MATERIAL_EDITOR_DOC_PATH_TEXT_H
#define NL_MATERIAL_EDITOR_DOC_PATH_TEXT_H

#include <QString>

#include <vector>

namespace NLMTLDOC {

/**
 * The path as a text of the editor shows it (native separators), and the same text noted as a path when it is absolute: every
 * message, tooltip and label that holds a path writes it through here. The text is the path and nothing else (no mark in it,
 * so a path copied from the window stays a path). Any thread.
 */
QString pathInText(const QString &path);

/// A form of a path the window draws (a path elided in its middle to a width), noted as pathInText notes a path, in a ring of
/// its own: the forms a label makes at every width never push the paths themselves out. Returns the form.
QString shownPathForm(const QString &form);

/// The absolute paths written through pathInText (the most recent MaxNotedPaths) and the forms of shownPathForm (the most
/// recent MaxNotedForms), as they were written, the longest first.
std::vector<QString> notedPaths();
const int MaxNotedPaths = 4096;
const int MaxNotedForms = 256;

} // namespace NLMTLDOC

#endif // NL_MATERIAL_EDITOR_DOC_PATH_TEXT_H
