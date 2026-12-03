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

// display_details_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "display_details_dlg.h"
#include "localize.h"

#include "client_config_common/settings.h"

// ***************************************************************************

namespace {

/// The controls of a slider: its group box, its label, the slider and the name of its level
struct CSliderControls
{
	int Group;
	int Text;
	int Slider;
	int Value;
};

/// The three detail sliders in the order of TDetailGroup, then the one of the textures
const int s_TextureSlider = CLIENT_CONFIG::DetailGroupCount;
const CSliderControls s_Sliders[] = {
	{ IDC_LANDSCAPE_GROUP, IDC_LANDSCAPE_TEXT, IDC_LANDSCAPE_QUALITY, IDC_LANDSCAPE_QUALITY_VALUE },
	{ IDC_CHARACTER_GROUP, IDC_CHARACTER_TEXT, IDC_CHARACTER_QUALITY, IDC_CHARACTER_QUALITY_VALUE },
	{ IDC_FX_GROUP, IDC_FX_TEXT, IDC_FX_QUALITY, IDC_FX_QUALITY_VALUE },
	{ IDC_TEXTURE_GROUP, IDC_TEXTURE_TEXT, IDC_TEXTURE_QUALITY, IDC_TEXTURE_QUALITY_VALUE }
};

} /* anonymous namespace */

// ***************************************************************************
// CDisplayDetailsDlg dialog
// ***************************************************************************

CDisplayDetailsDlg::CDisplayDetailsDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDisplayDetailsDlg::IDD, pParent)
{
	//{{AFX_DATA_INIT(CDisplayDetailsDlg)
	//}}AFX_DATA_INIT
	for (int i = 0; i < SliderCount; ++i)
		m_Position[i] = 0;
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CDisplayDetailsDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDisplayDetailsDlg)
	ON_WM_HSCROLL()
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CDisplayDetailsDlg message handlers
// ***************************************************************************

BOOL CDisplayDetailsDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	for (int i = 0; i < CLIENT_CONFIG::DetailGroupCount; ++i)
	{
		::SendDlgItemMessageW(m_hWnd, s_Sliders[i].Slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, CLIENT_CONFIG::QualityCount - 1));
		::SendDlgItemMessageW(m_hWnd, s_Sliders[i].Slider, TBM_SETPAGESIZE, 0, CLIENT_CONFIG::QualityCount - 1);
	}

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

sint CDisplayDetailsDlg::getSlider(int slider) const
{
	return (sint)::SendDlgItemMessageW(m_hWnd, s_Sliders[slider].Slider, TBM_GETPOS, 0, 0);
}

// ***************************************************************************

void CDisplayDetailsDlg::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	for (int i = 0; i < CLIENT_CONFIG::DetailGroupCount; ++i)
		::SendDlgItemMessageW(m_hWnd, s_Sliders[i].Slider, TBM_SETPOS, TRUE, settings.Quality[i]);

	// the high level needs the high definition textures
	::SendDlgItemMessageW(m_hWnd, s_Sliders[s_TextureSlider].Slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, settings.MaxTextureQuality));
	::SendDlgItemMessageW(m_hWnd, s_Sliders[s_TextureSlider].Slider, TBM_SETPAGESIZE, 0, CLIENT_CONFIG::QualityCount - 1);
	::SendDlgItemMessageW(m_hWnd, s_Sliders[s_TextureSlider].Slider, TBM_SETPOS, TRUE, settings.TextureQuality);

	for (int i = 0; i < SliderCount; ++i)
		m_Position[i] = getSlider(i);

	updateLabels();
	layout();
}

// ***************************************************************************

void CDisplayDetailsDlg::save(CLIENT_CONFIG::CSettings &settings) const
{
	for (int i = 0; i < CLIENT_CONFIG::DetailGroupCount; ++i)
		settings.Quality[i] = getSlider(i);
	settings.TextureQuality = getSlider(s_TextureSlider);
}

// ***************************************************************************

void CDisplayDetailsDlg::retranslateTexts()
{
	updateLabels();
}

// ***************************************************************************

void CDisplayDetailsDlg::layout()
{
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	int y = FORM::PageMargin;

	// Each slider in its group box, under its label. The name of the level is as wide as it asks for, on two
	// lines when it is long, and the slider has the rest of the row.
	for (int i = 0; i < SliderCount; ++i)
	{
		const CSliderControls &controls = s_Sliders[i];
		int groupY = y;
		y += FORM::GroupTop;
		y += form.placeText(GetDlgItem(controls.Text), innerX, y, innerWidth) + FORM::Spacing;

		CWnd *value = GetDlgItem(controls.Value);
		CSize valueSize = form.labelSizeHint(value);
		int sliderWidth = innerWidth - FORM::Spacing - valueSize.cx;
		int rowHeight = std::max(FORM::SliderHeight, form.textHeight(value, innerX + sliderWidth + FORM::Spacing, valueSize.cx));
		form.placeSlider(GetDlgItem(controls.Slider), innerX, y + (rowHeight - FORM::SliderHeight) / 2, sliderWidth, FORM::SliderHeight);
		form.placeLabel(value, innerX + sliderWidth + FORM::Spacing, y, valueSize.cx, rowHeight);
		y += rowHeight + FORM::GroupBottom;

		form.place(GetDlgItem(controls.Group), x, groupY, width, y - groupY);
		y += FORM::Spacing;
	}
}

// ***************************************************************************

void CDisplayDetailsDlg::updateLabels()
{
	for (int i = 0; i < CLIENT_CONFIG::DetailGroupCount; ++i)
		::SetDlgItemTextW(m_hWnd, s_Sliders[i].Value, Localize::text(CLIENT_CONFIG::getQualityTextKey(getSlider(i))).c_str());
	::SetDlgItemTextW(m_hWnd, s_Sliders[s_TextureSlider].Value, Localize::text(CLIENT_CONFIG::getTextureQualityTextKey(getSlider(s_TextureSlider))).c_str());
}

// ***************************************************************************

void CDisplayDetailsDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar *pScrollBar)
{
	// a slider that is where it was is no change
	bool moved = false;
	for (int i = 0; i < SliderCount; ++i)
	{
		sint position = getSlider(i);
		if (position != m_Position[i])
		{
			m_Position[i] = position;
			moved = true;
		}
	}
	if (moved)
	{
		// the name of the level takes another width, and the slider with it
		updateLabels();
		layout();
		changed();
	}

	CBaseDialog::OnHScroll(nSBCode, nPos, pScrollBar);
}

// ***************************************************************************
