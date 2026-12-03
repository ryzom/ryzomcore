// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

#ifndef NL_INT_EDIT_H
#define NL_INT_EDIT_H

#include "nel/misc/types_nl.h"

/**
 * A field for a whole number, which takes nothing else: digits, as many as the number may have, and a minus sign
 * in front of them when the number may be negative. As the number fields of the Qt tool (QIntValidator).
 */
class CIntEdit : public CEdit
{
public:
	CIntEdit();

	/// The digits the number may have, and whether it may be negative
	void setRange(uint maxDigits, bool allowNegative);

	/// The number of the field, 0 when it is empty
	sint32 getValue() const;
	void setValue(sint32 value);

protected:
	afx_msg void OnChar(UINT nChar, UINT nRepCnt, UINT nFlags);
	afx_msg LRESULT OnPaste(WPARAM wParam, LPARAM lParam);
	DECLARE_MESSAGE_MAP()

private:
	/// A text the field may hold, also on the way to a number ("", "-")
	bool isValid(const CString &text) const;

	uint m_MaxDigits;
	bool m_AllowNegative;
};

#endif // NL_INT_EDIT_H

/* End of int_edit.h */
