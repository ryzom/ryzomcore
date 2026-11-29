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

#include <QElapsedTimer>
#include <QUndoStack>

#include "script_runner.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/memory_document.h"
#include "ui/model_list_model.h"
#include "ui/session_controller.h"
#include "widgets/rollout.h"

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
	if (CSessionController *controller = m_Window->controller())
	{
		connect(controller->session(), &IDocumentSession::loadFinished, this, [this](const QString &path) { print("document-ready: " + path); });
		connect(controller->session(), &IDocumentSession::loadFailed, this,
		    [this](const QString &path, const QString &reason) { print("document-failed: " + path + ": " + reason); });
	}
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
			const char *states[] = { "clean", "dirty", "failed", "loading" };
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

	CSessionController *controller = m_Window->controller();
	const QStringList documentCommands = QStringList() << "demo-model"
	                                                   << "wait-loaded"
	                                                   << "select-material"
	                                                   << "expect-material"
	                                                   << "edit"
	                                                   << "undo"
	                                                   << "redo"
	                                                   << "save"
	                                                   << "expect-dirty"
	                                                   << "open-rollouts";
	if (documentCommands.contains(name) && !controller)
	{
		error = "the window has no session of models";
		return false;
	}

	if (name == "demo-model")
	{
		CMemorySession *memory = qobject_cast<CMemorySession *>(controller->session());
		if (!memory)
		{
			error = "the session is not the memory session";
			return false;
		}
		const QString path = QDir::cleanPath(QFileInfo(resolve(argument)).absoluteFilePath());
		CMemoryDocument *document = createDemoDocument(path);
		if (!m_Window->project().graphics().isEmpty())
		{
			QString graphicsError;
			document->setGraphicsFolder(m_Window->project().graphics(), QStringList(), graphicsError);
		}
		memory->addDocument(document);
		return true;
	}

	if (name == "wait-loaded")
	{
		QElapsedTimer timer;
		timer.start();
		const QString wanted = QDir::cleanPath(m_Window->currentModel());
		while (timer.elapsed() < 60000)
		{
			IEditorDocument *active = controller->activeDocument();
			if (active && QDir::cleanPath(active->path()).compare(wanted, Qt::CaseInsensitive) == 0)
				return true;
			if (m_Window->modelList()->fileState(wanted) == ModelFailed)
			{
				error = "the model failed to open: " + m_Window->modelList()->fileDetail(wanted);
				return false;
			}
			QApplication::processEvents(QEventLoop::AllEvents, 20);
		}
		error = "the model did not open within a minute";
		return false;
	}

	IEditorDocument *active = controller->activeDocument();
	if (!active)
	{
		error = "no model is shown";
		return false;
	}

	if (name == "select-material")
	{
		const TMaterialId id = controller->findMaterial(argument);
		if (id == 0 || !controller->selectMaterial(id))
		{
			error = QString("no material '%1' in the shown model").arg(argument);
			return false;
		}
		return true;
	}

	if (name == "expect-material")
	{
		SMaterialEntry entry;
		if (!active->materials()->entry(controller->editedMaterial(), entry) || entry.Name != argument)
		{
			error = QString("the Material panel shows '%1'").arg(entry.Name);
			return false;
		}
		return true;
	}

	if (name == "edit")
	{
		const QStringList parts = argument.split(' ', Qt::SkipEmptyParts);
		NLMTL::TParamId param;
		if (parts.size() != 2 || !NLMTL::findParam(parts[0].toUtf8().constData(), param))
		{
			error = "expected: edit <parameter name> <value>";
			return false;
		}
		IMaterialEditTarget *target = active->materials()->editTarget(controller->editedMaterial());
		if (!target)
		{
			error = "no material is selected";
			return false;
		}
		NLMTL::CParamValue value;
		bool ok = true;
		switch (NLMTL::valueTypeOf(NLMTL::paramInfo(param).Type))
		{
		case NLMTL::CParamValue::TypeBool:
			value = NLMTL::CParamValue::fromBool(parts[1] == "true" || parts[1] == "1");
			break;
		case NLMTL::CParamValue::TypeInt:
			value = NLMTL::CParamValue::fromInt(parts[1].toInt(&ok));
			break;
		case NLMTL::CParamValue::TypeFloat:
			value = NLMTL::CParamValue::fromFloat(parts[1].toFloat(&ok));
			break;
		case NLMTL::CParamValue::TypeColor: {
			const QStringList rgb = parts[1].split(',');
			ok = rgb.size() == 3;
			if (ok)
				value = NLMTL::CParamValue::fromColor(NLMTL::CColorF(rgb[0].toFloat(), rgb[1].toFloat(), rgb[2].toFloat()));
			break;
		}
		default:
			ok = false;
			break;
		}
		if (!ok)
		{
			error = "the value does not fit the parameter";
			return false;
		}
		target->requestEdit(NLMTL::CParamKey(param), value, SInteraction::single());
		return true;
	}

	if (name == "undo" || name == "redo")
	{
		QUndoStack *stack = active->undoStack();
		if (name == "undo" ? !stack->canUndo() : !stack->canRedo())
		{
			error = "nothing to " + name;
			return false;
		}
		if (name == "undo")
			stack->undo();
		else
			stack->redo();
		return true;
	}

	if (name == "save")
		return controller->saveActive(error);

	if (name == "expect-dirty")
	{
		const bool expected = argument == "yes";
		if (active->isDirty() != expected)
		{
			error = active->isDirty() ? "the model has unsaved edits" : "the model has no unsaved edits";
			return false;
		}
		return true;
	}

	if (name == "open-rollouts")
	{
		NLMTLUI::CRolloutStack *stack = m_Window->materialPanel()->rolloutStack();
		for (int i = 0; i < stack->count(); ++i)
			stack->rolloutAt(i)->setOpen(true);
		return true;
	}

	error = "unknown command";
	return false;
}
