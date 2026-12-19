/**
 * \file derived_palette.cpp
 * \brief Colours of a widget's own that are made from the palette it inherits, and made again when that palette changes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "widgets/derived_palette.h"

#include <QApplication>
#include <QEvent>
#include <QWidget>

namespace NLMTLUI {

namespace {

const char *s_DeriverName = "nlDerivedPalette";

/// Makes the colours of its widget again at each change of the palette the widget gets.
class CPaletteDeriver : public QObject
{
public:
	explicit CPaletteDeriver(QWidget *widget)
	    : QObject(widget)
	    , m_Widget(widget)
	{
		setObjectName(QString::fromLatin1(s_DeriverName));
		widget->installEventFilter(this);
	}

	void setDerive(const TDerivePalette &derive)
	{
		m_Derive = derive;
		apply();
	}

	void apply()
	{
		// (the palette set here comes back as a change of the widget's palette)
		if (m_Applying)
			return;
		m_Applying = true;
		QPalette own;
		if (m_Derive)
			m_Derive(QApplication::palette(), own);
		m_Widget->setPalette(own);
		m_Applying = false;
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (watched == m_Widget && event->type() == QEvent::PaletteChange)
			apply();
		return QObject::eventFilter(watched, event);
	}

private:
	QWidget *m_Widget;
	TDerivePalette m_Derive;
	bool m_Applying = false;
};

} // namespace

void setDerivedPalette(QWidget *widget, const TDerivePalette &derive)
{
	if (!widget)
		return;
	CPaletteDeriver *deriver = static_cast<CPaletteDeriver *>(widget->findChild<QObject *>(QString::fromLatin1(s_DeriverName), Qt::FindDirectChildrenOnly));
	if (!deriver)
		deriver = new CPaletteDeriver(widget);
	deriver->setDerive(derive);
}

} // namespace NLMTLUI
