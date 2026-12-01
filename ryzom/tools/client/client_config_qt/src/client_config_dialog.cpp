// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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
#include "client_config_dialog.h"

#include "general_settings_widget.h"
#include "display_settings_widget.h"
#include "display_settings_details_widget.h"
#include "display_settings_advanced_widget.h"
#include "sound_settings_widget.h"
#include "sys_info_widget.h"
#include "sys_info_opengl_widget.h"
#include "sys_info_d3d_widget.h"

#include "localize.h"
#include "system.h"

#include "client_config_common/localization.h"

#include <QtGui>
#include <QAction>
#include <QMessageBox>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
/// The pictures of TPageIcon
const char *s_IconNames[] = {
	":/resources/general_icon.png",
	":/resources/display_icon.png",
	":/resources/display_properties_icon.png",
	":/resources/display_config_icon.png",
	":/resources/sound_icon.png",
	":/resources/card_icon.png"
};

#ifdef Q_OS_WIN
/// The command of the About entry in the system menu, the one of the original tool (IDM_ABOUTBOX)
const UINT s_AboutCommand = 0x0010;
#endif
}

CClientConfigDialog::CClientConfigDialog(QWidget *parent)
    : QDialog(parent)
    , m_Modified(false)
    , m_AboutAction(NULL)
    , m_SystemMenuDone(false)
{
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

	setupUi(this);

	// the dialog keeps the size it is given, as the dialog of the original tool (updateSize)
	m_FormSize = size();
	m_PageSize = CategoryStackedWidget->minimumSize();
	m_TreeWidth = treeWidget->minimumWidth();
	m_CategoryLabelWidth = categoryLabel->minimumWidth();

	buttonBox->button(QDialogButtonBox::Ok)->setProperty(Localize::KeyProperty, "uiConfigOK");
	buttonBox->button(QDialogButtonBox::Cancel)->setProperty(Localize::KeyProperty, "uiConfigCancel");

	connect(buttonBox->button(QDialogButtonBox::Cancel), SIGNAL(clicked()), this, SLOT(reject()));
	connect(buttonBox->button(QDialogButtonBox::Ok), SIGNAL(clicked()), this, SLOT(onClickOK()));
	connect(applyButton, SIGNAL(clicked()), this, SLOT(onClickApply()));
	connect(defaultButton, SIGNAL(clicked()), this, SLOT(onClickDefault()));
	connect(playButton, SIGNAL(clicked()), this, SLOT(onClickPlay()));

	// The pages, and their tree: the pages at the top in bold
	CategoryStackedWidget->addWidget(new CGeneralSettingsWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CDisplaySettingsWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CDisplaySettingsDetailsWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CDisplaySettingsAdvancedWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CSoundSettingsWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CSysInfoWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CSysInfoOpenGLWidget(CategoryStackedWidget));
	CategoryStackedWidget->addWidget(new CSysInfoD3DWidget(CategoryStackedWidget));
	nlassert(CategoryStackedWidget->count() == CLIENT_CONFIG::PageCount);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		const CLIENT_CONFIG::CPageDesc &page = CLIENT_CONFIG::Pages[i];
		QTreeWidgetItem *item;
		if (page.Parent == CLIENT_CONFIG::PageNone)
		{
			item = new QTreeWidgetItem(treeWidget);
			QFont font = item->font(0);
			font.setBold(true);
			item->setFont(0, font);
		}
		else
		{
			item = new QTreeWidgetItem(m_Items[page.Parent]);
		}
		item->setData(0, Qt::UserRole, i);
		m_Items[i] = item;
	}
	treeWidget->expandAll();

	// no Direct3D, no page about it
	m_Items[CLIENT_CONFIG::PageDirect3DInfo]->setHidden(!hasPage(CLIENT_CONFIG::PageDirect3DInfo));

	// the game is started by Steam in a build for Steam
	playButton->setHidden(!CLIENT_CONFIG::canLaunchClient());

	for (int i = 0; i < CategoryStackedWidget->count(); i++)
	{
		// The sysinfo pages are not derived from CWidgetBase, so they don't have this signal!
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != NULL)
			connect(page, SIGNAL(changed()), this, SLOT(onSomethingChanged()));
	}
	connect(CategoryStackedWidget->widget(CLIENT_CONFIG::PageGeneral), SIGNAL(languageSelected(const QString &)),
	    this, SLOT(onLanguageSelected(const QString &)));

