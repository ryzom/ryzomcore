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

#if !defined(AFX_GENERAL_DLG_H__E680149A_E05A_4599_853E_43BFAE338273__INCLUDED_)
#define AFX_GENERAL_DLG_H__E680149A_E05A_4599_853E_43BFAE338273__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000
// general_dlg.h : header file
//

#include "base_dialog.h"
#include "resource.h"

/////////////////////////////////////////////////////////////////////////////
// CGeneralDlg dialog

class CGeneralDlg : public CBaseDialog
{
	// Construction
public:
	CGeneralDlg(CWnd *pParent = nullptr); // standard constructor

	virtual void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;
	virtual void layout() NL_OVERRIDE;

	// Dialog Data
	//{{AFX_DATA(CGeneralDlg)
	enum { IDD = IDD_GENERAL };
	//}}AFX_DATA

	// Implementation
protected:
	virtual void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;

	// Generated message map functions
	//{{AFX_MSG(CGeneralDlg)
	afx_msg void OnSleep();
	afx_msg void OnSaveConfig();
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnSelchangeLanguage();
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	/// The language of each item of the list
	std::vector<std::string> m_LanguageCodes;
	/// The item that is selected, to tell a choice that changes it from the choice of what is selected already
	int m_Language;
};

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_GENERAL_DLG_H__E680149A_E05A_4599_853E_43BFAE338273__INCLUDED_)
