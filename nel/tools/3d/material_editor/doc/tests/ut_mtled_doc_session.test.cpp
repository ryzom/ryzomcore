/**
 * \file ut_mtled_doc_session.test.cpp
 * \brief The project of a session: taken as a whole (its path rules, the workspace, the key of
 * the probe's results), refused while a model is open, and none after a project that cannot be used.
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

#include <algorithm>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/texture_file.h>

#include <gtest/gtest.h>

#include "doc/document.h"
#include "doc/session.h"

#include "doc_test_util.h"
#include "fake_backend.h"

using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

QString qs(const std::string &text)
{
	return QString::fromStdString(text);
}

/// The file a texture name resolves to in the session's project, '/' separators; empty when none
QString resolved(const CSession &session, const std::string &name)
{
	const NLPIPELINE::CAssetPathResult result = session.assetPaths().resolveTexture(name);
	return result.ok() ? QDir::fromNativeSeparators(QString::fromUtf8(result.Path.c_str())) : QString();
}

/// A project with a texture of a name and a model that names it (an OBJ in models/, the texture in the
/// texture folder of the build workspace)
void writeProject(const CScratchProject &project, const std::string &textureContent)
{
	project.write("textures/stone.png", textureContent);
	project.write("models/crate.obj", "mtllib crate.mtl\no Crate\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl Stone\nf 1/1/1 2/2/1 3/3/1\n");
	project.write("models/crate.mtl", "newmtl Stone\nKd 0.5 0.5 0.5\nmap_Kd stone.png\n");
}

} // namespace

TEST(CUTMtledDocSession, AnotherProjectIsTakenAsAWhole)
{
	CScratchProject first("doc_session_first");
	CScratchProject second("doc_session_second");
	writeProject(first, "first");
	writeProject(second, "second");
	CSession session;
	ASSERT_TRUE(first.initSession(session));
	int changes = 0;
	QObject::connect(&session, &CSession::projectChanged, [&changes]() { ++changes; });
	const std::shared_ptr<CSessionProject> before = session.project();
	EXPECT_EQ(resolved(session, "stone.png"), qs(first.graphics()) + "/textures/stone.png");
	EXPECT_EQ(session.probe()->settings().Graphics, qs(first.graphics()));
	// the workspace of the first project
	EXPECT_EQ(session.workspaceFolders().workspace().Folder, qs(first.root()) + "/leveldesign/workspace");

	ASSERT_TRUE(second.initSession(session));
	EXPECT_EQ(changes, 1);
	// another object: nothing of the first one is in use, the first stays as it was for whoever holds it
	EXPECT_NE(session.project().get(), before.get());
	EXPECT_EQ(before->graphics(), qs(first.graphics()));
	EXPECT_EQ(session.root(), qs(second.root()));
	EXPECT_EQ(session.graphics(), qs(second.graphics()));
	EXPECT_EQ(resolved(session, "stone.png"), qs(second.graphics()) + "/textures/stone.png");
	EXPECT_EQ(session.workspaceFolders().workspace().Folder, qs(second.root()) + "/leveldesign/workspace");
	// the key of the probe's results is the project's
	EXPECT_EQ(session.probe()->settings().Root, qs(second.root()));
	EXPECT_EQ(session.probe()->settings().Graphics, qs(second.graphics()));

	// a model of each project resolves its texture in its own project
	CDocument *doc = session.open(qs(second.graphics()) + "/models/crate.obj", OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const NLPIPELINE::CAssetPathResult texture = doc->resolveTexture("stone.png");
	ASSERT_TRUE(texture.ok());
	EXPECT_EQ(fileText(texture.Path), "second");
	session.close(doc);
	ASSERT_TRUE(first.initSession(session));
	doc = session.open(qs(first.graphics()) + "/models/crate.obj", OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_EQ(fileText(doc->resolveTexture("stone.png").Path), "first");
}

namespace {

/// The problems of the textures of a document (of one material: only) of a severity, text and remedy, one line each
QStringList textureProblems(const CDocument &doc, TNodeId only = NoNode, TSeverity severity = SeverityError)
{
	QStringList said;
	for (TNodeId id : doc.nodeIds())
		for (const SProblem &problem : doc.node(id)->problems())
			if ((only == NoNode || id == only) && problem.Source == ProblemTexture && problem.Severity == severity)
				said << problem.Text + " " + problem.Remedy;
	return said;
}

/// An OBJ of one triangle per texture name, in the folder of the graphics folder
std::string writeModel(const CScratchProject &project, const std::string &relative, const std::vector<std::string> &textures)
{
	const std::string stem = NLMISC::CFile::getFilenameWithoutExtension(relative);
	std::string obj = "mtllib " + stem + ".mtl\no Model\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n", mtl;
	for (size_t i = 0; i < textures.size(); ++i)
	{
		const std::string name = NLMISC::toString("M%u", (uint)i);
		mtl += "newmtl " + name + "\nKd 0.5 0.5 0.5\nmap_Kd " + textures[i] + "\n";
		obj += "usemtl " + name + "\nf 1/1/1 2/2/1 3/3/1\n";
	}
	project.write(NLMISC::CFile::getPath(relative) + stem + ".mtl", mtl);
	return project.write(relative, obj);
}

} // namespace

// A texture is looked up by its name in the texture folders of every project of the build workspace, and in no folder only
// graphics/nel.cfg names
TEST(CUTMtledDocSession, ATextureNameIsLookedUpInTheFoldersOfEveryProjectOfTheWorkspace)
{
	CScratchProject project("doc_session_lookup", false);
	project.writeWorkspaceProject("common/props", "ShapeSourceDirectories = [ \"stuff/props\" ]\nMapSourceDirectories = [ \"stuff/props/maps\", \"stuff/props/gone\" ]\n");
	project.writeWorkspaceProject("continents/other", "Name = \"other\"\nMapSourceDirectories = [ \"stuff/\" + Name + \"/maps\" ]\n"
	                                                  "MapUncompressedSourceDirectories = [ \"stuff/other/plain\" ]\n");
	project.write("nel.cfg", "Identifier = \"NL_MTLED_LOOKUP\";\nDatabaseTextureSearchPaths = { \"stuff/unlisted\" };\n");
	project.write("stuff/props/maps/own.png", "own");
	project.write("stuff/other/maps/theirs.tga", "theirs");
	project.write("stuff/other/plain/plain.png", "plain");
	project.write("stuff/unlisted/unlisted.png", "unlisted");
	// the same name in two projects: one file twice, and two files
	project.write("stuff/props/maps/copied.png", "one");
	project.write("stuff/other/maps/copied.png", "one");
	project.write("stuff/props/maps/two.png", "a file");
	project.write("stuff/other/maps/two.png", "another file");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const QString graphics = qs(project.graphics());
	EXPECT_EQ(session.textureFolders(), QStringList() << graphics + "/stuff/props/maps/" << graphics + "/stuff/other/maps/" << graphics + "/stuff/other/plain/");
	// a folder of a list that is not on disk has no textures: no error
	EXPECT_TRUE(session.textureFolderErrors().isEmpty()) << session.textureFolderErrors().join("\n").toStdString();
	EXPECT_EQ(resolved(session, "own.png"), graphics + "/stuff/props/maps/own.png");
	EXPECT_EQ(resolved(session, "theirs.png"), graphics + "/stuff/other/maps/theirs.tga") << "of another project, by its stem";
	EXPECT_EQ(resolved(session, "R:\\graphics\\stuff\\moved\\plain.png"), graphics + "/stuff/other/plain/plain.png") << "a path that is not there, by its name";
	EXPECT_EQ(resolved(session, "copied.png"), graphics + "/stuff/props/maps/copied.png");
	EXPECT_TRUE(resolved(session, "unlisted.png").isEmpty()) << resolved(session, "unlisted.png").toStdString();
	EXPECT_EQ(resolved(session, "R:\\graphics\\stuff\\unlisted\\unlisted.png"), graphics + "/stuff/unlisted/unlisted.png") << "by its path";

	// what is said of the two that are not found, with the project of the model as the place of a texture folder
	CDocument *doc = session.open(qs(writeModel(project, "stuff/props/crate.obj", { "own.png", "theirs.tga", "unlisted.png", "two.png" })), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const QStringList said = textureProblems(*doc);
	ASSERT_EQ(said.size(), 2) << said.join("\n").toStdString();
	EXPECT_EQ(said[0], QString("Texture 1 of 'M2': 'unlisted.png' is not found: the material stores its name only, and no file of that name is in the 3 texture "
	                           "folders of the build workspace or beside the model. Choose the texture again, put the file into a texture folder, or list its "
	                           "folder in MapSourceDirectories of common/props/directories.py."));
	EXPECT_EQ(said[1], QString("Texture 1 of 'M3': 'two.png' is in several texture folders of the build workspace as files that differ, of which the build keeps "
	                           "one: '%1', '%2'. Remove or rename the duplicates, or choose the texture by its path.")
	                       .arg(QDir::toNativeSeparators("stuff/props/maps/two.png"), QDir::toNativeSeparators("stuff/other/maps/two.png")));
	session.close(doc);

	// the workspace is read again before a load
	project.writeWorkspaceProject("continents/other", "MapSourceDirectories = [ \"stuff/unlisted\" ]\n");
	EXPECT_TRUE(resolved(session, "unlisted.png").isEmpty());
	doc = session.open(qs(project.graphics()) + "/stuff/props/crate.obj", OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_EQ(resolved(session, "unlisted.png"), graphics + "/stuff/unlisted/unlisted.png");
	EXPECT_EQ(resolved(session, "two.png"), graphics + "/stuff/props/maps/two.png");
	const QStringList after = textureProblems(*doc);
	ASSERT_EQ(after.size(), 1) << after.join("\n").toStdString();
	EXPECT_TRUE(after[0].contains("'theirs.tga' is not found")) << after[0].toStdString();
}

namespace {

/// A document whose first material stores paths in its first texture slots
class CStoredPathsBackend : public CFakeBackend
{
public:
	explicit CStoredPathsBackend(const std::vector<std::string> &paths)
	    : m_Paths(paths)
	{
	}
	bool load(const SLoadContext &context, SLoadResult &result) override
	{
		if (!CFakeBackend::load(context, result))
			return false;
		CMaterialNode &node = result.Nodes.front();
		NLMTL::CMaterialParams params = node.params();
		for (size_t i = 0; i < m_Paths.size(); ++i)
		{
			params.Slots[i].Kind = NLMTL::TexMapBitmap;
			params.Slots[i].File = m_Paths[i];
			params.Slots[i].Enabled = true;
		}
		node.setParams(params);
		return true;
	}

private:
	std::vector<std::string> m_Paths;
};

CDocument *openStoredPaths(CSession &session, const CScratchProject &project, const std::string &relative, const std::vector<std::string> &paths)
{
	return session.openWithBackend(qs(project.graphics() + "/" + relative), std::unique_ptr<IBackend>(new CStoredPathsBackend(paths)));
}

} // namespace

// A texture the view shows from the path stored, of which the build has no file of that name, or another one: said, as the game does
// not show what the view shows. It needs attention in a file a project exports; of any other file it is information
TEST(CUTMtledDocSession, ATextureTheBuildDoesNotFindIsSaidThoughItIsShown)
{
	CScratchProject project("doc_session_unbuilt", false);
	project.writeWorkspaceProject("common/props", "ShapeSourceDirectories = [ \"stuff/props\" ]\nMapSourceDirectories = [ \"stuff/props/maps\" ]\n");
	project.writeWorkspaceProject("common/other", "MapSourceDirectories = [ \"stuff/other/maps\" ]\n");
	project.write("stuff/unlisted/lost.png", "lost");
	project.write("stuff/unlisted/own.png", "an older one");
	project.write("stuff/props/maps/own.png", "own");
	project.write("stuff/unlisted/same.png", "same");
	project.write("stuff/other/maps/same.png", "same");
	project.write("stuff/props/maps/two.png", "a file");
	project.write("stuff/other/maps/two.png", "another file");
	project.write("stuff/props/maps/good.png", "good");
	const std::vector<std::string> textures = { "R:\\graphics\\stuff\\unlisted\\lost.png", "R:\\graphics\\stuff\\unlisted\\own.png",
		"R:\\graphics\\stuff\\unlisted\\same.png", "R:\\graphics\\stuff\\props\\maps\\two.png", "R:\\graphics\\stuff\\props\\maps\\good.png" };
	const TNodeId wood = CFakeBackend::NodeWood;
	const auto native = [](const char *path) { return QDir::toNativeSeparators(path); };
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = openStoredPaths(session, project, "stuff/props/crate.model", textures);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	EXPECT_EQ(QDir::fromNativeSeparators(qs(doc->resolveTexture(textures[0]).Path)), qs(project.graphics()) + "/stuff/unlisted/lost.png") << "shown from its path";
	EXPECT_TRUE(textureProblems(*doc, wood).isEmpty()) << textureProblems(*doc, wood).join("\n").toStdString();
	const QStringList said = textureProblems(*doc, wood, SeverityWarning);
	ASSERT_EQ(said.size(), 3) << said.join("\n").toStdString();
	EXPECT_EQ(said[0].toStdString(), QString("Texture 1 of 'Wood': 'lost.png' is shown from '%1', but no texture folder of the build workspace has a file of that name: the game does "
	                                         "not find it. Choose a texture of a texture folder, or list the folder of this one in MapSourceDirectories of common/props/directories.py.")
	                                     .arg(native("stuff/unlisted/lost.png"))
	                                     .toStdString());
	EXPECT_EQ(said[1].toStdString(), QString("Texture 2 of 'Wood': 'own.png' is shown from '%1', but the game gets another file of that name: '%2'. Choose the file the game gets, or "
	                                         "give one of the two another name.")
	                                     .arg(native("stuff/unlisted/own.png"), native("stuff/props/maps/own.png"))
	                                     .toStdString());
	EXPECT_EQ(said[2].toStdString(), QString("Texture 4 of 'Wood': 'two.png' is shown from '%1', but several texture folders of the build workspace have files of that name that "
	                                         "differ, of which the build keeps one: '%2', '%1'. Remove or rename the duplicates.") // (the projects by name)
	                                     .arg(native("stuff/props/maps/two.png"), native("stuff/other/maps/two.png"))
	                                     .toStdString());
	session.close(doc);
	// the same in a folder no project exports
	doc = openStoredPaths(session, project, "stuff/work/crate.model", textures);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_TRUE(textureProblems(*doc, wood, SeverityWarning).isEmpty());
	EXPECT_EQ(textureProblems(*doc, wood, SeverityInfo).size(), 3);
	session.close(doc);
	// what the build finds is not known without a workspace
	CScratchProject bare("doc_session_unbuilt_bare", false);
	bare.write("stuff/unlisted/lost.png", "lost");
	CSession none;
	ASSERT_TRUE(bare.initSession(none));
	doc = openStoredPaths(none, bare, "stuff/props/crate.model", { textures[0] });
	ASSERT_TRUE(doc && doc->isLoaded());
	for (TSeverity severity : { SeverityError, SeverityWarning, SeverityInfo })
		EXPECT_TRUE(textureProblems(*doc, wood, severity).isEmpty()) << textureProblems(*doc, wood, severity).join("\n").toStdString();
}

// Without a build workspace nothing is looked up by its name, which is said with the path looked for, the rule and the remedy
TEST(CUTMtledDocSession, WithoutAWorkspaceTexturesAreFoundByTheirPathsOnly)
{
	CScratchProject project("doc_session_no_workspace", false);
	project.write("nel.cfg", "Identifier = \"NL_MTLED_LOOKUP\";\nDatabaseTextureSearchPaths = { \"textures\" };\n");
	project.write("textures/stone.png", "stone");
	project.write("models/beside.png", "beside");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	EXPECT_TRUE(session.textureFolders().isEmpty()) << session.textureFolders().join(", ").toStdString();
	ASSERT_EQ(session.textureFolderErrors().size(), 1);
	EXPECT_EQ(session.textureFolderErrors()[0],
	    QString("Textures are looked for by their names in the texture folders the projects of the build workspace list (MapSourceDirectories and the like of each "
	            "directories.py), and there is no build workspace: '%1' does not exist. Check out the leveldesign folder of the project there.")
	        .arg(QDir::toNativeSeparators(qs(project.root()) + "/leveldesign/workspace")));
	EXPECT_TRUE(resolved(session, "stone.png").isEmpty());
	EXPECT_EQ(resolved(session, "R:\\graphics\\textures\\stone.png"), qs(project.graphics()) + "/textures/stone.png");
	CDocument *doc = session.open(qs(writeModel(project, "models/crate.obj", { "stone.png", "beside.png" })), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const QStringList said = textureProblems(*doc);
	ASSERT_EQ(said.size(), 1) << said.join("\n").toStdString();
	EXPECT_TRUE(said[0].startsWith("Texture 1 of 'M0': 'stone.png' is not found: the material stores its name only, and no file of that name is beside the model, and "
	                               "there is no build workspace, whose texture folders its name is looked for in."))
	    << said[0].toStdString();
}

namespace {

/// A document whose Standard material the exporter's path built, with a texture of its own: the build names it by the file name
/// alone, the parameters of the material hold the string the file stores, but for a map the editor does not show
class CStandardTextureBackend : public CFakeBackend
{
public:
	bool load(const SLoadContext &context, SLoadResult &result) override
	{
		if (!CFakeBackend::load(context, result))
			return false;
		for (CMaterialNode &node : result.Nodes)
		{
			if (node.id() != CFakeBackend::NodeStandard)
				continue;
			NLMTL::CMaterialParams params = node.params();
			params.Slots[0].Kind = NLMTL::TexMapBitmap;
			params.Slots[0].File = Stored;
			params.Slots[0].Enabled = true;
			node.setParams(params);
		}
		return true;
	}
	bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const override
	{
		if (id != CFakeBackend::NodeStandard)
			return CFakeBackend::fixedMaterial(id, material);
		material = NL3D::CMaterial();
		material.initLighted();
		material.setTexture(0, new NL3D::CTextureFile("wood.png"));
		material.setTexture(1, new NL3D::CTextureFile("bump.png"));
		return true;
	}
	std::string Stored;
};

/// The file a stage of a material names, from the graphics folder; empty for the placeholder
QString stageFile(const NL3D::CMaterial &material, uint8 stage, const CScratchProject &project)
{
	const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(material.getTexture(stage));
	return file ? QDir::fromNativeSeparators(QString::fromUtf8(file->getFileName().c_str())).mid(file->getFileName().empty() ? 0 : (int)project.graphics().size() + 1) : QString("no texture");
}

} // namespace

// The view draws a Standard material, which the exporter's path builds with the names of its files alone, with the files its
// stored strings give, as its problems and its map buttons do; and a map of it that is not found is said
TEST(CUTMtledDocSession, AStandardMaterialIsDrawnWithTheFileItsStoredPathGives)
{
	CScratchProject project("doc_session_standard");
	project.write("stuff/unlisted/wood.png", "wood");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	std::unique_ptr<CStandardTextureBackend> backend(new CStandardTextureBackend());
	backend->Stored = "R:\\graphics\\stuff\\unlisted\\wood.png";
	CDocument *doc = session.openWithBackend(qs(project.graphics()) + "/standard.model", std::move(backend));
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	NL3D::CMaterial view;
	QString error;
	ASSERT_TRUE(doc->buildMaterial(CFakeBackend::NodeStandard, TexturesForPreview, view, &error)) << error.toStdString();
	EXPECT_EQ(stageFile(view, 0, project), QString("stuff/unlisted/wood.png"));
	// the other map is in no texture folder: the placeholder, and it is said, though the material page does not show the map
	EXPECT_EQ(stageFile(view, 1, project), QString());
	const QStringList said = textureProblems(*doc, CFakeBackend::NodeStandard);
	ASSERT_EQ(said.size(), 1) << said.join("\n").toStdString();
	EXPECT_TRUE(said[0].contains("the export reads: 'bump.png' is not found")) << said[0].toStdString();
	// and that the build does not find the one the view shows is said of it too
	const QStringList shown = textureProblems(*doc, CFakeBackend::NodeStandard, SeverityInfo);
	ASSERT_EQ(shown.size(), 1) << shown.join("\n").toStdString();
	EXPECT_TRUE(shown[0].contains("but no texture folder of the build workspace has a file of that name: the game does not find it")) << shown[0].toStdString();
	// the export names the files as before
	ASSERT_TRUE(doc->buildMaterial(CFakeBackend::NodeStandard, TexturesAsExported, view, &error)) << error.toStdString();
	EXPECT_EQ(static_cast<NL3D::CTextureFile *>(view.getTexture(0))->getFileName(), std::string("wood.png"));
	// it is found by its name once it is in a texture folder
	project.write("textures/bump.png", "bump");
	session.reloadTextureFolders();
	doc->refreshTextureProblems();
	EXPECT_TRUE(textureProblems(*doc, CFakeBackend::NodeStandard).isEmpty()) << textureProblems(*doc, CFakeBackend::NodeStandard).join("\n").toStdString();
	ASSERT_TRUE(doc->buildMaterial(CFakeBackend::NodeStandard, TexturesForPreview, view, &error)) << error.toStdString();
	EXPECT_EQ(stageFile(view, 1, project), QString("textures/bump.png"));
}

#ifdef NL_MTLED_WITH_MAX
// A weapon whose Standard materials store the paths of their textures, in the project that exports it: every texture is found and
// drawn (the ones of the accessories are those of the texture folder its project lists)
TEST(CUTMtledDocSession, TheStandardMaterialsOfAWeaponAreDrawnWithTheirTextures)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const QString root = QFileInfo(QDir::cleanPath(qs(graphics))).absolutePath();
	if (!QFileInfo(workspaceFolderOfRoot(root)).isDir())
		GTEST_SKIP() << "the project of NEL_GRAPHICS_DIR has no build workspace: " << workspaceFolderOfRoot(root).toStdString();
	CSession session;
	session.setProbing(false);
	QString error;
	ASSERT_TRUE(session.useProject(root, QString(), &error)) << error.toStdString();
	CDocument *doc = session.open(QDir::cleanPath(qs(graphics)) + "/stuff/generique/agents/accessories/ge_wea_fusil.max", OpenBlocking, &error);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage() : error).toStdString();
	EXPECT_TRUE(textureProblems(*doc).isEmpty()) << textureProblems(*doc).join("\n").toStdString();
	const QString accessories = "stuff/generique/agents/_textures/accessories/";
	int drawn = 0;
	QStringList ofAccessories;
	for (TNodeId id : doc->nodeIds())
	{
		NL3D::CMaterial view, exported;
		if (doc->node(id)->kind() != NodeStandard || !doc->buildMaterial(id, TexturesAsExported, exported) || !doc->buildMaterial(id, TexturesForPreview, view))
			continue;
		const NL3D::CTextureFile *named = dynamic_cast<const NL3D::CTextureFile *>(exported.getTexture(0));
		const NL3D::CTextureFile *shown = dynamic_cast<const NL3D::CTextureFile *>(view.getTexture(0));
		if (!named)
			continue;
		ASSERT_TRUE(shown);
		EXPECT_FALSE(shown->getFileName().empty()) << "the placeholder for '" << named->getFileName() << "' of '" << doc->node(id)->name().toStdString() << "'";
		EXPECT_EQ(NLMISC::toLowerAscii(NLMISC::CFile::getFilename(shown->getFileName())), NLMISC::toLowerAscii(named->getFileName()));
		const QString file = QDir::fromNativeSeparators(qs(shown->getFileName()));
		if (file.contains(accessories))
			ofAccessories << file.mid(file.indexOf(accessories) + accessories.size());
		++drawn;
	}
	EXPECT_EQ(drawn, 8);
	ofAccessories.sort();
	EXPECT_EQ(ofAccessories, QStringList() << "g_arme_fromage.png" << "g_arme_fromage_b.png" << "g_arme_manche_chargeur.png");
	session.close(doc);
}
#endif

TEST(CUTMtledDocSession, TheProjectChangesOnlyWithNoModelOpen)
{
	CScratchProject first("doc_session_open_first");
	CScratchProject second("doc_session_open_second");
	writeProject(first, "first");
	CSession session;
	ASSERT_TRUE(first.initSession(session));
	CDocument *doc = session.open(qs(first.graphics()) + "/models/crate.obj", OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	QString error;
	EXPECT_FALSE(session.useProject(qs(second.root()), QString(), &error));
	EXPECT_TRUE(error.contains("crate.obj")) << error.toStdString();
	EXPECT_TRUE(error.contains("close it first")) << error.toStdString();
	EXPECT_EQ(session.graphics(), qs(first.graphics()));
	session.close(doc);
	EXPECT_TRUE(session.useProject(qs(second.root()), QString(), &error)) << error.toStdString();
	EXPECT_EQ(session.graphics(), qs(second.graphics()));
}

TEST(CUTMtledDocSession, AProjectThatCannotBeUsedLeavesNone)
{
	CScratchProject project("doc_session_none");
	writeProject(project, "texture");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	ASSERT_TRUE(session.initialised());
	QString error;
	EXPECT_FALSE(session.useProject(QString(), qs(project.scratch().dir() + "no_such_folder"), &error));
	EXPECT_FALSE(error.isEmpty());
	// nothing of the project before stays
	EXPECT_FALSE(session.initialised());
	EXPECT_TRUE(session.textureFolders().isEmpty());
	EXPECT_TRUE(resolved(session, "stone.png").isEmpty());
	EXPECT_EQ(session.open(qs(project.graphics()) + "/models/crate.obj", OpenBlocking, &error), (CDocument *)nullptr);
	EXPECT_TRUE(error.contains("No project")) << error.toStdString();
}

/* end of file */
