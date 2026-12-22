/**
 * \file scene.h
 * \brief CScene
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CScene
 */

/*
 * Copyright (C) 2012  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_SCENE_H
#define PIPELINE_SCENE_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes
#include <nel/misc/class_id.h>

// Project includes
#include "storage_object.h"
#include "storage_value.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CSceneImpl;

}

class CSceneClass;

// Registry containing available scene classes
class CSceneClassRegistry;

// Storage
class CDllDirectory;
class CClassDirectory3;
class CSceneClassContainer;
class CConfig;

/**
 * \brief CScene
 * \date 2012-08-19 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CScene
 */
class CScene : public CStorageContainer
{
public:
	CScene(const CSceneClassRegistry *sceneClassRegistry, CDllDirectory *dllDirectory, CClassDirectory3 *classDirectory3);
	virtual ~CScene() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	// public
	uint16 version();
	CSceneClassContainer *container();

	//! \name The time of the file
	//! The time the time slider was at when the file was saved (CConfig::storedTime), in ticks (4800 a second), and the
	//! frame rate of the file. The tools read the scene at that time: what the artist had on screen when saving it. The
	//! export plugin evaluates a scene at the time slider of its session, which is that time where the artist exports
	//! the scene as saved; but a file opened from a script comes up at frame 0 whatever time it stores, so that the
	//! scripted build of the export plugin exports every file at frame 0. The two differ for a file not saved at tick 0.
	//! The load of a file reads them from its Config stream (readFileTime). The readers of the scene take the time it is
	//! read at (readTime), which is this time unless a frame was given (setGivenFrame).
	//! A scene that was not read from a file is at tick 0 at 30 frames a second, the time and rate of a new scene of the
	//! modelling program.
	//@{
	/// The time of the file; false with why when the file does not store it (a reader cannot then tell which value of
	/// an animated controller the scene has)
	bool fileTime(sint32 &ticks, std::string &why) const;
	/// The frame rate of the file, in frames a second (30 when the file stores none)
	sint32 frameRate() const;
	/// A time as a message says it, in the frames of the file: "frame 50", or "tick 8010 (frame 50.06)" between two
	/// frames
	std::string timeText(sint32 ticks) const;
	/// Reads the time and the frame rate from the bytes of the Config stream of the file; NULL for a file without
	/// one. A stream that cannot be read, or that holds no time, leaves the time unknown, with why.
	void readFileTime(const std::vector<uint8> *configStream);
	/// The same from a Config stream that is parsed already
	void readFileTime(const CConfig &config);
	//@}

	//! \name The time the scene is read at
	//! The readers take every animated value at the time the scene is read at (readTime): the time of the file, or a
	//! frame a reader was given instead (a tool's --frame, the editor's frame 0). Read at tick 0, the scene is read as
	//! the tools read every file before they took the time of the file: the value of the keys at tick 0, the value a key
	//! controller stores of its own for the skeleton, whatever time the file stores and whatever the interval of its
	//! stored values. At any other time the value the file stores where it holds there, else that of the keys. What is
	//! not evaluated has no value (PIPELINE::MAX::BUILTIN::EValueAtTime).
	//@{
	/// Reads the scene at this frame, in the frames of the file, instead of the time the file stores. False with why,
	/// the scene left as it was, when the frame is no whole number of ticks at the frame rate of the file, or when the
	/// file stores no frame rate (frame 0 is tick 0 at every rate, and is always taken)
	bool setGivenFrame(uint32 frame, std::string &why);
	/// Reads the scene at the time the file stores again
	void clearGivenFrame();
	/// Whether a frame was given, and which
	bool givenFrame(uint32 &frame) const;
	/// The time the scene is read at, in ticks: the given frame, else the time of the file (fileTime); false with why
	/// when no frame was given and the file does not store its time
	bool readTime(sint32 &ticks, std::string &why) const;
	/// The time the scene is read at as a message names it: "the given frame" when a frame was given, else "the time
	/// of the file"
	std::string readTimeWords() const;
	//@}

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	const CSceneClassRegistry *m_SceneClassRegistry;
	CDllDirectory *m_DllDirectory;
	CClassDirectory3 *m_ClassDirectory3;

	bool m_FileTimeKnown;
	sint32 m_FileTime;
	sint32 m_FrameRate;
	bool m_FrameRateKnown;
	std::string m_FileTimeUnknown;
	bool m_FrameGiven;
	uint32 m_GivenFrame;
	sint32 m_GivenTicks;

}; /* class CScene */

