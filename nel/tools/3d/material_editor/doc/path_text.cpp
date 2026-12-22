/**
 * \file path_text.cpp
 * \brief A path as a message of the editor writes it, noted as a path.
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

#include "doc/path_text.h"

#include <QDir>
#include <QMutexLocker>

#include <algorithm>
#include <vector>

namespace NLMTLDOC {

namespace {

bool isSeparator(QChar c)
{
	return c == '/' || c == '\\';
}

/// A character as the lookup compares it: separators either way and the letter case ignored where the system's paths ignore it
QChar keyChar(QChar c)
{
#ifdef Q_OS_WIN
	return c == '/' ? QChar('\\') : c.toLower();
#else
	return c;
#endif
}

/// The length of a share's root ("server\share\") from where its server's name starts
int shareRootLength(const QString &path, int from)
{
	int i = from;
	while (i < path.size() && !isSeparator(path[i]))
		++i;
	if (i < path.size())
		++i;
	while (i < path.size() && !isSeparator(path[i]))
		++i;
	if (i < path.size())
		++i;
	return i;
}

/// The length of the root of a path ("C:\", "\\server\share\", "\\?\C:\", "/"), 0 for a relative one ("C:folder" included)
int rootLength(const QString &path)
{
	int prefix = 0;
	if (path.size() >= 4 && path[0] == '\\' && path[1] == '\\' && (path[2] == '?' || path[2] == '.') && path[3] == '\\')
	{
		prefix = 4;
		if (path.mid(4, 4).compare("UNC\\", Qt::CaseInsensitive) == 0)
			return shareRootLength(path, 8);
	}
	if (path.size() >= prefix + 3 && path[prefix].unicode() < 128 && path[prefix].isLetter() && path[prefix + 1] == ':' && isSeparator(path[prefix + 2]))
		return prefix + 3;
	if (prefix > 0)
		return 0;
	if (path.size() >= 2 && isSeparator(path[0]) && isSeparator(path[1]))
		return shareRootLength(path, 2);
	if (!path.isEmpty() && isSeparator(path[0]))
		return 1;
	return 0;
}

/// A path as the lookup compares it, without the separators that end it (a folder is the same with or without one)
QString keyOf(const QString &text)
{
	int length = text.size();
	const int root = rootLength(text);
	while (length > root && isSeparator(text[length - 1]))
		--length;
	QString key(length, Qt::Uninitialized);
	for (int i = 0; i < length; ++i)
		key[i] = keyChar(text[i]);
	return key;
}

quint32 startOf(QChar a, QChar b)
{
	return (quint32(a.unicode()) << 16) | b.unicode();
}

/// Whether the character at pos goes on with the name before it: a letter, a digit, a character names hold, a dot inside a
/// name ("door.max"; not the one that ends a sentence)
bool continuesName(const QString &text, int pos)
{
	if (pos >= text.size())
		return false;
	const QChar c = text[pos];
	if (c.isLetterOrNumber() || c == '_' || c == '-' || c == '~' || c == '$' || c == '#' || c == '@')
		return true;
	return c == '.' && pos + 1 < text.size() && (text[pos + 1].isLetterOrNumber() || text[pos + 1] == '_');
}

} // namespace

CNotedPaths::CNotedPaths(int maxPaths, int maxForms)
    : m_MaxPaths(maxPaths)
    , m_MaxForms(maxForms)
{
}

void CNotedPaths::notePath(const QString &path)
{
	const QString text = QDir::toNativeSeparators(path);
	// a relative path names no place, a root alone ("D:\") would be found at the start of every path on its drive
	const int root = rootLength(text);
	if (root == 0 || keyOf(text).size() <= root)
		return;
	QMutexLocker lock(&m_Mutex);
	add(text, text, false);
}

void CNotedPaths::noteForm(const QString &form, const QString &path)
{
	const QString native = QDir::toNativeSeparators(path);
	if (form == native)
	{
		notePath(native);
		return;
	}
	const int root = rootLength(native);
	if (root == 0 || keyOf(native).size() <= root)
		return;
	// a bare name (a file's name, an elided one) names no folder
	if (!form.contains('\\') && !form.contains('/'))
		return;
	QMutexLocker lock(&m_Mutex);
	add(form, native, true);
}

void CNotedPaths::forget()
{
	QMutexLocker lock(&m_Mutex);
	m_Entries.clear();
	m_Starts.clear();
	m_MaxLength = 0;
	m_PathOrder.clear();
	m_FormOrder.clear();
	m_PathCount = 0;
	m_FormCount = 0;
}

void CNotedPaths::add(const QString &text, const QString &path, bool form)
{
	const QString key = keyOf(text);
	if (key.size() < 2)
		return;
	QHash<QString, SEntry>::iterator it = m_Entries.find(key);
	if (it == m_Entries.end())
	{
		it = m_Entries.insert(key, SEntry());
		it->Form = form;
		++m_Starts[startOf(key[0], key[1])];
		m_MaxLength = std::max(m_MaxLength, (int)key.size());
		++(form ? m_FormCount : m_PathCount);
	}
	else if (it->Form != form)
	{
		--(it->Form ? m_FormCount : m_PathCount);
		++(form ? m_FormCount : m_PathCount);
	}
	it->Path = path;
	it->Form = form;
	it->Relative = form && rootLength(text) == 0;
	it->Stamp = ++m_Stamp;
	std::deque<std::pair<QString, quint64>> &order = form ? m_FormOrder : m_PathOrder;
	const int max = form ? m_MaxForms : m_MaxPaths;
	order.push_back(std::make_pair(key, it->Stamp));
	// the least recently noted go
	while ((form ? m_FormCount : m_PathCount) > max && !order.empty())
	{
		const std::pair<QString, quint64> oldest = order.front();
		order.pop_front();
		QHash<QString, SEntry>::const_iterator o = m_Entries.constFind(oldest.first);
		if (o != m_Entries.constEnd() && o->Stamp == oldest.second && o->Form == form)
			remove(oldest.first);
	}
	// a key noted again leaves its older stamps behind: the order is made again from the entries now and then
	if ((int)order.size() > 4 * max + 64)
	{
		std::vector<std::pair<quint64, QString>> live;
		for (QHash<QString, SEntry>::const_iterator e = m_Entries.constBegin(); e != m_Entries.constEnd(); ++e)
		{
			if (e->Form == form)
				live.push_back(std::make_pair(e->Stamp, e.key()));
		}
		std::sort(live.begin(), live.end());
		order.clear();
		for (const std::pair<quint64, QString> &l : live)
			order.push_back(std::make_pair(l.second, l.first));
	}
}

void CNotedPaths::remove(const QString &key)
{
	QHash<QString, SEntry>::iterator it = m_Entries.find(key);
	if (it == m_Entries.end())
		return;
	--(it->Form ? m_FormCount : m_PathCount);
	QHash<quint32, int>::iterator start = m_Starts.find(startOf(key[0], key[1]));
	if (start != m_Starts.end() && --start.value() <= 0)
		m_Starts.erase(start);
	m_Entries.erase(it);
}

bool CNotedPaths::match(const QString &text, int pos, SNotedMatch &match) const
{
	const int n = text.size();
	if (pos < 0 || pos + 1 >= n)
		return false;
	QMutexLocker lock(&m_Mutex);
	if (m_Entries.isEmpty() || !m_Starts.contains(startOf(keyChar(text[pos]), keyChar(text[pos + 1]))))
		return false;
	const int limit = std::min(n - pos, m_MaxLength);
	QString window(limit, Qt::Uninitialized);
	for (int i = 0; i < limit; ++i)
		window[i] = keyChar(text[pos + i]);
	// the longest first, only where a name ends
	for (int length = limit; length >= 2; --length)
	{
		if (continuesName(text, pos + length))
			continue;
		QHash<QString, SEntry>::const_iterator it = m_Entries.constFind(window.left(length));
		if (it == m_Entries.constEnd())
			continue;
		match.Length = length;
		match.Path = it->Path;
		match.Form = it->Form;
		match.Relative = it->Relative;
		return true;
	}
	return false;
}

int CNotedPaths::pathCount() const
{
	QMutexLocker lock(&m_Mutex);
	return m_PathCount;
}

int CNotedPaths::formCount() const
{
	QMutexLocker lock(&m_Mutex);
	return m_FormCount;
}

CNotedPaths &notedPaths()
{
	static CNotedPaths s_Noted;
	return s_Noted;
}

QString pathInText(const QString &path)
{
	const QString text = QDir::toNativeSeparators(path);
	notedPaths().notePath(text);
	return text;
}

QString shownPathForm(const QString &form, const QString &path)
{
	notedPaths().noteForm(form, path);
	return form;
}

QString pathInGraphics(const QString &path, const QString &graphics)
{
#ifdef Q_OS_WIN
	const Qt::CaseSensitivity spelling = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity spelling = Qt::CaseSensitive;
#endif
	const QString file = QDir::fromNativeSeparators(path);
	QString folder = QDir::fromNativeSeparators(graphics);
	if (!folder.isEmpty() && !folder.endsWith('/'))
		folder += '/';
	if (folder.isEmpty() || file.size() <= folder.size() || !file.startsWith(folder, spelling))
		return pathInText(path);
	return QDir::toNativeSeparators(file.mid(folder.size()));
}

void forgetNotedPaths()
{
	notedPaths().forget();
}

} // namespace NLMTLDOC
