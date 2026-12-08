/**
 * \file ut_mtled_ctrl_glb.it.cpp
 * \brief A glTF of the .max converter packed into a .glb through the control endpoint (the files of
 * NEL_GLTF_SAMPLE_DIR, packed by the test; skipped without it): the Node page's methods on its nodes and a save into
 * its JSON chunk, and a binary glTF named .gltf: the Messages tab says so, and Save As glTF writes it as the .glb it is.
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

#include "ctrl_test_support.h"
#include "integration_support.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/json.h>
#include <nel/misc/path.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "../../../nel_gltf/gltf_json_patch.h"
#include "../../../../nel_unit_test/ut_glb_pack.h"

using NLMISC::CJsonValue;

namespace {

/// A call that must succeed; its result
CJsonValue ok(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue(), int timeoutMs = 60000)
{
	const SCtrlAnswer answer = client.call(method, args, timeoutMs);
	EXPECT_TRUE(answer.Ok) << method << " " << args.toString() << ": " << answer.Error;
	return answer.Result;
}

/// A call that must fail; its error
std::string refused(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue(), int timeoutMs = 60000)
{
	const SCtrlAnswer answer = client.call(method, args, timeoutMs);
	EXPECT_FALSE(answer.Ok) << method << " " << args.toString() << " was not refused: " << answer.Result.toString();
	return answer.Error;
}

CJsonValue idList(sint64 id)
{
	CJsonValue list = CJsonValue::array();
	list.push(CJsonValue(id));
	return list;
}

/// The smallest glTF of the .max converter in NEL_GLTF_SAMPLE_DIR with meshes; empty without it
std::string smallestWithMeshes()
{
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		return std::string();
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::vector<std::pair<size_t, std::string>> sized;
	for (const std::string &f : files)
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f)) == "gltf")
			sized.push_back(std::make_pair((size_t)NLMISC::CFile::getFileSize(f), f));
	std::sort(sized.begin(), sized.end());
	for (const std::pair<size_t, std::string> &s : sized)
	{
		std::string text;
		if (s.first < 500000 && NLUTGLB::readFileBytes(s.second, text) && text.find("\"nel_vertices\":") != std::string::npos)
			return s.second;
	}
	return std::string();
}

bool writeBytes(const QString &path, const std::string &bytes)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	return f.open(QIODevice::WriteOnly) && f.write(bytes.data(), (qint64)bytes.size()) == (qint64)bytes.size();
}

std::string bytesOf(const QString &path)
{
	std::string bytes;
	NLUTGLB::readFileBytes(path.toUtf8().constData(), bytes);
	return bytes;
}

/// The binary chunk of a .glb, empty for bytes that are no .glb the format allows
std::string binChunkOf(const std::string &bytes)
{
	NLGLTF::SGlbChunks chunks;
	std::string error;
	if (!NLGLTF::readGlbChunks(bytes, chunks, error) || !chunks.HasBin)
		return std::string();
	return bytes.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin);
}

} // namespace

/// The Node page's methods on a node of a .glb of the converter and a save into it; a binary glTF named .gltf said in
/// the Messages tab, and copied by Save As glTF as the .glb it is
TEST(MtledCtrlGlb, AGlbOfTheConverterThroughTheEndpoint)
{
	const std::string sample = smallestWithMeshes();
	if (sample.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter), or none of it has meshes";
	CCtrlFixture f;
	std::string glb, error;
	ASSERT_TRUE(NLUTGLB::packGltfBytes(sample, glb, error)) << error;
	ASSERT_TRUE(writeBytes(f.Editor.Project.file("models/twin.glb"), glb));
	ASSERT_TRUE(writeBytes(f.Editor.Project.file("models/binary.gltf"), glb));
	const std::string bin = binChunkOf(glb);
	ASSERT_FALSE(bin.empty());
	QString startError;
	ASSERT_TRUE(f.start(startError)) << startError.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", "models/twin.glb").set("timeout_ms", 120000), 130000);
		const std::string loaded = ok(client, "app.messages").toString();
		EXPECT_NE(std::string::npos, loaded.find("This glTF was saved from a .max file")) << loaded;
		EXPECT_EQ(std::string::npos, loaded.find("The export of this glTF fails")) << loaded;
		// a node with a shape: its LOD distance through the Node page's methods
		const CJsonValue meshes = ok(client, "scene.nodes", json("{\"kind\": \"mesh\"}"));
		sint64 node = 0;
		for (uint i = 0; i < meshes.get("nodes").size() && !node; ++i)
			if (meshes.get("nodes").at(i).get("shapes").size())
				node = meshes.get("nodes").at(i).get("id").getInt(0);
		ASSERT_NE(0, node) << meshes.toString().substr(0, 2000);
		const CJsonValue got = ok(client, "node.get", CJsonValue::object().set("nodes", idList(node)).set("keys", json("[\"lod.dist_max\"]")));
		EXPECT_TRUE(got.get("stores_properties").getBool()) << got.toString();
		EXPECT_TRUE(got.get("properties").at(0).get("editable").getBool()) << got.toString();
		const CJsonValue set = ok(client, "node.set", CJsonValue::object().set("nodes", idList(node)).set("values", json("{\"lod.dist_max\": 151}")));
		EXPECT_TRUE(set.get("changed").getBool()) << set.toString();
		ok(client, "doc.save", CJsonValue(), 120000);
		EXPECT_FALSE(ok(client, "app.state").get("scene").get("dirty").getBool());

		// a binary glTF named .gltf: said at its load; Save As glTF writes it as the .glb it is
		ok(client, "doc.open", CJsonValue::object().set("path", "models/binary.gltf").set("timeout_ms", 120000), 130000);
		const std::string named = ok(client, "app.messages").toString();
		EXPECT_NE(std::string::npos, named.find("it is a binary glTF (a .glb) named .gltf: it is read as the .glb it is. Rename it to .glb.")) << named;
		EXPECT_NE(std::string::npos, refused(client, "doc.save_as", json("{\"path\": \"models/copy.gltf\"}"), 130000).find("is not a .glb file")) << "a copy of a .glb is a .glb";
		const CJsonValue copied = ok(client, "doc.save_as", json("{\"path\": \"models/copy.glb\"}"), 130000);
		EXPECT_TRUE(copied.get("opened").getBool()) << copied.toString();
	});
	// the property in the JSON chunk of the saved .glb, its binary chunk as it was
	const std::string saved = bytesOf(f.Editor.Project.file("models/twin.glb"));
	EXPECT_TRUE(binChunkOf(saved) == bin) << "the binary chunk of the saved .glb";
	EXPECT_NE(std::string::npos, saved.find("\"lod.dist_max\":151"));
	// the copy is a .glb that holds the binary chunk
	const std::string copy = bytesOf(f.Editor.Project.file("models/copy.glb"));
	EXPECT_TRUE(NLGLTF::isGlbBytes(copy));
	EXPECT_TRUE(binChunkOf(copy) == bin);
}

/* end of file */
