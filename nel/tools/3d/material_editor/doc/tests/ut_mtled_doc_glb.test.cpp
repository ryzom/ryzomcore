/**
 * \file ut_mtled_doc_glb.test.cpp
 * \brief A glTF of the .max converter packed into a .glb (no tool of ours writes one: the tests pack the files of
 * NEL_GLTF_SAMPLE_DIR, skipped without it): opened as a file of the converter, its storage, a material edit and a
 * node property edit saved into its JSON chunk with its binary chunk kept byte for byte and the same text as the same
 * edits make in the .gltf, mesh_export of both, the export plan and the lightmap scene; a file the export refuses says
 * so at its load; a name that does not fit the bytes is said, and saved as the kind of file it is.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>

#include <nel/misc/base64.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/material.h>

#include "doc/backend.h"
#include "doc/document.h"
#include "doc/node_props.h"
#include "doc/scene_export.h"
#include "doc/scene_node.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "../../../nel_gltf/gltf_json_patch.h"
#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_build.h"
#include "../../../nel_material/material_logic.h"
#include "../../../../nel_unit_test/ut_glb_pack.h"

#include "doc_test_util.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

#ifdef NL_MTLED_WITH_ASSIMP

namespace {

/// The place a glTF without NeL data starts in, for one test
class CPreferredStorage
{
public:
	explicit CPreferredStorage(bool inFile)
	    : m_Before(preferredMetadataStorage())
	{
		setPreferredMetadataStorage(inFile);
	}
	~CPreferredStorage() { setPreferredMetadataStorage(m_Before); }

private:
	bool m_Before;
};

/// The glTF files of the .max converter in NEL_GLTF_SAMPLE_DIR up to maxBytes, smallest first; empty without it
std::vector<std::string> converterSamples(size_t maxBytes)
{
	std::vector<std::string> out;
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		return out;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::vector<std::pair<size_t, std::string>> sized;
	for (const std::string &f : files)
	{
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f)) != "gltf")
			continue;
		const size_t size = (size_t)NLMISC::CFile::getFileSize(f);
		if (size <= maxBytes)
			sized.push_back(std::make_pair(size, f));
	}
	std::sort(sized.begin(), sized.end());
	for (const std::pair<size_t, std::string> &s : sized)
		out.push_back(s.second);
	return out;
}

/// The smallest of them whose text holds what
std::string sampleWith(const std::vector<std::string> &samples, const char *what)
{
	for (const std::string &s : samples)
		if (fileText(s).find(what) != std::string::npos)
			return s;
	return std::string();
}

/// Copies a converter glTF and the .bin it names into a folder; the copy's path
std::string copyConverterFile(const std::string &gltf, const std::string &folder)
{
	NLMISC::CFile::createDirectoryTree(folder);
	const std::string copy = NLMISC::CPath::standardizePath(folder, true) + NLMISC::CFile::getFilename(gltf);
	NLMISC::CFile::copyFile(copy, gltf);
	std::string uri, without, error;
	if (NLUTGLB::gltfTextWithoutBufferUri(fileText(gltf), uri, without, error))
		NLMISC::CFile::copyFile(NLMISC::CPath::standardizePath(folder, true) + uri, NLMISC::CFile::getPath(gltf) + uri);
	return copy;
}

bool writeBytes(const std::string &path, const std::string &bytes)
{
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(path));
	FILE *f = NLMISC::nlfopen(path, "wb");
	if (!f)
		return false;
	const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	return fclose(f) == 0 && ok;
}

/// The JSON text of a .glb without the padding of its chunk, and its binary chunk; false with the reason
bool glbParts(const std::string &bytes, std::string &json, std::string &bin, std::string &error)
{
	NLGLTF::SGlbChunks chunks;
	if (!NLGLTF::readGlbChunks(bytes, chunks, error))
		return false;
	json = bytes.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin);
	while (!json.empty() && json[json.size() - 1] == ' ')
		json.erase(json.size() - 1);
	bin = chunks.HasBin ? bytes.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin) : std::string();
	return true;
}

/// The remedy of what the export cannot read of a .glb, as the reasons end
const char *const s_GlbRemedy = "Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a "
                                "\"uri\"), or export those";
/// What the export says of the buffer withRawBuffer adds, before the remedy
const char *const s_RawBufferProblem = "buffer 1 is a data URI whose data is not in base64 (\"data:<type>;base64,<data>\"): the export reads the data of a "
                                       "data URI in base64. ";

/// The byteLength of the first buffer of a glTF text, 0 for none
uint bufferLength(const std::string &json)
{
	NLGLTF::CJsonValue root;
	const NLGLTF::CJsonValue *buffers = root.parse(json) ? root.get("buffers") : nullptr;
	return buffers && buffers->isArray() && buffers->size() ? (uint)buffers->at(0)->getInt("byteLength", 0) : 0u;
}

/// A glTF text of the converter with a second buffer of raw data (a data URI not in base64, which the export does not
/// read), named by a bufferView of its own that no accessor uses
std::string withRawBuffer(const std::string &json)
{
	std::string text = json;
	const std::string::size_type buffers = text.find("\"buffers\":[");
	const std::string::size_type buffersEnd = buffers == std::string::npos ? buffers : text.find(']', buffers);
	if (buffersEnd == std::string::npos)
		return std::string();
	text.insert(buffersEnd, ",{\"byteLength\":4,\"uri\":\"data:,abcd\"}");
	const std::string::size_type views = text.find("\"bufferViews\":[");
	const std::string::size_type viewsEnd = views == std::string::npos ? views : text.find(']', views);
	if (viewsEnd == std::string::npos)
		return std::string();
	text.insert(viewsEnd, ",{\"buffer\":1,\"byteLength\":4}");
	return text;
}

/// Turns Two Sided of the first material that takes the edit, in the document; false for none
bool toggleAMaterial(CDocument *doc)
{
	// a material the view shows on a shape; of a file the export refuses, whose shapes the view does not show, any
	for (bool shown : { true, false })
	{
		for (TNodeId id : doc->topLevel())
		{
			QString reason;
			if (doc->canEdit(id, &reason) && (!shown || !doc->places(id).empty()))
				return doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(id)->params().bTwoSided));
		}
	}
	return false;
}

bool hasProblem(const std::vector<SProblem> &problems, const char *text)
{
	for (const SProblem &p : problems)
		if (p.Text.contains(text))
			return true;
	return false;
}

const SProblem *problemWith(const std::vector<SProblem> &problems, const char *text)
{
	for (const SProblem &p : problems)
		if (p.Text.contains(text))
			return &p;
	return nullptr;
}

TNodeId materialNamed(const CDocument *doc, const QString &name)
{
	for (TNodeId id : doc->nodeIds())
		if (doc->node(id)->name() == name)
			return id;
	return NoNode;
}

TSceneNodeId sceneNodeNamed(const CDocument *doc, const QString &name)
{
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name == name)
			return id;
	return NoSceneNode;
}

/// Runs mesh_export on a model into out: its exit code, the output files by name, what it wrote
int meshExport(const std::string &model, const std::string &out, std::map<std::string, std::string> &files, std::string &output)
{
	files.clear();
#ifdef MTLED_MESH_EXPORT_EXE
	QString text;
	const int code = runProgram(MTLED_MESH_EXPORT_EXE, QStringList() << "-d" << QString::fromStdString(out) << QString::fromStdString(model), &text);
	output = text.toStdString();
	std::vector<std::string> paths;
	NLMISC::CPath::getPathContent(out, true, false, true, paths, nullptr, true);
	for (const std::string &p : paths)
	{
		const std::string name = NLMISC::CFile::getFilename(p);
		if (name != "depend.log" && name != "error.log")
			files[p.substr(NLMISC::CPath::standardizePath(out, true).size())] = fileText(p);
	}
	return code;
#else
	(void)model;
	(void)out;
	output = "mesh_export is not built";
	return -1;
#endif
}

/// The edits the twin test makes in a document: a material (its color and its sides) and a property of a node, by their
/// names; false when the document has none it can take
struct SEdits
{
	QString Material;
	QString Node;

	bool choose(CDocument *doc, const std::string &fileText)
	{
		Material.clear();
		Node.clear();
		NLGLTF::CJsonValue root;
		if (!root.parse(fileText))
			return false;
		const NLGLTF::CJsonValue *materials = root.get("materials");
		for (TNodeId id : doc->topLevel())
		{
			QString reason;
			if (!doc->canEdit(id, &reason) || doc->places(id).empty())
				continue;
			// a material whose name the file has once (the other document finds it by its name)
			uint found = 0;
			for (size_t m = 0; materials && m < materials->size(); ++m)
				found += materials->at(m)->getString("name", "") == doc->node(id)->name().toStdString() ? 1 : 0;
			if (found == 1)
			{
				Material = doc->node(id)->name();
				break;
			}
		}
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *n = doc->sceneNode(id);
			if (!n->Shapes.empty() && nodePropApplies(*n, NLSCENEPROPS::LodDistMax) && doc->canEditNodeProp(id, NLSCENEPROPS::LodDistMax)
			    && sceneNodeNamed(doc, n->Name) == id)
			{
				Node = n->Name;
				break;
			}
		}
		return !Material.isEmpty() && !Node.isEmpty();
	}

	bool apply(CDocument *doc, QString &error) const
	{
		const TNodeId material = materialNamed(doc, Material);
		const TSceneNodeId node = sceneNodeNamed(doc, Node);
		if (material == NoNode || node == NoSceneNode)
		{
			error = "the material or the node is not in the document";
			return false;
		}
		return doc->setParam(material, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(12.f / 255.f, 34.f / 255.f, 56.f / 255.f)))
		    && doc->setParam(material, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(material)->params().bTwoSided))
		    && doc->setNodeProp(std::vector<TSceneNodeId>(1, node), NLSCENEPROPS::LodDistMax, NLSCENEPROPS::CPropValue::fromFloat(123.5f), 0, &error);
	}
};

class CUTMtledDocGlb : public testing::Test
{
protected:
	CUTMtledDocGlb()
	    : m_Project("doc_glb")
	{
	}

	CDocument *open(CSession &session, const std::string &model)
	{
		if (!session.initialised())
			EXPECT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		EXPECT_TRUE(doc);
		if (doc)
			EXPECT_TRUE(doc->isLoaded()) << doc->lastMessage().toStdString();
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// A converter file of the sample and its twin, each in a folder of its own under the graphics folder: the paths
	bool twinOf(const std::string &sample, const std::string &name, std::string &gltf, std::string &glb)
	{
		gltf = copyConverterFile(sample, m_Project.graphics() + "/" + name + "/gltf");
		glb = m_Project.graphics() + "/" + name + "/glb/" + NLMISC::CFile::getFilenameWithoutExtension(gltf) + ".glb";
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(glb));
		std::string error;
		EXPECT_TRUE(NLUTGLB::packGltfFile(gltf, glb, error)) << error;
		return error.empty();
	}

	CScratchProject m_Project;
};

} // namespace

TEST_F(CUTMtledDocGlb, ATwinOfAFileOfTheConverterIsEditedAndSavedAsTheGltf)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	uint compared = 0, nullSaves = 0;
	for (size_t f = 0; f < samples.size() && f < 80 && compared < 3; ++f)
	{
		SCOPED_TRACE(samples[f]);
		std::string gltf, glb, error;
		QString failure;
		ASSERT_TRUE(twinOf(samples[f], NLMISC::toString("twin%u", (uint)f), gltf, glb));
		const std::string originalGlb = fileText(glb);
		std::string originalJson, originalBin;
		ASSERT_TRUE(glbParts(originalGlb, originalJson, originalBin, error)) << error;
		CSession session;
		CDocument *doc = open(session, glb);
		ASSERT_TRUE(doc);
		// a file of the converter: its data in the file, never a sidecar, and the export takes it as one
		EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
		const SMetadataStorage storage = doc->metadataStorage();
		EXPECT_TRUE(storage.InFile);
		EXPECT_FALSE(storage.CanChoose);
		EXPECT_TRUE(storage.Reason.contains("This glTF was saved from a .max file: its export reads the NeL data in the file itself, never a sidecar"))
		    << storage.Reason.toStdString();
		EXPECT_TRUE(hasProblem(doc->messages(), "This glTF was saved from a .max file"));
		EXPECT_FALSE(hasProblem(doc->messages(), "The export of this glTF fails"));
		EXPECT_FALSE(hasProblem(doc->messages(), " named ."));
		SEdits edits;
		if (!edits.choose(doc, originalJson))
			continue;
		// a null save: the same bytes
		{
			const TNodeId material = materialNamed(doc, edits.Material);
			ASSERT_TRUE(doc->setParam(material, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(material)->params().bTwoSided)));
			ASSERT_TRUE(doc->setParam(material, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(material)->params().bTwoSided)));
			ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
			EXPECT_TRUE(fileText(glb) == originalGlb) << "a null save changed the .glb";
			++nullSaves;
		}
		// the same edits in the .glb and in its .gltf, each saved
		ASSERT_TRUE(edits.apply(doc, failure)) << failure.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&failure)) << failure.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
		CSession other;
		CDocument *text = open(other, gltf);
		ASSERT_TRUE(text);
		ASSERT_TRUE(edits.apply(text, failure)) << failure.toStdString();
		ASSERT_TRUE(text->flushRebuild(&failure)) << failure.toStdString();
		ASSERT_EQ(SaveOk, text->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
		// the .glb holds the text the .gltf holds now, without the name of its buffer, and its binary chunk as it was
		const std::string savedGlb = fileText(glb);
		std::string savedJson, savedBin, uri, savedText;
		ASSERT_TRUE(glbParts(savedGlb, savedJson, savedBin, error)) << error;
		EXPECT_TRUE(savedBin == originalBin) << "the binary chunk changed";
		ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(fileText(gltf), uri, savedText, error)) << error;
		EXPECT_TRUE(savedJson == savedText) << "the JSON chunk is not the saved .gltf without the name of its buffer";
		EXPECT_FALSE(savedJson == originalJson) << "nothing was written";
		EXPECT_EQ(0u, savedGlb.size() % 4);
		// mesh_export: the same files from both
#ifdef MTLED_MESH_EXPORT_EXE
		std::map<std::string, std::string> fromGltf, fromGlb;
		std::string outGltf, outGlb;
		const int codeGltf = meshExport(gltf, m_Project.scratch().mkdir(NLMISC::toString("out%u_gltf", (uint)f)), fromGltf, outGltf);
		const int codeGlb = meshExport(glb, m_Project.scratch().mkdir(NLMISC::toString("out%u_glb", (uint)f)), fromGlb, outGlb);
		EXPECT_EQ(codeGltf, codeGlb) << outGltf << "\n----\n"
		                             << outGlb;
		EXPECT_TRUE(fromGltf == fromGlb) << outGltf << "\n----\n"
		                                 << outGlb;
		EXPECT_EQ(std::string::npos, outGlb.find(" named .gl")) << outGlb;
#endif
		// opened again: the edits read back
		{
			CSession again;
			CDocument *back = open(again, glb);
			ASSERT_TRUE(back);
			const TNodeId material = materialNamed(back, edits.Material);
			ASSERT_NE(NoNode, material);
			EXPECT_EQ(12.f / 255.f, back->node(material)->params().cDiffuse.R);
			const TSceneNodeId node = sceneNodeNamed(back, edits.Node);
			ASSERT_NE(NoSceneNode, node);
			const SNodePropState state = back->nodeProps(node)->state(NLSCENEPROPS::LodDistMax);
			EXPECT_TRUE(state.Stored && state.Value == NLSCENEPROPS::CPropValue::fromFloat(123.5f));
		}
		++compared;
	}
	EXPECT_GE(compared, 2u) << "too few files of the sample have a material and a node to edit";
	EXPECT_EQ(compared, nullSaves);
}

TEST_F(CUTMtledDocGlb, ASidecarBesideATwinIsNotUsed)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	const std::string sample = sampleWith(samples, "\"nel_vertices\":");
	ASSERT_FALSE(sample.empty());
	std::string gltf, glb;
	ASSERT_TRUE(twinOf(sample, "sidecar", gltf, glb));
	// the sidecar of a .glb is '<name>.glb.nel.gltf'; a user who keeps NeL data in sidecars
	const std::string sidecar = glb + ".nel.gltf";
	ASSERT_EQ(sidecar, sidecarPathOf(glb));
	ASSERT_TRUE(writeBytes(sidecar, "{\"materials\":[]}"));
	CPreferredStorage preferred(false);
	CSession session;
	CDocument *doc = open(session, glb);
	ASSERT_TRUE(doc);
	EXPECT_TRUE(hasProblem(doc->messages(), "is not used: the export of a glTF saved from a .max file reads no sidecar"));
	EXPECT_TRUE(doc->metadataStorage().InFile);
	EXPECT_FALSE(doc->metadataStorage().CanChoose);
	EXPECT_TRUE(doc->metadataStorage().Reason.contains("never a sidecar"));
#ifdef MTLED_MESH_EXPORT_EXE
	// and the export reads none: the files of the .gltf, which has no sidecar
	std::map<std::string, std::string> fromGltf, fromGlb;
	std::string outGltf, outGlb;
	EXPECT_EQ(meshExport(gltf, m_Project.scratch().mkdir("sidecar_gltf"), fromGltf, outGltf), meshExport(glb, m_Project.scratch().mkdir("sidecar_glb"), fromGlb, outGlb));
	EXPECT_TRUE(fromGltf == fromGlb) << outGlb;
	EXPECT_NE(std::string::npos, outGlb.find("ignored")) << outGlb;
#endif
}

TEST_F(CUTMtledDocGlb, TheExportOfATwinTakesTheRouteOfTheConverter)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// a file with a lightmap scene: the plan of Export Scene and the scene the lightmaps are computed from
	std::string sample;
	for (const std::string &s : samples)
	{
		const std::string text = fileText(s);
		if (text.find("\"nel_lmscene\"") != std::string::npos && text.find("\"nel_lightmap\":true") != std::string::npos)
		{
			sample = s;
			break;
		}
	}
	if (sample.empty())
		GTEST_SKIP() << "no glTF of the sample carries a lightmap scene";
	std::string gltf, glb;
	ASSERT_TRUE(twinOf(sample, "plan", gltf, glb));
	CSession session;
	CDocument *doc = open(session, glb);
	ASSERT_TRUE(doc);
	SExportContent content;
	QString error;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	EXPECT_TRUE(content.ConverterGltf);
	EXPECT_TRUE(content.LightmapScene);
	EXPECT_TRUE(content.ConverterProblem.isEmpty()) << content.ConverterProblem.toStdString();
	SExportPlan plan;
	ASSERT_TRUE(planSceneExport(content, true, plan, error)) << error.toStdString();
	ASSERT_EQ(2u, plan.Steps.size());
	EXPECT_TRUE(plan.Steps[0].Arguments.contains("--coarse-dst")) << plan.Steps[0].Arguments.join(" ").toStdString();
	EXPECT_TRUE(plan.Steps[0].KeepOnFailure);
	EXPECT_EQ("shape_lightmapper", plan.Steps[1].Tool.toStdString());
	// the plan of its .gltf, step for step
	CSession other;
	CDocument *text = open(other, gltf);
	ASSERT_TRUE(text);
	SExportContent textContent;
	ASSERT_TRUE(exportContentOf(*text, textContent, error)) << error.toStdString();
	SExportPlan textPlan;
	ASSERT_TRUE(planSceneExport(textContent, true, textPlan, error)) << error.toStdString();
	ASSERT_EQ(textPlan.Steps.size(), plan.Steps.size());
	// (the folder of each model is a texture folder of its lightmaps)
	const QString textFolder = QDir::toNativeSeparators(QFileInfo(QString::fromStdString(gltf)).absolutePath());
	const QString glbFolder = QDir::toNativeSeparators(QFileInfo(QString::fromStdString(glb)).absolutePath());
	for (size_t i = 0; i < plan.Steps.size(); ++i)
		EXPECT_EQ(textPlan.Steps[i].Arguments.join(" ").replace(textFolder, glbFolder).toStdString(), plan.Steps[i].Arguments.join(" ").toStdString()) << i;
	EXPECT_EQ(textContent.LightmapSceneName, content.LightmapSceneName);
	// the lightmap scene collects from the .glb as from the .gltf
	QString reason;
	std::unique_ptr<ILightmapSceneSource> source = doc->lightmapSceneSource(reason);
	ASSERT_TRUE(source) << reason.toStdString();
	NL3D::CLightmapScene scene;
	std::string collectError;
	EXPECT_TRUE(source->collect(scene, collectError, nullptr, std::function<void(float)>())) << collectError;
}

TEST_F(CUTMtledDocGlb, AFileTheExportRefusesSaysSoAtItsLoad)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	const std::string sample = sampleWith(samples, "\"nel_vertices\":");
	ASSERT_FALSE(sample.empty());
	std::string gltf, glb, error;
	ASSERT_TRUE(twinOf(sample, "refused", gltf, glb));
	std::string json, bin;
	ASSERT_TRUE(glbParts(fileText(glb), json, bin, error)) << error;
	const uint byteLength = bufferLength(json);
	ASSERT_LT(0u, byteLength);
	const QString name = QString::fromStdString(NLMISC::CFile::getFilename(glb));
	// a binary chunk longer than its buffer and its padding: read, by the export as by the import of the view, and said
	{
		ASSERT_TRUE(writeBytes(glb, NLUTGLB::glbOf(json, bin + std::string(8, '\0'))));
		CSession session;
		CDocument *doc = open(session, glb);
		ASSERT_TRUE(doc);
		const SProblem *warned = problemWith(doc->messages(), "The export reads this glTF with a warning: ");
		ASSERT_TRUE(warned);
		EXPECT_EQ(SeverityWarning, warned->Severity);
		EXPECT_EQ(QString("The export reads this glTF with a warning: the binary chunk of the .glb has %1 bytes and buffer 0 %2: the first %2 are read (the chunk "
		                  "is the buffer, padded to four bytes). %3.")
		              .arg((uint)bin.size() + 8)
		              .arg(byteLength)
		              .arg(s_GlbRemedy)
		              .toStdString(),
		    warned->Text.toStdString());
		EXPECT_FALSE(hasProblem(doc->messages(), "The export of this glTF fails"));
		SExportContent content;
		QString planError;
		ASSERT_TRUE(exportContentOf(*doc, content, planError)) << planError.toStdString();
		EXPECT_TRUE(content.ConverterProblem.isEmpty()) << content.ConverterProblem.toStdString();
		SExportPlan plan;
		EXPECT_TRUE(planSceneExport(content, false, plan, planError)) << planError.toStdString();
	}
	// a buffer the export cannot read (raw data, not base64), which a bufferView names and no accessor uses: the import
	// of the view does not read it, the export refuses the file
	{
		ASSERT_TRUE(writeBytes(glb, NLUTGLB::glbOf(withRawBuffer(json), bin)));
		CSession session;
		CDocument *doc = open(session, glb);
		ASSERT_TRUE(doc);
		const SProblem *refused = problemWith(doc->messages(), "The export of this glTF fails: ");
		ASSERT_TRUE(refused);
		EXPECT_EQ(SeverityWarning, refused->Severity);
		EXPECT_EQ((QString("The export of this glTF fails: ") + s_RawBufferProblem + s_GlbRemedy + ".").toStdString(), refused->Text.toStdString());
		// Export Scene refuses it with the reason, before any tool runs
		SExportContent content;
		QString planError;
		ASSERT_TRUE(exportContentOf(*doc, content, planError)) << planError.toStdString();
		EXPECT_TRUE(content.ConverterGltf);
		SExportPlan plan;
		EXPECT_FALSE(planSceneExport(content, false, plan, planError));
		EXPECT_EQ((name + " is not exported: the export cannot read it: " + s_RawBufferProblem + s_GlbRemedy + ".").toStdString(), planError.toStdString());
	}
	// a glTF of the converter whose buffer is a data URI is read by the export: no word of it
	std::vector<int> meshMaterials(1, 0);
	std::string text = gltfText("{\"name\":\"A\",\"mesh\":0}", "{\"name\":\"M0\"}", meshMaterials, "0");
	const std::string asset = "{\"asset\":{\"version\":\"2.0\"}";
	ASSERT_EQ(0u, text.find(asset));
	text = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"thing.max\"}}" + text.substr(asset.size());
	CSession data;
	CDocument *synthetic = open(data, m_Project.write("refused/data_uri.gltf", text));
	ASSERT_TRUE(synthetic);
	EXPECT_TRUE(hasProblem(synthetic->messages(), "This glTF was saved from a .max file"));
	EXPECT_FALSE(hasProblem(synthetic->messages(), "The export of this glTF fails"));
}

TEST_F(CUTMtledDocGlb, ASaveIsRefusedOnlyForWhatItMakesWorse)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	const std::string sample = sampleWith(samples, "\"nel_vertices\":");
	ASSERT_FALSE(sample.empty());
	std::string gltf, glb, error, uri, without;
	ASSERT_TRUE(twinOf(sample, "worse", gltf, glb));
	ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(fileText(gltf), uri, without, error)) << error;
	QString failure;
	// the .bin of a .gltf removed after its load: the save does not touch it, and is made; its note says why the export
	// fails now
	{
		CSession session;
		CDocument *doc = open(session, gltf);
		ASSERT_TRUE(doc);
		EXPECT_FALSE(hasProblem(doc->messages(), "The export of this glTF fails"));
		const std::string bin = NLMISC::CFile::getPath(gltf) + uri;
		ASSERT_TRUE(NLMISC::CFile::deleteFile(bin));
		const std::string before = fileText(gltf);
		ASSERT_TRUE(toggleAMaterial(doc));
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
		EXPECT_NE(before, fileText(gltf));
		const QString note = QString("The export of this glTF fails now, for a file it names that changed on disk since it was opened: buffer 0 is the file '%1', which "
		                             "is not there: put the .bin the converter wrote beside the file.")
		                         .arg(QString::fromStdString(bin));
		EXPECT_TRUE(doc->saveNotes().contains(note)) << doc->saveNotes().join("\n").toStdString();
	}
	// a .glb the load says the export refuses (a buffer it cannot read): a save is made, and its note says the export still
	// fails
	std::string json, bin;
	ASSERT_TRUE(glbParts(fileText(glb), json, bin, error)) << error;
	const std::string raw = withRawBuffer(json);
	ASSERT_FALSE(raw.empty());
	{
		ASSERT_TRUE(writeBytes(glb, NLUTGLB::glbOf(raw, bin)));
		CSession session;
		CDocument *doc = open(session, glb);
		ASSERT_TRUE(doc);
		EXPECT_TRUE(hasProblem(doc->messages(), "The export of this glTF fails: buffer 1 is a data URI"));
		ASSERT_TRUE(toggleAMaterial(doc));
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
		EXPECT_TRUE(doc->saveNotes().contains(QString("The export of this glTF still fails: ") + s_RawBufferProblem + s_GlbRemedy + "."))
		    << doc->saveNotes().join("\n").toStdString();
	}
	// the same with a container the export refuses as well: a JSON chunk whose length is not padded to four bytes, with
	// the padding after it, as the import of the view reads it. The save writes the container as the format has it, the
	// binary chunk byte for byte; the buffer the export cannot read stays, and the note says the export still fails
	{
		const std::string text = raw.size() % 4 ? raw : raw + "\n";
		const std::string unpadded = NLUTGLB::glbOfChunks(NLUTGLB::glbU32((uint32)text.size()) + NLUTGLB::glbU32(0x4E4F534A) + text
		    + std::string((4 - text.size() % 4) % 4, ' ') + NLUTGLB::glbChunk(0x004E4942, bin));
		ASSERT_TRUE(writeBytes(glb, unpadded));
		CSession session;
		CDocument *doc = open(session, glb);
		ASSERT_TRUE(doc);
		const SProblem *refused = problemWith(doc->messages(), "The export of this glTF fails: ");
		ASSERT_TRUE(refused);
		EXPECT_EQ(QString("The export of this glTF fails: the .glb container cannot be read: Chunk 1 of the .glb (type 0x4e4f534a, at byte 12) has %1 bytes of "
		                  "data, which is no multiple of four: the format pads every chunk to four bytes. %2.")
		              .arg((uint)text.size())
		              .arg(s_GlbRemedy)
		              .toStdString(),
		    refused->Text.toStdString());
		ASSERT_TRUE(toggleAMaterial(doc));
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
		EXPECT_TRUE(doc->saveNotes().contains(QString("The export of this glTF still fails: ") + s_RawBufferProblem + s_GlbRemedy + "."))
		    << doc->saveNotes().join("\n").toStdString();
		std::string savedJson, savedBin;
		ASSERT_TRUE(glbParts(fileText(glb), savedJson, savedBin, error)) << error;
		EXPECT_TRUE(savedBin == bin) << "the binary chunk changed";
		// opened again: the export says what it says of the buffer alone
		CSession again;
		CDocument *back = open(again, glb);
		ASSERT_TRUE(back);
		EXPECT_TRUE(hasProblem(back->messages(), (std::string("The export of this glTF fails: ") + s_RawBufferProblem).c_str()));
	}
}

TEST_F(CUTMtledDocGlb, ANameThatDoesNotFitTheBytesIsSaidAndTheSaveKeepsTheKind)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	uint done = 0;
	for (size_t f = 0; f < samples.size() && f < 80 && !done; ++f)
	{
		SCOPED_TRACE(samples[f]);
		std::string gltf, glb, error;
		ASSERT_TRUE(twinOf(samples[f], NLMISC::toString("named%u", (uint)f), gltf, glb));
		// the .glb under the name of a .gltf, and the .gltf under the name of a .glb (its .bin beside it)
		const std::string binaryNamedGltf = m_Project.graphics() + NLMISC::toString("/named%u/glb/binary.gltf", (uint)f);
		const std::string textNamedGlb = m_Project.graphics() + NLMISC::toString("/named%u/gltf/text.glb", (uint)f);
		ASSERT_TRUE(writeBytes(binaryNamedGltf, fileText(glb)));
		ASSERT_TRUE(writeBytes(textNamedGlb, fileText(gltf)));
		struct SCase
		{
			std::string Path;
			bool Binary;
			const char *Words;
		};
		const SCase cases[] = { { binaryNamedGltf, true, "'binary.gltf': it is a binary glTF (a .glb) named .gltf: it is read as the .glb it is. Rename it to .glb." },
			{ textNamedGlb, false, "'text.glb': it is a glTF text named .glb: it is read as the .gltf it is, with the buffers it names. Rename it to .gltf." } };
		bool edited = false;
		for (const SCase &c : cases)
		{
			SCOPED_TRACE(c.Path);
			CSession session;
			CDocument *doc = open(session, c.Path);
			ASSERT_TRUE(doc);
			const SProblem *said = problemWith(doc->messages(), c.Words);
			ASSERT_TRUE(said) << "the mismatch is said at the load";
			EXPECT_EQ(SeverityWarning, said->Severity);
			EXPECT_TRUE(doc->metadataStorage().InFile);
			EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
			// its sidecar goes by its name ('binary.nel.gltf', 'text.glb.nel.gltf'): one there is not used
			EXPECT_EQ(c.Binary ? NLMISC::CFile::getPath(c.Path) + "binary.nel.gltf" : c.Path + ".nel.gltf", sidecarPathOf(c.Path));
			// an edit saved in place keeps the kind the file is
			const std::string before = fileText(c.Path);
			SEdits edits;
			std::string json, bin;
			if (c.Binary)
				ASSERT_TRUE(glbParts(before, json, bin, error)) << error;
			if (!edits.choose(doc, c.Binary ? json : before))
				break;
			QString failure;
			ASSERT_TRUE(edits.apply(doc, failure)) << failure.toStdString();
			ASSERT_TRUE(doc->flushRebuild(&failure)) << failure.toStdString();
			ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
			const std::string saved = fileText(c.Path);
			EXPECT_EQ(c.Binary, NLGLTF::isGlbBytes(saved));
			if (c.Binary)
			{
				std::string savedJson, savedBin;
				ASSERT_TRUE(glbParts(saved, savedJson, savedBin, error)) << error;
				EXPECT_TRUE(savedBin == bin) << "the binary chunk changed";
			}
			else
			{
				NLGLTF::CJsonValue root;
				EXPECT_TRUE(root.parse(saved));
			}
			// the export takes it by its bytes, says the name, and writes what the file of the right name gives
#ifdef MTLED_MESH_EXPORT_EXE
			const std::string right = c.Path + (c.Binary ? ".glb" : ".gltf");
			ASSERT_TRUE(writeBytes(right, saved));
			std::map<std::string, std::string> fromRight, fromNamed;
			std::string outRight, outNamed;
			EXPECT_EQ(meshExport(right, m_Project.scratch().mkdir(NLMISC::toString("named%u_right_%d", (uint)f, (int)c.Binary)), fromRight, outRight),
			    meshExport(c.Path, m_Project.scratch().mkdir(NLMISC::toString("named%u_named_%d", (uint)f, (int)c.Binary)), fromNamed, outNamed));
			EXPECT_TRUE(fromRight == fromNamed) << outNamed;
			EXPECT_NE(std::string::npos, outNamed.find(c.Binary ? "it is a binary glTF (a .glb) named .gltf" : "it is a glTF text named .glb")) << outNamed;
			NLMISC::CFile::deleteFile(right);
#endif
			// Export Scene goes by the same check
			SExportContent content;
			QString planError;
			ASSERT_TRUE(exportContentOf(*doc, content, planError)) << planError.toStdString();
			EXPECT_TRUE(content.ConverterGltf);
			edited = true;
		}
		done += edited ? 1 : 0;
	}
	EXPECT_EQ(1u, done) << "no file of the sample has a material and a node to edit";
}

// What the export of a glTF of the .max converter makes of keys on the placement of a map, as its backend says it in the note of
// the rows of the placement: with the texture matrix exported, its value at frame 0, and the default animation the glTF holds as the
// conversion built it, which the keys shown do not build again; without it, the value at frame 0 in the texture coordinates the
// conversion baked (layout 4 on), the texture still; the remedy in the .max file, saved as glTF again; never the reading of a .max
// file (the switches of the nodes of this file). (No file of the sample holds keys on a placement: the keys are put on a copy of
// the parameters of one of its materials.)
TEST_F(CUTMtledDocGlb, TheKeysOfAPlacementOfAConverterFileAreSaidForItsRoute)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	CSession session;
	CDocument *doc = nullptr;
	TNodeId material = NoNode;
	uint slot = 0;
	for (size_t f = 0; f < samples.size() && f < 60 && material == NoNode; ++f)
	{
		const std::string gltf = copyConverterFile(samples[f], m_Project.graphics() + "/" + NLMISC::toString("keys%u", (uint)f));
		if (doc)
			session.close(doc);
		doc = open(session, gltf);
		ASSERT_TRUE(doc) << gltf;
		for (TNodeId id : doc->nodeIds())
		{
			const CMaterialNode *n = doc->node(id);
			if (!n || n->kind() != NodeNel || n->params().Kind != MaterialNel)
				continue;
			for (uint s = 0; s < NumTextureSlots && material == NoNode; ++s)
			{
				if (!placementFate(n->params(), s).Used)
					continue;
				material = id;
				slot = s;
			}
			if (material != NoNode)
				break;
		}
	}
	ASSERT_NE(NoNode, material) << "no NeL Material of the sample has a texture with texture coordinates";
	CMaterialParams params = doc->node(material)->params();
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 0.f));
	track.Keys.push_back(CTrackKey(9600, 0.5f));
	params.Slots[slot].Tracks[TexMatUOffset] = track;
	const auto note = [&](const CMaterialParams &p) {
		return placementNote(p, slot, [&](const CMaterialParams &q, bool turn) { return doc->backend()->placementAnimationNote(*doc, material, q, turn); });
	};
	params.bExportTextureMatrix = true;
	const std::string matrix = note(params);
	EXPECT_NE(std::string::npos, matrix.find("Animated in the file: U offset")) << matrix;
	EXPECT_NE(std::string::npos, matrix.find("The texture matrix of the material starts at the value at frame 0. The animation that moves it is the default "
	                                         "animation this glTF holds"))
	    << matrix;
	EXPECT_NE(std::string::npos, matrix.find("the keys shown here do not build it again")) << matrix;
	EXPECT_NE(std::string::npos, matrix.find("change the keys in the .max file and save that as glTF again")) << matrix;
	EXPECT_EQ(std::string::npos, matrix.find("in the Animation rollout of the Node page")) << "the reading of a .max file: " << matrix;
	params.bExportTextureMatrix = false;
	const std::string baked = note(params);
	EXPECT_NE(std::string::npos, baked.find("put the value at frame 0 into the texture coordinates of the mesh when this glTF was saved from its .max file"))
	    << baked;
	EXPECT_NE(std::string::npos, baked.find("turn on Export texture matrix in the .max file")) << baked;
	EXPECT_EQ(std::string::npos, baked.find("the export puts the value at frame 0 into the texture coordinates")) << "the reading of a .max file: " << baked;
	const std::string turn = doc->backend()->placementAnimationNote(*doc, material, params, true);
	EXPECT_NE(std::string::npos, turn.find("went into the texture coordinates of the mesh when this glTF was saved")) << turn;
	// the document gives the note of the material as it is, by the same sentences
	EXPECT_EQ(placementNote(doc->node(material)->params(), slot, [&](const CMaterialParams &q, bool t) {
		return doc->backend()->placementAnimationNote(*doc, material, q, t);
	}),
	    doc->placementNote(material, slot));
	session.close(doc);
}

#endif // NL_MTLED_WITH_ASSIMP

/* end of file */
