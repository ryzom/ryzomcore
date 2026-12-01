// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "stdpch.h"
#include "render_pages.h"

#include "client_config_dialog.h"

#include "nel/misc/i18n.h"

namespace {
/// The names of the pages in the file names, indexed by TPage
const char *s_PageNames[CLIENT_CONFIG::PageCount] = {
	"general",
	"display",
	"display_details",
	"display_advanced",
	"sound",
	"system_info",
	"opengl_info",
	"direct3d_info"
};

/// Lays the widget out as showing it would, without showing it
void prepare(QWidget *widget)
{
	widget->ensurePolished();
	if (widget->layout() != NULL)
		widget->layout()->activate();
	widget->adjustSize();
	QCoreApplication::sendPostedEvents();
}

/// The labels and buttons of the widget that are too narrow for their text
QStringList findClippedTexts(QWidget *root)
{
	QStringList clipped;
	const QList<QWidget *> children = root->findChildren<QWidget *>();
	for (QWidget *child : children)
	{
		if (!child->isVisibleTo(root))
			continue;
		QLabel *label = qobject_cast<QLabel *>(child);
		if (label != NULL && (label->wordWrap() || label->text().isEmpty()))
			continue;
		if (label == NULL && qobject_cast<QAbstractButton *>(child) == NULL)
			continue;
		if (child->sizeHint().width() > child->width())
			clipped << QStringLiteral("%1 (%2 of %3 pixels)").arg(child->objectName()).arg(child->width()).arg(child->sizeHint().width());
	}
	return clipped;
}

bool grabTo(QWidget *widget, const QString &fileName, QTextStream &report)
{
	prepare(widget);
	QPixmap pixmap = widget->grab();
	bool saved = pixmap.save(fileName, "PNG");
	report << QFileInfo(fileName).fileName() << "\t" << widget->width() << "x" << widget->height();
	if (!saved)
		report << "\tNOT WRITTEN";
	const QStringList clipped = findClippedTexts(widget);
	if (!clipped.isEmpty())
		report << "\ttexts that do not fit: " << clipped.join(QStringLiteral(", "));
	report << "\n";
	return saved;
}
}

int renderPages(CClientConfigDialog &dialog, const QString &directory, const QStringList &languages)
{
	QDir dir(directory);
	if (!dir.mkpath(QStringLiteral(".")))
	{
		nlwarning("Can't make the directory '%s' for the pictures of the pages", directory.toUtf8().constData());
		return 1;
	}

	QFile reportFile(dir.filePath(QStringLiteral("render_pages.txt")));
	if (!reportFile.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		nlwarning("Can't write '%s'", reportFile.fileName().toUtf8().constData());
		return 1;
	}
	QTextStream report(&reportFile);
	report << "Qt " << qVersion() << ", platform " << QGuiApplication::platformName() << ", style " << QApplication::style()->objectName() << "\n";

	QStringList codes = languages;
	if (codes.isEmpty())
		codes << QString::fromUtf8(NLMISC::CI18N::getCurrentLanguageCode().c_str());

	bool ok = true;
	for (const QString &code : codes)
	{
		if (!dialog.showLanguage(code))
		{
			report << code << "\tNO TEXTS\n";
			ok = false;
			continue;
		}

		for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		{
			CLIENT_CONFIG::TPage page = (CLIENT_CONFIG::TPage)i;
			if (!dialog.hasPage(page))
				continue;
			dialog.showPage(page);
			QString fileName = QStringLiteral("%1_%2_%3.png").arg(code).arg(i).arg(QLatin1String(s_PageNames[i]));
			ok = grabTo(&dialog, dir.filePath(fileName), report) && ok;
		}

		QDialog *about = dialog.createAboutDialog();
		ok = grabTo(about, dir.filePath(QStringLiteral("%1_about.png").arg(code)), report) && ok;
		delete about;
	}

	return ok ? 0 : 1;
}
