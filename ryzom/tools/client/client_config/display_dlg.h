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

#if !defined(AFX_DISPLAY_DLG_H__1287701D_07D1_48F0_8F13_3FCE937DA3A2__INCLUDED_)
#define AFX_DISPLAY_DLG_H__1287701D_07D1_48F0_8F13_3FCE937DA3A2__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000
// display_dlg.h : header file
//

#include "base_dialog.h"
#include "int_edit.h"
#include "resource.h"

#include "client_config_common/hardware.h"

// ***************************************************************************
// CDisplayDlg dialog
// ***************************************************************************

class CDisplayDlg : public CBaseDialog
{
	// Construction
public:
	CDisplayDlg(CWnd *pParent = nullptr); // standard constructor

	virtual void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;
	virtual void layout() NL_OVERRIDE;

	// Dialog Data
	//{{AFX_DATA(CDisplayDlg)
	enum { IDD = IDD_DISPLAY };
	CIntEdit PositionYCtrl;
	CIntEdit PositionXCtrl;
	CIntEdit HeightCtrl;
	CIntEdit WidthCtrl;
	//}}AFX_DATA

	// Implementation
protected:
	virtual void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	virtual void retranslateTexts() NL_OVERRIDE;

	// Generated message map functions
	//{{AFX_MSG(CDisplayDlg)
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnDriver();
	afx_msg void OnFullscreen();
	afx_msg void OnChangeNumber();
	afx_msg void OnSelchangeMode();
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	/// The driver that is selected, Driver3DOther when none is
	CLIENT_CONFIG::TDriver3D currentDriver() const;

	/// Fills the video modes list with the modes of the selected driver. selected is the place in the list of the
	/// mode to select, -1 for none.
	void updateVideoModes(sint selected);

	/// Enables the controls of the full screen mode or those of the window
	void updateState();

	/// What is selected, to tell a click that changes it from a click on what is selected already
	CLIENT_CONFIG::TDriver3D m_Driver;
	bool m_FullScreen;
	sint m_Mode;
};

// ***************************************************************************

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_DISPLAY_DLG_H__1287701D_07D1_48F0_8F13_3FCE937DA3A2__INCLUDED_)
