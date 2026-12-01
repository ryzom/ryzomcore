// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

// ***************************************************************************
// display_dlg.cpp : implementation file
// ***************************************************************************

#include "StdAfx.h"
#include "client_config.h"
#include "display_dlg.h"

#include "client_config_common/settings.h"

// ***************************************************************************

namespace {

/// The buttons of the drivers, indexed by TDriver3D
const int s_DriverButtons[CLIENT_CONFIG::Driver3DCount] = {
	IDC_DRV3D_AUTO,
	IDC_OPENGL,
	IDC_OPENGL3,
	IDC_DIRECT3D,
	IDC_OPENGLES3
};

/// The rows of this page are closer than those of the other pages
const int s_RowSpacing = 3;

/// Between the border of a number field and its text
const int s_FieldMargin = 1;

} /* anonymous namespace */

// ***************************************************************************
// CDisplayDlg dialog
// ***************************************************************************

CDisplayDlg::CDisplayDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDisplayDlg::IDD, pParent)
    , m_Driver(CLIENT_CONFIG::Driver3DOther)
    , m_FullScreen(true)
    , m_Mode(-1)
{
	//{{AFX_DATA_INIT(CDisplayDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CDisplayDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDisplayDlg)
	ON_BN_CLICKED(IDC_DRV3D_AUTO, OnDriver)
	ON_BN_CLICKED(IDC_OPENGL, OnDriver)
	ON_BN_CLICKED(IDC_OPENGL3, OnDriver)
	ON_BN_CLICKED(IDC_DIRECT3D, OnDriver)
	ON_BN_CLICKED(IDC_OPENGLES3, OnDriver)
	ON_BN_CLICKED(IDC_FULLSCREEN, OnFullscreen)
	ON_BN_CLICKED(IDC_WINDOW, OnFullscreen)
	ON_EN_CHANGE(IDC_WIDTH, OnChangeNumber)
	ON_EN_CHANGE(IDC_HEIGHT, OnChangeNumber)
	ON_EN_CHANGE(IDC_POSITION_X, OnChangeNumber)
	ON_EN_CHANGE(IDC_POSITION_Y, OnChangeNumber)
	ON_CBN_SELCHANGE(IDC_MODE, OnSelchangeMode)
	ON_CBN_CLOSEUP(IDC_MODE, OnSelchangeMode)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CDisplayDlg message handlers
// ***************************************************************************

BOOL CDisplayDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	// the size of a window, and its position, which is negative on a screen at the left of the main one
	WidthCtrl.SubclassDlgItem(IDC_WIDTH, this);
	WidthCtrl.setRange(5, false);
	HeightCtrl.SubclassDlgItem(IDC_HEIGHT, this);
	HeightCtrl.setRange(5, false);
	PositionXCtrl.SubclassDlgItem(IDC_POSITION_X, this);
	PositionXCtrl.setRange(5, true);
	PositionYCtrl.SubclassDlgItem(IDC_POSITION_Y, this);
	PositionYCtrl.setRange(5, true);

	// the number is as near to the border of its field as in the Qt tool
	CIntEdit *fields[4] = { &WidthCtrl, &HeightCtrl, &PositionXCtrl, &PositionYCtrl };
	int margin = FormMetrics.toPixels(s_FieldMargin);
	for (int i = 0; i < 4; ++i)
		fields[i]->SetMargins(margin, margin);

	// the drivers that are installed
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
	{
		bool installed = hardware.isDriver3DInstalled((CLIENT_CONFIG::TDriver3D)i);
		CWnd *button = GetDlgItem(s_DriverButtons[i]);
		button->ShowWindow(installed ? SW_SHOWNA : SW_HIDE);
		button->EnableWindow(installed);
	}

	return TRUE; // return TRUE unless you set the focus to a control
	// EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CDisplayDlg::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	// a driver of the file that is not installed leaves every button unchecked
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
		CheckDlgButton(s_DriverButtons[i], i == settings.Driver3D ? BST_CHECKED : BST_UNCHECKED);
	setRadioTabStop(s_DriverButtons, CLIENT_CONFIG::Driver3DCount);
	m_Driver = settings.Driver3D;

	CheckDlgButton(IDC_FULLSCREEN, settings.FullScreen ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_WINDOW, settings.FullScreen ? BST_UNCHECKED : BST_CHECKED);
	m_FullScreen = settings.FullScreen;

	m_VideoMode = settings.VideoMode;
	updateVideoModes();

	WidthCtrl.setValue(settings.Width);
	HeightCtrl.setValue(settings.Height);
	PositionXCtrl.setValue(settings.PositionX);
	PositionYCtrl.setValue(settings.PositionY);

	updateState();
}

