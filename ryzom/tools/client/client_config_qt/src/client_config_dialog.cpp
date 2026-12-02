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
#include "sys_info_driver_widget.h"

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

/// How often the dialog looks whether a probe of a 3D driver is back, in milliseconds
const int s_ProbeInterval = 100;
}

CClientConfigDialog::CClientConfigDialog(QWidget *parent)
    : QDialog(parent)
    , m_Modified(false)
    , m_AboutAction(nullptr)
    , m_SystemMenuDone(false)
    , m_ProbeTimer(nullptr)
{
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

	setupUi(this);

	// The dialog has the size of its form in every language, and the user can't change it, as the dialog of the
	// original tool: the texts wrap in their places.
	setFixedSize(size());

	// Every text is in the font of the application, which is the one of the system (main.cpp). The name of the
	// page in the title bar is larger, by the proportion of a main instruction to the body text in the guidelines
	// of Windows (12 points to 9).
	QFont headingFont = font();
	headingFont.setPointSizeF(QFontInfo(headingFont).pointSizeF() * 12.0 / 9.0);
	categoryLabel->setFont(headingFont);

	connect(cancelButton, SIGNAL(clicked()), this, SLOT(reject()));
	connect(okButton, SIGNAL(clicked()), this, SLOT(onClickOK()));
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
	for (int i = CLIENT_CONFIG::PageSystemInfo + 1; i < CLIENT_CONFIG::PageCount; ++i)
		CategoryStackedWidget->addWidget(new CSysInfoDriverWidget(CLIENT_CONFIG::Pages[i].Driver, CategoryStackedWidget));
	nlassert(CategoryStackedWidget->count() == CLIENT_CONFIG::PageCount);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		const CLIENT_CONFIG::CPageDesc &page = CLIENT_CONFIG::Pages[i];
		QTreeWidgetItem *item;
		if (page.Parent == CLIENT_CONFIG::PageNone)
		{
			item = new QTreeWidgetItem(treeWidget);
			QFont itemFont = treeWidget->font();
			itemFont.setBold(true);
			item->setFont(0, itemFont);
		}
		else
		{
			item = new QTreeWidgetItem(m_Items[page.Parent]);
		}
		item->setData(0, Qt::UserRole, i);
		m_Items[i] = item;
	}
	treeWidget->expandAll();

	// a 3D driver that is not installed has no page
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		m_Items[i]->setHidden(!hasPage((CLIENT_CONFIG::TPage)i));

	// the game is started by Steam in a build for Steam
	playButton->setHidden(!CLIENT_CONFIG::canLaunchClient());

	for (int i = 0; i < CategoryStackedWidget->count(); i++)
	{
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != nullptr)
			connect(page, SIGNAL(changed()), this, SLOT(onSomethingChanged()));
	}
	connect(CategoryStackedWidget->widget(CLIENT_CONFIG::PageGeneral), SIGNAL(languageSelected(const QString &)),
	    this, SLOT(onLanguageSelected(const QString &)));

	// The order of the Tab key: the tree, the page, the buttons. The widgets of the pages are made after the
	// buttons of the form, and would come after them.
	QList<QWidget *> pageWidgets;
	for (QWidget *widget = CategoryStackedWidget->nextInFocusChain(); widget != CategoryStackedWidget; widget = widget->nextInFocusChain())
	{
		if (CategoryStackedWidget->isAncestorOf(widget) && (widget->focusPolicy() & Qt::TabFocus))
			pageWidgets << widget;
	}
	QWidget *previous = treeWidget;
	for (QWidget *widget : pageWidgets)
	{
		setTabOrder(previous, widget);
		previous = widget;
	}
	setTabOrder(previous, okButton);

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

	// the probes of the 3D drivers run in the background: the pages show what they find as it comes
	if (!CSystem::GetInstance().Probes.isIdle())
	{
		m_ProbeTimer = new QTimer(this);
		connect(m_ProbeTimer, SIGNAL(timeout()), this, SLOT(onProbeTimer()));
		m_ProbeTimer->start(s_ProbeInterval);
	}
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
	CLIENT_CONFIG::TDriver3D driver = CLIENT_CONFIG::Pages[page].Driver;
	return driver == CLIENT_CONFIG::Driver3DOther || CSystem::GetInstance().Hardware.isDriver3DInstalled(driver);
}

void CClientConfigDialog::showPage(CLIENT_CONFIG::TPage page)
{
	treeWidget->setCurrentItem(m_Items[page]);
}

