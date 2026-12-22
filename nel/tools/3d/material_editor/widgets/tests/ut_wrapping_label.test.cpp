/**
 * \file ut_wrapping_label.test.cpp
 * \brief Tests of CWrappingLabel, a label that asks for no width, and of shortWords, which cuts long names for it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QVBoxLayout>

#include "widgets/wrapping_label.h"

using namespace NLMTLUI;

// The least width of a panel does not depend on the text of the label; its height is that of the lines the text takes
TEST(CUTMtlWrappingLabel, asksForNoWidthAndTakesTheHeightOfItsLines)
{
	QWidget panel;
	QVBoxLayout *layout = new QVBoxLayout(&panel);
	layout->setContentsMargins(0, 0, 0, 0);
	CWrappingLabel *label = new CWrappingLabel(QStringLiteral("Export: a shape"), &panel);
	layout->addWidget(label);
	layout->addStretch(1);
	const int least = panel.minimumSizeHint().width();
	panel.resize(200, 300);
	panel.show();
	QCoreApplication::processEvents();
	const int line = label->height();
	label->setText(QStringLiteral("Export: the particle system 'a_name_without_a_place_to_break_it_0123456789.ps', in the instance group 'another_name_of_the_kind'"));
	QCoreApplication::processEvents();
	EXPECT_EQ(least, panel.minimumSizeHint().width());
	EXPECT_EQ(200, label->width());
	EXPECT_GE(label->height(), 2 * line);
}

// A name longer than a line of a narrow panel is cut in its middle, inside its quotes; the others, and the spaces, stay
TEST(CUTMtlWrappingLabel, shortWordsCutsLongNamesInTheMiddle)
{
	EXPECT_EQ("Export: a shape,  in 'a_group'", shortWords(QStringLiteral("Export: a shape,  in 'a_group'")).toStdString());
	const QString name = QStringLiteral("0123456789").repeated(5);
	const QString cut = shortWords(QStringLiteral("the '%1' of it").arg(name), 21);
	EXPECT_EQ("the '012345678...123456789' of it", cut.toStdString());
	EXPECT_EQ("the '" + name.toStdString() + "'", shortWords(QStringLiteral("the '%1'").arg(name), 50).toStdString());
	EXPECT_TRUE(shortWords(QString()).isEmpty());
}