// ***************************************************************************

void CDisplayDlg::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.Driver3D = currentDriver();
	settings.FullScreen = IsDlgButtonChecked(IDC_FULLSCREEN) == BST_CHECKED;
	settings.VideoMode = m_VideoMode;
	settings.Width = WidthCtrl.getValue();
	settings.Height = HeightCtrl.getValue();
	settings.PositionX = PositionXCtrl.getValue();
	settings.PositionY = PositionYCtrl.getValue();
}

// ***************************************************************************

void CDisplayDlg::retranslateTexts()
{
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
		setText(s_DriverButtons[i], CLIENT_CONFIG::getDriver3DText((CLIENT_CONFIG::TDriver3D)i));

	// the texts of the modes
	m_VideoModes.clear();
	updateVideoModes();
}

// ***************************************************************************

void CDisplayDlg::layout()
{
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	int y = FORM::PageMargin;

	// *** The driver: a text, and the drivers that are installed under it

	int groupY = y;
	y += FORM::GroupTop;
	y += form.placeText(GetDlgItem(IDC_DRIVER_TEXT), innerX, y, innerWidth);
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
	{
		if (hardware.isDriver3DInstalled((CLIENT_CONFIG::TDriver3D)i))
			y += s_RowSpacing + form.placeCheck(GetDlgItem(s_DriverButtons[i]), innerX, y + s_RowSpacing, innerWidth);
	}
	y += FORM::GroupBottom;
	form.place(GetDlgItem(IDC_DRIVER_GROUP), x, groupY, width, y - groupY);
	y += FORM::Spacing;

	// *** The parameters: full screen with its video mode, or a window with its size and position

	groupY = y;
	y += FORM::GroupTop;
	y += form.placeText(GetDlgItem(IDC_WINDOWED_TEXT), innerX, y, innerWidth) + s_RowSpacing;
	y += form.placeCheck(GetDlgItem(IDC_FULLSCREEN), innerX, y, innerWidth) + s_RowSpacing;
	y += form.placeText(GetDlgItem(IDC_DISPLAY_FS_TEXT0), innerX, y, innerWidth) + s_RowSpacing;
	form.placeCombo(GetDlgItem(IDC_MODE), innerX, y, innerWidth, FORM::FieldHeight);
	y += FORM::FieldHeight + s_RowSpacing;
	y += form.placeCheck(GetDlgItem(IDC_WINDOW), innerX, y, innerWidth) + s_RowSpacing;

	// Two rows of two fields. The labels of a column are as wide as the widest of them asks for, the fields share
	// what is left.
	CWnd *labels[2][2] = {
		{ GetDlgItem(IDC_DISPLAY_WND_TEXT0), GetDlgItem(IDC_DISPLAY_WND_TEXT1) },
		{ GetDlgItem(IDC_DISPLAY_WND_TEXT2), GetDlgItem(IDC_DISPLAY_WND_TEXT3) }
	};
	CWnd *fields[2][2] = {
		{ &WidthCtrl, &HeightCtrl },
		{ &PositionXCtrl, &PositionYCtrl }
	};
	int labelWidth[2] = { 0, 0 };
	for (int row = 0; row < 2; ++row)
	{
		for (int column = 0; column < 2; ++column)
			labelWidth[column] = std::max(labelWidth[column], (int)form.labelSizeHint(labels[row][column]).cx);
	}
	int fieldsWidth = innerWidth - 3 * s_RowSpacing - labelWidth[0] - labelWidth[1];
	int fieldWidth[2];
	fieldWidth[0] = (fieldsWidth + 1) / 2;
	fieldWidth[1] = fieldsWidth - fieldWidth[0];
	int labelX[2];
	labelX[0] = innerX;
	labelX[1] = innerX + labelWidth[0] + s_RowSpacing + fieldWidth[0] + s_RowSpacing;
	int rowHeight[2] = { FORM::FieldHeight, FORM::FieldHeight };
	for (int row = 0; row < 2; ++row)
	{
		for (int column = 0; column < 2; ++column)
			rowHeight[row] = std::max(rowHeight[row], form.textHeight(labels[row][column], labelX[column], labelWidth[column]));
	}
	for (int row = 0; row < 2; ++row)
	{
		int columnX = innerX;
		for (int column = 0; column < 2; ++column)
		{
			form.placeLabel(labels[row][column], columnX, y, labelWidth[column], rowHeight[row]);
			columnX += labelWidth[column] + s_RowSpacing;
			form.place(fields[row][column], columnX, y + (rowHeight[row] - FORM::FieldHeight) / 2, fieldWidth[column], FORM::FieldHeight);
			columnX += fieldWidth[column] + s_RowSpacing;
		}
		y += rowHeight[row] + (row == 0 ? s_RowSpacing : 0);
	}

	y += FORM::GroupBottom;
	form.place(GetDlgItem(IDC_PARAMETERS_GROUP), x, groupY, width, y - groupY);
}