#ifndef Q_OS_WIN
	// The About box is in the system menu of the window on Windows (showEvent). Elsewhere it is in the context menu
	// of the dialog, and on F1.
	m_AboutAction = new QAction(this);
	m_AboutAction->setShortcut(QKeySequence(Qt::Key_F1));
	connect(m_AboutAction, SIGNAL(triggered()), this, SLOT(onAbout()));
	addAction(m_AboutAction);
	setContextMenuPolicy(Qt::ActionsContextMenu);
#endif

	reloadPages();
	retranslate();

	connect(treeWidget, SIGNAL(currentItemChanged(QTreeWidgetItem *, QTreeWidgetItem *)),
	    this, SLOT(onCurrentCategoryChanged(QTreeWidgetItem *)));
	treeWidget->setCurrentItem(m_Items[CLIENT_CONFIG::PageGeneral]);
	treeWidget->setFocus();

	setModified(false);
}

CClientConfigDialog::~CClientConfigDialog()
{
}

void CClientConfigDialog::reportConfigProblems()
{
	CLIENT_CONFIG::CCfgFile &config = CSystem::GetInstance().Config;
	std::vector<std::string> missing = config.takeMissingVariables();
	if (!missing.empty())
		Localize::error(this, QString::fromUtf8(CLIENT_CONFIG::getMissingVariablesText(config, missing).c_str()));
}

bool CClientConfigDialog::hasPage(CLIENT_CONFIG::TPage page) const
{
	if (page == CLIENT_CONFIG::PageDirect3DInfo)
		return CSystem::GetInstance().Hardware.getDirect3DInfo().Available;
	return true;
}

void CClientConfigDialog::showPage(CLIENT_CONFIG::TPage page)
{
	treeWidget->setCurrentItem(m_Items[page]);
}

bool CClientConfigDialog::showLanguage(const QString &languageCode)
{
	std::string error;
	if (!CLIENT_CONFIG::loadLanguage(CSystem::GetInstance().Config, languageCode.toUtf8().constData(), error))
	{
		Localize::error(this, QString::fromUtf8(error.c_str()));
		return false;
	}

	// the language list of the general page shows it
	CWidgetBase *general = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(CLIENT_CONFIG::PageGeneral));
	CLIENT_CONFIG::CSettings settings;
	general->save(settings);
	settings.LanguageCode = languageCode.toUtf8().constData();
	general->load(settings);

	retranslate();
	return true;
}

QDialog *CClientConfigDialog::createAboutDialog()
{
	// The About box of the original tool: its icon, the name with the version, the copyright, and OK at the right
	QDialog *dialog = new QDialog(this);
	dialog->setWindowFlags(dialog->windowFlags() & ~Qt::WindowContextHelpButtonHint);
	dialog->setWindowTitle(Localize::plainText("uiConfigAboutRyzomConfiguration"));

	QHBoxLayout *layout = new QHBoxLayout(dialog);
	layout->setSpacing(16);

	QLabel *icon = new QLabel(dialog);
	icon->setPixmap(windowIcon().pixmap(32, 32));
	layout->addWidget(icon, 0, Qt::AlignTop);

	QVBoxLayout *texts = new QVBoxLayout();
	texts->addWidget(new QLabel(QString::fromUtf8(CLIENT_CONFIG::getAboutVersionText().c_str()), dialog));
	texts->addWidget(new QLabel(QString::fromUtf8(CLIENT_CONFIG::getAboutCopyrightText().c_str()), dialog));
	texts->addStretch();
	layout->addLayout(texts, 1);

	QPushButton *ok = new QPushButton(Localize::text("uiConfigOK"), dialog);
	ok->setDefault(true);
	connect(ok, SIGNAL(clicked()), dialog, SLOT(accept()));
	layout->addWidget(ok, 0, Qt::AlignTop);

	layout->setSizeConstraint(QLayout::SetFixedSize);
	return dialog;
}

