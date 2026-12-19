/**
 * \file xref_resolve.h
 * \brief The object of a node that shows an XRef object, as the modelling program evaluates it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7 (1M context)
 * \author Claude Opus 5.5
 *
 * An XRef object (PIPELINE::MAX::BUILTIN::CXRefObject) shows the object of a node of another
 * file; the file of the XRef holds no copy of that object (its one reference slot is empty on
 * every XRef object of the graphics folder): the modelling program reads it from the other file
 * each time it loads the scene, and evaluates it there with the modifiers of that node, then the
 * modifiers the node of the XRef adds on top of it.
 *
 * The rule that finds the source, the one every tool here follows: the path the record stores
 * (written where the graphics folder was R:\graphics, "R:\graphics\..." on every record) is mapped
 * into the graphics folder the tool is given (DBPATH::resolve: the drive and the first folder
 * "graphics" or "database" dropped, the rest looked up without case; an alias of --path-alias
 * first), the file is loaded once per run (PMAXLOAD::loadMaxFileCached, the cache every reader
 * of other files shares), and the node is the one of that name (compared without case). A record
 * with a handle resolves only to the node that has both its name and its handle: where no node of
 * the name has the handle, the modelling program shows no object for it (the probe P_xref: a
 * source node renamed, and then another node given its name, leave the XRef unresolved), and the
 * tools refuse it as an error. A record without a handle takes the first node of the name in the
 * file's storage order (P_xref; with a warning where several nodes have the name: the reference
 * export shows that rule on the only such records of the graphics folder, the eight XRef objects
 * of four jungle villages that name `ZO_bar_omni07` of zo_bt_bar.max, whose two lights of that
 * name differ; the lights of the reference's instance groups are the first one's at all eight
 * places). A source found nowhere is an error of the node, said with the stored path
 * and the rule by the tool that evaluates it (unresolvedXRefOf): the file holds nothing to fall
 * back on.
 *
 * The material of such a node is its own (reference 3 of the node, the copy its file holds), not
 * the source node's: the reference export has it where the two differ (FY_Acc_Table_taverne_01
 * to 04 of fy_cn_taverne_clusterized.max, Ma_barriere_villageD_A_51 of
 * zonematerial-foret-21_village_d.max). What the switches of the XRef object (its chunks 0x0150
 * and 0x0160, the same on every XRef object of the graphics folder) change of that is not known.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_XREF_RESOLVE_H
#define PIPELINE_MAX_EXPORT_COMMON_XREF_RESOLVE_H

#include <nel/misc/types_nl.h>
#include <nel/misc/class_id.h>

#include <string>
#include <vector>

#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/xref_object.h"

namespace XREFRESOLVE {

/// The class id's part A of the XRef object (PIPELINE::MAX::BUILTIN::CXRefObject::ClassId).
const uint32 CLASSID_XREF_OBJECT_A = 0x92aab38c;

/// True iff \a obj is an XRef object.
inline bool isXRefObject(PIPELINE::MAX::CSceneClass *obj)
{
	return PIPELINE::MAX::BUILTIN::CXRefObject::isXRefObject(obj);
}

/// The source of an XRef object: the node of the other file whose object it shows.
struct SSource
{
	/// The record of the XRef object: the file as written, the name of the node, its handle (0: none)
	std::string StoredFile;
	std::string ObjectName;
	uint32 Handle;
	/// The file in the graphics folder
	std::string Path;
	/// The node of that file, and its object (reference 1) as that file stores it: its derived
	/// objects not unwrapped, an XRef object of it not followed
	PIPELINE::MAX::BUILTIN::CNodeImpl *Node;
	PIPELINE::MAX::CSceneClass *Object;
	/// What the tools say of a source found by a rule the reference shows and no file of the
	/// graphics folder decides otherwise: several nodes of the name and no handle (the first of
	/// them in the file's order is taken). Empty for a source found by its unique name.
	std::string Warning;
	SSource()
	    : Handle(0)
	    , Node(NULL)
	    , Object(NULL)
	{
	}
};

/// Find the source of \a xrefObj by the rule above. False with \a error (what the record names,
/// what was not found, the rule, the remedy) when it is not found.
bool findSource(PIPELINE::MAX::CSceneClass *xrefObj, SSource &out, std::string &error);

/// The source node's object (SSource::Object) of \a xrefObj, NULL when its source is not found
/// (findSource says why; unresolvedXRefOf says it for a node). The walks of an object chain go on
/// from it: the derived objects of the source node and their modifiers, then its base object or
/// the next XRef object. (The object the script of the ligo export asks of an XRef object with
/// GetSourceObject, nested XRefs not followed.)
PIPELINE::MAX::CSceneClass *resolveXRefObject(PIPELINE::MAX::CSceneClass *xrefObj);

/// The object chain of a node is walked by two rules, which differ by design for a derived object over a helper:
/// - to the bottom (baseObjectOfObj, baseObjectOf): through every derived object and XRef object, whatever the base
///   at the bottom is: what the object of a node is (the category of a node in the instance group export).
/// - to the geometry (geometryObjectOfObj, which SCENELIB::baseObjectOf in pipeline_max_export_shape/scene_lib.h
///   calls): through the derived
///   objects whose base is a geometry object, a shape, another derived object or an XRef object, collecting their
///   modifiers; a derived object over any other base (a helper, a camera) stops it and is returned itself. The mesh
///   readers rely on that: a node whose chain ends in a helper has no mesh to evaluate.
/// A walk of an object chain elsewhere takes one of the two by name; a tool that needs both (the instance group
/// export: the category by the first, the mesh by the second) says which is which where it calls them.
///
/// Walk \a obj through the derived objects (their base, the last reference) and through the XRef
/// objects into the objects of their source nodes, to the object at the bottom of the stack.
/// Returns the XRef object itself when its source is not found, and stops at a chain that comes
/// back to an object it passed (unresolvedXRefOf says so). mods, when given, gets the modifiers of the derived objects it
/// passes, outermost first (those of the objects of source nodes included).
PIPELINE::MAX::CSceneClass *baseObjectOfObj(PIPELINE::MAX::CSceneClass *obj, std::vector<PIPELINE::MAX::CSceneClass *> *mods = NULL);

/// The node's object (reference 1) walked through baseObjectOfObj.
PIPELINE::MAX::CSceneClass *baseObjectOf(PIPELINE::MAX::BUILTIN::INode &node);

/// Walk \a obj to the geometry (the second rule above). An XRef object goes on into the object of its source node, whose
/// modifiers follow those of the derived objects above it. mods, when given, gets the modifiers (outermost derived
/// object first, reference order within each), modApps (parallel) their mod-app containers (NULL when absent),
/// modNodes (parallel) the node whose stack holds each: \a owner, or the source node of the XRef object the walk went
/// through. Returns the object it stops at; an XRef object whose source is not found is returned as it is
/// (unresolvedXRefOf says why).
PIPELINE::MAX::CSceneClass *geometryObjectOfObj(PIPELINE::MAX::CSceneClass *obj, PIPELINE::MAX::BUILTIN::INode *owner,
    std::vector<PIPELINE::MAX::CSceneClass *> *mods, std::vector<PIPELINE::MAX::CStorageContainer *> *modApps,
    std::vector<PIPELINE::MAX::BUILTIN::INode *> *modNodes);

/// The XRef objects of the node's chain, outermost first, with their sources, as far as they are
/// found. False with \a error naming the node, the stored path and the rule for the first XRef
/// object whose source is not found, or for a chain that comes back to an XRef object it passed
/// (a file that shows its own node through others). A node whose chain has no XRef object gives
/// true and no source.
bool xrefSourcesOf(PIPELINE::MAX::BUILTIN::INode &node, std::vector<SSource> &sources, std::string &error);

/// The error text of a node whose chain has an XRef object that is not resolved (xrefSourcesOf),
/// false for a node whose every XRef object resolves or that shows none.
bool unresolvedXRefOf(PIPELINE::MAX::BUILTIN::INode &node, std::string &error);

/// What a tool says of the XRef objects of a node it reads: false with the error of
/// unresolvedXRefOf; else true, with the warnings of the sources (SSource::Warning, each naming
/// the node) appended to \a warnings, none for most nodes.
bool checkXRefsOf(PIPELINE::MAX::BUILTIN::INode &node, std::string &error, std::vector<std::string> &warnings);

} /* namespace XREFRESOLVE */

#endif /* PIPELINE_MAX_EXPORT_COMMON_XREF_RESOLVE_H */

/* end of file */
