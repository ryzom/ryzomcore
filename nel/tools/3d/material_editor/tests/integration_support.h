/**
 * \file integration_support.h
 * \brief The editor as the program builds it, on a project in a scratch folder: generated models,
 * copies of files of the graphics checkout with their textures, and the helpers of the integration
 * tests (open a model, the document behind it, the frames of the view, a texture chooser that
 * answers without a dialog).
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

#ifndef NL_MATERIAL_EDITOR_INTEGRATION_SUPPORT_H
#define NL_MATERIAL_EDITOR_INTEGRATION_SUPPORT_H

#include <QColor>
#include <QImage>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "editor_app.h"
#include "editor_settings.h"
#include "test_tree.h"
#include "ui/edit_interfaces.h"
#include "ui/material_rollouts.h"
#include "viewport/viewport_options.h"

class CDocumentBindingDocument;
class CMainWindow;
class CSessionController;

namespace NLMTLDOC {
class CDocument;
}

/// The corpus files the integration tests copy (relative to NEL_GRAPHICS_DIR).
namespace NLMTLCORPUS {
/// A textured static mesh with NeL Materials in a Multi/Sub-Object (a landing stage).
extern const char *Building;
/// A static mesh with a Standard and a NeL material (a waterfall chute).
extern const char *StaticMesh;
/// A water surface, a waterfall with an animated texture matrix and a Multi/Sub-Object.
extern const char *Waterfall;
/// Eight water shapes of one NeL water material.
extern const char *Water;
/// A plant with multi bitmap textures (the seasons).
extern const char *MultiBitmap;
/// A skinned character part with Multi/Sub-Objects.
extern const char *Character;
}

/// NEL_GRAPHICS_DIR without a trailing slash, empty when it is not set or not a folder.
QString corpusGraphics();

/**
 * A project in a scratch folder of the build tree: '.nel', a build workspace with the texture folders and
 * what the tests put in. Removed with the object.
 */
class CIntegrationProject
{
public:
	CIntegrationProject();

	QString root() const { return m_Scratch.filePath("project"); }
	QString graphics() const { return m_Scratch.filePath("project/graphics"); }
	QString file(const QString &relative) const { return graphics() + "/" + relative; }
	const CScratchDir &scratch() const { return m_Scratch; }

	/// A cube of two materials as OBJ + MTL ('Wood' with wood.png beside it, 'Stone' without a
	/// texture) and its texture; returns the OBJ's path.
	QString writeObjModel(const QString &relative);
	/// A glTF of two quads, materials 'Red' (double-sided) and 'Blue'; returns its path.
	QString writeGltfModel(const QString &relative);
	/// A glTF of two pale quads standing side by side (nodes 'Left' at x -0.6 and 'Right' at x 0.6,
	/// facing -Y, 1 m wide and high) and two point lights of KHR_lights_punctual in front of them:
	/// 'RedLamp' at (-0.6, -0.4, 0.5) and 'BlueLamp' at (0.6, -0.4, 0.5), intensity 2, range 1 (each
	/// reaches the pivot of its own quad only); returns its path.
	QString writeLitGltfModel(const QString &relative);
	/// A texture of two colours in checks (TGA or PNG by the extension); returns its path.
	QString writeTexture(const QString &relative, const QColor &a, const QColor &b);

	/// Copies a file of the graphics checkout (NEL_GRAPHICS_DIR) to the same place in this project,
	/// with every texture its materials name that resolves there, and the .ps file of each particle
	/// system its nodes place with the textures of its particles; the texture folders of the checkout that
	/// hold one become texture folders here (MapSourceDirectories of the workspace project
	/// TextureWorkspaceProject), those of the .ps files particle folders (PsSourceDirectories of the
	/// workspace project ParticleWorkspaceProject). False with the reason without the checkout or the file.
	bool copyCorpusFile(const QString &relative, QString &error);
	/// The workspace project that lists the texture folders.
	static constexpr const char *TextureWorkspaceProject = "integration/textures";
	/// The workspace project that lists the particle folders of the copied files.
	static constexpr const char *ParticleWorkspaceProject = "integration/particles";
	/// The files copied by copyCorpusFile (relative to the graphics folder).
	const QStringList &copiedFiles() const { return m_Copied; }

