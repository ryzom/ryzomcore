/**
 * \file ut_mtled_doc_max_audit.test.cpp
 * \brief The audit of the .max files of the graphics folder: every file opened with the editor's own
 * load (a session, its document and the .max backend, as the probe child and the window open it), in a
 * child process per file with a time and memory bound, and what came of it written as tables. Disabled
 * by default.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * --gtest_also_run_disabled_tests --gtest_filter=*MaxLoadAudit, with NEL_GRAPHICS_DIR and MTLED_MAX_AUDIT
 * set to "out=<folder>[;jobs=<n>][;timeout=<s>][;memory=<MiB>][;match=<a,b>][;list=<file>][;limit=<n>]
 * [;edits=<n>][;keep=<folder>]":
 * - out: the folder the tables go to (created; files.tsv, records.tsv, edits.tsv, summary.txt);
 * - jobs: child processes at once (4); timeout: seconds per file (300, the probe's limit); memory: the
 *   bound of a child's memory in MiB (4096; on Windows, through a job object; not bounded elsewhere);
 * - match: only the files whose path relative to the graphics folder holds one of these; list: only the
 *   files of this list (relative paths, one per line); limit: the first n files after those filters;
 * - edits: after the load of every file, up to n files of each class of answer (the version, what the
 *   writer says of the file and of its NeL materials, the kinds of texture slots, whether a node takes
 *   another material) are opened again from a copy in a scratch folder of the build tree, and each kind
 *   of edit the window offers (a colour, a flag, the file of a filled texture slot, an assignment) is made
 *   on a copy of its own, saved, read back and compared with the file it came from;
 * - keep: a folder outside the graphics folder where the edits keep each saved copy (<name>_<edit>.max) and
 *   the file it came from (<name>_original.max), for a check in the modelling program.
 *
 * The child (DISABLED_MaxLoadAuditFile, MTLED_MAX_AUDIT_FILE naming the file relative to the graphics
 * folder) prints one "AUDIT" line per record: what the container holds, the outcome of the open, the
 * messages of the load, the read-only reason, what the writer says of each NeL material, the materials
 * that cannot be edited and why, the problems of the materials (the textures not found counted apart),
 * the classes of the objects the nodes show, of their modifiers, of the materials and texmaps (each with
 * whether the .max library has a class of its own for it), what the writer refuses per parameter and per
 * field of a filled texture slot, the parts of texmaps another object shares, the shapes, the shapes without
 * a vertex, the shapes the first view places beyond their LOD distance, the nodes with a surface the view
 * does not draw, the mesh evaluation's warnings, and the answers of the assignment. A crash, a hang or a child past
 * its memory bound is recorded by the driver as the outcome of the file; a file whose open stopped its
 * child is opened once more with MTLED_MAX_AUDIT_PRECHECK set, which first reads its NeL materials
 * without building them and records the values a material build stops on.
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

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QThread>
#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_geom.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/shape.h>
#include <nel/pipeline/asset_paths.h>

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "doc/backend_max.h"

#include "../../../pipeline_max/class_directory_3.h"
#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/scene_class.h"
#include "../../../pipeline_max/scene_class_unknown.h"
#include "../../../pipeline_max/storage_object.h"
#include "../../../pipeline_max/storage_stream.h"
#include "../../../pipeline_max/scene_referrers.h"
#include "../../../pipeline_max/builtin/bitmap_tex.h"
#include "../../../pipeline_max/builtin/derived_object.h"
#include "../../../pipeline_max/builtin/nel_mtl.h"
#include "../../../pipeline_max/builtin/nel_multi_bitmap.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#include "../../../pipeline_max/builtin/param_block_2.h"
#include "../../../pipeline_max/builtin/reference_maker.h"
#include "../../../nel_material/material_build.h"
#include "../../../pipeline_max_export_shape/material_build.h"
#include "../../../pipeline_max_export_shape/mesh_eval.h"
#include "../../../pipeline_max_export_shape/scene_lib.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

const char *s_ChildFilter = "CUTMtledDocMaxAudit.DISABLED_MaxLoadAuditFile";

// ---------------------------------------------------------------------------------------------
// Records

/// A field of a record: no tab and no line break in it
std::string field(const std::string &text)
{
	std::string s = text;
	for (size_t i = 0; i < s.size(); ++i)
		if (s[i] == '\t' || s[i] == '\n' || s[i] == '\r')
			s[i] = ' ';
	return s;
}

std::string field(const QString &text)
{
	return field(toUtf8(text));
}

/// Prints one record: AUDIT, the tag, the fields
void record(const std::string &tag, const std::vector<std::string> &fields = std::vector<std::string>())
{
	std::string line = "AUDIT\t" + tag;
	for (size_t i = 0; i < fields.size(); ++i)
		line += "\t" + field(fields[i]);
	std::cout << line << std::endl;
}

/// A reason without the names it quotes and with its digits as '#', for telling classes of answers apart
std::string reasonKind(const std::string &reason)
{
	std::string out;
	bool inQuote = false;
	for (size_t i = 0; i < reason.size(); ++i)
	{
		if (reason[i] == '\'')
		{
			inQuote = !inQuote;
			if (!inQuote)
				out += "'*'";
			continue;
		}
		if (inQuote)
			continue;
		out += (reason[i] >= '0' && reason[i] <= '9') ? '#' : reason[i];
	}
	return out.substr(0, 160);
}

const char *severityName(TSeverity severity)
{
	switch (severity)
	{
	case SeverityInfo: return "info";
	case SeverityWarning: return "warning";
	case SeverityError: return "error";
	}
	return "?";
}

const char *sourceName(TProblemSource source)
{
	switch (source)
	{
	case ProblemLoad: return "load";
	case ProblemTexture: return "texture";
	case ProblemBuild: return "build";
	}
	return "?";
}

std::string hex(uint32 value, int digits)
{
	return NLMISC::toString("0x%0*x", digits, value);
}

/// "<superclass> <class id> <name>" of an object, the name as the file's class directory gives it
std::string classOf(PIPELINE::MAX::CClassDirectory3 *cd, const PIPELINE::MAX::CSceneClass *sc, bool *unknown = nullptr)
{
	if (!sc)
		return "(none)";
	const PIPELINE::MAX::ISceneClassDesc *desc = sc->classDesc();
	if (unknown)
		*unknown = dynamic_cast<const PIPELINE::MAX::CSceneClassUnknownDesc *>(desc) != nullptr;
	std::string name = ucstring(desc->displayName()).toUtf8();
	uint16 index;
	if (cd && cd->findIndex(desc->superClassId(), desc->classId(), index) && cd->get(index))
		name = cd->get(index)->displayName().toUtf8();
	return hex(desc->superClassId(), 4) + "\t" + desc->classId().toString() + "\t" + name;
}

/// Counts of keys, printed as records "<tag> <key> <count>"
struct CCounts
{
	std::map<std::string, uint> Count;
	void add(const std::string &key, uint n = 1) { Count[key] += n; }
	void print(const std::string &tag) const
	{
		for (std::map<std::string, uint>::const_iterator it = Count.begin(); it != Count.end(); ++it)
		{
			std::vector<std::string> parts;
			NLMISC::explode(it->first, std::string("\t"), parts, false);
			parts.push_back(NLMISC::toString(it->second));
			record(tag, parts);
		}
	}
};

std::string projectRoot(const std::string &graphics)
{
	return NLPIPELINE::CAssetPaths::findProjectRoot(graphics);
}

bool initSession(CSession &session, const std::string &graphics)
{
	session.setProbing(false);
	QString error;
	if (!session.useProject(QString::fromStdString(projectRoot(graphics)), QString::fromStdString(graphics), &error))
	{
		record("project", std::vector<std::string>(1, toUtf8(error)));
		return false;
	}
	return true;
}

CMaxBackend *maxBackend(CDocument *doc)
{
	return doc ? dynamic_cast<CMaxBackend *>(doc->backend()) : nullptr;
}

std::vector<uint8> bytesOf(const std::string &path)
{
	std::vector<uint8> b;
	std::string err;
	PIPELINE::MAX::readFileBytes(path, b, err);
	return b;
}

// ---------------------------------------------------------------------------------------------
// The child: one file

/// What the container holds, without parsing it: its streams and the Scene version (the id of the
/// root chunk of the Scene stream)
void recordContainer(const std::string &path)
{
	std::vector<PIPELINE::MAX::CMaxDocument::TStream> streams;
	std::string err;
	if (!PIPELINE::MAX::CMaxDocument::readFileStreams(path, streams, err))
	{
		record("container", std::vector<std::string>(1, "unreadable: " + err));
		return;
	}
	std::string names;
	std::string version = "none";
	for (size_t i = 0; i < streams.size(); ++i)
	{
		names += (names.empty() ? "" : ",") + streams[i].first;
		if (streams[i].first == "Scene" && streams[i].second.size() >= 2)
			version = hex((uint32)streams[i].second[0] | ((uint32)streams[i].second[1] << 8), 4);
	}
	record("container", { "ok", version, NLMISC::toString((uint32)streams.size()), names });
}

/// Before the open, for a file whose open stopped the child (MTLED_MAX_AUDIT_PRECHECK): the NeL materials of
/// the scene, read without building them, whose values a material build stops on (what the document
/// checks before it builds, NLMTL::checkBuildValues)
void recordBuildStops(const std::string &path)
{
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(path, lm))
	{
		record("precheck", std::vector<std::string>(1, "the scene does not load"));
		return;
	}
	PIPELINE::MAX::CSceneClassContainer *container = lm.Scene->container();
	uint nel = 0, stops = 0;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		PIPELINE::MAX::CSceneClass *sc = container->getByStorageIndex(i);
		if (!sc || !MATBUILD::isNelMaterialObject(sc))
			continue;
		++nel;
		CMaterialParams params;
		std::vector<std::string> messages;
		if (!MATBUILD::extractNelMaterial(sc, params, messages))
			continue;
		CBuildOptions options;
		options.ExportLighting = false;
		std::vector<std::string> errors;
		checkBuildValues(params, options, errors);
		for (size_t e = 0; e < errors.size(); ++e)
		{
			++stops;
			record("buildstop", { MATBUILD::materialName(sc), errors[e] });
		}
	}
	record("precheck", { NLMISC::toString("%u NeL materials, %u values a build stops on", nel, stops) });
	PMAXLOAD::freeLoadedMax(lm);
}

/// The object a node shows, through the modifier wrappers (an XRef is not resolved), and the modifiers
PIPELINE::MAX::CSceneClass *shownObject(PIPELINE::MAX::BUILTIN::INode &node, std::vector<PIPELINE::MAX::CSceneClass *> &modifiers)
{
	PIPELINE::MAX::CSceneClass *object = SCENELIB::objectRefOf(node);
	std::set<PIPELINE::MAX::CSceneClass *> seen;
	while (object && seen.insert(object).second)
	{
		PIPELINE::MAX::BUILTIN::CDerivedObject *d = dynamic_cast<PIPELINE::MAX::BUILTIN::CDerivedObject *>(object);
		if (!d)
			break;
		for (uint i = 0; i < d->modifierCount(); ++i)
			if (d->modifier(i))
				modifiers.push_back(d->modifier(i));
		object = d->baseObject();
	}
	return object;
}

/// "<class>\ttyped" or "<class>\tuntyped": whether the library has a class of its own for the object (an
/// untyped one is kept as stored, read only through its superclass)
std::string classAndTyping(PIPELINE::MAX::CClassDirectory3 *cd, const PIPELINE::MAX::CSceneClass *sc)
{
	bool unknown = false;
	const std::string cls = classOf(cd, sc, &unknown);
	return cls + (sc && unknown ? "\tuntyped" : "\ttyped");
}

/// The classes of the file: the objects the nodes show and their modifiers, every material and texmap
void recordClasses(CMaxBackend *backend)
{
	using namespace PIPELINE::MAX;
	PMAXLOAD::SLoadedMax &scene = backend->scene();
	if (!scene.Scene)
		return;
	CSceneClassContainer *container = scene.Scene->container();
	CCounts classes, versions, xrefs;
	uint nodes = 0;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CSceneClass *sc = container->getByStorageIndex(i);
		if (!sc)
			continue;
		const TSClassId super = sc->classDesc()->superClassId();
		if (super == 0xc00)
			classes.add("material\t" + classAndTyping(scene.Cd, sc));
		else if (super == 0xc10)
			classes.add("texmap\t" + classAndTyping(scene.Cd, sc));
		if (BUILTIN::CNelMaterial *nelMtl = dynamic_cast<BUILTIN::CNelMaterial *>(sc))
			versions.add(nelMtl->hasScriptVersion() ? NLMISC::toString(nelMtl->scriptVersion()) : std::string("none"));
		if (BUILTIN::CNodeImpl *node = dynamic_cast<BUILTIN::CNodeImpl *>(sc))
		{
			++nodes;
			std::vector<CSceneClass *> modifiers;
			CSceneClass *object = shownObject(*node, modifiers);
			classes.add(std::string(node->showsXRefObject() ? "node-xref\t" : "node\t") + classAndTyping(scene.Cd, object));
			for (size_t m = 0; m < modifiers.size(); ++m)
				classes.add("modifier\t" + classAndTyping(scene.Cd, modifiers[m]));
			if (node->showsXRefObject())
			{
				// what the shape build shows of it: the object of the referenced file, or the XRef itself when
				// that file is not found
				CSceneClass *resolved = SCENELIB::baseObjectOf(*node, nullptr, nullptr);
				xrefs.add(!resolved || resolved->classDesc()->classId().a() == 0x92aab38c ? "not resolved" : "resolved");
			}
		}
	}
	versions.print("nelversion");
	xrefs.print("xref");
	record("objects", { NLMISC::toString(container->storageObjectCount()), NLMISC::toString(nodes), hex(scene.Scene->version(), 4) });
	classes.print("class");
}

/// What the mesh evaluation of the shape exporter says of the nodes the shape process considers: the
/// nodes that give no shape with the class of their object and their modifiers, and the warnings of the
/// evaluation (objects and modifiers it does not evaluate) of every such node, built or not
void recordMeshEvaluation(CDocument *doc)
{
	using namespace PIPELINE::MAX;
	CMaxBackend *backend = maxBackend(doc);
	PMAXLOAD::SLoadedMax &scene = backend->scene();
	if (!scene.Scene)
		return;
	CSceneClassContainer *container = scene.Scene->container();
	CCounts noShape, warningsOf, failed;
	const std::vector<TSceneNodeId> sceneIds = doc->sceneNodeIds();
	for (size_t i = 0; i < sceneIds.size(); ++i)
	{
		const SSceneNode *s = doc->sceneNode(sceneIds[i]);
		uint32 index;
		if (!s || !s->ShapeProcess || !backend->sceneNodeStorageIndex(s->Id, index) || index >= container->storageObjectCount())
			continue;
		BUILTIN::INode *node = dynamic_cast<BUILTIN::INode *>(container->getByStorageIndex(index));
		if (!node)
			continue;
		std::vector<CSceneClass *> mods;
		std::vector<CStorageContainer *> modApps;
		CSceneClass *base = SCENELIB::baseObjectOf(*node, &mods, &modApps);
		std::string modifiers;
		for (size_t m = 0; m < mods.size(); ++m)
		{
			bool unknown = false;
			const std::string cls = classOf(scene.Cd, mods[m], &unknown);
			modifiers += (modifiers.empty() ? "" : ", ") + cls.substr(cls.rfind('\t') + 1);
		}
		const std::string baseClass = classOf(scene.Cd, base);
		if (s->Export & ExportNoShape)
			noShape.add(toUtf8(s->ExportText) + "\t" + baseClass + "\t" + modifiers);
		if (!base || (base->classDesc()->superClassId() != SCENELIB::SCLASS_GEOMOBJECT && base->classDesc()->superClassId() != SCENELIB::SCLASS_SHAPE))
			continue;
		MESHEVAL::SEvalMesh mesh;
		std::vector<std::string> warnings;
		if (!MESHEVAL::evalNodeMesh(*node, mesh, &warnings))
			failed.add(baseClass + "\t" + modifiers);
		for (size_t w = 0; w < warnings.size(); ++w)
			warningsOf.add(warnings[w]);
	}
	noShape.print("noshape");
	failed.print("evalfailed");
	warningsOf.print("evalwarning");
}

/// The box of a shape as the view frames it (a multi LOD mesh by its first level)
bool shapeBox(NL3D::IShape *shape, NLMISC::CAABBox &box)
{
	if (!shape)
		return false;
	NL3D::CMeshMultiLod *multiLod = dynamic_cast<NL3D::CMeshMultiLod *>(shape);
	bool coarse = false;
	NL3D::IMeshGeom *first = multiLod && multiLod->getNumSlotMesh() > 0 ? multiLod->getSlotMesh(0, coarse) : nullptr;
	if (first)
		box = first->getBoundingBox().getAABBox();
	else
		shape->getAABBox(box);
	return true;
}

/// The vertices of a mesh shape (the first level of a multi LOD mesh), -1 for a shape of another class
sint32 shapeVertices(NL3D::IShape *shape)
{
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		return (sint32)m->getVertexBuffer().getNumVertices();
	if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return (sint32)m->getVertexBuffer().getNumVertices();
	if (NL3D::CMeshMultiLod *m = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
	{
		bool coarse = false;
		const NL3D::IMeshGeom *g = m->getNumSlotMesh() > 0 ? m->getSlotMesh(0, coarse) : nullptr;
		if (const NL3D::CMeshGeom *mg = dynamic_cast<const NL3D::CMeshGeom *>(g))
			return (sint32)mg->getVertexBuffer().getNumVertices();
		if (const NL3D::CMeshMRMGeom *mg = dynamic_cast<const NL3D::CMeshMRMGeom *>(g))
			return (sint32)mg->getVertexBuffer().getNumVertices();
	}
	return -1;
}

/// The shapes of meshes without a vertex (an open spline converts to one), by the kind of their node: the
/// view would draw them
void recordEmptyShapes(CDocument *doc)
{
	CCounts empty;
	const std::vector<SDocShape> &shapes = doc->shapes();
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		if (!shapes[s].Shape || shapeVertices(shapes[s].Shape) != 0)
			continue;
		const SSceneNode *node = doc->sceneNode(doc->nodeOfShape((int)s));
		empty.add(std::string(node ? sceneNodeKindName(node->Kind) : "?") + "\t" + (node ? toUtf8(node->ClassName) : std::string("?")));
	}
	empty.print("emptyshape");
}

/// The shapes beyond their LOD distance when the file opens: the view frames every shape from a camera
/// placed as CViewportCore::resetView places it (a view of the window's default layout, about 4 wide
/// for 5 high), and the game skips a model farther from the camera than the distance its shape gives (the
/// LOD distance of the node, 1000 m by default, the last level of a multi LOD mesh); the view draws them
/// all the same
void recordFirstView(CDocument *doc)
{
	const std::vector<SDocShape> &shapes = doc->shapes();
	NLMISC::CAABBox all;
	bool any = false;
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		NLMISC::CAABBox local;
		if (!shapeBox(shapes[s].Shape, local))
			continue;
		const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(shapes[s].WorldMatrix, local);
		all = any ? NLMISC::CAABBox::computeAABBoxUnion(all, world) : world;
		any = true;
	}
	if (!any)
		return;
	const float halfVertical = (float)(30.0 * NLMISC::Pi / 180.0);
	const float halfAngle = std::min(halfVertical, atanf(tanf(halfVertical) * 0.8f));
	const float distance = std::max(all.getRadius(), 0.001f) / sinf(halfAngle) * 1.05f;
	const NLMISC::CVector camera = all.getCenter() + NLMISC::CVector(-0.55f, -0.65f, 0.55f).normed() * distance;
	uint culled = 0, drawn = 0;
	float nearest = 0.f;
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		if (!shapes[s].Shape)
			continue;
		const float distMax = shapes[s].Shape->getDistMax();
		const float d = (camera - shapes[s].WorldMatrix.getPos()).norm();
		if (distMax >= 0.f && d > distMax)
		{
			++culled;
			nearest = culled == 1 ? distMax : std::min(nearest, distMax);
		}
		else
		{
			++drawn;
		}
	}
	record("firstview", { NLMISC::toString(drawn), NLMISC::toString(culled), NLMISC::toString("%.0f", distance), NLMISC::toString("%.0f", all.getRadius()), NLMISC::toString("%.0f", nearest) });
}

/// Every part of a Bitmap or a NeL Multi Bitmap that an edit in place writes and that another object uses too
/// (the writer refuses the edits of such a texmap): the part's class, the class of the other user and the slot
/// it uses it through
void recordSharedParts(CMaxBackend *backend)
{
	using namespace PIPELINE::MAX;
	PMAXLOAD::SLoadedMax &scene = backend->scene();
	if (!scene.Scene)
		return;
	CSceneClassContainer *container = scene.Scene->container();
	CReferrerIndex uses(container);
	// the first NeL Material above an object, each object by the first object that holds it, and the classes passed
	const auto nelAbove = [&uses, &scene](const CSceneClass *from, std::string &path) -> const CSceneClass * {
		std::set<const CSceneClass *> seen;
		const CSceneClass *at = from;
		for (int level = 0; level < 8 && seen.insert(at).second; ++level)
		{
			const std::vector<SReferrer> &up = uses.referrers(at);
			if (up.empty())
				return nullptr;
			at = up[0].Owner;
			const std::string cls = classOf(scene.Cd, at);
			const std::string name = cls.substr(cls.rfind('\t') + 1);
			path += " > " + name;
			if (name == "NeL Material")
				return at;
		}
		return nullptr;
	};
	CCounts shared;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CSceneClass *sc = container->getByStorageIndex(i);
		std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
		if (BUILTIN::CNelMultiBitmap *multi = dynamic_cast<BUILTIN::CNelMultiBitmap *>(sc))
			multi->editedObjects(parts);
		else if (BUILTIN::CBitmapTex *bitmap = dynamic_cast<BUILTIN::CBitmapTex *>(sc))
			bitmap->editedObjects(parts);
		else
			continue;
		// the objects of the texmap itself: a use by one of them is the texmap's own
		std::set<const CSceneClass *> own;
		own.insert(sc);
		for (size_t p = 0; p < parts.size(); ++p)
			own.insert(parts[p].first);
		for (size_t p = 0; p < parts.size(); ++p)
		{
			const SReferrer *other = uses.otherOwner(parts[p].first, parts[p].second);
			if (!other)
				continue;
			const std::string texmap = classOf(scene.Cd, sc), part = classOf(scene.Cd, parts[p].first), user = classOf(scene.Cd, other->Owner);
			// the user, or the objects that hold the user (a parameter block speaks for its holders)
			std::string whose = own.count(other->Owner) ? "a part of the same texmap" : "another object";
			if (!own.count(other->Owner))
			{
				const std::vector<SReferrer> &holders = uses.referrers(other->Owner);
				for (size_t h = 0; h < holders.size(); ++h)
				{
					if (own.count(holders[h].Owner))
					{
						whose = "a block held by the same texmap (reference " + NLMISC::toString(holders[h].Slot) + ")";
						break;
					}
					const std::string holder = classOf(scene.Cd, holders[h].Owner);
					whose = "another object, held by " + holder.substr(holder.rfind('\t') + 1) + " (reference " + NLMISC::toString(holders[h].Slot) + ")";
					// and what holds that holder
					const std::vector<SReferrer> &up = uses.referrers(holders[h].Owner);
					for (size_t u = 0; u < up.size() && u < 2; ++u)
					{
						const std::string above = classOf(scene.Cd, up[u].Owner);
						whose += ", itself held by " + above.substr(above.rfind('\t') + 1) + " (reference " + NLMISC::toString(up[u].Slot) + ")";
					}
				}
				// whether the other user and the slot's texmap are of the same NeL Material (its Standard delegate)
				std::string userPath, texmapPath;
				const CSceneClass *userNel = nelAbove(other->Owner, userPath);
				const CSceneClass *texmapNel = nelAbove(sc, texmapPath);
				whose += "; above the user:" + userPath + "; "
				    + (userNel && userNel == texmapNel ? "the NeL Material of the texmap" : (userNel ? "another NeL Material" : "no NeL Material"));
			}
			shared.add(texmap.substr(texmap.rfind('\t') + 1) + "\t" + part.substr(part.rfind('\t') + 1) + "\t" + user.substr(user.rfind('\t') + 1) + "\t"
			    + NLMISC::toString(other->Slot) + "\t" + whose);
		}
	}
	shared.print("sharedpart");

	// what the inline constants of the bitmap parameter blocks' reference aliases (coords 14, output 15) hold:
	// the storage index of the bitmap's own placement or output, another object's, or no object
	CCounts aliases;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		BUILTIN::CBitmapTex *bitmap = dynamic_cast<BUILTIN::CBitmapTex *>(container->getByStorageIndex(i));
		BUILTIN::CParamBlock2 *pb2 = bitmap ? bitmap->paramsBlock() : nullptr;
		if (!pb2)
			continue;
		const uint16 ids[] = { 14, 15 };
		for (size_t k = 0; k < 2; ++k)
		{
			const BUILTIN::CParamBlock2::SParam *p = pb2->findParam(ids[k]);
			if (!p || !p->HasConstant || p->RefBacked)
				continue;
			const sint32 v = p->I;
			CSceneClass *mine = ids[k] == 14 ? (CSceneClass *)bitmap->placement() : (CSceneClass *)bitmap->output();
			CSceneClass *target = v >= 0 && (uint32)v < container->storageObjectCount() ? container->getByStorageIndex((uint32)v) : nullptr;
			std::string what;
			if (target && target == mine)
				what = "its own";
			else if (!target)
				what = v < 0 ? "none (-1)" : "no object";
			else
			{
				const std::string cls = classOf(scene.Cd, target);
				what = "another object: " + cls.substr(cls.rfind('\t') + 1);
			}
			aliases.add(NLMISC::toString(ids[k]) + "\t" + what);
		}
	}
	aliases.print("bitmapalias");
}

/// The first NeL materials the document lets edit and the writer can write
std::vector<TNodeId> writableNel(CDocument *doc)
{
	CMaxBackend *backend = maxBackend(doc);
	std::vector<TNodeId> out;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		if (n && n->kind() == NodeNel && doc->canEdit(ids[i]) && backend->materialWritable(ids[i]))
			out.push_back(ids[i]);
	}
	return out;
}

/// What the load gave, the writer's answers before any edit, and the class of the answers (for the
/// choice of the files edited)
void recordLoaded(CDocument *doc)
{
	CMaxBackend *backend = maxBackend(doc);
	for (size_t i = 0; i < doc->messages().size(); ++i)
	{
		const SProblem &p = doc->messages()[i];
		record("msg", { severityName(p.Severity), sourceName(p.Source), toUtf8(p.Text) });
	}
	record("readonly", std::vector<std::string>(1, toUtf8(doc->readOnlyReason())));
	if (!backend)
	{
		record("backend", std::vector<std::string>(1, "not the .max backend"));
		return;
	}
	recordClasses(backend);
	recordSharedParts(backend);

	// the nodes that use each material (through the Multi/Sub-Objects too): those the shape process
	// considers, patches (landscape zones), others
	std::map<TNodeId, std::set<std::string>> users;
	{
		const std::vector<TSceneNodeId> sceneIds = doc->sceneNodeIds();
		for (size_t i = 0; i < sceneIds.size(); ++i)
		{
			const SSceneNode *s = doc->sceneNode(sceneIds[i]);
			if (!s || s->Material == NoNode)
				continue;
			const std::string user = s->ShapeProcess ? std::string("shape") : (s->Kind == SceneNodePatch ? std::string("patch") : std::string("other"));
			std::vector<TNodeId> todo(1, s->Material);
			std::set<TNodeId> seen;
			while (!todo.empty())
			{
				const TNodeId m = todo.back();
				todo.pop_back();
				if (!seen.insert(m).second)
					continue;
				users[m].insert(user);
				if (const CMaterialNode *mn = doc->node(m))
					for (size_t k = 0; k < mn->subSlots().size(); ++k)
						todo.push_back(mn->subSlots()[k].Child);
			}
		}
	}
	CCounts kinds, notEditable, notWritable, problems, builds, slotKinds, slotFields, paramFields;
	uint textureProblems = 0, nel = 0, nelWritable = 0;
	std::string firstTexture;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		if (!n)
			continue;
		kinds.add(nodeKindName(n->kind()));
		// used: on a node or in a slot of a Multi/Sub-Object ("used:" and the kinds of nodes); held: only by the
		// sample slots, the material library or another object; unused otherwise
		std::string use = "unused";
		if (users.count(ids[i]))
		{
			use = "used:";
			for (std::set<std::string>::const_iterator it = users[ids[i]].begin(); it != users[ids[i]].end(); ++it)
				use += (it == users[ids[i]].begin() ? "" : "+") + *it;
		}
		else if (!doc->materialUses(ids[i]).empty())
		{
			use = "held";
		}
		QString why;
		if (n->kind() == NodeNel)
		{
			++nel;
			const bool editable = doc->canEdit(ids[i], &why);
			const bool writable = editable && backend->materialWritable(ids[i], &why);
			if (writable)
			{
				++nelWritable;
				// what the writer says of every scalar parameter of the catalogue (a reason only when it refuses)
				const std::vector<CParamInfo> &rows = paramCatalogue();
				for (size_t r = 0; r < rows.size(); ++r)
				{
					if (rows[r].Type == ParamTexMap || rows[r].Since > n->params().Version)
						continue;
					QString paramWhy;
					if (!backend->paramWritable(ids[i], CParamKey(rows[r].Id), &paramWhy))
						paramFields.add(rows[r].Name + "\t" + reasonKind(toUtf8(paramWhy)));
				}
			}
			else if (!editable)
				notEditable.add(std::string("nel\t") + use + "\t" + toUtf8(why));
			else
				notWritable.add(use + "\t" + toUtf8(why));
			for (uint s = 0; s < NumTextureSlots; ++s)
			{
				const char *k = nullptr;
				switch (n->params().Slots[s].Kind)
				{
				case TexMapBitmap: k = "bitmap"; break;
				case TexMapMultiBitmap: k = "multi_bitmap"; break;
				case TexMapCube: k = "cube"; break;
				case TexMapUnsupported: k = "unsupported"; break;
				default: break;
				}
				if (k)
					slotKinds.add(std::string(k) + "\t" + (n->params().Slots[s].Kind == TexMapUnsupported ? n->params().Slots[s].ClassName : std::string()) + "\t"
					    + (writable ? "writable" : "not-writable") + "\t" + use);
				// what the writer says of the fields of a filled slot: its file, a placement value, the map
				// channel, the crop switch, clearing it
				if (!writable || (n->params().Slots[s].Kind != TexMapBitmap && n->params().Slots[s].Kind != TexMapMultiBitmap))
					continue;
				const TTexField fields[] = { n->params().Slots[s].Kind == TexMapBitmap ? TexFieldFile : TexFieldMultiFile1, TexFieldUOffset, TexFieldMapChannel,
					TexFieldCropApply, TexFieldKind };
				for (size_t f = 0; f < sizeof(fields) / sizeof(fields[0]); ++f)
				{
					QString fieldWhy;
					const bool ok = backend->paramWritable(ids[i], CParamKey(textureParam(s), fields[f]), &fieldWhy);
					slotFields.add(std::string(k) + "\t" + (fields[f] == TexFieldKind ? std::string("clear") : texFieldInfo(fields[f]).Name) + "\t"
					    + (ok ? std::string("writable") : reasonKind(toUtf8(fieldWhy))));
				}
			}
		}
		else if (!n->readOnlyReason().isEmpty())
		{
			notEditable.add(std::string(nodeKindName(n->kind())) + "\t" + use + "\t" + toUtf8(n->readOnlyReason()));
		}
		for (size_t p = 0; p < n->problems().size(); ++p)
		{
			const SProblem &pr = n->problems()[p];
			if (pr.Source == ProblemTexture)
			{
				++textureProblems;
				if (firstTexture.empty())
					firstTexture = toUtf8(pr.Text);
				continue;
			}
			problems.add(std::string(nodeKindName(n->kind())) + "\t" + use + "\t" + severityName(pr.Severity) + "\t" + sourceName(pr.Source) + "\t" + toUtf8(pr.Text));
		}
		if (n->kind() == NodeMultiSub)
			continue;
		// as the probe builds them (the exported names) and as the view does (the files to load)
		NL3D::CMaterial material;
		QString error;
		if (!doc->buildMaterial(ids[i], TexturesAsExported, material, &error))
			builds.add(std::string("exported\t") + nodeKindName(n->kind()) + "\t" + toUtf8(error));
		if (!doc->buildMaterial(ids[i], TexturesForPreview, material, &error))
			builds.add(std::string("preview\t") + nodeKindName(n->kind()) + "\t" + toUtf8(error));
	}
	kinds.print("mtlkind");
	notEditable.print("mtlreadonly");
	notWritable.print("mtlnowrite");
	problems.print("mtlproblem");
	builds.print("mtlbuild");
	slotFields.print("slotfield");
	paramFields.print("paramrefused");
	slotKinds.print("slotkind");
	record("texproblems", { NLMISC::toString(textureProblems), firstTexture });

	// the shapes and the nodes
	CCounts shapes, nodeKinds, exportFlags, noMaterial, assign, notDrawn;
	uint nullShapes = 0;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		const SDocShape &shape = doc->shapes()[s];
		shapes.add(toUtf8(shape.ClassName) + (shape.Skinned ? "\tskinned" : "\trigid"));
		if (!shape.Shape)
			++nullShapes;
		// the view shows a water shape made again from the parameters of its material
		if (shape.ClassName == "water")
		{
			NLMISC::CSmartPtr<NL3D::IShape> water;
			QString error;
			if (!doc->buildWaterShape((int)s, TexturesForPreview, water, &error))
				record("waterview", std::vector<std::string>(1, toUtf8(error)));
		}
	}
	// the answers of the assignment: per node that takes a material, another material of the file (a NeL
	// material first) or none
	std::vector<TNodeId> candidates;
	for (size_t i = 0; i < ids.size(); ++i)
		if (doc->node(ids[i])->kind() == NodeNel)
			candidates.push_back(ids[i]);
	for (size_t i = 0; i < ids.size() && candidates.size() < 8; ++i)
		if (doc->node(ids[i])->kind() != NodeNel)
			candidates.push_back(ids[i]);
	if (candidates.size() > 8)
		candidates.resize(8);
	uint assignable = 0, takers = 0;
	const std::vector<TSceneNodeId> sceneIds = doc->sceneNodeIds();
	for (size_t i = 0; i < sceneIds.size(); ++i)
	{
		const SSceneNode *s = doc->sceneNode(sceneIds[i]);
		if (!s)
			continue;
		nodeKinds.add(std::string(sceneNodeKindName(s->Kind)) + "\t" + toUtf8(s->ClassName));
		const std::vector<const char *> flags = sceneExportNames(s->Export);
		for (size_t f = 0; f < flags.size(); ++f)
			exportFlags.add(flags[f]);
		// a node with a surface that the view does not draw, by what the export makes of it
		if ((s->Kind == SceneNodeMesh || s->Kind == SceneNodePatch || s->Kind == SceneNodeShape || s->Kind == SceneNodeParticles || s->Kind == SceneNodeNelObject
		        || s->Kind == SceneNodeXRef)
		    && s->Shapes.empty())
		{
			std::string what;
			for (size_t f = 0; f < flags.size(); ++f)
				what += (what.empty() ? "" : "+") + std::string(flags[f]);
			notDrawn.add(std::string(sceneNodeKindName(s->Kind)) + "\t" + (what.empty() ? std::string("not exported") : what));
		}
		if (!s->TakesMaterial)
		{
			noMaterial.add(std::string(sceneNodeKindName(s->Kind)) + "\t" + reasonKind(toUtf8(s->MaterialUnavailable)));
			continue;
		}
		++takers;
		// one answer per node: the first material it can take, else the first refusal
		std::string refusal;
		bool any = false;
		std::vector<TNodeId> tries = candidates;
		tries.push_back(NoNode);
		for (size_t m = 0; m < tries.size() && !any; ++m)
		{
			if (tries[m] == s->Material)
				continue;
			QString why;
			if (doc->canAssignMaterial(s->Id, -1, tries[m], &why))
				any = true;
			else if (refusal.empty())
				refusal = toUtf8(why);
		}
		if (any)
			++assignable;
		else
			assign.add(reasonKind(refusal));
	}
	recordFirstView(doc);
	recordEmptyShapes(doc);
	shapes.print("shape");
	nodeKinds.print("nodekind");
	exportFlags.print("export");
	noMaterial.print("nomaterial");
	assign.print("assignrefused");
	notDrawn.print("notdrawn");
	recordMeshEvaluation(doc);

	std::vector<std::string> counts;
	counts.push_back("materials=" + NLMISC::toString((uint32)ids.size()));
	counts.push_back("nel=" + NLMISC::toString(nel));
	counts.push_back("nel_writable=" + NLMISC::toString(nelWritable));
	counts.push_back("shapes=" + NLMISC::toString((uint32)doc->shapes().size()));
	counts.push_back("null_shapes=" + NLMISC::toString(nullShapes));
	counts.push_back("scene_nodes=" + NLMISC::toString((uint32)sceneIds.size()));
	counts.push_back("takers=" + NLMISC::toString(takers));
	counts.push_back("assignable=" + NLMISC::toString(assignable));
	counts.push_back("texture_problems=" + NLMISC::toString(textureProblems));
	record("counts", counts);

	// the class of the answers
	std::string key = doc->readOnly() ? "read-only: " + reasonKind(toUtf8(doc->readOnlyReason())) : std::string("writable");
	if (nel == 0)
		key += " | no NeL material";
	else if (nelWritable == nel)
		key += " | every NeL material writable";
	else if (nelWritable == 0)
		key += " | no NeL material writable: " + (notWritable.Count.empty() ? (notEditable.Count.empty() ? std::string("?") : reasonKind(notEditable.Count.begin()->first)) : reasonKind(notWritable.Count.begin()->first));
	else
		key += " | some NeL materials not writable: " + (notWritable.Count.empty() ? std::string("?") : reasonKind(notWritable.Count.begin()->first));
	std::string filled;
	for (std::map<std::string, uint>::const_iterator it = slotKinds.Count.begin(); it != slotKinds.Count.end(); ++it)
	{
		if (it->first.find("\twritable\t") == std::string::npos)
			continue;
		const std::string k = it->first.substr(0, it->first.find('\t'));
		if (filled.find(k) == std::string::npos)
			filled += (filled.empty() ? "" : "+") + k;
	}
	key += " | slots " + (filled.empty() ? std::string("none") : filled);
	key += takers == 0 ? " | no node takes a material" : (assignable ? " | assignable" : " | no assignment: " + (assign.Count.empty() ? std::string("?") : assign.Count.begin()->first));
	// what the edits meet besides the writer's answers: the classes of the shapes, Multi/Sub-Objects, values
	// driven by controllers
	std::set<std::string> shapeClasses;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		shapeClasses.insert(toUtf8(doc->shapes()[s].ClassName) + (doc->shapes()[s].Skinned ? " skinned" : ""));
	std::string classes;
	for (std::set<std::string>::const_iterator it = shapeClasses.begin(); it != shapeClasses.end(); ++it)
		classes += (classes.empty() ? "" : "+") + *it;
	key += " | shapes " + (classes.empty() ? std::string("none") : classes);
	if (kinds.Count.count("multi_sub"))
		key += " | multi/sub";
	// a value a controller drives, read at frame 0: by the kind of the parameters' notes, not their words
	bool driven = false;
	for (size_t i = 0; i < ids.size() && !driven; ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		for (size_t k = 0; n && k < n->params().Notes.size() && !driven; ++k)
			driven = n->params().Notes[k].Kind == NLMTL::NoteControllerRead;
	}
	if (driven)
		key += " | driven values";
	record("classkey", std::vector<std::string>(1, key));
}

// ---------------------------------------------------------------------------------------------
// The edits of the child: each on a copy of its own

/// Two chunk trees with the same ids and bytes
bool sameTree(const PIPELINE::MAX::CStorageContainer &a, const PIPELINE::MAX::CStorageContainer &b)
{
	using namespace PIPELINE::MAX;
	if (a.chunks().size() != b.chunks().size())
		return false;
	CStorageContainer::TStorageObjectConstIt ia = a.chunks().begin(), ib = b.chunks().begin();
	for (; ia != a.chunks().end(); ++ia, ++ib)
	{
		if (ia->first != ib->first)
			return false;
		const CStorageContainer *ca = dynamic_cast<const CStorageContainer *>(ia->second);
		const CStorageContainer *cb = dynamic_cast<const CStorageContainer *>(ib->second);
		const CStorageRaw *ra = dynamic_cast<const CStorageRaw *>(ia->second);
		const CStorageRaw *rb = dynamic_cast<const CStorageRaw *>(ib->second);
		if (ca && cb)
		{
			if (!sameTree(*ca, *cb))
				return false;
		}
		else if (ra && rb)
		{
			if (ra->Value != rb->Value)
				return false;
		}
		else
		{
			return false;
		}
	}
	return true;
}

/// The storage indices of the Scene objects that differ between two files, false when other streams
/// differ or the object counts differ (why says what)
bool changedObjects(const std::string &before, const std::string &after, std::set<uint32> &changed, std::string &why)
{
	using namespace PIPELINE::MAX;
	CMaxDocument a, b;
	if (!a.load(before, why, false) || !b.load(after, why, false))
		return false;
	if (a.streams().size() != b.streams().size())
	{
		why = "the stream count differs";
		return false;
	}
	for (size_t i = 0; i < a.streams().size(); ++i)
	{
		if (a.streams()[i].first != b.streams()[i].first)
		{
			why = "the stream order differs";
			return false;
		}
		if (a.streams()[i].first != "Scene" && a.streams()[i].second != b.streams()[i].second)
		{
			why = "stream " + a.streams()[i].first + " differs";
			return false;
		}
	}
	CStorageContainer ta, tb;
	{
		CStorageStream s(*a.stream("Scene"));
		ta.serial(s);
	}
	{
		CStorageStream s(*b.stream("Scene"));
		tb.serial(s);
	}
	const CStorageContainer *oa = ta.chunks().empty() ? nullptr : dynamic_cast<const CStorageContainer *>(ta.chunks().begin()->second);
	const CStorageContainer *ob = tb.chunks().empty() ? nullptr : dynamic_cast<const CStorageContainer *>(tb.chunks().begin()->second);
	if (!oa || !ob || oa->chunks().size() != ob->chunks().size())
	{
		why = "the Scene object count differs";
		return false;
	}
	CStorageContainer::TStorageObjectConstIt ia = oa->chunks().begin(), ib = ob->chunks().begin();
	for (uint32 i = 0; ia != oa->chunks().end(); ++ia, ++ib, ++i)
	{
		const CStorageContainer *ca = dynamic_cast<const CStorageContainer *>(ia->second);
		const CStorageContainer *cb = dynamic_cast<const CStorageContainer *>(ib->second);
		const CStorageRaw *ra = dynamic_cast<const CStorageRaw *>(ia->second);
		const CStorageRaw *rb = dynamic_cast<const CStorageRaw *>(ib->second);
		const bool same = ia->first == ib->first && ((ca && cb && sameTree(*ca, *cb)) || (ra && rb && ra->Value == rb->Value));
		if (!same)
			changed.insert(i);
	}
	return true;
}

/// Every object reachable from the given ones through references and reference tabs
void reachable(const std::string &file, const std::set<uint32> &from, std::set<uint32> &out)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	CMaxDocument d;
	std::string err;
	if (!d.load(file, err, false))
		return;
	CSceneClassContainer *c = d.scene()->container();
	std::map<const CSceneClass *, uint32> indexOf;
	for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		indexOf[c->getByStorageIndex(i)] = i;
	std::vector<uint32> todo(from.begin(), from.end());
	while (!todo.empty())
	{
		const uint32 i = todo.back();
		todo.pop_back();
		if (out.count(i) || i >= c->storageObjectCount())
			continue;
		out.insert(i);
		CSceneClass *sc = c->getByStorageIndex(i);
		if (CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc))
			for (uint r = 0; r < rm->nbReferences(); ++r)
				if (CSceneClass *t = dynamic_cast<CSceneClass *>(rm->getReference(r)))
					todo.push_back(indexOf[t]);
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc))
			for (size_t k = 0; k < pb2->params().size(); ++k)
				if (pb2->params()[k].IsTab && CParamBlock2::SParam::typeIsRefKind(pb2->params()[k].baseType()))
					for (size_t e = 0; e < pb2->params()[k].TabI.size(); ++e)
						if (pb2->params()[k].TabI[e] >= 0)
							todo.push_back((uint32)pb2->params()[k].TabI[e]);
	}
}

enum TEditKind
{
	EditColor,
	EditFlag,
	EditTexture,
	EditAssign,
	/// the file a NeL Multi Bitmap shows in the modelling program (its bitmap, and the copies the delegate shows)
	EditPreview,
	/// the U offset of a texture slot (its placement)
	EditOffset,
	NumEditKinds
};

const char *editName(TEditKind kind)
{
	switch (kind)
	{
	case EditColor: return "color";
	case EditFlag: return "flag";
	case EditTexture: return "texture_file";
	case EditAssign: return "assignment";
	case EditPreview: return "texture_preview";
	case EditOffset: return "texture_offset";
	default: return "?";
	}
}

/// Makes one edit of a kind on the document; false with why when the document and the writer offer
/// none. The edited material's or node's storage index goes to edited.
bool makeEdit(CDocument *doc, TEditKind kind, std::set<uint32> &edited, std::string &what, std::string &why)
{
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<TNodeId> ids = doc->nodeIds();
	QString reason;
	if (kind == EditColor || kind == EditFlag || kind == EditTexture || kind == EditPreview || kind == EditOffset)
	{
		const std::string noSlot = kind == EditPreview ? "no texture slot of a NeL material holds a NeL Multi Bitmap" : "no texture slot of a NeL material holds a bitmap";
		uint nel = 0;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (!n || n->kind() != NodeNel)
				continue;
			++nel;
			std::vector<std::pair<CParamKey, CParamValue>> tries;
			if (kind == EditColor)
			{
				// another colour than the one it has (the inverse of a middle grey is that grey)
				const CColorF c = n->params().cDiffuse;
				CColorF other(1.f - c.R, c.G, 1.f - c.B);
				if (other == c)
					other.R = c.R > 0.5f ? 0.f : 1.f;
				tries.push_back(std::make_pair(CParamKey(P_cDiffuse), CParamValue::fromColor(other)));
			}
			else if (kind == EditFlag)
			{
				tries.push_back(std::make_pair(CParamKey(P_bTwoSided), CParamValue::fromBool(!n->params().bTwoSided)));
			}
			else
			{
				for (uint s = 0; s < NumTextureSlots; ++s)
				{
					const CTextureSlot &slot = n->params().Slots[s];
					if (kind == EditOffset && (slot.Kind == TexMapBitmap || slot.Kind == TexMapMultiBitmap))
						tries.push_back(std::make_pair(CParamKey(textureParam(s), TexFieldUOffset), CParamValue::fromFloat(slot.UOffset + 0.25f)));
					else if (kind == EditPreview && slot.Kind == TexMapMultiBitmap)
						tries.push_back(std::make_pair(CParamKey(textureParam(s), TexFieldFile),
						    CParamValue::fromString(NLMISC::toString("R:\\graphics\\mtled_audit\\audit_preview%u.tga", s + 1))));
					else if (kind == EditTexture && slot.Kind == TexMapBitmap)
						tries.push_back(std::make_pair(CParamKey(textureParam(s), TexFieldFile),
						    CParamValue::fromString(NLMISC::toString("R:\\graphics\\mtled_audit\\audit_slot%u.tga", s + 1))));
					else if (kind == EditTexture && slot.Kind == TexMapMultiBitmap)
						tries.push_back(std::make_pair(CParamKey(textureParam(s), TexFieldMultiFile1), CParamValue::fromString(NLMISC::toString("audit_slot%u_set1.tga", s + 1))));
				}
				if (tries.empty() && why.empty())
					why = noSlot;
			}
			for (size_t t = 0; t < tries.size(); ++t)
			{
				if (!doc->canEditParam(ids[i], tries[t].first, &reason) || !backend->paramWritable(ids[i], tries[t].first, &reason))
				{
					if (why.empty() || why == noSlot)
						why = toUtf8(reason);
					continue;
				}
				if (!doc->setParam(ids[i], tries[t].first, tries[t].second, 0, &reason))
				{
					why = "the document refused it: " + toUtf8(reason);
					return false;
				}
				uint32 index;
				if (backend->storageIndex(ids[i], index))
					edited.insert(index);
				what = toUtf8(n->name()) + ": " + paramInfo(tries[t].first.Param).Name + (tries[t].first.isTexField() ? "." + texFieldInfo(tries[t].first.Field).Name : std::string()) + " = "
				    + tries[t].second.toString();
				return true;
			}
		}
		if (nel == 0)
			why = "the file has no NeL material";
		return false;
	}
	// an assignment: a node that takes a material, another material (a NeL material first), or none
	std::vector<TNodeId> candidates;
	for (size_t i = 0; i < ids.size(); ++i)
		if (doc->node(ids[i])->kind() == NodeNel)
			candidates.push_back(ids[i]);
	for (size_t i = 0; i < ids.size(); ++i)
		if (doc->node(ids[i])->kind() != NodeNel)
			candidates.push_back(ids[i]);
	candidates.push_back(NoNode);
	const std::vector<TSceneNodeId> sceneIds = doc->sceneNodeIds();
	uint nodesTried = 0;
	for (size_t i = 0; i < sceneIds.size() && nodesTried < 64; ++i)
	{
		const SSceneNode *s = doc->sceneNode(sceneIds[i]);
		if (!s || !s->TakesMaterial)
			continue;
		++nodesTried;
		for (size_t m = 0; m < candidates.size() && m < 24; ++m)
		{
			if (candidates[m] == s->Material)
				continue;
			if (!doc->canAssignMaterial(s->Id, -1, candidates[m], &reason))
			{
				if (why.empty())
					why = toUtf8(reason);
				continue;
			}
			if (!doc->assignMaterial(std::vector<TSceneNodeId>(1, s->Id), candidates[m], -1, &reason))
			{
				why = "the document refused it: " + toUtf8(reason);
				return false;
			}
			uint32 index;
			if (maxBackend(doc)->sceneNodeStorageIndex(s->Id, index))
				edited.insert(index);
			what = toUtf8(s->Name) + " takes " + (candidates[m] == NoNode ? std::string("no material") : "'" + toUtf8(doc->node(candidates[m])->name()) + "'");
			return true;
		}
	}
	if (nodesTried == 0)
		why = "no node takes a material";
	return false;
}

void runEdits(const std::string &graphics, const std::string &rel, const std::string &slot)
{
	NLUTPIPELINE::CScratchDir scratch("max_audit_edit_" + slot);
	const std::vector<uint8> original = bytesOf(graphics + rel);
	for (int k = 0; k < NumEditKinds; ++k)
	{
		const TEditKind kind = (TEditKind)k;
		const std::string copy = scratch.dir() + editName(kind) + "/" + NLMISC::CFile::getFilename(rel);
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
		if (!NLMISC::CFile::copyFile(copy, graphics + rel))
		{
			record("edit", { editName(kind), "copy-failed", "the file could not be copied to " + copy });
			continue;
		}
		CSession session;
		if (!initSession(session, graphics))
			return;
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		if (!doc || !doc->isLoaded())
		{
			record("edit", { editName(kind), "load-failed", doc ? toUtf8(doc->lastMessage()) : std::string("not opened") });
			continue;
		}
		std::set<uint32> edited;
		std::string what, why;
		if (!makeEdit(doc, kind, edited, what, why))
		{
			record("edit", { editName(kind), "unavailable", why });
			session.close(doc);
			continue;
		}
		QString error;
		doc->flushRebuild(&error);
		const QStringList unwritable = maxBackend(doc)->unwritableChanges(*doc);
		const TSaveResult saved = doc->save(SaveIfUnchangedOnDisk, &error);
		const QStringList notes = doc->saveNotes();
		if (saved != SaveOk)
		{
			const char *results[] = { "ok", "nothing to do", "conflict", "unavailable", "failed" };
			const std::string result = (uint)saved < sizeof(results) / sizeof(results[0]) ? results[saved] : "?";
			record("edit", { editName(kind), "save-failed", what,
			                   "save " + result + (error.isEmpty() ? std::string() : ": " + toUtf8(error)) + (unwritable.isEmpty() ? std::string() : " / unwritable: " + toUtf8(unwritable.join("; "))) });
			session.close(doc);
			continue;
		}
		// the saved copies kept for a check in the modelling program (MTLED_MAX_AUDIT_KEEP, a folder outside the
		// graphics folder): <name>_<edit>.max beside <name>_original.max
		if (const char *keep = getenv("MTLED_MAX_AUDIT_KEEP"))
		{
			const std::string folder = NLMISC::CPath::standardizePath(keep, true);
			const std::string g = NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(NLMISC::CPath::getFullPath(graphics, false), true));
			if (NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(NLMISC::CPath::getFullPath(folder, false), true)).compare(0, g.size(), g) == 0)
			{
				record("edit", { editName(kind), "refused", what, "the folder of the kept copies " + folder + " is inside the graphics folder" });
				session.close(doc);
				continue;
			}
			const std::string stem = NLMISC::CFile::getFilenameWithoutExtension(rel);
			NLMISC::CFile::createDirectoryTree(folder);
			if (!NLMISC::CFile::fileExists(folder + stem + "_original.max"))
				NLMISC::CFile::copyFile(folder + stem + "_original.max", graphics + rel);
			NLMISC::CFile::copyFile(folder + stem + "_" + editName(kind) + ".max", copy);
		}
		std::string status = "ok", detail;
		// read back: the saved file loads to the same document
		{
			CSession other;
			initSession(other, graphics);
			CDocument *reloaded = other.open(QString::fromStdString(copy), OpenBlocking);
			QString difference;
			if (!reloaded || !reloaded->isLoaded())
			{
				status = "reload-failed";
				detail = reloaded ? toUtf8(reloaded->lastMessage()) : std::string();
			}
			else if (!reloaded->contentEquals(*doc, &difference))
			{
				status = "reload-differs";
				detail = toUtf8(difference);
			}
			if (reloaded)
				other.close(reloaded);
		}
		// the roundtrip rules: every other stream byte for byte, only the objects of the edit changed
		uint changedCount = 0, outside = 0;
		if (status == "ok")
		{
			std::set<uint32> changed, allowed;
			std::string err;
			if (!changedObjects(graphics + rel, copy, changed, err))
			{
				status = "streams-differ";
				detail = err;
			}
			else
			{
				reachable(graphics + rel, edited, allowed);
				reachable(copy, edited, allowed);
				changedCount = (uint)changed.size();
				for (std::set<uint32>::const_iterator it = changed.begin(); it != changed.end(); ++it)
					if (!allowed.count(*it))
						++outside;
				if (outside)
				{
					status = "objects-outside-the-edit";
					detail = NLMISC::toString("%u of %u changed objects are not reachable from the edited one", outside, changedCount);
				}
				else if (changed.empty())
				{
					status = "nothing-changed";
				}
			}
		}
		// undone and saved again: the original bytes
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		if (doc->isDirty() && doc->save(SaveIfUnchangedOnDisk, &error) != SaveOk && status == "ok")
		{
			status = "undo-save-failed";
			detail = toUtf8(error);
		}
		else if (bytesOf(copy) != original && status == "ok")
		{
			status = "undo-differs";
			detail = "undoing the edit and saving does not give the original bytes";
		}
		record("edit", { editName(kind), status, what, detail, NLMISC::toString(changedCount), toUtf8(notes.join(" / ")) });
		session.close(doc);
	}
}

// ---------------------------------------------------------------------------------------------
// The driver

struct SAuditOptions
{
	std::string Out;
	uint Jobs = 4;
	uint TimeoutSeconds = 300;
	uint MemoryMiB = 4096;
	std::vector<std::string> Match;
	std::string List;
	uint Limit = 0;
	uint Edits = 0;
	std::string Keep;
};

SAuditOptions auditOptions()
{
	SAuditOptions o;
	const char *v = getenv("MTLED_MAX_AUDIT");
	if (!v)
		return o;
	std::vector<std::string> parts;
	NLMISC::explode(std::string(v), std::string(";"), parts, true);
	for (size_t i = 0; i < parts.size(); ++i)
	{
		const std::string::size_type eq = parts[i].find('=');
		if (eq == std::string::npos)
			continue;
		const std::string k = parts[i].substr(0, eq), val = parts[i].substr(eq + 1);
		if (k == "out")
			o.Out = NLMISC::CPath::standardizePath(val, true);
		else if (k == "jobs")
			NLMISC::fromString(val, o.Jobs);
		else if (k == "timeout")
			NLMISC::fromString(val, o.TimeoutSeconds);
		else if (k == "memory")
			NLMISC::fromString(val, o.MemoryMiB);
		else if (k == "match")
			NLMISC::explode(val, std::string(","), o.Match, true);
		else if (k == "list")
			o.List = val;
		else if (k == "limit")
			NLMISC::fromString(val, o.Limit);
		else if (k == "edits")
			NLMISC::fromString(val, o.Edits);
		else if (k == "keep")
			o.Keep = val;
	}
	o.Jobs = std::max(1u, std::min(o.Jobs, 16u));
	return o;
}

#ifdef _WIN32
/// A job object that bounds the memory of the process it holds and ends it when the job goes
class CBoundedJob
{
public:
	explicit CBoundedJob(uint memoryMiB)
	    : m_Job(CreateJobObjectW(nullptr, nullptr))
	{
		if (!m_Job)
			return;
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
		ZeroMemory(&limits, sizeof(limits));
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
		limits.ProcessMemoryLimit = (SIZE_T)memoryMiB << 20;
		SetInformationJobObject(m_Job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
	}
	~CBoundedJob()
	{
		if (m_Job)
			CloseHandle(m_Job);
	}
	bool assign(qint64 pid)
	{
		if (!m_Job)
			return false;
		HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, (DWORD)pid);
		if (!process)
			return false;
		const bool ok = AssignProcessToJobObject(m_Job, process) != FALSE;
		CloseHandle(process);
		return ok;
	}
	/// The most memory the process used, in MiB
	uint peakMiB() const
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
		ZeroMemory(&info, sizeof(info));
		if (!m_Job || !QueryInformationJobObject(m_Job, JobObjectExtendedLimitInformation, &info, sizeof(info), nullptr))
			return 0;
		return (uint)(info.PeakProcessMemoryUsed >> 20);
	}

private:
	HANDLE m_Job;
};
#endif

/// One child process
struct SChild
{
	std::string Rel;
	bool Edits = false;
	uint Slot = 0;
	std::unique_ptr<QProcess> Process;
	QElapsedTimer Clock;
	bool TimedOut = false;
	QByteArray Output;
#ifdef _WIN32
	std::unique_ptr<CBoundedJob> Job;
#endif
};

/// What a child gave for its file
struct SFileResult
{
	std::string Rel;
	std::string Outcome;
	std::string Detail;
	int Exit = 0;
	qint64 Ms = 0;
	uint PeakMiB = 0;
	std::vector<std::vector<std::string>> Records;
	std::string ClassKey;
};

std::string recordValue(const SFileResult &r, const std::string &tag, size_t index)
{
	for (size_t i = 0; i < r.Records.size(); ++i)
		if (r.Records[i].size() > index && r.Records[i][0] == tag)
			return r.Records[i][index];
	return std::string();
}

std::string countValue(const SFileResult &r, const std::string &name)
{
	for (size_t i = 0; i < r.Records.size(); ++i)
	{
		if (r.Records[i].empty() || r.Records[i][0] != "counts")
			continue;
		for (size_t k = 1; k < r.Records[i].size(); ++k)
			if (r.Records[i][k].compare(0, name.size() + 1, name + "=") == 0)
				return r.Records[i][k].substr(name.size() + 1);
	}
	return std::string();
}

/// The records of a child's output, and what it said last: its first assertion or error line of the log
/// (NeL's AST and ERR), else its last line that is not a record, the test framework's or the log's frame
void parseOutput(const QByteArray &output, SFileResult &r, std::string &lastOther)
{
	const QList<QByteArray> lines = output.split('\n');
	std::string fatal;
	for (int i = 0; i < lines.size(); ++i)
	{
		std::string line = lines[i].toStdString();
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.resize(line.size() - 1);
		if (line.compare(0, 6, "AUDIT\t") == 0)
		{
			std::vector<std::string> fields;
			NLMISC::explode(line.substr(6), std::string("\t"), fields, false);
			r.Records.push_back(fields);
		}
		else if (fatal.empty() && (line.compare(0, 4, "AST ") == 0 || line.compare(0, 4, "ERR ") == 0))
		{
			fatal = line;
		}
		else if (!line.empty() && line[0] != '[' && line[0] != '-' && line.compare(0, 3, "Log") != 0 && line.find("Note: Google Test filter") == std::string::npos
		    && line.find("Running main()") == std::string::npos)
		{
			lastOther = line;
		}
	}
	if (!fatal.empty())
		lastOther = fatal;
}

bool hasRecord(const SFileResult &r, const std::string &tag)
{
	for (size_t i = 0; i < r.Records.size(); ++i)
		if (!r.Records[i].empty() && r.Records[i][0] == tag)
			return true;
	return false;
}

uint messageCount(const SFileResult &r)
{
	uint n = 0;
	for (size_t i = 0; i < r.Records.size(); ++i)
		if (!r.Records[i].empty() && r.Records[i][0] == "msg")
			++n;
	return n;
}

/// The field of a material record that says how the material is used (used, held, unused)
size_t useField(const std::string &tag)
{
	return tag == "mtlnowrite" ? 1 : 2;
}

/// The marks on materials of a use (used: on a node or in a Multi/Sub-Object; held: by the sample slots,
/// the material library or another object only), counted by material
uint materialMarks(const SFileResult &r, bool used)
{
	uint n = 0;
	for (size_t i = 0; i < r.Records.size(); ++i)
	{
		const std::vector<std::string> &f = r.Records[i];
		if (f.empty() || (f[0] != "mtlreadonly" && f[0] != "mtlnowrite" && f[0] != "mtlproblem"))
			continue;
		const size_t u = useField(f[0]);
		if (f.size() <= u || (f[u].compare(0, 4, "used") == 0) != used)
			continue;
		uint count = 1;
		NLMISC::fromString(f.back(), count);
		n += count;
	}
	return n;
}

/// The outcome of a file: refused (the window does not open it: the load failed, or the probe child
/// would stop), crashed, timeout, memory, opened-problems (a load message, a problem mark of a material a
/// node uses, a material a node uses that cannot be edited, a material that does not build, a texture slot
/// of a material a node uses that holds a texmap the editor does not read, a file opened read-only) or
/// opened-clean. Textures not found, and the marks of materials no node uses (the default
/// Standard materials of the sample slots among them), are counted apart.
void classify(const SChild &child, int exitCode, bool crashExit, uint memoryMiB, uint timeoutSeconds, const std::string &lastOther, SFileResult &r)
{
	r.Exit = exitCode;
	if (child.TimedOut)
	{
		r.Outcome = "timeout";
		r.Detail = NLMISC::toString("did not finish within %u s (the probe child of the window has the same limit)", timeoutSeconds);
		return;
	}
	// a child at its bound fails an allocation, which may end it or be caught and reported; one that wrote its end
	// record finished, whatever it took
	if (r.PeakMiB + 64 >= memoryMiB && !hasRecord(r, "end"))
	{
		r.Outcome = "memory";
		r.Detail = NLMISC::toString("reached the memory bound of %u MiB (exit code %d)", memoryMiB, exitCode) + (lastOther.empty() ? std::string() : ", last output: " + lastOther);
		return;
	}
	if (!hasRecord(r, "end"))
	{
		r.Outcome = "crashed";
		r.Detail = NLMISC::toString("exit code %d%s, peak %u MiB", exitCode, crashExit ? " (crash)" : "", r.PeakMiB) + (lastOther.empty() ? std::string() : ", last output: " + lastOther);
		return;
	}
	const std::string open = recordValue(r, "open", 1);
	if (open != "ok")
	{
		r.Outcome = "refused";
		r.Detail = open + ": " + recordValue(r, "open", 2);
		return;
	}
	if (hasRecord(r, "probe-exception"))
	{
		r.Outcome = "refused";
		r.Detail = "exception after the load (the probe child stops on it): " + recordValue(r, "probe-exception", 1);
		return;
	}
	bool unreadMaps = false;
	for (size_t i = 0; i < r.Records.size() && !unreadMaps; ++i)
	{
		const std::vector<std::string> &f = r.Records[i];
		unreadMaps = f.size() > 4 && f[0] == "slotkind" && (f[1] == "unsupported" || f[1] == "cube") && f[4].compare(0, 4, "used") == 0;
	}
	const bool problems = !recordValue(r, "readonly", 1).empty() || (countValue(r, "null_shapes") != "0" && !countValue(r, "null_shapes").empty())
	    || hasRecord(r, "msg") || hasRecord(r, "mtlbuild") || hasRecord(r, "waterview") || materialMarks(r, true) > 0 || unreadMaps;
	r.Outcome = problems ? "opened-problems" : "opened-clean";
}

/// A line of a table
std::string row(const std::vector<std::string> &fields)
{
	std::string s;
	for (size_t i = 0; i < fields.size(); ++i)
		s += (i ? "\t" : "") + field(fields[i]);
	return s + "\n";
}

class CTable
{
public:
	/// A header of no field writes no line
	bool open(const std::string &path, const std::vector<std::string> &header)
	{
		m_File = NLMISC::nlfopen(path, "wb");
		if (!m_File)
			return false;
		if (!header.empty())
			write(header);
		return true;
	}
	~CTable()
	{
		if (m_File)
			fclose(m_File);
	}
	void write(const std::vector<std::string> &fields) { writeText(row(fields)); }
	void writeText(const std::string &text)
	{
		if (!m_File)
			return;
		fwrite(text.data(), 1, text.size(), m_File);
		fflush(m_File);
	}

private:
	FILE *m_File = nullptr;
};

/// The .max files of the graphics folder the options select, relative to it, sorted
std::vector<std::string> auditFiles(const std::string &graphics, const SAuditOptions &opt)
{
	std::vector<std::string> all;
	if (!opt.List.empty())
	{
		std::vector<std::string> lines;
		NLMISC::explode(fileText(opt.List), std::string("\n"), lines, true);
		for (size_t i = 0; i < lines.size(); ++i)
		{
			std::string l = NLMISC::trim(lines[i]);
			for (size_t c = 0; c < l.size(); ++c)
				if (l[c] == '\\')
					l[c] = '/';
			if (!l.empty())
				all.push_back(l);
		}
	}
	else
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max")
				all.push_back(files[i].substr(graphics.size()));
	}
	std::sort(all.begin(), all.end());
	std::vector<std::string> out;
	for (size_t i = 0; i < all.size(); ++i)
	{
		bool matched = opt.Match.empty();
		for (size_t m = 0; m < opt.Match.size() && !matched; ++m)
			matched = all[i].find(opt.Match[m]) != std::string::npos;
		if (matched)
			out.push_back(all[i]);
		if (opt.Limit && out.size() >= opt.Limit)
			break;
	}
	return out;
}

/// Runs the children of a list of files, at most opt.Jobs at once; done is called with each result
template <class TDone>
void runChildren(const std::vector<std::string> &files, bool edits, bool precheck, const SAuditOptions &opt, TDone done)
{
	std::vector<std::unique_ptr<SChild>> running;
	size_t next = 0;
	std::vector<bool> taken(opt.Jobs, false);
	while (next < files.size() || !running.empty())
	{
		while (running.size() < opt.Jobs && next < files.size())
		{
			std::unique_ptr<SChild> child(new SChild());
			child->Rel = files[next++];
			child->Edits = edits;
			for (uint s = 0; s < taken.size(); ++s)
				if (!taken[s])
				{
					child->Slot = s;
					taken[s] = true;
					break;
				}
			child->Process.reset(new QProcess());
			QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
			env.insert("MTLED_MAX_AUDIT_FILE", QString::fromStdString(child->Rel));
			env.insert("NL_REPORT_TOOL", "0");
			env.insert("QT_QPA_PLATFORM", "offscreen");
			if (edits)
				env.insert("MTLED_MAX_AUDIT_EDITS", QString::number(child->Slot));
			else
				env.remove("MTLED_MAX_AUDIT_EDITS");
			if (edits && !opt.Keep.empty())
				env.insert("MTLED_MAX_AUDIT_KEEP", QString::fromStdString(opt.Keep));
			else
				env.remove("MTLED_MAX_AUDIT_KEEP");
			if (precheck)
				env.insert("MTLED_MAX_AUDIT_PRECHECK", "1");
			else
				env.remove("MTLED_MAX_AUDIT_PRECHECK");
			child->Process->setProcessEnvironment(env);
			child->Process->setProcessChannelMode(QProcess::MergedChannels);
			child->Clock.start();
			child->Process->start(QCoreApplication::applicationFilePath(),
			    QStringList() << "--gtest_also_run_disabled_tests" << (QString("--gtest_filter=") + s_ChildFilter));
			child->Process->waitForStarted(30000);
#ifdef _WIN32
			child->Job.reset(new CBoundedJob(opt.MemoryMiB));
			if (child->Process->state() == QProcess::Running)
				child->Job->assign(child->Process->processId());
#endif
			running.push_back(std::move(child));
		}
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
		for (size_t i = 0; i < running.size();)
		{
			SChild &child = *running[i];
			child.Output += child.Process->readAll();
			if (child.Process->state() != QProcess::NotRunning && child.Clock.elapsed() > (qint64)opt.TimeoutSeconds * 1000)
			{
				child.TimedOut = true;
				child.Process->kill();
				child.Process->waitForFinished(10000);
			}
			if (child.Process->state() != QProcess::NotRunning)
			{
				++i;
				continue;
			}
			child.Output += child.Process->readAll();
			SFileResult r;
			r.Rel = child.Rel;
			r.Ms = child.Clock.elapsed();
#ifdef _WIN32
			r.PeakMiB = child.Job ? child.Job->peakMiB() : 0;
#endif
			std::string lastOther;
			parseOutput(child.Output, r, lastOther);
			const bool crashExit = child.Process->exitStatus() == QProcess::CrashExit || child.Process->error() == QProcess::FailedToStart;
			classify(child, child.Process->exitCode(), crashExit, opt.MemoryMiB, opt.TimeoutSeconds, lastOther, r);
			r.ClassKey = recordValue(r, "classkey", 1);
			taken[child.Slot] = false;
			running.erase(running.begin() + i);
			done(r);
		}
		QThread::msleep(5);
	}
}

} // namespace

// The driver: every file in a child process, the tables written as the results come
TEST(CUTMtledDocMaxAudit, DISABLED_MaxLoadAudit)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const SAuditOptions opt = auditOptions();
	ASSERT_FALSE(opt.Out.empty()) << "MTLED_MAX_AUDIT names no out=<folder>";
	// the tables and the kept copies go outside the graphics folder, which the audit only reads
	const auto inside = [&graphics](const std::string &folder) {
		const std::string a = NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(NLMISC::CPath::getFullPath(folder, false), true));
		const std::string g = NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(NLMISC::CPath::getFullPath(graphics, false), true));
		return a.compare(0, g.size(), g) == 0;
	};
	ASSERT_FALSE(inside(opt.Out)) << "out=" << opt.Out << " is inside the graphics folder " << graphics << ": choose a folder outside it";
	ASSERT_TRUE(opt.Keep.empty() || !inside(opt.Keep)) << "keep=" << opt.Keep << " is inside the graphics folder " << graphics << ": choose a folder outside it";
	ASSERT_TRUE(NLMISC::CFile::createDirectoryTree(opt.Out) || NLMISC::CFile::isDirectory(opt.Out)) << opt.Out;
	const std::vector<std::string> files = auditFiles(graphics, opt);
	ASSERT_FALSE(files.empty()) << "no .max file selected under " << graphics;
	std::cout << "MAXAUDIT " << files.size() << " files, " << opt.Jobs << " at once, " << opt.TimeoutSeconds << " s and " << opt.MemoryMiB << " MiB each" << std::endl;

	CTable filesTable, recordsTable, editsTable;
	ASSERT_TRUE(filesTable.open(opt.Out + "files.tsv",
	    { "path", "outcome", "detail", "exit", "ms", "peak_mib", "version", "objects", "nodes", "shapes", "null_shapes", "materials", "nel", "nel_writable",
	        "takers", "assignable", "texture_problems", "marks_used", "marks_held", "messages", "save", "class_key" }));
	ASSERT_TRUE(recordsTable.open(opt.Out + "records.tsv", { "path", "record", "fields" }));
	std::map<std::string, uint> outcomes;
	std::map<std::string, std::vector<std::string>> byClass;
	size_t done = 0;
	std::vector<std::string> crashed;
	runChildren(files, false, false, opt, [&](const SFileResult &r) {
		++outcomes[r.Outcome];
		if (r.Outcome == "crashed")
			crashed.push_back(r.Rel);
		std::string version = recordValue(r, "container", 2);
		const std::string readonly = recordValue(r, "readonly", 1);
		filesTable.write({ r.Rel, r.Outcome, r.Detail, NLMISC::toString(r.Exit), NLMISC::toString((sint64)r.Ms), NLMISC::toString(r.PeakMiB), version,
		    recordValue(r, "objects", 1), recordValue(r, "objects", 2), countValue(r, "shapes"), countValue(r, "null_shapes"), countValue(r, "materials"),
		    countValue(r, "nel"), countValue(r, "nel_writable"), countValue(r, "takers"), countValue(r, "assignable"), countValue(r, "texture_problems"),
		    NLMISC::toString(materialMarks(r, true)), NLMISC::toString(materialMarks(r, false)), NLMISC::toString(messageCount(r)),
		    r.Outcome.compare(0, 6, "opened") != 0 ? std::string() : (readonly.empty() ? std::string("writable") : "read-only: " + readonly), r.ClassKey });
		for (size_t i = 0; i < r.Records.size(); ++i)
		{
			const std::string &tag = r.Records[i].empty() ? std::string() : r.Records[i][0];
			if (tag == "begin" || tag == "end" || tag == "counts" || tag == "classkey")
				continue;
			std::vector<std::string> fields(1, r.Rel);
			fields.insert(fields.end(), r.Records[i].begin(), r.Records[i].end());
			recordsTable.write(fields);
		}
		if (r.Outcome.compare(0, 6, "opened") == 0)
			byClass[r.ClassKey].push_back(r.Rel);
		if (++done % 200 == 0)
			std::cout << "MAXAUDIT " << done << " of " << files.size() << std::endl;
	});

	// the files whose open stopped the child once more, with the NeL materials read before the open: the
	// values a material build stops on (records buildstop and precheck)
	runChildren(crashed, false, true, opt, [&](const SFileResult &r) {
		for (size_t i = 0; i < r.Records.size(); ++i)
		{
			const std::string &tag = r.Records[i].empty() ? std::string() : r.Records[i][0];
			if (tag != "buildstop" && tag != "precheck")
				continue;
			std::vector<std::string> fields(1, r.Rel);
			fields.insert(fields.end(), r.Records[i].begin(), r.Records[i].end());
			recordsTable.write(fields);
		}
	});

	// the edits: up to opt.Edits files of each class of answers, spread over the folder
	std::map<std::string, uint> editStatus;
	if (opt.Edits)
	{
		std::vector<std::string> chosen;
		for (std::map<std::string, std::vector<std::string>>::iterator it = byClass.begin(); it != byClass.end(); ++it)
		{
			std::vector<std::pair<uint32, std::string>> spread;
			for (size_t i = 0; i < it->second.size(); ++i)
			{
				uint32 h = 2166136261u;
				for (size_t c = 0; c < it->second[i].size(); ++c)
					h = (h ^ (uint8)it->second[i][c]) * 16777619u;
				spread.push_back(std::make_pair(h, it->second[i]));
			}
			std::sort(spread.begin(), spread.end());
			for (size_t i = 0; i < spread.size() && i < opt.Edits; ++i)
				chosen.push_back(spread[i].second);
		}
		std::cout << "MAXAUDIT edits on " << chosen.size() << " files of " << byClass.size() << " classes" << std::endl;
		ASSERT_TRUE(editsTable.open(opt.Out + "edits.tsv", { "path", "edit", "status", "what", "detail", "changed_objects", "save_notes", "class_key" }));
		std::map<std::string, std::string> keyOf;
		for (std::map<std::string, std::vector<std::string>>::const_iterator it = byClass.begin(); it != byClass.end(); ++it)
			for (size_t i = 0; i < it->second.size(); ++i)
				keyOf[it->second[i]] = it->first;
		runChildren(chosen, true, false, opt, [&](const SFileResult &r) {
			bool any = false;
			for (size_t i = 0; i < r.Records.size(); ++i)
			{
				if (r.Records[i].empty() || r.Records[i][0] != "edit")
					continue;
				any = true;
				std::vector<std::string> fields(1, r.Rel);
				fields.insert(fields.end(), r.Records[i].begin() + 1, r.Records[i].end());
				fields.resize(7);
				fields.push_back(keyOf[r.Rel]);
				editsTable.write(fields);
				++editStatus[r.Records[i].size() > 2 ? r.Records[i][1] + " " + r.Records[i][2] : std::string("?")];
			}
			if (!any)
			{
				editsTable.write({ r.Rel, "(all)", r.Outcome, std::string(), r.Detail, std::string(), std::string(), keyOf[r.Rel] });
				++editStatus["(all) " + r.Outcome];
			}
		});
	}

	std::ostringstream summary;
	summary << files.size() << " files audited under " << graphics << "\n\nOutcome\tfiles\n";
	for (std::map<std::string, uint>::const_iterator it = outcomes.begin(); it != outcomes.end(); ++it)
		summary << it->first << "\t" << it->second << "\n";
	summary << "\n";
	summary << byClass.size() << " classes of answers among the files that open\n";
	if (!editStatus.empty())
	{
		summary << "\nEdit and status\tfiles\n";
		for (std::map<std::string, uint>::const_iterator it = editStatus.begin(); it != editStatus.end(); ++it)
			summary << it->first << "\t" << it->second << "\n";
	}
	std::cout << summary.str();
	CTable summaryFile;
	if (summaryFile.open(opt.Out + "summary.txt", std::vector<std::string>()))
		summaryFile.writeText(summary.str());
}

// The child: one file, as the probe child and the window load it
TEST(CUTMtledDocMaxAudit, DISABLED_MaxLoadAuditFile)
{
	const char *file = getenv("MTLED_MAX_AUDIT_FILE");
	const std::string graphics = graphicsDir();
	if (!file || graphics.empty())
		GTEST_SKIP() << "MTLED_MAX_AUDIT_FILE or NEL_GRAPHICS_DIR is not set (the driver, *MaxLoadAudit, sets the first)";
	const std::string rel = file;
	const std::string path = graphics + rel;
	QElapsedTimer clock;
	clock.start();
	record("begin", std::vector<std::string>(1, rel));
	recordContainer(path);
	if (getenv("MTLED_MAX_AUDIT_PRECHECK"))
		recordBuildStops(path);
	CSession session;
	if (!initSession(session, graphics))
	{
		record("end", std::vector<std::string>(1, NLMISC::toString((sint64)clock.elapsed())));
		return;
	}
	CDocument *doc = nullptr;
	QString error;
	try
	{
		doc = session.open(QString::fromStdString(path), OpenBlocking, &error);
	}
	catch (const std::exception &e)
	{
		// the probe child of the window does not catch it: the window refuses the file
		record("open", { "exception", e.what() });
		record("end", std::vector<std::string>(1, NLMISC::toString((sint64)clock.elapsed())));
		return;
	}
	if (!doc)
	{
		record("open", { "refused", toUtf8(error) });
	}
	else if (!doc->isLoaded())
	{
		record("open", { "failed", toUtf8(doc->lastMessage()) });
		for (size_t i = 0; i < doc->messages().size(); ++i)
			record("msg", { severityName(doc->messages()[i].Severity), sourceName(doc->messages()[i].Source), toUtf8(doc->messages()[i].Text) });
	}
	else
	{
		record("open", { "ok", NLMISC::toString((sint64)clock.elapsed()) });
		try
		{
			recordLoaded(doc);
		}
		catch (const std::exception &e)
		{
			record("probe-exception", std::vector<std::string>(1, e.what()));
		}
		const char *edits = getenv("MTLED_MAX_AUDIT_EDITS");
		if (edits)
		{
			session.close(doc);
			try
			{
				runEdits(graphics, rel, edits);
			}
			catch (const std::exception &e)
			{
				record("edit", { "(all)", "exception", std::string(), e.what() });
			}
		}
	}
	record("end", std::vector<std::string>(1, NLMISC::toString((sint64)clock.elapsed())));
}

#endif // NL_MTLED_WITH_MAX
