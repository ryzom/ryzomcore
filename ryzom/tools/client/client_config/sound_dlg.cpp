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

// sound_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "sound_dlg.h"

// ***************************************************************************

namespace {

/// The buttons of the drivers, indexed by TSoundDriver
const int s_DriverButtons[CLIENT_CONFIG::SoundDriverCount] = {
	IDC_SOUND_AUTO,
	IDC_SOUND_OPENAL,
	IDC_SOUND_XAUDIO2,
	IDC_SOUND_DSOUND,
	IDC_SOUND_FMOD
};

} /* anonymous namespace */

// ***************************************************************************
// CSoundDlg dialog
// ***************************************************************************

CSoundDlg::CSoundDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CSoundDlg::IDD, pParent)
    , m_Driver(CLIENT_CONFIG::SoundDriverOther)
    , m_TrackPosition(0)
{
	//{{AFX_DATA_INIT(CSoundDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CSoundDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CSoundDlg)
	ON_WM_HSCROLL()
	ON_BN_CLICKED(IDC_SOUND_ON, OnSoundOn)
	ON_BN_CLICKED(IDC_SOUND_AUTO, OnDriver)
	ON_BN_CLICKED(IDC_SOUND_OPENAL, OnDriver)
	ON_BN_CLICKED(IDC_SOUND_XAUDIO2, OnDriver)
	ON_BN_CLICKED(IDC_SOUND_DSOUND, OnDriver)
	ON_BN_CLICKED(IDC_SOUND_FMOD, OnDriver)
	ON_BN_CLICKED(IDC_EAX, OnEax)
	ON_BN_CLICKED(IDC_FORCESOUNDSOFT, OnForceSoundSoft)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CSoundDlg message handlers
// ***************************************************************************

BOOL CSoundDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	// the drivers that are installed
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
	{
		if (!hardware.isSoundDriverInstalled((CLIENT_CONFIG::TSoundDriver)i))
			GetDlgItem(s_DriverButtons[i])->ShowWindow(SW_HIDE);
	}

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CSoundDlg::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	// a driver of the file that is not installed leaves every button unchecked
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
		CheckDlgButton(s_DriverButtons[i], i == settings.SoundDriver ? BST_CHECKED : BST_UNCHECKED);
	setRadioTabStop(s_DriverButtons, CLIENT_CONFIG::SoundDriverCount);
	m_Driver = settings.SoundDriver;

	CheckDlgButton(IDC_SOUND_ON, settings.SoundOn ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_EAX, settings.UseEax ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_FORCESOUNDSOFT, settings.ForceSoftwareBuffer ? BST_CHECKED : BST_UNCHECKED);

	// the range of the tracks is the one of the options of the game
	m_Range = settings.TrackRange;
	::SendDlgItemMessageW(m_hWnd, IDC_SOUND_QUALITY, TBM_SETRANGE, TRUE, MAKELPARAM(0, m_Range.MaxPosition));
	::SendDlgItemMessageW(m_hWnd, IDC_SOUND_QUALITY, TBM_SETLINESIZE, 0, 1);
	::SendDlgItemMessageW(m_hWnd, IDC_SOUND_QUALITY, TBM_SETPAGESIZE, 0, 1);
	::SendDlgItemMessageW(m_hWnd, IDC_SOUND_QUALITY, TBM_SETPOS, TRUE, settings.TrackPosition);
	m_TrackPosition = getTrackPosition();

	updateTracksLabel();
	updateState();
	layout();
}

// ***************************************************************************

void CSoundDlg::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.SoundDriver = currentDriver();
	settings.SoundOn = IsDlgButtonChecked(IDC_SOUND_ON) == BST_CHECKED;
	settings.UseEax = IsDlgButtonChecked(IDC_EAX) == BST_CHECKED;
	settings.ForceSoftwareBuffer = IsDlgButtonChecked(IDC_FORCESOUNDSOFT) == BST_CHECKED;
	settings.TrackPosition = getTrackPosition();
}

// ***************************************************************************

void CSoundDlg::retranslateTexts()
{
	// the name of each driver, with a note for one whose library does not load on this computer, which is known
	// once the program that tries it is back
	const CLIENT_CONFIG::CDriverProbes &probes = theApp.getSystem().Probes;
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
		setText(s_DriverButtons[i], CLIENT_CONFIG::getSoundDriverLabel((CLIENT_CONFIG::TSoundDriver)i, probes.getSoundResult((CLIENT_CONFIG::TSoundDriver)i)));

	updateTracksLabel();
}

// ***************************************************************************

