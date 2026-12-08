/**
 * \file ut_mtled_doc_max_save.test.cpp
 * \brief Saving .max documents: null saves, an edit of every parameter of the catalogue, shader types
 * and presets, texture paths, NeL Multi Bitmap names, renames and the animation track names, keys of
 * animated placements, derived flags and the export texture matrix flag driven by On/Off
 * controllers, water parameters, two saves in a session, a file changed on disk, the capability
 * queries against what a save does, and the property test over the graphics folder. Every save is on
 * a copy in a scratch folder; the corpus tests need NEL_GRAPHICS_DIR.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * After a save the tests reload the file in a session of their own and compare the document with the
 * edited one, run the shape exporter on the saved file and compare its materials with the materials
 * the document builds, compare every stream but Scene byte for byte and the Scene object by object
 * (only objects reachable from the edited materials may change), and undo everything and save again
 * to get the original bytes back.
 *
 * The property test over the folder is disabled by default (it runs for an hour):
 * --gtest_also_run_disabled_tests --gtest_filter=*CorpusProperty*, with MTLED_SAVE_PROPERTY set to
 * "count=<files>;seed=<seed>;shard=<i>/<n>" (defaults 500, 1, 0/1); it prints one line per file and
 * a summary.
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

#include <QFile>
#include <QFileInfo>
#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/animation.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_geom.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "doc/backend_max.h"
#include "doc/max_writer.h"
#include "doc/param_diff.h"

#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/scene_class.h"
#include "../../../pipeline_max/storage_object.h"
#include "../../../pipeline_max/storage_stream.h"
#include "../../../pipeline_max/builtin/reference_maker.h"
#include "../../../pipeline_max/builtin/param_block_2.h"
#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/builtin/bitmap_tex.h"
#include "../../../pipeline_max/builtin/control_on_off.h"
#include "../../../pipeline_max/builtin/multi_mtl.h"
#include "../../../pipeline_max/builtin/nel_mtl.h"
#include "../../../pipeline_max/builtin/nel_multi_bitmap.h"
#include "../../../pipeline_max/builtin/std_mat_2.h"
#include "../../../pipeline_max/builtin/texmap_container.h"
#include "../../../pipeline_max_export_shape/material_build.h"
#include "../../../pipeline_max_export_shape/max_shape_build.h"
#include "../../../pipeline_max_export_shape/scene_lib.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

const std::string s_Street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

// Representative files of the public graphics repository
#define SAVE_STATIC "stuff/tryker/decors/constructions/tr_coffre.max"
#define SAVE_MULTI_SUB "stuff/fyros/decors/constructions/work/fy_acc_jukeboxbar_a.max"
#define SAVE_CHARACTER "stuff/matis/agents/actors/female/ma_hof_caster01.max"
#define SAVE_WATERFALL "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"
#define SAVE_DERIVED "stuff/tryker/agents/accessories/tr_wea_petit_bouclier.max"
#define SAVE_WATER "landscape/water/meshes/lacustre/tryker_newbie/watertryker_nb.max"
#define SAVE_STANDARD_MAPS "stuff/fyros/agents/actors/male/animation/anims/fy_hom_pa_mort.max"

std::vector<uint8> bytesOf(const std::string &path)
{
	std::vector<uint8> b;
	std::string err;
	PIPELINE::MAX::readFileBytes(path, b, err);
	return b;
}

bool copyTo(const std::string &src, const std::string &dst)
{
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(dst));
	if (NLMISC::CFile::fileExists(dst)) NLMISC::CFile::deleteFile(dst);
	if (NLMISC::CFile::fileExists(dst + ".bak")) NLMISC::CFile::deleteFile(dst + ".bak");
	return NLMISC::CFile::copyFile(dst, src);
}

CMaxBackend *maxBackend(CDocument *doc)
{
	return doc ? dynamic_cast<CMaxBackend *>(doc->backend()) : nullptr;
}

// ---------------------------------------------------------------------------------------------
// The file compared with another: every stream but Scene, and the Scene object by object

bool sameTree(const PIPELINE::MAX::CStorageContainer &a, const PIPELINE::MAX::CStorageContainer &b)
{
	using namespace PIPELINE::MAX;
	if (a.chunks().size() != b.chunks().size()) return false;
	CStorageContainer::TStorageObjectConstIt ia = a.chunks().begin(), ib = b.chunks().begin();
	for (; ia != a.chunks().end(); ++ia, ++ib)
	{
		if (ia->first != ib->first) return false;
		const CStorageContainer *ca = dynamic_cast<const CStorageContainer *>(ia->second);
		const CStorageContainer *cb = dynamic_cast<const CStorageContainer *>(ib->second);
		const CStorageRaw *ra = dynamic_cast<const CStorageRaw *>(ia->second);
		const CStorageRaw *rb = dynamic_cast<const CStorageRaw *>(ib->second);
		if (ca && cb)
		{
			if (!sameTree(*ca, *cb)) return false;
		}
		else if (ra && rb)
		{
			if (ra->Value != rb->Value) return false;
		}
		else
			return false;
	}
	return true;
}

/// The storage indices of the Scene objects that differ, false when the streams cannot be compared
/// (a stream other than Scene differs, or the object counts differ); why says what.
bool changedObjects(const std::string &before, const std::string &after, std::set<uint32> &changed, std::string &why)
{
	using namespace PIPELINE::MAX;
	PIPELINE::MAX::CMaxDocument a, b;
	if (!a.load(before, why, false) || !b.load(after, why, false)) return false;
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
		bool same = ia->first == ib->first && ((ca && cb && sameTree(*ca, *cb)) || (ra && rb && ra->Value == rb->Value));
		if (!same) changed.insert(i);
	}
	return true;
}

/// Every object reachable from the given ones through references and reference tabs.
void reachable(const std::string &file, const std::set<uint32> &from, std::set<uint32> &out)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	PIPELINE::MAX::CMaxDocument d;
	std::string err;
	if (!d.load(file, err, false)) return;
	CSceneClassContainer *c = d.scene()->container();
	std::map<const CSceneClass *, uint32> indexOf;
	for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		indexOf[c->getByStorageIndex(i)] = i;
	std::vector<uint32> todo(from.begin(), from.end());
	while (!todo.empty())
	{
		uint32 i = todo.back();
		todo.pop_back();
		if (out.count(i) || i >= c->storageObjectCount()) continue;
		out.insert(i);
		CSceneClass *sc = c->getByStorageIndex(i);
		if (CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc))
			for (uint r = 0; r < rm->nbReferences(); ++r)
				if (CSceneClass *t = dynamic_cast<CSceneClass *>(rm->getReference(r))) todo.push_back(indexOf[t]);
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc))
			for (size_t k = 0; k < pb2->params().size(); ++k)
				if (pb2->params()[k].IsTab && CParamBlock2::SParam::typeIsRefKind(pb2->params()[k].baseType()))
					for (size_t e = 0; e < pb2->params()[k].TabI.size(); ++e)
						if (pb2->params()[k].TabI[e] >= 0) todo.push_back((uint32)pb2->params()[k].TabI[e]);
	}
}

// ---------------------------------------------------------------------------------------------
// The shape exporter on a file

struct SExport
{
	int Code;
	QString Output;
	/// Output file name (lower case for shapes) to bytes
	std::map<std::string, std::string> Shapes;
	std::map<std::string, std::string> Anims;
	SExport()
	    : Code(-1)
	{
	}
};

void readDir(const std::string &dir, std::map<std::string, std::string> &out)
{
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, false, false, true, files);
	for (size_t i = 0; i < files.size(); ++i)
	{
		std::string name = NLMISC::CFile::getFilename(files[i]);
		if (name.find("nel_report") == 0 || name == "log.log") continue;
		out[NLMISC::toLowerAscii(name)] = fileText(files[i]);
	}
}

bool runExporter(const std::string &maxFile, const std::string &outDir, bool noLighting, SExport &out)
{
#ifdef MTLED_SHAPE_EXPORT_EXE
	const std::string graphics = graphicsDir();
	NLUTPIPELINE::removeTree(outDir);
	NLMISC::CFile::createDirectoryTree(outDir + "shape");
	NLMISC::CFile::createDirectoryTree(outDir + "coarse");
	NLMISC::CFile::createDirectoryTree(outDir + "anim");
	QStringList args;
	args << "--db" << QString::fromStdString(graphics.empty() ? std::string(".") : graphics.substr(0, graphics.size() - 1));
	if (noLighting) args << "--no-lighting";
	args << "--coarse-out" << QString::fromStdString(outDir + "coarse") << "--anim-out" << QString::fromStdString(outDir + "anim")
	     << QString::fromStdString(maxFile) << QString::fromStdString(outDir + "shape");
	out.Code = runProgram(QString(MTLED_SHAPE_EXPORT_EXE), args, &out.Output, 900000);
	readDir(outDir + "shape", out.Shapes);
	readDir(outDir + "coarse", out.Shapes);
	readDir(outDir + "anim", out.Anims);
	NLUTPIPELINE::removeTree(outDir);
	return out.Code == 0;
#else
	(void)maxFile;
	(void)outDir;
	(void)noLighting;
	(void)out;
	return false;
#endif
}

NLMISC::CSmartPtr<NL3D::IShape> loadShape(const std::string &bytes)
{
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream stream;
	try
	{
		stream.serial(s);
	}
	catch (const NLMISC::EStream &)
	{
		return NLMISC::CSmartPtr<NL3D::IShape>();
	}
	return NLMISC::CSmartPtr<NL3D::IShape>(stream.getShapePointer());
}

std::set<std::string> trackNames(const std::string &animBytes)
{
	std::set<std::string> names;
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)animBytes.data(), (uint32)animBytes.size());
	NL3D::CAnimation anim;
	try
	{
		anim.serial(s);
	}
	catch (const NLMISC::EStream &)
	{
		return names;
	}
	anim.getTrackNames(names);
	return names;
}

/// The materials of the exported shapes against the materials the document builds; returns how
/// many were compared.
uint compareExportedMaterials(CDocument *doc, const SExport &ex)
{
	uint compared = 0;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		const SDocShape &shape = doc->shapes()[s];
		if (!shape.Shape || shape.Materials.empty()) continue;
		std::map<std::string, std::string>::const_iterator it = ex.Shapes.find(NLMISC::toLowerAscii(toUtf8(shape.Name)) + ".shape");
		if (it == ex.Shapes.end()) continue;
		NLMISC::CSmartPtr<NL3D::IShape> exported = loadShape(it->second);
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(exported.getPtr());
		if (!mesh) continue;
		EXPECT_EQ(shape.Materials.size(), (size_t)mesh->getNbMaterial()) << toUtf8(shape.Name);
		for (size_t m = 0; m < shape.Materials.size() && m < mesh->getNbMaterial(); ++m)
		{
			if (shape.Materials[m] == NoNode) continue;
			NL3D::CMaterial built;
			QString error;
			EXPECT_TRUE(doc->buildMaterial(shape.Materials[m], TexturesAsExported, built, &error)) << error.toStdString();
			EXPECT_TRUE(materialBytes(built) == materialBytes(mesh->getMaterial((uint)m)))
			    << "shape " << toUtf8(shape.Name) << " material " << m << ": the exporter's material is not the one the document builds";
			++compared;
		}
	}
	return compared;
}

// ---------------------------------------------------------------------------------------------
// Values for edits

CParamValue randomScalar(const CParamInfo &info, const CParamValue &cur, std::mt19937 &rng)
{
	std::uniform_real_distribution<float> unit(0.f, 1.f);
	switch (info.Type)
	{
	case ParamBool: return CParamValue::fromBool(!cur.asBool());
	case ParamInt:
		if (info.isDropDown())
		{
			const sint32 n = (sint32)info.Items.size();
			sint32 v = cur.asInt();
			for (int tries = 0; tries < 8 && v == cur.asInt(); ++tries)
				v = 1 + (sint32)(rng() % (uint32)n);
			if (v == cur.asInt()) v = cur.asInt() % n + 1;
			return CParamValue::fromInt(v);
		}
		else
		{
			sint32 lo = info.HasRange ? (sint32)info.RangeMin : 0, hi = info.HasRange ? (sint32)info.RangeMax : 100;
			sint32 v = lo + (sint32)(rng() % (uint32)(hi - lo + 1));
			if (v == cur.asInt()) v = v < hi ? v + 1 : v - 1;
			return CParamValue::fromInt(v);
		}
	case ParamFloat:
	case ParamPercent: {
		float lo = info.HasRange ? info.RangeMin : -10.f, hi = info.HasRange ? info.RangeMax : 10.f;
		float v = lo + (hi - lo) * (float)(rng() % 64) / 63.f;
		if (v == cur.asFloat()) v = lo + (hi - lo) * 0.5f;
		if (v == cur.asFloat()) v = hi;
		return CParamValue::fromFloat(v);
	}
	case ParamColor: {
		CColorF c((float)(rng() % 256) / 255.f, (float)(rng() % 256) / 255.f, (float)(rng() % 256) / 255.f);
		if (c == cur.asColor()) c.R = c.R > 0.5f ? 0.f : 1.f;
		return CParamValue::fromColor(c);
	}
	default: return cur;
	}
}

bool randomTexField(TTexField field, const CParamValue &cur, std::mt19937 &rng, CParamValue &out)
{
	const std::string tag = NLMISC::toString("%u", (uint32)(rng() % 10000));
	switch (field)
	{
	case TexFieldName: out = CParamValue::fromString(cur.asString() + "_e3_" + tag); return true;
	case TexFieldFile: out = CParamValue::fromString("R:\\graphics\\e3_test\\e3_" + tag + ".tga"); return true;
	case TexFieldWrapU:
	case TexFieldWrapV:
	case TexFieldCropApply: out = CParamValue::fromBool(!cur.asBool()); return true;
	case TexFieldMapChannel: out = CParamValue::fromInt(cur.asInt() == 1 ? 2 : 1); return true;
	case TexFieldUOffset:
	case TexFieldVOffset: out = CParamValue::fromFloat(cur.asFloat() + 0.125f * (float)(1 + rng() % 4)); return true;
	case TexFieldUTiling:
	case TexFieldVTiling: out = CParamValue::fromFloat(cur.asFloat() == 2.f ? 3.f : 2.f); return true;
	case TexFieldUAngle:
	case TexFieldVAngle:
	case TexFieldWAngle: out = CParamValue::fromFloat(cur.asFloat() + 0.25f * (float)(1 + rng() % 4)); return true;
	case TexFieldCropU:
	case TexFieldCropV: out = CParamValue::fromFloat(cur.asFloat() == 0.25f ? 0.125f : 0.25f); return true;
	case TexFieldCropW:
	case TexFieldCropH: out = CParamValue::fromFloat(cur.asFloat() == 0.5f ? 0.75f : 0.5f); return true;
	default:
		if (field >= TexFieldMultiFile1 && field < TexFieldMultiFile1 + (int)NumMultiBitmapFiles)
		{
			out = CParamValue::fromString("e3_set" + NLMISC::toString((uint32)(field - TexFieldMultiFile1 + 1)) + "_" + tag + ".tga");
			return true;
		}
		return false;
	}
}

// ---------------------------------------------------------------------------------------------

class CUTMtledDocMaxSave : public testing::Test
{
protected:
	CUTMtledDocMaxSave()
	    : m_Scratch("doc_max_save")
	{
	}

	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
	}

	bool init(CSession &session)
	{
		session.setProbing(false);
		QString error;
		bool ok = session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error);
		EXPECT_TRUE(ok) << error.toStdString();
		return ok;
	}

	/// A copy of a corpus file in the scratch folder, opened.
	CDocument *openCopy(CSession &session, const char *rel, std::string &copy)
	{
		copy = m_Scratch.dir() + "files/" + NLMISC::CFile::getFilename(rel);
		if (!copyTo(m_Graphics + rel, copy))
		{
			ADD_FAILURE() << "cannot copy " << rel;
			return nullptr;
		}
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// The saved file loaded in a session of its own equals the document.
	void expectReloadEquals(CDocument *doc)
	{
		CSession other;
		ASSERT_TRUE(init(other));
		CDocument *reloaded = other.open(doc->path(), OpenBlocking);
		ASSERT_TRUE(reloaded && reloaded->isLoaded());
		QString difference;
		EXPECT_TRUE(reloaded->contentEquals(*doc, &difference)) << "after reload: " << difference.toStdString();
		other.close(reloaded);
	}

	void expectSaveOk(CDocument *doc)
	{
		QString error;
		EXPECT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_FALSE(doc->isDirty());
	}

	/// Undo every command and save: the original bytes again.
	void expectUndoAllGivesOriginal(CDocument *doc, const std::vector<uint8> &original)
	{
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		if (doc->isDirty()) expectSaveOk(doc);
		EXPECT_TRUE(bytesOf(toUtf8(doc->path())) == original) << "undoing every edit and saving does not give the original file";
	}

	/// The exporter on the saved file: its materials are the document's.
	void expectExportMatches(CDocument *doc)
	{
		SExport ex;
		ASSERT_TRUE(runExporter(toUtf8(doc->path()), m_Scratch.dir() + "export/", true, ex)) << ex.Output.toStdString();
		uint n = compareExportedMaterials(doc, ex);
		std::cout << "  exporter: " << ex.Shapes.size() << " shape files, " << n << " materials compared" << std::endl;
	}

	/// Only objects reachable from the edited materials changed, every other stream is identical.
	void expectLocal(const std::string &original, const std::string &saved, const std::set<uint32> &edited)
	{
		std::set<uint32> changed, allowed;
		std::string why;
		ASSERT_TRUE(changedObjects(original, saved, changed, why)) << why;
		reachable(original, edited, allowed);
		reachable(saved, edited, allowed);
		for (std::set<uint32>::const_iterator it = changed.begin(); it != changed.end(); ++it)
			EXPECT_TRUE(allowed.count(*it)) << "Scene object " << *it << " changed but is not part of an edited material";
		EXPECT_FALSE(changed.empty());
	}

	/// The first NeL node the backend can write, preferring one with a texmap in a slot (of a kind).
	TNodeId writableNode(CDocument *doc, TTexMapKind wantKind = TexMapNone)
	{
		CMaxBackend *backend = maxBackend(doc);
		const std::vector<TNodeId> ids = doc->nodeIds();
		TNodeId fallback = NoNode;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (n->kind() != NodeNel || !doc->canEdit(ids[i]) || !backend->materialWritable(ids[i])) continue;
			if (fallback == NoNode) fallback = ids[i];
			for (uint s = 0; s < NumTextureSlots; ++s)
				if (n->params().Slots[s].Kind != TexMapNone && (wantKind == TexMapNone || n->params().Slots[s].Kind == wantKind)) return ids[i];
		}
		return wantKind == TexMapNone ? fallback : NoNode;
	}

	std::string m_Graphics;
	std::string m_Root;
	NLUTPIPELINE::CScratchDir m_Scratch;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// Always run: the in-repository sample (it has no NeL material: its nodes have none)

TEST(CUTMtledDocMaxSaveSample, StreetNullSaveAndChangedOnDisk)
{
	CScratchProject project("doc_max_save_street");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const std::string copy = project.scratch().dir() + "street.max";
	ASSERT_TRUE(copyTo(s_Street, copy));
	const std::vector<uint8> original = bytesOf(copy);
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	EXPECT_TRUE(doc->capabilities().CanSave);
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	CMaxBackend *backend = maxBackend(doc);
	ASSERT_TRUE(backend);
	std::cout << "street.max: " << doc->nodeIds().size() << " materials, " << doc->shapes().size() << " shapes" << std::endl;
	EXPECT_TRUE(backend->unwritableChanges(*doc).isEmpty());

	// Nothing to save through the document; the backend's own save writes the same bytes
	QString error;
	EXPECT_EQ(SaveNothingToDo, doc->save(SaveIfUnchangedOnDisk, &error));
	ASSERT_TRUE(backend->save(*doc, error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == original);
	EXPECT_TRUE(bytesOf(copy + ".bak") == original) << "the one-time backup holds the file as it was";
	ASSERT_EQ(1, backend->writtenFiles().size());

	// A file changed on disk is not written over
	{
		std::vector<uint8> changed = original;
		changed.back() ^= 0x5a;
		std::string err;
		ASSERT_TRUE(PIPELINE::MAX::replaceFileBytes(copy, changed, err)) << err;
		EXPECT_FALSE(backend->save(*doc, error));
		EXPECT_TRUE(error.contains("changed on disk")) << error.toStdString();
		EXPECT_TRUE(bytesOf(copy) == changed);
		ASSERT_TRUE(PIPELINE::MAX::replaceFileBytes(copy, original, err)) << err;
	}
	ASSERT_TRUE(backend->save(*doc, error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == original);
	// A revert loads it again and saving still works
	ASSERT_TRUE(doc->revert(&error)) << error.toStdString();
	ASSERT_TRUE(maxBackend(doc)->save(*doc, error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == original);
}

// ---------------------------------------------------------------------------------------------
// The representative files

TEST_F(CUTMtledDocMaxSave, NullSaveIsByteIdentical)
{
	const char *files[] = { SAVE_STATIC, SAVE_MULTI_SUB, SAVE_CHARACTER, SAVE_WATERFALL, SAVE_DERIVED, SAVE_WATER };
	CSession session;
	ASSERT_TRUE(init(session));
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		std::string copy;
		CDocument *doc = openCopy(session, files[f], copy);
		if (!doc) continue;
		const std::vector<uint8> original = bytesOf(copy);
		EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
		QString error;
		ASSERT_TRUE(maxBackend(doc)->save(*doc, error)) << error.toStdString();
		EXPECT_TRUE(bytesOf(copy) == original);
		uint nel = 0, writable = 0;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			if (doc->node(ids[i])->kind() != NodeNel) continue;
			++nel;
			QString why;
			if (maxBackend(doc)->materialWritable(ids[i], &why)) ++writable;
			else std::cout << "  not writable: '" << toUtf8(doc->node(ids[i])->name()) << "': " << toUtf8(why) << std::endl;
		}
		std::cout << files[f] << ": " << nel << " NeL materials, " << writable << " writable" << std::endl;
		EXPECT_GT(nel, 0u);
		session.close(doc);
	}
}

// A file whose NeL Materials' stored data does not match the NeL Material definition the file stores (they lack its
// block 'slot6', and the reader by position took other values from them than the modelling program shows: Normal
// for Specular, the stage operand 255 for 3) opens: each such material is marked with that and the remedy, shows no
// values (none is read, so no value of it is marked either), cannot be edited, and its shapes show the default
// material
TEST_F(CUTMtledDocMaxSave, MaterialsThatDoNotMatchTheStoredDefinitionAreMarked)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "stuff/matis/agents/actors/female/ma_hof_armor01.max", copy);
	ASSERT_TRUE(doc);
	EXPECT_FALSE(doc->shapes().empty());
	const QString mark = "The stored data of this NeL Material does not match the NeL Material definition stored in the file (the stored "
	                     "definition has a block 'slot6' at reference 9, which the object does not hold): its values are not read, and the "
	                     "view shows the default material in its place.";
	const std::vector<TNodeId> ids = doc->nodeIds();
	std::set<TNodeId> marked;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		SCOPED_TRACE(toUtf8(n->name()));
		EXPECT_NE(NodeNel, n->kind()) << "no NeL Material of this file is read";
		for (const SProblem &p : n->problems())
		{
			EXPECT_NE(ProblemBuild, p.Source) << "a value is marked: " << toUtf8(p.Text);
			if (p.Text != mark)
				continue;
			EXPECT_EQ(SeverityError, p.Severity);
			EXPECT_EQ(ProblemLoad, p.Source);
			EXPECT_EQ(QString("Open the file in 3ds Max and save it, which rewrites the material."), p.Remedy);
			marked.insert(ids[i]);
		}
	}
	EXPECT_EQ(25u, marked.size());
	ASSERT_FALSE(marked.empty());
	for (std::set<TNodeId>::const_iterator it = marked.begin(); it != marked.end(); ++it)
	{
		const CMaterialNode *n = doc->node(*it);
		SCOPED_TRACE(toUtf8(n->name()));
		EXPECT_EQ(NodeUnsupported, n->kind());
		// no values to show: the panel shows no NeL parameters for it
		EXPECT_EQ(NLMTL::MaterialOther, n->params().Kind);
		QString why;
		EXPECT_FALSE(doc->canEdit(*it, &why));
		EXPECT_EQ(QString("The material is not read (its stored data does not match the NeL Material definition stored in the file), so it cannot be "
		                  "edited here."),
		    why);
	}
	// the view: the default material (lit, white diffuse, no texture) wherever a shape uses one of them
	uint uses = 0;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>(doc->shapes()[s].Shape.getPtr());
		for (size_t m = 0; mesh && m < doc->shapes()[s].Materials.size() && m < mesh->getNbMaterial(); ++m)
		{
			if (!marked.count(doc->shapes()[s].Materials[m]))
				continue;
			++uses;
			const NL3D::CMaterial &material = mesh->getMaterial((uint)m);
			EXPECT_EQ(NL3D::CMaterial::Normal, material.getShader());
			EXPECT_TRUE(material.isLighted());
			EXPECT_EQ(NLMISC::CRGBA::White, material.getDiffuse());
			EXPECT_TRUE(material.getTexture(0) == nullptr);
		}
	}
	EXPECT_GT(uses, 0u);
	session.close(doc);
}

// The same class of value in a file the writer edits: a blend function outside its list, written into a copy by
// the writer itself (the window refuses such a value), is marked when the copy opens, and the value chosen in its
// place builds, saves and reads back
TEST_F(CUTMtledDocMaxSave, AValueNeLStopsOnIsChosenAgainAndWritten)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	QString why;
	ASSERT_TRUE(maxBackend(doc)->paramWritable(id, CParamKey(P_iBlendSrcFunc), &why)) << why.toStdString();
	uint32 index = 0;
	ASSERT_TRUE(maxBackend(doc)->storageIndex(id, index));
	CMaterialParams broken = doc->node(id)->params();
	session.close(doc);
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err)) << err;
		CMaxMaterialWriter writer(d);
		broken.iBlendSrcFunc = 255;
		std::vector<std::string> problems, notes;
		ASSERT_TRUE(writer.writeMaterial(index, broken, true, problems, notes)) << (problems.empty() ? std::string() : problems[0]);
		ASSERT_TRUE(d.save(err)) << err;
	}
	doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	bool marked = false;
	for (const SProblem &p : doc->node(id)->problems())
		marked = marked || (p.Source == ProblemBuild && p.Severity == SeverityError && p.Text.contains("iBlendSrcFunc is 255, outside its list"));
	EXPECT_TRUE(marked);
	NL3D::CMaterial built;
	EXPECT_FALSE(doc->buildMaterial(id, TexturesAsExported, built, &why));
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_iBlendSrcFunc), CParamValue::fromInt(1), 0, &why)) << why.toStdString();
	// the build the panels and the samples make after an edit gives the problems of the material
	EXPECT_TRUE(doc->buildMaterial(id, TexturesAsExported, built, &why)) << why.toStdString();
	for (const SProblem &p : doc->node(id)->problems())
		EXPECT_FALSE(p.Source == ProblemBuild && p.Severity == SeverityError) << p.Text.toStdString();
	expectSaveOk(doc);
	expectReloadEquals(doc);
	session.close(doc);
	CSession other;
	ASSERT_TRUE(init(other));
	CDocument *reloaded = other.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(reloaded && reloaded->isLoaded());
	EXPECT_EQ(1, reloaded->node(id)->params().iBlendSrcFunc);
	other.close(reloaded);
}

TEST_F(CUTMtledDocMaxSave, EveryParameterOfTheCatalogue)
{
	const char *files[] = { SAVE_STATIC, SAVE_MULTI_SUB, SAVE_CHARACTER, SAVE_WATERFALL, SAVE_DERIVED, SAVE_WATER };
	CSession session;
	ASSERT_TRUE(init(session));
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		std::string copy;
		CDocument *doc = openCopy(session, files[f], copy);
		if (!doc) continue;
		CMaxBackend *backend = maxBackend(doc);
		const std::vector<uint8> original = bytesOf(copy);
		const std::string originalCopy = copy + ".orig";
		ASSERT_TRUE(copyTo(copy, originalCopy));
		const TNodeId id = writableNode(doc);
		ASSERT_NE(NoNode, id);
		uint32 index = 0;
		ASSERT_TRUE(backend->storageIndex(id, index));
		std::mt19937 rng(1234 + (uint32)f);

		// Every scalar parameter and every texmap field, one edit each
		uint edited = 0, notWritable = 0, refused = 0;
		std::map<std::string, uint> reasons;
		const std::vector<CParamInfo> &rows = paramCatalogue();
		for (size_t i = 0; i < rows.size(); ++i)
		{
			const CParamInfo &info = rows[i];
			if (info.Type == ParamTexMap || info.Id == P_iShaderType || info.Id == P_iShader || (info.Flags & FlagDerived)) continue;
			const CParamKey key(info.Id);
			QString why;
			if (!backend->paramWritable(id, key, &why))
			{
				++notWritable;
				++reasons[toUtf8(why).substr(0, 200)];
				continue;
			}
			if (!doc->setParam(id, key, randomScalar(info, getValue(doc->node(id)->params(), key), rng), 0, &why)) ++refused;
			else ++edited;
		}
		for (uint s = 0; s < NumTextureSlots; ++s)
		{
			if (doc->node(id)->params().Slots[s].Kind == TexMapNone) continue;
			const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
			for (size_t k = 0; k < fields.size(); ++k)
			{
				const CParamKey key(textureParam(s), fields[k].Id);
				if (fields[k].Id == TexFieldKind) continue;
				QString why;
				if (!backend->paramWritable(id, key, &why))
				{
					++notWritable;
					++reasons[toUtf8(why).substr(0, 200)];
					continue;
				}
				CParamValue v;
				if (!randomTexField(fields[k].Id, getValue(doc->node(id)->params(), key), rng, v)) continue;
				if (!doc->setParam(id, key, v, 0, &why)) ++refused;
				else ++edited;
			}
		}
		std::cout << files[f] << " '" << toUtf8(doc->node(id)->name()) << "': " << edited << " edits, " << notWritable << " not writable, " << refused
		          << " refused by the model" << std::endl;
		for (std::map<std::string, uint>::const_iterator it = reasons.begin(); it != reasons.end(); ++it)
			std::cout << "  " << it->second << " x " << it->first << std::endl;
		EXPECT_GT(edited, 20u);
		EXPECT_TRUE(backend->unwritableChanges(*doc).isEmpty()) << toUtf8(backend->unwritableChanges(*doc).join("\n"));
		ASSERT_TRUE(doc->flushRebuild());
		expectSaveOk(doc);
		expectReloadEquals(doc);
		expectExportMatches(doc);
		std::set<uint32> edits;
		edits.insert(index);
		expectLocal(originalCopy, copy, edits);
		for (int i = 0; i < backend->saveNotes().size(); ++i)
			std::cout << "  note: " << toUtf8(backend->saveNotes()[i]) << std::endl;

		// Every shader type, then every texture slot preset and alpha preset, each saved
		QString why;
		if (backend->paramWritable(id, CParamKey(P_iShaderType), &why))
		{
			for (sint32 t = 1; t <= (sint32)paramInfo(P_iShaderType).Items.size(); ++t)
			{
				SCOPED_TRACE(t);
				if (doc->node(id)->params().iShaderType == t) continue;
				if (!doc->setShaderType(id, t, &why))
				{
					// The model refuses a shader under which an edited value is one NeL stops on
					std::cout << "  shader type " << t << " refused by the model: " << toUtf8(why) << std::endl;
					continue;
				}
				expectSaveOk(doc);
				expectReloadEquals(doc);
			}
		}
		else
			std::cout << "  shader type not writable: " << toUtf8(why) << std::endl;
		if (backend->paramWritable(id, CParamKey(P_iShader), &why) && doc->canEditParam(id, CParamKey(P_iShader), &why))
		{
			for (sint32 p = 1; p <= (sint32)paramInfo(P_iShader).Items.size(); ++p)
			{
				SCOPED_TRACE(p);
				if (!doc->applyStagePreset(id, p, &why))
				{
					std::cout << "  preset " << p << " refused by the model: " << toUtf8(why) << std::endl;
					continue;
				}
				expectSaveOk(doc);
				expectReloadEquals(doc);
			}
		}
		else
			std::cout << "  texture slot presets not available: " << toUtf8(why) << std::endl;
		for (uint p = 0; p <= (uint)AlphaPresetAlphaAdditive; ++p)
		{
			if (!doc->applyAlphaPreset(id, (TAlphaPreset)p, &why)) continue;
			if (!doc->isDirty()) continue;
			expectSaveOk(doc);
			expectReloadEquals(doc);
		}
		expectExportMatches(doc);
		expectUndoAllGivesOriginal(doc, original);
		NLMISC::CFile::deleteFile(originalCopy);
		session.close(doc);
	}
}

TEST_F(CUTMtledDocMaxSave, TexturePath)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	// A bitmap slot whose path can be written, and another texture of the project that resolves
	TNodeId id = NoNode;
	uint slot = 0;
	std::string otherFile;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		for (uint s = 0; s < NumTextureSlots && n->kind() == NodeNel; ++s)
		{
			if (n->params().Slots[s].Kind != TexMapBitmap) continue;
			NLPIPELINE::CAssetPathResult r = session.assetPaths().resolveTexture(n->params().Slots[s].File);
			if (id == NoNode && backend->paramWritable(ids[i], CParamKey(textureParam(s), TexFieldFile)))
			{
				id = ids[i];
				slot = s;
			}
			else if (r.ok() && otherFile.empty())
				otherFile = r.Path;
		}
	}
	ASSERT_NE(NoNode, id);
	if (otherFile.empty())
	{
		// Any texture of the graphics folder
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(m_Graphics + "stuff/tryker/decors/_textures", true, false, true, files);
		for (size_t i = 0; i < files.size() && otherFile.empty(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "tga" || NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "dds")
				otherFile = files[i];
	}
	ASSERT_FALSE(otherFile.empty());
	NLPIPELINE::CAssetPathResult authored = session.assetPaths().toAuthoredPath(otherFile);
	ASSERT_TRUE(authored.ok()) << authored.Message;
	EXPECT_EQ(0u, authored.Authored.find("R:\\graphics\\"));

	// The legacy file name parameter before
	uint32 index;
	ASSERT_TRUE(backend->storageIndex(id, index));
	std::string old16, oldPath;
	bool followed = false;
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err, true)) << err;
		PIPELINE::MAX::SScriptClassDef def;
		ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*d.config(), def, err));
		PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(mtl);
		PIPELINE::MAX::BUILTIN::CBitmapTex *tex = dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(mtl->texture(def, slot, err));
		ASSERT_TRUE(tex);
		ASSERT_TRUE(tex->path(oldPath, err));
		tex->legacyFileName(old16);
		followed = !old16.empty() && NLMISC::nlstricmp(old16, oldPath) == 0;
	}
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(slot), TexFieldFile), CParamValue::fromString(authored.Authored)));
	expectSaveOk(doc);
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err, path, now16;
		ASSERT_TRUE(d.load(copy, err, true)) << err;
		PIPELINE::MAX::SScriptClassDef def;
		ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*d.config(), def, err));
		PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(mtl);
		PIPELINE::MAX::BUILTIN::CBitmapTex *tex = dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(mtl->texture(def, slot, err));
		ASSERT_TRUE(tex);
		ASSERT_TRUE(tex->path(path, err));
		EXPECT_EQ(authored.Authored, path);
		tex->legacyFileName(now16);
		if (followed) EXPECT_EQ(authored.Authored, now16) << "the legacy file name held the path and follows it";
		else EXPECT_EQ(old16, now16) << "the legacy file name held another value and stays";
		std::cout << "legacy file name parameter: " << (followed ? "followed the path" : "kept") << std::endl;
	}
	expectReloadEquals(doc);
	{
		CSession other;
		ASSERT_TRUE(init(other));
		CDocument *reloaded = other.open(doc->path(), OpenBlocking);
		ASSERT_TRUE(reloaded && reloaded->isLoaded());
		const std::string file = reloaded->node(id)->params().Slots[slot].File;
		NLPIPELINE::CAssetPathResult r = other.assetPaths().resolveTexture(file);
		EXPECT_TRUE(r.ok()) << r.Message;
		EXPECT_EQ(NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(otherFile, false)), NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(r.Path, false)));
		other.close(reloaded);
	}
	expectExportMatches(doc);
	expectUndoAllGivesOriginal(doc, original);
}

namespace {

/// The bitmap the Standard material under a NeL material shows for a slot that is not the slot's texmap itself but a
/// copy of it with the same placement (older scripts mirrored the slots so), NULL when there is none
PIPELINE::MAX::BUILTIN::CBitmapTex *delegateCopy(PIPELINE::MAX::CMaxDocument &d, uint32 index, uint slot)
{
	using namespace PIPELINE::MAX::BUILTIN;
	PIPELINE::MAX::SScriptClassDef def;
	std::string err;
	if (!CNelMaterial::definition(*d.config(), def, err)) return nullptr;
	CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
	if (!mtl || !mtl->standardDelegate()) return nullptr;
	PIPELINE::MAX::CSceneClass *texmap = mtl->texture(def, slot, err);
	CNelMultiBitmap *multi = dynamic_cast<CNelMultiBitmap *>(texmap);
	CBitmapTex *own = multi ? multi->bitmap() : dynamic_cast<CBitmapTex *>(texmap);
	CStdMat2 *del = mtl->standardDelegate();
	CReferenceMaker *texmaps = del->nbReferences() > 1 ? dynamic_cast<CReferenceMaker *>(del->getReference(1)) : nullptr;
	for (uint r = 0; own && texmaps && r < texmaps->nbReferences(); ++r)
		if (CBitmapTex *copy = dynamic_cast<CBitmapTex *>(texmaps->getReference(r)))
			if (copy != own && copy->placement() == own->placement()) return copy;
	return nullptr;
}

} // namespace

// A texmap whose placement is named by one of its own parameter blocks, and shared with the copy of it the Standard
// material under the NeL material shows (cp_hof_select.max: every NeL Multi Bitmap slot of the characters): its file
// names, its placement and its crop are written, only objects of the edited material change, and the file and the
// crop the copy shows follow the slot, so that the modelling program's viewport shows the slot's texture as cropped;
// the copy keeps its name
TEST_F(CUTMtledDocMaxSave, ATexmapSharedWithinItsMaterialIsEdited)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "interfaces/anims_max/cp_hof_select.max", copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const std::string originalCopy = copy + ".orig";
	ASSERT_TRUE(copyTo(copy, originalCopy));
	// a Multi Bitmap slot the Standard delegate shows through a copy
	TNodeId id = NoNode;
	uint slot = 0;
	uint32 index = 0;
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err)) << err;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		{
			if (doc->node(ids[i])->kind() != NodeNel || !backend->storageIndex(ids[i], index)) continue;
			for (uint s = 0; s < 2 && id == NoNode; ++s)
				if (doc->node(ids[i])->params().Slots[s].Kind == TexMapMultiBitmap && delegateCopy(d, index, s))
				{
					id = ids[i];
					slot = s;
				}
		}
	}
	ASSERT_NE(NoNode, id) << "no NeL Multi Bitmap slot shown through a copy";
	std::string copyName;
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err)) << err;
		copyName = delegateCopy(d, index, slot)->name();
	}
	QString why;
	const CParamKey file1(textureParam(slot), TexFieldMultiFile1), preview(textureParam(slot), TexFieldFile), offset(textureParam(slot), TexFieldUOffset);
	const CParamKey cropU(textureParam(slot), TexFieldCropU), cropApply(textureParam(slot), TexFieldCropApply);
	ASSERT_TRUE(backend->paramWritable(id, file1, &why)) << why.toStdString();
	ASSERT_TRUE(backend->paramWritable(id, preview, &why)) << why.toStdString();
	ASSERT_TRUE(backend->paramWritable(id, offset, &why)) << why.toStdString();
	ASSERT_TRUE(backend->paramWritable(id, cropU, &why)) << why.toStdString();
	ASSERT_TRUE(backend->paramWritable(id, cropApply, &why)) << why.toStdString();
	const bool applied = doc->node(id)->params().Slots[slot].CropApply;
	ASSERT_TRUE(doc->setParam(id, file1, CParamValue::fromString("e1_set1.tga"), 0, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, preview, CParamValue::fromString("R:\\graphics\\e1_test\\e1_preview.tga"), 0, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, offset, CParamValue::fromFloat(0.25f), 0, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, cropU, CParamValue::fromFloat(0.125f), 0, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, cropApply, CParamValue::fromBool(!applied), 0, &why)) << why.toStdString();
	expectSaveOk(doc);
	// (the copy showed the crop of the slot: no note says it showed another)
	for (const QString &note : doc->saveNotes())
		EXPECT_FALSE(note.contains("showed another crop")) << note.toStdString();
	std::set<uint32> edited;
	edited.insert(index);
	expectLocal(originalCopy, copy, edited);
	expectReloadEquals(doc);
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err, path;
		ASSERT_TRUE(d.load(copy, err)) << err;
		PIPELINE::MAX::BUILTIN::CBitmapTex *shown = delegateCopy(d, index, slot);
		ASSERT_TRUE(shown) << "the copy shares the placement still";
		ASSERT_TRUE(shown->path(path, err)) << err;
		EXPECT_EQ("R:\\graphics\\e1_test\\e1_preview.tga", path) << "the copy the delegate shows follows the file of the slot";
		float u = 0.f;
		bool apply = applied;
		ASSERT_TRUE(shown->cropValue(PIPELINE::MAX::BUILTIN::CBitmapTex::CropU, u));
		EXPECT_FLOAT_EQ(0.125f, u) << "the copy the delegate shows follows the crop of the slot";
		ASSERT_TRUE(shown->cropApply(apply));
		EXPECT_EQ(!applied, apply);
		EXPECT_EQ(copyName, shown->name()) << "the copy keeps its name";
	}
	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

// The refusals that stay, for every group of fields an edit writes (the file names, the crop, the placement and
// its map channel): a texmap another NeL material uses, one the Texmaps of another Standard material uses, one whose
// NeL Multi Bitmap's bitmap a Map Extender modifier uses (the bitmap holds the placement too)
TEST_F(CUTMtledDocMaxSave, ATexmapSharedWithAnotherObjectIsRefused)
{
	CSession session;
	ASSERT_TRUE(init(session));
	struct SCase
	{
		const char *File;
		const char *User;
	};
	const SCase cases[] = { { "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max", "is also used by NeL Material" },
		{ "stuff/fyros/city/newpositionville/fy_city.max", "is also used by Texmaps" },
		{ "stuff/zorai/agents/actors/female/zo_hof_armor01.max", "also used by Map Extender" } };
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.File);
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + c.File), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded());
		CMaxBackend *backend = maxBackend(doc);
		// the slots of the user, and for each the fields of every group refused for it
		uint userSlots = 0, allRefused = 0;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			if (doc->node(ids[i])->kind() != NodeNel) continue;
			for (uint s = 0; s < NumTextureSlots; ++s)
			{
				const TTexMapKind kind = doc->node(ids[i])->params().Slots[s].Kind;
				if (kind != TexMapBitmap && kind != TexMapMultiBitmap) continue;
				const TTexField fields[] = { kind == TexMapBitmap ? TexFieldFile : TexFieldMultiFile1, TexFieldCropApply, TexFieldUOffset, TexFieldMapChannel };
				uint byUser = 0, refused = 0;
				for (TTexField field : fields)
				{
					QString why;
					if (backend->paramWritable(ids[i], CParamKey(textureParam(s), field), &why)) continue;
					++refused;
					byUser += why.contains(c.User) ? 1 : 0;
				}
				if (byUser == 0) continue;
				++userSlots;
				EXPECT_EQ(4u, refused) << "slot " << s + 1 << " of '" << toUtf8(doc->node(ids[i])->name()) << "': a field of another group is let through";
				allRefused += refused == 4 ? 1 : 0;
			}
		}
		EXPECT_GT(userSlots, 0u);
		EXPECT_EQ(userSlots, allRefused);
		session.close(doc);
	}
}

namespace {

/// A NeL material of a copy of cp_hof_select.max whose slot 1 holds a NeL Multi Bitmap the Standard delegate shows
/// through a copy: its storage index
bool materialWithACopy(PIPELINE::MAX::CMaxDocument &d, CDocument *doc, TNodeId &id, uint32 &index)
{
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		if (doc->node(ids[i])->kind() != NodeNel || doc->node(ids[i])->params().Slots[0].Kind != TexMapMultiBitmap) continue;
		if (!maxBackend(doc)->storageIndex(ids[i], index) || !delegateCopy(d, index, 0)) continue;
		id = ids[i];
		return true;
	}
	return false;
}

std::string pathOf(PIPELINE::MAX::BUILTIN::CBitmapTex *bitmap)
{
	std::string path, err;
	return bitmap && bitmap->path(path, err) ? path : std::string("?");
}

} // namespace

// The copy slot 1 shows through the delegate's diffuse map, also shown by the specular map that mirrors slot 2: it is
// not the copy of slot 1 alone, so a file edit of slot 1 leaves it as it is, and its use of the placement refuses a
// placement edit (the edit would change slot 2's view)
TEST_F(CUTMtledDocMaxSave, ACopyAnotherSlotShowsIsNotWritten)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "interfaces/anims_max/cp_hof_select.max", copy);
	ASSERT_TRUE(doc);
	TNodeId id = NoNode;
	uint32 index = 0;
	std::string before;
	{
		// a material whose delegate stores what its specular map needs, made to show slot 1's copy there
		PIPELINE::MAX::CMaxDocument d;
		std::string err, last;
		ASSERT_TRUE(d.load(copy, err)) << err;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		{
			if (doc->node(ids[i])->kind() != NodeNel || doc->node(ids[i])->params().Slots[0].Kind != TexMapMultiBitmap) continue;
			if (!maxBackend(doc)->storageIndex(ids[i], index)) continue;
			PIPELINE::MAX::BUILTIN::CBitmapTex *shown = delegateCopy(d, index, 0);
			PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
			if (!shown || !mtl || !mtl->standardDelegate()->setMap(PIPELINE::MAX::BUILTIN::CStdMat2::MapSpecular, shown, true, last)) continue;
			id = ids[i];
			before = pathOf(shown);
		}
		session.close(doc);
		ASSERT_NE(NoNode, id) << "no material of the file can show slot 1's copy in its specular map: " << last;
		ASSERT_TRUE(d.save(err)) << err;
	}
	doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	QString why;
	const CParamKey preview(textureParam(0), TexFieldFile), offset(textureParam(0), TexFieldUOffset);
	EXPECT_FALSE(maxBackend(doc)->paramWritable(id, offset, &why)) << "the placement another slot's view uses";
	ASSERT_TRUE(maxBackend(doc)->paramWritable(id, preview, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, preview, CParamValue::fromString("R:\\graphics\\e1_test\\slot1_only.tga"), 0, &why)) << why.toStdString();
	expectSaveOk(doc);
	session.close(doc);
	PIPELINE::MAX::CMaxDocument d;
	std::string err;
	ASSERT_TRUE(d.load(copy, err)) << err;
	EXPECT_EQ(before, pathOf(delegateCopy(d, index, 0))) << "the copy slot 2 shows too took slot 1's file";
}

// A Standard delegate another NeL material holds too: its copy of slot 1 is that material's view as well, so a file
// edit of slot 1 does not write into it, and a placement edit is refused
TEST_F(CUTMtledDocMaxSave, ACopyInADelegateAnotherMaterialHoldsIsNotWritten)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "interfaces/anims_max/cp_hof_select.max", copy);
	ASSERT_TRUE(doc);
	TNodeId id = NoNode;
	uint32 index = 0;
	std::string before;
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err)) << err;
		ASSERT_TRUE(materialWithACopy(d, doc, id, index));
		// another NeL material takes this material's delegate
		PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
		PIPELINE::MAX::BUILTIN::CNelMaterial *other = nullptr;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && !other; ++i)
		{
			uint32 at = 0;
			if (ids[i] == id || doc->node(ids[i])->kind() != NodeNel || !maxBackend(doc)->storageIndex(ids[i], at)) continue;
			other = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(at));
		}
		session.close(doc);
		ASSERT_TRUE(other);
		other->setReference(0, mtl->standardDelegate());
		before = pathOf(delegateCopy(d, index, 0));
		ASSERT_TRUE(d.save(err)) << err;
	}
	doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	QString why;
	const CParamKey preview(textureParam(0), TexFieldFile), offset(textureParam(0), TexFieldUOffset);
	EXPECT_FALSE(maxBackend(doc)->paramWritable(id, offset, &why)) << "the placement the shared delegate's copy uses";
	ASSERT_TRUE(maxBackend(doc)->paramWritable(id, preview, &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, preview, CParamValue::fromString("R:\\graphics\\e1_test\\own_view_only.tga"), 0, &why)) << why.toStdString();
	expectSaveOk(doc);
	session.close(doc);
	PIPELINE::MAX::CMaxDocument d;
	std::string err;
	ASSERT_TRUE(d.load(copy, err)) << err;
	EXPECT_EQ(before, pathOf(delegateCopy(d, index, 0))) << "the copy of a delegate another material holds took the file";
}

// What the save notes say of a slot's file: a copy the delegate shows that held another file than its slot (it is
// brought in line), and ID 1 of a NeL Multi Bitmap, whose image the modelling program keeps showing until Get or a
// texture set
TEST_F(CUTMtledDocMaxSave, TheNotesOfASlotsFile)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "interfaces/anims_max/cp_hof_select.max", copy);
	ASSERT_TRUE(doc);
	// a material whose copy of slot 1 shows another file than the slot's
	TNodeId stale = NoNode, multi = NoNode;
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err)) << err;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			uint32 index = 0;
			if (doc->node(ids[i])->kind() != NodeNel || doc->node(ids[i])->params().Slots[0].Kind != TexMapMultiBitmap) continue;
			if (!maxBackend(doc)->storageIndex(ids[i], index)) continue;
			PIPELINE::MAX::BUILTIN::CBitmapTex *shown = delegateCopy(d, index, 0);
			if (shown && stale == NoNode && NLMISC::nlstricmp(pathOf(shown), doc->node(ids[i])->params().Slots[0].File) != 0)
				stale = ids[i];
			else if (multi == NoNode && stale != ids[i])
				multi = ids[i];
		}
	}
	ASSERT_NE(NoNode, multi);
	QString why;
	ASSERT_TRUE(doc->setParam(multi, CParamKey(textureParam(0), TexFieldMultiFile1), CParamValue::fromString("e1_notes_set1.tga"), 0, &why)) << why.toStdString();
	if (stale != NoNode)
		ASSERT_TRUE(doc->setParam(stale, CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString("R:\\graphics\\e1_test\\in_line.tga"), 0, &why))
		    << why.toStdString();
	expectSaveOk(doc);
	const QString notes = doc->saveNotes().join("\n");
	EXPECT_TRUE(notes.contains("3ds Max shows the previous image of ID 1 of the NeL Multi Bitmap until Get or a texture set is used")) << notes.toStdString();
	if (stale != NoNode)
		EXPECT_TRUE(notes.contains("for this slot, not the slot's file; it now shows")) << notes.toStdString();
	else
		std::cout << "note: no copy of the file holds another file than its slot" << std::endl;
	session.close(doc);
}

TEST_F(CUTMtledDocMaxSave, MultiBitmapNamesAndTheStoredText)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_CHARACTER, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	TNodeId id = NoNode;
	uint slot = 0;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		for (uint s = 0; s < NumTextureSlots && id == NoNode; ++s)
			if (doc->node(ids[i])->kind() == NodeNel && doc->node(ids[i])->params().Slots[s].Kind == TexMapMultiBitmap
			    && backend->paramWritable(ids[i], CParamKey(textureParam(s), TexFieldMultiFile1)))
			{
				id = ids[i];
				slot = s;
			}
	ASSERT_NE(NoNode, id) << "no NeL Multi Bitmap whose file names can be written";
	std::vector<CParamChange> changes;
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
		changes.push_back(CParamChange(CParamKey(textureParam(slot), (TTexField)(TexFieldMultiFile1 + k)), CParamValue::fromString("e3_set" + NLMISC::toString(k + 1) + ".tga")));
	QString error;
	ASSERT_TRUE(doc->setParams(id, changes, 0, QString(), &error)) << error.toStdString();
	expectSaveOk(doc);
	expectReloadEquals(doc);
	expectExportMatches(doc);

	// A name with a letter of the Windows-1252 code page: the file keeps these names as 8-bit text of that
	// code page, so the name is stored and reads back
	const CParamKey key(textureParam(slot), (TTexField)(TexFieldMultiFile1 + 1));
	const std::string name = "caf\xc3\xa9.tga";
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(name), 0, &error)) << error.toStdString();
	EXPECT_EQ(name, doc->node(id)->params().Slots[slot].MultiFiles[1]);
	EXPECT_FALSE(doc->undoStack()->undoText().contains("replaced")) << doc->undoStack()->undoText().toStdString();
	expectSaveOk(doc);
	for (int i = 0; i < doc->saveNotes().size(); ++i)
		EXPECT_FALSE(doc->saveNotes()[i].contains("is stored as")) << doc->saveNotes()[i].toStdString();
	expectReloadEquals(doc);

	// A letter that code page does not have is stored as '_': the value of the edit is the text as stored,
	// the undo step says that a character was replaced, and so does the save
	const std::string other = "\xc5\x82\xc3\xb3"
	                          "d\xc5\xba.tga";
	const std::string stored = "_\xc3\xb3"
	                           "d_.tga";
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(other), 0, &error)) << error.toStdString();
	EXPECT_EQ(stored, doc->node(id)->params().Slots[slot].MultiFiles[1]);
	EXPECT_TRUE(doc->undoStack()->undoText().contains("replaced")) << doc->undoStack()->undoText().toStdString();
	EXPECT_TRUE(backend->unwritableChanges(*doc).isEmpty());
	expectSaveOk(doc);
	bool told = false;
	for (int i = 0; i < doc->saveNotes().size(); ++i)
		told = told || (doc->saveNotes()[i].contains(doc->node(id)->name()) && doc->saveNotes()[i].contains(QString::fromUtf8(stored.c_str())));
	EXPECT_TRUE(told) << doc->saveNotes().join("\n").toStdString();
	expectReloadEquals(doc);
	// the text typed over: the next save has nothing to tell
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString("e3_plain.tga"), 0, &error)) << error.toStdString();
	expectSaveOk(doc);
	for (int i = 0; i < doc->saveNotes().size(); ++i)
		EXPECT_FALSE(doc->saveNotes()[i].contains("is stored as")) << doc->saveNotes()[i].toStdString();
	expectUndoAllGivesOriginal(doc, original);
}

// The path of a Bitmap holds every character; the file keeps it a second time as 8-bit text (the legacy file name),
// which follows the path where it held the same path, and where a character the code page cannot hold becomes '_':
// a save that writes such a path says so in its notes
TEST_F(CUTMtledDocMaxSave, ABitmapPathThe8BitCopyCannotHoldIsNoted)
{
	CSession session;
	ASSERT_TRUE(init(session));
	// a file with a NeL Material whose Bitmap keeps its path a second time
	const char *files[] = { SAVE_STATIC, SAVE_MULTI_SUB, SAVE_CHARACTER, SAVE_DERIVED, SAVE_WATERFALL, SAVE_WATER };
	const char *file = NULL;
	uint32 index = 0;
	uint slot = 0;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && !file; ++f)
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(m_Graphics + files[f], err, true)) << err;
		PIPELINE::MAX::SScriptClassDef def;
		ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*d.config(), def, err));
		PIPELINE::MAX::CSceneClassContainer *container = d.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount() && !file; ++i)
		{
			PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(container->getByStorageIndex(i));
			for (uint s = 0; mtl && s < NumTextureSlots && !file; ++s)
			{
				PIPELINE::MAX::BUILTIN::CBitmapTex *tex = dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(mtl->texture(def, s, err));
				std::string path, legacy;
				if (tex && tex->path(path, err) && tex->legacyFileName(legacy) && !legacy.empty() && NLMISC::nlstricmp(legacy, path) == 0)
				{
					file = files[f];
					index = i;
					slot = s;
				}
			}
		}
	}
	ASSERT_TRUE(file) << "none of the files has a Bitmap whose 8-bit copy of the path holds the path";
	std::cout << "the Bitmap of texture " << slot + 1 << " of object " << index << " of " << file << std::endl;
	std::string copy;
	CDocument *doc = openCopy(session, file, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	TNodeId id = NoNode;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
	{
		uint32 stored = 0;
		if (backend->storageIndex(ids[i], stored) && stored == index)
			id = ids[i];
	}
	ASSERT_NE(NoNode, id);
	const CParamKey key(textureParam(slot), TexFieldFile);
	QString error;
	ASSERT_TRUE(doc->canEditParam(id, key, &error)) << error.toStdString();
	// a path of the code page: stored twice as it is, nothing to say
	const std::string plain = "R:\\graphics\\probe_caf\xc3\xa9_texture.tga";
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(plain), 0, &error)) << error.toStdString();
	expectSaveOk(doc);
	for (const QString &note : doc->saveNotes())
		EXPECT_FALSE(note.contains("8-bit text")) << note.toStdString();
	// a Polish letter, which Windows-1252 does not have: the path keeps it, its 8-bit copy has '_' for it
	const std::string wide = "R:\\graphics\\probe_\xc5\x82_texture.tga";
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(wide), 0, &error)) << error.toStdString();
	EXPECT_EQ(wide, doc->node(id)->params().Slots[slot].File) << "the path itself keeps the letter";
	EXPECT_FALSE(doc->undoStack()->undoText().contains("replaced")) << "the value of the edit is the path in full";
	expectSaveOk(doc);
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err, path, legacy;
		ASSERT_TRUE(d.load(copy, err, true)) << err;
		PIPELINE::MAX::SScriptClassDef def;
		ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*d.config(), def, err));
		PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(mtl);
		PIPELINE::MAX::BUILTIN::CBitmapTex *tex = dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(mtl->texture(def, slot, err));
		ASSERT_TRUE(tex);
		ASSERT_TRUE(tex->path(path, err));
		EXPECT_EQ(wide, path);
		ASSERT_TRUE(tex->legacyFileName(legacy));
		EXPECT_EQ("R:\\graphics\\probe___texture.tga", legacy);
	}
	bool noted = false;
	for (const QString &note : doc->saveNotes())
		noted = noted || (note.contains("8-bit text") && note.contains("'_'") && note.contains(QString::fromUtf8(wide.c_str())));
	EXPECT_TRUE(noted) << doc->saveNotes().join(" | ").toStdString();
	expectReloadEquals(doc);
	session.close(doc);
}

// The notes of the characters an edit could not store go with the edits a revert drops: a later edit that gives the
// material the same text as it is stored has nothing replaced, and its save says nothing of it
TEST_F(CUTMtledDocMaxSave, TheNotesOfReplacedCharactersGoWithARevert)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_CHARACTER, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	TNodeId id = NoNode;
	uint slot = 0;
	std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		for (uint s = 0; s < NumTextureSlots && id == NoNode; ++s)
			if (doc->node(ids[i])->kind() == NodeNel && doc->node(ids[i])->params().Slots[s].Kind == TexMapMultiBitmap
			    && backend->paramWritable(ids[i], CParamKey(textureParam(s), TexFieldMultiFile1)))
			{
				id = ids[i];
				slot = s;
			}
	ASSERT_NE(NoNode, id) << "no NeL Multi Bitmap whose file names can be written";
	const QString name = doc->node(id)->name();
	const CParamKey key(textureParam(slot), (TTexField)(TexFieldMultiFile1 + 1));
	const std::string other = "\xc5\x82\xc3\xb3"
	                          "d\xc5\xba.tga";
	const std::string stored = "_\xc3\xb3"
	                           "d_.tga";
	QString error;
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(other), 0, &error)) << error.toStdString();
	EXPECT_EQ(stored, doc->node(id)->params().Slots[slot].MultiFiles[1]);
	EXPECT_TRUE(doc->undoStack()->undoText().contains("replaced")) << doc->undoStack()->undoText().toStdString();
	// the edits dropped
	ASSERT_TRUE(doc->revert(&error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	// (a revert loads the file again: the material by its name)
	id = NoNode;
	ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		if (doc->node(ids[i])->kind() == NodeNel && doc->node(ids[i])->name() == name && doc->node(ids[i])->params().Slots[slot].Kind == TexMapMultiBitmap)
			id = ids[i];
	ASSERT_NE(NoNode, id);
	// the same text typed as it would be stored: nothing was replaced, and the save has nothing to tell
	ASSERT_TRUE(doc->setParam(id, key, CParamValue::fromString(stored), 0, &error)) << error.toStdString();
	EXPECT_FALSE(doc->undoStack()->undoText().contains("replaced")) << doc->undoStack()->undoText().toStdString();
	expectSaveOk(doc);
	for (const QString &note : doc->saveNotes())
		EXPECT_FALSE(note.contains("is stored as")) << note.toStdString();
	session.close(doc);
}

/// A material of a .max file is bound by reference, not by its name: it may take the name another material has, or
/// that name in another letter case (sub-materials often share names), as the writer stores any name.
TEST_F(CUTMtledDocMaxSave, ANameAnotherMaterialHas)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATERFALL, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	TNodeId renamed = NoNode, other = NoNode;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && other == NoNode; ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		if (n->name().isEmpty())
			continue;
		if (renamed == NoNode && n->kind() == NodeNel && backend->nameWritable(ids[i]))
			renamed = ids[i];
		else if (renamed != NoNode && n->name() != doc->node(renamed)->name())
			other = ids[i];
	}
	ASSERT_NE(NoNode, renamed);
	ASSERT_NE(NoNode, other);
	const QString name = doc->node(other)->name();
	QString error;
	ASSERT_TRUE(doc->rename(renamed, name, &error)) << error.toStdString();
	EXPECT_EQ(name, doc->node(renamed)->name());
	const QString otherCase = name.toUpper() == name ? name.toLower() : name.toUpper();
	ASSERT_TRUE(doc->rename(renamed, otherCase, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild());
	expectSaveOk(doc);
	expectReloadEquals(doc);
}

// A Standard material is edited in place: its values are those the file stores; an edit of one shows in the material
// the view builds, in the saved file as the exporter builds it, and after a reload; the file keeps a Standard
// material; what a Standard material has not is refused with the way to it; every edit undone and saved gives the
// file back
TEST_F(CUTMtledDocMaxSave, StandardMaterialEditedInPlace)
{
	const char *files[] = { "sfx/meshtoparticle/beama.max", "sfx/meshtoparticle/nrgcircle.max", "stuff/fyros/decors/constructions/fy_cn_smokehouse.max",
		SAVE_STATIC, SAVE_MULTI_SUB };
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = nullptr;
	TNodeId id = NoNode;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && id == NoNode; ++f)
	{
		doc = openCopy(session, files[f], copy);
		ASSERT_TRUE(doc);
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
			if (doc->node(ids[i])->kind() == NodeStandard && doc->canEdit(ids[i]) && !doc->shapesUsing(ids[i]).empty())
				id = ids[i];
		if (id == NoNode)
			session.close(doc);
		else
			std::cout << "  " << files[f] << ": Standard material '" << toUtf8(doc->node(id)->name()) << "'" << std::endl;
	}
	ASSERT_NE(NoNode, id) << "none of the files has a Standard material on a shape that takes edits";
	EXPECT_TRUE(doc->capabilities().CanEditStandard);
	const std::vector<uint8> original = bytesOf(copy);
	const CMaterialParams before = doc->node(id)->params();
	EXPECT_EQ(MaterialOther, before.Kind);
	// the values of the document are those of the file, which the exporter's material is built from
	NL3D::CMaterial builtBefore;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, builtBefore));
	EXPECT_EQ(before.bTwoSided, builtBefore.getDoubleSided());
	EXPECT_NEAR(before.cDiffuse.R * 255.f, (float)builtBefore.getDiffuse().R, 1.f);
	EXPECT_NEAR(before.pOpacity * 255.f, (float)builtBefore.getDiffuse().A, 1.f);

	// refused: what only a NeL Material has, with the way to it
	QString error;
	EXPECT_FALSE(doc->canEditParam(id, CParamKey(P_bAlphaBlend), &error));
	EXPECT_TRUE(error.contains("make the material a NeL Material in 3ds Max")) << error.toStdString();
	EXPECT_FALSE(doc->setParam(id, CParamKey(P_bUnlighted), CParamValue::fromBool(true), 0, &error));
	EXPECT_FALSE(doc->convertStandard(id, &error));
	EXPECT_TRUE(error.contains("is made a NeL Material in 3ds Max")) << error.toStdString();

	// a color, a factor and a switch
	const CColorF diffuse(0.25f, 0.5f, 0.75f);
	ASSERT_TRUE(doc->canEditParam(id, CParamKey(P_cDiffuse), &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_cDiffuse), CParamValue::fromColor(diffuse), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_pOpacity), CParamValue::fromFloat(0.5f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!before.bTwoSided), 0, &error)) << error.toStdString();
	// the specular values, in the ranges 3ds Max has for a Standard material: a Specular Level above 100 percent is
	// one, which the control of a NeL Material does not take
	float lowest = 0.f, highest = 0.f;
	EXPECT_TRUE(doc->paramRange(id, CParamKey(P_pSpecularLevel), lowest, highest));
	EXPECT_NEAR(9.99f, highest, 0.0001f);
	EXPECT_TRUE(doc->paramRange(id, CParamKey(P_pGlossiness), lowest, highest));
	EXPECT_NEAR(1.f, highest, 0.0001f);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_pSpecularLevel), CParamValue::fromFloat(1.5f), 0, &error)) << error.toStdString();
	EXPECT_FALSE(doc->setParam(id, CParamKey(P_pSpecularLevel), CParamValue::fromFloat(12.f), 0, &error));
	EXPECT_TRUE(error.contains("outside 0 to 9.99")) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_pGlossiness), CParamValue::fromFloat(0.9f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_cSpecular), CParamValue::fromColor(CColorF(0.2f, 0.4f, 0.6f)), 0, &error)) << error.toStdString();
	// the self-illumination: by its color
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bUseSelfIllumColor), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_cSelfIllumColor), CParamValue::fromColor(CColorF(0.1f, 0.2f, 0.3f)), 0, &error)) << error.toStdString();
	// a preset of the NeL Material is no edit of a Standard material
	EXPECT_FALSE(doc->applyAlphaPreset(id, AlphaPresetBlend, &error));
	EXPECT_TRUE(error.contains("a setting of a NeL Material")) << error.toStdString();
	{
		// nor is any other way to a setting of a NeL Material: the stage presets, the shader, a kind of texmap, a file
		// of a texmap, a track; none of them is an undo step
		const int steps = doc->undoStack()->count();
		EXPECT_FALSE(doc->applyStagePreset(id, 1, &error));
		EXPECT_FALSE(doc->setShaderType(id, 2, &error));
		EXPECT_FALSE(doc->setTexMapKind(id, 1, TexMapBitmap, &error));
		EXPECT_FALSE(doc->setTexMapFile(id, 0, "another.tga", &error));
		CParamTrack track;
		track.Keys.resize(2);
		track.Keys[1].Time = 160;
		track.Keys[1].Value = 1.f;
		EXPECT_FALSE(doc->setTrack(id, 0, TexMatUOffset, track, 0, &error));
		std::vector<CParamChange> both;
		both.push_back(CParamChange(CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(0.3f, 0.3f, 0.3f))));
		both.push_back(CParamChange(CParamKey(P_bAlphaTest), CParamValue::fromBool(true)));
		EXPECT_FALSE(doc->setParams(id, both, 0, QString(), &error)) << "a step with one value a Standard material has not is refused as a whole";
		EXPECT_EQ(steps, doc->undoStack()->count());
	}
	// (this material has no Diffuse map: its fields have nothing to be written into; the Specular map itself is
	// never edited)
	EXPECT_FALSE(doc->canEditParam(id, CParamKey(textureParam(0), TexFieldUOffset), &error));
	EXPECT_TRUE(error.contains("holds no texmap")) << error.toStdString();
	EXPECT_FALSE(doc->canEditParam(id, CParamKey(textureParam(1), TexFieldUOffset), &error));
	EXPECT_TRUE(error.contains("only that there is one, switched on")) << error.toStdString();
	// and its name
	const QString oldName = doc->node(id)->name();
	const QString newName = oldName + " renamed";
	ASSERT_TRUE(doc->canRename(id, &error)) << error.toStdString();
	ASSERT_TRUE(doc->rename(id, newName, &error)) << error.toStdString();
	EXPECT_TRUE(doc->isDirty());
	EXPECT_TRUE(doc->rebuildPending()) << "the view's material is built by the exporter's path from the scene";
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	NL3D::CMaterial built;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
	EXPECT_EQ(!before.bTwoSided, built.getDoubleSided());
	EXPECT_NEAR(0.25f * 255.f, (float)built.getDiffuse().R, 1.f);
	EXPECT_NEAR(0.75f * 255.f, (float)built.getDiffuse().B, 1.f);
	EXPECT_NEAR(127.5f, (float)built.getDiffuse().A, 1.f);
	// the specular color times its level, the shininess from the glossiness, the emissive color
	EXPECT_NEAR(std::min(255.f, 0.4f * 1.5f * 255.f), (float)built.getSpecular().G, 1.5f);
	EXPECT_NEAR(std::pow(2.f, 0.9f * 10.f) * 4.f, built.getShininess(), 0.5f);
	EXPECT_NEAR(0.2f * 255.f, (float)built.getEmissive().G, 1.f);
	// undone and done again: the same material
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	doc->undoStack()->redo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	NL3D::CMaterial redone;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, redone));
	EXPECT_TRUE(materialBytes(built) == materialBytes(redone));
	EXPECT_TRUE(built.getAlphaTest()) << "an opacity below 99 % is alpha tested";
	// the shapes that show it have the material
	for (int shape : doc->shapesUsing(id))
	{
		const SDocShape &s = doc->shapes()[shape];
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(s.Shape.getPtr());
		for (size_t m = 0; mesh && m < s.Materials.size(); ++m)
			if (s.Materials[m] == id)
				EXPECT_TRUE(materialBytes(built) == materialBytes(mesh->getMaterial((uint)m))) << toUtf8(s.Name);
	}

	// saved: the file still holds a Standard material, with the values, and the exporter builds the same
	expectSaveOk(doc);
	expectReloadEquals(doc);
	EXPECT_EQ(NodeStandard, doc->node(id)->kind());
	expectExportMatches(doc);
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(copy, err)) << err;
		CMaxBackend *backend = maxBackend(doc);
		uint32 index = 0;
		ASSERT_TRUE(backend->storageIndex(id, index));
		const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(file.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(standard) << "the saved material is no Standard material any more";
		CMaterialParams stored;
		CMaxMaterialWriter::readStandardValues(standard, stored);
		EXPECT_NEAR(0.5f, stored.pOpacity, 0.0001f);
		EXPECT_NEAR(0.5f, stored.cDiffuse.G, 0.0001f);
		EXPECT_EQ(!before.bTwoSided, stored.bTwoSided);
		EXPECT_NEAR(1.5f, stored.pSpecularLevel, 0.0001f);
		EXPECT_NEAR(0.9f, stored.pGlossiness, 0.0001f);
		EXPECT_TRUE(stored.bUseSelfIllumColor);
		EXPECT_NEAR(0.3f, stored.cSelfIllumColor.B, 0.0001f);
		EXPECT_EQ(toUtf8(newName), standard->name());
		// what is no Standard material to edit in place, with the reason: an object of another class, and the
		// Standard material under a NeL Material
		CMaxMaterialWriter writer(file);
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		std::string reason;
		bool otherClass = false, underNel = false;
		for (uint32 i = 0; i < container->storageObjectCount() && !(otherClass && underNel); ++i)
		{
			if (PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(container->getByStorageIndex(i)))
			{
				if (!otherClass)
				{
					EXPECT_FALSE(writer.standardWritable(i, reason));
					EXPECT_NE(std::string::npos, reason.find("not of the Standard class")) << reason;
					otherClass = true;
				}
				uint32 under = 0;
				if (!underNel && nel->delegate() && container->findStorageIndex(nel->delegate(), under))
				{
					EXPECT_FALSE(writer.standardWritable(under, reason));
					EXPECT_NE(std::string::npos, reason.find("under the NeL Material")) << reason;
					EXPECT_FALSE(writer.standardValueWritable(under, P_cDiffuse, reason));
					underNel = true;
				}
			}
		}
		EXPECT_TRUE(otherClass && underNel) << "the file has no NeL Material to try the refusals on";

		// a value a controller drives (made here: the stored value marked as not a constant, which is how the file
		// stores an animated one): it takes no edit, the other values of the material do, and a read leaves it
		// to what the caller gave, the value the export uses
		EXPECT_TRUE(writer.standardValueWritable(index, P_cDiffuse, reason)) << reason;
		PIPELINE::MAX::BUILTIN::CParamBlock2::SParam *diffuse = const_cast<PIPELINE::MAX::BUILTIN::CParamBlock2::SParam *>(
		    PIPELINE::MAX::BUILTIN::CStdMat2::valueParamOf(standard, PIPELINE::MAX::BUILTIN::CStdMat2::Diffuse));
		ASSERT_TRUE(diffuse);
		diffuse->HasConstant = false;
		EXPECT_FALSE(writer.standardValueWritable(index, P_cDiffuse, reason));
		EXPECT_NE(std::string::npos, reason.find("controller drives it")) << reason;
		EXPECT_TRUE(writer.standardValueWritable(index, P_cSpecular, reason)) << reason;
		CMaterialParams driven;
		CMaxMaterialWriter::standardExportDefaults(driven);
		CMaxMaterialWriter::readStandardValues(standard, driven);
		EXPECT_NEAR(0.5f, driven.cDiffuse.R, 0.0001f) << "the grey the export uses for a diffuse color that is no constant";
		EXPECT_NEAR(0.4f, driven.cSpecular.G, 0.0001f);
		diffuse->HasConstant = true;

		// a part of the material that another object uses too (made here: another Standard material takes the first
		// reference of this one, its block of the extended parameters or its shader, as its own)
		PIPELINE::MAX::BUILTIN::CStdMat2 *other = NULL;
		for (uint32 i = 0; i < container->storageObjectCount() && !other; ++i)
			if (i != index)
				other = dynamic_cast<PIPELINE::MAX::BUILTIN::CStdMat2 *>(container->getByStorageIndex(i));
		std::vector<std::pair<PIPELINE::MAX::CSceneClass *, PIPELINE::MAX::CSceneClass *>> parts;
		standard->writtenObjects(parts);
		ASSERT_FALSE(parts.empty());
		if (other)
		{
			uint slot = 0;
			bool found = false;
			for (uint r = 0; r < standard->nbReferences() && !found; ++r)
				if (standard->getReference(r) == parts[0].first)
				{
					slot = r;
					found = true;
				}
			ASSERT_TRUE(found);
			ASSERT_LT(slot, other->nbReferences());
			PIPELINE::MAX::BUILTIN::CReferenceMaker *own = other->getReference(slot);
			other->setReference(slot, dynamic_cast<PIPELINE::MAX::BUILTIN::CReferenceMaker *>(parts[0].first));
			{
				CMaxMaterialWriter shared(file);
				EXPECT_FALSE(shared.standardWritable(index, reason));
				EXPECT_NE(std::string::npos, reason.find("a part of it is also used by")) << reason;
			}
			other->setReference(slot, own);
		}
		else
			std::cout << "the file has one Standard material only: the refusal of a shared part was not tried" << std::endl;
	}

	// every edit undone and saved: the file as it was
	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

namespace {

/// The file name the built material has for its first texture, empty without one
std::string firstTextureOf(const NL3D::CMaterial &material)
{
	NL3D::ITexture *texture = const_cast<NL3D::CMaterial &>(material).getTexture(0);
	if (const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(texture))
		return NLMISC::toLowerAscii(file->getFileName());
	return std::string();
}

// The texture coordinate a corner has in a shape with the placement and the crop of `after`, from the one it has
// with those of `before`: back through the V flip, the crop and the placement of `before` to the coordinate of the
// map channel, then the placement of `after`, its crop and the flip, as the mesh build does it (turns about U and V
// aside)
std::pair<float, float> placedUV(const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after, float u, float v)
{
	const NLMTL::CUVMatrix a = NLMTL::placementMatrix(before), b = NLMTL::placementMatrix(after);
	const double cropA[4] = { before.CropApply ? before.CropU : 0.0, before.CropApply ? before.CropV : 0.0, before.CropApply ? before.CropW : 1.0, before.CropApply ? before.CropH : 1.0 };
	const double cropB[4] = { after.CropApply ? after.CropU : 0.0, after.CropApply ? after.CropV : 0.0, after.CropApply ? after.CropW : 1.0, after.CropApply ? after.CropH : 1.0 };
	const double placedU = (u - cropA[0]) / cropA[2], placedV = 1.0 - (v - cropA[1]) / cropA[3];
	const double det = (double)a.m[0][0] * a.m[1][1] - (double)a.m[0][1] * a.m[1][0];
	const double x = placedU - a.m[3][0], y = placedV - a.m[3][1];
	const double storedU = (x * a.m[1][1] - y * a.m[1][0]) / det, storedV = (y * a.m[0][0] - x * a.m[0][1]) / det;
	const double newU = storedU * b.m[0][0] + storedV * b.m[1][0] + b.m[3][0], newV = storedU * b.m[0][1] + storedV * b.m[1][1] + b.m[3][1];
	return std::make_pair((float)(newU * cropB[2] + cropB[0]), (float)((1.0 - newV) * cropB[3] + cropB[1]));
}

// Every vertex of the shapes has, after an edit of a material's placement or crop, either the texture coordinates it
// had (a vertex of another material) or exactly those the edit gives it, applied once; and some vertex moved
void expectPlacedUVs(const std::map<std::string, std::vector<float>> &was, const std::map<std::string, std::vector<float>> &is,
    const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after)
{
	ASSERT_EQ(was.size(), is.size());
	// (a turn about U or V brings the third coordinate of the map channel in, which a shape does not keep)
	ASSERT_TRUE(before.UAngle == 0.f && before.VAngle == 0.f && after.UAngle == 0.f && after.VAngle == 0.f) << "the map is turned about U or V";
	size_t moved = 0;
	for (std::map<std::string, std::vector<float>>::const_iterator it = was.begin(); it != was.end(); ++it)
	{
		std::map<std::string, std::vector<float>>::const_iterator now = is.find(it->first);
		ASSERT_TRUE(now != is.end()) << it->first;
		ASSERT_EQ(it->second.size(), now->second.size()) << it->first << ": the edit changed the number of vertices";
		size_t wrong = 0;
		for (size_t k = 0; k + 1 < it->second.size(); k += 2)
		{
			const float u = it->second[k], v = it->second[k + 1], nu = now->second[k], nv = now->second[k + 1];
			const std::pair<float, float> want = placedUV(before, after, u, v);
			const float tolerance = 1e-4f * (1.f + std::max(std::abs(want.first), std::abs(want.second)));
			if (std::abs(nu - want.first) <= tolerance && std::abs(nv - want.second) <= tolerance)
				moved += (nu != u || nv != v) ? 1 : 0;
			else if (nu != u || nv != v)
			{
				if (wrong++ < 3)
					ADD_FAILURE() << it->first << ": the vertex with (" << u << ", " << v << ") has (" << nu << ", " << nv << "), not (" << want.first << ", "
					              << want.second << ")";
			}
		}
		EXPECT_EQ(wrong, 0u) << it->first;
	}
	EXPECT_GT(moved, 0u) << "no vertex has the texture coordinates the edit gives";
}

/// The texture coordinates of every vertex of a mesh shape (of its first level when it has several), channel after
/// channel; empty for a shape of another class
std::vector<float> shapeUVs(NL3D::IShape *shape)
{
	const NL3D::CVertexBuffer *vb = nullptr;
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		vb = &m->getVertexBuffer();
	else if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		vb = &m->getVertexBuffer();
	else if (NL3D::CMeshMultiLod *m = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
	{
		bool coarse = false;
		const NL3D::IMeshGeom *g = m->getNumSlotMesh() > 0 ? m->getSlotMesh(0, coarse) : nullptr;
		if (const NL3D::CMeshGeom *mg = dynamic_cast<const NL3D::CMeshGeom *>(g))
			vb = &mg->getVertexBuffer();
		else if (const NL3D::CMeshMRMGeom *mg = dynamic_cast<const NL3D::CMeshMRMGeom *>(g))
			vb = &mg->getVertexBuffer();
	}
	std::vector<float> uvs;
	if (!vb)
		return uvs;
	NL3D::CVertexBufferRead read;
	vb->lock(read);
	for (uint8 stage = 0; stage < NL3D::CVertexBuffer::MaxStage; ++stage)
	{
		if ((vb->getVertexFormat() & (NL3D::CVertexBuffer::TexCoord0Flag << stage)) == 0)
			continue;
		for (uint v = 0; v < vb->getNumVertices(); ++v)
		{
			const NLMISC::CUV *uv = read.getTexCoordPointer(v, stage);
			uvs.push_back(uv->U);
			uvs.push_back(uv->V);
		}
	}
	return uvs;
}

} // namespace

// The maps of a Standard material are edited in place: the Diffuse map is in texture slot 1 of its parameters as the
// file stores it (the authored path, the placement, the enable of the map slot), and its file, its placement and its
// enable are written into the Bitmap and the map slot; the enables of the Opacity and the Specular map are written
// alone; each shows in the material the export's path builds, in the saved file and after a reload, and every edit
// undone and saved gives the file back
TEST_F(CUTMtledDocMaxSave, StandardMapsEditedInPlace)
{
	// (most scenes of the graphics folder keep their Standard materials in the sample slots: these two have some on
	// their meshes, with a Diffuse map that is a Bitmap)
	const char *files[] = { SAVE_STANDARD_MAPS, "stuff/zorai/agents/actors/female/animation/anims/zo_hof_fus_course.max" };
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = nullptr;
	TNodeId id = NoNode;
	QString error;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && id == NoNode; ++f)
	{
		doc = openCopy(session, files[f], copy);
		ASSERT_TRUE(doc);
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (n->kind() == NodeStandard && doc->canEdit(ids[i]) && !doc->shapesUsing(ids[i]).empty() && n->params().Slots[0].Kind == TexMapBitmap
			    && n->params().Slots[0].Enabled && !n->params().OpacityMap.Present && doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldFile))
			    && doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldUTiling)))
				id = ids[i];
		}
		if (id == NoNode)
			session.close(doc);
		else
			std::cout << "  " << files[f] << ": Standard material '" << toUtf8(doc->node(id)->name()) << "'" << std::endl;
	}
	ASSERT_NE(NoNode, id) << "none of the files has a Standard material on a shape with a Diffuse Bitmap of its own and no Opacity map";
	const std::vector<uint8> original = bytesOf(copy);
	const CMaterialParams before = doc->node(id)->params();
	EXPECT_EQ(MaterialOther, before.Kind);
	// the Diffuse map of the document is the Bitmap as the file stores it: the path as authored, which the exporter's
	// material names by its file name
	NL3D::CMaterial builtBefore;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, builtBefore));
	const std::string authored = before.Slots[0].File;
	ASSERT_FALSE(authored.empty());
	EXPECT_EQ(NLMISC::toLowerAscii(NLMISC::CFile::getFilename(authored)), firstTextureOf(builtBefore));
	EXPECT_NE(std::string::npos, authored.find_first_of("\\/")) << "the document holds the file name of the built material, not the path the file stores: " << authored;

	// what is not written: a map put into a slot, taken out or replaced, and the Specular map itself
	EXPECT_FALSE(doc->setTexMapKind(id, 0, TexMapNone, &error));
	EXPECT_TRUE(error.contains("take it out or replace it")) << error.toStdString();
	EXPECT_FALSE(doc->setTexMapKind(id, 0, TexMapMultiBitmap, &error));
	if (before.Slots[1].Kind == TexMapNone)
	{
		EXPECT_FALSE(doc->canEditParam(id, CParamKey(enableSlotParam(1)), &error));
		EXPECT_TRUE(error.contains("Specular map slot holds no map")) << error.toStdString();
	}
	// (a slot without a map has nothing to switch)
	EXPECT_FALSE(doc->setParam(id, CParamKey(StandardOpacityMapEnabled), CParamValue::fromBool(!before.OpacityMap.Enabled), 0, &error));
	EXPECT_TRUE(error.contains("Opacity map slot holds no map")) << error.toStdString();

	// the Diffuse map switched off: the material has no texture
	ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(false), 0, &error)) << error.toStdString();
	// (the step is named after the map, not after the texture slot of a NeL Material the document holds it in)
	EXPECT_EQ(QString("Diffuse map"), doc->undoStack()->undoText());
	EXPECT_TRUE(doc->rebuildPending());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	NL3D::CMaterial built;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
	EXPECT_TRUE(firstTextureOf(built).empty());
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
	EXPECT_TRUE(materialBytes(builtBefore) == materialBytes(built)) << "the undo of the switch gives the material of before";

	// another file and another tiling for the Diffuse map
	const std::string::size_type cut = authored.find_last_of("\\/");
	const std::string other = authored.substr(0, cut + 1) + "mtled_other_diffuse.tga";
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString(other), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUTiling), CParamValue::fromFloat(before.Slots[0].UTiling + 1.f), 0, &error))
	    << error.toStdString();
	EXPECT_EQ(QString("U Tiling of the Diffuse map"), doc->undoStack()->undoText());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
	EXPECT_EQ("mtled_other_diffuse.tga", firstTextureOf(built));
	// the shapes that show it have the material
	for (int shape : doc->shapesUsing(id))
	{
		const SDocShape &s = doc->shapes()[shape];
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(s.Shape.getPtr());
		for (size_t m = 0; mesh && m < s.Materials.size(); ++m)
			if (s.Materials[m] == id)
				EXPECT_EQ("mtled_other_diffuse.tga", firstTextureOf(mesh->getMaterial((uint)m))) << toUtf8(s.Name);
	}

	// saved: the file holds the Bitmap with the file and the tiling, the map slots with their enables, and the
	// exporter builds the same from it
	expectSaveOk(doc);
	expectReloadEquals(doc);
	EXPECT_EQ(NodeStandard, doc->node(id)->kind());
	expectExportMatches(doc);
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(copy, err)) << err;
		CMaxBackend *backend = maxBackend(doc);
		uint32 index = 0;
		ASSERT_TRUE(backend->storageIndex(id, index));
		const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(file.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(standard) << "the saved material is no Standard material any more";
		CMaterialParams stored;
		CMaxMaterialWriter::readStandardMaps(standard, stored);
		EXPECT_EQ(other, stored.Slots[0].File);
		EXPECT_NEAR(before.Slots[0].UTiling + 1.f, stored.Slots[0].UTiling, 0.0001f);
		EXPECT_TRUE(stored.Slots[0].Enabled);
		EXPECT_FALSE(stored.OpacityMap.Present);
		EXPECT_EQ(before.OpacityMap.Enabled, stored.OpacityMap.Enabled);
		EXPECT_EQ(before.Slots[1].Enabled, stored.Slots[1].Enabled);
		// the map slots hold the maps they held
		bool enabledNow = false, enabledThen = false;
		PIPELINE::MAX::CSceneClass *now = nullptr, *then = nullptr;
		PIPELINE::MAX::CMaxDocument first;
		ASSERT_TRUE(first.loadImage(copy, original, err, true)) << err;
		const PIPELINE::MAX::BUILTIN::CStdMat2 *was = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(first.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(was);
		for (uint slot = 0; slot < PIPELINE::MAX::BUILTIN::CStdMat2::mapCountOf(standard); ++slot)
		{
			ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(standard, slot, enabledNow, now));
			ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(was, slot, enabledThen, then));
			uint32 a = 0, b = 0;
			EXPECT_EQ(now != nullptr, then != nullptr) << slot;
			if (now && then)
			{
				ASSERT_TRUE(file.scene()->container()->findStorageIndex(now, a));
				ASSERT_TRUE(first.scene()->container()->findStorageIndex(then, b));
				EXPECT_EQ(a, b) << "map slot " << slot;
			}
			EXPECT_EQ(enabledThen, enabledNow) << "map slot " << slot;
		}
	}

	// every edit undone and saved: the file as it was
	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

// The switch of the Opacity map of a Standard material: the export alpha tests the material when the Opacity map is on
// beside a Diffuse map that is exported, so the switch shows in the material the export's path builds; it is written
// into the enable of the map slot, and the map stays in its slot. (Of the 248,557 Standard materials of the graphics
// folder that are not under a NeL Material, 23 have an Opacity map, and none has a Specular map.)
TEST_F(CUTMtledDocMaxSave, StandardOpacityMapSwitchedInPlace)
{
	const char *files[] = { "stuff/tryker/vegetations/tr_tr_fleurcollier_a.max", "sfx/meshtoparticle/flymesh.max", "sfx/3dsmax_projects/varynx_shootimpact.max",
		"stuff/zorai/agents/actors/female/animation/anims/zo_hof_sit_init.max" };
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = nullptr;
	TNodeId id = NoNode;
	QString error;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && id == NoNode; ++f)
	{
		doc = openCopy(session, files[f], copy);
		if (!doc)
			continue;
		const std::vector<TNodeId> ids = doc->nodeIds();
		// (a material on a shape first; one of the sample slots else, which no shape shows)
		for (int pass = 0; pass < 2 && id == NoNode; ++pass)
			for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
			{
				const CMaterialNode *n = doc->node(ids[i]);
				if (n->kind() == NodeStandard && doc->canEdit(ids[i]) && n->params().OpacityMap.Present && (pass == 1 || !doc->shapesUsing(ids[i]).empty())
				    && doc->canEditParam(ids[i], CParamKey(StandardOpacityMapEnabled)))
					id = ids[i];
			}
		if (id == NoNode)
			session.close(doc);
		else
			std::cout << "  " << files[f] << ": Standard material '" << toUtf8(doc->node(id)->name()) << "', "
			          << (doc->shapesUsing(id).empty() ? "on no shape" : "on a shape") << ", Opacity map: " << doc->node(id)->params().OpacityMap.ClassName
			          << (doc->node(id)->params().OpacityMap.Enabled ? ", on" : ", off") << std::endl;
	}
	ASSERT_NE(NoNode, id) << "none of the files has a Standard material with an Opacity map whose switch is written";
	const std::vector<uint8> original = bytesOf(copy);
	const CMaterialParams before = doc->node(id)->params();
	NL3D::CMaterial builtBefore;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, builtBefore));
	// what the export makes of the material as it is: alpha tested by its opacity, or by the Opacity map beside a
	// Diffuse map that gives the texture
	const bool textured = !firstTextureOf(builtBefore).empty();
	const bool opaque = before.pOpacity >= 0.99f;
	EXPECT_EQ(!opaque || (textured && before.OpacityMap.Enabled), builtBefore.getAlphaTest());

	ASSERT_TRUE(doc->setParam(id, CParamKey(StandardOpacityMapEnabled), CParamValue::fromBool(!before.OpacityMap.Enabled), 0, &error)) << error.toStdString();
	EXPECT_EQ(QString("Opacity map"), doc->undoStack()->undoText());
	EXPECT_TRUE(doc->rebuildPending());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	NL3D::CMaterial built;
	ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
	EXPECT_EQ(!opaque || (textured && !before.OpacityMap.Enabled), built.getAlphaTest());
	if (opaque && textured)
		EXPECT_NE(builtBefore.getAlphaTest(), built.getAlphaTest()) << "the switch of the Opacity map is the alpha test of an opaque, textured material";

	expectSaveOk(doc);
	expectReloadEquals(doc);
	expectExportMatches(doc);
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(copy, err)) << err;
		CMaxBackend *backend = maxBackend(doc);
		uint32 index = 0;
		ASSERT_TRUE(backend->storageIndex(id, index));
		const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(file.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(standard);
		CMaterialParams stored;
		CMaxMaterialWriter::readStandardMaps(standard, stored);
		EXPECT_TRUE(stored.OpacityMap.Present);
		EXPECT_EQ(!before.OpacityMap.Enabled, stored.OpacityMap.Enabled);
		EXPECT_EQ(before.OpacityMap.ClassName, stored.OpacityMap.ClassName);
		EXPECT_EQ(before.OpacityMap.Name, stored.OpacityMap.Name);
		EXPECT_EQ(before.Slots[0].Enabled, stored.Slots[0].Enabled);
		EXPECT_EQ(before.Slots[0].File, stored.Slots[0].File);
	}
	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

// An edit of the placement or the crop of the Diffuse map of a Standard material builds the shapes that show the
// material again, and those of the view are the exporter's of the saved file, byte for byte, UVs included: after a U
// tiling, and after a crop. The export puts both into the UVs of the mesh (its Standard path writes no texture
// matrix): the placement of the map (pipeline_max_export_shape/mesh_build.cpp, NLMTL::placementMatrix), as the
// reference exporter plugin bakes it, then the crop. So the U tiling changes the UVs of the view and of the export
// alike.
TEST_F(CUTMtledDocMaxSave, StandardDiffuseEditsGiveTheExportersShapes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "stuff/tryker/vegetations/tr_tr_fleurcollier_a.max", copy);
	ASSERT_TRUE(doc);
	TNodeId id = NoNode;
	std::vector<int> shapes;
	for (TNodeId n : doc->nodeIds())
	{
		const CMaterialNode *m = doc->node(n);
		if (m->kind() != NodeStandard || !doc->canEdit(n) || m->params().Slots[0].Kind != TexMapBitmap || !m->params().Slots[0].Enabled
		    || !doc->canEditParam(n, CParamKey(textureParam(0), TexFieldUTiling)) || !doc->canEditParam(n, CParamKey(textureParam(0), TexFieldCropApply))
		    || !doc->canEditParam(n, CParamKey(textureParam(0), TexFieldCropW)))
			continue;
		// (a skinned shape is built rigid in the view: compared byte for byte are the others)
		for (int s : doc->shapesUsing(n))
			if (doc->shapes()[s].Shape && !doc->shapes()[s].Skinned && !shapeUVs(doc->shapes()[s].Shape).empty())
				shapes.push_back(s);
		if (!shapes.empty())
		{
			id = n;
			break;
		}
	}
	ASSERT_NE(NoNode, id) << "no Standard material with a Diffuse Bitmap whose tiling and crop take edits on a mesh that is not skinned";
	std::cout << "  Standard material '" << toUtf8(doc->node(id)->name()) << "' on " << shapes.size() << " shape(s)" << std::endl;
	const std::vector<uint8> original = bytesOf(copy);
	// the view's shapes of the material, by the name of their files, and their UVs
	const auto viewShapes = [&](std::map<std::string, std::string> &bytes, std::map<std::string, std::vector<float>> &uvs) {
		bytes.clear();
		uvs.clear();
		for (int s : shapes)
		{
			const SDocShape &shape = doc->shapes()[s];
			const std::string name = NLMISC::toLowerAscii(toUtf8(shape.Name)) + ".shape";
			bytes[name] = shapeBytes(shape.Shape);
			uvs[name] = shapeUVs(shape.Shape);
		}
	};
	// saved and exported: the exporter's shapes are the view's
	const auto expectExportIsView = [&](const char *edit) {
		SCOPED_TRACE(edit);
		std::map<std::string, std::string> bytes;
		std::map<std::string, std::vector<float>> uvs;
		viewShapes(bytes, uvs);
		expectSaveOk(doc);
		SExport ex;
		ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", true, ex)) << ex.Output.toStdString();
		for (std::map<std::string, std::string>::const_iterator it = bytes.begin(); it != bytes.end(); ++it)
		{
			std::map<std::string, std::string>::const_iterator exported = ex.Shapes.find(it->first);
			ASSERT_TRUE(exported != ex.Shapes.end()) << it->first << " is not exported";
			NLMISC::CSmartPtr<NL3D::IShape> shape = loadShape(exported->second);
			ASSERT_TRUE(shape) << it->first;
			EXPECT_TRUE(shapeUVs(shape) == uvs[it->first]) << it->first << ": the exporter's UVs are not the view's";
			// (the exporter writes the stream versions of the game's older readers: read, and written as this process
			// writes)
			EXPECT_TRUE(shapeBytes(shape) == it->second) << it->first << ": the exporter's shape of the saved file is not the one the view built";
		}
	};
	std::map<std::string, std::string> loadedBytes;
	std::map<std::string, std::vector<float>> loadedUVs;
	viewShapes(loadedBytes, loadedUVs);

	QString error;
	const CTextureSlot diffuse = doc->node(id)->params().Slots[0];
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUTiling), CParamValue::fromFloat(diffuse.UTiling * 2.f + 1.f), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	std::map<std::string, std::string> tiledBytes;
	std::map<std::string, std::vector<float>> tiledUVs;
	viewShapes(tiledBytes, tiledUVs);
	EXPECT_TRUE(tiledUVs != loadedUVs) << "the view's shapes have the UVs of the load after the U tiling: the placement is not in them";
	// ... and they are the UVs of the load with the tiling about the middle of the map, once
	CTextureSlot tiled = diffuse;
	tiled.UTiling = diffuse.UTiling * 2.f + 1.f;
	expectPlacedUVs(loadedUVs, tiledUVs, diffuse, tiled);
	expectExportIsView("U tiling");

	// the crop: the UVs of the shapes are cut to it
	if (!diffuse.CropApply)
		ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldCropApply), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldCropW), CParamValue::fromFloat(diffuse.CropW == 0.5f ? 0.25f : 0.5f), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	std::map<std::string, std::string> croppedBytes;
	std::map<std::string, std::vector<float>> croppedUVs;
	viewShapes(croppedBytes, croppedUVs);
	EXPECT_TRUE(croppedUVs != tiledUVs) << "the view's shapes have the UVs from before the crop";
	// ... the crop cuts the placed coordinates: it comes after the placement
	CTextureSlot cropped = tiled;
	cropped.CropApply = true;
	cropped.CropW = diffuse.CropW == 0.5f ? 0.25f : 0.5f;
	expectPlacedUVs(tiledUVs, croppedUVs, tiled, cropped);
	expectExportIsView("crop");

	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

// The same for a NeL Material that does not export its texture matrix: the placement of the map of a texture slot is in
// the UVs of the mesh, so an edit of its offset builds the shapes of the material again, and those of the view are the
// exporter's of the saved file, byte for byte; with Export texture matrix the placement is the matrix of the material
// and the UVs stay
TEST_F(CUTMtledDocMaxSave, NelMaterialPlacementEditsGiveTheExportersShapes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "stuff/tryker/vegetations/tr_tr_fleurcollier_a.max", copy);
	ASSERT_TRUE(doc);
	const char *others[] = { "stuff/fyros/decors/constructions/fy_acc_table_b.max", "stuff/tryker/decors/constructions/lod/tr_panneau.max" };
	TNodeId id = NoNode;
	std::vector<int> shapes;
	for (size_t file = 0; file <= sizeof(others) / sizeof(others[0]) && id == NoNode; ++file)
	{
		if (file > 0)
		{
			session.close(doc);
			doc = openCopy(session, others[file - 1], copy);
			ASSERT_TRUE(doc);
		}
		for (TNodeId n : doc->nodeIds())
		{
			const CMaterialNode *m = doc->node(n);
			if (m->kind() != NodeNel || !doc->canEdit(n) || m->params().bExportTextureMatrix || m->params().Slots[0].Kind != TexMapBitmap
			    || !m->params().Slots[0].Enabled || m->params().Slots[0].TexGen || !doc->canEditParam(n, CParamKey(textureParam(0), TexFieldUOffset))
			    || !doc->canEditParam(n, CParamKey(P_bExportTextureMatrix)))
				continue;
			shapes.clear();
			for (int s : doc->shapesUsing(n))
				if (doc->shapes()[s].Shape && !doc->shapes()[s].Skinned && !shapeUVs(doc->shapes()[s].Shape).empty())
					shapes.push_back(s);
			if (!shapes.empty())
			{
				id = n;
				break;
			}
		}
	}
	ASSERT_NE(NoNode, id) << "no NeL Material with a bitmap in its first slot whose offset takes an edit on a mesh that is not skinned";
	std::cout << "  NeL Material '" << toUtf8(doc->node(id)->name()) << "' on " << shapes.size() << " shape(s) of " << copy << std::endl;
	const auto viewUVs = [&]() {
		std::map<std::string, std::vector<float>> uvs;
		for (int s : shapes)
			uvs[NLMISC::toLowerAscii(toUtf8(doc->shapes()[s].Name)) + ".shape"] = shapeUVs(doc->shapes()[s].Shape);
		return uvs;
	};
	const std::map<std::string, std::vector<float>> loadedUVs = viewUVs();
	QString error;
	const CTextureSlot slot = doc->node(id)->params().Slots[0];
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUOffset), CParamValue::fromFloat(slot.UOffset + 0.25f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const std::map<std::string, std::vector<float>> movedUVs = viewUVs();
	EXPECT_TRUE(movedUVs != loadedUVs) << "the view's shapes have the UVs of the load after the U offset: the placement is not in them";
	// ... and they are the UVs of the load with the offset taken off, once
	CTextureSlot moved = slot;
	moved.UOffset = slot.UOffset + 0.25f;
	expectPlacedUVs(loadedUVs, movedUVs, slot, moved);
	// saved and exported: the exporter's shapes are the view's
	std::map<std::string, std::string> bytes;
	for (int s : shapes)
		bytes[NLMISC::toLowerAscii(toUtf8(doc->shapes()[s].Name)) + ".shape"] = shapeBytes(doc->shapes()[s].Shape);
	expectSaveOk(doc);
	SExport ex;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export_nel/", true, ex)) << ex.Output.toStdString();
	for (std::map<std::string, std::string>::const_iterator it = bytes.begin(); it != bytes.end(); ++it)
	{
		std::map<std::string, std::string>::const_iterator exported = ex.Shapes.find(it->first);
		ASSERT_TRUE(exported != ex.Shapes.end()) << it->first << " is not exported";
		NLMISC::CSmartPtr<NL3D::IShape> shape = loadShape(exported->second);
		ASSERT_TRUE(shape) << it->first;
		EXPECT_TRUE(shapeUVs(shape) == movedUVs.find(it->first)->second) << it->first << ": the exporter's UVs are not the view's";
		EXPECT_TRUE(shapeBytes(shape) == it->second) << it->first << ": the exporter's shape of the saved file is not the one the view built";
	}
	// the texture matrix exported: the placement leaves the UVs, which are those of the map channel again
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const std::map<std::string, std::vector<float>> matrixUVs = viewUVs();
	EXPECT_TRUE(matrixUVs != movedUVs) << "the UVs still carry the placement although the material exports it as its texture matrix";
	// ... they are the coordinates of the map channel with the crop alone, and the placement is the texture matrix of
	// the first stage of the built material: there once, not in both
	CTextureSlot unplaced = moved;
	unplaced.UOffset = unplaced.VOffset = 0.f;
	unplaced.UTiling = unplaced.VTiling = 1.f;
	unplaced.UAngle = unplaced.VAngle = unplaced.WAngle = 0.f;
	expectPlacedUVs(movedUVs, matrixUVs, moved, unplaced);
	uint matrices = 0;
	for (int s : shapes)
	{
		const SDocShape &shape = doc->shapes()[s];
		const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>(&*shape.Shape);
		ASSERT_TRUE(mesh);
		for (size_t m = 0; m < shape.Materials.size() && m < mesh->getNbMaterial(); ++m)
		{
			if (shape.Materials[m] != id)
				continue;
			ASSERT_TRUE(mesh->getMaterial((uint)m).isUserTexMatEnabled(0));
			float has[16], want[16];
			mesh->getMaterial((uint)m).getUserTexMat(0).get(has);
			NLMTL::uvMatrixToNel(NLMTL::placementMatrix(moved)).get(want);
			for (uint k = 0; k < 16; ++k)
				EXPECT_FLOAT_EQ(has[k], want[k]) << "entry " << k << " of the texture matrix";
			++matrices;
		}
	}
	EXPECT_GT(matrices, 0u);
	session.close(doc);
}

// The material of a sample: on a sphere with the plain coordinates of a map channel it shows a map as the meshes of
// the file do, which carry the placement and the crop in their coordinates where the material does not export its
// texture matrix
TEST_F(CUTMtledDocMaxSave, TheSampleOfAMaterialCarriesWhatTheMeshesCarry)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, "stuff/tryker/decors/constructions/tr_barge.max", copy);
	ASSERT_TRUE(doc);
	const auto matrixOf = [](const NL3D::CMaterial &m, std::vector<float> &out) {
		out.assign(16, 0.f);
		if (!m.isUserTexMatEnabled(0))
			return false;
		m.getUserTexMat(0).get(out.data());
		return true;
	};
	uint placedSeen = 0, plainSeen = 0;
	TNodeId placedId = NoNode;
	for (TNodeId n : doc->nodeIds())
	{
		const CMaterialNode *m = doc->node(n);
		if (m->kind() != NodeNel || m->params().bExportTextureMatrix || !m->params().Slots[0].Enabled || m->params().Slots[0].Kind != TexMapBitmap
		    || m->params().Slots[0].TexGen)
			continue;
		const CTextureSlot &slot = m->params().Slots[0];
		const bool placed = !(placementMatrix(slot) == CUVMatrix::identity()) || slot.CropApply;
		NL3D::CMaterial view, sample;
		QString error;
		ASSERT_TRUE(doc->buildMaterial(n, TexturesAsExported, view, &error)) << error.toStdString();
		ASSERT_TRUE(doc->buildSampleMaterial(n, TexturesAsExported, sample, &error)) << error.toStdString();
		std::vector<float> has, want(16);
		// the material of the view has no texture matrix: its meshes carry the placement
		EXPECT_FALSE(matrixOf(view, has)) << toUtf8(m->name());
		if (!placed)
		{
			EXPECT_FALSE(matrixOf(sample, has)) << toUtf8(m->name());
			++plainSeen;
			continue;
		}
		ASSERT_TRUE(matrixOf(sample, has)) << toUtf8(m->name());
		SMaterialDesc entry;
		entry.UVMatrix = placementMatrix(slot);
		if (slot.CropApply)
		{
			entry.CropU = slot.CropU;
			entry.CropV = slot.CropV;
			entry.CropW = slot.CropW;
			entry.CropH = slot.CropH;
		}
		meshSideMatrix(entry, true, true).get(want.data());
		EXPECT_TRUE(has == want) << toUtf8(m->name());
		if (placedSeen++ == 0 && !slot.CropApply && doc->canEditParam(n, CParamKey(P_bExportTextureMatrix)))
			placedId = n;
	}
	EXPECT_GT(placedSeen, 3u) << "the file has placed maps on several materials";
	EXPECT_GT(plainSeen, 0u);
	// with Export texture matrix the material has the placement as its texture matrix, and the sample is that material
	ASSERT_NE(NoNode, placedId);
	NL3D::CMaterial before;
	QString error;
	ASSERT_TRUE(doc->buildSampleMaterial(placedId, TexturesAsExported, before, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(placedId, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	NL3D::CMaterial view, sample;
	ASSERT_TRUE(doc->buildMaterial(placedId, TexturesAsExported, view, &error)) << error.toStdString();
	ASSERT_TRUE(doc->buildSampleMaterial(placedId, TexturesAsExported, sample, &error)) << error.toStdString();
	std::vector<float> a, b, c;
	ASSERT_TRUE(matrixOf(view, a));
	ASSERT_TRUE(matrixOf(sample, b));
	ASSERT_TRUE(matrixOf(before, c));
	EXPECT_TRUE(a == b) << "the placement is on the sample twice, or not at all";
	// ... and it is the look the sample had: the same matrix, whichever of the two places holds the placement
	for (uint k = 0; k < 16; ++k)
		EXPECT_FLOAT_EQ(b[k], c[k]) << k;
	session.close(doc);
}

// What the shape exporter says of a placement it does not export as the file has it: a warning per map with the
// file, the material, the texture slot, the map and what is exported instead, once per map and file, as the converter
// says it; a note in place of the warning where it leaves a setting out as the reference exporter plugin does
TEST_F(CUTMtledDocMaxSave, TheExporterSaysPerMapWhatItLeavesOutOfAPlacement)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	// the converter of the same build, beside the shape exporter
	QString converter, why;
	ASSERT_TRUE(findExportTool("pipeline_max_export_gltf", converter, why)) << why.toStdString();
	const auto convert = [&](const std::string &file) {
		const std::string out = m_Scratch.dir() + "convert_said/";
		NLUTPIPELINE::removeTree(out);
		NLMISC::CFile::createDirectoryTree(out);
		QStringList args;
		args << "--db" << QString::fromStdString(graphics.substr(0, graphics.size() - 1)) << QString::fromStdString(file) << QString::fromStdString(out);
		QString output;
		EXPECT_EQ(0, runProgram(converter, args, &output, 900000)) << output.toStdString();
		NLUTPIPELINE::removeTree(out);
		return output;
	};
	// the second texture on the map channel of the first, with a tiling of its own: the node stores the coordinates once.
	// Both nodes of the material route it so: said once, with the first
	{
		const std::string file = graphics + "sfx/meshtoparticle/beama.max";
		SExport ex;
		ASSERT_TRUE(runExporter(file, m_Scratch.dir() + "export_said/", true, ex)) << ex.Output.toStdString();
		std::string said = "WARNING: material 'Material #25' in " + file + ", on node 'BeamA01': texture slot 2 'Map #25' (noisea.png): ";
		said += "it has the map channel of an earlier texture (map channel 1), so the mesh stores those texture coordinates once, with the placement ";
		said += "and crop of that texture; its own placement (offset 0 0, tiling 0.5 1.7, angles 0 0 0) and crop are not exported.";
		EXPECT_TRUE(ex.Output.contains(QString::fromStdString(said))) << ex.Output.toStdString();
		const QString map = "texture slot 2 'Map #25' (noisea.png): it has the map channel of an earlier texture";
		EXPECT_EQ(1, ex.Output.count(map)) << ex.Output.toStdString();
		EXPECT_EQ(1, convert(file).count(map));
	}
	// an Environ map on other axes: exported as a map of its map channel, as the reference exporter plugin exports it,
	// so a note; each of the two maps once, although each material is built for several nodes
	{
		const std::string file = graphics + "stuff/fyros/agents/actors/female/fy_hof_armor01.max";
		SExport ex;
		ASSERT_TRUE(runExporter(file, m_Scratch.dir() + "export_said/", true, ex)) << ex.Output.toStdString();
		std::string said = "NOTE: material 'Material #27' in " + file + ": texture slot 1 'Map #3' (fy_hof_armor01_dos_c1.png): its placement stores ";
		said += "UVW axes WU, Environ mapping (screen), which is not exported, as in the shapes written by the reference exporter plugin: in the texture ";
		said += "coordinates of the mesh the map is on its map channel with its offset, its tiling and its angles alone (offset 0 0, tiling 1 1, angles 0 0 0)";
		EXPECT_TRUE(ex.Output.contains(QString::fromStdString(said))) << ex.Output.toStdString();
		EXPECT_FALSE(ex.Output.contains("WARNING: material")) << ex.Output.toStdString();
		const QString converted = convert(file);
		for (const char *map : { "'Material #27' in ", "'Material #43' in " })
		{
			EXPECT_EQ(1, ex.Output.count(QString("NOTE: material ") + map)) << map << " in the export: " << ex.Output.toStdString();
			EXPECT_EQ(1, converted.count(QString("NOTE: material ") + map)) << map << " in the conversion: " << converted.toStdString();
		}
	}
	// a file with placed maps and nothing of this kind says nothing of a placement
	{
		SExport ex;
		ASSERT_TRUE(runExporter(graphics + "stuff/tryker/decors/constructions/tr_barge.max", m_Scratch.dir() + "export_said/", true, ex)) << ex.Output.toStdString();
		EXPECT_FALSE(ex.Output.contains("placement")) << ex.Output.toStdString();
	}
}

// In the editor the same split: a setting left out as the reference exporter plugin leaves it out is information of
// the material, which gives it no mark in the Materials panel; an animated coordinate baked at frame 0 is a warning of
// the material, with the mark
TEST_F(CUTMtledDocMaxSave, ANoteOfTheExportIsInformationOfTheMaterialAWarningAProblem)
{
	CSession session;
	ASSERT_TRUE(init(session));
	// the build problems of a material of the document after it is built, by its name
	const auto buildProblems = [](CDocument *doc, const QString &name, std::vector<SProblem> &out) {
		out.clear();
		for (TNodeId n : doc->nodeIds())
		{
			if (doc->node(n)->name() != name)
				continue;
			NL3D::CMaterial built;
			QString error;
			EXPECT_TRUE(doc->buildMaterial(n, TexturesAsExported, built, &error)) << error.toStdString();
			for (const SProblem &p : doc->node(n)->problems())
				if (p.Source == ProblemBuild)
					out.push_back(p);
			return true;
		}
		return false;
	};
	std::vector<SProblem> problems;
	std::string copy;
	// an Environ map on other axes, exported on its map channel as the reference exporter plugin exports it: a note
	{
		CDocument *doc = openCopy(session, "stuff/fyros/agents/actors/female/fy_hof_armor01.max", copy);
		ASSERT_TRUE(doc);
		ASSERT_TRUE(buildProblems(doc, "Material #27", problems));
		ASSERT_EQ(1u, problems.size());
		EXPECT_EQ(SeverityInfo, problems[0].Severity);
		EXPECT_TRUE(problems[0].Text.startsWith("texture slot 1 'Map #3' (fy_hof_armor01_dos_c1.png): its placement stores UVW axes WU, Environ mapping (screen)"))
		    << problems[0].Text.toStdString();
		session.close(doc);
	}
	// a V offset a Bezier Float controller drives, on a material that does not export its texture matrix: a warning
	{
		CDocument *doc = openCopy(session, "sfx/meshtoparticle/flashmask.max", copy);
		ASSERT_TRUE(doc);
		ASSERT_TRUE(buildProblems(doc, "Material #25", problems));
		ASSERT_FALSE(problems.empty());
		for (const SProblem &p : problems)
		{
			EXPECT_EQ(SeverityWarning, p.Severity) << p.Text.toStdString();
			EXPECT_NE(-1, p.Text.indexOf("is animated in the file and the material does not export its texture matrix")) << p.Text.toStdString();
		}
		session.close(doc);
	}
}

// The Diffuse map of a Standard material whose texmap another map slot of the material shows too: an edit of the
// Diffuse map changes that map with it. Where the document holds what that map shows, the edit is refused with that
// reason before it is made, not by the save: the Specular map (its texmap as a whole), the Opacity map (its name).
// No Standard material of the graphics folder shares its Diffuse map so: the file is made from one whose Opacity map
// is a map of its own. (Of the Specular map no such file is made: in the Standard materials with a Diffuse Bitmap
// that are not under a NeL Material, of the first 3,000 files of the folder by name, the Specular map slot stores
// nothing a map put there needs.)
TEST_F(CUTMtledDocMaxSave, StandardDiffuseSharedWithTheOpacityMap)
{
	const std::string copy = m_Scratch.dir() + "files/shared_diffuse.max";
	ASSERT_TRUE(copyTo(m_Graphics + "stuff/tryker/vegetations/tr_tr_fleurcollier_a.max", copy));
	uint32 index = 0;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(copy, err)) << err;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		PIPELINE::MAX::BUILTIN::CStdMat2 *standard = nullptr;
		PIPELINE::MAX::CSceneClass *diffuse = nullptr;
		for (uint32 i = 0; i < container->storageObjectCount() && !standard; ++i)
		{
			PIPELINE::MAX::BUILTIN::CStdMat2 *s = dynamic_cast<PIPELINE::MAX::BUILTIN::CStdMat2 *>(container->getByStorageIndex(i));
			bool on = false;
			PIPELINE::MAX::CSceneClass *opacity = nullptr;
			if (!s || !PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(s, PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse, on, diffuse) || !diffuse
			    || !dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(diffuse) || !PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(s, PIPELINE::MAX::BUILTIN::CStdMat2::MapOpacity, on, opacity)
			    || !opacity || opacity == diffuse)
				continue;
			standard = s;
			index = i;
		}
		ASSERT_TRUE(standard) << "no Standard material with a Diffuse Bitmap and an Opacity map of its own";
		ASSERT_TRUE(standard->setMap(PIPELINE::MAX::BUILTIN::CStdMat2::MapOpacity, diffuse, true, err)) << err;
		PIPELINE::MAX::CMaxDocument::SSaveOptions options;
		options.KeepBackup = false;
		ASSERT_TRUE(file.save(err, options)) << err;
	}
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId id = (TNodeId)index + 1;
	ASSERT_TRUE(doc->node(id) && doc->node(id)->kind() == NodeStandard && doc->canEdit(id));
	const std::vector<uint8> original = bytesOf(copy);
	const CTextureSlot diffuse = doc->node(id)->params().Slots[0];
	EXPECT_EQ(diffuse.Name, doc->node(id)->params().OpacityMap.Name);
	QString error;
	// the name: the page shows the name of the Opacity map
	EXPECT_FALSE(doc->canEditParam(id, CParamKey(textureParam(0), TexFieldName), &error));
	EXPECT_TRUE(error.contains("the Opacity map shows the same map as the Diffuse map")) << error.toStdString();
	EXPECT_FALSE(doc->setParam(id, CParamKey(textureParam(0), TexFieldName), CParamValue::fromString(diffuse.Name + " renamed"), 0, &error));
	// another file: the Opacity map shows it too, which the export does not read of it; the save reads the material back
	const std::string::size_type cut = diffuse.File.find_last_of("\\/");
	const std::string other = diffuse.File.substr(0, cut + 1) + "mtled_shared_diffuse.tga";
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString(other), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_pGlossiness), CParamValue::fromFloat(doc->node(id)->params().pGlossiness == 0.5f ? 0.25f : 0.5f), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << "the view builds the material again after the edit of the shared map: " << error.toStdString();
	expectSaveOk(doc);
	expectReloadEquals(doc);
	expectUndoAllGivesOriginal(doc, original);
	session.close(doc);
}

// Writes the files a probe of the modelling program opens (max_probes, the written-file batches): a Standard material
// edited in place, and a NeL Material whose basic values were edited, which the save mirrors into the Standard
// material under it. Disabled: run with MTLED_PROBE_OUT naming the folder that takes them.
TEST_F(CUTMtledDocMaxSave, DISABLED_WrittenFilesForTheProbe)
{
	const char *out = getenv("MTLED_PROBE_OUT");
	if (!out || !*out)
		GTEST_SKIP() << "MTLED_PROBE_OUT is not set";
	const std::string folder = NLMISC::CPath::standardizePath(out, true);
	const CColorF color(0.25f, 0.5f, 0.75f);
	struct SCase
	{
		const char *File;
		TNodeKind Kind;
		const char *Name;
	};
	const SCase cases[] = { { "stuff/fyros/decors/constructions/fy_cn_smokehouse.max", NodeStandard, "standard_in_place.max" },
		{ SAVE_STATIC, NodeNel, "nel_values_mirrored.max" } };
	for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, cases[c].File, copy);
		ASSERT_TRUE(doc);
		TNodeId id = NoNode;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
			if (doc->node(ids[i])->kind() == cases[c].Kind && doc->canEditParam(ids[i], CParamKey(P_cDiffuse)) && !doc->shapesUsing(ids[i]).empty())
				id = ids[i];
		ASSERT_NE(NoNode, id) << cases[c].File;
		const CMaterialParams before = doc->node(id)->params();
		QString error;
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_cDiffuse), CParamValue::fromColor(color), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_pOpacity), CParamValue::fromFloat(0.5f), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!before.bTwoSided), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_pSpecularLevel), CParamValue::fromFloat(0.4f), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		expectSaveOk(doc);
		ASSERT_TRUE(copyTo(copy, folder + cases[c].Name)) << folder;
		std::cout << "  " << cases[c].Name << ": material '" << toUtf8(doc->node(id)->name()) << "' of " << cases[c].File << ", Diffuse 64 128 191, Opacity 50, 2-Sided "
		          << (before.bTwoSided ? "off" : "on") << ", Specular Level 40" << std::endl;
		session.close(doc);
	}
}

// Writes the files of the probe batch of the maps of a Standard material edited in place (max_probes, the third
// written-file batch): the Diffuse map switched off, the Diffuse map with another file and another tiling, and an
// Opacity map switched off. Disabled: run with MTLED_PROBE_OUT naming the folder that takes them.
TEST_F(CUTMtledDocMaxSave, DISABLED_WrittenMapFilesForTheProbe)
{
	const char *out = getenv("MTLED_PROBE_OUT");
	if (!out || !*out)
		GTEST_SKIP() << "MTLED_PROBE_OUT is not set";
	const std::string folder = NLMISC::CPath::standardizePath(out, true);
	struct SCase
	{
		const char *File;
		const char *Name;
		// 0: the Diffuse map switched off; 1: its file and U tiling; 2: the Opacity map switched off
		int What;
	};
	const SCase cases[] = { { SAVE_STANDARD_MAPS, "standard_diffuse_off.max", 0 }, { SAVE_STANDARD_MAPS, "standard_diffuse_file.max", 1 },
		{ "stuff/tryker/vegetations/tr_tr_fleurcollier_a.max", "standard_opacity_off.max", 2 } };
	for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, cases[c].File, copy);
		ASSERT_TRUE(doc);
		TNodeId id = NoNode;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (n->kind() != NodeStandard || !doc->canEdit(ids[i]) || doc->shapesUsing(ids[i]).empty())
				continue;
			const CMaterialParams &p = n->params();
			if (cases[c].What == 2 ? (p.OpacityMap.Present && p.OpacityMap.Enabled && doc->canEditParam(ids[i], CParamKey(StandardOpacityMapEnabled)))
			                       : (p.Slots[0].Kind == TexMapBitmap && p.Slots[0].Enabled && doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldFile))))
				id = ids[i];
		}
		ASSERT_NE(NoNode, id) << cases[c].File;
		const CMaterialParams before = doc->node(id)->params();
		QString error;
		std::string what;
		if (cases[c].What == 0)
		{
			ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(false), 0, &error)) << error.toStdString();
			what = "Diffuse map switched off (was on; its Bitmap '" + before.Slots[0].Name + "' stays in the slot)";
		}
		else if (cases[c].What == 1)
		{
			const std::string::size_type cut = before.Slots[0].File.find_last_of("\\/");
			const std::string other = before.Slots[0].File.substr(0, cut + 1) + "mtled_probe_other.tga";
			ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString(other), 0, &error)) << error.toStdString();
			ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUTiling), CParamValue::fromFloat(2.5f), 0, &error)) << error.toStdString();
			what = "Diffuse map: file '" + other + "' (was '" + before.Slots[0].File + "'), U tiling 2.5 (was " + NLMISC::toString(before.Slots[0].UTiling) + ")";
		}
		else
		{
			ASSERT_TRUE(doc->setParam(id, CParamKey(StandardOpacityMapEnabled), CParamValue::fromBool(false), 0, &error)) << error.toStdString();
			what = "Opacity map switched off (was on; the map '" + before.OpacityMap.Name + "', " + before.OpacityMap.ClassName + ", stays in the slot)";
		}
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		expectSaveOk(doc);
		ASSERT_TRUE(copyTo(copy, folder + cases[c].Name)) << folder;
		std::cout << "  " << cases[c].Name << ": material '" << toUtf8(doc->node(id)->name()) << "' of " << cases[c].File << ": " << what << std::endl;
		session.close(doc);
	}
}

TEST_F(CUTMtledDocMaxSave, RenameAndAnimationTrackNames)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATERFALL, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	SExport before;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, before)) << before.Output.toStdString();
	// A material whose name prefixes animation tracks
	TNodeId id = NoNode;
	std::string oldName;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		if (n->kind() != NodeNel || !backend->nameWritable(ids[i])) continue;
		const std::string prefix = toUtf8(n->name()) + ".";
		for (std::map<std::string, std::string>::const_iterator it = before.Anims.begin(); it != before.Anims.end() && id == NoNode; ++it)
		{
			std::set<std::string> names = trackNames(it->second);
			for (std::set<std::string>::const_iterator t = names.begin(); t != names.end(); ++t)
				if (t->compare(0, prefix.size(), prefix) == 0)
				{
					id = ids[i];
					oldName = toUtf8(n->name());
					break;
				}
		}
	}
	ASSERT_NE(NoNode, id) << "no material with animation tracks";
	const std::string newName = oldName + " \xc3\xa9"
	                                      "dit\xc3\xa9";
	QString error;
	ASSERT_TRUE(doc->rename(id, QString::fromUtf8(newName.c_str()), &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild());
	expectSaveOk(doc);
	expectReloadEquals(doc);
	SExport after;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, after)) << after.Output.toStdString();
	uint oldTracks = 0, newTracks = 0;
	for (std::map<std::string, std::string>::const_iterator it = after.Anims.begin(); it != after.Anims.end(); ++it)
	{
		std::set<std::string> names = trackNames(it->second);
		for (std::set<std::string>::const_iterator t = names.begin(); t != names.end(); ++t)
		{
			if (t->compare(0, oldName.size() + 1, oldName + ".") == 0) ++oldTracks;
			if (t->compare(0, newName.size() + 1, newName + ".") == 0) ++newTracks;
		}
	}
	EXPECT_EQ(0u, oldTracks);
	EXPECT_GT(newTracks, 0u);
	std::cout << "tracks under the new name: " << newTracks << std::endl;
	expectUndoAllGivesOriginal(doc, original);
}

TEST_F(CUTMtledDocMaxSave, AnimatedPlacementKeys)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATERFALL, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const std::string originalCopy = copy + ".orig";
	ASSERT_TRUE(copyTo(copy, originalCopy));
	TNodeId id = NoNode;
	uint slot = 0;
	TTexMatCoord coord = TexMatUOffset;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		for (uint s = 0; s < NumTextureSlots && id == NoNode; ++s)
			for (uint c = 0; c < NumTexMatCoords && id == NoNode; ++c)
				if (doc->node(ids[i])->kind() == NodeNel && !doc->node(ids[i])->params().Slots[s].Tracks[c].Keys.empty()
				    && backend->trackWritable(ids[i], s, (TTexMatCoord)c))
				{
					id = ids[i];
					slot = s;
					coord = (TTexMatCoord)c;
				}
	ASSERT_NE(NoNode, id) << "no writable animated placement";
	SExport before;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, before)) << before.Output.toStdString();
	CParamTrack track = doc->node(id)->params().Slots[slot].Tracks[coord];
	// (the value at frame 0 stays: it is where the texture matrix of the exported material starts, see below)
	float startBefore = 0.f;
	ASSERT_TRUE(trackValueAt0(track, startBefore));
	ASSERT_EQ(0, track.Keys.front().Time) << "the track of the sample has no key at frame 0";
	for (size_t k = 1; k < track.Keys.size(); ++k)
		track.Keys[k].Value += 0.5f;
	track.Keys.push_back(CTrackKey(track.Keys.back().Time + 1600, track.Keys.back().Value + 1.f));
	track.RangeBegin = track.Keys.front().Time;
	track.RangeEnd = track.Keys.back().Time;
	QString error;
	ASSERT_TRUE(doc->setTrack(id, slot, coord, track, 0, &error)) << error.toStdString();
	expectSaveOk(doc);
	expectReloadEquals(doc);
	uint32 index;
	ASSERT_TRUE(backend->storageIndex(id, index));
	std::set<uint32> edits;
	edits.insert(index);
	expectLocal(originalCopy, copy, edits);
	SExport after;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, after)) << after.Output.toStdString();
	EXPECT_FALSE(before.Anims == after.Anims) << "the animation of the material did not change in the exported animation";
	EXPECT_TRUE(before.Shapes == after.Shapes) << "only the animation changes";
	// The key at frame 0 moved: the placement the export takes is the one at frame 0, so the material of the exported
	// shape starts at the new value (its texture matrix where it exports one, the UVs of its mesh else), and the view
	// builds the material again
	std::vector<SMaterialChange> changes;
	const QMetaObject::Connection watch = QObject::connect(doc, &CDocument::materialChanged, [&changes](const SMaterialChange &c) { changes.push_back(c); });
	CParamTrack moved = track;
	moved.Keys.front().Value = startBefore + 0.25f;
	ASSERT_TRUE(doc->setTrack(id, slot, coord, moved, 0, &error)) << error.toStdString();
	QObject::disconnect(watch);
	ASSERT_FALSE(changes.empty());
	EXPECT_TRUE((changes.back().Rebuild & RebuildMaterial) != 0);
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	expectSaveOk(doc);
	expectReloadEquals(doc);
	SExport started;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, started)) << started.Output.toStdString();
	EXPECT_FALSE(after.Shapes == started.Shapes) << "the exported shape does not start at the value of the key at frame 0";
	EXPECT_FALSE(after.Anims == started.Anims);
	// A track that makes the value constant is refused by the model, with the writer's reason
	CParamTrack empty = track;
	empty.Keys.clear();
	empty.HasRange = false;
	const int stackIndex = doc->undoStack()->index();
	EXPECT_FALSE(doc->setTrack(id, slot, coord, empty, 0, &error));
	EXPECT_TRUE(error.contains("structural")) << error.toStdString();
	EXPECT_EQ(stackIndex, doc->undoStack()->index());
	EXPECT_TRUE(backend->unwritableChanges(*doc).isEmpty());
	expectUndoAllGivesOriginal(doc, original);
	NLMISC::CFile::deleteFile(originalCopy);
}

TEST_F(CUTMtledDocMaxSave, DerivedFlagsDrivenByOnOffControllers)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_DERIVED, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	TNodeId id = NoNode;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		if (doc->node(ids[i])->kind() == NodeNel && !doc->node(ids[i])->params().isConstant(P_bLightMap) && backend->paramWritable(ids[i], CParamKey(P_iShaderType)))
			id = ids[i];
	ASSERT_NE(NoNode, id) << "no material with a controller-backed bLightMap whose shader type can be written";
	const CMaterialParams loaded = doc->node(id)->params();
	const sint32 target = loaded.iShaderType == ShaderLightMap ? ShaderNormal : ShaderLightMap;
	QString error;
	ASSERT_TRUE(doc->setShaderType(id, target, &error)) << error.toStdString();
	// The parameters keep what the exporter reads for the controller-backed flags
	EXPECT_EQ(loaded.bLightMap, doc->node(id)->params().bLightMap);
	expectSaveOk(doc);
	expectReloadEquals(doc);
	// In the file, every On/Off controller of a derived flag holds the shader type's value at tick 0
	{
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.load(copy, err, true)) << err;
		PIPELINE::MAX::SScriptClassDef def;
		ASSERT_TRUE(PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*d.config(), def, err));
		uint32 index;
		ASSERT_TRUE(backend->storageIndex(id, index));
		PIPELINE::MAX::BUILTIN::CNelMaterial *mtl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(d.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(mtl);
		const CDerivedFlags flags = derivedFlags(target);
		const TParamId derived[] = { P_bLightMap, P_bWater, P_bUserColor, P_bSpecular, P_bNormalShader, P_bPerPixelLightingShader };
		const bool values[] = { flags.bLightMap, flags.bWater, flags.bUserColor, flags.bSpecular, flags.bNormalShader, flags.bPerPixelLightingShader };
		uint onOff = 0;
		for (uint k = 0; k < 6; ++k)
		{
			PIPELINE::MAX::BUILTIN::CParamBlock2 *pb2;
			uint16 pid;
			ASSERT_TRUE(mtl->findParam(def, paramInfo(derived[k]).Name, pb2, pid, err)) << err;
			const PIPELINE::MAX::BUILTIN::CParamBlock2::SParam *p = pb2->findParam(pid);
			ASSERT_TRUE(p);
			if (p->HasConstant)
			{
				EXPECT_EQ(values[k], p->I != 0) << paramInfo(derived[k]).Name;
				continue;
			}
			const PIPELINE::MAX::BUILTIN::COnOffController *oo = dynamic_cast<const PIPELINE::MAX::BUILTIN::COnOffController *>(pb2->refValue(*p));
			ASSERT_TRUE(oo && oo->valid());
			EXPECT_EQ(values[k], oo->stateAt(0)) << paramInfo(derived[k]).Name;
			++onOff;
		}
		EXPECT_GT(onOff, 0u);
	}
	// What the save had to tell reaches the document: in this file the On/Off controller of
	// bLightMap has a toggle, which the new value at tick 0 inverted
	EXPECT_TRUE(doc->saveNotes() == backend->saveNotes());
	EXPECT_TRUE(doc->saveNotes().join("\n").contains("'bLightMap' is driven by an On/Off controller")) << toUtf8(doc->saveNotes().join("\n"));
	for (int i = 0; i < doc->saveNotes().size(); ++i)
		std::cout << "  note: " << toUtf8(doc->saveNotes()[i]) << std::endl;
	expectExportMatches(doc);
	expectUndoAllGivesOriginal(doc, original);
}

TEST_F(CUTMtledDocMaxSave, ShaderTypeToAndFromWaterShowsInTheView)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATER, copy);
	ASSERT_TRUE(doc);
	int shape = -1;
	for (size_t s = 0; s < doc->shapes().size() && shape < 0; ++s)
		if (doc->shapes()[s].ClassName == "water") shape = (int)s;
	ASSERT_GE(shape, 0);
	const TNodeId id = doc->waterMaterial(shape);
	ASSERT_NE(NoNode, id);
	ASSERT_EQ(ShaderWater, doc->node(id)->params().iShaderType);
	// Another shader type the model takes for this material: the shape is a mesh
	QString why;
	sint32 other = 0;
	for (sint32 t = 1; t <= (sint32)paramInfo(P_iShaderType).Items.size() && !other; ++t)
		if (t != ShaderWater && doc->setShaderType(id, t, &why)) other = t;
	ASSERT_NE(0, other) << why.toStdString();
	ASSERT_TRUE(doc->flushRebuild());
	EXPECT_NE("water", doc->shapes()[shape].ClassName.toStdString());
	EXPECT_TRUE(doc->shapes()[shape].Shape != nullptr) << doc->shapes()[shape].SkipReason.toStdString();
	// Back to water: a water shape again, built from the edited parameters
	ASSERT_TRUE(doc->setShaderType(id, ShaderWater, &why)) << why.toStdString();
	ASSERT_TRUE(doc->flushRebuild());
	EXPECT_EQ("water", doc->shapes()[shape].ClassName.toStdString());
	session.close(doc);
}

TEST_F(CUTMtledDocMaxSave, ExportTextureMatrixDrivenByOnOff)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATERFALL, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	TNodeId id = NoNode;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		if (doc->node(ids[i])->kind() == NodeNel && !doc->node(ids[i])->params().isConstant(P_bExportTextureMatrix))
			id = ids[i];
	ASSERT_NE(NoNode, id) << "no controller-backed bExportTextureMatrix";
	QString why;
	ASSERT_TRUE(backend->paramWritable(id, CParamKey(P_bExportTextureMatrix), &why)) << why.toStdString();
	// The model shows a parameter with a note read-only; the backend can write it. The edit goes
	// through the parameters as a whole here.
	CMaterialParams p = doc->node(id)->params();
	p.bExportTextureMatrix = !p.bExportTextureMatrix;
	const bool value = p.bExportTextureMatrix;
	std::vector<CParamChange> changes(1, CParamChange(CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(value)));
	QString error;
	if (!doc->setParams(id, changes, 0, QString(), &error))
	{
		std::cout << "the model refuses the edit of a controller-backed parameter: " << toUtf8(error) << std::endl;
		// The writer itself
		PIPELINE::MAX::CMaxDocument d;
		std::string err;
		ASSERT_TRUE(d.loadImage(copy, original, err, true)) << err;
		CMaxMaterialWriter w(d);
		uint32 index;
		ASSERT_TRUE(backend->storageIndex(id, index));
		std::vector<std::string> problems, notes;
		ASSERT_TRUE(w.writeMaterial(index, p, true, problems, notes)) << (problems.empty() ? std::string() : problems[0]);
		NLMTL::CMaterialParams read;
		ASSERT_TRUE(w.fileParams(index, read, err));
		EXPECT_EQ(value, read.bExportTextureMatrix);
		EXPECT_FALSE(read.isConstant(P_bExportTextureMatrix));
		return;
	}
	expectSaveOk(doc);
	expectReloadEquals(doc);
	expectUndoAllGivesOriginal(doc, original);
}

TEST_F(CUTMtledDocMaxSave, WaterParameters)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_WATER, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	bool water = false;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		water = water || doc->shapes()[s].ClassName == "water";
	EXPECT_TRUE(water);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	SExport before;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, before)) << before.Output.toStdString();
	const TParamId params[] = { P_fBumpUScale, P_fDisplaceMapVSpeed, P_fWaterHeightFactor, P_iWaterPoolID, P_bEnableWaterSplash };
	uint edited = 0;
	for (size_t i = 0; i < sizeof(params) / sizeof(params[0]); ++i)
	{
		QString why;
		if (!backend->paramWritable(id, CParamKey(params[i]), &why))
		{
			std::cout << paramInfo(params[i]).Name << ": " << toUtf8(why) << std::endl;
			continue;
		}
		std::mt19937 rng(7 + (uint32)i);
		if (doc->setParam(id, CParamKey(params[i]), randomScalar(paramInfo(params[i]), getParam(doc->node(id)->params(), params[i]), rng), 0, &why)) ++edited;
	}
	EXPECT_GT(edited, 0u);
	expectSaveOk(doc);
	expectReloadEquals(doc);
	SExport after;
	ASSERT_TRUE(runExporter(copy, m_Scratch.dir() + "export/", false, after)) << after.Output.toStdString();
	EXPECT_FALSE(before.Shapes == after.Shapes) << "the water shape is built from the edited parameters";
	expectUndoAllGivesOriginal(doc, original);
}

namespace {

// A file whose NeL materials' Standard delegates hold the diffuse map's texmap as their ambient map
// too, and one whose delegates have a specular map (the corpus has 308 and 1519 of them)
#define SAVE_AMBIENT_IS_DIFFUSE "stuff/fyros/decors/constructions/work/montage_scene_objets/fy_acc_gpbar_a.max"
#define SAVE_SPECULAR "sfx/meshtoparticle/ma_wea_dague_trail.max"

struct SDelegateMaps
{
	bool Enabled[3];
	PIPELINE::MAX::CSceneClass *Texmap[3];
	PIPELINE::MAX::BUILTIN::CReferenceMaker *Reference[3];
	bool Mask[3];
	uint32 TexmapIndex[3];
};

/// The three mirrored maps (ambient, diffuse, specular) of the delegate of the NeL material at a storage
/// index of a loaded file; false when it has none of the known layout
bool delegateMaps(PIPELINE::MAX::CMaxDocument &doc, uint32 index, SDelegateMaps &out)
{
	PIPELINE::MAX::CSceneClassContainer *c = doc.scene()->container();
	PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(c->getByStorageIndex(index));
	PIPELINE::MAX::BUILTIN::CStdMat2 *del = nel ? nel->standardDelegate() : nullptr;
	if (!del) return false;
	for (uint m = 0; m < 3; ++m)
	{
		if (!del->mapState(m, out.Enabled[m], out.Texmap[m], out.Reference[m], out.Mask[m])) return false;
		out.TexmapIndex[m] = 0xffffffff;
		if (out.Texmap[m]) c->findStorageIndex(out.Texmap[m], out.TexmapIndex[m]);
	}
	return true;
}

/// The storage index of the texmap of texture slot (0..7) of the NeL material at a storage index of a file
/// loaded with its Config stream (0xffffffff for none); false when the slot cannot be read
bool slotTexmapIndex(PIPELINE::MAX::CMaxDocument &doc, uint32 index, uint slot, uint32 &out, std::string &err)
{
	PIPELINE::MAX::CSceneClassContainer *c = doc.scene()->container();
	PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(c->getByStorageIndex(index));
	PIPELINE::MAX::SScriptClassDef def;
	if (!nel || !doc.config() || !PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*doc.config(), def, err)) return false;
	PIPELINE::MAX::CSceneClass *texmap = dynamic_cast<PIPELINE::MAX::CSceneClass *>(nel->texture(def, slot, err));
	if (!err.empty()) return false;
	out = 0xffffffff;
	if (texmap) c->findStorageIndex(texmap, out);
	return true;
}

} // namespace

namespace {

/// The save notes that say a Standard delegate was brought in step with the slots
QStringList inStepNotes(const CDocument *doc)
{
	QStringList found;
	for (const QString &note : doc->saveNotes())
		if (note.contains("the Standard material under the NeL Material now shows"))
			found << note;
	return found;
}

} // namespace

/// The first save that brings the Standard delegate of a NeL material in step with its slots says so, once for the
/// material: a delegate whose diffuse map shows another texmap than slot 1 (SAVE_DIFFUSE_ELSEWHERE; an ambient map that
/// has the layout the writer sets follows slot 1 throughout the corpus, one that has not is said not to be kept in
/// step) gets the note, the next save of it none; a delegate that follows its slots (SAVE_AMBIENT_IS_DIFFUSE) gets none.
#define SAVE_DIFFUSE_ELSEWHERE "stuff/fyros/agents/accessories/fy_acc_baniere.max"
TEST_F(CUTMtledDocMaxSave, ADelegateBroughtInStepIsSaid)
{
	// a NeL material with a texmap in slot 1 whose delegate's diffuse map, which the writer can set, shows another
	const char *files[] = { SAVE_DIFFUSE_ELSEWHERE };
	std::string file, err;
	uint32 index = 0;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && file.empty(); ++f)
	{
		PIPELINE::MAX::CMaxDocument doc;
		if (!doc.load(m_Graphics + files[f], err, true))
			continue;
		for (uint32 i = 0; i < doc.scene()->container()->storageObjectCount() && file.empty(); ++i)
		{
			SDelegateMaps maps;
			uint32 slot = 0xffffffff;
			PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(doc.scene()->container()->getByStorageIndex(i));
			std::string why;
			if (delegateMaps(doc, i, maps) && slotTexmapIndex(doc, i, 0, slot, err) && slot != 0xffffffff
			    && maps.TexmapIndex[PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse] != slot
			    && nel->standardDelegate()->canSetMap(PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse, true, why))
			{
				file = files[f];
				index = i;
			}
		}
	}
	ASSERT_FALSE(file.empty()) << "no delegate whose diffuse map shows another texmap than slot 1";
	SCOPED_TRACE(file);
	{
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, file.c_str(), copy);
		ASSERT_TRUE(doc);
		const TNodeId id = (TNodeId)index + 1;
		ASSERT_TRUE(doc->node(id) && doc->node(id)->kind() == NodeNel);
		const bool enabled = doc->node(id)->params().Slots[0].Enabled;
		QString error;
		ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(!enabled), 0, &error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		const QStringList said = inStepNotes(doc);
		ASSERT_EQ(1, said.size()) << doc->saveNotes().join("\n").toStdString();
		EXPECT_TRUE(said[0].contains(doc->node(id)->name())) << said[0].toStdString();
		EXPECT_TRUE(said[0].contains("now shows texture slot 1 in its diffuse")) << said[0].toStdString();
		EXPECT_TRUE(said[0].contains("as 3ds Max does when the material's rollout is opened")) << said[0].toStdString();
		// in step now: the next save says nothing of it
		ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(enabled), 0, &error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(inStepNotes(doc).isEmpty()) << inStepNotes(doc).join("\n").toStdString();
	}
	// a delegate that follows its slots
	{
		PIPELINE::MAX::CMaxDocument loaded;
		ASSERT_TRUE(loaded.load(m_Graphics + SAVE_AMBIENT_IS_DIFFUSE, err, false)) << err;
		uint32 following = 0xffffffff;
		for (uint32 i = 0; i < loaded.scene()->container()->storageObjectCount() && following == 0xffffffff; ++i)
		{
			SDelegateMaps maps;
			if (delegateMaps(loaded, i, maps) && maps.Texmap[1] && maps.Texmap[0] == maps.Texmap[1])
				following = i;
		}
		ASSERT_NE(0xffffffffu, following);
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, SAVE_AMBIENT_IS_DIFFUSE, copy);
		ASSERT_TRUE(doc);
		const TNodeId id = (TNodeId)following + 1;
		const bool enabled = doc->node(id)->params().Slots[0].Enabled;
		QString error;
		ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(!enabled), 0, &error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(inStepNotes(doc).isEmpty()) << inStepNotes(doc).join("\n").toStdString();
	}
}

namespace {

/// The save notes of the maps of a Standard delegate (brought in step, or left out of step)
QStringList delegateMapNotes(const CDocument *doc)
{
	QStringList found;
	for (const QString &note : doc->saveNotes())
		if (note.contains("the Standard material under the NeL Material") || note.contains("map, which the NeL Material script sets"))
			found << note;
	return found;
}

} // namespace

/// A delegate map that did not follow its slot before an edit (most files have no ambient map at all, which the writer
/// cannot add) still does not after it: the edit did not cause that, and the save says nothing of it.
TEST_F(CUTMtledDocMaxSave, ADelegateMapThatDidNotFollowIsNotSaid)
{
	// a NeL material with a texmap in slot 1, a delegate without an ambient map and with the diffuse map following
	std::string err;
	uint32 index = 0;
	bool found = false;
	{
		PIPELINE::MAX::CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_Graphics + SAVE_STATIC, err, true)) << err;
		for (uint32 i = 0; i < doc.scene()->container()->storageObjectCount() && !found; ++i)
		{
			SDelegateMaps maps;
			uint32 slot = 0xffffffff;
			if (delegateMaps(doc, i, maps) && slotTexmapIndex(doc, i, 0, slot, err) && slot != 0xffffffff && !maps.Texmap[PIPELINE::MAX::BUILTIN::CStdMat2::MapAmbient]
			    && maps.TexmapIndex[PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse] == slot)
			{
				index = i;
				found = true;
			}
		}
	}
	ASSERT_TRUE(found) << "no delegate without an ambient map whose diffuse map follows slot 1";
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = (TNodeId)index + 1;
	ASSERT_TRUE(doc->node(id) && doc->node(id)->kind() == NodeNel);
	const bool enabled = doc->node(id)->params().Slots[0].Enabled;
	QString error;
	ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(!enabled), 0, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(delegateMapNotes(doc).isEmpty()) << delegateMapNotes(doc).join("\n").toStdString();
	// the diffuse map followed: it still does, with the slot's enable
	PIPELINE::MAX::CMaxDocument saved;
	ASSERT_TRUE(saved.load(copy, err, false)) << err;
	SDelegateMaps after;
	ASSERT_TRUE(delegateMaps(saved, index, after));
	EXPECT_EQ(!enabled, after.Enabled[PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse]);
	EXPECT_EQ(nullptr, after.Texmap[PIPELINE::MAX::BUILTIN::CStdMat2::MapAmbient]);
}

/// A delegate map that followed its slot and cannot be written (here the ambient map, its amount controller taken away
/// in memory, which leaves it showing the slot's texmap while setMap cannot write it) no longer matches the slot after the
/// edit: the note says which map and which slot, in the artist's words.
TEST_F(CUTMtledDocMaxSave, AFollowingDelegateMapLeftOutOfStepIsSaid)
{
	PIPELINE::MAX::CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_Graphics + SAVE_AMBIENT_IS_DIFFUSE, err, true)) << err;
	uint32 index = 0xffffffff;
	for (uint32 i = 0; i < doc.scene()->container()->storageObjectCount() && index == 0xffffffff; ++i)
	{
		SDelegateMaps maps;
		uint32 slot = 0xffffffff;
		if (delegateMaps(doc, i, maps) && slotTexmapIndex(doc, i, 0, slot, err) && slot != 0xffffffff && maps.Texmap[0] && maps.TexmapIndex[0] == slot
		    && maps.TexmapIndex[1] == slot && maps.Enabled[0] == maps.Enabled[1])
			index = i;
	}
	ASSERT_NE(0xffffffffu, index) << "no delegate whose ambient and diffuse maps follow slot 1";
	PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(doc.scene()->container()->getByStorageIndex(index));
	ASSERT_TRUE(nel && nel->standardDelegate() && nel->standardDelegate()->texmaps());
	nel->standardDelegate()->texmaps()->setReference(2 * PIPELINE::MAX::BUILTIN::CStdMat2::MapAmbient, nullptr);
	CMaxMaterialWriter writer(doc);
	CMaterialParams params;
	ASSERT_TRUE(writer.fileParams(index, params, err)) << err;
	params.Slots[0].Enabled = !params.Slots[0].Enabled;
	writer.beginPass();
	std::vector<std::string> problems, notes;
	writer.writeMaterial(index, params, false, problems, notes);
	EXPECT_TRUE(problems.empty()) << (problems.empty() ? std::string() : problems[0]);
	std::vector<std::string> said;
	for (size_t i = 0; i < notes.size(); ++i)
		if (notes[i].find("Standard") != std::string::npos)
			said.push_back(notes[i]);
	ASSERT_EQ(1u, said.size()) << (said.empty() ? std::string() : said[0]);
	EXPECT_NE(std::string::npos, said[0].find("the Standard material under the NeL Material no longer matches texture slot 1 in its ambient map; 3ds Max "
	                                          "brings it in line when the material's rollout is opened"))
	    << said[0];
	EXPECT_EQ(std::string::npos, said[0].find("Texmaps object")) << said[0];
	EXPECT_EQ(std::string::npos, said[0].find("amount controller")) << said[0];
	EXPECT_EQ(std::string::npos, said[0].find("structural")) << said[0];
}

TEST_F(CUTMtledDocMaxSave, TheDelegateMapsFollowTheSlotsAsTheScriptSetsThem)
{
	// a NeL material whose delegate has the diffuse map's texmap as its ambient map
	std::string err;
	uint32 index = 0;
	SDelegateMaps before;
	{
		PIPELINE::MAX::CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_Graphics + SAVE_AMBIENT_IS_DIFFUSE, err, false)) << err;
		bool found = false;
		for (uint32 i = 0; i < doc.scene()->container()->storageObjectCount() && !found; ++i)
		{
			SDelegateMaps maps;
			if (delegateMaps(doc, i, maps) && maps.Texmap[1] && maps.Texmap[0] == maps.Texmap[1])
			{
				index = i;
				before = maps;
				found = true;
			}
		}
		ASSERT_TRUE(found) << "no delegate holds the diffuse map as its ambient map";
	}
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_AMBIENT_IS_DIFFUSE, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = (TNodeId)index + 1;
	ASSERT_TRUE(doc->node(id) && doc->node(id)->kind() == NodeNel);
	const bool enabled = doc->node(id)->params().Slots[0].Enabled;

	// the enable of slot 1: the diffuse and the ambient map's enables follow, the maps stay
	QString error;
	ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(0)), CParamValue::fromBool(!enabled)));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	SDelegateMaps after;
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err, false)) << err;
		ASSERT_TRUE(delegateMaps(saved, index, after));
		EXPECT_EQ(!enabled, after.Enabled[1]);
		EXPECT_EQ(!enabled, after.Enabled[0]);
		EXPECT_TRUE(after.Texmap[1] && after.Texmap[0] == after.Texmap[1]);
		// (the mask of the Texmaps object holds the enable of each slot a second time)
		EXPECT_EQ(!enabled, after.Mask[0]);
		EXPECT_EQ(!enabled, after.Mask[1]);
	}

	// no texmap in slot 1: both maps go, their maps elements and references with them; their enables and mask bits
	// stay the enable of the slot, which the step before switched
	ASSERT_TRUE(doc->setTexMapKind(id, 0, TexMapNone));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err, false)) << err;
		SDelegateMaps none;
		ASSERT_TRUE(delegateMaps(saved, index, none));
		EXPECT_EQ(nullptr, none.Texmap[0]);
		EXPECT_EQ(nullptr, none.Texmap[1]);
		EXPECT_EQ(nullptr, none.Reference[0]);
		EXPECT_EQ(nullptr, none.Reference[1]);
		for (uint m = 0; m < 2; ++m)
		{
			EXPECT_EQ(!enabled, none.Enabled[m]) << m;
			EXPECT_EQ(!enabled, none.Mask[m]) << m;
		}
		// the specular map is as it was
		EXPECT_EQ(after.TexmapIndex[2], none.TexmapIndex[2]);
	}

	// undo both: the maps of the load again
	doc->undoStack()->undo();
	doc->undoStack()->undo();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err, false)) << err;
		SDelegateMaps back;
		ASSERT_TRUE(delegateMaps(saved, index, back));
		for (uint m = 0; m < 3; ++m)
		{
			EXPECT_EQ(before.TexmapIndex[m], back.TexmapIndex[m]) << m;
			EXPECT_EQ(before.Mask[m], back.Mask[m]) << m;
		}
		EXPECT_EQ(enabled, back.Enabled[0]);
		EXPECT_EQ(enabled, back.Enabled[1]);
	}
}

TEST_F(CUTMtledDocMaxSave, TheDelegateSpecularMapFollowsTextureSlot2)
{
	// a NeL material whose delegate has a specular map, and another texmap than texture slot 2 holds (the
	// NeL Multi Bitmap of the slot; the delegate has a Bitmap of its own, as most delegates of the corpus):
	// an edit of the slot or its enable sets the map from the slot, as the script's rollout does
	std::string err;
	uint32 index = 0;
	uint32 slot2 = 0;
	SDelegateMaps before;
	{
		PIPELINE::MAX::CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_Graphics + SAVE_SPECULAR, err)) << err;
		bool found = false;
		for (uint32 i = 0; i < doc.scene()->container()->storageObjectCount() && !found; ++i)
		{
			SDelegateMaps maps;
			if (delegateMaps(doc, i, maps) && maps.Texmap[2])
			{
				index = i;
				before = maps;
				found = true;
			}
		}
		ASSERT_TRUE(found) << "no delegate has a specular map";
		ASSERT_TRUE(slotTexmapIndex(doc, index, 1, slot2, err)) << err;
		ASSERT_NE(0xffffffff, slot2);
		ASSERT_NE(before.TexmapIndex[2], slot2) << "the delegate's specular map is the slot's texmap already";
	}
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_SPECULAR, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = (TNodeId)index + 1;
	ASSERT_TRUE(doc->node(id) && doc->node(id)->kind() == NodeNel);
	const bool enabled = doc->node(id)->params().Slots[1].Enabled;

	// the enable of slot 2: the specular map becomes the slot's texmap with that enable, the
	// diffuse and ambient maps stay
	QString error;
	ASSERT_TRUE(doc->setParam(id, CParamKey(enableSlotParam(1)), CParamValue::fromBool(!enabled)));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err, false)) << err;
		SDelegateMaps after;
		ASSERT_TRUE(delegateMaps(saved, index, after));
		EXPECT_EQ(slot2, after.TexmapIndex[2]);
		EXPECT_EQ(!enabled, after.Mask[2]);
		EXPECT_EQ(!enabled, after.Enabled[2]);
		for (uint m = 0; m < 2; ++m)
		{
			EXPECT_EQ(before.TexmapIndex[m], after.TexmapIndex[m]) << m;
			EXPECT_EQ(before.Mask[m], after.Mask[m]) << m;
			EXPECT_EQ(before.Enabled[m], after.Enabled[m]) << m;
		}
	}

	// no texmap in slot 2: the specular map goes with its mask bit and maps element, the others stay
	ASSERT_TRUE(doc->setTexMapKind(id, 1, TexMapNone));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err, false)) << err;
		SDelegateMaps none;
		ASSERT_TRUE(delegateMaps(saved, index, none));
		EXPECT_EQ(nullptr, none.Texmap[2]);
		EXPECT_EQ(nullptr, none.Reference[2]);
		EXPECT_FALSE(none.Mask[2]);
		for (uint m = 0; m < 2; ++m)
		{
			EXPECT_EQ(before.TexmapIndex[m], none.TexmapIndex[m]) << m;
			EXPECT_EQ(before.Mask[m], none.Mask[m]) << m;
		}
	}

	// undo both: the file as it was loaded, with the delegate's own specular map (a save writes the
	// differences from the load, and there are none)
	doc->undoStack()->undo();
	doc->undoStack()->undo();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		PIPELINE::MAX::CMaxDocument saved;
		ASSERT_TRUE(saved.load(copy, err)) << err;
		uint32 slot2Back = 0;
		ASSERT_TRUE(slotTexmapIndex(saved, index, 1, slot2Back, err)) << err;
		EXPECT_EQ(slot2, slot2Back);
		SDelegateMaps back;
		ASSERT_TRUE(delegateMaps(saved, index, back));
		for (uint m = 0; m < 3; ++m)
		{
			EXPECT_EQ(before.TexmapIndex[m], back.TexmapIndex[m]) << m;
			EXPECT_EQ(before.Mask[m], back.Mask[m]) << m;
			EXPECT_EQ(before.Enabled[m], back.Enabled[m]) << m;
		}
	}
	EXPECT_TRUE(bytesOf(m_Graphics + SAVE_SPECULAR) == bytesOf(copy)) << "the file after undoing both edits is the file as it was loaded";
}

TEST_F(CUTMtledDocMaxSave, TwoSavesInOneSession)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_MULTI_SUB, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = maxBackend(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	QString why;
	ASSERT_TRUE(backend->paramWritable(id, CParamKey(P_cDiffuse), &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(1.f, 0.5f, 0.25f))));
	expectSaveOk(doc);
	const std::vector<uint8> first = bytesOf(copy);
	EXPECT_FALSE(first == original);
	ASSERT_TRUE(backend->paramWritable(id, CParamKey(P_bTwoSided), &why)) << why.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	expectSaveOk(doc);
	EXPECT_FALSE(bytesOf(copy) == first);
	expectReloadEquals(doc);
	// The backup is the file from before the first save
	EXPECT_TRUE(bytesOf(copy + ".bak") == original);
	// Undo one: the file of the first save again
	doc->undoStack()->undo();
	expectSaveOk(doc);
	EXPECT_TRUE(bytesOf(copy) == first);
	expectUndoAllGivesOriginal(doc, original);
	// A Multi/Sub-Object renamed
	for (size_t i = 0; i < doc->topLevel().size(); ++i)
	{
		const CMaterialNode *n = doc->node(doc->topLevel()[i]);
		if (n->kind() != NodeMultiSub) continue;
		ASSERT_TRUE(backend->nameWritable(n->id(), &why)) << why.toStdString();
		ASSERT_TRUE(doc->rename(n->id(), n->name() + "_e3"));
		expectSaveOk(doc);
		expectReloadEquals(doc);
		expectUndoAllGivesOriginal(doc, original);
		break;
	}
}

TEST_F(CUTMtledDocMaxSave, SaveRefusedWhenTheFileChangedOnDisk)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	// Another program saves the file meanwhile
	std::vector<uint8> other = bytesOf(m_Graphics + SAVE_MULTI_SUB);
	std::string err;
	ASSERT_TRUE(PIPELINE::MAX::replaceFileBytes(copy, other, err)) << err;
	QString error;
	EXPECT_EQ(SaveConflict, doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_TRUE(bytesOf(copy) == other) << "the file another program saved stays";
	EXPECT_TRUE(doc->isDirty());
	// The backend refuses it too, saying what to do
	CMaxBackend *backend = maxBackend(doc);
	EXPECT_FALSE(backend->save(*doc, error));
	EXPECT_TRUE(error.contains("changed on disk")) << error.toStdString();
	EXPECT_TRUE(error.contains("Reload")) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == other);
	// Overwrite: the edits applied to the file as it was loaded replace the other program's version, which
	// becomes the backup (there is none yet), as the Overwrite action says before
	ASSERT_TRUE(doc->canOverwriteChanged());
	const QString bakName = QFileInfo(QString::fromStdString(copy) + ".bak").fileName();
	EXPECT_EQ(doc->overwriteConsequence(), QString("The version on disk now is copied to the backup '%1' before it is replaced.").arg(bakName));
	EXPECT_EQ(SaveOk, doc->save(SaveOverwrite, &error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	EXPECT_FALSE(bytesOf(copy) == other);
	EXPECT_TRUE(bytesOf(copy + ".bak") == other) << "the backup holds the version the save replaced";
	EXPECT_TRUE(doc->saveNotes().contains(QString("The backup '%1' holds the file as it was before this save.").arg(bakName))) << toUtf8(doc->saveNotes().join(" | "));
	expectReloadEquals(doc);
	QString what;
	EXPECT_FALSE(doc->changedOnDisk(&what)) << what.toStdString();

	// Another program writes it again: the backup exists now and is kept, the version on disk has no copy
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	std::vector<uint8> third = other;
	third.push_back(0);
	ASSERT_TRUE(PIPELINE::MAX::replaceFileBytes(copy, third, err)) << err;
	const QString consequence = doc->overwriteConsequence();
	EXPECT_TRUE(consequence.startsWith(QString("The version on disk now is replaced without a copy: the backup '%1' (written ").arg(bakName))) << toUtf8(consequence);
	EXPECT_TRUE(consequence.contains("Copy the file first to keep the version on disk now.")) << toUtf8(consequence);
	EXPECT_EQ(SaveOk, doc->save(SaveOverwrite, &error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy + ".bak") == other) << "the backup is kept";
	const QString notes = doc->saveNotes().join(" | ");
	EXPECT_TRUE(notes.contains("The version another program had written, which this save replaced, has no copy.")) << toUtf8(notes);
}

namespace {

std::vector<uint8> s_OtherVersion;

// Another program saves the file while the backend writes it
void writeOtherVersion(const std::string &target)
{
	FILE *f = NLMISC::nlfopen(target, "wb");
	if (!f) return;
	fwrite(s_OtherVersion.data(), 1, s_OtherVersion.size(), f);
	fclose(f);
}

} // namespace

TEST_F(CUTMtledDocMaxSave, AFileWrittenDuringTheSaveIsLeftToTheOtherProgram)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	s_OtherVersion = bytesOf(m_Graphics + SAVE_MULTI_SUB);
	PIPELINE::MAX::CMaxDocument::setBeforeReplaceHookForTests(&writeOtherVersion);
	QString error;
	EXPECT_EQ(SaveFailed, doc->save(SaveIfUnchangedOnDisk, &error));
	PIPELINE::MAX::CMaxDocument::setBeforeReplaceHookForTests(nullptr);
	EXPECT_TRUE(error.contains("changed on disk")) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == s_OtherVersion) << "the save does not put its old bytes over the other program's version";
	EXPECT_TRUE(doc->isDirty());
	QString what;
	EXPECT_TRUE(doc->changedOnDisk(&what)) << "the document sees the other program's save";
}

TEST_F(CUTMtledDocMaxSave, AReadOnlyFileOpensReadOnly)
{
	CSession session;
	ASSERT_TRUE(init(session));
	const std::string copy = m_Scratch.dir() + "files/readonly_" + NLMISC::CFile::getFilename(SAVE_STATIC);
	ASSERT_TRUE(copyTo(m_Graphics + SAVE_STATIC, copy));
	const std::vector<uint8> original = bytesOf(copy);
	QFile(QString::fromStdString(copy)).setPermissions(QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther);
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_TRUE(doc->readOnly());
	EXPECT_TRUE(doc->readOnlyReason().contains("read-only")) << doc->readOnlyReason().toStdString();
	QString error;
	EXPECT_FALSE(maxBackend(doc)->save(*doc, error));
	EXPECT_TRUE(bytesOf(copy) == original);
	EXPECT_FALSE(NLMISC::CFile::fileExists(copy + ".bak"));
	session.close(doc);
	QFile(QString::fromStdString(copy)).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

namespace {

// A load that waits, while it holds the shared build's lock, until the test let it go on
std::mutex s_HookMutex;
std::condition_variable s_HookCondition;
bool s_HookEntered = false;
bool s_HookRelease = false;

void waitingLoadHook()
{
	std::unique_lock<std::mutex> lock(s_HookMutex);
	s_HookEntered = true;
	s_HookCondition.notify_all();
	s_HookCondition.wait(lock, [] { return s_HookRelease; });
}

} // namespace

TEST_F(CUTMtledDocMaxSave, ASaveDuringALoadInAnotherThreadIsRefused)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, SAVE_STATIC, copy);
	ASSERT_TRUE(doc);
	const TNodeId id = writableNode(doc);
	ASSERT_NE(NoNode, id);
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided)));
	// Another file loads in a thread of its own and stops while it holds the lock
	CMaxBackend other;
	SLoadContext context;
	context.Path = QString::fromStdString(m_Graphics + SAVE_WATERFALL);
	context.Graphics = QString::fromStdString(m_Graphics.substr(0, m_Graphics.size() - 1));
	context.AssetPaths = &session.assetPaths();
	s_HookEntered = false;
	s_HookRelease = false;
	CMaxBackend::setLoadHookForTests(&waitingLoadHook);
	SLoadResult loaded;
	std::atomic<bool> loadDone(false);
	std::thread loader([&]() {
		other.load(context, loaded);
		loadDone = true;
	});
	{
		std::unique_lock<std::mutex> lock(s_HookMutex);
		s_HookCondition.wait(lock, [] { return s_HookEntered; });
	}
	CMaxBackend::setLoadHookForTests(nullptr);
	// The save does not wait for the load (the window would freeze): it is refused with the reason, and
	// nothing is written while the load holds the shared state
	const std::vector<uint8> before = bytesOf(copy);
	QString error;
	EXPECT_FALSE(maxBackend(doc)->save(*doc, error));
	EXPECT_TRUE(error.contains("another file is loading in the background, or the lightmap preview is reading the scene")) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == before);
	EXPECT_FALSE(loadDone);
	{
		std::lock_guard<std::mutex> lock(s_HookMutex);
		s_HookRelease = true;
	}
	s_HookCondition.notify_all();
	loader.join();
	EXPECT_TRUE(loadDone);
	EXPECT_TRUE(loaded.Ok) << loaded.Error.toStdString();
	// once the load is done, the save goes through
	EXPECT_TRUE(maxBackend(doc)->save(*doc, error)) << error.toStdString();
	EXPECT_FALSE(bytesOf(copy) == before);
}

TEST_F(CUTMtledDocMaxSave, CapabilitiesAgreeWithTheSave)
{
	const char *files[] = { SAVE_STATIC, SAVE_CHARACTER, SAVE_WATERFALL, SAVE_DERIVED };
	CSession session;
	ASSERT_TRUE(init(session));
	uint allowedEdits = 0, forbiddenTried = 0, forbiddenAccepted = 0, pasteSaved = 0, pasteRefused = 0;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		std::string copy;
		CDocument *doc = openCopy(session, files[f], copy);
		if (!doc) continue;
		CMaxBackend *backend = maxBackend(doc);
		const std::vector<uint8> original = bytesOf(copy);
		std::vector<TNodeId> nel;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
			if (doc->node(ids[i])->kind() == NodeNel && doc->canEdit(ids[i])) nel.push_back(ids[i]);
		ASSERT_FALSE(nel.empty());
		std::mt19937 rng(99 + (uint32)f);
		const std::vector<CParamInfo> &rows = paramCatalogue();
		const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
		for (int round = 0; round < 3; ++round)
		{
			for (int e = 0; e < 12; ++e)
			{
				const TNodeId id = nel[rng() % nel.size()];
				CParamKey key;
				if (rng() % 2)
					key = CParamKey(rows[rng() % rows.size()].Id);
				else
					key = CParamKey(textureParam((uint)(rng() % NumTextureSlots)), fields[rng() % fields.size()].Id);
				const CParamInfo &info = paramInfo(key.Param);
				if ((!key.isTexField() && info.Type == ParamTexMap) || (key.isTexField() && key.Field == TexFieldKind) || key.Param == P_iShader) continue;
				CParamValue v;
				if (!key.isTexField()) v = randomScalar(info, getValue(doc->node(id)->params(), key), rng);
				else if (!randomTexField(key.Field, getValue(doc->node(id)->params(), key), rng, v)) continue;
				QString why;
				const bool writable = backend->paramWritable(id, key, &why);
				if (writable)
				{
					if (doc->setParam(id, key, v, 0, &why)) ++allowedEdits;
					continue;
				}
				// Forbidden: the model refuses the command, or the save reports it
				++forbiddenTried;
				const int stackIndex = doc->undoStack()->index();
				if (!doc->setParam(id, key, v, 0, &why)) continue;
				if (doc->undoStack()->index() == stackIndex) continue;
				++forbiddenAccepted;
				const std::vector<uint8> before = bytesOf(copy);
				EXPECT_FALSE(backend->unwritableChanges(*doc).isEmpty()) << paramInfo(key.Param).Name;
				EXPECT_EQ(SaveFailed, doc->save(SaveIfUnchangedOnDisk, &why)) << paramInfo(key.Param).Name;
				EXPECT_TRUE(bytesOf(copy) == before);
				doc->undoStack()->undo();
			}
			if (!doc->isDirty()) continue;
			EXPECT_TRUE(backend->unwritableChanges(*doc).isEmpty()) << toUtf8(backend->unwritableChanges(*doc).join("\n"));
			expectSaveOk(doc);
			expectReloadEquals(doc);
		}
		// The texmap of one slot pasted into another (and the first one's file changed): the backend's
		// answer and the save agree either way
		for (int e = 0; e < 8; ++e)
		{
			// Two slots of a material (or of two materials) holding texmaps of one kind, not animated
			std::vector<std::pair<TNodeId, uint>> candidates;
			for (size_t i = 0; i < nel.size(); ++i)
				for (uint s = 0; s < NumTextureSlots; ++s)
				{
					const CTextureSlot &slot = doc->node(nel[i])->params().Slots[s];
					bool animated = false;
					for (uint c = 0; c < NumTexMatCoords; ++c)
						animated = animated || !slot.Tracks[c].empty();
					if ((slot.Kind == TexMapBitmap || slot.Kind == TexMapMultiBitmap) && !animated) candidates.push_back(std::make_pair(nel[i], s));
				}
			if (candidates.size() < 2) break;
			const std::pair<TNodeId, uint> a = candidates[rng() % candidates.size()], b = candidates[rng() % candidates.size()];
			const TNodeId id = a.first;
			const uint to = a.second;
			const CTextureSlot &source = doc->node(b.first)->params().Slots[b.second];
			const CMaterialParams &p = doc->node(id)->params();
			if (a == b || p.Slots[to].Kind != source.Kind) continue;
			std::vector<CParamChange> changes;
			for (size_t k = 0; k < fields.size(); ++k)
			{
				if (fields[k].Id == TexFieldKind || fields[k].Id == TexFieldClassName) continue;
				const CParamValue v = getTexField(source, fields[k].Id);
				if (v != getTexField(p.Slots[to], fields[k].Id)) changes.push_back(CParamChange(CParamKey(textureParam(to), fields[k].Id), v));
			}
			QString why;
			if (changes.empty()) continue;
			const std::vector<uint8> before = bytesOf(copy);
			const int stackIndex = doc->undoStack()->index();
			if (!doc->setParams(id, changes, 0, QString(), &why)) continue;
			// And now and then the source's own file changed in the same save
			if (rng() % 2 && source.Kind == TexMapBitmap)
				doc->setParam(b.first, CParamKey(textureParam(b.second), TexFieldFile), CParamValue::fromString("R:\\graphics\\e3_test\\pasted.tga"));
			const QStringList unwritable = backend->unwritableChanges(*doc);
			const TSaveResult result = doc->save(SaveIfUnchangedOnDisk, &why);
			if (unwritable.isEmpty())
			{
				++pasteSaved;
				EXPECT_EQ(SaveOk, result) << "the backend said the paste was writable: " << toUtf8(why);
				if (result == SaveOk) expectReloadEquals(doc);
			}
			else
			{
				++pasteRefused;
				EXPECT_EQ(SaveFailed, result);
				EXPECT_TRUE(bytesOf(copy) == before);
				while (doc->undoStack()->index() > stackIndex)
					doc->undoStack()->undo();
			}
		}
		expectUndoAllGivesOriginal(doc, original);
		session.close(doc);
	}
	std::cout << allowedEdits << " allowed edits saved; " << forbiddenTried << " forbidden edits tried, " << forbiddenAccepted << " of them taken by the model and refused by the save; "
	          << pasteSaved << " pasted texmaps saved, " << pasteRefused << " refused" << std::endl;
	EXPECT_GT(allowedEdits, 20u);
	// The model takes no edit the save refuses
	EXPECT_EQ(0u, forbiddenAccepted);
	EXPECT_EQ(0u, pasteRefused);
}

// ---------------------------------------------------------------------------------------------
// The property test over the graphics folder (disabled by default; see the file comment)

namespace {

struct SPropertyOptions
{
	uint Count;
	uint32 Seed;
	uint Shard, Shards;
	/// Only the files whose path holds one of these (comma separated), all when empty
	std::vector<std::string> Match;
	SPropertyOptions()
	    : Count(500)
	    , Seed(1)
	    , Shard(0)
	    , Shards(1)
	{
	}
};

SPropertyOptions propertyOptions()
{
	SPropertyOptions o;
	const char *v = getenv("MTLED_SAVE_PROPERTY");
	if (!v) return o;
	std::vector<std::string> parts;
	NLMISC::explode(std::string(v), std::string(";"), parts, true);
	for (size_t i = 0; i < parts.size(); ++i)
	{
		std::string::size_type eq = parts[i].find('=');
		if (eq == std::string::npos) continue;
		std::string k = parts[i].substr(0, eq), val = parts[i].substr(eq + 1);
		if (k == "count") NLMISC::fromString(val, o.Count);
		else if (k == "seed") NLMISC::fromString(val, o.Seed);
		else if (k == "match") NLMISC::explode(val, std::string(","), o.Match, true);
		else if (k == "shard")
		{
			std::string::size_type sl = val.find('/');
			if (sl != std::string::npos)
			{
				NLMISC::fromString(val.substr(0, sl), o.Shard);
				NLMISC::fromString(val.substr(sl + 1), o.Shards);
			}
		}
	}
	if (o.Shards == 0) o.Shards = 1;
	return o;
}

/// Whether two exported shapes differ only in their materials.
bool differOnlyInMaterials(const std::string &a, const std::string &b)
{
	NLMISC::CSmartPtr<NL3D::IShape> sa = loadShape(a), sb = loadShape(b);
	NL3D::CMeshBase *ma = dynamic_cast<NL3D::CMeshBase *>(sa.getPtr());
	NL3D::CMeshBase *mb = dynamic_cast<NL3D::CMeshBase *>(sb.getPtr());
	if (!ma || !mb || ma->getNbMaterial() != mb->getNbMaterial()) return false;
	for (uint m = 0; m < ma->getNbMaterial(); ++m)
		mb->getMaterial(m) = ma->getMaterial(m);
	return shapeBytes(sa.getPtr()) == shapeBytes(sb.getPtr());
}

} // namespace

TEST_F(CUTMtledDocMaxSave, DISABLED_CorpusProperty)
{
	const SPropertyOptions opt = propertyOptions();
	// The .max files of the folder, sampled with the seed
	std::vector<std::string> all;
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max") all.push_back(files[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	const bool filtered = !opt.Match.empty();

	// Files are taken in that order until the shard has its share of files with writable NeL materials
	const uint share = (opt.Count + opt.Shards - 1) / opt.Shards;
	uint files = 0, withNel = 0, readOnly = 0, edits = 0, saves = 0, saveFailures = 0, reloadFailures = 0, exportFailures = 0, otherShapeDiffs = 0,
	     materialOnly = 0, shapeRebuilds = 0, notMesh = 0, undoFailures = 0, loadFailures = 0;
	for (size_t f = 0; f < all.size() && withNel < share; ++f)
	{
		if ((f % opt.Shards) != opt.Shard) continue;
		const std::string rel = all[f];
		bool matched = !filtered;
		for (size_t m = 0; m < opt.Match.size() && !matched; ++m)
			matched = rel.find(opt.Match[m]) != std::string::npos;
		if (!matched) continue;
		++files;
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy = m_Scratch.dir() + "files/" + NLMISC::toString("%u_", (uint32)f) + NLMISC::CFile::getFilename(rel);
		if (!copyTo(m_Graphics + rel, copy))
		{
			ADD_FAILURE() << rel << ": cannot copy";
			continue;
		}
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		if (!doc || !doc->isLoaded())
		{
			++loadFailures;
			std::cout << "PROPERTY " << rel << " load-failed" << std::endl;
			NLMISC::CFile::deleteFile(copy);
			continue;
		}
		CMaxBackend *backend = maxBackend(doc);
		std::vector<TNodeId> nel;
		uint nelNodes = 0;
		QString notWritable;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			if (doc->node(ids[i])->kind() != NodeNel) continue;
			++nelNodes;
			QString why;
			if (doc->canEdit(ids[i], &why) && backend->materialWritable(ids[i], &why)) nel.push_back(ids[i]);
			else if (notWritable.isEmpty()) notWritable = why;
		}
		if (doc->readOnly()) ++readOnly;
		if (nel.empty())
		{
			std::cout << "PROPERTY " << rel << " no-writable-nel nel=" << nelNodes << (notWritable.isEmpty() ? std::string() : " first: " + toUtf8(notWritable))
			          << (doc->readOnly() ? " read-only: " + toUtf8(doc->readOnlyReason()) : std::string()) << std::endl;
			session.close(doc);
			NLMISC::CFile::deleteFile(copy);
			continue;
		}
		++withNel;
		const std::vector<uint8> original = bytesOf(copy);
		std::mt19937 rng(opt.Seed * 7919 + (uint32)f);
		// A few allowed edits on random materials
		const uint wanted = 1 + rng() % 6;
		std::set<TNodeId> editedNodes;
		uint done = 0;
		std::string log;
		const std::vector<CParamInfo> &rows = paramCatalogue();
		const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
		for (uint tries = 0; tries < 200 && done < wanted; ++tries)
		{
			const TNodeId id = nel[rng() % nel.size()];
			const uint what = rng() % 10;
			QString why;
			bool ok = false;
			std::string what_;
			if (what == 0 && backend->paramWritable(id, CParamKey(P_iShaderType)))
			{
				const sint32 t = 1 + (sint32)(rng() % paramInfo(P_iShaderType).Items.size());
				ok = doc->setShaderType(id, t, &why);
				what_ = NLMISC::toString("shader=%d", t);
			}
			else if (what == 1 && backend->nameWritable(id))
			{
				ok = doc->rename(id, doc->node(id)->name() + "_p", &why);
				what_ = "rename";
			}
			else if (what == 2)
			{
				const uint s = rng() % NumTextureSlots;
				const uint c = rng() % NumTexMatCoords;
				CParamTrack t = doc->node(id)->params().Slots[s].Tracks[c];
				if (!t.Keys.empty() && backend->trackWritable(id, s, (TTexMatCoord)c))
				{
					t.Keys[rng() % t.Keys.size()].Value += 0.25f;
					ok = doc->setTrack(id, s, (TTexMatCoord)c, t, 0, &why);
					what_ = NLMISC::toString("track%u.%u", s + 1, c);
				}
			}
			else if (what == 3)
			{
				const uint s = rng() % NumTextureSlots;
				if (backend->texMapKindWritable(id, s, TexMapNone) && doc->node(id)->params().Slots[s].Kind != TexMapNone)
				{
					ok = doc->setTexMapKind(id, s, TexMapNone, &why);
					what_ = NLMISC::toString("clear%u", s + 1);
				}
			}
			else
			{
				CParamKey key;
				if (what < 7) key = CParamKey(rows[rng() % rows.size()].Id);
				else key = CParamKey(textureParam((uint)(rng() % NumTextureSlots)), fields[rng() % fields.size()].Id);
				const CParamInfo &info = paramInfo(key.Param);
				if ((!key.isTexField() && info.Type == ParamTexMap) || (key.isTexField() && key.Field == TexFieldKind)) continue;
				if (!backend->paramWritable(id, key)) continue;
				CParamValue v;
				if (!key.isTexField()) v = randomScalar(info, getValue(doc->node(id)->params(), key), rng);
				else if (!randomTexField(key.Field, getValue(doc->node(id)->params(), key), rng, v)) continue;
				ok = doc->setParam(id, key, v, 0, &why);
				what_ = info.Name + (key.isTexField() ? "." + texFieldInfo(key.Field).Name : std::string()) + "=" + v.toString();
			}
			if (ok && doc->isDirty())
			{
				++done;
				editedNodes.insert(id);
				log += " [" + toUtf8(doc->node(id)->name()) + ": " + what_ + "]";
			}
		}
		if (!doc->isDirty())
		{
			std::cout << "PROPERTY " << rel << " no-edit" << std::endl;
			session.close(doc);
			NLMISC::CFile::deleteFile(copy);
			continue;
		}
		edits += done;
		doc->flushRebuild();
		// What each edited material needs rebuilt (the document's rules)
		std::map<TNodeId, uint32> rebuildOf;
		for (std::set<TNodeId>::const_iterator it = editedNodes.begin(); it != editedNodes.end(); ++it)
		{
			const CMaterialParams *loaded = doc->loadedParams(*it);
			if (!loaded) continue;
			SParamsDiff diff = diffParams(*loaded, doc->node(*it)->params());
			SMaterialChange change;
			change.Node = *it;
			diff.fill(change);
			rebuildOf[*it] = backend->refineRebuild(*doc, change, genericRebuild(*loaded, doc->node(*it)->params(), diff));
		}
		QString error;
		QStringList unwritable = backend->unwritableChanges(*doc);
		if (!unwritable.isEmpty() || doc->save(SaveIfUnchangedOnDisk, &error) != SaveOk)
		{
			++saveFailures;
			ADD_FAILURE() << rel << ": an allowed edit did not save: " << toUtf8(unwritable.isEmpty() ? error : unwritable.join("; "));
			std::cout << "PROPERTY " << rel << " save-failed " << toUtf8(unwritable.isEmpty() ? error : unwritable.join("; ")) << std::endl;
			session.close(doc);
			NLMISC::CFile::deleteFile(copy);
			NLMISC::CFile::deleteFile(copy + ".bak");
			continue;
		}
		++saves;
		bool reloadOk = true;
		{
			CSession other;
			init(other);
			CDocument *reloaded = other.open(doc->path(), OpenBlocking);
			QString difference;
			reloadOk = reloaded && reloaded->isLoaded() && reloaded->contentEquals(*doc, &difference);
			if (!reloadOk)
			{
				++reloadFailures;
				ADD_FAILURE() << rel << ": the reloaded file differs: " << toUtf8(difference);
			}
			if (reloaded) other.close(reloaded);
		}
		// The exporter on the original and on the saved file: only the shapes that use an edited
		// material differ, and those only in their materials unless an edit rebuilds the mesh
		std::string exportNote;
		{
			SExport a, b;
			runExporter(m_Graphics + rel, m_Scratch.dir() + "export_a/", false, a);
			runExporter(copy, m_Scratch.dir() + "export_b/", false, b);
			if (a.Code != b.Code || a.Shapes.size() != b.Shapes.size())
			{
				++exportFailures;
				exportNote = NLMISC::toString(" export-codes=%d/%d shapes=%u/%u", a.Code, b.Code, (uint32)a.Shapes.size(), (uint32)b.Shapes.size());
				if (a.Code != 0 && a.Code == b.Code) --exportFailures; // the original does not export either
			}
			// The shapes that use the edited nodes, and those whose mesh an edit rebuilds
			std::set<std::string> using_, rebuilt;
			for (std::set<TNodeId>::const_iterator it = editedNodes.begin(); it != editedNodes.end(); ++it)
			{
				std::vector<int> s = doc->shapesUsing(*it);
				for (size_t k = 0; k < s.size(); ++k)
				{
					const std::string name = NLMISC::toLowerAscii(toUtf8(doc->shapes()[s[k]].Name)) + ".shape";
					using_.insert(name);
					if (rebuildOf[*it] & RebuildShape) rebuilt.insert(name);
				}
			}
			for (std::map<std::string, std::string>::const_iterator it = a.Shapes.begin(); it != a.Shapes.end(); ++it)
			{
				std::map<std::string, std::string>::const_iterator jt = b.Shapes.find(it->first);
				if (jt == b.Shapes.end() || jt->second == it->second) continue;
				if (!using_.count(it->first))
				{
					++otherShapeDiffs;
					ADD_FAILURE() << rel << ": shape " << it->first << " differs but uses no edited material";
					exportNote += " other-shape-differs:" + it->first;
					continue;
				}
				NLMISC::CSmartPtr<NL3D::IShape> shape = loadShape(it->second);
				if (!dynamic_cast<NL3D::CMeshBase *>(shape.getPtr())) ++notMesh;
				else if (differOnlyInMaterials(it->second, jt->second)) ++materialOnly;
				else if (rebuilt.count(it->first)) ++shapeRebuilds;
				else
				{
					++otherShapeDiffs;
					ADD_FAILURE() << rel << ": shape " << it->first << " differs beyond its materials, and no edit rebuilds its mesh";
					exportNote += " beyond-materials:" + it->first;
				}
			}
		}
		// Undo everything: the original bytes again
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		if (doc->isDirty() && doc->save(SaveIfUnchangedOnDisk, &error) != SaveOk) ADD_FAILURE() << rel << ": the undo save failed: " << toUtf8(error);
		if (bytesOf(copy) != original)
		{
			++undoFailures;
			ADD_FAILURE() << rel << ": undoing every edit and saving does not give the original file";
		}
		std::cout << "PROPERTY " << rel << " edits=" << done << " materials=" << editedNodes.size() << " saved reload=" << (reloadOk ? "ok" : "FAIL") << exportNote << std::endl;
		std::cout << "PROPERTY-EDITS" << log << std::endl;
		session.close(doc);
		NLMISC::CFile::deleteFile(copy);
		NLMISC::CFile::deleteFile(copy + ".bak");
	}
	std::cout << "PROPERTY SUMMARY seed=" << opt.Seed << " shard=" << opt.Shard << "/" << opt.Shards << " files=" << files << " load-failed=" << loadFailures
	          << " with-writable-nel=" << withNel << " read-only=" << readOnly << " edits=" << edits << " saves=" << saves << " save-failed=" << saveFailures
	          << " reload-failed=" << reloadFailures << " export-differs=" << exportFailures << " other-shapes-differ=" << otherShapeDiffs
	          << " edited-shapes-material-only=" << materialOnly << " edited-shapes-rebuilt=" << shapeRebuilds << " edited-not-mesh=" << notMesh
	          << " undo-not-identical=" << undoFailures << std::endl;
}

namespace {

/// A reason without the names it quotes, for counting
std::string reasonKind(const QString &reason)
{
	std::string s = toUtf8(reason), out;
	bool inQuote = false;
	for (size_t i = 0; i < s.size(); ++i)
	{
		if (s[i] == '\'')
		{
			inQuote = !inQuote;
			if (!inQuote) out += "'*'";
			continue;
		}
		if (!inQuote) out += s[i];
	}
	for (size_t i = 0; i < out.size(); ++i)
		if (out[i] >= '0' && out[i] <= '9') out[i] = '#';
	return out.substr(0, 150);
}

struct STally
{
	uint Yes, No;
	std::map<std::string, uint> Reasons;
	STally()
	    : Yes(0)
	    , No(0)
	{
	}
	void add(bool ok, const QString &why)
	{
		if (ok) ++Yes;
		else
		{
			++No;
			++Reasons[reasonKind(why)];
		}
	}
};

} // namespace

// What the writer can write over a sample of the folder (same options as the property test): per
// key the materials where it can, and the reasons where it cannot. Opens the files of the folder
// read-only; prints a table.
TEST_F(CUTMtledDocMaxSave, DISABLED_CorpusWritability)
{
	const SPropertyOptions opt = propertyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max") all.push_back(files[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	std::map<std::string, STally> keys;
	STally materials, files;
	uint withNel = 0;
	for (size_t f = 0; f < all.size() && withNel < opt.Count; ++f)
	{
		CSession session;
		ASSERT_TRUE(init(session));
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + all[f]), OpenBlocking);
		if (!doc || !doc->isLoaded())
		{
			if (doc) session.close(doc);
			continue;
		}
		files.add(!doc->readOnly(), doc->readOnlyReason());
		CMaxBackend *backend = maxBackend(doc);
		const std::vector<TNodeId> ids = doc->nodeIds();
		bool any = false;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (n->kind() != NodeNel) continue;
			any = true;
			QString why;
			const bool ok = backend->materialWritable(ids[i], &why);
			materials.add(ok, why);
			if (!ok) continue;
			keys["(name)"].add(backend->nameWritable(ids[i], &why), why);
			const std::vector<CParamInfo> &rows = paramCatalogue();
			for (size_t r = 0; r < rows.size(); ++r)
			{
				if (rows[r].Type == ParamTexMap || rows[r].Since > n->params().Version) continue;
				std::string name = rows[r].Name;
				if (rows[r].Slot >= 0 && rows[r].Block != BlockTextures) name = name.substr(0, name.size() - 1) + "N";
				keys[name].add(backend->paramWritable(ids[i], CParamKey(rows[r].Id), &why), why);
			}
			for (uint s = 0; s < NumTextureSlots; ++s)
			{
				const CTextureSlot &slot = n->params().Slots[s];
				if (slot.Kind == TexMapNone) continue;
				const std::string kind = slot.Kind == TexMapBitmap ? "bitmap" : (slot.Kind == TexMapMultiBitmap ? "multi" : "other");
				keys["slot." + kind + ".clear"].add(backend->texMapKindWritable(ids[i], s, TexMapNone, &why), why);
				const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
				for (size_t k = 0; k < fields.size(); ++k)
				{
					const TTexField field = fields[k].Id;
					if (field == TexFieldKind || field == TexFieldClassName || (field >= TexFieldCubeFile1 && field < TexFieldCubeFile1 + (int)NumCubeFaces)) continue;
					if (slot.Kind != TexMapMultiBitmap && field >= TexFieldMultiFile1 && field < TexFieldMultiFile1 + (int)NumMultiBitmapFiles) continue;
					keys["slot." + kind + "." + fields[k].Name].add(backend->paramWritable(ids[i], CParamKey(textureParam(s), field), &why), why);
				}
				for (uint c = 0; c < NumTexMatCoords; ++c)
					if (!slot.Tracks[c].Keys.empty())
						keys["track." + std::string(slot.Tracks[c].Interpolation == CParamTrack::Linear ? "linear" : "bezier")].add(backend->trackWritable(ids[i], s, (TTexMatCoord)c, &why), why);
			}
		}
		if (any) ++withNel;
		session.close(doc);
	}
	std::cout << "WRITABILITY files=" << (files.Yes + files.No) << " read-only=" << files.No << " with-nel=" << withNel << " nel-materials=" << (materials.Yes + materials.No)
	          << " writable=" << materials.Yes << std::endl;
	for (std::map<std::string, uint>::const_iterator it = files.Reasons.begin(); it != files.Reasons.end(); ++it)
		std::cout << "WRITABILITY   read-only " << it->second << " x " << it->first << std::endl;
	for (std::map<std::string, uint>::const_iterator it = materials.Reasons.begin(); it != materials.Reasons.end(); ++it)
		std::cout << "WRITABILITY   material " << it->second << " x " << it->first << std::endl;
	for (std::map<std::string, STally>::const_iterator it = keys.begin(); it != keys.end(); ++it)
	{
		std::cout << "WRITABILITY " << it->first << " " << it->second.Yes << "/" << (it->second.Yes + it->second.No) << std::endl;
		for (std::map<std::string, uint>::const_iterator r = it->second.Reasons.begin(); r != it->second.Reasons.end(); ++r)
			std::cout << "WRITABILITY   " << r->second << " x " << r->first << std::endl;
	}
}

// What the page of a Standard material can write of its maps, over a sample of the folder (same options as the
// property test): per key the Standard materials where it can, and the reasons where it cannot, with the first files
// of each kind of map. Opens the files of the folder read-only; prints a table.
TEST_F(CUTMtledDocMaxSave, DISABLED_CorpusStandardMaps)
{
	const SPropertyOptions opt = propertyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> found;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, found);
		for (size_t i = 0; i < found.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(found[i])) == "max") all.push_back(found[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	std::map<std::string, STally> keys;
	std::map<std::string, std::vector<std::string>> examples;
	STally materials;
	uint withStandard = 0, opened = 0;
	for (size_t f = 0; f < all.size() && withStandard < opt.Count; ++f)
	{
		CSession session;
		ASSERT_TRUE(init(session));
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + all[f]), OpenBlocking);
		if (!doc || !doc->isLoaded())
		{
			if (doc) session.close(doc);
			continue;
		}
		++opened;
		const std::vector<TNodeId> ids = doc->nodeIds();
		bool any = false;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = doc->node(ids[i]);
			if (n->kind() != NodeStandard) continue;
			QString why;
			const bool editable = doc->canEdit(ids[i], &why);
			materials.add(editable, why);
			if (!editable) continue;
			any = true;
			const CMaterialParams &p = n->params();
			const bool onShape = !doc->shapesUsing(ids[i]).empty();
			std::string kinds;
			const char *names[3] = { "diffuse", "specular", "opacity" };
			const CParamKey enables[3] = { CParamKey(enableSlotParam(0)), CParamKey(enableSlotParam(1)), CParamKey(StandardOpacityMapEnabled) };
			const bool present[3] = { p.Slots[0].Kind != TexMapNone, p.Slots[1].Kind != TexMapNone, p.OpacityMap.Present };
			for (uint m = 0; m < 3; ++m)
			{
				if (!present[m]) continue;
				const bool ok = doc->canEditParam(ids[i], enables[m], &why);
				keys[std::string(names[m]) + ".enable"].add(ok, why);
				if (ok && onShape) kinds += std::string(kinds.empty() ? "" : "+") + names[m];
			}
			if (p.Slots[0].Kind == TexMapBitmap || p.Slots[0].Kind == TexMapMultiBitmap)
			{
				const std::string kind = p.Slots[0].Kind == TexMapBitmap ? "bitmap" : "multi";
				const bool file = doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldFile), &why);
				keys["diffuse." + kind + ".file"].add(file, why);
				keys["diffuse." + kind + ".uTiling"].add(doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldUTiling), &why), why);
				keys["diffuse." + kind + ".cropApply"].add(doc->canEditParam(ids[i], CParamKey(textureParam(0), TexFieldCropApply), &why), why);
				if (file && onShape) kinds += "+file";
			}
			else if (p.Slots[0].Kind != TexMapNone)
				++keys["diffuse.other " + p.Slots[0].ClassName].Yes;
			if (!kinds.empty() && examples[kinds].size() < 4) examples[kinds].push_back(all[f] + " '" + toUtf8(n->name()) + "'");
		}
		if (any) ++withStandard;
		session.close(doc);
	}
	std::cout << "STANDARD MAPS files=" << opened << " with-editable-standard=" << withStandard << " standard-materials=" << (materials.Yes + materials.No)
	          << " editable=" << materials.Yes << std::endl;
	for (std::map<std::string, uint>::const_iterator it = materials.Reasons.begin(); it != materials.Reasons.end(); ++it)
		std::cout << "STANDARD MAPS   material " << it->second << " x " << it->first << std::endl;
	for (std::map<std::string, STally>::const_iterator it = keys.begin(); it != keys.end(); ++it)
	{
		std::cout << "STANDARD MAPS " << it->first << " " << it->second.Yes << "/" << (it->second.Yes + it->second.No) << std::endl;
		for (std::map<std::string, uint>::const_iterator r = it->second.Reasons.begin(); r != it->second.Reasons.end(); ++r)
			std::cout << "STANDARD MAPS   " << r->second << " x " << r->first << std::endl;
	}
	for (std::map<std::string, std::vector<std::string>>::const_iterator it = examples.begin(); it != examples.end(); ++it)
		for (size_t i = 0; i < it->second.size(); ++i)
			std::cout << "STANDARD MAPS example " << it->first << ": " << it->second[i] << std::endl;
}

namespace {

/// The placement of the Bitmap of a texmap (of the Bitmap a NeL Multi Bitmap extends); NULL for another texmap
const PIPELINE::MAX::BUILTIN::CStdUVGen *placementOf(PIPELINE::MAX::CSceneClass *texmap)
{
	PIPELINE::MAX::BUILTIN::CNelMultiBitmap *multi = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMultiBitmap *>(texmap);
	PIPELINE::MAX::BUILTIN::CBitmapTex *bitmap = multi ? multi->bitmap() : dynamic_cast<PIPELINE::MAX::BUILTIN::CBitmapTex *>(texmap);
	return bitmap ? bitmap->placement() : nullptr;
}

/// What a map of a Standard material shows of a texmap: 0 nothing, 1 the texmap itself, 2 a copy (another Bitmap with
/// the same placement), 3 another map
uint shownAs(PIPELINE::MAX::CSceneClass *shown, PIPELINE::MAX::CSceneClass *texmap)
{
	if (!shown) return 0;
	if (shown == texmap) return 1;
	const PIPELINE::MAX::BUILTIN::CBitmapTex *copy = dynamic_cast<const PIPELINE::MAX::BUILTIN::CBitmapTex *>(shown);
	const PIPELINE::MAX::BUILTIN::CStdUVGen *placement = placementOf(texmap);
	return copy && placement && copy->placement() == placement ? 2 : 3;
}

/// Whether a copy shows the crop and the name of the texmap it copies
void copyDiffers(PIPELINE::MAX::CSceneClass *copy, PIPELINE::MAX::CSceneClass *texmap, bool &crop, bool &name)
{
	CTextureSlot a, b;
	std::vector<std::string> said;
	MATBUILD::extractTexMapObject(copy, a, said);
	MATBUILD::extractTexMapObject(texmap, b, said);
	crop = a.CropApply != b.CropApply || a.CropU != b.CropU || a.CropV != b.CropV || a.CropW != b.CropW || a.CropH != b.CropH;
	name = a.Name != b.Name;
}

} // namespace

// Which files of a sample of the folder hold a Standard material (no material under a NeL Material) with an Opacity
// or a Specular map, read with the library alone (no shape is built): the counts, and the first files of each. Of
// those with a Diffuse map: what their Ambient map shows of it (the same texmap, or a Bitmap with the same placement,
// with the enable of the Diffuse map or another; the save writes no Ambient map of such a material, which none of the
// folder has), and which other map slots show the Diffuse map's texmap. Of the NeL Materials: what the diffuse and the
// ambient map of the Standard material under each show of texture slot 1, and whether a copy has the crop and the
// name of the slot's texmap. And over every map slot of every Standard material, apart for those under a NeL
// Material: the bit of the slot in the mask of the Texmaps object against whether the slot holds a map and whether
// it is on, with the first slots where the bit is not the enable.
TEST_F(CUTMtledDocMaxSave, DISABLED_CorpusStandardMapsScan)
{
	const SPropertyOptions opt = propertyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> found;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, found);
		for (size_t i = 0; i < found.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(found[i])) == "max") all.push_back(found[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	uint files = 0, standards = 0, withDiffuse = 0, withOpacity = 0, withSpecular = 0, opacityOn = 0, specularOn = 0, printed = 0;
	// [under a NeL Material][holds a map][is on][mask bit]
	uint mask[2][2][2][2] = {};
	uint slotsNotRead = 0, exceptions = 0;
	// the Ambient map of a Standard material that has a Diffuse map: [shownAs][the enable of the Diffuse map]; of the
	// copies, those with another crop or name
	uint ambient[4][2] = {}, ambientCopyCrop = 0, ambientCopyName = 0, ambientPrinted = 0;
	// the other map slots of such a material that show the Diffuse map's texmap, by slot
	std::map<uint, uint> sharing;
	uint sharingPrinted = 0;
	// of the NeL Materials with a texmap in slot 1: what the diffuse ([0]) and the ambient map ([1]) of the Standard
	// material under it show of it [shownAs]; of the copies, those with another crop or name
	uint nelMaterials = 0, nelShown[2][4] = {}, nelCopyCrop[2] = {}, nelCopyName[2] = {}, nelPrinted = 0;
	for (size_t f = 0; f < all.size() && files < opt.Count; ++f)
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(m_Graphics + all[f], err) || !file.scene()) continue;
		++files;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		std::set<const PIPELINE::MAX::CSceneClass *> underNel;
		PIPELINE::MAX::SScriptClassDef def;
		std::string defError;
		const bool haveDef = file.config() && PIPELINE::MAX::BUILTIN::CNelMaterial::definition(*file.config(), def, defError);
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			const PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<const PIPELINE::MAX::BUILTIN::CNelMaterial *>(container->getByStorageIndex(i));
			if (!nel) continue;
			underNel.insert(nel->delegate());
			std::string slotError;
			PIPELINE::MAX::CSceneClass *slot1 = haveDef ? dynamic_cast<PIPELINE::MAX::CSceneClass *>(nel->texture(def, 0, slotError)) : nullptr;
			const PIPELINE::MAX::BUILTIN::CStdMat2 *del = nel->standardDelegate();
			if (!slot1 || !del) continue;
			++nelMaterials;
			const uint maps[2] = { PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse, PIPELINE::MAX::BUILTIN::CStdMat2::MapAmbient };
			for (uint m = 0; m < 2; ++m)
			{
				bool on = false;
				PIPELINE::MAX::CSceneClass *shown = nullptr;
				if (!PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(del, maps[m], on, shown)) shown = nullptr;
				const uint as = shownAs(shown, slot1);
				++nelShown[m][as];
				if (as != 2) continue;
				bool crop = false, name = false;
				copyDiffers(shown, slot1, crop, name);
				nelCopyCrop[m] += crop ? 1 : 0;
				nelCopyName[m] += name ? 1 : 0;
				if ((crop || name) && nelPrinted++ < 16)
					std::cout << "STANDARD SCAN nel copy " << all[f] << " '" << nel->name() << "' " << (m == 0 ? "diffuse" : "ambient") << " map: a copy of texture slot 1 with "
					          << (crop ? "another crop" : "the crop") << " and " << (name ? "another name" : "the name") << std::endl;
			}
		}
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(container->getByStorageIndex(i));
			if (!standard) continue;
			const uint nelSide = underNel.count(standard) ? 1 : 0;
			for (uint slot = 0; slot < PIPELINE::MAX::BUILTIN::CStdMat2::mapCountOf(standard); ++slot)
			{
				bool enabled = false, bit = false;
				PIPELINE::MAX::CSceneClass *texmap = nullptr;
				PIPELINE::MAX::BUILTIN::CReferenceMaker *reference = nullptr;
				if (!standard->mapState(slot, enabled, texmap, reference, bit))
				{
					++slotsNotRead;
					continue;
				}
				++mask[nelSide][texmap ? 1 : 0][enabled ? 1 : 0][bit ? 1 : 0];
				if (enabled != bit && exceptions++ < 16)
					std::cout << "STANDARD SCAN mask " << all[f] << " '" << standard->name() << "' slot " << slot << (texmap ? " holds a map" : " holds no map")
					          << (enabled ? ", on" : ", off") << (bit ? ", bit set" : ", bit clear") << (nelSide ? " (under a NeL Material)" : "") << std::endl;
			}
			if (nelSide) continue;
			++standards;
			bool diffuseOn = false;
			PIPELINE::MAX::CSceneClass *diffuse = nullptr;
			if (PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(standard, PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse, diffuseOn, diffuse) && diffuse)
			{
				for (uint slot = 0; slot < PIPELINE::MAX::BUILTIN::CStdMat2::mapCountOf(standard); ++slot)
				{
					bool on = false;
					PIPELINE::MAX::CSceneClass *shown = nullptr;
					if (slot == PIPELINE::MAX::BUILTIN::CStdMat2::MapDiffuse || !PIPELINE::MAX::BUILTIN::CStdMat2::mapOf(standard, slot, on, shown)) continue;
					if (slot == PIPELINE::MAX::BUILTIN::CStdMat2::MapAmbient)
					{
						const uint as = shownAs(shown, diffuse);
						++ambient[as][shown && on == diffuseOn ? 1 : 0];
						bool crop = false, name = false;
						if (as == 2) copyDiffers(shown, diffuse, crop, name);
						ambientCopyCrop += crop ? 1 : 0;
						ambientCopyName += name ? 1 : 0;
						if ((as == 1 || as == 2) && ambientPrinted++ < 16)
							std::cout << "STANDARD SCAN ambient " << all[f] << " '" << standard->name() << "' shows " << (as == 1 ? "the Diffuse map's texmap" : "a copy of it")
							          << (on == diffuseOn ? ", with its enable" : ", with another enable") << (crop ? ", another crop" : "") << (name ? ", another name" : "")
							          << std::endl;
						continue;
					}
					if (shown != diffuse) continue;
					++sharing[slot];
					if (sharingPrinted++ < 16)
						std::cout << "STANDARD SCAN shared " << all[f] << " '" << standard->name() << "' the " << PIPELINE::MAX::BUILTIN::CStdMat2::mapName(slot)
						          << " map (slot " << slot << ") shows the Diffuse map's texmap" << (on ? ", on" : ", off") << std::endl;
				}
			}
			CMaterialParams p;
			CMaxMaterialWriter::readStandardMaps(standard, p);
			withDiffuse += p.Slots[0].Kind != TexMapNone ? 1 : 0;
			withOpacity += p.OpacityMap.Present ? 1 : 0;
			withSpecular += p.Slots[1].Kind != TexMapNone ? 1 : 0;
			opacityOn += p.OpacityMap.Present && p.OpacityMap.Enabled ? 1 : 0;
			specularOn += p.Slots[1].Kind != TexMapNone && p.Slots[1].Enabled ? 1 : 0;
			if ((p.OpacityMap.Present || p.Slots[1].Kind != TexMapNone) && printed < 40)
			{
				++printed;
				std::cout << "STANDARD SCAN " << all[f] << " '" << standard->name() << "' diffuse=" << (int)p.Slots[0].Kind << (p.Slots[0].Enabled ? " on" : " off")
				          << " opacity=" << (p.OpacityMap.Present ? p.OpacityMap.ClassName : std::string("none")) << (p.OpacityMap.Enabled ? " on" : " off")
				          << " specular=" << (int)p.Slots[1].Kind << (p.Slots[1].Enabled ? " on" : " off") << std::endl;
			}
		}
	}
	std::cout << "STANDARD SCAN files=" << files << " standard-materials=" << standards << " with-diffuse=" << withDiffuse << " with-opacity=" << withOpacity
	          << " (on " << opacityOn << ") with-specular=" << withSpecular << " (on " << specularOn << ")" << std::endl;
	const char *shownNames[4] = { "no map", "the same texmap", "a copy (a Bitmap with the same placement)", "another map" };
	for (uint as = 0; as < 4; ++as)
		std::cout << "STANDARD SCAN ambient of a Standard material with a Diffuse map: " << shownNames[as] << ": with the enable of the Diffuse map " << ambient[as][1]
		          << ", with another " << ambient[as][0] << std::endl;
	std::cout << "STANDARD SCAN ambient copies with another crop " << ambientCopyCrop << ", with another name " << ambientCopyName << std::endl;
	for (std::map<uint, uint>::const_iterator it = sharing.begin(); it != sharing.end(); ++it)
		std::cout << "STANDARD SCAN shared: the " << PIPELINE::MAX::BUILTIN::CStdMat2::mapName(it->first) << " map (slot " << it->first
		          << ") shows the Diffuse map's texmap in " << it->second << " Standard materials" << std::endl;
	std::cout << "STANDARD SCAN nel materials with a texmap in slot 1: " << nelMaterials << std::endl;
	for (uint m = 0; m < 2; ++m)
	{
		for (uint as = 0; as < 4; ++as)
			std::cout << "STANDARD SCAN nel " << (m == 0 ? "diffuse" : "ambient") << " map under it: " << shownNames[as] << " " << nelShown[m][as] << std::endl;
		std::cout << "STANDARD SCAN nel " << (m == 0 ? "diffuse" : "ambient") << " copies with another crop " << nelCopyCrop[m] << ", with another name " << nelCopyName[m]
		          << std::endl;
	}
	for (uint nelSide = 0; nelSide < 2; ++nelSide)
		for (uint has = 0; has < 2; ++has)
			for (uint on = 0; on < 2; ++on)
				std::cout << "STANDARD SCAN mask slots of " << (nelSide ? "Standard materials under a NeL Material" : "the other Standard materials") << ", "
				          << (has ? "with a map" : "without a map") << (on ? ", on" : ", off") << ": bit set " << mask[nelSide][has][on][1] << ", bit clear "
				          << mask[nelSide][has][on][0] << std::endl;
	std::cout << "STANDARD SCAN mask slots not read (no Texmaps object with a mask, or the slot is not stored): " << slotsNotRead << std::endl;
}

// How many maps of the folder have a placement (offset, tiling, angles) that is not the identity on a material whose
// texture matrix is not exported: every Standard material that is under no NeL Material (its Diffuse map), and a NeL
// Material without Export texture matrix (each texture slot that is on). The reference exporter plugin bakes such a
// placement into the UVs of the mesh. Read with the library alone (no shape is built), apart for the materials of the
// nodes the shape process writes a shape of (the LODs of those nodes count with them) and the others; the database
// root is the graphics folder, so that the node of an XRef object counts by the object it shows, and an XRef object
// that does not resolve fails the scan. It also counts the maps with a coordinate a controller drives, and, of the
// placed maps: who holds the map (the Standard material too, or the texture slot alone), which are of no stage that
// takes texture coordinates from the mesh, which read the UV set of an earlier slot, which are turned about U or
// V, and the settings of the placement beside its coordinates that the export leaves out, per stage that takes its
// coordinates from the mesh (as the reference exporter plugin leaves them out, unlike it, or not measured).
// MTLED_SAVE_PROPERTY: count=<files>, as for the other scans. MTLED_SCAN_OUT: a file that gets a line per map
// counted. MTLED_SCAN_EXPORTED: the listing of the .max files of the graphics folder with the processes of the
// pipeline workspace that export each (max_files.tsv: path, in_roots, exported, processes, ...); with it every count
// is given a second time for the files the shape process exports, and a listing that cannot be read, or that lacks
// a file of the folder, fails the scan. Without it the scan says that it marked nothing.
// MTLED_SCAN_LIST: a file that gets the files with a placed map on a written node, one per line.
#include "../../../pipeline_max_export_common/xref_resolve.h"

namespace {

/// What the placement scan counts, for one set of files
struct SPlacementCounts
{
	uint Files = 0;
	// [a NeL Material][on a node the shape process writes]: the materials and their maps, and those with a placement
	uint MaterialsSeen[2][2] = {}, MapsSeen[2][2] = {}, Maps[2][2] = {}, Materials[2][2] = {};
	// files with such a map [on a written node]
	uint FilesWith[2] = {};
	// of the maps counted: which part of the placement is not the identity [offset][tiling][angles]
	uint Parts[2][2][2] = {};
	// NeL Materials that export the texture matrix, their maps, and those of them with a placement
	uint MatrixMaterials = 0, MatrixMaps = 0, MatrixPlaced = 0;
	// of the maps counted on written nodes: those whose coordinates are generated
	uint Generated = 0;
	// maps with a coordinate of the placement that a controller drives [the material exports its texture matrix][on
	// a written node], and the files that hold them
	uint Animated[2][2] = {};
	std::set<std::string> AnimatedFiles[2][2];
	// of the placed maps on materials without Export texture matrix [on a written node]: by who holds the map
	// (NLMTL::TMapHolder; the Diffuse map of a Standard material counts as held by a Standard material), those of no
	// stage that takes texture coordinates from the mesh, and those that read the UV set of an earlier slot
	uint Holder[3][2] = {}, NoStage[2] = {}, ReadsEarlier[2] = {};
	std::set<std::string> SlotAloneFiles[2];
	// of those a Standard material holds too: the ones it holds in map slots that are off alone
	uint StandardOff[2] = {};
	// of the placed maps: those turned about U or V, and of them those whose turn is no half turn (the third
	// coordinate of the map channel comes into the texture coordinates)
	uint TurnUV[2] = {}, TurnUVNotHalf[2] = {};
	// maps of a stage that takes its coordinates from the mesh whose placement stores a setting that is not read, by
	// the settings [on a written node], and the files
	std::map<std::string, uint> Unread[2];
	std::set<std::string> UnreadFiles[2];
};

/// The processes of the pipeline workspace that export each .max file, from the listing (lower-case path, '/')
bool readExportedListing(const std::string &path, std::map<std::string, std::string> &processes, std::string &error)
{
	std::ifstream in(path.c_str());
	if (!in.is_open())
	{
		error = "the listing '" + path + "' (MTLED_SCAN_EXPORTED) cannot be opened";
		return false;
	}
	std::string line;
	const std::string header = "path\tin_roots\texported\tprocesses";
	if (!std::getline(in, line) || line.compare(0, header.size(), header) != 0)
	{
		error = "the listing '" + path + "' (MTLED_SCAN_EXPORTED) does not start with the columns path, in_roots, exported, processes: it is not a max_files.tsv";
		return false;
	}
	while (std::getline(in, line))
	{
		// (a file no process exports has an empty field there: the fields are kept as they are)
		std::vector<std::string> columns;
		NLMISC::explode(line, std::string("\t"), columns, false);
		if (columns.size() < 4)
			continue;
		if (columns[2] != "yes" && columns[2] != "no")
		{
			error = "the listing '" + path + "' says neither yes nor no for '" + columns[0] + "'";
			return false;
		}
		processes[NLMISC::toLowerAscii(columns[0])] = columns[3];
	}
	if (processes.empty())
	{
		error = "the listing '" + path + "' (MTLED_SCAN_EXPORTED) lists no file";
		return false;
	}
	return true;
}

bool listsProcess(const std::string &processes, const std::string &process)
{
	std::vector<std::string> names;
	NLMISC::explode(processes, std::string(","), names, true);
	return std::find(names.begin(), names.end(), process) != names.end();
}

void printPlacementCounts(const std::string &title, const SPlacementCounts &c)
{
	const std::string head = "PLACEMENT SCAN [" + title + "] ";
	std::cout << head << "files=" << c.Files << std::endl;
	for (uint nel = 0; nel < 2; ++nel)
		for (uint node = 0; node < 2; ++node)
			std::cout << head << (nel ? "NeL Materials without Export texture matrix" : "Standard materials under no NeL Material")
			          << (node ? ", on a node the shape process writes" : ", on no such node") << ": materials " << c.MaterialsSeen[nel][node] << ", their maps "
			          << c.MapsSeen[nel][node] << "; maps with a placement that is not the identity " << c.Maps[nel][node] << " in " << c.Materials[nel][node]
			          << " materials" << std::endl;
	std::cout << head << "files with such a map on a node the shape process writes: " << c.FilesWith[1] << ", on no such node: " << c.FilesWith[0] << std::endl;
	for (uint o = 0; o < 2; ++o)
		for (uint t = 0; t < 2; ++t)
			for (uint a = 0; a < 2; ++a)
				if (o || t || a)
					std::cout << head << "of these maps, those with" << (o ? " an offset" : " no offset") << (t ? ", a tiling" : ", no tiling")
					          << (a ? ", an angle" : ", no angle") << ": " << c.Parts[o][t][a] << std::endl;
	std::cout << head << "NeL Materials that export the texture matrix (not counted): " << c.MatrixMaterials << ", their maps " << c.MatrixMaps
	          << ", of which with a placement that is not the identity " << c.MatrixPlaced << std::endl;
	std::cout << head << "of the maps counted on written nodes, those with generated coordinates (no placement reaches the mesh): " << c.Generated << std::endl;
	for (uint m = 0; m < 2; ++m)
		for (uint node = 0; node < 2; ++node)
			std::cout << head << "maps with a coordinate of the placement that a controller drives, on a material that "
			          << (m ? "exports its texture matrix" : "does not export its texture matrix") << (node ? ", on a node the shape process writes: " : ", on no such node: ")
			          << c.Animated[m][node] << " in " << c.AnimatedFiles[m][node].size() << " files" << std::endl;
	for (uint node = 0; node < 2; ++node)
	{
		const char *where = node ? ", on a node the shape process writes: " : ", on no such node: ";
		std::cout << head << "of the placed maps" << where << "a Standard material holds the map too " << c.Holder[NLMTL::MapHolderStandardToo][node]
		          << ", the texture slot alone holds it " << c.Holder[NLMTL::MapHolderSlotAlone][node] << " (in " << c.SlotAloneFiles[node].size()
		          << " files), not known " << c.Holder[NLMTL::MapHolderNotKnown][node] << "; of no stage that takes texture coordinates from the mesh "
		          << c.NoStage[node] << "; reading the UV set of an earlier slot " << c.ReadsEarlier[node] << std::endl;
		std::cout << head << "of the placed maps" << where << "held by the Standard material in map slots that are off alone " << c.StandardOff[node]
		          << "; turned about U or V " << c.TurnUV[node] << ", of which by another turn than a half turn " << c.TurnUVNotHalf[node] << std::endl;
		uint unread = 0;
		for (std::map<std::string, uint>::const_iterator it = c.Unread[node].begin(); it != c.Unread[node].end(); ++it)
			unread += it->second;
		std::cout << head << "maps of a stage with texture coordinates of the mesh whose placement stores a setting that is not exported" << where << unread << " in "
		          << c.UnreadFiles[node].size() << " files" << std::endl;
		for (std::map<std::string, uint>::const_iterator it = c.Unread[node].begin(); it != c.Unread[node].end(); ++it)
			std::cout << head << "  " << it->first << ": " << it->second << std::endl;
	}
}

} // namespace

TEST_F(CUTMtledDocMaxSave, DISABLED_CorpusPlacementScan)
{
	using PIPELINE::MAX::CSceneClass;
	const SPropertyOptions opt = propertyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> found;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, found);
		for (size_t i = 0; i < found.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(found[i])) == "max") all.push_back(found[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	// which files the pipeline workspace exports, when a listing is given
	std::map<std::string, std::string> listing;
	const bool marked = !qEnvironmentVariableIsEmpty("MTLED_SCAN_EXPORTED");
	if (marked)
	{
		std::string error;
		ASSERT_TRUE(readExportedListing(qEnvironmentVariable("MTLED_SCAN_EXPORTED").toStdString(), listing, error)) << error;
	}
	// an XRef object shows the object of another file: resolved under the graphics folder, as the exporters do
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	SPlacementCounts total, shapeExported;
	uint filesNotRead = 0, printed = 0, notListed = 0, unresolved = 0;
	std::vector<std::string> unresolvedFirst, notListedFirst;
	std::set<std::string> listedFiles[2];
	const NLMTL::CTextureSlot identity;
	// MTLED_SCAN_OUT: a line for every map with a placement or with a coordinate a controller drives, tab separated: the
	// file, the material, nel or standard, the slot, the texture, U and V offset, U and V tiling, the three angles,
	// whether the coordinates are generated, whether the material is on a node the shape process writes, whether it
	// exports its texture matrix, the processes of the workspace that export the file ("?" without a listing), the
	// coordinates a controller drives, who holds the map (standard, slot, unknown), whether the slot is a stage that
	// takes texture coordinates from the mesh, the earlier slot whose UV set it reads (0: none), and the settings of
	// the placement that are not exported
	std::ofstream scanOut;
	if (!qEnvironmentVariableIsEmpty("MTLED_SCAN_OUT"))
		scanOut.open(qEnvironmentVariable("MTLED_SCAN_OUT").toStdString().c_str(), std::ios::out | std::ios::trunc);
	// (each file named is opened before the scan, so that one that cannot be written stops the scan before it starts;
	// MTLED_SCAN_LIST gets the files with a placed map on a written node at the end)
	const std::string scanOutPath = qEnvironmentVariable("MTLED_SCAN_OUT").toStdString();
	ASSERT_TRUE(scanOutPath.empty() || scanOut.is_open()) << "MTLED_SCAN_OUT names '" << scanOutPath << "', which cannot be written: name a file in a folder that exists";
	const std::string scanListPath = qEnvironmentVariable("MTLED_SCAN_LIST").toStdString();
	std::ofstream scanList;
	if (!scanListPath.empty())
		scanList.open(scanListPath.c_str(), std::ios::out | std::ios::trunc);
	ASSERT_TRUE(scanListPath.empty() || scanList.is_open()) << "MTLED_SCAN_LIST names '" << scanListPath << "', which cannot be written: name a file in a folder that exists";
	static const char *const trackNames[NLMTL::NumTexMatCoords] = { "U offset", "V offset", "U tiling", "V tiling", "W angle" };
	const auto animatedOf = [](const NLMTL::CTextureSlot &slot) {
		std::string list;
		for (uint c = 0; c < NLMTL::NumTexMatCoords; ++c)
		{
			if (slot.Tracks[c].empty())
				continue;
			const NLMTL::CParamTrack &t = slot.Tracks[c];
			std::string controller = t.ControllerClass;
			if (t.Interpolation == NLMTL::CParamTrack::Linear)
				controller = "Linear Float";
			else if (t.Interpolation == NLMTL::CParamTrack::Bezier)
				controller = "Bezier Float";
			// (whether a key is at frame 0, where the headless exporters take the value)
			bool at0 = false;
			for (size_t k = 0; k < t.Keys.size(); ++k)
				at0 = at0 || t.Keys[k].Time == 0;
			list += (list.empty() ? "" : ", ") + std::string(trackNames[c]) + " (" + controller + ", " + NLMISC::toString((uint)t.Keys.size()) + " keys"
			    + (t.Keys.empty() ? "" : (at0 ? ", one at frame 0" : ", none at frame 0")) + ")";
		}
		return list;
	};
	uint files = 0;
	for (size_t f = 0; f < all.size() && files < opt.Count; ++f)
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(m_Graphics + all[f], err) || !file.scene())
		{
			++filesNotRead;
			continue;
		}
		++files;
		std::string relative = all[f];
		std::replace(relative.begin(), relative.end(), '\\', '/');
		while (!relative.empty() && relative[0] == '/')
			relative.erase(0, 1);
		std::string processes = "?";
		if (marked)
		{
			std::map<std::string, std::string>::const_iterator it = listing.find(NLMISC::toLowerAscii(relative));
			if (it == listing.end())
			{
				if (notListed++ < 5)
					notListedFirst.push_back(relative);
				processes.clear();
			}
			else
				processes = it->second;
		}
		std::vector<SPlacementCounts *> into(1, &total);
		if (marked && listsProcess(processes, "shape"))
			into.push_back(&shapeExported);
		for (SPlacementCounts *c : into)
			++c->Files;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		// the materials of the nodes the shape process writes a shape of, and of their LODs: through the Multi/Sub-Object
		// materials down to the materials that are built
		MAXSHAPE::SSceneNodes nodes;
		MAXSHAPE::collectSceneNodes(container, nodes);
		std::set<const CSceneClass *> onExported;
		for (size_t n = 0; n < nodes.AllNodes.size(); ++n)
		{
			PIPELINE::MAX::BUILTIN::INode *node = nodes.AllNodes[n];
			if (!node)
				continue;
			// an XRef object that stays what it is: its source file or node was not found, and the scan would count the
			// node as one the shape process does not write
			CSceneClass *base = SCENELIB::baseObjectOf(*node, nullptr, nullptr);
			if (base && XREFRESOLVE::isXRefObject(base))
			{
				if (unresolved++ < 5)
					unresolvedFirst.push_back(relative + ": node '" + SCENELIB::nodeName(*node) + "'");
			}
			const bool lod = nodes.LodSlaveNames.count(NLMISC::toLowerAscii(SCENELIB::nodeName(*node))) != 0;
			if (!lod && !MAXSHAPE::shapeProcessExportsNode(*node, nodes))
				continue;
			std::vector<CSceneClass *> open(1, SCENELIB::materialOf(*node));
			while (!open.empty())
			{
				CSceneClass *mtl = open.back();
				open.pop_back();
				if (!mtl || !onExported.insert(mtl).second)
					continue;
				if (const PIPELINE::MAX::BUILTIN::CMultiMtl *multi = dynamic_cast<const PIPELINE::MAX::BUILTIN::CMultiMtl *>(mtl))
				{
					std::vector<PIPELINE::MAX::BUILTIN::CMtlBase *> subs;
					multi->usedSubMaterials(subs, nullptr);
					open.insert(open.end(), subs.begin(), subs.end());
				}
			}
		}
		std::set<const CSceneClass *> underNel;
		bool fileHas[2] = { false, false };
		static const char *const holderNames[3] = { "unknown", "standard", "slot" };
		// the settings of the placement that are not exported, by what the reference exporter plugin makes of them
		const auto unreadOf = [](const NLMTL::CTextureSlot &slot) {
			std::string all;
			if (!slot.Facts.UnreadPlacement.empty())
				all += "as the reference exporter plugin: " + slot.Facts.UnreadPlacement;
			if (!slot.Facts.UnreadUnlikeReference.empty())
				all += (all.empty() ? "" : "; ") + ("unlike the reference exporter plugin: " + slot.Facts.UnreadUnlikeReference);
			if (!slot.Facts.UnreadNotKnown.empty())
				all += (all.empty() ? "" : "; ") + ("not measured: " + slot.Facts.UnreadNotKnown);
			return all;
		};
		const auto scanLine = [&](const std::string &name, bool nel, uint slotNumber, const NLMTL::CTextureSlot &slot, bool exportedNode, bool matrixExported,
		                          const NLMTL::CPlacementFate &fate) {
			if (!scanOut.is_open())
				return;
			scanOut << relative << '\t' << name << '\t' << (nel ? "nel" : "standard") << '\t' << slotNumber << '\t' << slot.File << '\t' << slot.UOffset << '\t'
			        << slot.VOffset << '\t' << slot.UTiling << '\t' << slot.VTiling << '\t' << slot.UAngle << '\t' << slot.VAngle << '\t' << slot.WAngle << '\t'
			        << (slot.TexGen ? 1 : 0) << '\t' << (exportedNode ? 1 : 0) << '\t' << (matrixExported ? 1 : 0) << '\t' << processes << '\t' << animatedOf(slot)
			        << '\t' << holderNames[nel ? slot.Facts.MapHolder : NLMTL::MapHolderStandardToo] << '\t' << (fate.Used ? 1 : 0) << '\t' << (fate.ReadsSlot + 1) << '\t'
			        << unreadOf(slot) << '\n';
		};
		// (the Diffuse map of a Standard material is one stage with the coordinates of the mesh)
		const auto fateOf = [](bool nel, const NLMTL::CMaterialParams &params, uint s) {
			NLMTL::CPlacementFate fate = NLMTL::placementFate(params, s);
			if (!nel)
				fate.Used = params.Slots[s].Kind == NLMTL::TexMapBitmap || params.Slots[s].Kind == NLMTL::TexMapMultiBitmap;
			return fate;
		};
		const auto placedOf = [&identity](const NLMTL::CTextureSlot &slot, bool &offset, bool &tiling, bool &angles) {
			offset = slot.UOffset != identity.UOffset || slot.VOffset != identity.VOffset;
			tiling = slot.UTiling != identity.UTiling || slot.VTiling != identity.VTiling;
			angles = slot.UAngle != identity.UAngle || slot.VAngle != identity.VAngle || slot.WAngle != identity.WAngle;
			return offset || tiling || angles;
		};
		const auto count = [&](bool nel, bool exportedNode, const std::string &name, const NLMTL::CMaterialParams &params, uint slotCount) {
			uint here = 0;
			for (SPlacementCounts *c : into)
				++c->MaterialsSeen[nel][exportedNode];
			for (uint s = 0; s < slotCount; ++s)
			{
				const NLMTL::CTextureSlot &slot = params.Slots[s];
				if (!slot.Enabled || slot.Kind == NLMTL::TexMapNone)
					continue;
				const bool animated = !animatedOf(slot).empty();
				bool offset, tiling, angles;
				const bool placed = placedOf(slot, offset, tiling, angles);
				const NLMTL::CPlacementFate fate = fateOf(nel, params, s);
				const bool unread = fate.Used && !unreadOf(slot).empty();
				for (SPlacementCounts *c : into)
				{
					++c->MapsSeen[nel][exportedNode];
					if (animated)
					{
						++c->Animated[0][exportedNode];
						c->AnimatedFiles[0][exportedNode].insert(relative);
					}
					if (unread)
					{
						++c->Unread[exportedNode][unreadOf(slot)];
						c->UnreadFiles[exportedNode].insert(relative);
					}
				}
				if (!placed)
				{
					if (animated || unread)
						scanLine(name, nel, s + 1, slot, exportedNode, false, fate);
					continue;
				}
				++here;
				const NLMTL::TMapHolder holder = nel ? slot.Facts.MapHolder : NLMTL::MapHolderStandardToo;
				for (SPlacementCounts *c : into)
				{
					++c->Maps[nel][exportedNode];
					++c->Parts[offset][tiling][angles];
					c->Generated += exportedNode && slot.TexGen ? 1 : 0;
					++c->Holder[holder][exportedNode];
					if (holder == NLMTL::MapHolderSlotAlone)
						c->SlotAloneFiles[exportedNode].insert(relative);
					c->NoStage[exportedNode] += fate.Used ? 0 : 1;
					c->ReadsEarlier[exportedNode] += fate.ReadsSlot >= 0 ? 1 : 0;
					c->StandardOff[exportedNode] += nel && holder == NLMTL::MapHolderStandardToo && slot.Facts.StandardMapOff ? 1 : 0;
					if (slot.UAngle != 0.f || slot.VAngle != 0.f)
					{
						++c->TurnUV[exportedNode];
						c->TurnUVNotHalf[exportedNode] += std::abs(std::sin(slot.UAngle)) > 1e-4f || std::abs(std::sin(slot.VAngle)) > 1e-4f ? 1 : 0;
					}
				}
				scanLine(name, nel, s + 1, slot, exportedNode, false, fate);
				if (exportedNode && printed++ < 40)
					std::cout << "PLACEMENT SCAN " << relative << " '" << name << "' " << (nel ? "NeL Material" : "Standard material") << " slot " << (s + 1) << " '"
					          << slot.File << "': offset " << slot.UOffset << " " << slot.VOffset << ", tiling " << slot.UTiling << " " << slot.VTiling << ", angles "
					          << slot.UAngle << " " << slot.VAngle << " " << slot.WAngle << std::endl;
			}
			if (here)
			{
				for (SPlacementCounts *c : into)
					++c->Materials[nel][exportedNode];
				fileHas[exportedNode] = true;
			}
		};
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CSceneClass *object = dynamic_cast<CSceneClass *>(container->getByStorageIndex(i));
			const PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<const PIPELINE::MAX::BUILTIN::CNelMaterial *>(object);
			if (!nel)
				continue;
			underNel.insert(nel->delegate());
			NLMTL::CMaterialParams params;
			std::vector<std::string> said;
			if (!MATBUILD::extractNelMaterial(object, params, said))
				continue;
			const bool exportedNode = onExported.count(object) != 0;
			if (params.bExportTextureMatrix)
			{
				for (SPlacementCounts *c : into)
					++c->MatrixMaterials;
				for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
				{
					const NLMTL::CTextureSlot &slot = params.Slots[s];
					if (!slot.Enabled || slot.Kind == NLMTL::TexMapNone)
						continue;
					const bool animated = !animatedOf(slot).empty();
					bool offset, tiling, angles;
					const bool placed = placedOf(slot, offset, tiling, angles);
					const NLMTL::CPlacementFate fate = fateOf(true, params, s);
					const bool unread = fate.Used && !unreadOf(slot).empty();
					for (SPlacementCounts *c : into)
					{
						++c->MatrixMaps;
						c->MatrixPlaced += placed ? 1 : 0;
						if (animated)
						{
							++c->Animated[1][exportedNode];
							c->AnimatedFiles[1][exportedNode].insert(relative);
						}
						if (unread)
						{
							++c->Unread[exportedNode][unreadOf(slot)];
							c->UnreadFiles[exportedNode].insert(relative);
						}
					}
					if (placed || animated || unread)
						scanLine(nel->name(), true, s + 1, slot, exportedNode, true, fate);
				}
				continue;
			}
			count(true, exportedNode, nel->name(), params, NLMTL::NumTextureSlots);
		}
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CSceneClass *object = dynamic_cast<CSceneClass *>(container->getByStorageIndex(i));
			const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(object);
			if (!standard || underNel.count(standard))
				continue;
			// (the Diffuse map is texture slot 1: the one map the export reads the texture of)
			NLMTL::CMaterialParams params;
			CMaxMaterialWriter::readStandardMaps(standard, params);
			count(false, onExported.count(object) != 0, standard->name(), params, 1);
		}
		for (SPlacementCounts *c : into)
		{
			c->FilesWith[0] += fileHas[0] ? 1 : 0;
			c->FilesWith[1] += fileHas[1] ? 1 : 0;
		}
		for (uint node = 0; node < 2; ++node)
			if (fileHas[node])
				listedFiles[node].insert(relative);
		// (the source files of the XRef objects of this file are not kept for the next one)
		MAXSHAPE::resetSceneCaches();
	}
	std::cout << "PLACEMENT SCAN files=" << files << " (not read: " << filesNotRead << ") of " << m_Graphics << std::endl;
	printPlacementCounts("all files", total);
	if (marked)
		printPlacementCounts("files the shape process of the workspace exports", shapeExported);
	else
		std::cout << "PLACEMENT SCAN no file is marked as exported or not: MTLED_SCAN_EXPORTED names no listing (max_files.tsv)" << std::endl;
	std::cout << "PLACEMENT SCAN XRef objects that did not resolve under " << m_Graphics << ": " << unresolved << std::endl;
	for (size_t i = 0; i < unresolvedFirst.size(); ++i)
		std::cout << "PLACEMENT SCAN   not resolved: " << unresolvedFirst[i] << std::endl;
	if (scanList.is_open())
	{
		// the files with a placed map on a written node, one per line
		for (const std::string &name : listedFiles[1])
			scanList << name << '\n';
		scanList.close();
		EXPECT_FALSE(scanList.fail()) << "MTLED_SCAN_LIST: '" << scanListPath << "' was not written in full";
	}
	if (scanOut.is_open())
	{
		scanOut.close();
		EXPECT_FALSE(scanOut.fail()) << "MTLED_SCAN_OUT: '" << scanOutPath << "' was not written in full";
	}
	EXPECT_EQ(unresolved, 0u) << "XRef objects of the folder do not resolve (the first: " << (unresolvedFirst.empty() ? std::string() : unresolvedFirst[0])
	                          << "): their nodes are counted as nodes the shape process does not write, so the counts on written nodes are too low";
	EXPECT_EQ(notListed, 0u) << "files of the folder are not in the listing of MTLED_SCAN_EXPORTED (the first: " << (notListedFirst.empty() ? std::string() : notListedFirst[0])
	                         << "): make the listing again for this folder";
}

TEST(CUTMtledDocMaxSaveSample, TheFileVersionsTheWriterEdits)
{
	// the writer takes the library's rule: the Scene versions whose stored layouts the typed edits know
	std::string why;
	EXPECT_TRUE(PIPELINE::MAX::CSceneClass::layoutVersionKnown(PIPELINE::MAX::Version9, why));
	EXPECT_TRUE(PIPELINE::MAX::CSceneClass::layoutVersionKnown(PIPELINE::MAX::Version2010, why));
	EXPECT_TRUE(why.empty()) << why;
	EXPECT_FALSE(PIPELINE::MAX::CSceneClass::layoutVersionKnown(0x2004, why));
	EXPECT_NE(std::string::npos, why.find("0x200e and 0x2012, this file is 0x2004")) << why;
	// the street sample is a file of the Scene version 0x2004: the writer refuses to edit its materials,
	// naming the release that saved it and what to do, with the library's reason after it
	CScratchProject project("doc_max_save_version");
	const std::string copy = project.scratch().dir() + "street.max";
	ASSERT_TRUE(copyTo(s_Street, copy));
	PIPELINE::MAX::CMaxDocument d;
	std::string error;
	ASSERT_TRUE(d.load(copy, error)) << error;
	ASSERT_EQ(0x2004, d.sceneVersion());
	EXPECT_FALSE(PIPELINE::MAX::CSceneClass::layoutVersionKnown(d.sceneVersion(), why));
	CMaxMaterialWriter writer(d);
	std::string reason;
	ASSERT_TRUE(writer.fileWritable(reason)) << reason;
	EXPECT_FALSE(writer.materialWritable(0, reason));
	EXPECT_EQ(0u, reason.find("This file was last saved by 3ds Max 3 (Scene version 0x2004)")) << reason;
	EXPECT_NE(std::string::npos, reason.find("files last saved by 3ds Max 9 or 3ds Max 2010 only. To edit them here, open the file in 3ds Max 9 or 3ds Max 2010 and save it there")) << reason;
	EXPECT_NE(std::string::npos, reason.find(why)) << reason;
}

#endif
