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

// The check a service and a client make of their database.xml when they start (INVENTORIES::checkItemSlotLeaves,
// game_share/item_slot_leaves.h): the database.xml of this source tree has the item leaves of this build, and each
// kind of difference is found in a made-up file.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/file.h"
#include "nel/misc/path.h"
#include "nel/misc/string_common.h"

#include <cstdio>
#include <string>
#include <vector>

#include "game_share/inventories.h"
#include "game_share/item_slot_leaves.h"

using namespace NLMISC;
using namespace INVENTORIES;

namespace /* anonymous */ {

/// What a made-up database.xml leaves out or adds
struct CVariant
{
	CVariant()
	    : NbPackAnimals(MAX_INVENTORY_ANIMAL)
	    , BagWithoutLastProperty(false)
	    , GuildWithoutInfoVersion(false)
	{
	}

	uint NbPackAnimals;
	bool BagWithoutLastProperty;
	bool GuildWithoutInfoVersion;
	std::string LeafAddedToRoom;
};

/// The leaves of a slot: every property, and the info version
std::string slotLeaves(bool withoutLastProperty, bool withoutInfoVersion, const std::string &added)
{
	std::string text;
	for (uint i = 0; i != NbItemPropId - (withoutLastProperty ? 1 : 0); ++i)
		text += toString("        <leaf name=\"%s\" type=\"I%u\" />\n", CItemSlot::ItemPropStr[i], CItemSlot::DataBitSize[i]);
	if (!withoutInfoVersion)
		text += toString("        <leaf name=\"%s\" type=\"I8\" />\n", InfoVersionStr);
	if (!added.empty())
		text += toString("        <leaf name=\"%s\" type=\"I8\" />\n", added.c_str());
	return text;
}

/// A database.xml with the four kinds of inventory whose slots are sent by property, written as the real file is
std::string databaseText(const CVariant &variant)
{
	std::string text = "<database_description>\n";
	text += "  <branch name=\"INVENTORY\" bank=\"PLR\">\n";
	text += "    <branch name=\"BAG\" clientonly=\"1\">\n      <branch name=\"\" count=\"500\">\n";
	text += slotLeaves(variant.BagWithoutLastProperty, false, std::string());
	text += "      </branch>\n    </branch>\n";
	text += toString("    <branch name=\"PACK_ANIMAL\" count=\"%u\" clientonly=\"1\">\n      <branch name=\"\" count=\"500\">\n", variant.NbPackAnimals);
	text += slotLeaves(false, false, std::string());
	text += "      </branch>\n    </branch>\n";
	text += "    <branch name=\"ROOM\">\n      <leaf name=\"SESSION\" type=\"I16\" />\n      <branch name=\"\" count=\"1000\" clientonly=\"1\">\n";
	text += slotLeaves(false, false, variant.LeafAddedToRoom);
	text += "      </branch>\n    </branch>\n";
	text += "  </branch>\n";
	text += "  <branch name=\"GUILD\" bank=\"GUILD\">\n    <leaf name=\"NAME\" type=\"TEXT\" />\n";
	text += "    <branch name=\"INVENTORY\">\n      <leaf name=\"SESSION\" type=\"I16\" />\n      <branch name=\"\" count=\"1000\" clientonly=\"1\">\n";
	text += slotLeaves(false, variant.GuildWithoutInfoVersion, std::string());
	text += "      </branch>\n    </branch>\n";
	text += "  </branch>\n";
	text += "</database_description>\n";
	return text;
}

/// The differences found in a text, written to a file of the temporary directory
std::vector<std::string> problemsOf(const std::string &text)
{
	const std::string dir = CPath::standardizePath(CPath::getTemporaryDirectory()) + "ryzom_game_share_test";
	CFile::createDirectoryTree(dir);
	const std::string path = dir + "/database.xml";
	FILE *f = fopen(path.c_str(), "wb");
	EXPECT_TRUE(f != nullptr) << path;
	if (f != nullptr)
	{
		fwrite(text.data(), 1, text.size(), f);
		fclose(f);
	}
	std::vector<std::string> problems;
	checkItemSlotLeaves(path, problems);
	return problems;
}

} /* anonymous namespace */

// The file of this source tree is the one of this build
TEST(ItemSlotLeaves, RepositoryFile)
{
	std::vector<std::string> problems;
	checkItemSlotLeaves(RYZOM_DATABASE_XML, problems);
	for (uint i = 0; i != problems.size(); ++i)
		ADD_FAILURE() << RYZOM_DATABASE_XML << " (built " << itemSlotBuildName() << "): " << problems[i];
}

TEST(ItemSlotLeaves, Differences)
{
	// nothing to say of a file with every property in every inventory
	EXPECT_TRUE(problemsOf(databaseText(CVariant())).empty());

	// a leaf that is no property
	{
		CVariant variant;
		variant.LeafAddedToRoom = "NOT_A_PROPERTY";
		std::vector<std::string> problems = problemsOf(databaseText(variant));
		ASSERT_EQ(1u, problems.size());
		EXPECT_NE(std::string::npos, problems[0].find("'NOT_A_PROPERTY'")) << problems[0];
		EXPECT_NE(std::string::npos, problems[0].find("'INVENTORY:ROOM'")) << problems[0];
	}

	// a property without a leaf in the bag
	{
		CVariant variant;
		variant.BagWithoutLastProperty = true;
		std::vector<std::string> problems = problemsOf(databaseText(variant));
		ASSERT_EQ(1u, problems.size());
		EXPECT_NE(std::string::npos, problems[0].find(std::string("'") + CItemSlot::ItemPropStr[NbItemPropId - 1] + "'")) << problems[0];
		EXPECT_NE(std::string::npos, problems[0].find("'INVENTORY:BAG'")) << problems[0];
	}

	// a slot without the info version
	{
		CVariant variant;
		variant.GuildWithoutInfoVersion = true;
		std::vector<std::string> problems = problemsOf(databaseText(variant));
		ASSERT_EQ(1u, problems.size());
		EXPECT_NE(std::string::npos, problems[0].find(std::string("'") + InfoVersionStr + "'")) << problems[0];
		EXPECT_NE(std::string::npos, problems[0].find("'GUILD:INVENTORY'")) << problems[0];
	}

	// an inventory without a branch: one pack animal fewer than this build has
	{
		CVariant variant;
		variant.NbPackAnimals = MAX_INVENTORY_ANIMAL - 1;
		std::vector<std::string> problems = problemsOf(databaseText(variant));
		ASSERT_EQ(1u, problems.size());
		EXPECT_NE(std::string::npos, problems[0].find(toString("'INVENTORY:PACK_ANIMAL%u'", (uint)(MAX_INVENTORY_ANIMAL - 1)))) << problems[0];
	}

	// a file that cannot be read
	EXPECT_EQ(1u, problemsOf("<database_description><branch></database_description>").size());
	{
		std::vector<std::string> problems;
		checkItemSlotLeaves(CPath::standardizePath(CPath::getTemporaryDirectory()) + "ryzom_game_share_test/not_there.xml", problems);
		EXPECT_EQ(1u, problems.size());
	}
}

/* end of file */
