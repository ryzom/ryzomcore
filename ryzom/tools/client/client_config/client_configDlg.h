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

// client_configDlg.h : header file
//

#if !defined(AFX_CLIENT_CONFIGDLG_H__B16BC0AD_3679_4AFF_BC6C_3AB03CBC2948__INCLUDED_)
#define AFX_CLIENT_CONFIGDLG_H__B16BC0AD_3679_4AFF_BC6C_3AB03CBC2948__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000

#include "general_dlg.h"
#include "display_dlg.h"
#include "display_details_dlg.h"
#include "display_advanced_dlg.h"
#include "system_information_dlg.h"
#include "driver_information_dlg.h"
#include "sound_dlg.h"

#include "client_config_common/pages.h"
#include "client_config_common/settings.h"

// ***************************************************************************
// CAboutDlg dialog used for App About
// ***************************************************************************

class CAboutDlg : public CDialog
{
public:
	CAboutDlg(CWnd *pParent = nullptr);

	// Dialog Data
	//{{AFX_DATA(CAboutDlg)
	enum { IDD = IDD_ABOUTBOX };
	//}}AFX_DATA

	// Implementation
protected:
	//{{AFX_MSG(CAboutDlg)
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnDestroy();
	afx_msg void OnPaint();
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

public:
	/// The place of the icon, which the dialog paints, in pixels
	CRect getIconRect() const;

private:
	/// The icon of the tool, at the size it has on this display
	HICON m_Icon;
};

// ***************************************************************************
// CClient_configDlg dialog
// ***************************************************************************

class CClient_configDlg : public CDialog
{
	// Construction
public:
	CClient_configDlg(CWnd *pParent = nullptr); // standard constructor
	virtual ~CClient_configDlg();

	// Controls
	CTreeCtrl Tree;

	// Dialogs
	CBaseDialog *Dialogs[CLIENT_CONFIG::PageCount];
	CGeneralDlg GeneralDlg;
	CDisplayDlg DisplayDlg;
	CDisplayDetailsDlg DisplayDetailsDlg;
	CDisplayAdvancedDlg DisplayAdvancedDlg;
	CSoundDlg SoundDlg;
	CSystemInformationDlg SystemInformationDlg;
	CDriverInformationDlg OpenGLInformationDlg;
	CDriverInformationDlg OpenGL3InformationDlg;
	CDriverInformationDlg Direct3DInformationDlg;
	CDriverInformationDlg OpenGLES3InformationDlg;

	// Methods

	/// Shows the variables the pages asked for that the configuration files do not have, if any
	void reportConfigProblems();

	/// Tells if the page is one of this computer (the page of a 3D driver is not, when the driver is not installed)
	bool hasPage(CLIENT_CONFIG::TPage page) const;

	/// Selects a page in the tree
	void showPage(CLIENT_CONFIG::TPage page);

	/// The page that is shown
	CLIENT_CONFIG::TPage getCurrentPage() const { return m_CurrentPage; }

	/// The item of a page in the tree, nullptr for a page this computer does not have
	HTREEITEM getPageItem(CLIENT_CONFIG::TPage page) const { return m_Items[page]; }

	/// Puts the tool in a language, as the language list of the general page does, without the configuration
	/// counting as changed. False when the texts of the game can't be loaded.
	bool showLanguage(const std::string &languageCode);

	/// The player chose a language in the list of the general page: the tool is in that language at once
	void onLanguageSelected(const std::string &languageCode);

	/// The configuration differs from the file, or not: Apply button and title
	void setModified(bool modified);

	/// The splash screen of the tool, which goes once the dialog is shown
	void setSplashScreen(CWnd *splashScreen) { m_SplashScreen = splashScreen; }

	/// The places of what the dialog paints itself, in pixels: the picture at the left, the picture of the page, the
	/// bar with the name of the page, and the place of the pages
	CRect getPictureRect() const;
	CRect getIconRect() const;
	CRect getTitleRect() const;
	CRect getPageRect() const;

	// Dialog Data
	//{{AFX_DATA(CClient_configDlg)
	enum { IDD = IDD_CLIENT_CONFIG_DIALOG };
	//}}AFX_DATA

	// Implementation
protected:
	// Generated message map functions
	//{{AFX_MSG(CClient_configDlg)
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnShown(WPARAM wParam, LPARAM lParam);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnDestroy();
	afx_msg void OnApply();
	afx_msg void OnDefault();
	afx_msg void OnLaunch();
	afx_msg void OnSelchangedTree(NMHDR *pNMHDR, LRESULT *pResult);
	//}}AFX_MSG
public:
	virtual void OnCancel() NL_OVERRIDE;
	virtual void OnOK() NL_OVERRIDE;
	DECLARE_MESSAGE_MAP()

private:
	/// A picture of the resources, with or without transparent parts
	struct CPicture
	{
		CPicture()
		    : Bitmap(nullptr)
		    , Width(0)
		    , Height(0)
		    , Alpha(false)
		{
		}
		HBITMAP Bitmap;
		int Width;
		int Height;
		bool Alpha;
	};

	void loadPicture(CPicture &picture, uint resourceId);
	void drawPicture(CDC &dc, const CPicture &picture, const CRect &rect);

	/// Paints what is not a control: the pictures and the name of the page
	void paintForm(CDC &dc);

	/// Shows a page
	void setPage(CLIENT_CONFIG::TPage page);

	/// Tells the pages to put their changes into the configuration, and writes the file. False when the file
	/// can't be written (the user was told).
	bool saveChanges();

	/// Reloads the contents of the pages from the configuration
	void reloadPages();

	/// Loads the texts of a language of the game and sets every text of the tool again. False when the texts
	/// of the game can't be loaded (the user was told).
	bool loadLanguage(const std::string &languageCode);

	/// Sets every text of the dialog and of its pages in the language that is loaded, and places the controls
	/// for these texts
	void retranslate();

	/// Places the buttons at the bottom, each as wide as its text
	void layoutButtons();

	/// Checks if it's OK to quit the application, may query the user
	bool isOKToQuit();

	HICON m_hIcon;
	HICON m_hSmallIcon;
	CLIENT_CONFIG::CSettings m_Settings;
	bool m_Modified;
	CLIENT_CONFIG::TPage m_CurrentPage;
	HTREEITEM m_Items[CLIENT_CONFIG::PageCount];
	CWnd *m_SplashScreen;

	CPicture m_Picture;
	CPicture m_TitleBar;
	CPicture m_Icons[CLIENT_CONFIG::IconCard + 1];
};

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_CLIENT_CONFIGDLG_H__B16BC0AD_3679_4AFF_BC6C_3AB03CBC2948__INCLUDED_)
