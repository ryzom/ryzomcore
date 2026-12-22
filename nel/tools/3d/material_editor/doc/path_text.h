/**
 * \file path_text.h
 * \brief A path as a message of the editor writes it, noted as a path: the rule of the control endpoint for a session whose
 * content is untrusted finds it in a text by its spelling, without guessing where it ends.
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

#include <QHash>
#include <QMutex>
#include <QString>

#include <deque>

namespace NLMTLDOC {

const int MaxNotedPaths = 4096;
const int MaxNotedForms = 256;

/// A noted path or form found at a place of a text (CNotedPaths::match).
struct SNotedMatch
{
	/// Its length in the text.
	int Length = 0;
	/// The absolute path it stands for, native separators: the path itself, or the path a form shows.
	QString Path;
	/// A form the window shows of the path (elided in its middle, or relative to the project or the current folder).
	bool Form = false;
	/// A form without a root: relative to the project (CProject::displayPath) or to the current folder.
	bool Relative = false;
};

/**
 * The paths the texts of the editor hold, noted as they are written, found again by their spelling (separators either way,
 * the letter case as the system compares paths). Only an absolute path longer than its root is noted (a drive or a share
 * alone names no place); a form of a path (elided, relative) is noted with the path it stands for, and only when it holds a
 * separator (a bare name names no folder). The paths noted least recently go first past MaxNotedPaths, the forms past
 * MaxNotedForms, each kept on its own so that the forms a label makes at every width never push the paths out. The lookup
 * structure is kept as paths are noted: a match costs a few hash lookups where a path may start. Any thread.
 */
class CNotedPaths
{
public:
	explicit CNotedPaths(int maxPaths = MaxNotedPaths, int maxForms = MaxNotedForms);

	/// Notes an absolute path (as a text shows it); a relative path or a root is not noted.
	void notePath(const QString &path);
	/// Notes a form of an absolute path; a form that is the path itself is noted as the path.
	void noteForm(const QString &form, const QString &path);
	/// Forgets every path and form (another project: the forms of its files mean other paths).
	void forget();

	/// The longest noted path or form at pos of text that ends where a name ends there (at the end of the text, a space, a
	/// separator, punctuation, a quote, markup: never inside a longer name, "D:\proj" is not in "D:\project2"); false when none.
	bool match(const QString &text, int pos, SNotedMatch &match) const;

	/// How many paths and forms are noted.
	int pathCount() const;
	int formCount() const;

private:
	struct SEntry
	{
		QString Path;
		bool Form = false;
		bool Relative = false;
		quint64 Stamp = 0;
	};

	void add(const QString &text, const QString &path, bool form);
	void remove(const QString &key);

	mutable QMutex m_Mutex;
	const int m_MaxPaths;
	const int m_MaxForms;
	/// By key (the text as the lookup compares it)
	QHash<QString, SEntry> m_Entries;
	/// The first two characters of the keys, with how many keys start with them: most places of a text are no start of one
	QHash<quint32, int> m_Starts;
	/// The longest key so far
	int m_MaxLength = 0;
	/// The keys as they were noted, the oldest first, each with the stamp of that noting (an older stamp is a key noted again
	/// since, skipped)
	std::deque<std::pair<QString, quint64>> m_PathOrder;
	std::deque<std::pair<QString, quint64>> m_FormOrder;
	int m_PathCount = 0;
	int m_FormCount = 0;
	quint64 m_Stamp = 0;
};

/// The paths and forms the window's texts hold, for the process.
CNotedPaths &notedPaths();

/**
 * The path as a text of the editor shows it (native separators), noted (notedPaths) when it is absolute and longer than its
 * root: every message, tooltip and label that holds a path writes it through here. The text is the path and nothing else (no
 * mark in it, so a path copied from the window stays a path). Any thread.
 */
QString pathInText(const QString &path);

/// A form the window shows of a path (elided in its middle to a width, or relative to the project or the current folder), noted
/// with the path it stands for (notedPaths). Returns the form.
QString shownPathForm(const QString &form, const QString &path);

/// The path of a file as pathInText shows it, from the graphics folder where the file lies in that ("sfx\buildings\fire.ps"), as the
/// messages about the textures of a material give theirs.
QString pathInGraphics(const QString &path, const QString &graphics);

/// Forgets the noted paths and forms (the project changed).
void forgetNotedPaths();

} // namespace NLMTLDOC

#endif // NL_MATERIAL_EDITOR_DOC_PATH_TEXT_H
