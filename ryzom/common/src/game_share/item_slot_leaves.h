// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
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

#ifndef RY_ITEM_SLOT_LEAVES_H
#define RY_ITEM_SLOT_LEAVES_H

#include "nel/misc/types_nl.h"

#include <string>
#include <vector>

namespace INVENTORIES
{
	/**
	 * Compares the properties of an inventory slot (CItemSlot::ItemPropStr, inventories.h) with the item leaves of
	 * a database.xml, for the inventories whose slots are sent by property: the bag, the pack animals, the room and
	 * the guild inventory. The client places a property by the name of its leaf, and the list of properties is not
	 * the same in a build with RYZOM_FORGE and in one without: a program that runs with the file of the other build
	 * drops what it cannot place, or never fills leaves that the interface reads. A service and a client check
	 * their own file with this when they start.
	 *
	 * A difference is:
	 * - an inventory without a branch of slots
	 * - a leaf of a slot that is no property and not the info version: nothing would ever set it
	 * - a slot without the info version leaf
	 * - a property without a leaf in the bag, which has them all (the other inventories leave out what they do
	 *   not show, such as the price in the room)
	 *
	 * \param databaseXmlFile the path of the file
	 * \param problems receives one sentence for each difference, and one when the file cannot be read; it is left
	 * empty when the file is the one of this build
	 */
	void checkItemSlotLeaves(const std::string &databaseXmlFile, std::vector<std::string> &problems);

	/// "with RYZOM_FORGE" or "without RYZOM_FORGE", as this program was built, for the messages about it
	const char *itemSlotBuildName();

} // namespace INVENTORIES

#endif // RY_ITEM_SLOT_LEAVES_H

/* End of item_slot_leaves.h */