	/// The projects of the build workspace that list the texture folders ("textures" and the folders of copied textures) and the
	/// particle folders.
	void writeConfig();
	/// The folder of the build workspace.
	QString workspace() const { return root() + "/leveldesign/workspace"; }
	/// A project of the build workspace: '<root>/leveldesign/workspace/<project>/directories.py' with the text.
	void writeWorkspaceProject(const QString &project, const QString &text);
	/// Its '<root>/leveldesign/workspace/<project>/process.py' with the text.
	void writeWorkspaceProcess(const QString &project, const QString &text);

private:
	CScratchDir m_Scratch;
	QStringList m_TextureFolders;
	QStringList m_Copied;
	QStringList m_ParticleFolders;
};

/// A texture chooser that never shows a dialog: it answers with the file set before.
class CFakeTextureChooser : public ITextureChooser
{
public:
	bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) override;
	void showInFolder(const QString &file) override;

	QString Answer;
	int Asked = 0;
	QString LastCurrent;
};

/**
 * The editor of a run (CEditorApp: the session of the document model, its binding, the window) on
 * an integration project, the window shown on the offscreen platform with its view drawing into a
 * hidden window. The probe runs the editor's executable; the selection does not flash, so that
 * two frames of the same state are equal.
 */
class CEditorFixture
{
public:
	explicit CEditorFixture(TViewportDriver driver = ViewportOpenGl);
	~CEditorFixture();

	CIntegrationProject Project;

	/// Shows the window at a size (call after the files are in place); stateProject states the project as --root
	/// does, else it is found from the files opened.
	bool start(QString &error, bool stateProject = true, const QSize &size = QSize(1280, 800));

	CEditorApp *app() const { return m_App.get(); }
	/// The settings of the run (a file of the scratch folder).
	CEditorSettings &settings() { return m_Settings; }
	CMainWindow *window() const;
	CSessionController *controller() const;
	CFakeTextureChooser &chooser() { return m_Chooser; }

	/// Opens a model of the project as File > Open does and waits until it is shown (true) or failed (false,
	/// with the reason).
	bool open(const QString &relative, QString &error, int msecs = 120000);
	/// The same for any file (absolute path).
	bool openFile(const QString &path, QString &error, int msecs = 120000);
	/// Waits until the scene of a file is shown (true) or failed (false, with the reason).
	bool waitOpen(const QString &path, QString &error, int msecs = 120000);
	/// The shown model and its document.
	IEditorDocument *active() const;
	NLMTLDOC::CDocument *document() const;
	NLMTLDOC::CDocument *document(const QString &relative) const;

	/// The id of a material of the shown model by name (a sub-material included); 0 when none.
	TMaterialId material(const QString &name) const;
	/// The material selected for the Material panel and its edit target.
	IMaterialEditTarget *target() const;
	const NLMTL::CMaterialParams &params() const;
	CMaterialRollouts *rollouts() const;

	/// A frame of the view (device pixels); null without a driver.
	QImage frame();
	bool viewReady() const;

	/// Waits for the loads of the open models (a revert in the background) and the posted work of the
	/// window (rebuilds, samples) to be done.
	void settle(int msecs = 300);

private:
	QSettings m_Store;
	CEditorSettings m_Settings;
	std::unique_ptr<CEditorApp> m_App;
	CFakeTextureChooser m_Chooser;
	TViewportDriver m_Driver;
};

/// Runs the event loop until the condition holds or the time runs out.
bool waitUntil(const std::function<bool()> &condition, int msecs);

/// The number of pixels of two images of the same size that differ by more than a tolerance on a
/// channel.
int differingPixels(const QImage &a, const QImage &b, int tolerance = 8);
/// The number of pixels of an image that are not the background colour.
int foregroundPixels(const QImage &image, const QColor &background);

#endif // NL_MATERIAL_EDITOR_INTEGRATION_SUPPORT_H
