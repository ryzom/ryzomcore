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

#ifndef CLIENT_CONFIG_DIALOG_H
#define CLIENT_CONFIG_DIALOG_H

#include "ui_client_config_dialog.h"

#include "nel/misc/types_nl.h"

#include "client_config_common/pages.h"
#include "client_config_common/settings.h"

class QAction;
class QTimer;

/**
 @brief The main dialog of the configuration tool
 @details Sets up and controls the configuration pages, sets up navigation,
          sets up the ok, cancel, apply, etc buttons.
*/
class CClientConfigDialog : public QDialog, public Ui::client_config_dialog
{
	Q_OBJECT

public:
	CClientConfigDialog(QWidget *parent = nullptr);
	virtual ~CClientConfigDialog();

	/**
	 @brief Shows the variables the pages asked for that the configuration files do not have, if any.
	*/
	void reportConfigProblems();

	/**
	 @brief Tells if the page is one of this computer (the page of a 3D driver is not, when the driver is not
	        installed).
	*/
	bool hasPage(CLIENT_CONFIG::TPage page) const;

	/**
	 @brief Selects a page in the tree.
	*/
	void showPage(CLIENT_CONFIG::TPage page);

	/**
	 @brief The item of a page in the tree.
	*/
	QTreeWidgetItem *pageItem(CLIENT_CONFIG::TPage page) const { return m_Items[page]; }

	/**
	 @brief Puts the tool in a language, as the language list of the general page does, without the
	        configuration counting as changed.
	 @return Returns false when the texts of the game can't be loaded.
	*/
	bool showLanguage(const QString &languageCode);

	/**
	 @brief Makes the About box, a child of the dialog.
	*/
	QDialog *createAboutDialog();

public slots:
	/**
	 @brief Cancel, Escape and the close button: asks before unsaved changes are lost.
	*/
	void reject() NL_OVERRIDE;

protected:
	void showEvent(QShowEvent *event) NL_OVERRIDE;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) NL_OVERRIDE;
#else
	bool nativeEvent(const QByteArray &eventType, void *message, long *result) NL_OVERRIDE;
#endif

private slots:
	//////////////////////////// Main dialog buttons /////////////////////
	void onClickOK();
	void onClickApply();
	void onClickDefault();
	void onClickPlay();
	//////////////////////////////////////////////////////////////////////
	void onCurrentCategoryChanged(QTreeWidgetItem *item);
	void onSomethingChanged();
	void onLanguageSelected(const QString &languageCode);
	void onAbout();
	/**
	 @brief Looks whether a probe of a 3D driver is back, and has the information pages show what it found.
	*/
	void onProbeTimer();

private:
	/**
	 @brief Tells the config pages to save their changes into the config file, and writes the file
	 @return Returns false when the file can't be written (the user was told).
	*/
	bool saveChanges();

	/**
	 @brief Reloads the pages' contents from the config file.
	*/
	void reloadPages();

	/**
	 @brief Loads the texts of a language of the game and sets every text of the tool again.
	 @return Returns false when the texts of the game can't be loaded (the user was told).
	*/
	bool loadLanguage(const QString &languageCode);

	/**
	 @brief Sets every text of the dialog and of its pages in the language that is loaded.
	*/
	void retranslate();

	/**
	 @brief The configuration differs from the file, or not: Apply button and title.
	*/
	void setModified(bool modified);

	/**
	 @brief Adds the About entry to the system menu of the window (Windows), or sets its text again.
	*/
	void updateSystemMenu();

	/**
	 @brief Checks if it's OK to quit the application, may query the user
	 @return Returns true if it's OK to quit, returns false otherwise.
	*/
	bool isOKToQuit();

	CLIENT_CONFIG::CSettings m_Settings;
	bool m_Modified;
	QTreeWidgetItem *m_Items[CLIENT_CONFIG::PageCount];
	QAction *m_AboutAction;
	bool m_SystemMenuDone;
	QTimer *m_ProbeTimer;
};

#endif // CLIENT_CONFIG_DIALOG_H
