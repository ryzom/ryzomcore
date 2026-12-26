/**
 * \file ut_mtled_doc_infile.test.cpp
 * \brief The NeL data of a glTF model kept in the model file itself: open, edit, save into the file and
 * open again (.gltf and .glb), every byte outside the written extras kept, mesh_export on the saved file,
 * moving the data between the file and the sidecar both ways, both places present, null saves, damaged
 * data, and the files of the .max converter (NEL_GLTF_SAMPLE_DIR; skipped without it).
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
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include <nel/misc/base64.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/shape.h>

#include "doc/backend_assimp.h"
#include "doc/document.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "../../../nel_gltf/gltf_json_patch.h"
#include "../../../nel_gltf/gltf_material.h"
#include "../../../nel_gltf/gltf_node_props.h"
#include "../../../nel_gltf/hex_blob.h"
#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

#ifdef NL_MTLED_WITH_ASSIMP

namespace {

const char *const s_Triangle = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA=";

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

void putU32(std::string &out, uint32 value)
{
	for (int b = 0; b < 4; ++b)
		out += (char)((value >> (8 * b)) & 0xff);
}

/// A .glb of a glTF of gltfText: its buffer in the binary chunk
std::string glbOf(const std::string &json)
{
	std::string text = json;
	const std::string uri = std::string(",\"uri\":\"data:application/octet-stream;base64,") + s_Triangle + "\"";
	text.replace(text.find(uri), uri.size(), "");
	while (text.size() % 4)
		text += ' ';
	std::string bin = NLMISC::base64::decode(s_Triangle);
	while (bin.size() % 4)
		bin += '\0';
	std::string out = "glTF";
	putU32(out, 2);
	putU32(out, (uint32)(12 + 8 + text.size() + 8 + bin.size()));
	putU32(out, (uint32)text.size());
	putU32(out, 0x4E4F534A);
	out += text;
	putU32(out, (uint32)bin.size());
	putU32(out, 0x004E4942);
	return out + bin;
}

/// Two shapes on two root nodes: A uses Red, B uses Blue (a scene of one root node makes it assimp's
/// scene root, which gives no shape)
std::string twoMaterialGltf(const std::string &redExtras = std::string(), const std::string &blueExtras = std::string())
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	std::string red = "{\"name\":\"Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1.0,0.0,0.0,1.0]}";
	if (!redExtras.empty())
		red += ",\"extras\":" + redExtras;
	red += "}";
	std::string blue = "{\"name\":\"Blue\"";
	if (!blueExtras.empty())
		blue += ",\"extras\":" + blueExtras;
	blue += "}";
	return gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}", red + "," + blue, meshMaterials, "0,1");
}

std::string builtExtras(const NL3D::CMaterial &material, const std::string &more = std::string())
{
	NLGLTF::CJsonValue extras(NLGLTF::CJsonValue::Object);
	std::string err;
	NLGLTF::materialToExtras(material, extras, &err);
	std::string text;
	extras.write(text);
	if (!more.empty())
		text = text.substr(0, text.size() - 1) + "," + more + "}";
	return text;
}

NL3D::CMaterial litMaterial(uint8 r, uint8 g, uint8 b)
{
	NL3D::CMaterial m;
	m.initLighted();
	m.setDiffuse(NLMISC::CRGBA(r, g, b));
	return m;
}

TNodeId named(const CDocument *doc, const char *name)
{
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
		if (doc->node(ids[i])->name() == QString(name))
			return ids[i];
	return NoNode;
}

std::string exportedMaterial(CDocument *doc, TNodeId id)
{
	NL3D::CMaterial m;
	QString error;
	EXPECT_TRUE(doc->buildMaterial(id, TexturesAsExported, m, &error)) << error.toStdString();
	return materialBytes(m);
}

bool hasProblem(const std::vector<SProblem> &problems, const char *text)
{
	for (size_t i = 0; i < problems.size(); ++i)
		if (problems[i].Text.contains(text))
			return true;
	return false;
}

/// The byte range of the extras value of a material in a file (the material object's end when it has
/// none): what a save of that material may change
void extrasRange(const std::string &bytes, uint material, size_t &begin, size_t &end)
{
	NLGLTF::CGltfExtrasPatch patch;
	std::string err;
	ASSERT_TRUE(patch.init(bytes, err)) << err;
	ASSERT_LT(material, patch.numMaterials());
	const NLGLTF::SGltfMaterialSpan &m = patch.material(material);
	if (m.Extras >= 0)
	{
		begin = patch.container().JsonBegin + m.Object.Members[m.Extras].ValueBegin;
		end = patch.container().JsonBegin + m.Object.Members[m.Extras].ValueEnd;
	}
	else
	{
		begin = end = patch.container().JsonBegin + m.Object.End - 1;
	}
}

uint32 u32At(const std::string &s, size_t at)
{
	return (uint32)(uint8)s[at] | ((uint32)(uint8)s[at + 1] << 8) | ((uint32)(uint8)s[at + 2] << 16) | ((uint32)(uint8)s[at + 3] << 24);
}

std::string withoutTrailingSpaces(std::string s)
{
	while (!s.empty() && s[s.size() - 1] == ' ')
		s.erase(s.size() - 1);
	return s;
}

/// The bytes of a and b agree outside [begin, end) of a (the span b holds other bytes in). A .glb: its
/// header (but the total length), the JSON outside the span (but the padding of the chunk) and every
/// chunk after the JSON
void expectSameOutside(const std::string &a, const std::string &b, size_t begin, size_t end, bool binary)
{
	ASSERT_LE(begin, end);
	ASSERT_LE(end, a.size());
	if (binary)
	{
		ASSERT_GE(a.size(), 20u);
		ASSERT_GE(b.size(), 20u);
		EXPECT_EQ(a.substr(0, 8), b.substr(0, 8));
		const uint32 aChunk = u32At(a, 12), bChunk = u32At(b, 12);
		EXPECT_EQ(a.substr(20 + aChunk), b.substr(20 + bChunk)) << "the binary chunk";
		const std::string aJson = withoutTrailingSpaces(a.substr(20, aChunk)), bJson = withoutTrailingSpaces(b.substr(20, bChunk));
		expectSameOutside(aJson, bJson, begin - 20, end - 20, false);
		return;
	}
	ASSERT_GE(b.size(), begin + (a.size() - end));
	EXPECT_EQ(a.substr(0, begin), b.substr(0, begin));
	EXPECT_EQ(a.substr(end), b.substr(b.size() - (a.size() - end)));
}

NLMISC::CSmartPtr<NL3D::IShape> readShape(const std::string &path)
{
	NLMISC::CIFile f;
	if (!f.open(path))
		return nullptr;
	NL3D::CShapeStream stream;
	stream.serial(f);
	return stream.getShapePointer();
}

/// Runs mesh_export on a model into out; the output files by name
bool meshExport(const std::string &model, const std::string &out, std::map<std::string, std::string> &files, std::string &output)
{
	files.clear();
#ifdef MTLED_MESH_EXPORT_EXE
	QString text;
	const int code = runProgram(MTLED_MESH_EXPORT_EXE, QStringList() << "-d" << QString::fromStdString(out) << QString::fromStdString(model), &text);
	output = text.toStdString();
	if (code != 0)
		return false;
	std::vector<std::string> paths;
	NLMISC::CPath::getPathContent(out, false, false, true, paths, nullptr, true);
	for (size_t i = 0; i < paths.size(); ++i)
	{
		const std::string name = NLMISC::CFile::getFilename(paths[i]);
		if (name != "depend.log" && name != "error.log")
			files[name] = fileText(paths[i]);
	}
	return true;
#else
	(void)model;
	(void)out;
	output = "mesh_export is not built";
	return false;
#endif
}

class CUTMtledDocInFile : public testing::Test
{
protected:
	CUTMtledDocInFile()
	    : m_Project("doc_infile")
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
		return doc;
	}

	CScratchProject m_Project;
};

} // namespace

TEST_F(CUTMtledDocInFile, SaveIntoTheGltfAndOpenAgain)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/pair.gltf", twoMaterialGltf("{\"blender_note\":\"keep\"}"));
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	// neither place holds data: the setting's place, the file
	SMetadataStorage storage = doc->metadataStorage();
	EXPECT_TRUE(storage.Applies);
	EXPECT_TRUE(storage.InFile);
	EXPECT_TRUE(storage.CanChoose) << storage.Reason.toStdString();
	const TNodeId red = named(doc, "Red");
	ASSERT_NE(NoNode, red);
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(10.f / 255.f, 20.f / 255.f, 30.f / 255.f))));
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(NLMISC::CFile::fileExists(sidecarPathOf(model))) << "nothing goes into a sidecar";
	const std::string saved = fileText(model);
	// every byte outside the extras of Red is the file's; Blue, which nobody edited, is untouched
	size_t begin = 0, end = 0;
	extrasRange(original, 0, begin, end);
	expectSameOutside(original, saved, begin, end, false);
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse(saved));
	const NLGLTF::CJsonValue *extras = root.get("materials")->at(0)->get("extras");
	ASSERT_TRUE(extras);
	EXPECT_EQ("keep", extras->getString("blender_note", "")) << "the other tool's key stays";
	EXPECT_TRUE(extras->get("nel_material_script"));
	EXPECT_EQ("0a141eff", extras->getString("nel_diffuse", ""));
	EXPECT_FALSE(root.get("materials")->at(1)->get("extras"));
	// a second save of the same state writes the same bytes
	ASSERT_TRUE(doc->backend()->save(*doc, error)) << error.toStdString();
	EXPECT_EQ(saved, fileText(model));
	// the view's shapes follow without a complaint about the file changing
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	EXPECT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();

	// opened again: the same model, Red from its record in the file, in the file
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again && again->isLoaded());
		QString difference;
		EXPECT_TRUE(again->contentEquals(*doc, &difference)) << difference.toStdString();
		EXPECT_EQ(BindingScript, again->node(named(again, "Red"))->binding());
		EXPECT_EQ(BindingConverted, again->node(named(again, "Blue"))->binding());
		EXPECT_TRUE(again->metadataStorage().InFile);
		EXPECT_TRUE(again->changesSinceLoad().empty());
	}

	// mesh_export builds the edited material from the file
	std::map<std::string, std::string> files;
	std::string output;
	ASSERT_TRUE(meshExport(model, m_Project.scratch().mkdir("export_pair"), files, output)) << output;
	ASSERT_TRUE(files.count("A.shape")) << output;
	NLMISC::CMemStream stream(true);
	const std::string bytes = files["A.shape"];
	stream.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream shapeStream;
	shapeStream.serial(stream);
	NLMISC::CSmartPtr<NL3D::IShape> shape = shapeStream.getShapePointer();
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_EQ(exportedMaterial(doc, red), materialBytes(mesh->getMaterial(0)));
}

TEST_F(CUTMtledDocInFile, SaveIntoAGlb)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/pair.glb", glbOf(twoMaterialGltf()));
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_TRUE(doc->metadataStorage().InFile);
	const TNodeId blue = named(doc, "Blue");
	ASSERT_TRUE(doc->setParam(blue, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	const std::string saved = fileText(model);
	size_t begin = 0, end = 0;
	extrasRange(original, 1, begin, end);
	expectSameOutside(original, saved, begin, end, true);
	// the container: lengths and padding
	ASSERT_GE(saved.size(), 20u);
	const uint32 total = (uint32)(uint8)saved[8] | ((uint32)(uint8)saved[9] << 8) | ((uint32)(uint8)saved[10] << 16) | ((uint32)(uint8)saved[11] << 24);
	const uint32 chunk = (uint32)(uint8)saved[12] | ((uint32)(uint8)saved[13] << 8) | ((uint32)(uint8)saved[14] << 16) | ((uint32)(uint8)saved[15] << 24);
	EXPECT_EQ(saved.size(), (size_t)total);
	EXPECT_EQ(0u, chunk % 4);
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again && again->isLoaded());
		QString difference;
		EXPECT_TRUE(again->contentEquals(*doc, &difference)) << difference.toStdString();
		EXPECT_EQ(BindingScript, again->node(named(again, "Blue"))->binding());
	}
	std::map<std::string, std::string> files;
	std::string output;
	ASSERT_TRUE(meshExport(model, m_Project.scratch().mkdir("export_glb"), files, output)) << output;
	ASSERT_TRUE(files.count("B.shape")) << output;
	NLMISC::CMemStream stream(true);
	const std::string bytes = files["B.shape"];
	stream.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream shapeStream;
	shapeStream.serial(stream);
	NLMISC::CSmartPtr<NL3D::IShape> shape = shapeStream.getShapePointer();
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_TRUE(mesh->getMaterial(0).getDoubleSided());
	EXPECT_EQ(exportedMaterial(doc, blue), materialBytes(mesh->getMaterial(0)));
}

TEST_F(CUTMtledDocInFile, SaveIntoAGlbWhoseJsonChunkLengthIsNotPadded)
{
	// a .glb whose JSON chunk has a length that does not count the padding of the chunk, with the padding after the
	// text: the import of the view reads it, and a save writes a container held to the format, the binary chunk byte for
	// byte, which the strict reader and the import read again
	CPreferredStorage preferred(true);
	const std::string padded = glbOf(twoMaterialGltf());
	NLGLTF::SGlbChunks chunks;
	std::string error;
	ASSERT_TRUE(NLGLTF::readGlbChunks(padded, chunks, error)) << error;
	std::string text = padded.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin);
	while (!text.empty() && text[text.size() - 1] == ' ')
		text.erase(text.size() - 1);
	if (text.size() % 4 == 0)
		text += '\n';
	const std::string binChunk = padded.substr(chunks.JsonEnd);
	const std::string bin = padded.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin);
	const auto layout = [&](bool paddingAfter) {
		const std::string padding = paddingAfter ? std::string((4 - text.size() % 4) % 4, ' ') : std::string();
		std::string out = "glTF";
		putU32(out, 2);
		putU32(out, (uint32)(12 + 8 + text.size() + padding.size() + binChunk.size()));
		putU32(out, (uint32)text.size());
		putU32(out, 0x4E4F534A);
		return out + text + padding + binChunk;
	};
	const std::string model = m_Project.write("props/unpadded.glb", layout(true));
	EXPECT_FALSE(NLGLTF::readGlbChunks(fileText(model), chunks, error)) << "a container the format does not allow, as written";
	{
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setParam(named(doc, "Blue"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		QString failure;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &failure)) << failure.toStdString();
	}
	const std::string saved = fileText(model);
	NLGLTF::SGlbChunks after;
	ASSERT_TRUE(NLGLTF::readGlbChunks(saved, after, error)) << error;
	ASSERT_TRUE(after.HasBin);
	EXPECT_TRUE(saved.substr(after.BinBegin, after.BinEnd - after.BinBegin) == bin) << "the binary chunk changed";
	EXPECT_TRUE(saved.substr(after.JsonEnd) == binChunk);
	{
		CSession other;
		CDocument *again = open(other, model);
		ASSERT_TRUE(again && again->isLoaded());
		const TNodeId blue = named(again, "Blue");
		EXPECT_EQ(BindingScript, again->node(blue)->binding());
		EXPECT_TRUE(again->node(blue)->params().bTwoSided);
	}
	// the chunks right after the text, the length not padded: the import of the view does not read such a file (it
	// skips the padding the format asks for, into the binary chunk), so the editor does not open it
	const std::string notRead = m_Project.write("props/unpadded_chunks_right_after.glb", layout(false));
	CSession third;
	ASSERT_TRUE(m_Project.initSession(third));
	CDocument *notOpened = third.open(QString::fromStdString(notRead), OpenBlocking);
	EXPECT_TRUE(!notOpened || !notOpened->isLoaded());
}

TEST_F(CUTMtledDocInFile, TheDataMovesBetweenTheFileAndTheSidecar)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/move.gltf", twoMaterialGltf("{\"blender_note\":\"keep\"}"));
	const std::string original = fileText(model);
	const std::string sidecar = sidecarPathOf(model);
	std::string inFile;
	{
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setParam(named(doc, "Red"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_EQ(SaveOk, doc->save());
		inFile = fileText(model);
		// to the sidecar: one undo step, which an undo takes back
		ASSERT_TRUE(doc->setMetadataStorage(false));
		EXPECT_TRUE(doc->isDirty());
		EXPECT_FALSE(doc->metadataStorage().InFile);
		EXPECT_FALSE(doc->metadataStorage().Note.isEmpty());
		doc->undoStack()->undo();
		EXPECT_FALSE(doc->isDirty());
		EXPECT_TRUE(doc->metadataStorage().InFile);
		doc->undoStack()->redo();
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		// the file has its NeL keys out of the extras again: it is the original file, byte for byte
		EXPECT_EQ(original, fileText(model));
		ASSERT_TRUE(NLMISC::CFile::fileExists(sidecar));
		// the move is done: the note says only where an assignment goes
		EXPECT_EQ(doc->metadataStorage().Note,
		    QString("Material assignments are always written into the model file '%1'.").arg(QString::fromStdString(NLMISC::CFile::getFilename(model))));
	}
	{
		SSidecarContent content;
		readSidecarFile(sidecar, content);
		EXPECT_TRUE(content.clean());
		ASSERT_TRUE(content.find("Red"));
		EXPECT_TRUE(content.find("Red")->HasScript);
		EXPECT_FALSE(content.find("Blue"));
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		EXPECT_FALSE(doc->metadataStorage().InFile);
		EXPECT_EQ(BindingScript, doc->node(named(doc, "Red"))->binding());
		EXPECT_TRUE(doc->node(named(doc, "Red"))->params().bTwoSided);
		// back into the file: the sidecar held nothing else and goes
		ASSERT_TRUE(doc->setMetadataStorage(true));
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_FALSE(NLMISC::CFile::fileExists(sidecar));
		bool told = false;
		for (int i = 0; i < doc->saveNotes().size(); ++i)
			told = told || doc->saveNotes()[i].contains("was removed");
		EXPECT_TRUE(told);
		EXPECT_EQ(inFile, fileText(model)) << "the same record as the first save into the file";
	}
	// a sidecar with other content keeps it: its nodes stay, its entries of the model go
	{
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setMetadataStorage(false));
		ASSERT_EQ(SaveOk, doc->save());
	}
	{
		SSidecarContent content;
		readSidecarFile(sidecar, content);
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(content.RootJson));
		NLGLTF::CJsonValue *nodes = root.setArray("nodes");
		nodes->push()->setString("name", "A");
		std::string text;
		root.writePretty(text);
		m_Project.write("props/move.nel.gltf", text + "\n");
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setMetadataStorage(true));
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		ASSERT_TRUE(NLMISC::CFile::fileExists(sidecar));
		NLGLTF::CJsonValue after;
		ASSERT_TRUE(after.parse(fileText(sidecar)));
		EXPECT_TRUE(after.get("nodes"));
		EXPECT_FALSE(after.get("materials"));
		EXPECT_EQ(inFile, fileText(model));
	}
}

TEST_F(CUTMtledDocInFile, BothPlacesHoldData)
{
	// the file holds Red and Blue, the sidecar Red: the sidecar wins for Red, saves go to the sidecar
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/both.gltf", twoMaterialGltf(builtExtras(litMaterial(1, 2, 3)), builtExtras(litMaterial(7, 8, 9))));
	m_Project.write("props/both.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Red\",\"extras\":" + builtExtras(litMaterial(4, 5, 6)) + "}]}");
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	const SMetadataStorage storage = doc->metadataStorage();
	EXPECT_FALSE(storage.InFile);
	EXPECT_TRUE(storage.Note.contains("overrides")) << storage.Note.toStdString();
	const TNodeId red = named(doc, "Red");
	const TNodeId blue = named(doc, "Blue");
	EXPECT_EQ(BindingImported, doc->node(red)->binding());
	EXPECT_TRUE(hasProblem(doc->node(red)->problems(), "both in the sidecar and in the model file"));
	EXPECT_EQ(CColorF(4.f / 255.f, 5.f / 255.f, 6.f / 255.f), doc->node(red)->params().cDiffuse);
	EXPECT_EQ(CColorF(7.f / 255.f, 8.f / 255.f, 9.f / 255.f), doc->node(blue)->params().cDiffuse) << "Blue from the file";
	ASSERT_TRUE(doc->setParam(blue, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_EQ(original, fileText(model)) << "the file is not written";
	SSidecarContent content;
	readSidecarFile(sidecarPathOf(model), content);
	ASSERT_TRUE(content.find("Blue"));
	EXPECT_TRUE(content.find("Blue")->HasScript);
	ASSERT_TRUE(content.find("Red"));
	EXPECT_FALSE(content.find("Red")->HasScript) << "Red, which nobody edited, is as it was";
}

TEST_F(CUTMtledDocInFile, UndoToCleanAndNullEditsWriteNothingNew)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/null.gltf", twoMaterialGltf(builtExtras(litMaterial(1, 2, 3)), "{\"x\":1}"));
	const std::string original = fileText(model);
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_TRUE(doc->metadataStorage().InFile);
	const TNodeId red = named(doc, "Red");
	EXPECT_EQ(BindingImported, doc->node(red)->binding());
	// undo to the clean state: nothing to save
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	doc->undoStack()->undo();
	EXPECT_EQ(SaveNothingToDo, doc->save());
	EXPECT_EQ(original, fileText(model));
	// an edit and its reverse: dirty, nothing edited, the same bytes
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
	ASSERT_TRUE(doc->isDirty());
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_EQ(original, fileText(model));
	EXPECT_FALSE(NLMISC::CFile::fileExists(sidecarPathOf(model)));
	// a move and its undo: clean again
	ASSERT_TRUE(doc->setMetadataStorage(false));
	doc->undoStack()->undo();
	EXPECT_EQ(SaveNothingToDo, doc->save());
	EXPECT_EQ(original, fileText(model));
}

TEST_F(CUTMtledDocInFile, TheFileChangedOnDisk)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/changed.gltf", twoMaterialGltf());
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	ASSERT_TRUE(doc->setParam(named(doc, "Red"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	const std::string other = twoMaterialGltf("{\"y\":2}");
	m_Project.write("props/changed.gltf", other);
	QString error;
	EXPECT_EQ(SaveConflict, doc->save(SaveIfUnchangedOnDisk, &error));
	// overwriting would write the data into a version of the file the editor has not read: refused
	EXPECT_EQ(SaveFailed, doc->save(SaveOverwrite, &error));
	EXPECT_TRUE(error.contains("changed on disk")) << error.toStdString();
	EXPECT_EQ(other, fileText(model));
}

/// A file an earlier save left beside the model is said at the load and stays; a save that stops at its replace leaves
/// no temporary file behind.
TEST_F(CUTMtledDocInFile, TheTemporaryFilesOfASave)
{
	CPreferredStorage preferred(true);
	const std::string model = m_Project.write("props/temporary.gltf", twoMaterialGltf());
	const std::string left = m_Project.write("props/temporary.gltf.saving3", "an earlier save");
	const std::string leftMax = m_Project.write("props/temporary.gltf.tmp0", "an earlier save of another kind");
	m_Project.write("props/temporary.gltf.savings", "no save's");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	QStringList said;
	for (const SProblem &problem : doc->messages())
	{
		if (problem.Text.contains("did not end"))
			said << problem.Text;
	}
	ASSERT_EQ(2, said.size()) << said.join('\n').toStdString();
	EXPECT_TRUE(said.join('\n').contains("temporary.gltf.saving3")) << said.join('\n').toStdString();
	EXPECT_TRUE(said.join('\n').contains("temporary.gltf.tmp0")) << said.join('\n').toStdString();
	EXPECT_TRUE(NLMISC::CFile::fileExists(left));
	EXPECT_TRUE(NLMISC::CFile::fileExists(leftMax));
	const QDir folder(QFileInfo(QString::fromStdString(model)).absolutePath());
	const QStringList before = folder.entryList(QStringList() << "temporary.gltf.*", QDir::Files, QDir::Name);
#ifdef Q_OS_WIN
	// a file held open by another program cannot be replaced: the save stops there, its temporary file goes
	ASSERT_TRUE(doc->setParam(named(doc, "Red"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	{
		QFile held(QString::fromStdString(model));
		ASSERT_TRUE(held.open(QIODevice::ReadOnly));
		QString error;
		EXPECT_EQ(SaveFailed, doc->save(SaveIfUnchangedOnDisk, &error));
		EXPECT_TRUE(error.contains("Cannot replace")) << error.toStdString();
	}
	EXPECT_EQ(before, folder.entryList(QStringList() << "temporary.gltf.*", QDir::Files, QDir::Name));
	QString error;
	EXPECT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
#endif
	EXPECT_EQ(before, folder.entryList(QStringList() << "temporary.gltf.*", QDir::Files, QDir::Name));
}

TEST_F(CUTMtledDocInFile, DamagedDataOpensReadOnly)
{
	struct SCase
	{
		std::string Text;
		const char *Expected;
	};
	std::string badFlags = builtExtras(litMaterial(1, 2, 3));
	const size_t flags = badFlags.find("\"nel_flags\":") + 12;
	badFlags.replace(flags, badFlags.find(',', flags) - flags, "12345");
	std::string badNodes = twoMaterialGltf();
	badNodes.replace(badNodes.find("{\"name\":\"A\",\"mesh\":0}"), 21, "{\"name\":\"A\",\"mesh\":0,\"extras\":{\"nel_shape\":\"no\"}}");
	const SCase cases[] = {
		{ twoMaterialGltf(badFlags), "do not decode" },
		{ twoMaterialGltf("{\"nel_material_script\":{\"version\":15,\"pOpacity\":\"half\"}}"), "pOpacity" },
		{ badNodes, "nel_shape is not true or false" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Expected);
		const std::string model = m_Project.write("props/damaged.gltf", cases[i].Text);
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		EXPECT_TRUE(doc->readOnly());
		EXPECT_TRUE(hasProblem(doc->messages(), cases[i].Expected)) << doc->lastMessage().toStdString();
		EXPECT_FALSE(doc->metadataStorage().CanChoose);
		QString error;
		EXPECT_FALSE(doc->setParam(named(doc, "Blue"), CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error));
		EXPECT_EQ(SaveUnavailable, doc->save(SaveOverwrite, &error));
		EXPECT_EQ(cases[i].Text, fileText(model));
	}
}

TEST_F(CUTMtledDocInFile, WhereTheChoiceIsNotGiven)
{
	// an OBJ keeps its data in the sidecar
	const std::string obj = m_Project.write("props/model.obj", objText(false));
	m_Project.write("props/model.mtl", mtlText(false));
	{
		CSession session;
		CDocument *doc = open(session, obj);
		ASSERT_TRUE(doc && doc->isLoaded());
		// the backend has the choice, this model has not, and says why through the interface
		EXPECT_TRUE(doc->capabilities().CanChooseStorage);
		const SMetadataStorage s = doc->metadataStorage();
		EXPECT_TRUE(s.Applies);
		EXPECT_FALSE(s.InFile);
		EXPECT_FALSE(s.CanChoose);
		EXPECT_TRUE(s.Reason.contains("Only a glTF model")) << s.Reason.toStdString();
		const SMetadataStorage asked = doc->backend()->metadataStorage();
		EXPECT_EQ(s.Reason, asked.Reason);
		QString error;
		EXPECT_FALSE(doc->setMetadataStorage(true, &error));
		EXPECT_EQ(s.Reason, error);
		EXPECT_FALSE(doc->isDirty());
		EXPECT_FALSE(doc->backend()->setMetadataStorage(true, &error));
		EXPECT_FALSE(doc->metadataStorage().InFile);
	}
	// a material without a name that holds data in the file: its data cannot move to a sidecar
	{
		std::vector<int> meshMaterials;
		meshMaterials.push_back(0);
		meshMaterials.push_back(1);
		const std::string model = m_Project.write("props/unnamed.gltf",
		    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}",
		        "{\"extras\":" + builtExtras(litMaterial(1, 2, 3)) + "},{\"name\":\"Named\"}", meshMaterials, "0,1"));
		CSession session;
		CDocument *doc = open(session, model);
		ASSERT_TRUE(doc && doc->isLoaded());
		const SMetadataStorage s = doc->metadataStorage();
		EXPECT_TRUE(s.InFile);
		EXPECT_FALSE(s.CanChoose);
		EXPECT_TRUE(s.Reason.contains("has no name")) << s.Reason.toStdString();
	}
}

TEST_F(CUTMtledDocInFile, AModelOfOneObjectGivesItsShape)
{
	// one node at the top of the scene, which assimp makes the scene's root: its shape is built under its
	// name (a root without a name: after the model file, and the load says so)
	std::vector<int> meshMaterials(1, 0);
	const std::string one = gltfText("{\"name\":\"Cube\",\"mesh\":0}", "{\"name\":\"Paint\"}", meshMaterials, "0");
	struct SCase
	{
		std::string Model;
		const char *Shape;
	};
	const SCase cases[] = {
		{ m_Project.write("props/cube.gltf", one), "Cube" },
		{ m_Project.write("props/cube.glb", glbOf(one)), "Cube" },
		{ m_Project.write("props/cube.obj", "o Cube\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n"), "Cube" },
		{ m_Project.write("props/lone.ply", "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\nelement face 1\n"
		                                    "property list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n"),
		    "lone" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Model);
		CSession session;
		CDocument *doc = open(session, cases[i].Model);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		ASSERT_EQ(1u, doc->shapes().size());
		EXPECT_TRUE(doc->shapes()[0].Shape);
		EXPECT_EQ(QString(cases[i].Shape), doc->shapes()[0].Name);
		ASSERT_EQ(1u, doc->shapes()[0].Materials.size());
		const TNodeId material = doc->shapes()[0].Materials[0];
		ASSERT_NE(NoNode, material);
		EXPECT_EQ(1u, doc->places(material).size());
		EXPECT_EQ(std::string(cases[i].Shape) == "lone", hasProblem(doc->messages(), "named after the model file, 'lone'"));
		// an edit that builds the shape again keeps it (the material of the PLY file has no name: it is not
		// edited)
		if (!doc->canEdit(material))
			continue;
		ASSERT_TRUE(doc->setParam(material, CParamKey(P_bUnlighted), CParamValue::fromBool(!doc->node(material)->params().bUnlighted)));
		QString error;
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(doc->shapes()[0].Shape);
	}
}

TEST_F(CUTMtledDocInFile, ASyntheticFileOfTheMaxConverter)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(0);
	std::string text = gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}",
	    "{\"name\":\"M0\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":4,\"nel_lighted\":false}}", meshMaterials, "0,1");
	const std::string asset = "{\"asset\":{\"version\":\"2.0\"}";
	ASSERT_EQ(0u, text.find(asset));
	text = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"stuff/thing.max\"}}" + text.substr(asset.size());
	const std::string model = m_Project.write("props/converted.gltf", text);
	m_Project.write("props/converted.nel.gltf", "{\"materials\":[{\"name\":\"M0\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":20,\"nel_lighted\":true}}]}");
	CSession session;
	CDocument *doc = open(session, model);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	EXPECT_TRUE(hasProblem(doc->messages(), "is not used")) << "a sidecar beside it is not read";
	const SMetadataStorage s = doc->metadataStorage();
	EXPECT_TRUE(s.InFile);
	EXPECT_FALSE(s.CanChoose);
	EXPECT_TRUE(s.Reason.contains("never a sidecar")) << s.Reason.toStdString();
	const TNodeId m0 = named(doc, "M0");
	ASSERT_NE(NoNode, m0);
	EXPECT_EQ(BindingImported, doc->node(m0)->binding());
	EXPECT_TRUE(doc->node(m0)->params().bUnlighted) << "the file's data, not the sidecar's";
	// what the converter baked into the meshes it stored, and the keys of the default animations, are not edited: the
	// reason says to change the .max file and save it as glTF again
	{
		const CParamKey baked[] = { CParamKey(textureParam(0), TexFieldMapChannel), CParamKey(textureParam(0), TexFieldCropU), CParamKey(P_bColorVertex),
			CParamKey(P_iLightMapChannel), CParamKey(P_bExportTextureMatrix) };
		for (size_t i = 0; i < sizeof(baked) / sizeof(baked[0]); ++i)
		{
			QString reason;
			EXPECT_FALSE(doc->canEditParam(m0, baked[i], &reason)) << i;
			EXPECT_TRUE(reason.contains("part of the mesh stored in this glTF") && reason.contains("save it as glTF again")) << reason.toStdString();
		}
		// a file without nel_layout is of the first layout: its UVs carry the crop of a map, and no placement
		QString carried;
		EXPECT_FALSE(doc->canEditParam(m0, CParamKey(textureParam(0), TexFieldCropU), &carried));
		EXPECT_TRUE(carried.contains("The crop of texture slot 1 is baked into the UVs of the mesh")) << carried.toStdString();
		ASSERT_FALSE(doc->node(m0)->params().bExportTextureMatrix);
		EXPECT_FALSE(doc->canEditParam(m0, CParamKey(textureParam(0), TexFieldUOffset), &carried));
		EXPECT_TRUE(carried.contains("This glTF has the layout 1 of the NeL data, whose UVs carry the crop of a map alone")) << carried.toStdString();
		EXPECT_TRUE(carried.contains("are applied nowhere")) << carried.toStdString();
		EXPECT_FALSE(carried.contains("baked")) << carried.toStdString();
		EXPECT_FALSE(doc->canEditParam(m0, CParamKey(P_bExportTextureMatrix), &carried));
		EXPECT_TRUE(carried.contains("whose UVs carry no placement")) << carried.toStdString();
		CParamTrack track;
		track.Keys.push_back(CTrackKey(0, 0.f));
		track.Keys.push_back(CTrackKey(4800, 1.f));
		QString reason;
		EXPECT_FALSE(doc->canEditTrack(m0, 0, TexMatUOffset, &reason));
		EXPECT_TRUE(reason.contains("the default animation this glTF holds")) << reason.toStdString();
		// (the note of the placement says the same of them)
		CMaterialParams animated = doc->node(m0)->params();
		animated.bExportTextureMatrix = true;
		const QString note = QString::fromStdString(doc->backend()->placementAnimationNote(*doc, m0, animated, false));
		EXPECT_TRUE(note.endsWith(reason.section(' ', 3))) << note.toStdString() << " / " << reason.toStdString();
		EXPECT_FALSE(doc->setTrack(m0, 0, TexMatUOffset, track, 0, &reason));
		EXPECT_TRUE(reason.contains("save that as glTF again")) << reason.toStdString();
		EXPECT_FALSE(doc->isDirty());
	}
	ASSERT_TRUE(doc->setParam(m0, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse(fileText(model)));
	const NLGLTF::CJsonValue *extras = root.get("materials")->at(0)->get("extras");
	ASSERT_TRUE(extras && extras->get("nel_material_script"));
	NL3D::CMaterial back;
	std::string err;
	ASSERT_TRUE(NLGLTF::materialFromExtras(*extras, back, &err)) << err;
	EXPECT_TRUE(back.getDoubleSided());
	EXPECT_FALSE(back.isLighted());
	EXPECT_EQ("stuff/thing.max", root.get("asset")->get("extras")->getString("nel_source", ""));
	CSession other;
	CDocument *again = open(other, model);
	ASSERT_TRUE(again && again->isLoaded());
	EXPECT_EQ(BindingScript, again->node(named(again, "M0"))->binding());
	EXPECT_TRUE(again->node(named(again, "M0"))->params().bTwoSided);
}

namespace {

/// The glTF files of the .max converter in NEL_GLTF_SAMPLE_DIR, smallest first; empty without it.
std::vector<std::string> converterSamples(size_t maxBytes)
{
	std::vector<std::string> out;
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		return out;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::vector<std::pair<size_t, std::string>> sized;
	for (size_t i = 0; i < files.size(); ++i)
	{
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) != "gltf")
			continue;
		const size_t size = (size_t)NLMISC::CFile::getFileSize(files[i]);
		if (size <= maxBytes)
			sized.push_back(std::make_pair(size, files[i]));
	}
	std::sort(sized.begin(), sized.end());
	for (size_t i = 0; i < sized.size(); ++i)
		out.push_back(sized[i].second);
	return out;
}

/// Copies a converter glTF and its buffer into a folder; the copy's path
std::string copyConverterFile(const std::string &gltf, const std::string &folder)
{
	NLMISC::CFile::createDirectoryTree(folder);
	const std::string copy = NLMISC::CPath::standardizePath(folder, true) + NLMISC::CFile::getFilename(gltf);
	NLMISC::CFile::copyFile(copy, gltf);
	NLGLTF::CJsonValue root;
	if (root.parse(fileText(gltf)))
	{
		const NLGLTF::CJsonValue *buffers = root.get("buffers");
		for (size_t b = 0; buffers && b < buffers->size(); ++b)
		{
			const std::string uri = buffers->at(b)->getString("uri", "");
			if (!uri.empty() && uri.find(':') == std::string::npos)
				NLMISC::CFile::copyFile(NLMISC::CPath::standardizePath(folder, true) + uri, NLMISC::CFile::getPath(gltf) + uri);
		}
	}
	return copy;
}

std::string shapeMemoryBytes(NL3D::IShape *shape)
{
	NLMISC::CMemStream s(false);
	NL3D::CShapeStream ss(shape);
	ss.serial(s);
	return std::string((const char *)s.buffer(), s.length());
}

} // namespace

TEST_F(CUTMtledDocInFile, FilesOfTheMaxConverter)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// A sample another converter than this build's wrote is of another layout of the NeL data. The tools of this
	// build read an older layout with what it holds (no multi-LOD shape of the first, no property of a node before
	// the third) and refuse a newer one, so the files would not be what this test expects: said here, before a
	// file of it fails for that
	{
		const std::string first = fileText(samples[0]);
		const std::string::size_type at = first.find("\"nel_layout\":");
		const int layout = at == std::string::npos ? 1 : atoi(first.c_str() + at + 13);
		// (the files of the sample are converted from .max files saved at tick 0, which the converter writes with the layout
		// before the one that says a time)
		ASSERT_EQ(NLGLTF::FileTimeLayout - 1, layout)
		    << "the glTF files of NEL_GLTF_SAMPLE_DIR have the layout " << layout << " of the NeL data, and the converter of this build writes the layout "
		    << NLGLTF::FileTimeLayout - 1 << " for a .max file saved at tick 0: make the sample again with pipeline_max_export_gltf of this build (the README "
		    << "says how, under the tests)";
	}
	uint edited = 0, nullSaves = 0, lightmapped = 0;
	for (size_t f = 0; f < samples.size() && f < 60 && (edited < 2 || nullSaves < 2 || lightmapped < 1); ++f)
	{
		SCOPED_TRACE(samples[f]);
		const std::string folder = m_Project.graphics() + NLMISC::toString("/converted/%u", (uint)f);
		const std::string model = copyConverterFile(samples[f], folder);
		const std::string original = fileText(model);
		CSession session;
		ASSERT_TRUE(session.initialised() || m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString() << " " << doc->lastMessage().toStdString();
		EXPECT_TRUE(doc->metadataStorage().InFile);
		EXPECT_FALSE(doc->metadataStorage().CanChoose);
		// a material of a lightmapped shape is read-only, with its reason
		TNodeId target = NoNode;
		for (size_t i = 0; i < doc->topLevel().size(); ++i)
		{
			const TNodeId id = doc->topLevel()[i];
			QString reason;
			if (!doc->canEdit(id, &reason))
			{
				if (reason.contains("lightmap scene"))
					++lightmapped;
				continue;
			}
			if (target == NoNode && !doc->places(id).empty())
				target = id;
		}
		if (target == NoNode)
			continue;
		if (nullSaves < 2)
		{
			// a null save: the same bytes
			ASSERT_TRUE(doc->setParam(target, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(target)->params().bTwoSided)));
			ASSERT_TRUE(doc->setParam(target, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(target)->params().bTwoSided)));
			QString error;
			ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
			EXPECT_EQ(original, fileText(model));
			++nullSaves;
			continue;
		}
#ifdef MTLED_MESH_EXPORT_EXE
		// the export of the file as it was, then the edit
		// the material of the file the edited one is: the one of its name (assimp may order the materials of
		// its scene otherwise); a file whose names repeat is left for another
		uint index = 0;
		{
			NLGLTF::CJsonValue was;
			ASSERT_TRUE(was.parse(original));
			const NLGLTF::CJsonValue *materials = was.get("materials");
			uint found = 0;
			for (size_t m = 0; materials && m < materials->size(); ++m)
			{
				if (materials->at(m)->getString("name", "") == toUtf8(doc->node(target)->name()))
				{
					index = (uint)m;
					++found;
				}
			}
			if (found != 1)
				continue;
		}
		std::map<std::string, std::string> before, after;
		std::string output;
		ASSERT_TRUE(meshExport(model, folder + "/out_before/", before, output)) << output;
		ASSERT_TRUE(doc->setParam(target, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(12.f / 255.f, 34.f / 255.f, 56.f / 255.f))));
		ASSERT_TRUE(doc->setParam(target, CParamKey(P_bTwoSided), CParamValue::fromBool(!doc->node(target)->params().bTwoSided)));
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		const std::string saved = fileText(model);
		size_t begin = 0, end = 0;
		extrasRange(original, index, begin, end);
		expectSameOutside(original, saved, begin, end, false);
		// the material the file holds now
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(saved));
		NL3D::CMaterial edit;
		std::string err;
		ASSERT_TRUE(NLGLTF::materialFromExtras(*root.get("materials")->at(index)->get("extras"), edit, &err)) << err;
		ASSERT_TRUE(meshExport(model, folder + "/out_after/", after, output)) << output;
		// the same files; a shape that differs differs in that material only
		ASSERT_EQ(before.size(), after.size());
		uint differing = 0;
		for (std::map<std::string, std::string>::const_iterator it = before.begin(); it != before.end(); ++it)
		{
			ASSERT_TRUE(after.count(it->first)) << it->first;
			if (after[it->first] == it->second)
				continue;
			++differing;
			NLMISC::CSmartPtr<NL3D::IShape> a = readShape(folder + "/out_before/" + it->first);
			NLMISC::CSmartPtr<NL3D::IShape> b = readShape(folder + "/out_after/" + it->first);
			NL3D::CMeshBase *ma = dynamic_cast<NL3D::CMeshBase *>(a.getPtr());
			NL3D::CMeshBase *mb = dynamic_cast<NL3D::CMeshBase *>(b.getPtr());
			ASSERT_TRUE(ma && mb) << it->first;
			ASSERT_EQ(ma->getNbMaterial(), mb->getNbMaterial());
			for (uint m = 0; m < ma->getNbMaterial(); ++m)
			{
				if (materialBytes(ma->getMaterial(m)) == materialBytes(mb->getMaterial(m)))
					continue;
				EXPECT_EQ(materialBytes(edit), materialBytes(mb->getMaterial(m))) << it->first << " material " << m;
				ma->getMaterial(m) = mb->getMaterial(m);
			}
			EXPECT_EQ(shapeMemoryBytes(ma), shapeMemoryBytes(mb)) << it->first << ": the shape differs in more than the material";
		}
		EXPECT_GT(differing, 0u) << "the edited material is in no exported shape";
		++edited;
#else
		++edited;
#endif
	}
	EXPECT_GE(edited, 1u);
	EXPECT_GE(nullSaves, 1u);
	// the smallest file with a lightmap scene: the materials of its lightmapped shapes are read-only
	for (size_t f = 0; f < samples.size() && lightmapped == 0; ++f)
	{
		const std::string text = fileText(samples[f]);
		if (text.find("\"nel_lmscene\"") == std::string::npos || text.find("\"nel_lightmap\":true") == std::string::npos)
			continue;
		SCOPED_TRACE(samples[f]);
		const std::string model = copyConverterFile(samples[f], m_Project.graphics() + "/converted/lightmapped");
		CSession session;
		ASSERT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded());
		for (size_t i = 0; i < doc->topLevel().size(); ++i)
		{
			QString reason;
			if (doc->canEdit(doc->topLevel()[i], &reason) || !reason.contains("lightmap scene"))
				continue;
			++lightmapped;
			QString error;
			EXPECT_FALSE(doc->setParam(doc->topLevel()[i], CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error));
		}
		EXPECT_GT(lightmapped, 0u);
	}
	printf("converter files: %u edited and exported, %u null saves, %u read-only lightmapped materials seen\n", edited, nullSaves, lightmapped);
}

/// The lightmap scene a glTF of the .max converter carries holds the scene alone: one with bytes after it does not
/// collect (the stream of a damaged file, or of a later version whose version reads an earlier one), with the reason.
TEST_F(CUTMtledDocInFile, ALightmapSceneWithBytesAfterIt)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string sample;
	for (size_t f = 0; f < samples.size() && sample.empty(); ++f)
	{
		const std::string text = fileText(samples[f]);
		if (text.find("\"nel_lmscene\"") != std::string::npos && text.find("\"nel_lightmap\":true") != std::string::npos)
			sample = samples[f];
	}
	if (sample.empty())
		GTEST_SKIP() << "no glTF of the sample carries a lightmap scene";
	SCOPED_TRACE(sample);
	const std::string model = copyConverterFile(sample, m_Project.graphics() + "/converted/trailing");
	// as written, the scene collects
	{
		CSession session;
		ASSERT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << doc->lastMessage().toStdString();
		QString reason;
		std::unique_ptr<ILightmapSceneSource> source = doc->lightmapSceneSource(reason);
		ASSERT_TRUE(source) << reason.toStdString();
		NL3D::CLightmapScene scene;
		std::string error;
		EXPECT_TRUE(source->collect(scene, error, nullptr, std::function<void(float)>())) << error;
		session.close(doc);
	}
	// a byte after it: refused
	std::string text = fileText(model);
	const size_t blob = text.find("\"nel_lmscene\"");
	ASSERT_NE(std::string::npos, blob);
	const size_t data = text.find("\"data\":\"", blob);
	ASSERT_NE(std::string::npos, data);
	const size_t end = text.find('"', data + 8);
	ASSERT_NE(std::string::npos, end);
	text.insert(end, "00");
	{
		FILE *f = NLMISC::nlfopen(model, "wb");
		ASSERT_TRUE(f);
		fwrite(text.data(), 1, text.size(), f);
		fclose(f);
	}
	CSession session;
	ASSERT_TRUE(m_Project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << doc->lastMessage().toStdString();
	QString reason;
	std::unique_ptr<ILightmapSceneSource> source = doc->lightmapSceneSource(reason);
	ASSERT_TRUE(source) << reason.toStdString();
	NL3D::CLightmapScene scene;
	std::string error;
	EXPECT_FALSE(source->collect(scene, error, nullptr, std::function<void(float)>()));
	EXPECT_NE(std::string::npos, error.find("does not read")) << error;
}

/// A shape a glTF of the .max converter holds as the bytes of its file (nel_shape_blob, which the converter writes for a water, a
/// remanence or a flare whose parameters do not give it back), here that of such a node of the smallest file with one, put in the
/// extras of the node: the view shows it when the bytes hold the shape alone; followed by more bytes, the load says that the shape
/// does not load, naming the node, the file and why, and the view shows none of it.
TEST_F(CUTMtledDocInFile, AShapeHeldAsItsBytesWithBytesAfterIt)
{
	const std::vector<std::string> samples = converterSamples(3000000);
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string sample;
	for (size_t f = 0; f < samples.size() && sample.empty(); ++f)
	{
		const std::string text = fileText(samples[f]);
		if (text.find("\"nel_shape_class\":\"water\"") != std::string::npos || text.find("\"nel_shape_class\":\"remanence\"") != std::string::npos
		    || text.find("\"nel_shape_class\":\"flare\"") != std::string::npos)
			sample = samples[f];
	}
	if (sample.empty())
		GTEST_SKIP() << "no glTF of the sample up to 3 MB has a water, a remanence or a flare";
	SCOPED_TRACE(sample);
	const std::string model = copyConverterFile(sample, m_Project.graphics() + "/converted/blob");
	const std::string text = fileText(model);
	// the node of the first such shape, and the bytes of the shape the build gives
	SNelGltfBuild build;
	build.Path = model;
	std::vector<SNelGltfShape> shapes;
	std::vector<std::string> lines;
	std::string error;
	ASSERT_TRUE(buildNelGltfShapes(build, shapes, lines, error)) << error;
	uint node = 0;
	std::string bytes;
	for (const SNelGltfShape &shape : shapes)
	{
		if (bytes.empty() && shape.Shape && !dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr()))
		{
			node = shape.Node;
			bytes = shapeMemoryBytes(shape.Shape.getPtr());
		}
	}
	ASSERT_FALSE(bytes.empty()) << "no water, remanence or flare is built";
	const std::string followed = bytes + std::string(4, '\0');
	const std::string *const blobs[] = { &bytes, &followed };
	for (const std::string *blob : blobs)
	{
		const bool whole = blob == &bytes;
		SCOPED_TRACE(whole ? "whole" : "followed");
		NLGLTF::CGltfExtrasPatch patch;
		ASSERT_TRUE(patch.init(text, error)) << error;
		NLGLTF::CJsonValue value;
		value.setString(NLGLTF::bytesToHex(std::vector<uint8>(blob->begin(), blob->end())));
		const std::vector<std::pair<std::string, const NLGLTF::CJsonValue *>> members(1, std::make_pair(std::string("nel_shape_blob"), &value));
		ASSERT_TRUE(patch.setNodeExtrasMembers(node, members, error)) << error;
		std::string patched = text;
		ASSERT_TRUE(patch.apply(patched, error)) << error;
		{
			FILE *f = NLMISC::nlfopen(model, "wb");
			ASSERT_TRUE(f);
			fwrite(patched.data(), 1, patched.size(), f);
			fclose(f);
		}
		CSession session;
		ASSERT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << doc->lastMessage().toStdString();
		std::string said;
		for (const SProblem &problem : doc->messages())
			if (problem.Text.contains("(nel_shape_blob) does not load"))
				said += toUtf8(problem.Text) + " " + toUtf8(problem.Remedy) + "\n";
		uint unbuilt = 0;
		for (const SDocShape &d : doc->shapes())
			unbuilt += !d.Shape && d.SkipReason == "4 bytes follow the shape" ? 1 : 0;
		if (whole)
		{
			EXPECT_TRUE(said.empty()) << said;
			EXPECT_EQ(0u, unbuilt);
		}
		else
		{
			const std::string expected = "' that '" + NLMISC::CFile::getFilename(model)
			    + "' holds as the bytes of its file (nel_shape_blob) does not load (4 bytes follow the shape): the view shows none of it. Save the .max file as "
			      "glTF again.";
			EXPECT_NE(std::string::npos, said.find(expected)) << said;
			EXPECT_EQ(1u, unbuilt);
		}
		session.close(doc);
	}
}

#endif // NL_MTLED_WITH_ASSIMP

/* end of file */