void CClientConfigDialog::reject()
{
	if (isOKToQuit())
		QDialog::reject();
}

void CClientConfigDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	updateSystemMenu();
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool CClientConfigDialog::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#else
bool CClientConfigDialog::nativeEvent(const QByteArray &eventType, void *message, long *result)
#endif
{
#ifdef Q_OS_WIN
	if (m_SystemMenuDone)
	{
		MSG *msg = static_cast<MSG *>(message);
		if (msg->message == WM_SYSCOMMAND && (msg->wParam & 0xFFF0) == s_AboutCommand)
		{
			// once the menu is gone
			QTimer::singleShot(0, this, SLOT(onAbout()));
			*result = 0;
			return true;
		}
	}
#endif
	return QDialog::nativeEvent(eventType, message, result);
}

void CClientConfigDialog::onClickOK()
{
	if (m_Modified && !saveChanges())
		return;

	QDialog::accept();
}

void CClientConfigDialog::onClickApply()
{
	saveChanges();
}

void CClientConfigDialog::onClickDefault()
{
	if (!Localize::question(this, Localize::text("uiConfigRestaureDefault")))
		return;

	// The configuration goes back to the default one, and is not saved yet
	CSystem::GetInstance().Config.revertToDefault();
	reloadPages();
	showLanguage(QString::fromUtf8(m_Settings.LanguageCode.c_str()));
	setModified(true);
	reportConfigProblems();
}

void CClientConfigDialog::onClickPlay()
{
	if (m_Modified && !saveChanges())
		return;

	const CLIENT_CONFIG::CStartup &startup = CSystem::GetInstance().Startup;
	if (!CLIENT_CONFIG::launchClient(startup))
	{
		Localize::error(this, Localize::text("uiConfigCantLaunch") + QLatin1Char('\n') + QString::fromUtf8(CLIENT_CONFIG::getClientFileName(startup).c_str()));
		return;
	}

	QDialog::accept();
}

void CClientConfigDialog::onCurrentCategoryChanged(QTreeWidgetItem *item)
{
	if (item == NULL)
		return;

	sint32 index = item->data(0, Qt::UserRole).toInt();

	if ((index < 0) || (index >= CLIENT_CONFIG::PageCount))
		return;

	CategoryStackedWidget->setCurrentIndex(index);
	categoryLabel->setText(item->text(0));
	topleftIcon->setPixmap(QPixmap(QString::fromUtf8(s_IconNames[CLIENT_CONFIG::Pages[index].Icon])));
}

void CClientConfigDialog::onSomethingChanged()
{
	setModified(true);
}

void CClientConfigDialog::onLanguageSelected(const QString &languageCode)
{
	// The tool is in the language of the game at once
	std::string error;
	if (!CLIENT_CONFIG::loadLanguage(CSystem::GetInstance().Config, languageCode.toUtf8().constData(), error))
	{
		Localize::error(this, QString::fromUtf8(error.c_str()));
		return;
	}
	retranslate();
}

void CClientConfigDialog::onAbout()
{
	QDialog *dialog = createAboutDialog();
	dialog->exec();
	delete dialog;
}

bool CClientConfigDialog::saveChanges()
{
	CSystem &system = CSystem::GetInstance();

	// First we tell the pages to save their changes into the settings, which go into the cached config file
	for (sint32 i = 0; i < CategoryStackedWidget->count(); i++)
	{
		// The system information pages are not derived from CWidgetBase, so they can't save!
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != NULL)
			page->save(m_Settings);
	}
	CLIENT_CONFIG::writeSettings(m_Settings, system.Hardware, system.Config);

	// Then we write the cache to the disk
	std::string error;
	if (!system.Config.save(error))
	{
		Localize::error(this, Localize::text("uiConfigErrorWritingTheFile") + QLatin1Char(' ') + QString::fromUtf8(error.c_str()));
		return false;
	}

	setModified(false);
	reportConfigProblems();
	return true;
}

