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

// not in a final build (see main.cpp)
#if !FINAL_VERSION

#include "client_config_dialog.h"
#include "localize.h"

#include "nel/misc/i18n.h"

#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextLayout>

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
	"opengl3_info",
	"direct3d_info",
	"opengles3_info"
};

/// Lays the widget out as showing it would, without showing it
void prepare(QWidget *widget)
{
	widget->ensurePolished();
	if (widget->layout() != nullptr)
		widget->layout()->activate();
	widget->adjustSize();
	QCoreApplication::sendPostedEvents();
}

int textWidth(const QWidget *widget, const QString &text)
{
	return widget->fontMetrics().horizontalAdvance(text);
}

/// "Segoe UI 9 pt", with what makes a font stand out
QString describeFont(const QFont &font)
{
	QFontInfo info(font);
	QString description = QStringLiteral("%1 %2 pt").arg(info.family()).arg(info.pointSizeF());
	if (info.bold())
		description += QStringLiteral(" bold");
	if (info.italic())
		description += QStringLiteral(" italic");
	return description;
}

/// The fonts of the dialog, one line for each font with the kinds of widgets that have it: all the texts are meant
/// to be in the font of the system, the page name in the title bar and the pages at the top of the tree apart
void reportFonts(CClientConfigDialog &dialog, QTextStream &report)
{
	QMap<QString, QStringList> fonts;
	const QList<QWidget *> children = dialog.findChildren<QWidget *>();
	for (QWidget *child : children)
	{
		QString kind = QLatin1String(child->metaObject()->className());
		if (child == dialog.categoryLabel)
			kind = QStringLiteral("page name in the title bar");
		QStringList &kinds = fonts[describeFont(child->font())];
		if (!kinds.contains(kind))
			kinds << kind;
	}
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		QTreeWidgetItem *item = dialog.pageItem((CLIENT_CONFIG::TPage)i);
		QFont itemFont = item->data(0, Qt::FontRole).isValid() ? item->font(0) : dialog.treeWidget->font();
		QString kind = item->parent() == nullptr ? QStringLiteral("page at the top of the tree") : QStringLiteral("page under another in the tree");
		QStringList &kinds = fonts[describeFont(itemFont)];
		if (!kinds.contains(kind))
			kinds << kind;
	}
	fonts[describeFont(QApplication::font("QMessageBox"))] << QStringLiteral("message boxes");

	QDialog *about = dialog.createAboutDialog();
	const QList<QWidget *> aboutChildren = about->findChildren<QWidget *>();
	for (QWidget *child : aboutChildren)
	{
		QString kind = QStringLiteral("About box ") + QLatin1String(child->metaObject()->className());
		QStringList &kinds = fonts[describeFont(child->font())];
		if (!kinds.contains(kind))
			kinds << kind;
	}
	delete about;

	report << "\nFonts\n";
	for (QMap<QString, QStringList>::const_iterator it = fonts.constBegin(); it != fonts.constEnd(); ++it)
		report << it.key() << "\t" << it.value().join(QStringLiteral(", ")) << "\n";
}

/// One text that does not fit its place
struct CMisfit
{
	QString Widget;
	QString Key;
	QString Text;
	QString Reason;
};

void addMisfit(QList<CMisfit> &misfits, const QWidget *widget, const QString &key, const QString &text, const QString &reason)
{
	CMisfit misfit;
	misfit.Widget = widget->objectName();
	misfit.Key = key.isEmpty() ? QStringLiteral("-") : key;
	misfit.Text = text;
	misfit.Text.replace(QLatin1Char('\n'), QLatin1Char(' '));
	misfit.Reason = reason;
	misfits << misfit;
}

