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
#include <QSettings>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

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
		problems << QString("Settings: '%1' in '%2' is '%3', not a colour (#rrggbb); the default is used until it is set again")
		                .arg(key, store->fileName(), value.toString());
		return defaultColour;
	}
	return NLMISC::CRGBA((uint8)colour.red(), (uint8)colour.green(), (uint8)colour.blue());
}

float angleValue(const QSettings *store, const QString &key, float defaultAngle, float minimum, float maximum, QStringList &problems)
{
	const QVariant value = store->value(key);
	if (!value.isValid())
		return defaultAngle;
	bool ok = false;
	const float angle = value.toFloat(&ok);
	if (!ok || !std::isfinite(angle) || angle < minimum || angle > maximum)
	{
		problems << QString("Settings: '%1' in '%2' is '%3', not an angle from %4 to %5 degrees; the default is used until it is set again")
		                .arg(key, store->fileName(), value.toString())
		                .arg(minimum)
		                .arg(maximum);
		return defaultAngle;
	}
	return angle;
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

QString CEditorSettings::lastFolder(const QString &project) const
{
	return m_Store->value("browse/lastFolders").toMap().value(project).toString();
}

void CEditorSettings::setLastFolder(const QString &project, const QString &folder)
{
	QVariantMap folders = m_Store->value("browse/lastFolders").toMap();
	folders.insert(project, folder);
	m_Store->setValue("browse/lastFolders", folders);
}

QStringList CEditorSettings::recentRoots() const
{
	return m_Store->value("project/recentRoots").toStringList();
}

void CEditorSettings::addRecentRoot(const QString &root)
{
	QStringList roots = recentRoots();
	roots.removeAll(root);
	roots.prepend(root);
	while (roots.size() > MaxRecentRoots)
		roots.removeLast();
	m_Store->setValue("project/recentRoots", roots);
	emit changed();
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
	options.KeyLight = switchValue(m_Store, "viewport/keyLight", defaults.KeyLight, m_Problems);
	options.KeyColor = colourValue(m_Store, "viewport/keyColor", defaults.KeyColor, m_Problems);
	options.AmbientColor = colourValue(m_Store, "viewport/ambientColor", defaults.AmbientColor, m_Problems);
	options.LightAzimuth = angleValue(m_Store, "viewport/lightAzimuth", defaults.LightAzimuth, -360.f, 360.f, m_Problems);
	options.LightElevation = angleValue(m_Store, "viewport/lightElevation", defaults.LightElevation, -90.f, 90.f, m_Problems);
	return options;
}

void CEditorSettings::setViewportOptions(const SViewportOptions &options)
{
	m_Store->setValue("viewport/background", colourText(options.Background));
	m_Store->setValue("viewport/keyLight", options.KeyLight);
	m_Store->setValue("viewport/keyColor", colourText(options.KeyColor));
	m_Store->setValue("viewport/ambientColor", colourText(options.AmbientColor));
	m_Store->setValue("viewport/lightAzimuth", options.LightAzimuth);
	m_Store->setValue("viewport/lightElevation", options.LightElevation);
	emit changed();
}

TTheme CEditorSettings::theme() const
{
	const int theme = m_Store->value("view/theme", (int)ThemeSystem).toInt();
	if (theme < ThemeSystem || theme > ThemeDark)
	{
		m_Problems << QString("Settings: the theme %1 in '%2' is not one of 0 (system), 1 (light), 2 (dark); the system theme is used "
		                      "until one is chosen")
		                  .arg(theme)
		                  .arg(m_Store->fileName());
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

bool CEditorSettings::highlightSelection() const
{
	return m_Store->value("view/highlightSelection", true).toBool();
}

void CEditorSettings::setHighlightSelection(bool highlight)
{
	m_Store->setValue("view/highlightSelection", highlight);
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
