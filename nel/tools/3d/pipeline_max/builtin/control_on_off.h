/**
 * \file control_on_off.h
 * \brief COnOffController
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The On/Off controller, which animates boolean parameters (the flags of NeL materials that
 * follow the shader type, bExportTextureMatrix).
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

#ifndef PIPELINE_CONTROL_ON_OFF_H
#define PIPELINE_CONTROL_ON_OFF_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief COnOffController
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The On/Off controller (class (0x984b8d27, 0x938f3e43), float controller superclass 0x9003).
 * Its own chunks, after those of the reference maker: 0x0130 = the key count (u32), then per key
 * 0x0100 = the toggle time in ticks (u32) and 0x0110 = the key flags (u32), then 0x0140 = the
 * state before the first key (u32, 0 or 1). Chunks before 0x0130 and after 0x0140 are kept as
 * they are and not read. The value toggles at each key; most controllers have no key, the
 * parameter is then the constant initial state. Corpus census: every controller of the graphics
 * repository has this layout (keys 0, 1 or 2; key flags 0 or 1).
 *
 * The raw chunks stay authoritative (the overlay discipline of CParamBlock2): parse locates them
 * without claiming them, build re-emits them verbatim. The edits rewrite the 4-byte values in
 * place; a change of the key count replaces the key chunks through CSceneClass::spliceOrphans.
 * This is the one decode of the class: the exporters read the state at the time of the file through it
 * (stateAtFileTime), and an
 * object whose chunks do not have the layout is reported as such (valid() is false, layoutError
 * says where), never read with a guess.
 */
class COnOffController : public CReferenceTarget
{
public:
	COnOffController(CScene *scene);
	virtual ~COnOffController() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	virtual void toStringLocal(std::ostream &ostream, const std::string &pad = "", uint filter = 0) const NL_OVERRIDE;

	//! \name Read (valid between parse and clean/disown)
	//@{
	/// True when the chunks have the layout above
	inline bool valid() const { return m_Valid; }
	/// Why the chunks are not read (empty when valid)
	inline const std::string &layoutError() const { return m_LayoutError; }
	bool initialState() const;
	uint keyCount() const { return (uint)m_Times.size(); }
	std::vector<sint32> toggleTimes() const;
	std::vector<uint32> keyFlags() const;
	/// The state at a time: the initial state toggled by every key at or before it. False with
	/// layoutError when the chunks are not read.
	bool stateAt(sint32 tick, bool &state) const;
	/// The same, false when the chunks are not read
	bool stateAt(sint32 tick) const;
	/// The state at the time of the file, as the exporters read it: the initial state when the controller has no key,
	/// the state at tick 0 (stateAt) in a file saved at tick 0. A controller with keys in a file saved at another time
	/// throws EValueAtTime: the program's state at a time other than frame 0 is not proven against it (the toggles of a
	/// key at that very time least of all). False with layoutError when the chunks are not read.
	bool stateAtFileTime(bool &state) const;
	//@}

	//! \name Edit (valid between parse and clean)
	//@{
	bool setInitialState(bool state, std::string &err);
	/// Make the state at tick 0 the given one: the state before the first toggle flips when it
	/// differs; the toggle times stay (the states between later toggles flip with it).
	bool setStateAt0(bool state, std::string &err);
	/// Replace the toggle times (strictly increasing). Key i keeps the flags of the stored key i;
	/// keys past the stored count get flags 0, the value of unselected keys.
	bool setToggleTimes(const std::vector<sint32> &times, std::string &err);
	/// Replace the keys with these times and flags (as toggleTimes and keyFlags returned them), to
	/// put back keys read from the same file.
	bool setToggleKeys(const std::vector<sint32> &times, const std::vector<uint32> &flags, std::string &err);
	/// Whether the edits above may be made: a controller with keys (now, or after the edit when keysAfter) is edited in a
	/// file saved at tick 0 only, as its state is read with keys at frame 0 only (stateAtFileTime). why says so otherwise
	bool keysWritableAtFileTime(bool keysAfter, std::string &why) const;
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	void decodeLayout();

	bool m_Valid;
	std::string m_LayoutError;
	/// Orphan position of the count chunk
	uint m_CountPos;
	// Views into the orphan list (not owned)
	CStorageRaw *m_Count;
	CStorageRaw *m_State;
	std::vector<CStorageRaw *> m_Times;
	std::vector<CStorageRaw *> m_Flags;

}; /* class COnOffController */

typedef CSceneClassDesc<COnOffController> COnOffControllerClassDesc;
extern const COnOffControllerClassDesc OnOffControllerClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_CONTROL_ON_OFF_H */

/* end of file */
