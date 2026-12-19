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

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QListView>
#include <QPixmap>
#include <QSplitter>
#include <QTextStream>
#include <QTimer>
#include <QUndoStack>

#include "script_runner.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/rollout.h"

#include "../nel_gltf/gltf_node_props.h"
#include "../nel_gltf/json_value.h"

#include <cmath>
#include <cstdio>

namespace {

/// A key of the catalogue by name: a script parameter, or "<texmap parameter>.<field>".
bool parseKey(const QString &name, NLMTL::CParamKey &key)
{
	return NLMTL::findParamKey(name.toUtf8().constData(), key);
}

/// A value of the type of a key: true/false, a number, r,g,b in 0..1, or a text.
bool parseValue(const NLMTL::CParamKey &key, const QString &text, NLMTL::CParamValue &value)
{
	const NLMTL::CParamValue::TType type = NLMTL::paramKeyValueType(key);
	bool ok = true;
	switch (type)
	{
	case NLMTL::CParamValue::TypeBool:
		value = NLMTL::CParamValue::fromBool(text == "true" || text == "1");
		break;
	case NLMTL::CParamValue::TypeInt:
		value = NLMTL::CParamValue::fromInt(text.toInt(&ok));
		break;
	case NLMTL::CParamValue::TypeFloat:
		value = NLMTL::CParamValue::fromFloat(text.toFloat(&ok));
		break;
	case NLMTL::CParamValue::TypeColor: {
		const QStringList rgb = text.split(',');
		ok = rgb.size() == 3;
		if (ok)
			value = NLMTL::CParamValue::fromColor(NLMTL::CColorF(rgb[0].toFloat(), rgb[1].toFloat(), rgb[2].toFloat()));
		break;
	}
	default:
		value = NLMTL::CParamValue::fromString(text.toUtf8().constData());
		break;
	}
	return ok;
}

/// Equal values; floats to the precision a script writes them with.
bool sameValue(const NLMTL::CParamValue &a, const NLMTL::CParamValue &b)
{
	if (a.type() != b.type())
		return false;
	const float epsilon = 1e-4f;
	switch (a.type())
	{
	case NLMTL::CParamValue::TypeFloat:
		return std::fabs(a.asFloat() - b.asFloat()) < epsilon;
	case NLMTL::CParamValue::TypeColor:
		return std::fabs(a.asColor().R - b.asColor().R) < epsilon && std::fabs(a.asColor().G - b.asColor().G) < epsilon
		    && std::fabs(a.asColor().B - b.asColor().B) < epsilon;
	default:
		return a == b;
	}
}

/// The text of an action with its mnemonic removed.
QString plainText(const QAction *action)
{
	QString text = action->text();
	text.remove('&');
	return text;
}

} // namespace

