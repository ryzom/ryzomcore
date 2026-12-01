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
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <algorithm>
#include <deque>

namespace NLMTLDOC {

namespace {

/// A ring of noted texts, the oldest first, and the same as a set
struct SRing
{
	std::deque<QString> Order;
	QSet<QString> Texts;

	void add(const QString &text, int max)
	{
		if (Texts.contains(text))
			return;
		Texts.insert(text);
		Order.push_back(text);
		while ((int)Order.size() > max)
		{
			Texts.remove(Order.front());
			Order.pop_front();
		}
	}
};

struct SNoted
{
	QMutex Mutex;
	SRing Paths;
	SRing Forms;
};

SNoted &noted()
{
	static SNoted s_Noted;
	return s_Noted;
}

} // namespace

QString pathInText(const QString &path)
{
	const QString text = QDir::toNativeSeparators(path);
	// a relative path names nothing outside the project by itself: only an absolute one is noted
	if (text.size() < 3 || !QDir::isAbsolutePath(QDir::fromNativeSeparators(text)))
		return text;
	SNoted &n = noted();
	QMutexLocker lock(&n.Mutex);
	n.Paths.add(text, MaxNotedPaths);
	return text;
}

QString shownPathForm(const QString &form)
{
	if (form.size() < 3)
		return form;
	SNoted &n = noted();
	QMutexLocker lock(&n.Mutex);
	n.Forms.add(form, MaxNotedForms);
	return form;
}

std::vector<QString> notedPaths()
{
	SNoted &n = noted();
	std::vector<QString> paths;
	{
		QMutexLocker lock(&n.Mutex);
		paths.assign(n.Paths.Order.begin(), n.Paths.Order.end());
		paths.insert(paths.end(), n.Forms.Order.begin(), n.Forms.Order.end());
	}
	std::stable_sort(paths.begin(), paths.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
	return paths;
}

} // namespace NLMTLDOC
