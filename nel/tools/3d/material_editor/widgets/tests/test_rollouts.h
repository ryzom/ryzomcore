/**
 * \file test_rollouts.h
 * \brief The rollouts of the NeL Material script, transcribed by hand into the builder API of CRolloutLayout.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
 *
 * A demonstration of the builder and the fixture of the layout tests. Every control, in the order and with the
 * attributes (`across`, `align`, `width`, `height`) and the labels of the script, is written out here by hand; the
 * package that builds the real panels from the parameter catalogue replaces this with generated calls.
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

#ifndef MTLED_TEST_ROLLOUTS_H
#define MTLED_TEST_ROLLOUTS_H

#include <QString>
#include <QStringList>

#include "widgets/rollout_layout.h"

namespace NLMTLTEST {

/// The titles of the rollouts that exist in the fixture
QStringList rolloutTitles();

void buildBasicParameters(NLMTLUI::CRolloutLayout *layout);
void buildNelMaterial(NLMTLUI::CRolloutLayout *layout);
void buildNelTextures(NLMTLUI::CRolloutLayout *layout);
/// \param slot 1 to 4
void buildNelSlot(NLMTLUI::CRolloutLayout *layout, int slot);

/// Builds the rollout with this title into the layout
void buildRollout(const QString &title, NLMTLUI::CRolloutLayout *layout);

/// A panel with its layout built for the rollout of this title, at the scale; the layout is activated, so that the
/// widgets have their geometry. The caller owns the panel.
QWidget *createPanel(const QString &title, double scale, NLMTLUI::CRolloutLayout **layout = nullptr);

} // namespace NLMTLTEST

#endif // MTLED_TEST_ROLLOUTS_H