CScriptRunner::CScriptRunner(CMainWindow *window, QObject *parent)
    : QObject(parent)
    , m_Window(window)
{
	m_Output = [](const QString &line) {
		fprintf(stdout, "%s\n", line.toUtf8().constData());
		fflush(stdout);
	};
	if (CSessionController *controller = m_Window->controller())
	{
		connect(controller, &CSessionController::sceneChanged, this, [this, controller]() {
			const char *states[] = { "none", "loading", "open", "failed" };
			if (controller->sceneState() != m_SceneState || controller->scenePath() != m_ScenePath)
				print(QString("scene: %1 %2").arg(states[controller->sceneState()], controller->scenePath()));
			m_SceneState = controller->sceneState();
			m_ScenePath = controller->scenePath();
		});
		connect(controller->session(), &IDocumentSession::loadFinished, this, [this](const QString &path) { print("document-ready: " + path); });
		connect(controller->session(), &IDocumentSession::loadFailed, this,
		    [this](const QString &path, const QString &reason) { print("document-failed: " + path + ": " + reason); });
		// a run never shows the question: the script answers it
		controller->setCloseQuestion([this](const QStringList &files) {
			print("close-question: " + files.join(", "));
			return m_CloseAnswer;
		});
		// the revert of a script is asked for by the script: its edits go
		controller->setRevertQuestion([this](const QString &file, int steps) {
			print(QString("revert-question: %1 (%2 steps)").arg(file, QString::number(steps)));
			return true;
		});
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
	// relative to the graphics folder of the project in use, else to the current folder
	if (QDir::isAbsolutePath(path))
		return path;
	if (m_Window->project().graphics().isEmpty())
		return QDir::current().absoluteFilePath(path);
	return QDir(m_Window->project().graphics()).filePath(path);
}

bool CScriptRunner::waitForModel(bool loaded, QString &error)
{
	CSessionController *controller = m_Window->controller();
	QElapsedTimer timer;
	timer.start();
	if (controller->scenePath().isEmpty())
	{
		error = "no scene is being opened";
		return false;
	}
	while (timer.elapsed() < 120000)
	{
		const CSessionController::TSceneState state = controller->sceneState();
		if (state == CSessionController::SceneOpen && controller->activeDocument())
		{
			if (loaded)
			{
				print(QString("loaded: %1").arg(timer.elapsed()));
				return true;
			}
			error = "the scene opened";
			return false;
		}
		if (state == CSessionController::SceneFailed)
		{
			if (!loaded)
				return true;
			error = "the scene failed to open: " + controller->sceneDetail();
			return false;
		}
		QApplication::processEvents(QEventLoop::AllEvents, 20);
	}
	error = "the scene did not open within two minutes";
	return false;
}

bool CScriptRunner::run(const QString &command, QString &error)
{
	const int space = command.indexOf(' ');
	const QString name = space < 0 ? command : command.left(space);
	const QString argument = space < 0 ? QString() : command.mid(space + 1).trimmed();

	if (name == "open")
	{
		if (m_Window->openFile(resolve(argument), error))
			return true;
		if (error.isEmpty())
			error = "the question about the unsaved edits was cancelled";
		return false;
	}

	if (name == "close-scene")
	{
		if (m_Window->controller()->closeScene(CSessionController::UnsavedAsk, &error))
			return true;
		if (error.isEmpty())
			error = "the question about the unsaved edits was cancelled";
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

	if (name == "expect-nodes")
	{
		bool ok = false;
		const int expected = argument.toInt(&ok);
		IEditorScene *scene = m_Window->controller()->activeScene();
		if (!ok)
		{
			error = "expected: expect-nodes <count>";
			return false;
		}
		const int count = scene ? (int)scene->nodeIds().size() : 0;
		if (count != expected)
		{
			error = QString("the scene has %1 nodes").arg(count);
			return false;
		}
		return true;
	}

	if (name == "select-node")
	{
		IEditorScene *scene = m_Window->controller()->activeScene();
		if (scene)
		{
			for (quint32 id : scene->nodeIds())
			{
				if (scene->node(id)->Name == argument)
				{
					m_Window->controller()->selectNodes(std::vector<quint32>(1, id));
					return true;
				}
			}
		}
		error = QString("no node '%1' in the scene").arg(argument);
		return false;
	}

	if (name == "node-prop" || name == "node-prop-reset" || name == "try-node-prop" || name == "try-node-prop-reset")
	{
		// a NeL property of the selected nodes, as the Node page sets it or takes it out. A refusal is an error of the
		// script, but for the form that tries the edit (a script that asks which rows a file takes), whose answer line
		// says it; an edit taken that changes nothing is said as such
		IEditorScene *scene = m_Window->controller()->activeScene();
		const bool trying = name.startsWith("try-");
		const bool reset = name.endsWith("-reset");
		const QString key = argument.section(' ', 0, 0);
		const QString text = argument.section(' ', 1).trimmed();
		const NLSCENEPROPS::TNodeProp prop = NLSCENEPROPS::findNodeProp(key.toStdString());
		if (!scene || scene->selectedNodes().empty())
		{
			error = "no node is selected";
			return false;
		}
		if (prop == NLSCENEPROPS::NodePropCount)
		{
			error = QString("'%1' is no NeL property of a node").arg(key);
			return false;
		}
		NLSCENEPROPS::CPropValue value;
		if (!reset)
		{
			NLGLTF::CJsonValue json;
			std::string err;
			const QByteArray utf8 = text.toUtf8();
			if (!json.parse(std::string(utf8.constData(), (size_t)utf8.size()), &err) || !NLGLTF::propValueFromJson(prop, json, value))
			{
				error = QString("'%1' is no value of %2 (a JSON value of its type%3)").arg(text, key, err.empty() ? QString() : ": " + QString::fromStdString(err));
				return false;
			}
		}
		// (whether the edit changes something, asked before it is made: one that changes nothing is taken without a step)
		QString unchanged, why;
		const bool changes = scene->nodePropEditChanges(scene->selectedNodes(), prop, reset ? nullptr : &value, unchanged);
		const bool taken = reset ? scene->resetNodeProp(scene->selectedNodes(), prop, why)
		                         : scene->setNodeProp(scene->selectedNodes(), prop, value, SInteraction::single(), why);
		if (!taken && !trying)
		{
			error = "refused: " + why;
			return false;
		}
		print(QString("node-prop: %1: %2").arg(key, !taken ? "refused: " + why : (changes ? QString("stored") : "unchanged: " + unchanged)));
		return true;
	}

	if (name == "node-rename" || name == "try-node-rename")
	{
		// the one selected node, as the name field of the Node page renames it, without its question: what the rename changes
		// for the export besides is printed. A refusal is an error of the script, but for the form that tries the rename,
		// whose answer line says it; the name the node has already is said as such
		IEditorScene *scene = m_Window->controller()->activeScene();
		if (!scene || scene->selectedNodes().size() != 1)
		{
			error = "select one node first";
			return false;
		}
		const quint32 node = scene->selectedNodes()[0];
		const QString had = scene->node(node) ? scene->node(node)->Name : QString();
		QString why;
		QStringList consequences;
		const bool taken = scene->renameNode(node, argument, why, &consequences);
		if (!taken && name == "node-rename")
		{
			error = "refused: " + why;
			return false;
		}
		if (!taken)
			print("node-rename: refused: " + why);
		else
			print(had == argument ? QString("node-rename: unchanged: the node has this name already") : QString("node-rename: renamed"));
		for (const QString &consequence : consequences)
			print("node-rename: consequence: " + consequence);
		return true;
	}

	if (name == "convert" || name == "try-convert")
	{
		// the edited material, as the button of the Material page converts it: what the conversion changes besides is
		// printed, as the check of the document says it before the conversion is made. A refusal is an error of the
		// script, but for the form that tries the conversion, whose answer line says it
		IEditorDocument *document = m_Window->controller()->activeDocument();
		IMaterialEditTarget *target = document ? document->materials()->editTarget(m_Window->controller()->editedMaterial()) : nullptr;
		if (!target)
		{
			error = "no material is selected";
			return false;
		}
		QString why;
		QStringList consequences;
		bool taken = target->canConvertToNel(why);
		if (taken)
		{
			consequences = target->convertConsequences();
			QMetaObject::Connection connection = connect(target, &IMaterialEditTarget::editRefused, this, [&why](const QString &reason) { why = reason; });
			target->requestConvertToNel();
			disconnect(connection);
			taken = why.isEmpty();
		}
		if (!taken && name == "convert")
		{
			error = "refused: " + why;
			return false;
		}
		print(taken ? QString("convert: converted") : "convert: refused: " + why);
		for (const QString &consequence : consequences)
			if (taken)
				print("convert: consequence: " + consequence);
		return true;
	}

	if (name == "layout")
	{
		const QSplitter *splitters[] = { m_Window->columnsSplitter(), m_Window->bottomSplitter(), m_Window->upperSplitter(), m_Window->centreSplitter(),
			m_Window->materialsSplitter() };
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

	if (name == "grab" || name == "grab-view")
	{
		const QString target = QFileInfo(argument).absoluteFilePath();
		// the graphics folder of the project in use, and of the project the place is in (none may be in use yet)
		const QString root = CProject::findRoot(QFileInfo(target).absolutePath());
		if (m_Window->project().containsPath(target) || (!root.isEmpty() && CProject::stated(root, QString()).containsPath(target)))
		{
			error = "the editor never writes into the graphics folder";
			return false;
		}
		QString viewError;
		const QImage image = name == "grab" ? m_Window->grabWindow(&viewError) : m_Window->viewport()->grabFrame(&viewError);
		if (image.isNull())
		{
			error = viewError;
			return false;
		}
		if (!viewError.isEmpty())
			print("view: " + viewError);
		if (!image.save(target, "PNG"))
		{
			error = QString("cannot write '%1'").arg(QDir::toNativeSeparators(target));
			return false;
		}
		return true;
	}

	if (name == "expect-file")
	{
		if (QFileInfo(resolve(argument)).isFile())
			return true;
		error = QString("'%1' does not exist").arg(resolve(argument));
		return false;
	}

	if (name == "close-answer")
	{
		if (argument == "save")
			m_CloseAnswer = CSessionController::CloseSaveAll;
		else if (argument == "discard")
			m_CloseAnswer = CSessionController::CloseDiscard;
		else if (argument == "cancel")
			m_CloseAnswer = CSessionController::CloseCancel;
		else
		{
			error = "expected: close-answer <save|discard|cancel>";
			return false;
		}
		return true;
	}

	if (name == "close")
	{
		const bool closed = m_Window->close();
		print(QString("closed: %1").arg(closed ? "yes" : "no"));
		return true;
	}

	CSessionController *controller = m_Window->controller();
	if (!controller)
	{
		error = "the window has no session of models";
		return false;
	}

	if (name == "wait-loaded" || name == "wait-failed")
		return waitForModel(name == "wait-loaded", error);

	if (name == "undo" || name == "redo")
	{
		QAction *action = name == "undo" ? m_Window->undoAction() : m_Window->redoAction();
		if (!action->isEnabled())
		{
			error = "nothing to " + name;
			return false;
		}
		action->trigger();
		return true;
	}

	if (name == "expect-undo")
	{
		const QAction *action = m_Window->undoAction();
		const QString text = action->isEnabled() ? plainText(action) : QString("-");
		if (text == argument)
			return true;
		error = QString("Edit > Undo is '%1'").arg(text);
		return false;
	}

	if (name == "save")
		return controller->saveActive(error);
	if (name == "revert")
	{
		const QString path = controller->activeDocument() ? controller->activeDocument()->path() : QString();
		// the script's revert question answers
		const CSessionController::TRevertResult result = controller->revertActive(CSessionController::UnsavedAsk, error);
		if (result == CSessionController::RevertCancelled)
			error = "the question about the unsaved edits was answered Cancel";
		if (result != CSessionController::RevertLoading)
			return false;
		// it loads again in the background, as it opened: the next command sees the new load
		QElapsedTimer timer;
		timer.start();
		while (!path.isEmpty() && controller->session()->isLoading(path) && timer.elapsed() < 120000)
			QApplication::processEvents(QEventLoop::AllEvents, 20);
		if (!path.isEmpty() && controller->session()->isLoading(path))
		{
			error = "the model was not loaded again within two minutes";
			return false;
		}
		if (!path.isEmpty() && controller->sceneState() == CSessionController::SceneFailed)
		{
			error = "the scene failed to load again: " + controller->sceneDetail();
			return false;
		}
		return true;
	}

	if (name == "play")
	{
		QAction *play = m_Window->playAction();
		if (!play->isEnabled())
		{
			error = play->toolTip();
			return false;
		}
		play->setChecked(argument == "on");
		return true;
	}

	// a check of View > While Playing by its name: play-water
	if (name.startsWith("play-"))
	{
		if (QAction *check = m_Window->whilePlayingAction(name.mid(5)))
		{
			if (argument != "on" && argument != "off")
			{
				error = QString("expected: %1 <on|off>").arg(name);
				return false;
			}
			check->setChecked(argument == "on");
			return true;
		}
	}

	// the view filter: a category by its word on or off, or a preset
	if (name == "show" || name == "show-preset")
	{
		SViewportOptions options = m_Window->viewportOptions();
		const QStringList words = argument.split(' ', Qt::SkipEmptyParts);
		TShowCategory category;
		if (name == "show-preset" && (argument == "exported" || argument == "everything"))
		{
			options.Shown = argument == "everything" ? ShowEverything : ShowExportedOnly;
		}
		else if (name == "show" && words.size() == 2 && showCategoryFromName(words[0].toStdString(), category) && (words[1] == "on" || words[1] == "off"))
		{
			options.Shown = words[1] == "on" ? (options.Shown | showBit(category)) : (options.Shown & ~showBit(category));
		}
		else
		{
			error = name == "show-preset" ? QString("expected: show-preset <exported|everything>")
			                              : QString("expected: show <category> <on|off>, a category being one of %1")
			                                    .arg(QString::fromStdString(showCategoryNames()));
			return false;
		}
		m_Window->setViewportOptions(options);
		m_Output(QString("show: %1").arg(QString::fromStdString(showMaskText(options.Shown))));
		return true;
	}

	// the level of detail of the shapes that have several: finest, distance or the number of a level
	if (name == "lod")
	{
		sint32 lod = LodFinest;
		if (!lodFromText(argument.toStdString(), lod))
		{
			error = QString("lod: '%1' is not finest, distance or a level number from 2").arg(argument);
			return false;
		}
		if (lod >= 2 && (uint)lod > controller->scene()->lodLevels())
		{
			error = QString("lod: the scene shown has no level %1 (its deepest shape has %2 levels)").arg(lod).arg(controller->scene()->lodLevels());
			return false;
		}
		SViewportOptions options = m_Window->viewportOptions();
		options.Lod = lod;
		m_Window->setViewportOptions(options);
		m_Output(QString("lod: %1").arg(QString::fromStdString(lodText(options.Lod))));
		return true;
	}

	// the view on the whole scene, as View > Frame All, or on the selected nodes, as View > Frame Selection
	if (name == "frame")
	{
		if (argument == "selection")
		{
			QString frameError;
			if (!controller->frameSelection(&frameError))
			{
				error = frameError;
				return false;
			}
		}
		else if (argument.isEmpty())
		{
			m_Window->frameAction()->trigger();
		}
		else
		{
			error = "expected: frame, or frame selection";
			return false;
		}
		// where the view looks now: the point it turns about and how far the camera is from it
		const NL3D::CNavMouseListener &navigation = m_Window->viewport()->core().navigation();
		const NLMISC::CVector target = navigation.target();
		print(QString("frame: target %1 %2 %3, distance %4").arg(target.x, 0, 'g', 6).arg(target.y, 0, 'g', 6).arg(target.z, 0, 'g', 6).arg(navigation.targetDistance(), 0, 'g', 6));
		return true;
	}

	if (name == "animation-time")
	{
		bool ok = false;
		const double seconds = argument.toDouble(&ok);
		if (!ok)
		{
			error = "expected: animation-time <seconds>";
			return false;
		}
		controller->scene()->evaluateAnimation(seconds);
		return true;
	}

	if (name == "remember-view" || name == "expect-view")
	{
		const QStringList parts = argument.split(' ', Qt::SkipEmptyParts);
		const QString key = parts.isEmpty() ? QString() : parts.last();
		QString viewError;
		const QImage frame = m_Window->viewport()->grabFrame(&viewError);
		if (frame.isNull())
		{
			error = viewError;
			return false;
		}
		if (name == "remember-view")
		{
			m_Views.insert(key, frame);
			return true;
		}
		if (parts.size() != 2 || !m_Views.contains(key) || (parts[0] != "same" && parts[0] != "different"))
		{
			error = "expected: expect-view <same|different> <a remembered name>";
			return false;
		}
		const bool same = m_Views.value(key) == frame;
		if (same == (parts[0] == "same"))
			return true;
		error = same ? "the view is the same" : "the view differs";
		return false;
	}

	IEditorDocument *active = controller->activeDocument();
	if (!active)
	{
		error = "no scene is open";
		return false;
	}

	if (name == "list-materials")
	{
		IMaterialList *list = active->materials();
		QVector<TMaterialId> ids = list->topLevel();
		for (int i = 0; i < ids.size(); ++i)
		{
			for (const SSubMaterialSlot &slot : list->subMaterials(ids[i]))
			{
				if (slot.Material != 0 && !ids.contains(slot.Material))
					ids.append(slot.Material);
			}
		}
		for (TMaterialId id : ids)
		{
			SMaterialEntry entry;
			if (!list->entry(id, entry))
				continue;
			print(QString("material: %1 (%2)%3").arg(entry.Name, SMaterialEntry::kindName(entry.Kind), entry.ReadOnly ? QString(" read-only") : QString()));
			if (IMaterialEditTarget *target = list->editTarget(id))
			{
				for (const QString &problem : target->problems())
					print("  problem: " + problem);
			}
		}
		return true;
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

	if (name == "edit" || name == "expect-param")
	{
		const int split = argument.indexOf(' ');
		NLMTL::CParamKey key;
		NLMTL::CParamValue value;
		if (split < 0 || !parseKey(argument.left(split), key) || !parseValue(key, argument.mid(split + 1).trimmed(), value))
		{
			error = QString("expected: %1 <parameter name> <value of its type>").arg(name);
			return false;
		}
		IMaterialEditTarget *target = active->materials()->editTarget(controller->editedMaterial());
		if (!target)
		{
			error = "no material is selected";
			return false;
		}
		if (name == "expect-param")
		{
			const NLMTL::CParamValue current = NLMTL::getValue(target->params(), key);
			if (sameValue(current, value))
				return true;
			error = QString("the value is %1").arg(QString::fromUtf8(current.toString().c_str()));
			return false;
		}
		QString refused;
		QMetaObject::Connection connection = connect(target, &IMaterialEditTarget::editRefused, this, [&refused](const QString &reason) { refused = reason; });
		target->requestEdit(key, value, SInteraction::single());
		disconnect(connection);
		if (!refused.isEmpty())
		{
			error = "refused: " + refused;
			return false;
		}
		return true;
	}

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
