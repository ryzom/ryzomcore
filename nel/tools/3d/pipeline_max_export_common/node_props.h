/**
 * \file node_props.h
 * \brief The NeL properties of a node of a .max scene: the catalogue (nel_scene_props) read from
 * and written to the application data entries of the NeL scripts.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * The exporters ask a node for a property by its catalogue id and get the value the reference
 * exporter plugin reads: the entry when the node stores one that is a value of the property's
 * type, else the default of the catalogue. An editor writes through the same class, so that what
 * it shows and stores is what the export reads.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_NODE_PROPS_H
#define PIPELINE_MAX_EXPORT_COMMON_NODE_PROPS_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include <nel/misc/rgba.h>

#include "../nel_scene_props/scene_props.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/builtin/node_impl.h"

namespace NODEPROPS {

/// The properties of one node (or of another object that carries entries of the NeL scripts) of
/// a .max scene.
class CMaxNodeProps : public NLSCENEPROPS::INodePropSource
{
public:
	/// \a node may be NULL or an object without application data: nothing is stored then.
	explicit CMaxNodeProps(PIPELINE::MAX::CSceneClass *node);

	/// The stored value. False when the node has no entry for the property, when the entry is no
	/// value of the property's type (a text where a number is read: the export uses the default,
	/// as the reference exporter plugin does), and for a property a .max file does not store.
	virtual bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const;
	/// Whether the node has the entry of the property, whatever it holds.
	bool hasEntry(NLSCENEPROPS::TNodeProp prop) const;
	/// What tells the node from another of its name: where it is in the scene ("at the top of the scene", "under
	/// 'tree'").
	std::string whereInScene() const;
	/// An entry of the NeL scripts on the node that stored() gives nothing of.
	struct SUnreadEntry
	{
		uint32 SubId;
		/// The row the entry is of, when it has one: its text is then no value of the row's type, or has no
		/// terminator (which every reader takes as no text). NodePropCount: no row of the table has the entry.
		NLSCENEPROPS::TNodeProp Row;
		/// The entry as the file stores it.
		std::vector<uint8> Bytes;
	};
	/// Every such entry, in the order of their numbers: what a reader that carries the node elsewhere has to carry
	/// as it is, or say that it leaves out.
	void unreadEntries(std::vector<SUnreadEntry> &entries) const;
	/// The number of bytes of the stored text of a property (a text, or the names of a list) that are no
	/// characters of the code page the file stores text in: stored() gives the replacement character '_'
	/// for each. A reader that carries the text elsewhere says so when this is not 0.
	uint undefinedTextBytes(NLSCENEPROPS::TNodeProp prop) const;

	/// Whether a value can be stored: the catalogue takes it (NLSCENEPROPS::nodePropAccepts), a
	/// .max file stores the property, and the entry can be written (CAppData::scriptStringWritable:
	/// the version of the file). False with the reason.
	bool canSet(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, std::string &why) const;
	/// Stores a value as the scripts store it (a switch as "1" or "0", a number in the form of the
	/// script language, a text in the code page of the file, a color as "r g b a"). A property that
	/// is a part of an entry changes its bits and keeps the others; when the node has no such
	/// entry, the others are written as the export reads them for a node without one. \a replaced,
	/// when given, receives the number of characters of a text the file's code page cannot hold,
	/// which were stored as the replacement character (stored() gives the text as it is stored).
	bool set(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, std::string &why, uint *replaced = NULL);
	/// Takes the entry of the property out, so that the node is read with the default again. A
	/// property that is a part of an entry has no entry of its own: it is set to its default
	/// instead. True when there is nothing to take out.
	bool erase(NLSCENEPROPS::TNodeProp prop, std::string &why);

	/// One entry a property is stored in, as the file has it: stored or not, its bytes whatever their
	/// form (the reference dialog wrote some entries from a buffer, with bytes behind the text) and its
	/// place among the entries of the node.
	struct SStoredEntry
	{
		uint32 SubId;
		bool Stored;
		std::vector<uint8> Bytes;
		uint32 Position;

		SStoredEntry()
		    : SubId(0)
		    , Stored(false)
		    , Position(0)
		{
		}
	};
	/// The entries a set or an erase of the property writes (the list of names: its count and its ten
	/// names), as they are now: what restoreEntries takes the edit back with.
	void storedEntries(NLSCENEPROPS::TNodeProp prop, std::vector<SStoredEntry> &entries) const;
	/// Puts entries back as storedEntries gave them: those that were stored with their bytes at their
	/// place, the others taken out, so that the node is written as it was (a node that had no application
	/// data loses the one the edit made). False with why, when the file cannot be written.
	bool restoreEntries(const std::vector<SStoredEntry> &entries, std::string &why);

private:
	bool entryText(uint32 subId, std::string &text) const;
	bool entryInt(uint32 subId, sint32 &value) const;

	PIPELINE::MAX::CSceneClass *m_Node;
};

/// The references by name of the nodes of a scene whose name several nodes have (NLSCENEPROPS::nodeNameReferences),
/// each as its message (NLSCENEPROPS::ambiguousNodeReferenceText), a message once. \a refs, when given, receives
/// them, with the indices of \a nodes. The pivot of a radial normal group is none (the mesh build takes the nearest of
/// the nodes of the name, and says so).
void ambiguousNodeReferences(const std::vector<PIPELINE::MAX::BUILTIN::CNodeImpl *> &nodes, std::vector<std::string> &messages,
    std::vector<NLSCENEPROPS::SNodeNameReference> *refs = NULL);

/// The value of a property of a node as the export reads it (the stored one, else the default).
bool nodePropBool(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop);
sint32 nodePropInt(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop);
float nodePropFloat(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop);
std::string nodePropString(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop);
NLMISC::CRGBA nodePropColor(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop);
void nodePropStringList(PIPELINE::MAX::CSceneClass *node, NLSCENEPROPS::TNodeProp prop, std::vector<std::string> &list);

} /* namespace NODEPROPS */

#endif /* PIPELINE_MAX_EXPORT_COMMON_NODE_PROPS_H */

/* end of file */
