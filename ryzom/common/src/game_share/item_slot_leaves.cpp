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

#include "stdpch.h"
#include "item_slot_leaves.h"
#include "inventories.h"

#include "nel/misc/algo.h"
#include "nel/misc/file.h"
#include "nel/misc/i_xml.h"
#include "nel/misc/string_common.h"
#include "nel/misc/xml_auto_ptr.h"

#include <libxml/parser.h>

#include <set>

using namespace NLMISC;

namespace /* anonymous */ {

/// The <branch> of that name among the children of an element of database.xml. A branch with a count stands for
/// the names "NAME0" to "NAME<count - 1>"; the slots of an inventory are the branch without a name.
xmlNodePtr findDatabaseBranch(xmlNodePtr parent, const std::string &name)
{
	for (xmlNodePtr child = CIXml::getFirstChildNode(parent, "branch"); child != nullptr; child = CIXml::getNextChildNode(child, "branch"))
	{
		CXMLAutoPtr branchName((const char *)xmlGetProp(child, (const xmlChar *)"name"));
		if (!branchName)
			continue;
		const std::string prefix = branchName.str();
		if (name == prefix)
			return child;

		CXMLAutoPtr count((const char *)xmlGetProp(child, (const xmlChar *)"count"));
		if (!count || prefix.empty() || name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0)
			continue;
		const std::string number = name.substr(prefix.size());
		uint nb = 0;
		uint index = 0;
		if (fromString(count.str(), nb) && fromString(number, index) && index < nb && toString(index) == number)
			return child;
	}
	return nullptr;
}

} /* anonymous namespace */

namespace INVENTORIES
{

const char *itemSlotBuildName()
{
#ifdef RYZOM_FORGE
	return "with RYZOM_FORGE";
#else
	return "without RYZOM_FORGE";
#endif
}

void checkItemSlotLeaves(const std::string &databaseXmlFile, std::vector<std::string> &problems)
{
	// the inventories whose slots are sent by property, under the names the client looks them up by
	std::vector<std::string> inventories;
	for (uint i = 0; i != CInventoryCategoryForCharacter::NbInventoryIds; ++i)
		inventories.push_back(CInventoryCategoryForCharacter::getDbStr((CInventoryCategoryForCharacter::TInventoryId)i));
	for (uint i = 0; i != CInventoryCategoryForGuild::NbInventoryIds; ++i)
		inventories.push_back(CInventoryCategoryForGuild::getDbStr((CInventoryCategoryForGuild::TInventoryId)i));
	const std::string bag = CInventoryCategoryForCharacter::getDbStr(CInventoryCategoryForCharacter::Bag);

	CIFile file;
	if (!file.open(databaseXmlFile))
	{
		problems.push_back(NLMISC::toString("'%s' cannot be opened", databaseXmlFile.c_str()));
		return;
	}
	CIXml xml;
	try
	{
		if (!xml.init(file))
		{
			problems.push_back(NLMISC::toString("'%s' is not well-formed XML", databaseXmlFile.c_str()));
			return;
		}
	}
	catch (const Exception &e)
	{
		problems.push_back(NLMISC::toString("'%s' cannot be read as XML: %s", databaseXmlFile.c_str(), e.what()));
		return;
	}

	for (uint i = 0; i != inventories.size(); ++i)
	{
		// the branch of the inventory, then the branch of its slots, which has no name
		std::vector<std::string> path;
		splitString(inventories[i], ":", path);
		path.push_back(std::string());
		xmlNodePtr node = xml.getRootNode();
		for (uint p = 0; p != path.size() && node != nullptr; ++p)
			node = findDatabaseBranch(node, path[p]);
		if (node == nullptr)
		{
			problems.push_back(NLMISC::toString("the inventory '%s' has no branch of slots", inventories[i].c_str()));
			continue;
		}

		std::set<std::string> leaves;
		for (xmlNodePtr leaf = CIXml::getFirstChildNode(node, "leaf"); leaf != nullptr; leaf = CIXml::getNextChildNode(leaf, "leaf"))
		{
			CXMLAutoPtr leafName((const char *)xmlGetProp(leaf, (const xmlChar *)"name"));
			if (leafName)
				leaves.insert(leafName.str());
		}

		// a leaf that is no property is never set
		for (std::set<std::string>::const_iterator it = leaves.begin(); it != leaves.end(); ++it)
		{
			if (*it == InfoVersionStr)
				continue;
			bool isProp = false;
			for (uint prop = 0; prop != NbItemPropId && !isProp; ++prop)
				isProp = (*it == CItemSlot::ItemPropStr[prop]);
			if (!isProp)
				problems.push_back(NLMISC::toString("the leaf '%s' of a slot of '%s' is no property of an inventory slot, so nothing would set it", it->c_str(), inventories[i].c_str()));
		}

		if (leaves.find(InfoVersionStr) == leaves.end())
			problems.push_back(NLMISC::toString("a slot of '%s' has no leaf '%s'", inventories[i].c_str(), InfoVersionStr));

		// the bag has every property
		if (inventories[i] == bag)
		{
			for (uint prop = 0; prop != NbItemPropId; ++prop)
			{
				if (leaves.find(CItemSlot::ItemPropStr[prop]) == leaves.end())
					problems.push_back(NLMISC::toString("a slot of '%s' has no leaf '%s', a property of an inventory slot", inventories[i].c_str(), CItemSlot::ItemPropStr[prop]));
			}
		}
	}
}

} // namespace INVENTORIES

/* End of item_slot_leaves.cpp */
