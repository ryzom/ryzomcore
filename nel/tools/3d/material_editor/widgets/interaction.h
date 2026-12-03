/**
 * \file interaction.h
 * \brief The signal convention of every widget that edits a value (the IInteraction convention).
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
 *
 * The editor keeps one undo step per user gesture, not one per intermediate value. The widgets of this library
 * therefore tell the application how an edit came about with the same four signals, whatever the value type
 * (CSpinner: double, CColorSwatch: QColor, CGradientSlider: int ...). A widget that follows the convention declares:
 *
 *     void interactionStarted();
 *     void valueChanging(T value);
 *     void interactionFinished(bool committed);
 *     void valueEdited(T value);
 *
 * Two kinds of user action exist and never mix:
 *
 *  1. A gesture: a drag, a click and hold on an arrow, a session of the colour selector, a burst of wheel notches
 *     or arrow keys on a spinner (CSpinner: it ends after a short pause, when the focus leaves, or when another
 *     control is used, CSpinner::finishBurst). It is bracketed:
 *
 *         interactionStarted()
 *         valueChanging(v)       zero or more times, every time the value the user sees changes
 *         interactionFinished(c) exactly once; c is true when the gesture is kept, false when it was cancelled
 *
 *     A cancelled gesture (Escape during a drag) first emits valueChanging(v0) with the value from before the
 *     gesture when the value had moved, so that everything that followed the live values returns to v0, and then
 *     interactionFinished(false). The application throws away what it collected for the gesture. A kept gesture
 *     ends with the value of its last valueChanging(); there is no valueEdited() for it.
 *
 *  2. A single committed change that is not part of a gesture: a typed value confirmed with Enter or Tab, a reset, a
 *     drop. It emits valueEdited(v) once, with no bracket.
 *
 * The application merges by these rules: the undo command of a gesture starts at interactionStarted(), absorbs every
 * valueChanging(), is dropped at interactionFinished(false) and is closed at interactionFinished(true). A
 * valueEdited() is a command of its own. Programmatic changes (setValue, setColor) emit none of the four signals, so
 * that a model that pushes values into the widgets cannot loop. A widget that has a plain "something changed"
 * notification for a view to follow (CColorSwatch::colorChanged) names it differently and says so.
 *
 * Both phases are not nested: interactionStarted() is never emitted twice without an interactionFinished() between.
 * CInteractionPhase enforces that for the widgets of this library.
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

#ifndef MTLED_INTERACTION_H
#define MTLED_INTERACTION_H

namespace NLMTLUI {

/// Tracks whether a gesture is running, so that a widget can neither start one twice nor finish one that did not
/// start. A widget calls begin() before it emits interactionStarted() and emits only when begin() returned true, and
/// the same with end() and interactionFinished().
class CInteractionPhase
{
public:
	/// \return true when the gesture starts now, false when one was already running
	bool begin()
	{
		if (m_Active)
			return false;
		m_Active = true;
		return true;
	}

	/// \return true when a gesture was running and ends now
	bool end()
	{
		if (!m_Active)
			return false;
		m_Active = false;
		return true;
	}

	bool active() const { return m_Active; }

private:
	bool m_Active = false;
};

} // namespace NLMTLUI

#endif // MTLED_INTERACTION_H
