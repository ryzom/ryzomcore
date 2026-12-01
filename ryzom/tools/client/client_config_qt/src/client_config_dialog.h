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

#include "client_config_common/pages.h"
#include "client_config_common/settings.h"

class QAction;

/**
 @brief The main dialog of the configuration tool
 @details Sets up and controls the configuration pages, sets up navigation,
          sets up the ok, cancel, apply, etc buttons.
*/
class CClientConfigDialog : public QDialog, public Ui::client_config_dialog
{
	Q_OBJECT

public:
	CClientConfigDialog(QWidget *parent = NULL);
	virtual ~CClientConfigDialog();

	/**
	 @brief Shows the variables the pages asked for that the configuration files do not have, if any.
	*/
	void reportConfigProblems();

	/**
	 @brief Tells if the page is one of this computer (the Direct3D information is not, without Direct3D).
	*/
	bool hasPage(CLIENT_CONFIG::TPage page) const;

	/**
	 @brief Selects a page in the tree.
	*/
	void showPage(CLIENT_CONFIG::TPage page);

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
	void reject();

protected:
	void showEvent(QShowEvent *event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result);
#else
	bool nativeEvent(const QByteArray &eventType, void *message, long *result);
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
	 @brief Sets every text of the dialog and of its pages in the language that is loaded.
	*/
	void retranslate();

	/**
	 @brief Gives the dialog its size, which the user can't change: the size of the form, or as much more as the
	        texts of the language need.
	*/
	void updateSize();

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
	/// The size of the form, and of a page in it
	QSize m_FormSize;
	QSize m_PageSize;
	/// The width of the tree in the form
	int m_TreeWidth;
	/// The width of the page name in the title bar of the form
	int m_CategoryLabelWidth;
	bool m_Modified;
	QTreeWidgetItem *m_Items[CLIENT_CONFIG::PageCount];
	QAction *m_AboutAction;
	bool m_SystemMenuDone;
};

#endif // CLIENT_CONFIG_DIALOG_H