bool CClientConfigDialog::showLanguage(const QString &languageCode)
{
	if (!loadLanguage(languageCode))
		return false;

	// the language list of the general page shows it
	CWidgetBase *general = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(CLIENT_CONFIG::PageGeneral));
	CLIENT_CONFIG::CSettings settings;
	general->save(settings);
	settings.LanguageCode = languageCode.toUtf8().constData();
	general->load(settings);
	return true;
}

bool CClientConfigDialog::loadLanguage(const QString &languageCode)
{
	std::string error;
	if (!CLIENT_CONFIG::loadLanguage(CSystem::GetInstance().Config, languageCode.toUtf8().constData(), error))
	{
		Localize::error(this, QString::fromUtf8(error.c_str()));
		return false;
	}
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

	// (the names are those of the list of places of --render-pages, the same in the MFC tool)
	QLabel *icon = new QLabel(dialog);
	icon->setObjectName(QStringLiteral("aboutIcon"));
	icon->setPixmap(windowIcon().pixmap(32, 32));
	layout->addWidget(icon, 0, Qt::AlignTop);

	QVBoxLayout *texts = new QVBoxLayout();
	QLabel *version = new QLabel(QString::fromUtf8(CLIENT_CONFIG::getAboutVersionText().c_str()), dialog);
	version->setObjectName(QStringLiteral("aboutVersionLabel"));
	texts->addWidget(version);
	QLabel *copyright = new QLabel(QString::fromUtf8(CLIENT_CONFIG::getAboutCopyrightText().c_str()), dialog);
	copyright->setObjectName(QStringLiteral("aboutCopyrightLabel"));
	texts->addWidget(copyright);
	texts->addStretch();
	layout->addLayout(texts, 1);

	QPushButton *ok = new QPushButton(Localize::text("uiConfigOK"), dialog);
	ok->setObjectName(QStringLiteral("aboutOkButton"));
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
	if (item == nullptr)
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
	loadLanguage(languageCode);
}

void CClientConfigDialog::onProbeTimer()
{
	CLIENT_CONFIG::CDriverProbes &probes = CSystem::GetInstance().Probes;
	if (probes.update())
	{
		// the video modes of the driver that is selected
		CDisplaySettingsWidget *display = qobject_cast<CDisplaySettingsWidget *>(CategoryStackedWidget->widget(CLIENT_CONFIG::PageDisplay));
		if (display != nullptr)
			display->updateVideoModes();

		// the sound drivers whose library does not load
		CWidgetBase *sound = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(CLIENT_CONFIG::PageSound));
		if (sound != nullptr)
			sound->retranslate();

		// the information pages show what they have each time their texts are set
		for (int i = CLIENT_CONFIG::PageSystemInfo; i < CategoryStackedWidget->count(); ++i)
		{
			CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
			if (page != nullptr)
				page->retranslate();
		}
	}
	if (probes.isIdle())
		m_ProbeTimer->stop();
}

void CClientConfigDialog::onAbout()
{
	QDialog *dialog = createAboutDialog();
	if (Localize::isOtherDesktop())
		dialog->setAttribute(Qt::WA_ShowWithoutActivating);
	dialog->exec();
	delete dialog;
}

bool CClientConfigDialog::saveChanges()
{
	CSystem &system = CSystem::GetInstance();

	// First we tell the pages to save their changes into the settings, which go into the cached config file
	for (sint32 i = 0; i < CategoryStackedWidget->count(); i++)
	{
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != nullptr)
			page->save(m_Settings);
	}
	CLIENT_CONFIG::writeSettings(m_Settings, system.Config);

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
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != nullptr)
			page->load(m_Settings);
	}
}

void CClientConfigDialog::retranslate()
{
	// the labels, buttons and group boxes of the forms
	Localize::apply(this);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		m_Items[i]->setText(0, Localize::plainText(CLIENT_CONFIG::Pages[i].TextKey));
	if (treeWidget->currentItem() != nullptr)
		categoryLabel->setText(treeWidget->currentItem()->text(0));

	for (sint32 i = 0; i < CategoryStackedWidget->count(); i++)
	{
		CWidgetBase *page = qobject_cast<CWidgetBase *>(CategoryStackedWidget->widget(i));
		if (page != nullptr)
			page->retranslate();
	}

	setModified(m_Modified);

	if (m_AboutAction != nullptr)
		m_AboutAction->setText(Localize::text("uiConfigMenuAbout"));
	if (m_SystemMenuDone)
		updateSystemMenu();

	// the texts of Qt itself follow
	Localize::loadQtTranslation();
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
	if (menu == nullptr)
		return;

	std::wstring text = Localize::text("uiConfigMenuAbout").toStdWString();
	if (!m_SystemMenuDone)
	{
		AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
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