/**
 * \brief CSceneClassContainer
 * \date 2012-08-19 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CSceneClassContainer
 */
class CSceneClassContainer : public CStorageContainer
{
public:
	CSceneClassContainer(CScene *scene, const CSceneClassRegistry *sceneClassRegistry, CDllDirectory *dllDirectory, CClassDirectory3 *classDirectory3);
	virtual ~CSceneClassContainer() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	/// Use while parsing to get an object by it's index
	CSceneClass *getByStorageIndex(uint32 index) const;
	/// Use while building to get an index for an object. Throws EStorage (after a warning that
	/// names the object) for an object that is not in the container.
	uint32 getOrCreateStorageIndex(CSceneClass *storageObject);
	/// The storage index of an object while the scene is parsed (from the index parse makes of the
	/// objects in storage order), for edits that write a raw storage index (TEXMAP_TAB elements) and
	/// the checks of a material assignment. False when the object is not in the container.
	bool findStorageIndex(const CSceneClass *storageObject, uint32 &index) const;
	/// Number of objects in storage order
	inline uint32 storageObjectCount() const { return (uint32)m_StorageObjectByIndex.size(); }

	/// Adds an object to a parsed scene, stored just before the scene object: the last object of a file,
	/// which no object of any file of the graphics repository refers to, so that no stored reference of
	/// the file changes. The content is the chunks of the object as a file stores them, its references
	/// written as the storage indices the objects have after the call: the new object takes the index
	/// the scene object had (storageObjectCount() - 1 before the call), the scene object moves up by
	/// one; an object may refer to objects added before it and to those of the file. The class is
	/// classIndex of the file's class directory (or the fixed ids of the modifier stack objects). The
	/// object is read from the content and parsed, and is then an object of the scene like the others.
	/// The modelling program stores a new object before the objects that use it and numbers the file
	/// again; this place is another order of the same objects (references to an object stored later are
	/// common in the files it writes itself). Returns NULL with why, and nothing changed, when the scene
	/// is of a version whose layouts are not known (CSceneClass::layoutVersionKnown), the class index is
	/// not of the directory, the content does not read as chunks, or a reference of the content (its
	/// reference chunks; the parent of a node) names no object the scene holds after the call, or one
	/// that cannot be referenced (a negative reference slot, references stored both ways, and a node
	/// that is its own parent or has no parent, version or name among them: what the parse of the new
	/// object would stop the process on).
	/// The classes that make new objects are proven on files of version 0x200e, and what they write was
	/// opened in that version of the modelling program. A file of the later known version, 0x2012, takes
	/// new objects too; that such a file opens in its version of the program has not been verified, which
	/// is logged once per scene and given in \a unverified when the caller asks for it (empty for a file
	/// of version 0x200e).
	CSceneClass *appendObject(uint16 classIndex, const std::vector<uint8> &content, std::string &why, std::string *unverified = NULL);
	/// Takes the last \a count objects before the scene object out of a parsed scene again: the inverse of
	/// as many calls of appendObject, for an edit that is taken back before a save. The scene object gets the
	/// storage index it had before them, and the objects are deleted. Returns false with why, and nothing
	/// changed, when the scene is not parsed, holds fewer objects, or an object that stays refers to one of
	/// them (a reference, an element of a reference tab or the inline index of a parameter: CReferrerIndex;
	/// the owner a parameter block names in its header is not one: it is the object that holds the block).
	bool removeLast(uint count, std::string &why);
	/// Whether removeLast takes the objects out, without changing anything; the references to \a givenBack
	/// (one of the objects) are not counted, for a caller that gives every holder of it another object first.
	bool canRemoveLast(uint count, std::string &why, const CSceneClass *givenBack = NULL) const;

	/// TODO: Evaluate the references tree to build new indexes.

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

public:
	/// Return the single instance of the builtin scene class
	inline BUILTIN::CSceneImpl *scene() const { return m_BuiltinScene; }

private:
	CScene *m_Scene;

	const CSceneClassRegistry *m_SceneClassRegistry;
	CDllDirectory *m_DllDirectory;
	CClassDirectory3 *m_ClassDirectory3;

	std::vector<CSceneClass *> m_StorageObjectByIndex;
	std::map<CSceneClass *, uint32> m_StorageObjectToIndex;

	BUILTIN::CSceneImpl *m_BuiltinScene;

	/// The version parse was called with: an object added later is parsed with the same
	uint16 m_ParseVersion;
	/// appendObject said what is not verified of this scene
	bool m_AppendWarned;

}; /* class CSceneClassContainer */

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_SCENE_H */

/* end of file */
