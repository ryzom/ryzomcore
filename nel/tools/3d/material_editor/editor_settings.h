/**
 * \file editor_settings.h
 * \brief What the editor remembers per user: layout, folders, driver, view options, theme.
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

#ifndef NL_MATERIAL_EDITOR_EDITOR_SETTINGS_H
#define NL_MATERIAL_EDITOR_EDITOR_SETTINGS_H

#include "theme.h"
#include "viewport/lighting.h"
#include "viewport/viewport_options.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

class QSettings;

/**
 * The settings live in a QSettings the caller owns: the per-user store of the application
 * (createUserStore, QSettings("Ryzom Core", "nl_material_editor")), or a file of a test. Every
 * setter writes through.
 */
class CEditorSettings : public QObject
{
	Q_OBJECT

public:
	explicit CEditorSettings(QSettings *store, QObject *parent = nullptr);

	/// QSettings("Ryzom Core", "nl_material_editor").
	static QSettings *createUserStore(QObject *parent);

	static const int MaxRecentFiles = 12;

	/// Takes out what a store of an earlier version keeps that means nothing any more (the folder of the
	/// Browse panel, the recent project roots, the sizes of the left column of Browse and Models); the rest
	/// stays. The constructor does it.
	void dropObsolete();

	QByteArray windowGeometry() const;
	void setWindowGeometry(const QByteArray &geometry);
	/// Sizes of a splitter by its name; empty when none were saved.
	QList<int> splitterSizes(const QString &splitter) const;
	void setSplitterSizes(const QString &splitter, const QList<int> &sizes);
	/// Forgets the geometry and the splitter sizes.
	void clearLayout();

	/// The files opened, the last first (File > Open Recent).
	QStringList recentFiles() const;
	void addRecentFile(const QString &file);
	void clearRecentFiles();
	/// The folder File > Open showed last.
	QString openFolder() const;
	void setOpenFolder(const QString &folder);

	/// How a section of the Materials panel was left ("onNodes", "notOnNode"); the default when never.
	bool materialSectionOpen(const QString &section, bool defaultOpen) const;
	void setMaterialSectionOpen(const QString &section, bool open);
	/// The kinds the Scene panel shows (CSceneTreeModel::TKindGroup bits), and its Meshes Only.
	uint sceneKinds() const;
	void setSceneKinds(uint kinds);
	bool sceneMeshesOnly() const;
	void setSceneMeshesOnly(bool meshesOnly);

	TViewportDriver driver() const;
	void setDriver(TViewportDriver driver);

	SViewportOptions viewportOptions() const;
	void setViewportOptions(const SViewportOptions &options);

	/// The lighting of the view: the built-in lights (switch, colours, place), the global ambient,
	/// the per-model limit, the Lightmaps switch and the settings of its calculation. The lights of a
	/// file are not kept: they are on whenever a model opens. A value that cannot be used is a problem
	/// (takeProblems) and its default is taken.
	SLighting lighting() const;
	void setLighting(const SLighting &lighting);

	TTheme theme() const;
	void setTheme(TTheme theme);

	/// The Select Texture dialog: its geometry, the folder it showed last and the group it was shown in.
	QByteArray textureDialogGeometry() const;
	void setTextureDialogGeometry(const QByteArray &geometry);
	QString textureDialogFolder() const;
	void setTextureDialogFolder(const QString &folder);
	QString textureDialogGroup() const;
	void setTextureDialogGroup(const QString &group);
	/// Its switch Split RGB and Alpha (off by default)
	bool textureDialogSplitChannels() const;
	void setTextureDialogSplitChannels(bool split);

	/// The selected material flashes in the view (View > Highlight Selection).
	bool highlightSelection() const;
	void setHighlightSelection(bool highlight);

	/// The navigation cube at the top right of the view (View > Navigation Cube), on when never set.
	bool navigationCube() const;
	void setNavigationCube(bool shown);
	/// The axes at the bottom left of the view (View > Axes), on when never set.
	bool axes() const;
	void setAxes(bool shown);

	/// The panel of the tabs at the bottom of the window (Materials, Messages, Console): shown (the default), or its tab bar
	/// alone. Its height when shown is a size of the layout (Reset Layout forgets it); 0 when never set.
	bool bottomPanelShown() const;
	void setBottomPanelShown(bool shown);
	int bottomPanelHeight() const;
	void setBottomPanelHeight(int height);
	/// The tab a tabbed panel of the window shows, by the names of the panel ("bottom") and of the tab ("materials");
	/// empty when never set. A name the panel has no tab of is for the window to ignore.
	QString panelTab(const QString &panel) const;
	void setPanelTab(const QString &panel, const QString &tab);

	/// What moves by itself while the animation plays (View > While Playing), by name ("water"); on when never set. A
	/// value that is not a switch is a problem (takeProblems), and on is taken.
	bool whilePlaying(const QString &kind) const;
	void setWhilePlaying(const QString &kind, bool on);

	/// The panoply colors of the view (the Panoply drop-down): on or off, and the color chosen per mask of the
	/// panoply ("user" -> "U3"), the same for every project (the color ids are the game's).
	bool panoplyEnabled() const;
	void setPanoplyEnabled(bool enabled);
	QMap<QString, QString> panoplyColors() const;
	void setPanoplyColors(const QMap<QString, QString> &colors);

	/// Where a glTF model that holds NeL data in neither place keeps it: in the file itself, or in its
	/// sidecar (the default, which never rewrites the artist's file). The last choice of the Material
	/// panel's selector.
	bool nelDataInFile() const;
	void setNelDataInFile(bool inFile);

	/// The folder File > Export Scene wrote into last for the project of this root (its root folder, or its
	/// graphics folder for a project without one); empty when none was chosen for it. The last
	/// MaxExportFolders projects are kept.
	static const int MaxExportFolders = 32;
	QString exportFolder(const QString &projectRoot) const;
	void setExportFolder(const QString &projectRoot, const QString &folder);

	/// Writes what is pending to the store.
	void sync();

	/// The store, for the parts that keep their own keys in it (the open rollouts).
	QSettings *store() const { return m_Store; }

	/// The values read so far that were not usable (the key, the file, the value, what is used
	/// instead), once each; the list is empty afterwards. The window shows them.
	QStringList takeProblems();

signals:
	void changed();

private:
	QSettings *m_Store;
	mutable QStringList m_Problems;
};

#endif // NL_MATERIAL_EDITOR_EDITOR_SETTINGS_H
