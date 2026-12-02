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

#include "StdAfx.h"
#include "base_dialog.h"
#include "client_config.h"
#include "client_configDlg.h"
#include "localize.h"

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CBaseDialog, CDialog)
	ON_WM_DESTROY()
	ON_WM_CTLCOLOR()
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************

CBaseDialog::CBaseDialog(uint id, CWnd *pParent)
    : CDialog(id, pParent)
    , m_Loading(false)
{
}

// ***************************************************************************

BOOL CBaseDialog::OnInitDialog()
{
	CDialog::OnInitDialog();

	FormMetrics.setFont(this);
	Localize::registerKeys(this);

	return TRUE;
}

// ***************************************************************************

void CBaseDialog::OnDestroy()
{
	Localize::unregisterKeys(this);
	CFormLayout::forget(this);
	CDialog::OnDestroy();
}

// ***************************************************************************

HBRUSH CBaseDialog::OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor)
{
	HBRUSH brush = CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
	if (nCtlColor == CTLCOLOR_STATIC && m_DisabledLabels.find(pWnd->GetDlgCtrlID()) != m_DisabledLabels.end())
		pDC->SetTextColor(::GetSysColor(COLOR_GRAYTEXT));
	return brush;
}

// ***************************************************************************

void CBaseDialog::enableLabel(int id, bool enabled)
{
	bool wasEnabled = isLabelEnabled(id);
	if (enabled)
		m_DisabledLabels.erase(id);
	else
		m_DisabledLabels.insert(id);
	if (wasEnabled != enabled)
		GetDlgItem(id)->Invalidate();
}

// ***************************************************************************

bool CBaseDialog::isLabelEnabled(int id) const
{
	return m_DisabledLabels.find(id) == m_DisabledLabels.end();
}

// ***************************************************************************

void CBaseDialog::load(const CLIENT_CONFIG::CSettings &settings)
{
	m_Loading = true;
	loadSettings(settings);
	m_Loading = false;
}

// ***************************************************************************

void CBaseDialog::save(CLIENT_CONFIG::CSettings & /* settings */) const
{
}

// ***************************************************************************

void CBaseDialog::retranslate()
{
	m_Loading = true;
	retranslateTexts();
	m_Loading = false;
	layout();
}

// ***************************************************************************

void CBaseDialog::loadSettings(const CLIENT_CONFIG::CSettings & /* settings */)
{
}

// ***************************************************************************

void CBaseDialog::retranslateTexts()
{
}

// ***************************************************************************

void CBaseDialog::changed()
{
	if (!m_Loading)
		((CClient_configDlg *)GetParent())->setModified(true);
}

// ***************************************************************************

CFormLayout CBaseDialog::getLayout()
{
	return CFormLayout(this, FORM::PageX, FORM::PageY);
}

// ***************************************************************************

void CBaseDialog::setText(int id, const std::string &text)
{
	::SetDlgItemTextW(m_hWnd, id, nlUtf8ToWide(text));
}

// ***************************************************************************

void CBaseDialog::setRadioTabStop(const int *ids, int count)
{
	int stop = -1;
	for (int i = 0; i < count; ++i)
	{
		if (IsDlgButtonChecked(ids[i]) == BST_CHECKED)
			stop = i;
	}
	for (int i = 0; i < count && stop < 0; ++i)
	{
		if (GetDlgItem(ids[i])->GetStyle() & WS_VISIBLE)
			stop = i;
	}
	for (int i = 0; i < count; ++i)
		GetDlgItem(ids[i])->ModifyStyle(i == stop ? 0 : WS_TABSTOP, i == stop ? WS_TABSTOP : 0);
}

// ***************************************************************************

int CBaseDialog::layoutInfoRows(CFormLayout &form, const int *labelIds, const int *valueIds, int count, int x, int y, int width)
{
	// what the texts of each column ask for, and what they need at least: their widest word, as a text breaks
	// between words only
	int hint[2] = { 0, 0 };
	int least[2] = { 0, 0 };
	for (int i = 0; i < count; ++i)
	{
		hint[0] = std::max(hint[0], (int)form.labelSizeHint(GetDlgItem(labelIds[i])).cx);
		hint[1] = std::max(hint[1], (int)form.labelSizeHint(GetDlgItem(valueIds[i])).cx);
		least[0] = std::max(least[0], form.widestWordWidth(GetDlgItem(labelIds[i])));
		least[1] = std::max(least[1], form.widestWordWidth(GetDlgItem(valueIds[i])));
	}

	// The columns of a grid layout of Qt that has no stretch: equal shares, and a column that asks for more than
	// its share takes it from the other one
	int space = width - FORM::Spacing;
	int columnWidth[2];
	columnWidth[0] = (space + 1) / 2;
	columnWidth[1] = space - columnWidth[0];
	if (hint[1] > columnWidth[1] && hint[0] <= space - hint[1])
	{
		columnWidth[1] = hint[1];
		columnWidth[0] = space - hint[1];
	}
	else if (hint[0] > columnWidth[0] && hint[1] <= space - hint[0])
	{
		columnWidth[0] = hint[0];
		columnWidth[1] = space - hint[0];
	}
	else if (hint[0] > columnWidth[0] && hint[1] > columnWidth[1])
	{
		// both ask for more than there is: in proportion
		columnWidth[0] = space * hint[0] / (hint[0] + hint[1]);
		columnWidth[1] = space - columnWidth[0];
	}

	// a column that is narrower than its widest word takes the room of it from the other one, as far as that one
	// has more than its own
	for (int c = 0; c < 2; ++c)
	{
		if (columnWidth[c] < least[c] && columnWidth[1 - c] > least[1 - c])
		{
			columnWidth[c] = std::min(least[c], space - least[1 - c]);
			columnWidth[1 - c] = space - columnWidth[c];
		}
	}

	int valueX = x + columnWidth[0] + FORM::Spacing;
	for (int i = 0; i < count; ++i)
	{
		CWnd *label = GetDlgItem(labelIds[i]);
		CWnd *value = GetDlgItem(valueIds[i]);
		int height = std::max(form.textHeight(label, x, columnWidth[0]), form.textHeight(value, valueX, columnWidth[1]));
		form.placeLabel(label, x, y, columnWidth[0], height);
		form.placeLabel(value, valueX, y, columnWidth[1], height);
		y += height;
		if (i + 1 < count)
			y += FORM::Spacing;
	}
	return y;
}

// ***************************************************************************

void CBaseDialog::OnOK()
{
	((CClient_configDlg *)GetParent())->OnOK();
}

// ***************************************************************************

void CBaseDialog::OnCancel()
{
	((CClient_configDlg *)GetParent())->OnCancel();
}

// ***************************************************************************
