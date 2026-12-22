/**
 * \file editor_settings.cpp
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

#include "editor_settings.h"

#include <QColor>
#include <QDir>
#include <QSettings>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

const int CEditorSettings::MaxRecentFiles;
const int CEditorSettings::MaxExportFolders;

namespace {

QString colourText(const NLMISC::CRGBA &colour)
{
	return QColor(colour.R, colour.G, colour.B).name();
}

NLMISC::CRGBA colourValue(const QSettings *store, const QString &key, const NLMISC::CRGBA &defaultColour, QStringList &problems)
{
	const QVariant value = store->value(key);
	if (!value.isValid())
		return defaultColour;
	const QColor colour(value.toString());
	if (!colour.isValid())
	{
		problems << QString("Settings: '%1' in '%2' is '%3', not a color (#rrggbb); the default is used until it is set again")
		                .arg(key, store->fileName(), value.toString());
		return defaultColour;
	}
	return NLMISC::CRGBA((uint8)colour.red(), (uint8)colour.green(), (uint8)colour.blue());
}

/// A number within bounds; `what` names it in the problem ("an angle", "a distance").
float numberValue(const QSettings *store, const QString &key, float defaultValue, float minimum, float maximum, const char *what, const char *unit,
    QStringList &problems)
{
	const QVariant value = store->value(key);
	if (!value.isValid())
		return defaultValue;
	bool ok = false;
	const float number = value.toFloat(&ok);
	if (!ok || !std::isfinite(number) || number < minimum || number > maximum)
	{
		problems << QString("Settings: '%1' in '%2' is '%3', not %4 from %5 to %6%7; the default is used until it is set again")
		                .arg(key, store->fileName(), value.toString(), QString::fromLatin1(what), QString::number(minimum), QString::number(maximum),
		                    QString::fromLatin1(unit));
		return defaultValue;
	}
	return number;
}

uint countValue(const QSettings *store, const QString &key, uint defaultValue, uint minimum, uint maximum, QStringList &problems)
{
	const QVariant value = store->value(key);
	if (!value.isValid())
		return defaultValue;
	bool ok = false;
	const int number = value.toString().trimmed().toInt(&ok);
	if (!ok || number < (int)minimum || number > (int)maximum)
	{
		problems << QString("Settings: '%1' in '%2' is '%3', not a whole number from %4 to %5; the default is used until it is set again")
		                .arg(key, store->fileName(), value.toString(), QString::number(minimum), QString::number(maximum));
		return defaultValue;
	}
	return (uint)number;
}

/// The key of a field of a built-in light: "lighting/<id>/<field>".
QString lightKey(const SLight &light, const char *field)
{
	return QString("lighting/%1/%2").arg(QString::fromStdString(light.Id), QString::fromLatin1(field));
}

bool switchValue(const QSettings *store, const QString &key, bool defaultValue, QStringList &problems)
{
	const QVariant value = store->value(key);
	if (!value.isValid())
		return defaultValue;
	const QString text = value.toString().trimmed().toLower();
	if (text == QLatin1String("true") || text == QLatin1String("1"))
		return true;
	if (text == QLatin1String("false") || text == QLatin1String("0"))
		return false;
	problems << QString("Settings: '%1' in '%2' is '%3', not true or false; the default is used until it is set again")
	                .arg(key, store->fileName(), value.toString());
	return defaultValue;
}

} // namespace

QStringList CEditorSettings::takeProblems()
{
	QStringList problems = m_Problems;
	m_Problems.clear();
	problems.removeDuplicates();
	return problems;
}

CEditorSettings::CEditorSettings(QSettings *store, QObject *parent)
    : QObject(parent)
    , m_Store(store)
{
	dropObsolete();
}

void CEditorSettings::dropObsolete()
{
	// the Browse and Models panels went, and the project is found from the file opened
	if (m_Store->contains("browse/lastFolders"))
		m_Store->remove("browse");
	if (m_Store->contains("project/recentRoots"))
		m_Store->remove("project/recentRoots");
	// the left column held Browse, Models and Materials; it holds Scene and Materials now
	if (m_Store->contains("splitters/left"))
		m_Store->remove("splitters/left");
	// the Materials panel went from under the Scene panel to a tab of the panel at the bottom, which held the Messages
	// and the Log tab (the Console tab now) under the view alone and was closed when never set: what was kept of that panel is of another one
	if (m_Store->contains("splitters/sceneMaterials"))
		m_Store->remove("splitters/sceneMaterials");
	if (m_Store->contains("splitters/bottomPanelHeight"))
		m_Store->remove("splitters/bottomPanelHeight");
	if (m_Store->contains("view/bottomPanel/shown") || m_Store->contains("view/bottomPanel/tab"))
		m_Store->remove("view/bottomPanel");
}

QSettings *CEditorSettings::createUserStore(QObject *parent)
{
	return new QSettings("Ryzom Core", "nl_material_editor", parent);
}

QByteArray CEditorSettings::windowGeometry() const
{
	return m_Store->value("window/geometry").toByteArray();
}

void CEditorSettings::setWindowGeometry(const QByteArray &geometry)
{
	m_Store->setValue("window/geometry", geometry);
}

QList<int> CEditorSettings::splitterSizes(const QString &splitter) const
{
	QList<int> sizes;
	const QVariantList values = m_Store->value("splitters/" + splitter).toList();
	for (const QVariant &value : values)
		sizes.append(value.toInt());
	return sizes;
}

void CEditorSettings::setSplitterSizes(const QString &splitter, const QList<int> &sizes)
{
	QVariantList values;
	for (int size : sizes)
		values.append(size);
	m_Store->setValue("splitters/" + splitter, values);
}

void CEditorSettings::clearLayout()
{
	m_Store->remove("window");
	m_Store->remove("splitters");
}

QStringList CEditorSettings::recentFiles() const
{
	return m_Store->value("files/recent").toStringList();
}

void CEditorSettings::addRecentFile(const QString &file)
{
	QStringList files = recentFiles();
	for (int i = files.size() - 1; i >= 0; --i)
	{
#ifdef Q_OS_WIN
		if (files[i].compare(file, Qt::CaseInsensitive) == 0)
#else
		if (files[i] == file)
#endif
			files.removeAt(i);
	}
	files.prepend(file);
	while (files.size() > MaxRecentFiles)
		files.removeLast();
	m_Store->setValue("files/recent", files);
	emit changed();
}

void CEditorSettings::clearRecentFiles()
{
	m_Store->remove("files/recent");
	emit changed();
}

QString CEditorSettings::openFolder() const
{
	return m_Store->value("files/openFolder").toString();
}

void CEditorSettings::setOpenFolder(const QString &folder)
{
	m_Store->setValue("files/openFolder", folder);
}

bool CEditorSettings::materialSectionOpen(const QString &section, bool defaultOpen) const
{
	return switchValue(m_Store, "materials/" + section + "Open", defaultOpen, m_Problems);
}

void CEditorSettings::setMaterialSectionOpen(const QString &section, bool open)
{
	m_Store->setValue("materials/" + section + "Open", open);
}

uint CEditorSettings::sceneKinds() const
{
	// every kind of the Scene panel (eleven groups) by default
	return countValue(m_Store, "scene/kinds", 0x7ff, 0, 0x7ff, m_Problems);
}

void CEditorSettings::setSceneKinds(uint kinds)
{
	m_Store->setValue("scene/kinds", (int)kinds);
}

bool CEditorSettings::sceneMeshesOnly() const
{
	return switchValue(m_Store, "scene/meshesOnly", false, m_Problems);
}

void CEditorSettings::setSceneMeshesOnly(bool meshesOnly)
{
	m_Store->setValue("scene/meshesOnly", meshesOnly);
}

TViewportDriver CEditorSettings::driver() const
{
	TViewportDriver driver = ViewportOpenGl;
	const QString name = m_Store->value("viewport/driver", "opengl").toString();
	if (!viewportDriverFromName(name.toStdString(), driver))
		m_Problems << QString("Settings: the driver '%1' in '%2' is not one of opengl, opengl3, direct3d; OpenGL is used until one is chosen")
		                  .arg(name, m_Store->fileName());
	return driver;
}

void CEditorSettings::setDriver(TViewportDriver driver)
{
	m_Store->setValue("viewport/driver", QString(viewportDriverName(driver)));
	emit changed();
}

SViewportOptions CEditorSettings::viewportOptions() const
{
	const SViewportOptions defaults;
	SViewportOptions options;
	options.Background = colourValue(m_Store, "viewport/background", defaults.Background, m_Problems);
	options.Grid = switchValue(m_Store, "viewport/grid", defaults.Grid, m_Problems);
	const QString surface = m_Store->value("viewport/surface", QString(surfaceModeName(defaults.Surface))).toString();
	if (!surfaceModeFromName(surface.toStdString(), options.Surface))
		m_Problems << QString("Settings: the surfaces '%1' in '%2' are not one of shaded, shaded_wire, wire; the view draws them shaded until one is chosen")
		                  .arg(surface, m_Store->fileName());
	const QString textures = m_Store->value("viewport/textures", QString(textureModeName(defaults.Textures))).toString();
	if (!textureModeFromName(textures.toStdString(), options.Textures))
		m_Problems << QString("Settings: the textures '%1' in '%2' are not one of textured, checker, off; the view shows the textures until one is chosen")
		                  .arg(textures, m_Store->fileName());
	options.Outline = switchValue(m_Store, "viewport/outline", defaults.Outline, m_Problems);
	// the level of detail the view draws: finest or distance (a numbered level is of the session)
	const QString lod = m_Store->value("viewport/lod", QString::fromStdString(lodText(defaults.Lod))).toString();
	if ((lod != "finest" && lod != "distance") || !lodFromText(lod.toStdString(), options.Lod))
	{
		m_Problems << QString("Settings: the LOD level '%1' in '%2' is not one of finest, distance; the view shows the finest level until one is chosen")
		                  .arg(lod, m_Store->fileName());
		options.Lod = defaults.Lod;
	}
	// the categories of the view filter by their words, "everything" or "none" (the two words the switch before the
	// filter wrote, exported and everything, are the two presets and mean what they meant)
	// (an ini file holds words with commas between them as a list unless they are quoted)
	const QVariant stored = m_Store->value("viewport/show", QString::fromStdString(showMaskText(defaults.Shown)));
	const QString show = stored.userType() == QMetaType::QStringList ? stored.toStringList().join(',') : stored.toString();
	// the set of boxes the text was written for: a text without a version is of the first filter, whose one box
	// "portals" was the portals and the clusters, and is read as its writer meant it (showMaskFromSettings)
	uint version = 1;
	if (m_Store->contains("viewport/show_version"))
	{
		bool number = false;
		const int stated = m_Store->value("viewport/show_version").toInt(&number);
		if (!number || stated < 1 || stated > (int)ShowTextVersion)
			m_Problems << QString("Settings: the version '%1' of the view's 'show' in '%2' is not a number from 1 to %3 (a newer version of the "
			                      "editor may have written it); its words are read as this version writes them")
			                  .arg(m_Store->value("viewport/show_version").toString(), m_Store->fileName())
			                  .arg(ShowTextVersion);
		version = number && stated >= 1 && stated <= (int)ShowTextVersion ? (uint)stated : ShowTextVersion;
	}
	std::string unknown;
	if (!showMaskFromSettings(show.toStdString(), version, options.Shown, unknown))
		m_Problems << QString("Settings: '%1' in the view's '%2' of '%3' is none of %4, everything, none; the view shows the exported shapes until "
		                      "a choice is made in View > Show")
		                  .arg(QString::fromStdString(unknown), show, m_Store->fileName(), QString::fromStdString(showCategoryNames()));
	return options;
}

void CEditorSettings::setViewportOptions(const SViewportOptions &options)
{
	m_Store->setValue("viewport/background", colourText(options.Background));
	m_Store->setValue("viewport/grid", options.Grid);
	m_Store->setValue("viewport/surface", QString(surfaceModeName(options.Surface)));
	m_Store->setValue("viewport/textures", QString(textureModeName(options.Textures)));
	m_Store->setValue("viewport/outline", options.Outline);
	// (a numbered level is of the session: the setting keeps what it had)
	if (options.Lod == LodFinest || options.Lod == LodByDistance)
		m_Store->setValue("viewport/lod", QString::fromStdString(lodText(options.Lod)));
	m_Store->setValue("viewport/show", QString::fromStdString(showMaskText(options.Shown)));
	m_Store->setValue("viewport/show_version", (int)ShowTextVersion);
	emit changed();
}

SLighting CEditorSettings::lighting() const
{
	SLighting lighting;
	lighting.Ambient = colourValue(m_Store, "lighting/ambient", lighting.Ambient, m_Problems);
	lighting.LightsPerModel = countValue(m_Store, "lighting/lightsPerModel", lighting.LightsPerModel, 1, SLighting::MostLightsPerModel, m_Problems);
	lighting.Lightmaps = switchValue(m_Store, "lighting/lightmaps", lighting.Lightmaps, m_Problems);
	if (m_Store->contains("lighting/lightmapSettings"))
	{
		const QString settings = m_Store->value("lighting/lightmapSettings").toString();
		if (!lightmapSettingsFromName(settings.toStdString(), lighting.LightmapSettings))
			m_Problems << QString("Settings: 'lighting/lightmapSettings' in '%1' is '%2', not one of project, fast; the lightmaps are calculated as the "
			                      "project builds them until one is chosen")
			                  .arg(m_Store->fileName(), settings);
	}
	for (SLight &light : lighting.Lights)
	{
		if (!light.builtin())
			continue;
		light.Enabled = switchValue(m_Store, lightKey(light, "enabled"), light.Enabled, m_Problems);
		light.Ambient = colourValue(m_Store, lightKey(light, "ambient"), light.Ambient, m_Problems);
		light.Diffuse = colourValue(m_Store, lightKey(light, "diffuse"), light.Diffuse, m_Problems);
		light.Specular = colourValue(m_Store, lightKey(light, "specular"), light.Specular, m_Problems);
		light.Azimuth = numberValue(m_Store, lightKey(light, "azimuth"), light.Azimuth, -360.f, 360.f, "an angle", " degrees", m_Problems);
		light.Elevation = numberValue(m_Store, lightKey(light, "elevation"), light.Elevation, -90.f, 90.f, "an angle", " degrees", m_Problems);
		light.Distance = numberValue(m_Store, lightKey(light, "distance"), light.Distance, MinLightDistance, MaxLightDistance, "a distance",
		    " scene radii", m_Problems);
		if (light.AtCamera)
		{
			light.AttenuationBegin = numberValue(m_Store, lightKey(light, "attenuationBegin"), light.AttenuationBegin, 0.f, MaxCameraLightRadius, "a radius",
			    " metres", m_Problems);
			light.AttenuationEnd = numberValue(m_Store, lightKey(light, "attenuationEnd"), light.AttenuationEnd, 0.f, MaxCameraLightRadius, "a radius",
			    " metres", m_Problems);
			// full light up to the first radius: the second one is never inside it
			light.AttenuationEnd = std::max(light.AttenuationEnd, light.AttenuationBegin);
		}
	}
	return lighting;
}

void CEditorSettings::setLighting(const SLighting &lighting)
{
	m_Store->setValue("lighting/ambient", colourText(lighting.Ambient));
	m_Store->setValue("lighting/lightsPerModel", (int)lighting.LightsPerModel);
	m_Store->setValue("lighting/lightmaps", lighting.Lightmaps);
	m_Store->setValue("lighting/lightmapSettings", QString::fromLatin1(lightmapSettingsName(lighting.LightmapSettings)));
	for (const SLight &light : lighting.Lights)
	{
		if (!light.builtin())
			continue;
		m_Store->setValue(lightKey(light, "enabled"), light.Enabled);
		m_Store->setValue(lightKey(light, "ambient"), colourText(light.Ambient));
		m_Store->setValue(lightKey(light, "diffuse"), colourText(light.Diffuse));
		m_Store->setValue(lightKey(light, "specular"), colourText(light.Specular));
		m_Store->setValue(lightKey(light, "azimuth"), light.Azimuth);
		m_Store->setValue(lightKey(light, "elevation"), light.Elevation);
		m_Store->setValue(lightKey(light, "distance"), light.Distance);
		if (light.AtCamera)
		{
			m_Store->setValue(lightKey(light, "attenuationBegin"), light.AttenuationBegin);
			m_Store->setValue(lightKey(light, "attenuationEnd"), light.AttenuationEnd);
		}
	}
	emit changed();
}

TTheme CEditorSettings::theme() const
{
	const int theme = m_Store->value("view/theme", (int)ThemeSystem).toInt();
	if (theme < ThemeSystem || theme > ThemeDark)
	{
		m_Problems << QString("Settings: the theme %1 in '%2' is not one of 0 (system), 1 (light), 2 (dark); the system theme is used "
		                      "until one is chosen")
		                  .arg(QString::number(theme), m_Store->fileName());
		return ThemeSystem;
	}
	return (TTheme)theme;
}

void CEditorSettings::setTheme(TTheme theme)
{
	m_Store->setValue("view/theme", (int)theme);
	emit changed();
}

void CEditorSettings::sync()
{
	m_Store->sync();
}

QByteArray CEditorSettings::textureDialogGeometry() const
{
	return m_Store->value("textureDialog/geometry").toByteArray();
}

void CEditorSettings::setTextureDialogGeometry(const QByteArray &geometry)
{
	m_Store->setValue("textureDialog/geometry", geometry);
}

QString CEditorSettings::textureDialogFolder() const
{
	return m_Store->value("textureDialog/folder").toString();
}

void CEditorSettings::setTextureDialogFolder(const QString &folder)
{
	m_Store->setValue("textureDialog/folder", folder);
}

QString CEditorSettings::textureDialogGroup() const
{
	return m_Store->value("textureDialog/group").toString();
}

void CEditorSettings::setTextureDialogGroup(const QString &group)
{
	m_Store->setValue("textureDialog/group", group);
}

bool CEditorSettings::textureDialogSplitChannels() const
{
	return switchValue(m_Store, "textureDialog/splitChannels", false, m_Problems);
}

void CEditorSettings::setTextureDialogSplitChannels(bool split)
{
	m_Store->setValue("textureDialog/splitChannels", split);
}

bool CEditorSettings::bottomPanelShown() const
{
	return m_Store->value("view/tabs/bottomShown", true).toBool();
}

void CEditorSettings::setBottomPanelShown(bool shown)
{
	m_Store->setValue("view/tabs/bottomShown", shown);
}

int CEditorSettings::bottomPanelHeight() const
{
	return qMax(0, m_Store->value("splitters/bottomTabsHeight", 0).toInt());
}

void CEditorSettings::setBottomPanelHeight(int height)
{
	m_Store->setValue("splitters/bottomTabsHeight", height);
}

QString CEditorSettings::panelTab(const QString &panel) const
{
	return m_Store->value("view/tabs/" + panel).toString();
}

void CEditorSettings::setPanelTab(const QString &panel, const QString &tab)
{
	m_Store->setValue("view/tabs/" + panel, tab);
}

bool CEditorSettings::highlightSelection() const
{
	return m_Store->value("view/highlightSelection", true).toBool();
}

void CEditorSettings::setHighlightSelection(bool highlight)
{
	m_Store->setValue("view/highlightSelection", highlight);
}

bool CEditorSettings::navigationCube() const
{
	return switchValue(m_Store, "view/navigationCube", true, m_Problems);
}

void CEditorSettings::setNavigationCube(bool shown)
{
	m_Store->setValue("view/navigationCube", shown);
}

bool CEditorSettings::axes() const
{
	return switchValue(m_Store, "view/axes", true, m_Problems);
}

void CEditorSettings::setAxes(bool shown)
{
	m_Store->setValue("view/axes", shown);
}

bool CEditorSettings::whilePlaying(const QString &kind) const
{
	return switchValue(m_Store, "view/whilePlaying/" + kind, true, m_Problems);
}

void CEditorSettings::setWhilePlaying(const QString &kind, bool on)
{
	m_Store->setValue("view/whilePlaying/" + kind, on);
	emit changed();
}

bool CEditorSettings::panoplyEnabled() const
{
	return switchValue(m_Store, "view/panoply", false, m_Problems);
}

void CEditorSettings::setPanoplyEnabled(bool enabled)
{
	m_Store->setValue("view/panoply", enabled);
}

QMap<QString, QString> CEditorSettings::panoplyColors() const
{
	// "mask=color" entries; an entry of another form is not a color: left out, and said
	QMap<QString, QString> colors;
	for (const QString &entry : m_Store->value("view/panoplyColors").toStringList())
	{
		const int equals = entry.indexOf('=');
		if (equals > 0 && equals + 1 < entry.size())
			colors[entry.left(equals)] = entry.mid(equals + 1);
		else
			m_Problems << QString("Settings: '%1' in 'view/panoplyColors' of '%2' is not a panoply color (mask=color); it is left out until a color is chosen again")
			                  .arg(entry, m_Store->fileName());
	}
	return colors;
}

void CEditorSettings::setPanoplyColors(const QMap<QString, QString> &colors)
{
	QStringList entries;
	for (QMap<QString, QString>::const_iterator it = colors.constBegin(); it != colors.constEnd(); ++it)
		entries << it.key() + "=" + it.value();
	m_Store->setValue("view/panoplyColors", entries);
}

bool CEditorSettings::nelDataInFile() const
{
	return switchValue(m_Store, "models/nelDataInFile", false, m_Problems);
}

void CEditorSettings::setNelDataInFile(bool inFile)
{
	m_Store->setValue("models/nelDataInFile", inFile);
	emit changed();
}

namespace {

/// The key of a project in the list of export folders: its folder as the system compares paths.
QString projectKey(const QString &projectRoot)
{
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(projectRoot));
#ifdef Q_OS_WIN
	return clean.toLower();
#else
	return clean;
#endif
}

} // namespace

QString CEditorSettings::exportFolder(const QString &projectRoot) const
{
	// pairs of the project's folder and the export folder, the last chosen first
	const QStringList pairs = m_Store->value("export/folders").toStringList();
	const QString key = projectKey(projectRoot);
	for (int i = 0; i + 1 < pairs.size(); i += 2)
	{
		if (projectKey(pairs[i]) == key)
			return pairs[i + 1];
	}
	return QString();
}

void CEditorSettings::setExportFolder(const QString &projectRoot, const QString &folder)
{
	const QStringList pairs = m_Store->value("export/folders").toStringList();
	const QString key = projectKey(projectRoot);
	QStringList kept;
	kept << projectRoot << folder;
	for (int i = 0; i + 1 < pairs.size() && kept.size() < 2 * MaxExportFolders; i += 2)
	{
		if (projectKey(pairs[i]) != key)
			kept << pairs[i] << pairs[i + 1];
	}
	m_Store->setValue("export/folders", kept);
	emit changed();
}
