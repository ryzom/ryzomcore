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

#if !defined(AFX_DISPLAY_DETAILS_DLG_H__EA308599_3498_4ACD_B048_142FF92055E6__INCLUDED_)
#define AFX_DISPLAY_DETAILS_DLG_H__EA308599_3498_4ACD_B048_142FF92055E6__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000
// display_details_dlg.h : header file
//

#include "base_dialog.h"
#include "resource.h"

// ***************************************************************************
// CDisplayDetailsDlg dialog
// ***************************************************************************

/**
 * The sliders are the levels of client_config_common/settings.h, which knows the variables behind them.
 */
class CDisplayDetailsDlg : public CBaseDialog
{
	// Construction
public:
	CDisplayDetailsDlg(CWnd *pParent = nullptr); // standard constructor

	virtual void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;
	virtual void layout() NL_OVERRIDE;

	// Dialog Data
	//{{AFX_DATA(CDisplayDetailsDlg)
	enum { IDD = IDD_DISPLAY_DETAILS };
	//}}AFX_DATA

	// Implementation
protected:
	virtual void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	virtual void retranslateTexts() NL_OVERRIDE;

	// Generated message map functions
	//{{AFX_MSG(CDisplayDetailsDlg)
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar *pScrollBar);
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	/// The sliders: landscape, characters, FX, textures
	enum
	{
		SliderCount = 4
	};

	sint getSlider(int slider) const;

	/// Sets the names of the levels beside the sliders
	void updateLabels();

	/// Where the sliders are, to tell a slider that moved from one that was only touched
	sint m_Position[SliderCount];
};

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_DISPLAY_DETAILS_DLG_H__EA308599_3498_4ACD_B048_142FF92055E6__INCLUDED_)
