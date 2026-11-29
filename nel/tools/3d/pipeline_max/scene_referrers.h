/**
 * \file scene_referrers.h
 * \brief CReferrerIndex
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Who uses an object of a parsed scene: every reference of every reference maker, every element
 * of a reference-kind ParamBlock2 tab, every inline reference constant.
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

#ifndef PIPELINE_SCENE_REFERRERS_H
#define PIPELINE_SCENE_REFERRERS_H
#include <nel/misc/types_nl.h>

// STL includes
#include <map>
#include <string>
#include <utility>
#include <vector>

// NeL includes

// Project includes

namespace PIPELINE {
namespace MAX {

class CSceneClass;
class CSceneClassContainer;

/// One use of an object
struct SReferrer
{
	CSceneClass *Owner;
	/// The reference slot of the owner; tabElementSlot(e) for element e of a reference tab;
	/// inlineSlot(id) for a reference stored as the inline storage index of parameter id.
	sint32 Slot;
};

/**
 * \brief CReferrerIndex
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The uses of every object of a parsed scene, built once (valid until the next clean of the
 * scene; a CMaxDocument save parses the scene again: build a new index then). The uses are:
 * - every reference of every reference maker (CReferenceMaker::getReference);
 * - every element of a reference-kind ParamBlock2 tab (TEXMAP, MTL, NODE, REFTARG tabs store
 *   scene storage indices, -1 for none; corpus: the std_maps block of every Standard material);
 * - every inline constant of a reference-kind ParamBlock2 record that owns no reference slot (the
 *   older form of a reference: a storage index).
 * The material editor's sample slots (class (0xc80, 0)) and the scene's material library ((0x3333,
 * 0)) show materials and texmaps without using them; isMaterialView tells them apart.
 * An object of a class that is not a reference maker keeps its reference chunk (0x2034, 0x2035)
 * unread: unreadUsers lists such objects, whose uses the index cannot see (none in the corpus of
 * the graphics repository: every superclass there is registered as a reference maker, and an
 * object of an unregistered superclass stops the load).
 */
class CReferrerIndex
{
public:
	/// An owner and the slot it may use an object through
	typedef std::pair<const CSceneClass *, sint32> TAllowedUse;
	/// In an allowed use: any slot of the owner
	static const sint32 AnySlot;

	static sint32 tabElementSlot(uint element) { return -1 - (sint32)element; }
	static sint32 inlineSlot(uint16 paramId) { return -0x40000000 - (sint32)paramId; }
	/// The material editor's sample slots and the scene material library
	static bool isMaterialView(const CSceneClass *sc);
	/// The material editor's sample slots (corpus census: 25 default Standard materials in every file,
	/// never a NeL material)
	static bool isMaterialEditorSlots(const CSceneClass *sc);
	/// The scene material library (corpus census: the materials on nodes, each once, with its count chunk
	/// equal to its references)
	static bool isMaterialLibrary(const CSceneClass *sc);

	explicit CReferrerIndex(CSceneClassContainer *container);

	/// Every use of an object (empty for one nothing uses)
	const std::vector<SReferrer> &referrers(const CSceneClass *target) const;
	/// The storage index of an object, 0xffffffff for one the container does not hold
	uint32 storageIndex(const CSceneClass *sc) const;
	/// The first use of target that is neither a view nor in allowed; NULL when there is none
	const SReferrer *otherUse(const CSceneClass *target, const std::vector<TAllowedUse> &allowed) const;
	/// The first use of target by another owner than owner (any slot), views aside; NULL when none
	const SReferrer *otherOwner(const CSceneClass *target, const CSceneClass *owner) const;
	/// Whether target is used by an object of the class (a NeL Multi Bitmap holding it as its bitmap)
	bool usedByClass(const CSceneClass *target, uint32 classIdA, uint32 classIdB) const;
	/// A use for messages: the owner's class and name; a ParamBlock2 speaks for the first object
	/// that holds it
	std::string describe(const SReferrer &r) const;
	/// The first object each pair's object is used by that is not its owner (views aside), as
	/// describe says it, empty when every object has only its owner
	std::string otherOwnerOf(const std::vector<std::pair<CSceneClass *, CSceneClass *> > &objectAndOwner) const;
	/// The objects that hold a reference chunk the library does not read (see the class comment)
	inline const std::vector<CSceneClass *> &unreadUsers() const { return m_UnreadUsers; }
	/// unreadUsers for messages: the class of the first one and how many there are
	std::string describeUnreadUsers() const;

private:
	std::vector<CSceneClass *> m_UnreadUsers;
	std::map<const CSceneClass *, uint32> m_IndexOf;
	std::map<const CSceneClass *, std::vector<SReferrer> > m_Referrers;
	std::vector<SReferrer> m_None;
};

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* PIPELINE_SCENE_REFERRERS_H */

/* end of file */