/// The texts of the dialog, as it is laid out, that are cut, elided or squeezed. The page name in the title bar and
/// the names of the tree are known by the key of their page.
QList<CMisfit> findMisfits(CClientConfigDialog &dialog, CLIENT_CONFIG::TPage page)
{
	QList<CMisfit> misfits;
	const QList<QWidget *> children = dialog.findChildren<QWidget *>();
	for (QWidget *child : children)
	{
		if (!child->isVisibleTo(&dialog))
			continue;
		QString key = child->property(Localize::KeyProperty).toString();

		if (QLabel *label = qobject_cast<QLabel *>(child))
		{
			if (label->text().isEmpty())
				continue;
			if (label == dialog.categoryLabel)
				key = QLatin1String(CLIENT_CONFIG::Pages[page].TextKey);
			if (label->wordWrap())
			{
				// the lines the text takes at the width the label has
				int needed = label->heightForWidth(label->width());
				if (needed > label->height())
					addMisfit(misfits, label, key, label->text(), QStringLiteral("wraps to %1 pixels of height, has %2").arg(needed).arg(label->height()));
				// a word wider than the label
				int minimumWidth = label->minimumSizeHint().width();
				if (minimumWidth > label->width())
					addMisfit(misfits, label, key, label->text(), QStringLiteral("a word needs %1 pixels of width, has %2").arg(minimumWidth).arg(label->width()));
			}
			else if (label->sizeHint().width() > label->width())
			{
				addMisfit(misfits, label, key, label->text(), QStringLiteral("needs %1 pixels of width, has %2").arg(label->sizeHint().width()).arg(label->width()));
			}
		}
		else if (QPushButton *button = qobject_cast<QPushButton *>(child))
		{
			if (button->sizeHint().width() > button->width())
				addMisfit(misfits, button, key, button->text(), QStringLiteral("needs %1 pixels of width, has %2").arg(button->sizeHint().width()).arg(button->width()));
		}
		else if (QGroupBox *groupBox = qobject_cast<QGroupBox *>(child))
		{
			int needed = textWidth(groupBox, groupBox->title()) + 2 * groupBox->style()->pixelMetric(QStyle::PM_LayoutLeftMargin, nullptr, groupBox);
			if (needed > groupBox->width())
				addMisfit(misfits, groupBox, key, groupBox->title(), QStringLiteral("needs %1 pixels of width, has %2").arg(needed).arg(groupBox->width()));
		}
		else if (QComboBox *comboBox = qobject_cast<QComboBox *>(child))
		{
			// the room of the text in the box, without its arrow
			QStyleOptionComboBox option;
			option.initFrom(comboBox);
			int room = comboBox->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, comboBox).width();
			for (int i = 0; i < comboBox->count(); ++i)
			{
				int needed = textWidth(comboBox, comboBox->itemText(i));
				if (needed > room)
					addMisfit(misfits, comboBox, key, comboBox->itemText(i), QStringLiteral("needs %1 pixels of width, has %2").arg(needed).arg(room));
			}
		}
		else if (QTreeWidget *tree = qobject_cast<QTreeWidget *>(child))
		{
			for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
			{
				QTreeWidgetItem *item = dialog.pageItem((CLIENT_CONFIG::TPage)i);
				if (item->isHidden())
					continue;
				// the place of the text of the item, which the tree elides when it is too narrow
				QRect itemRect = tree->visualItemRect(item);
				int needed = QFontMetrics(item->font(0)).horizontalAdvance(item->text(0)) + 2 * (tree->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, tree) + 1);
				int room = tree->viewport()->width() - itemRect.left();
				if (needed > room)
					addMisfit(misfits, tree, QLatin1String(CLIENT_CONFIG::Pages[i].TextKey), item->text(0), QStringLiteral("elided: needs %1 pixels of width, has %2").arg(needed).arg(room));
			}
		}

		// a control the layout made smaller than it can be
		if (qobject_cast<QLineEdit *>(child) != nullptr || qobject_cast<QComboBox *>(child) != nullptr || qobject_cast<QSlider *>(child) != nullptr
		    || qobject_cast<QCheckBox *>(child) != nullptr || qobject_cast<QRadioButton *>(child) != nullptr || qobject_cast<QPushButton *>(child) != nullptr)
		{
			QSize minimum = child->minimumSizeHint();
			if (minimum.height() > child->height())
				addMisfit(misfits, child, key, QString(), QStringLiteral("squeezed: needs %1 pixels of height, has %2").arg(minimum.height()).arg(child->height()));
		}
	}
	return misfits;
}

/// The places of the widgets of a window as it is laid out, in the units of the form: one line for each widget
/// that has a name and is shown, with whether it is enabled. For comparing the two tools by numbers.
void reportGeometry(QWidget *window, const QString &language, const QString &page, QTextStream &geometry)
{
	const QList<QWidget *> children = window->findChildren<QWidget *>();
	for (QWidget *child : children)
	{
		QString name = child->objectName();
		if (name.isEmpty() || name.startsWith(QLatin1String("qt_")) || !child->isVisibleTo(window))
			continue;
		// A page of the MFC tool is a dialog in the place of the stack, and a check box or radio button one control
		// of the system: the widget of a page and the two parts of such a button are left out, so that the two
		// tools list the same widgets (the button is listed by its container)
		if (name.endsWith(QLatin1String("_widget")) || name.endsWith(QLatin1String("CheckBox")) || name.endsWith(QLatin1String("RadioButton"))
		    || name.endsWith(QLatin1String("CheckBoxText")) || name.endsWith(QLatin1String("RadioButtonText")))
			continue;
		QPoint position = child->mapTo(window, QPoint(0, 0));
		geometry << language << "\t" << page << "\t" << name << "\t" << position.x() << "\t" << position.y() << "\t"
		         << child->width() << "\t" << child->height() << "\t" << (child->isEnabled() ? 1 : 0) << "\n";
	}
}

