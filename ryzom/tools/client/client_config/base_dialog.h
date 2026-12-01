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

#ifndef NL_BASE_DIALOG_H
#define NL_BASE_DIALOG_H

#include "nel/misc/types_nl.h"

#include "layout.h"

#include <set>

namespace CLIENT_CONFIG {
struct CSettings;
}

/**
 * Base dialog for option dialogs
 *
 * A page shows a part of the settings (client_config_common/settings.h) and reads it back. What the settings are
 * in the configuration file is not its business.
 *
 * \author Cyril 'Hulud' Corvazier
 * \author Nevrax France
 * \date 2003
 */
class CBaseDialog : public CDialog
{
public:
	/// Constructor
	CBaseDialog(uint id, CWnd *pParent = nullptr);

	/// Shows the settings
	void load(const CLIENT_CONFIG::CSettings &settings);

	/// Puts what the page shows into the settings
	virtual void save(CLIENT_CONFIG::CSettings &settings) const;

	/// Sets the texts of the page that are not the texts of its template (the values beside the sliders, the lists),
	/// once the language is loaded and each time it changes, then places the controls for these texts
	void retranslate();

	/// Places the controls of the page as the form of the Qt tool does, for the texts they have
	virtual void layout() = 0;

	/// Tells if a label of the page is shown as enabled
	bool isLabelEnabled(int id) const;

	/// On ok
	virtual void OnOK() NL_OVERRIDE;
	virtual void OnCancel() NL_OVERRIDE;

protected:
	virtual void loadSettings(const CLIENT_CONFIG::CSettings &settings);
	virtual void retranslateTexts();

	/// The page is setting its controls: their notifications are not changes of the user
	bool isLoading() const { return m_Loading; }

	/// The user changed a setting: tells the dialog, unless the page itself is setting its controls
	void changed();

	/// A layout for the controls of the page, which knows where the page is in the dialog
	CFormLayout getLayout();

	/// Sets the text of a control of the page, in UTF-8
	void setText(int id, const std::string &text);

	/// Shows a label of the page as enabled or as disabled. A label of the system that is disabled draws its
	/// text embossed: the label stays enabled, and has the grey of a text that is disabled.
	void enableLabel(int id, bool enabled);

	/// Gives the Tab key its stop in a group of radio buttons: the one that is checked, and the first one that is
	/// shown when none is (a driver of the file that is not installed), so that the group can still be reached
	void setRadioTabStop(const int *ids, int count);

	/// Places the rows of an information page: a label and its value side by side, each row as high as the
	/// taller of the two. The two columns share the width, unless the texts of one ask for more than its half:
	/// then it has what they ask for, and the other one the rest. Returns where the rows end.
	int layoutInfoRows(CFormLayout &form, const int *labelIds, const int *valueIds, int count, int x, int y, int width);

	virtual BOOL OnInitDialog() NL_OVERRIDE;
	afx_msg void OnDestroy();
	afx_msg HBRUSH OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor);
	DECLARE_MESSAGE_MAP()

private:
	bool m_Loading;
	std::set<int> m_DisabledLabels;
};


#endif // NL_BASE_DIALOG_H

/* End of base_dialog.h */
