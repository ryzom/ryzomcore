/**
 * \file mtl_tests.h
 * \brief The material census and the material write tests of pipeline_max_corpus_test.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * --mtl-census prints one line per observed fact of the material graph of a .max file (scene
 * version, NeL material script versions, stored script schemas, texmaps in NeL material slots,
 * animated parameters on NeL materials and texture placements, string, name, bitmap path and
 * controller layouts); mtl_census.py adds them up over a corpus. --mtl-null-save and
 * --mtl-edit-test drive the document save helper of pipeline_max_export_common
 * (PIPELINE::MAX::CMaxDocument) and the typed classes of the library on a scratch copy of the file.
 */

/*
 * Copyright (C) 2026  by authors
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

#ifndef PIPELINE_MAX_CORPUS_TEST_MTL_TESTS_H
#define PIPELINE_MAX_CORPUS_TEST_MTL_TESTS_H

#include <nel/misc/types_nl.h>

#include <string>

namespace PIPELINE {
namespace MAX {
class CStorageOleIn;
class CSceneClassRegistry;
}
}

/// --mtl-census: print the census lines of one file. Returns 0, or 1 when the file could not be read.
int mtlCensus(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --nel-census: print the census lines of the NeL-specific data of one file besides its materials
/// (application data entries, the objects of the NeL scripted plugins, how nodes store their chunks).
/// Returns 0, or 1 when the file could not be read.
int nelCensus(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --layout-census: print the census lines of how the objects a NeL scene setup adds are stored (the
/// chunks of the nodes of the NeL scripted plugins and of their parts, of the material and texture
/// classes, the order of the objects, forward references, the directory entries). Returns 0, or 1 when
/// the file could not be read.
int layoutCensus(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --mtl-convert-census: print the census lines of what a NeL Material made over a Standard material is
/// stored as (lines "V "): the chunks, references and parameter blocks of every NeL Material with the header
/// of each record, where its parts are stored, the definition of the script and its class entry, and what
/// uses a Standard material that is under no NeL Material. Returns 0, or 1 when the file could not be read.
/// convert_census.cpp
int convertCensus(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --mtl-convert-test: the builders of a NeL Material and of its blocks against the materials the file
/// stores, and Standard materials of the file put under new NeL Materials, read back from the streams a save
/// writes and taken off again to the streams of the file (lines "C "; "C result=ok ..." or "C result=fail
/// what=..."). Returns 0 on success. convert_test.cpp
int convertTest(const std::string &maxFile, bool verbose);

/// --directories-writeback-test: whether the class directory and the Config of the file, parsed and written as a
/// save that adds a class entry or a definition writes them, give the stored streams back (CMaxDocument::
/// directoriesWriteBack; lines "W writeback same|classdirectory|config", with "W why ..." for a difference).
/// Returns 0, or 1 when the file could not be loaded. convert_test.cpp
int directoriesTest(const std::string &maxFile, bool verbose);

/// --object-dump: print the streams, the directories, the stored script definitions and every object
/// of a file with its chunks, application data entries and references, as text for comparing two saves
/// (--verbose: every byte of a chunk instead of its first 40). Returns 0, or 1 when the file could not
/// be read.
int objectDump(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --node-census: print one line per node of the file (tab separated, "N" first) with what the exports read of a node to choose it:
/// the frozen bit of its flags, the frozen chunk, the hidden bit, the category, the base object, the modifiers, whether
/// it shows an XRef object, its skeleton weight entry. Returns 0, or 1 when the file does not load. node_census.cpp
int nodeCensus(const std::string &maxFile);

/// --text-census: print one line per string of the file that is not pure ASCII (lines "X "): the
/// strings stored as UTF-16, the strings stored as 8-bit characters with the text the library reads
/// them as, and the chunks the library does not read as text that look like text. text_census.cpp
int textCensus(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);
// time_census.cpp: the time a file was saved at, and every controller with keys its nodes reach, by what of the node it drives
int timeCensus(const std::string &maxFile);

/// --appdata-structural-test: script application data written to nodes that had none, added to and
/// changed on nodes that had some, read back from the written Scene stream with every other object
/// unchanged, and taken off again. Prints "A result=ok ..." or "A result=fail ... what=..."; a file of
/// a Scene version the edits are not made for prints "A result=refused-version". Returns 0 on success.
int appDataStructuralTest(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --nel-object-test: the PACS primitives and particle systems of a file changed through the classes of
/// the NeL scripted objects (parameters, sizes, the file name with its application data entry), read back
/// and put back. Prints "O result=ok pacs=<n> ps=<n> refused=<n>" or "O result=fail ... what=...". Returns
/// 0 on success.
int nelObjectTest(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --nel-write-samples: saves copies of the file into outDir (with a trailing separator), each with one
/// kind of edit of the application data and of the NeL scripted objects (<name>_appdata_new.max,
/// _appdata_more, _appdata_erased, _pacs_values, _ps_file), for a check in the modelling program. Returns 0
/// when at least one was written.
int nelWriteSamples(const std::string &maxFile, const std::string &outDir);

/// --nel-clone-test: copies the first node of each kind of NeL scripted object into the scene (new objects
/// stored before the scene object) and checks the copy and that every object of the file is written as it
/// was. Prints "K result=ok nodes=<n> objects=<n>" or "K result=fail ... what=...". Returns 0 on success.
int nelCloneTest(const std::string &maxFile, PIPELINE::MAX::CStorageOleIn &in, PIPELINE::MAX::CSceneClassRegistry *reg, bool verbose);

/// --mtl-null-save: load through the document helper, save without an edit to a scratch copy in
/// scratchDir, require the copy identical to the input with the saver records a tool writes (the
/// input with PIPELINE::MAX::stampToolSave applied in memory: every stream byte for byte, in order, and
/// the class id; tool_save_compare.h) and the backup identical to the input. Returns 0 on success, 1
/// on failure.
int mtlNullSave(const std::string &maxFile, const std::string &scratchDir, bool verbose);

/// --mtl-edit-test: one surgical edit of every kind the file offers (name, string, bitmap path,
/// texture reference, placement values, keys), each saved to a scratch copy, reloaded, read back,
/// checked for locality, edited back and checked for identity with the original as a tool's save
/// writes it (with the saver records a tool writes, as --mtl-null-save compares). The edit of keys
/// a file saved away from frame 0 locks must be refused for that reason: REFUSED, nothing saved.
/// Returns 0 on success (refusals included), 1 on failure.
int mtlEditTest(const std::string &maxFile, const std::string &scratchDir, bool verbose);

#endif /* PIPELINE_MAX_CORPUS_TEST_MTL_TESTS_H */

/* end of file */
