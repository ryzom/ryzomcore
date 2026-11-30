/**
 * \file ut_mtled_doc_session.test.cpp
 * \brief The project of a session: taken as a whole (its path rules, nel.cfg, the workspace, the key of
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

#include <gtest/gtest.h>

#include "doc/document.h"
#include "doc/session.h"

#include "doc_test_util.h"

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
/// texture folder of nel.cfg)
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
	// the workspace of the first project is read once asked for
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
