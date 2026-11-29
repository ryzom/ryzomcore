/**
 * \file script_runner.cpp
 * \brief --script: commands run on the main window without showing it, for the integration tests.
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

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QListView>
#include <QPixmap>
#include <QSplitter>
#include <QTextStream>
#include <QTimer>

#include "script_runner.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/model_list_model.h"

#include <cstdio>

CScriptRunner::CScriptRunner(CMainWindow *window, QObject *parent)
    : QObject(parent)
    , m_Window(window)
{
	m_Output = [](const QString &line) {
		fprintf(stdout, "%s\n", line.toUtf8().constData());
		fflush(stdout);
	};
	connect(m_Window, &CMainWindow::modelActivated, this, [this](const QString &path) { print("model-activated: " + path); });
	connect(m_Window, &CMainWindow::folderActivated, this, [this](const QString &path) { print("folder-activated: " + path); });
}

bool CScriptRunner::load(const QString &path, QString &error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		error = QString("Cannot read the script '%1': %2").arg(QDir::toNativeSeparators(path), file.errorString());
		return false;
	}
	m_Lines = QString::fromUtf8(file.readAll()).split('\n');
	return true;
}

void CScriptRunner::print(const QString &line)
{
	m_Output(line);
}

void CScriptRunner::start()
{
	m_Next = 0;
	QTimer::singleShot(0, this, &CScriptRunner::step);
}

void CScriptRunner::step()
{
	while (m_Next < m_Lines.size())
	{
		const QString command = m_Lines[m_Next++].trimmed();
		if (command.isEmpty() || command.startsWith('#'))
			continue;
		if (command == "quit")
		{
			print("ok: quit");
			emit finished(0);
			return;
		}
		QString error;
		if (!run(command, error))
		{
			print("error: " + command + ": " + error);
			emit finished(1);
			return;
		}
		print("ok: " + command);
		// one command per turn, so the window lays out and paints between them
		QTimer::singleShot(0, this, &CScriptRunner::step);
		return;
	}
	emit finished(0);
}

QString CScriptRunner::resolve(const QString &path) const
{
	if (QDir::isAbsolutePath(path) || m_Window->project().graphics().isEmpty())
		return path;
	return m_Window->project().graphics() + "/" + path;
}

bool CScriptRunner::run(const QString &command, QString &error)
{
	const int space = command.indexOf(' ');
	const QString name = space < 0 ? command : command.left(space);
	const QString argument = space < 0 ? QString() : command.mid(space + 1).trimmed();

	if (name == "open")
		return m_Window->openPath(resolve(argument), error);

	if (name == "select-model")
	{
		if (m_Window->selectModel(argument))
			return true;
		error = QString("no model '%1' in '%2'").arg(argument, m_Window->currentFolder());
		return false;
	}

	if (name == "resize")
	{
		const QStringList parts = argument.split(' ', Qt::SkipEmptyParts);
		bool okWidth = false, okHeight = false;
		const int width = parts.size() == 2 ? parts[0].toInt(&okWidth) : 0;
		const int height = parts.size() == 2 ? parts[1].toInt(&okHeight) : 0;
		if (!okWidth || !okHeight || width <= 0 || height <= 0)
		{
			error = "expected: resize <width> <height>";
			return false;
		}
		m_Window->resize(width, height);
		QApplication::processEvents();
		return true;
	}

	if (name == "expect-models")
	{
		bool ok = false;
		const int expected = argument.toInt(&ok);
		const int count = m_Window->modelList()->rowCount();
		if (!ok)
		{
			error = "expected: expect-models <count>";
			return false;
		}
		if (count != expected)
		{
			error = QString("%1 models listed in '%2'").arg(count).arg(m_Window->currentFolder());
			return false;
		}
		return true;
	}

	if (name == "list-models")
	{
		const CModelListModel *models = m_Window->modelList();
		for (int row = 0; row < models->rowCount(); ++row)
		{
			const QString path = models->pathAt(row);
			const char *states[] = { "clean", "dirty", "failed" };
			print(QString("model: %1 %2").arg(QFileInfo(path).fileName(), states[models->fileState(path)]));
		}
		return true;
	}

	if (name == "layout")
	{
		const QSplitter *splitters[] = { m_Window->columnsSplitter(), m_Window->leftSplitter(), m_Window->centreSplitter() };
		for (const QSplitter *splitter : splitters)
		{
			QStringList sizes;
			for (int size : splitter->sizes())
				sizes.append(QString::number(size));
			print(QString("layout: %1 %2").arg(splitter->objectName(), sizes.join(' ')));
		}
		print(QString("window: %1 %2 %3").arg(m_Window->width()).arg(m_Window->height()).arg(m_Window->devicePixelRatioF()));
		return true;
	}

	if (name == "grab")
	{
		const QString target = QFileInfo(argument).absoluteFilePath();
		if (m_Window->project().containsPath(target))
		{
			error = "the editor never writes into the graphics folder";
			return false;
		}
		if (!m_Window->grab().save(target, "PNG"))
		{
			error = QString("cannot write '%1'").arg(QDir::toNativeSeparators(target));
			return false;
		}
		return true;
	}

	error = "unknown command";
	return false;
}
