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

#ifndef NL_DRIVER_INFORMATION_DLG_H
#define NL_DRIVER_INFORMATION_DLG_H

#include "base_dialog.h"
#include "resource.h"

#include "client_config_common/hardware.h"

/**
 * The information page of a 3D driver: whether the driver starts on this computer, its device, and what the driver
 * reports of itself (what the game gets with it, what the device can do, what the driver chose for its display, its
 * extensions). The driver is probed in the background (client_config_common/driver_probe.h): the page says that
 * it is being checked until its report is there.
 */
class CDriverInformationDlg : public CBaseDialog
{
	// Construction
public:
	CDriverInformationDlg(CLIENT_CONFIG::TDriver3D driver, CWnd *pParent = nullptr);

	virtual void layout() NL_OVERRIDE;

	// Dialog Data
	//{{AFX_DATA(CDriverInformationDlg)
	enum { IDD = IDD_DRIVER_INFO };
	//}}AFX_DATA

	// Implementation
protected:
	/// Shows what is known of the driver, in the language that is loaded
	virtual void retranslateTexts() NL_OVERRIDE;

	// Generated message map functions
	//{{AFX_MSG(CDriverInformationDlg)
	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg HBRUSH OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor);
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	CLIENT_CONFIG::TDriver3D m_Driver;
	/// The report as the text box has it
	std::string m_Report;
};

#endif // NL_DRIVER_INFORMATION_DLG_H

/* End of driver_information_dlg.h */