void CSoundDlg::layout()
{
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	int y = FORM::PageMargin;

	// *** The drivers that are installed

	int groupY = y;
	y += FORM::GroupTop;
	bool first = true;
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
	{
		if (!hardware.isSoundDriverInstalled((CLIENT_CONFIG::TSoundDriver)i))
			continue;
		if (!first)
			y += FORM::Spacing;
		first = false;
		y += form.placeCheck(GetDlgItem(s_DriverButtons[i]), innerX, y, innerWidth);
	}
	y += FORM::GroupBottom;
	form.place(GetDlgItem(IDC_SOUND_DRIVER_GROUP), x, groupY, width, y - groupY);
	y += FORM::Spacing;

	// *** The parameters. The number of tracks is as wide as it asks for, the slider has the rest of the row.

	groupY = y;
	y += FORM::GroupTop;
	y += form.placeCheck(GetDlgItem(IDC_SOUND_ON), innerX, y, innerWidth) + FORM::Spacing;
	y += form.placeCheck(GetDlgItem(IDC_EAX), innerX, y, innerWidth) + FORM::Spacing;
	y += form.placeCheck(GetDlgItem(IDC_FORCESOUNDSOFT), innerX, y, innerWidth) + FORM::Spacing;
	y += form.placeText(GetDlgItem(IDC_SOUND_TEXT_SB), innerX, y, innerWidth) + FORM::Spacing;

	CWnd *value = GetDlgItem(IDC_SOUND_QUALITY_VALUE);
	CSize valueSize = form.labelSizeHint(value);
	int sliderWidth = innerWidth - FORM::Spacing - valueSize.cx;
	int rowHeight = std::max(FORM::SliderHeight, form.textHeight(value, innerX + sliderWidth + FORM::Spacing, valueSize.cx));
	form.placeSlider(GetDlgItem(IDC_SOUND_QUALITY), innerX, y + (rowHeight - FORM::SliderHeight) / 2, sliderWidth, FORM::SliderHeight);
	form.placeLabel(value, innerX + sliderWidth + FORM::Spacing, y, valueSize.cx, rowHeight);
	y += rowHeight + FORM::GroupBottom;

	form.place(GetDlgItem(IDC_SOUND_PARAMETERS_GROUP), x, groupY, width, y - groupY);
}

// ***************************************************************************

CLIENT_CONFIG::TSoundDriver CSoundDlg::currentDriver() const
{
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
	{
		if (IsDlgButtonChecked(s_DriverButtons[i]) == BST_CHECKED)
			return (CLIENT_CONFIG::TSoundDriver)i;
	}
	return CLIENT_CONFIG::SoundDriverOther;
}

// ***************************************************************************

sint CSoundDlg::getTrackPosition() const
{
	return (sint)::SendDlgItemMessageW(m_hWnd, IDC_SOUND_QUALITY, TBM_GETPOS, 0, 0);
}

// ***************************************************************************

void CSoundDlg::updateTracksLabel()
{
	setText(IDC_SOUND_QUALITY_VALUE, m_Range.getTracksText(getTrackPosition()));
}

// ***************************************************************************

void CSoundDlg::updateState()
{
	BOOL soundOn = IsDlgButtonChecked(IDC_SOUND_ON) == BST_CHECKED;

	// the drivers that are not installed are hidden, and stay disabled: the arrow keys do not reach them
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	GetDlgItem(IDC_SOUND_DRIVER_GROUP)->EnableWindow(soundOn);
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
		GetDlgItem(s_DriverButtons[i])->EnableWindow(soundOn && hardware.isSoundDriverInstalled((CLIENT_CONFIG::TSoundDriver)i));

	GetDlgItem(IDC_EAX)->EnableWindow(soundOn);
	GetDlgItem(IDC_FORCESOUNDSOFT)->EnableWindow(soundOn);
	enableLabel(IDC_SOUND_TEXT_SB, soundOn != FALSE);
	GetDlgItem(IDC_SOUND_QUALITY)->EnableWindow(soundOn);
	enableLabel(IDC_SOUND_QUALITY_VALUE, soundOn != FALSE);
}

// ***************************************************************************

void CSoundDlg::OnSoundOn()
{
	updateState();
	changed();
}

// ***************************************************************************

void CSoundDlg::OnDriver()
{
	// a click on the driver that is selected changes nothing
	CLIENT_CONFIG::TSoundDriver driver = currentDriver();
	if (driver == m_Driver)
		return;
	m_Driver = driver;
	changed();
}

// ***************************************************************************

void CSoundDlg::OnEax()
{
	changed();
}

// ***************************************************************************

void CSoundDlg::OnForceSoundSoft()
{
	changed();
}

// ***************************************************************************

void CSoundDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar *pScrollBar)
{
	// a slider that is where it was is no change
	sint position = getTrackPosition();
	if (position != m_TrackPosition)
	{
		m_TrackPosition = position;

		// the number of tracks takes another width, and the slider with it
		updateTracksLabel();
		layout();
		changed();
	}

	CBaseDialog::OnHScroll(nSBCode, nPos, pScrollBar);
}

// ***************************************************************************
