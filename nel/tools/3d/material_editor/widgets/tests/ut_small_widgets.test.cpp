/**
 * \file ut_small_widgets.test.cpp
 * \brief Tests of the small shared widgets: CElidedLabel and CGroupBox.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include "test_support.h"
#include "widgets/elided_controls.h"
#include "widgets/elided_label.h"
#include "widgets/group_box.h"

using namespace NLMTLUI;

TEST(CUTMtlSmallWidgets, elidedLabelCutsAtItsWidth)
{
	CElidedLabel label(QStringLiteral("Reflectivity fresnel (bias/scale/power)"));
	const int full = label.sizeHint().width();
	ASSERT_GT(full, 60);

	label.resize(full, label.sizeHint().height());
	EXPECT_FALSE(label.isElided());
	EXPECT_EQ(label.text(), label.displayedText());

	label.resize(full / 2, label.sizeHint().height());
	EXPECT_TRUE(label.isElided());
	EXPECT_LT(label.displayedText().size(), label.text().size());
	EXPECT_TRUE(label.displayedText().endsWith(QChar(0x2026)) || label.displayedText().endsWith(QStringLiteral("...")));
	EXPECT_EQ(full, label.sizeHint().width()) << "the size hint is the whole text whatever the width is";
	EXPECT_LT(label.minimumSizeHint().width(), full / 2);
}

TEST(CUTMtlSmallWidgets, elidedLabelTextChange)
{
	CElidedLabel label;
	EXPECT_EQ(0, label.sizeHint().width());
	label.setText(QStringLiteral("Ambient"));
	EXPECT_GT(label.sizeHint().width(), 0);
	EXPECT_EQ(QStringLiteral("Ambient"), label.text());
}

TEST(CUTMtlSmallWidgets, groupBoxPaintsItsCaption)
{
	CGroupBox box(QStringLiteral("Standard Lighting"));
	NLMTLTEST::prepare(&box, QSize(200, 60));
	const QImage image = box.grab().toImage();
	ASSERT_FALSE(image.isNull());
	EXPECT_EQ(QSize(200, 60), image.size());
	EXPECT_GE(box.minimumSizeHint().width(), box.fontMetrics().horizontalAdvance(box.title()));
	EXPECT_GT(box.titleHeight(), 0);
	NLMTLTEST::saveWidget(&box, QStringLiteral("group_box"));
}

TEST(CUTMtlSmallWidgets, elidedCheckBoxCutsItsText)
{
	CElidedCheckBox box(QStringLiteral("Calc reflectivity on envmap"));
	box.resize(box.sizeHint());
	EXPECT_FALSE(box.isElided());
	box.resize(80, box.sizeHint().height());
	EXPECT_TRUE(box.isElided());
	EXPECT_LT(box.minimumSizeHint().width(), box.sizeHint().width());
	box.setChecked(true);
	EXPECT_TRUE(box.isChecked()) << "still an ordinary check box";
	NLMTLTEST::saveWidget(&box, QStringLiteral("elided_check_box"));
}

TEST(CUTMtlSmallWidgets, elidedPushButtonCutsItsText)
{
	CElidedPushButton button(QStringLiteral("Setup Alpha Additive"));
	button.resize(button.sizeHint());
	EXPECT_FALSE(button.isElided());
	button.resize(60, button.sizeHint().height());
	EXPECT_TRUE(button.isElided());
	EXPECT_LT(button.minimumSizeHint().width(), button.sizeHint().width());
	int clicks = 0;
	QObject::connect(&button, &QPushButton::clicked, [&clicks]() { ++clicks; });
	button.click();
	EXPECT_EQ(1, clicks);
}