void CClientConfigDialog::reloadPages()
{
	CSystem &system = CSystem::GetInstance();
	CLIENT_CONFIG::readSettings(system.Config, system.Hardware, m_Settings);

	for (sint32 i = 0; i < CategoryStackedWidget->count(); i++)
	{
		// The system information pages are not derived from CWidgetBase, so they can't load!
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != NULL)
			page->load(m_Settings);
	}
}

void CClientConfigDialog::retranslate()
{
	// the labels, buttons and group boxes of the forms
	Localize::apply(this);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		m_Items[i]->setText(0, Localize::plainText(CLIENT_CONFIG::Pages[i].TextKey));
	if (treeWidget->currentItem() != NULL)
		categoryLabel->setText(treeWidget->currentItem()->text(0));

	for (sint32 i = 0; i < CategoryStackedWidget->count(); i++)
	{
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != NULL)
			page->retranslate();
	}

	setModified(m_Modified);

	if (m_AboutAction != NULL)
		m_AboutAction->setText(Localize::text("uiConfigMenuAbout"));
	if (m_SystemMenuDone)
		updateSystemMenu();

	updateSize();
}

void CClientConfigDialog::updateSize()
{
	// the title bar has room for the longest page name
	QString category = categoryLabel->text();
	int width = m_CategoryLabelWidth;
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		categoryLabel->setText(m_Items[i]->text(0));
		width = qMax(width, categoryLabel->sizeHint().width());
	}
	categoryLabel->setText(category);
	categoryLabel->setMinimumWidth(width);

	// the tree is as wide as its longest page name needs, and the pages have the rest
	int treeWidth = m_TreeWidth;
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		QFont font = treeWidget->font();
		font.setBold(m_Items[i]->font(0).bold());
		int depth = CLIENT_CONFIG::Pages[i].Parent == CLIENT_CONFIG::PageNone ? 1 : 2;
		int itemWidth = depth * treeWidget->indentation() + QFontMetrics(font).horizontalAdvance(m_Items[i]->text(0));
		treeWidth = qMax(treeWidth, itemWidth + 2 * treeWidget->frameWidth() + 16);
	}
	treeWidget->setFixedWidth(treeWidth);

	// The pages have the room of the largest one, also of those that are not shown: the size does not change
	// from page to page. (A minimum size that is set counts for a layout in place of what the contents need.)
	ensurePolished();
	const QList<QLayout *> layouts = findChildren<QLayout *>();
	for (QLayout *childLayout : layouts)
		childLayout->invalidate();
	CategoryStackedWidget->setMinimumSize(m_PageSize.expandedTo(CategoryStackedWidget->minimumSizeHint()));
	setFixedSize(m_FormSize.expandedTo(minimumSizeHint()));
}

void CClientConfigDialog::setModified(bool modified)
{
	m_Modified = modified;
	applyButton->setEnabled(modified);
	setWindowTitle(Localize::plainText("uiConfigTitle") + (modified ? QStringLiteral(" *") : QString()));
}

void CClientConfigDialog::updateSystemMenu()
{
#ifdef Q_OS_WIN
	// the system menu of a window of Windows, not of another platform of Qt (offscreen)
	if (QGuiApplication::platformName() != QLatin1String("windows"))
		return;

	HMENU menu = GetSystemMenu((HWND)winId(), FALSE);
	if (menu == NULL)
		return;

	std::wstring text = Localize::text("uiConfigMenuAbout").toStdWString();
	if (!m_SystemMenuDone)
	{
		AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
		AppendMenuW(menu, MF_STRING, s_AboutCommand, text.c_str());
		m_SystemMenuDone = true;
	}
	else
	{
		ModifyMenuW(menu, s_AboutCommand, MF_BYCOMMAND | MF_STRING, s_AboutCommand, text.c_str());
	}
#endif
}

bool CClientConfigDialog::isOKToQuit()
{
	if (!m_Modified)
		return true;

	return Localize::question(this, Localize::text("uiConfigQuitWithoutSaving"));
}