/// The same for the rows of the tree, each under the text key of its page
void reportTreeGeometry(CClientConfigDialog &dialog, const QString &language, const QString &page, QTextStream &geometry)
{
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		QTreeWidgetItem *item = dialog.pageItem((CLIENT_CONFIG::TPage)i);
		if (item->isHidden())
			continue;
		QRect itemRect = dialog.treeWidget->visualItemRect(item);
		QPoint position = dialog.treeWidget->viewport()->mapTo(&dialog, itemRect.topLeft());
		geometry << language << "\t" << page << "\t" << CLIENT_CONFIG::Pages[i].TextKey << "\t" << position.x() << "\t" << position.y() << "\t"
		         << itemRect.width() << "\t" << itemRect.height() << "\t1\n";
	}
}

bool grabTo(QWidget *widget, const QString &fileName, QTextStream &report)
{
	prepare(widget);
	QPixmap pixmap = widget->grab();
	bool saved = pixmap.save(fileName, "PNG");
	report << QFileInfo(fileName).fileName() << "\t" << widget->width() << "x" << widget->height();
	if (!saved)
		report << "\tNOT WRITTEN";
	report << "\n";
	return saved;
}
}

int renderPages(CClientConfigDialog &dialog, const QString &directory, const QStringList &languages)
{
	QDir dir(directory);
	if (!dir.mkpath(QStringLiteral(".")))
	{
		Localize::error(nullptr, QStringLiteral("Can't make the directory '%1' for the pictures of the pages").arg(directory), false);
		return 1;
	}

	QFile reportFile(dir.filePath(QStringLiteral("render_pages.txt")));
	if (!reportFile.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		Localize::error(nullptr, QStringLiteral("Can't write '%1'").arg(reportFile.fileName()), false);
		return 1;
	}
	QTextStream report(&reportFile);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	report.setCodec("UTF-8");
#endif
	report << "Qt " << qVersion() << ", platform " << QGuiApplication::platformName() << ", style " << QApplication::style()->objectName()
	       << ", scale " << dialog.devicePixelRatioF() << "\n";
	reportFonts(dialog, report);
	report << "\nPictures (the size of the dialog in the units of its form)\n";

	QFile geometryFile(dir.filePath(QStringLiteral("render_geometry.txt")));
	if (!geometryFile.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		Localize::error(nullptr, QStringLiteral("Can't write '%1'").arg(geometryFile.fileName()), false);
		return 1;
	}
	QTextStream geometry(&geometryFile);
	geometry << "language\tpage\twidget\tx\ty\twidth\theight\tenabled\n";

	QStringList codes = languages;
	if (codes.isEmpty())
		codes << QString::fromUtf8(NLMISC::CI18N::getCurrentLanguageCode().c_str());

	bool ok = true;
	QStringList misfitLines;
	QStringList reportLines;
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
			reportGeometry(&dialog, code, QLatin1String(s_PageNames[i]), geometry);
			reportTreeGeometry(dialog, code, QLatin1String(s_PageNames[i]), geometry);

			// The report of a driver comes broken into lines that fit its box (getDriverReportText): a line the
			// box breaks again is one that does not
			QPlainTextEdit *reportBox = dialog.CategoryStackedWidget->currentWidget()->findChild<QPlainTextEdit *>(QStringLiteral("reportBox"));
			if (reportBox != nullptr)
			{
				int textLines = 0;
				int shownLines = 0;
				for (QTextBlock block = reportBox->document()->begin(); block.isValid(); block = block.next())
				{
					++textLines;
					shownLines += block.layout() != nullptr ? qMax(1, block.layout()->lineCount()) : 1;
				}
				reportLines << QStringLiteral("%1\t%2\t%3\t%4%5").arg(code, QLatin1String(s_PageNames[i])).arg(textLines).arg(shownLines).arg(shownLines != textLines ? QStringLiteral("\tBROKEN AGAIN") : QString());
			}

			const QList<CMisfit> misfits = findMisfits(dialog, page);
			for (const CMisfit &misfit : misfits)
			{
				// the tree is the same on every page
				QString where = misfit.Widget == dialog.treeWidget->objectName() ? QStringLiteral("tree") : QLatin1String(s_PageNames[i]);
				QString line = QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6").arg(code, where, misfit.Key, misfit.Widget, misfit.Reason, misfit.Text);
				if (!misfitLines.contains(line))
					misfitLines << line;
			}
		}

		QDialog *about = dialog.createAboutDialog();
		ok = grabTo(about, dir.filePath(QStringLiteral("%1_about.png").arg(code)), report) && ok;
		reportGeometry(about, code, QStringLiteral("about"), geometry);
		delete about;
	}

	report << "\nTexts that do not fit (language, page, text key, widget, what is missing, text): " << misfitLines.size() << "\n";
	for (const QString &line : misfitLines)
		report << line << "\n";

	report << "\nReports of the drivers (language, page, lines of the text, lines the box shows them on)\n";
	for (const QString &line : reportLines)
		report << line << "\n";

	return ok ? 0 : 1;
}

#endif // !FINAL_VERSION
