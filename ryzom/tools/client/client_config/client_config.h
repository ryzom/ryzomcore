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

// client_config.h : main header file for the CLIENT_CONFIG application
//

#if !defined(AFX_CLIENT_CONFIG_H__5ABEECBC_CE23_47C4_BD2F_8EBD81F203F3__INCLUDED_)
#define AFX_CLIENT_CONFIG_H__5ABEECBC_CE23_47C4_BD2F_8EBD81F203F3__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000

#ifndef __AFXWIN_H__
#error include 'stdafx.h' before including this file for PCH
#endif

#include "resource.h" // main symbols

#include "client_config_common/cfg_file.h"
#include "client_config_common/driver_probe.h"
#include "client_config_common/hardware.h"
#include "client_config_common/startup.h"

/**
 * What the tool works on: how it was started, the configuration, the hardware, the probes of the 3D drivers. All of
 * it is the library the Qt tool and the MFC tool share (client_config_common).
 */
struct CSystem
{
	CLIENT_CONFIG::CStartup Startup;
	CLIENT_CONFIG::CCfgFile Config;
	CLIENT_CONFIG::CHardware Hardware;
	CLIENT_CONFIG::CDriverProbes Probes;
};

/////////////////////////////////////////////////////////////////////////////
// CClientConfigApp:
// See client_config.cpp for the implementation of this class
//

class CClientConfigApp : public CWinApp
{
public:
	CClientConfigApp();

	/// What the tool works on, while it runs
	CSystem &getSystem() { return *m_System; }

	// Overrides
	// ClassWizard generated virtual function overrides
	//{{AFX_VIRTUAL(CClientConfigApp)
public:
	virtual BOOL InitInstance() NL_OVERRIDE;
	virtual int ExitInstance() NL_OVERRIDE;
	//}}AFX_VIRTUAL

	// Implementation

	//{{AFX_MSG(CClientConfigApp)
	// NOTE - the ClassWizard will add and remove member functions here.
	//    DO NOT EDIT what you see in these blocks of generated code !
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	/// Runs the tool. Returns its exit code.
	int run();

	CSystem *m_System;
	int m_ExitCode;
};

extern CClientConfigApp theApp;

/////////////////////////////////////////////////////////////////////////////

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_CLIENT_CONFIG_H__5ABEECBC_CE23_47C4_BD2F_8EBD81F203F3__INCLUDED_)