// ***************************************************************************

void CDisplayDlg::OnDriver()
{
	// a click on the driver that is selected changes nothing
	if (currentDriver() == m_Driver)
		return;

	// the mode of the settings, in the list of the driver that is selected now
	m_Driver = currentDriver();
	m_VideoModes.clear();
	updateVideoModes();
	changed();
}

// ***************************************************************************

void CDisplayDlg::OnFullscreen()
{
	bool fullScreen = IsDlgButtonChecked(IDC_FULLSCREEN) == BST_CHECKED;
	if (fullScreen == m_FullScreen)
		return;
	m_FullScreen = fullScreen;

	updateState();
	changed();
}

// ***************************************************************************

void CDisplayDlg::OnChangeNumber()
{
	changed();
}

// ***************************************************************************

void CDisplayDlg::OnSelchangeMode()
{
	// the choice is the one the list closes with, and the choice of the mode that is selected changes nothing
	if (::SendDlgItemMessageW(m_hWnd, IDC_MODE, CB_GETDROPPEDSTATE, 0, 0))
		return;
	sint mode = (sint)::SendDlgItemMessageW(m_hWnd, IDC_MODE, CB_GETCURSEL, 0, 0);
	if (isLoading() || mode == m_Mode || mode < 0 || mode >= (sint)m_VideoModes.size())
		return;
	m_Mode = mode;
	m_VideoMode = m_VideoModes[mode];
	changed();
}

// ***************************************************************************

CLIENT_CONFIG::TDriver3D CDisplayDlg::currentDriver() const
{
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
	{
		if (IsDlgButtonChecked(s_DriverButtons[i]) == BST_CHECKED)
			return (CLIENT_CONFIG::TDriver3D)i;
	}
	return CLIENT_CONFIG::Driver3DOther;
}

// ***************************************************************************

void CDisplayDlg::updateVideoModes()
{
	CSystem &system = theApp.getSystem();
	CLIENT_CONFIG::CVideoModeList modes;
	CLIENT_CONFIG::buildVideoModeList(system.Probes.getVideoModeResult(currentDriver(), system.Hardware), m_VideoMode, modes);

	// a list that is the one shown is left alone: the player may have it open
	CWnd *list = GetDlgItem(IDC_MODE);
	if (modes.Modes == m_VideoModes && (sint)list->SendMessage(CB_GETCOUNT, 0, 0) == (sint)modes.Modes.size() && m_Mode == modes.Selected)
		return;
	m_VideoModes = modes.Modes;
	CLIENT_CONFIG::logVideoModeList(currentDriver(), modes);

	// Fill the combobox values
	list->SendMessage(WM_SETREDRAW, FALSE, 0);
	list->SendMessage(CB_RESETCONTENT, 0, 0);
	for (size_t i = 0; i < modes.Modes.size(); ++i)
		list->SendMessage(CB_ADDSTRING, 0, (LPARAM)nlUtf8ToWide(CLIENT_CONFIG::getVideoModeText(modes.Modes[i])));

	// Select the string
	m_Mode = modes.Selected;
	list->SendMessage(CB_SETCURSEL, (WPARAM)m_Mode, 0);
	list->SendMessage(WM_SETREDRAW, TRUE, 0);
	list->Invalidate();
}

// ***************************************************************************

void CDisplayDlg::updateState()
{
	bool fullScreen = IsDlgButtonChecked(IDC_FULLSCREEN) == BST_CHECKED;
	bool windowed = IsDlgButtonChecked(IDC_WINDOW) == BST_CHECKED;

	enableLabel(IDC_DISPLAY_FS_TEXT0, fullScreen);
	GetDlgItem(IDC_MODE)->EnableWindow(fullScreen);

	enableLabel(IDC_DISPLAY_WND_TEXT0, windowed);
	WidthCtrl.EnableWindow(windowed);
	enableLabel(IDC_DISPLAY_WND_TEXT1, windowed);
	HeightCtrl.EnableWindow(windowed);
	enableLabel(IDC_DISPLAY_WND_TEXT2, windowed);
	PositionXCtrl.EnableWindow(windowed);
	enableLabel(IDC_DISPLAY_WND_TEXT3, windowed);
	PositionYCtrl.EnableWindow(windowed);
}

// ***************************************************************************
