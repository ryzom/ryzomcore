/**
 * \file ut_mtled_file_commands.it.cpp
 * \brief The File commands Save As glTF, Save NeL Data in Sidecar / in Model File, Export Scene and Export Scene and
 * Lightmaps in the window: their state and reasons, the question about unsaved edits, the folder remembered per project,
 * the progress and the result, a missing tool, a read-only target, and the editor continuing on the new glTF with a
 * working save and undo.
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

#include <gtest/gtest.h>

#include <QAction>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMenuBar>
#include <QApplication>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QStatusBar>
#include <QUndoStack>

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/sidecar.h"
#include "doc/user_folders.h"
#include "integration_support.h"
#include "test_tree.h"
#include "ui/main_window.h"
#include "ui/scene_file_commands.h"
#include "ui/session_controller.h"
#include "theme.h"
#include "widgets/severity_colours.h"

#include "../../nel_material/material_logic.h"

using namespace NLMTL;
using namespace NLMTLDOC;

namespace {

QStringList filesBelow(const QString &folder)
{
	QStringList files;
	QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
	while (it.hasNext())
		files << QDir(folder).relativeFilePath(it.next());
	files.sort();
	return files;
}

/// The first material of the document that takes edits (a sub-material of a Multi/Sub-Object included).
TNodeId editable(CDocument *doc)
{
	for (TNodeId id : doc->materialList())
	{
		if (doc->canEditParam(id, CParamKey(P_bTwoSided)))
			return id;
	}
	return NoNode;
}

class CFileCommandsTest : public testing::Test
{
protected:
	CSceneFileCommands *commands() const { return m_Fixture.window()->fileCommands(); }

	bool startWith(const QString &relative, bool corpus)
	{
		QString error;
		if (corpus)
		{
			if (corpusGraphics().isEmpty())
				return false;
			if (!m_Fixture.Project.copyCorpusFile(relative, error))
			{
				ADD_FAILURE() << error.toStdString();
				return false;
			}
			m_Fixture.Project.writeConfig();
		}
		if (!m_Fixture.start(error))
		{
			ADD_FAILURE() << error.toStdString();
			return false;
		}
		if (!m_Fixture.open(relative, error))
		{
			ADD_FAILURE() << error.toStdString();
			return false;
		}
		// no dialog: the tests answer
		commands()->setFolderChooser([this](QWidget *, const QString &, const QString &start) {
			m_ChooserStart = start;
			return m_Folder;
		});
		commands()->setFileChooser([this](QWidget *, const QString &, const QString &start, const QString &filter) {
			m_ChooserStart = start;
			m_Filter = filter;
			return m_Target;
		});
		commands()->setSaveQuestion([this](const QString &text, const QString &) {
			m_Question = text;
			return m_SaveFirst;
		});
		return true;
	}

	bool waitJob(int msecs = 600000)
	{
		return waitUntil([this]() { return !commands()->running(); }, msecs);
	}

	CEditorFixture m_Fixture;
	QString m_Folder;
	QString m_Target;
	QString m_ChooserStart;
	QString m_Filter;
	QString m_Question;
	bool m_SaveFirst = true;
};

} // namespace

TEST_F(CFileCommandsTest, theCommandsSayWhyTheyAreDisabled)
{
	QString error;
	ASSERT_TRUE(m_Fixture.start(error)) << error.toStdString();
	CSceneFileCommands *c = commands();
	for (QAction *a : { c->saveAsGltfAction(), c->nelDataSidecarAction(), c->nelDataFileAction(), c->exportAction(), c->exportLightmapsAction() })
	{
		EXPECT_FALSE(a->isEnabled()) << a->text().toStdString();
		EXPECT_NE(-1, a->statusTip().indexOf("no scene is open")) << a->statusTip().toStdString();
	}
	// in the File menu, after Save and Revert
	QMenu *file = nullptr;
	for (QAction *a : m_Fixture.window()->menuBar()->actions())
	{
		if (a->menu() && a->text() == "&File")
			file = a->menu();
	}
	ASSERT_TRUE(file);
	const QList<QAction *> entries = file->actions();
	const int revert = entries.indexOf(m_Fixture.window()->revertAction());
	ASSERT_GE(revert, 0);
	EXPECT_LT(revert, entries.indexOf(c->saveAsGltfAction()));
	EXPECT_LT(entries.indexOf(c->saveAsGltfAction()), entries.indexOf(c->exportAction()));
	EXPECT_LT(entries.indexOf(c->exportAction()), entries.indexOf(c->exportLightmapsAction()));
}

TEST_F(CFileCommandsTest, aModelOfAnotherFormatIsNotSavedAsGltfAndKeepsItsDataInTheSidecar)
{
	m_Fixture.Project.writeObjModel("props/crate.obj");
	ASSERT_TRUE(startWith("props/crate.obj", false));
	CSceneFileCommands *c = commands();
	EXPECT_FALSE(c->saveAsGltfAction()->isEnabled());
	EXPECT_NE(-1, c->saveAsGltfAction()->statusTip().indexOf("is not a glTF")) << c->saveAsGltfAction()->statusTip().toStdString();
	EXPECT_FALSE(c->nelDataFileAction()->isEnabled());
	EXPECT_NE(-1, c->nelDataFileAction()->statusTip().indexOf("Only a glTF model")) << c->nelDataFileAction()->statusTip().toStdString();
	EXPECT_FALSE(c->nelDataSidecarAction()->isEnabled()) << "nothing to save: the data is in the sidecar already";
	// the export runs mesh_export; the lightmaps do not apply
	EXPECT_TRUE(c->exportAction()->isEnabled()) << c->exportAction()->statusTip().toStdString();
	EXPECT_FALSE(c->exportLightmapsAction()->isEnabled());
	EXPECT_NE(-1, c->exportLightmapsAction()->statusTip().indexOf("no lightmap setup"));
	if (!QFileInfo(exportToolPath("mesh_export")).isFile())
		GTEST_SKIP() << "mesh_export is not built beside the test";
	m_Folder = m_Fixture.Project.scratch().filePath("out_obj");
	QDir().mkpath(m_Folder);
	c->exportAction()->trigger();
	ASSERT_TRUE(c->running());
	ASSERT_TRUE(waitJob());
	EXPECT_EQ(0, c->job()->result().failedCount()) << c->resultText().toStdString();
	EXPECT_TRUE(QFileInfo::exists(m_Folder + "/shape/Box.shape") || !filesBelow(m_Folder + "/shape").isEmpty()) << filesBelow(m_Folder).join(", ").toStdString();
	EXPECT_FALSE(QFileInfo::exists(m_Folder + "/shape/error.log")) << "the logs of mesh_export are no output";
}

TEST_F(CFileCommandsTest, exportSceneAsksAboutUnsavedEditsRemembersTheFolderAndShowsTheResult)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_shape")).isFile())
		GTEST_SKIP() << "the export tools are not built beside the test";
	ASSERT_TRUE(startWith(NLMTLCORPUS::Building, true));
	CSceneFileCommands *c = commands();
	ASSERT_TRUE(c->exportAction()->isEnabled()) << c->exportAction()->statusTip().toStdString();
	ASSERT_TRUE(c->exportLightmapsAction()->isEnabled()) << c->exportLightmapsAction()->statusTip().toStdString();
	m_Folder = m_Fixture.Project.scratch().filePath("out");
	QDir().mkpath(m_Folder);
	// unsaved edits: the question; Cancel exports nothing
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	ASSERT_TRUE(doc->isDirty());
	m_SaveFirst = false;
	c->exportAction()->trigger();
	EXPECT_NE(-1, m_Question.indexOf("unsaved edits")) << m_Question.toStdString();
	EXPECT_FALSE(c->running());
	EXPECT_TRUE(filesBelow(m_Folder).isEmpty());
	// Save and Export: saved first, then exported; the folder remembered for the project
	m_SaveFirst = true;
	m_ChooserStart.clear();
	c->exportLightmapsAction()->trigger();
	EXPECT_FALSE(doc->isDirty()) << "saved before the export";
	ASSERT_TRUE(c->running());
	EXPECT_TRUE(c->progressWidget()->isVisible());
	EXPECT_FALSE(c->exportAction()->isEnabled()) << "one export at a time";
	EXPECT_NE(-1, c->exportAction()->statusTip().indexOf("An export runs"));
	ASSERT_TRUE(waitJob());
	EXPECT_FALSE(c->progressWidget()->isVisible());
	const SToolJobResult &result = c->job()->result();
	EXPECT_FALSE(result.Cancelled);
	EXPECT_EQ(0, result.failedCount()) << c->resultText().toStdString();
	const QString stem = QFileInfo(NLMTLCORPUS::Building).completeBaseName();
	EXPECT_FALSE(filesBelow(m_Folder + "/shape").isEmpty()) << filesBelow(m_Folder).join(", ").toStdString();
	EXPECT_EQ(m_Folder.toStdString(), m_Fixture.settings().exportFolder(m_Fixture.window()->project().root()).toStdString());
	// the result in a window of its own, the same words as resultText
	ASSERT_TRUE(c->resultWindow());
	EXPECT_TRUE(c->resultWindow()->isVisible());
	QPlainTextEdit *text = c->resultWindow()->findChild<QPlainTextEdit *>("exportResultText");
	ASSERT_TRUE(text);
	EXPECT_EQ(c->resultText().toStdString(), text->toPlainText().toStdString());
	EXPECT_NE(-1, text->toPlainText().indexOf("exported into")) << text->toPlainText().toStdString();
	EXPECT_NE(-1, text->toPlainText().indexOf("texture folders")) << "what is needed beside the shapes to look at them";
	// its errors red and its warnings amber, the editor's severities, also after a theme change; pictures for review
	for (const TTheme theme : { ThemeLight, ThemeDark })
	{
		applyTheme(theme);
		QApplication::processEvents();
		std::vector<NLMTLDOC::TSeverity> severities;
		const QStringList lines = c->resultText(&severities).split(QChar('\n'));
		ASSERT_EQ((size_t)lines.size(), severities.size());
		ASSERT_EQ(text->document()->blockCount(), lines.size());
		int coloured = 0;
		for (int i = 0; i < lines.size(); ++i)
		{
			const QTextBlock block = text->document()->findBlockByNumber(i);
			if (lines[i].isEmpty() || !block.begin().fragment().isValid())
				continue;
			const QColor shown = block.begin().fragment().charFormat().foreground().color();
			if (severities[i] == NLMTLDOC::SeverityError)
				EXPECT_EQ(shown, NLMTLUI::severityColour(text->palette(), NLMTLUI::TSeverity::Error)) << lines[i].toStdString();
			else if (severities[i] == NLMTLDOC::SeverityWarning)
				EXPECT_EQ(shown, NLMTLUI::severityColour(text->palette(), NLMTLUI::TSeverity::Warning)) << lines[i].toStdString();
			coloured += severities[i] != NLMTLDOC::SeverityInfo ? 1 : 0;
		}
		printf("export result: %d of %d lines coloured as errors or warnings\n", coloured, (int)lines.size());
		c->resultWindow()->grab().save(QString("%1/severities_export_result_%2.png").arg(testOutputDir(), theme == ThemeLight ? "light" : "dark"));
	}
	applyTheme(ThemeSystem);
	QApplication::processEvents();
	// the next export starts in the folder of the last one
	m_ChooserStart.clear();
	m_Folder.clear();
	c->exportAction()->trigger();
	EXPECT_EQ(QDir::cleanPath(m_Fixture.Project.scratch().filePath("out")).toStdString(), QDir::cleanPath(m_ChooserStart).toStdString());
	EXPECT_FALSE(c->running()) << "an empty answer of the folder dialog cancels";
	(void)stem;
}

TEST_F(CFileCommandsTest, aMissingToolIsAnErrorThatNamesTheExpectedPath)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	ASSERT_TRUE(startWith(NLMTLCORPUS::Building, true));
	const QString empty = m_Fixture.Project.scratch().filePath("no_tools");
	QDir().mkpath(empty);
	m_Folder = m_Fixture.Project.scratch().filePath("out_missing");
	QDir().mkpath(m_Folder);
	setExportToolFolder(empty);
	commands()->exportAction()->trigger();
	const QString expected = QDir::toNativeSeparators(exportToolPath("pipeline_max_export_shape"));
	setExportToolFolder(QString());
	EXPECT_FALSE(commands()->running());
	EXPECT_NE(-1, m_Fixture.window()->errorText().indexOf(expected)) << m_Fixture.window()->errorText().toStdString();
	EXPECT_TRUE(filesBelow(m_Folder).isEmpty());
}

TEST_F(CFileCommandsTest, saveAsGltfOfAMaxFileContinuesOnTheGltfWithAWorkingSaveAndUndo)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_gltf")).isFile())
		GTEST_SKIP() << "the .max converter is not built beside the test";
	// a NeL material outside the lightmapped shapes, whose materials the converter's glTF keeps read-only
	ASSERT_TRUE(startWith(NLMTLCORPUS::StaticMesh, true));
	CSceneFileCommands *c = commands();
	ASSERT_TRUE(c->saveAsGltfAction()->isEnabled()) << c->saveAsGltfAction()->statusTip().toStdString();
	EXPECT_NE(-1, c->saveAsGltfAction()->statusTip().indexOf("undo history starts"));
	const QString max = m_Fixture.Project.file(NLMTLCORPUS::StaticMesh);
	// an edit that is not saved: the question, then the .max file is saved and converted as saved
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	const bool twoSided = !doc->node(id)->params().bTwoSided;
	const QString name = doc->node(id)->name();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(twoSided)));
	m_Target = m_Fixture.Project.file("converted/Landing Stage.gltf");
	QDir().mkpath(QFileInfo(m_Target).absolutePath());
	QString savedAs;
	QObject::connect(c, &CSceneFileCommands::savedAs, [&savedAs](const QString &t) { savedAs = t; });
	c->saveAsGltfAction()->trigger();
	EXPECT_NE(-1, m_Question.indexOf("Save As glTF reads the file on disk")) << m_Question.toStdString();
	EXPECT_EQ("glTF (*.gltf)", m_Filter.toStdString());
	EXPECT_NE(-1, m_ChooserStart.indexOf(QFileInfo(max).completeBaseName() + ".gltf"));
	ASSERT_TRUE(waitUntil([&savedAs]() { return !savedAs.isEmpty(); }, 600000)) << m_Fixture.window()->errorText().toStdString();
	QString error;
	ASSERT_TRUE(m_Fixture.waitOpen(m_Target, error)) << error.toStdString();
	// the glTF and its buffer, named after it; no staging folder left
	EXPECT_TRUE(QFileInfo::exists(m_Target));
	EXPECT_TRUE(QFileInfo::exists(m_Fixture.Project.file("converted/Landing Stage.bin")));
	EXPECT_EQ(QStringList({ "Landing Stage.bin", "Landing Stage.gltf" }), filesBelow(m_Fixture.Project.file("converted")));
	// the editor on the glTF: its history of its own, the edit saved into the .max before the conversion is in it
	CDocument *gltf = m_Fixture.document();
	ASSERT_TRUE(gltf);
	EXPECT_EQ(m_Target.toStdString(), gltf->path().toStdString());
	EXPECT_EQ(0, gltf->undoStack()->count());
	EXPECT_TRUE(gltf->metadataStorage().InFile);
	EXPECT_NE(-1, m_Fixture.window()->statusBar()->currentMessage().indexOf("undo history of its own"));
	TNodeId same = NoNode;
	for (TNodeId t : gltf->materialList())
	{
		if (gltf->node(t)->name() == name && same == NoNode)
			same = t;
	}
	ASSERT_NE(NoNode, same) << name.toStdString();
	EXPECT_EQ(twoSided, gltf->node(same)->params().bTwoSided);
	// an edit, a save, an undo, a save again
	const TNodeId e = editable(gltf);
	ASSERT_NE(NoNode, e);
	const bool before = gltf->node(e)->params().bTwoSided;
	ASSERT_TRUE(gltf->setParam(e, CParamKey(P_bTwoSided), CParamValue::fromBool(!before)));
	EXPECT_EQ(1, gltf->undoStack()->count());
	ASSERT_TRUE(m_Fixture.controller()->saveActive(error)) << error.toStdString();
	EXPECT_FALSE(gltf->isDirty());
	gltf->undoStack()->undo();
	EXPECT_EQ(before, gltf->node(e)->params().bTwoSided);
	EXPECT_TRUE(gltf->isDirty());
	ASSERT_TRUE(m_Fixture.controller()->saveActive(error)) << error.toStdString();
	EXPECT_FALSE(gltf->isDirty());
	// the converter's glTF keeps its data in the file: no sidecar
	EXPECT_FALSE(c->nelDataSidecarAction()->isEnabled());
	EXPECT_NE(-1, c->nelDataSidecarAction()->statusTip().indexOf("saved from a .max file")) << c->nelDataSidecarAction()->statusTip().toStdString();
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(sidecarPathOf(m_Target.toStdString()))));
}

TEST_F(CFileCommandsTest, saveAsGltfOfAGltfCopiesItWithItsEditsAndRefusesAReadOnlyTarget)
{
	m_Fixture.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(startWith("props/quads.gltf", false));
	CSceneFileCommands *c = commands();
	ASSERT_TRUE(c->saveAsGltfAction()->isEnabled()) << c->saveAsGltfAction()->statusTip().toStdString();
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	const QString name = doc->node(id)->name();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	const QString source = m_Fixture.Project.file("props/quads.gltf");
	QFile f(source);
	ASSERT_TRUE(f.open(QIODevice::ReadOnly));
	const QByteArray sourceBytes = f.readAll();
	f.close();
	// a read-only target is refused, nothing written
	m_Target = m_Fixture.Project.file("props/locked.gltf");
	{
		QFile locked(m_Target);
		ASSERT_TRUE(locked.open(QIODevice::WriteOnly));
		locked.write("{}");
	}
	ASSERT_TRUE(QFile::setPermissions(m_Target, QFileDevice::ReadOwner | QFileDevice::ReadUser));
	c->saveAsGltfAction()->trigger();
	EXPECT_NE(-1, m_Fixture.window()->errorText().indexOf("read-only")) << m_Fixture.window()->errorText().toStdString();
	QFile::setPermissions(m_Target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
	EXPECT_EQ(source.toStdString(), m_Fixture.document()->path().toStdString());
	EXPECT_TRUE(doc->isDirty());
	// the name of a sidecar (the model's own among them): refused before anything is written
	QString error;
	EXPECT_EQ(CSceneFileCommands::StartRefused, c->saveAsGltf(m_Fixture.Project.file("props/quads.nel.gltf"), true, error));
	EXPECT_NE(-1, error.indexOf("name of a sidecar")) << error.toStdString();
	// a target outside every project: refused, the editor would not open it
	EXPECT_EQ(CSceneFileCommands::StartRefused, c->saveAsGltf(m_Fixture.Project.scratch().filePath("outside.gltf"), false, error));
	EXPECT_NE(-1, error.indexOf("would not open")) << error.toStdString();
	// the copy: no question (the edits go into it), the editor continues on it
	m_Question.clear();
	m_Target = m_Fixture.Project.file("props/quads_copy.gltf");
	c->saveAsGltfAction()->trigger();
	EXPECT_TRUE(m_Question.isEmpty()) << "a glTF is copied with its edits: no question";
	ASSERT_TRUE(m_Fixture.waitOpen(m_Target, error)) << error.toStdString() << " " << m_Fixture.window()->errorText().toStdString();
	CDocument *copy = m_Fixture.document();
	EXPECT_EQ(m_Target.toStdString(), copy->path().toStdString());
	EXPECT_FALSE(copy->isDirty());
	EXPECT_EQ(0, copy->undoStack()->count());
	TNodeId same = NoNode;
	for (TNodeId t : copy->topLevel())
	{
		if (copy->node(t)->name() == name)
			same = t;
	}
	ASSERT_NE(NoNode, same);
	EXPECT_TRUE(copy->node(same)->params().bUnlighted) << "the unsaved edit is in the copy";
	EXPECT_TRUE(copy->metadataStorage().InFile);
	// the model on disk as it was
	ASSERT_TRUE(f.open(QIODevice::ReadOnly));
	EXPECT_TRUE(f.readAll() == sourceBytes);
}

TEST_F(CFileCommandsTest, aSceneChangedOnDiskIsNotExportedNorSavedAsGltfUntilItIsReloaded)
{
	m_Fixture.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(startWith("props/quads.gltf", false));
	CSceneFileCommands *c = commands();
	ASSERT_TRUE(c->exportAction()->isEnabled()) << c->exportAction()->statusTip().toStdString();
	ASSERT_TRUE(c->saveAsGltfAction()->isEnabled()) << c->saveAsGltfAction()->statusTip().toStdString();
	// another program saves the file: the scene shown is no longer what the tools would read
	const QString model = m_Fixture.Project.file("props/quads.gltf");
	{
		QFile f(model);
		ASSERT_TRUE(f.open(QIODevice::Append));
		f.write("\n ");
	}
	c->updateActions();
	EXPECT_FALSE(c->exportAction()->isEnabled());
	EXPECT_NE(-1, c->exportAction()->statusTip().indexOf("changed on disk")) << c->exportAction()->statusTip().toStdString();
	EXPECT_NE(-1, c->exportAction()->statusTip().indexOf("Reload the scene first")) << c->exportAction()->statusTip().toStdString();
	EXPECT_FALSE(c->exportLightmapsAction()->isEnabled());
	EXPECT_FALSE(c->saveAsGltfAction()->isEnabled());
	EXPECT_NE(-1, c->saveAsGltfAction()->statusTip().indexOf("Reload the scene first")) << c->saveAsGltfAction()->statusTip().toStdString();
	QString error;
	const QString out = m_Fixture.Project.scratch().filePath("out_changed");
	QDir().mkpath(out);
	EXPECT_FALSE(c->startExport(out, false, false, error));
	EXPECT_NE(-1, error.indexOf("changed on disk")) << error.toStdString();
	EXPECT_EQ(CSceneFileCommands::StartRefused, c->saveAsGltf(m_Fixture.Project.file("props/copy.gltf"), false, error));
	EXPECT_TRUE(filesBelow(out).isEmpty());
	EXPECT_FALSE(QFileInfo::exists(m_Fixture.Project.file("props/copy.gltf")));
	// reloaded: the scene is the file again
	ASSERT_TRUE(m_Fixture.controller()->activeDocument()->revert(error)) << error.toStdString();
	ASSERT_TRUE(waitUntil([this]() { return m_Fixture.controller()->sceneState() == CSessionController::SceneOpen && commands()->exportAction()->isEnabled(); }, 60000))
	    << commands()->exportAction()->statusTip().toStdString();
}

TEST_F(CFileCommandsTest, aGltfOfTheConverterTheExportCannotReadIsNotExported)
{
	// a glTF of the .max converter with a buffer file that is not there (named by a bufferView no accessor uses: the view
	// reads the model): Export Scene is disabled with the reason as its status tip, before a folder is chosen
	const QString model = m_Fixture.Project.writeGltfModel("props/quads.gltf");
	QString text;
	{
		QFile in(model);
		ASSERT_TRUE(in.open(QIODevice::ReadOnly));
		text = QString::fromUtf8(in.readAll());
	}
	const std::pair<QString, QString> edits[] = {
		{ "\"asset\":{\"version\":\"2.0\"}", "\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"quads.max\"}}" },
		{ "\"}],\"bufferViews\":[", "\"},{\"byteLength\":4,\"uri\":\"extra.bin\"}],\"bufferViews\":[" },
		{ "\"byteLength\":12}],", "\"byteLength\":12},{\"buffer\":1,\"byteLength\":4}]," },
	};
	for (const std::pair<QString, QString> &e : edits)
	{
		ASSERT_EQ(1, text.count(e.first)) << e.first.toStdString();
		text.replace(e.first, e.second);
	}
	{
		QFile out(model);
		ASSERT_TRUE(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
		out.write(text.toUtf8());
	}
	ASSERT_TRUE(startWith("props/quads.gltf", false));
	CSceneFileCommands *c = commands();
	const QString extra = QFileInfo(m_Fixture.document()->path()).path() + "/extra.bin";
	const QString reason = QString("quads.gltf is not exported: the export cannot read it: buffer 1 is the file '%1', which is not there: put the .bin the converter "
	                               "wrote beside the file.")
	                           .arg(extra);
	for (QAction *a : { c->exportAction(), c->exportLightmapsAction() })
	{
		EXPECT_FALSE(a->isEnabled()) << a->text().toStdString();
		EXPECT_EQ(reason.toStdString(), a->statusTip().toStdString());
	}
	// the buffer put there: the command follows it (the model file is the same)
	{
		QFile bin(extra);
		ASSERT_TRUE(bin.open(QIODevice::WriteOnly));
		bin.write(QByteArray(4, '\0'));
	}
	c->updateActions();
	EXPECT_TRUE(c->exportAction()->isEnabled()) << c->exportAction()->statusTip().toStdString();
}

TEST_F(CFileCommandsTest, aModelIsNotSavedWhileItsExportReadsIt)
{
	m_Fixture.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(startWith("props/quads.gltf", false));
	if (!QFileInfo(exportToolPath("mesh_export")).isFile())
		GTEST_SKIP() << "mesh_export is not built beside the test";
	CSceneFileCommands *c = commands();
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	const QString model = m_Fixture.Project.file("props/quads.gltf");
	const QString sidecar = QString::fromStdString(sidecarPathOf(model.toStdString()));
	const auto bytes = [](const QString &path) {
		QFile f(path);
		return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
	};
	const QByteArray modelBefore = bytes(model);
	m_Folder = m_Fixture.Project.scratch().filePath("out_held");
	QDir().mkpath(m_Folder);
	QString error;
	ASSERT_TRUE(c->startExport(m_Folder, false, false, error)) << error.toStdString();
	ASSERT_TRUE(c->running());
	// an edit and a save while mesh_export reads the model and its sidecar where they are: the save waits, with the reason
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->isDirty());
	QAction *save = m_Fixture.window()->saveAction();
	EXPECT_FALSE(save->isEnabled());
	EXPECT_NE(-1, save->toolTip().indexOf("saving waits until the export ends")) << save->toolTip().toStdString();
	EXPECT_FALSE(m_Fixture.controller()->saveActive(error));
	EXPECT_NE(-1, error.indexOf("The export reads quads.gltf and its sidecar where they are")) << error.toStdString();
	EXPECT_FALSE(c->nelDataFileAction()->isEnabled());
	EXPECT_NE(-1, c->nelDataFileAction()->statusTip().indexOf("saving waits until the export ends")) << c->nelDataFileAction()->statusTip().toStdString();
	EXPECT_TRUE(doc->isDirty());
	EXPECT_TRUE(bytes(model) == modelBefore);
	EXPECT_FALSE(QFileInfo::exists(sidecar));
	// the export ended: the save goes
	ASSERT_TRUE(waitJob());
	EXPECT_EQ(0, c->job()->result().failedCount()) << c->resultText().toStdString();
	EXPECT_TRUE(save->isEnabled()) << save->toolTip().toStdString();
	ASSERT_TRUE(m_Fixture.controller()->saveActive(error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
}

TEST_F(CFileCommandsTest, editsMadeWhileAMaxFileIsConvertedAreSaidToBeLeftOutOfTheGltf)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_gltf")).isFile())
		GTEST_SKIP() << "the export tools are not built beside the test";
	ASSERT_TRUE(startWith(NLMTLCORPUS::StaticMesh, true));
	CSceneFileCommands *c = commands();
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	m_Target = m_Fixture.Project.file("converted/edited meanwhile.gltf");
	QDir().mkpath(QFileInfo(m_Target).absolutePath());
	QString savedAs;
	QObject::connect(c, &CSceneFileCommands::savedAs, [&savedAs](const QString &t) { savedAs = t; });
	c->saveAsGltfAction()->trigger();
	ASSERT_TRUE(c->running()) << m_Fixture.window()->errorText().toStdString();
	// an edit while the converter runs: the question says it is not in the glTF; keeping the scene leaves it as it is
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	m_SaveFirst = false;
	ASSERT_TRUE(waitUntil([&savedAs]() { return !savedAs.isEmpty(); }, 600000)) << m_Fixture.window()->errorText().toStdString();
	EXPECT_NE(-1, m_Question.indexOf("got edits while it was saved as glTF: they are not in edited meanwhile.gltf")) << m_Question.toStdString();
	EXPECT_TRUE(QFileInfo::exists(m_Target));
	EXPECT_EQ(m_Fixture.document(), doc) << "the scene stays the .max file with its edits";
	EXPECT_TRUE(doc->isDirty());
	EXPECT_NE(-1, c->saveAsNotOpened().indexOf("keeps its edits")) << c->saveAsNotOpened().toStdString();
}

TEST_F(CFileCommandsTest, saveAsGltfOfAMaxFileStagesItsCopyInThePerUserCacheAndLeavesNothing)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_gltf")).isFile())
		GTEST_SKIP() << "the .max converter is not built beside the test";
	ASSERT_TRUE(startWith(NLMTLCORPUS::StaticMesh, true));
	CSceneFileCommands *c = commands();
	const QString cache = QDir::cleanPath(saveAsCacheFolder());
	ASSERT_FALSE(cache.isEmpty());
	const QString folder = m_Fixture.Project.file("converted");
	QDir().mkpath(folder);
	const auto staged = [](const QString &where) {
		return QDir(where).entryList(QStringList() << (CToolJob::stagingPrefix() + "*"), QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
	};
	const QStringList before = staged(cache);
	const QString max = QFileInfo(m_Fixture.document()->path()).fileName();
	// cancelled: the copy of the scene was in the per-user cache, and goes
	m_Target = folder + "/staged.gltf";
	c->saveAsGltfAction()->trigger();
	ASSERT_TRUE(c->running()) << m_Fixture.window()->errorText().toStdString();
	const QString first = c->job()->staging();
	EXPECT_TRUE(first.startsWith(cache + "/")) << first.toStdString();
	EXPECT_TRUE(QFileInfo::exists(first + "/source/" + max));
	EXPECT_TRUE(staged(folder).isEmpty()) << "nothing beside the glTF in the graphics folder";
	c->cancel();
	ASSERT_TRUE(waitJob(60000));
	EXPECT_FALSE(QFileInfo::exists(first));
	EXPECT_EQ(before, staged(cache));
	EXPECT_TRUE(filesBelow(folder).isEmpty()) << filesBelow(folder).join(", ").toStdString();
	// to its end: written beside the glTF are the glTF and its buffer alone, and the cache is as it was
	QString savedAs;
	QObject::connect(c, &CSceneFileCommands::savedAs, [&savedAs](const QString &t) { savedAs = t; });
	c->saveAsGltfAction()->trigger();
	ASSERT_TRUE(c->running()) << m_Fixture.window()->errorText().toStdString();
	EXPECT_TRUE(c->job()->staging().startsWith(cache + "/")) << c->job()->staging().toStdString();
	ASSERT_TRUE(waitUntil([&savedAs]() { return !savedAs.isEmpty(); }, 600000)) << m_Fixture.window()->errorText().toStdString();
	EXPECT_EQ(before, staged(cache));
	EXPECT_EQ(QStringList({ "staged.bin", "staged.gltf" }), filesBelow(folder));
}

TEST_F(CFileCommandsTest, aMaxFileSavedWhileItIsConvertedIsAskedAboutBeforeTheGltfOpens)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(exportToolPath("pipeline_max_export_gltf")).isFile())
		GTEST_SKIP() << "the export tools are not built beside the test";
	ASSERT_TRUE(startWith(NLMTLCORPUS::StaticMesh, true));
	CSceneFileCommands *c = commands();
	CDocument *doc = m_Fixture.document();
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	m_Target = m_Fixture.Project.file("converted/saved meanwhile.gltf");
	QDir().mkpath(QFileInfo(m_Target).absolutePath());
	QString savedAs;
	QObject::connect(c, &CSceneFileCommands::savedAs, [&savedAs](const QString &t) { savedAs = t; });
	c->saveAsGltfAction()->trigger();
	ASSERT_TRUE(c->running()) << m_Fixture.window()->errorText().toStdString();
	// an edit saved into the .max file while the converter runs (File > Save is not refused): the glTF does not have it,
	// though the scene has no unsaved edits at the end
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	QString error;
	ASSERT_TRUE(m_Fixture.controller()->saveActive(error)) << error.toStdString();
	ASSERT_FALSE(doc->isDirty());
	m_SaveFirst = false;
	ASSERT_TRUE(waitUntil([&savedAs]() { return !savedAs.isEmpty(); }, 600000)) << m_Fixture.window()->errorText().toStdString();
	EXPECT_NE(-1, m_Question.indexOf("was saved while it was saved as glTF")) << m_Question.toStdString();
	EXPECT_NE(-1, m_Question.indexOf("Continue on saved meanwhile.gltf without them?")) << m_Question.toStdString();
	EXPECT_TRUE(QFileInfo::exists(m_Target));
	EXPECT_EQ(m_Fixture.document(), doc) << "the scene stays the .max file";
	EXPECT_NE(-1, c->saveAsNotOpened().indexOf("stays open")) << c->saveAsNotOpened().toStdString();
	// the endpoint asks nothing: another program writes the file meanwhile, the scene stays, the reason says why
	savedAs.clear();
	m_Question.clear();
	const QString second = m_Fixture.Project.file("converted/written meanwhile.gltf");
	ASSERT_EQ(CSceneFileCommands::StartRunning, c->saveAsGltf(second, false, error, true)) << error.toStdString();
	{
		QFile max(doc->path());
		ASSERT_TRUE(max.open(QIODevice::ReadWrite));
		ASSERT_TRUE(max.setFileTime(QDateTime::currentDateTime().addSecs(30), QFileDevice::FileModificationTime));
	}
	ASSERT_TRUE(waitUntil([&savedAs]() { return !savedAs.isEmpty(); }, 600000)) << m_Fixture.window()->errorText().toStdString();
	EXPECT_TRUE(m_Question.isEmpty()) << m_Question.toStdString();
	EXPECT_TRUE(QFileInfo::exists(second));
	EXPECT_EQ(m_Fixture.document(), doc);
	EXPECT_NE(-1, c->saveAsNotOpened().indexOf("changed on disk while it was saved as glTF")) << c->saveAsNotOpened().toStdString();
}

TEST_F(CFileCommandsTest, theNelDataMovesToTheSidecarAndBackAsTheSelectorMovesItWithASave)
{
	m_Fixture.Project.writeGltfModel("props/quads.gltf");
	m_Fixture.settings().setNelDataInFile(false);
	ASSERT_TRUE(startWith("props/quads.gltf", false));
	CSceneFileCommands *c = commands();
	CDocument *doc = m_Fixture.document();
	const QString model = m_Fixture.Project.file("props/quads.gltf");
	const QString sidecar = QString::fromStdString(sidecarPathOf(model.toStdString()));
	// the data goes into the sidecar (the default): an edit, then Save NeL Data in Model File
	const TNodeId id = editable(doc);
	ASSERT_NE(NoNode, id);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	ASSERT_TRUE(c->nelDataSidecarAction()->isEnabled()) << "the edit goes into the sidecar with the save: the command saves";
	ASSERT_TRUE(c->nelDataFileAction()->isEnabled()) << c->nelDataFileAction()->statusTip().toStdString();
	EXPECT_NE(-1, c->nelDataFileAction()->statusTip().indexOf("Move the NeL data of the materials into quads.gltf itself"));
	const int steps = doc->undoStack()->count();
	c->nelDataFileAction()->trigger();
	EXPECT_FALSE(doc->isDirty()) << m_Fixture.window()->errorText().toStdString();
	EXPECT_EQ(steps + 1, doc->undoStack()->count()) << "the selector's step";
	EXPECT_TRUE(doc->metadataStorage().InFile);
	EXPECT_FALSE(QFileInfo::exists(sidecar));
	QFile f(model);
	ASSERT_TRUE(f.open(QIODevice::ReadOnly));
	EXPECT_NE(-1, f.readAll().indexOf("nel_material_script"));
	f.close();
	EXPECT_FALSE(c->nelDataFileAction()->isEnabled());
	EXPECT_NE(-1, c->nelDataFileAction()->statusTip().indexOf("in the model file already"));
	// and out of it: the glTF left plain, the data in the sidecar
	ASSERT_TRUE(c->nelDataSidecarAction()->isEnabled()) << c->nelDataSidecarAction()->statusTip().toStdString();
	c->nelDataSidecarAction()->trigger();
	EXPECT_FALSE(doc->isDirty()) << m_Fixture.window()->errorText().toStdString();
	EXPECT_FALSE(doc->metadataStorage().InFile);
	EXPECT_TRUE(QFileInfo::exists(sidecar));
	ASSERT_TRUE(f.open(QIODevice::ReadOnly));
	EXPECT_EQ(-1, f.readAll().indexOf("nel_"));
	f.close();
	// the user's choice is the default of the next glTF that holds none, as the selector's
	EXPECT_FALSE(m_Fixture.settings().nelDataInFile());
	// undo takes the move back as a pending edit
	doc->undoStack()->undo();
	EXPECT_TRUE(doc->metadataStorage().InFile);
	EXPECT_TRUE(doc->isDirty());
}
