/**
 * \file integration_support.cpp
 * \brief See integration_support.h.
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

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QThread>

#include "integration_support.h"

#include "viewport/zone_light_preview.h"
#include "project.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/node_page.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/particle_system.h"
#include "doc/session.h"

#include <nel/3d/flare_shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/texture_file.h>

#include <memory>
#include <set>

namespace NLMTLCORPUS {
const char *Building = "stuff/tryker/decors/constructions/lod/tr_embarquadere.max";
const char *StaticMesh = "landscape/water/datasreusable/chute/chutea.max";
const char *Waterfall = "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max";
const char *Water = "landscape/water/meshes/lacustre/r2_lacustre/water_r2_lacustre.max";
const char *MultiBitmap = "stuff/fyros/decors/vegetations/sans_croisillon/fy_s2_papaleaf_a.max";
const char *Character = "stuff/fyros/agents/actors/male/fy_hom_armor01.max";
}

namespace {

QByteArray floats(const std::vector<float> &values)
{
	return QByteArray((const char *)values.data(), (int)(values.size() * sizeof(float)));
}

/// The texture files a material's parameters name.
void textureStrings(const NLMTL::CMaterialParams &params, std::set<std::string> &out)
{
	for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
	{
		const NLMTL::CTextureSlot &slot = params.Slots[s];
		if (!slot.File.empty())
			out.insert(slot.File);
		for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
			if (!slot.MultiFiles[k].empty())
				out.insert(slot.MultiFiles[k]);
		for (uint k = 0; k < NLMTL::NumCubeFaces; ++k)
			if (!slot.CubeFiles[k].empty())
				out.insert(slot.CubeFiles[k]);
	}
}

} // namespace

QString corpusGraphics()
{
	const QString dir = QDir::fromNativeSeparators(qEnvironmentVariable("NEL_GRAPHICS_DIR"));
	if (dir.isEmpty() || !QFileInfo(dir).isDir())
		return QString();
	return CProject::normalisePath(dir);
}

// ---------------------------------------------------------------------------------------------
// CIntegrationProject

CIntegrationProject::CIntegrationProject()
{
	m_Scratch.make(QStringList() << "project/.nel/"
	                             << "project/graphics/textures/");
	m_TextureFolders << "textures";
	writeConfig();
}

void CIntegrationProject::writeConfig()
{
	QString text = "Identifier = \"NL_MTLED_INTEGRATION\";\n\nRemapExtensions = {\n\t\"tga\", \"png\",\n\t\"png\", \"tga\",\n};\n\n"
	               "DatabaseTextureSearchPaths = {\n";
	for (const QString &folder : m_TextureFolders)
		text += "\t\"" + folder + "\",\n";
	text += "};\n";
	QFile out(file("nel.cfg"));
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(text.toUtf8());
	// the particle folders of the copied particle systems
	if (!m_ParticleFolders.isEmpty())
	{
		QString ps = "PsSourceDirectories = [ ]\n";
		for (const QString &folder : m_ParticleFolders)
			ps += "PsSourceDirectories += [ \"" + folder + "\" ]\n";
		writeWorkspaceProject(ParticleWorkspaceProject, ps);
	}
}

void CIntegrationProject::writeWorkspaceProject(const QString &project, const QString &text)
{
	const QString path = root() + "/leveldesign/workspace/" + project + "/directories.py";
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(text.toUtf8());
}

void CIntegrationProject::writeWorkspaceProcess(const QString &project, const QString &text)
{
	const QString path = root() + "/leveldesign/workspace/" + project + "/process.py";
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(text.toUtf8());
}

QString CIntegrationProject::writeTexture(const QString &relative, const QColor &a, const QColor &b)
{
	const QString path = file(relative);
	QDir().mkpath(QFileInfo(path).absolutePath());
	QImage image(64, 64, QImage::Format_RGB32);
	for (int y = 0; y < 64; ++y)
		for (int x = 0; x < 64; ++x)
			image.setPixelColor(x, y, ((x / 8) + (y / 8)) % 2 ? b : a);
	image.save(path, QFileInfo(path).suffix().toUpper().toUtf8().constData());
	return path;
}

QString CIntegrationProject::writeObjModel(const QString &relative)
{
	const QString path = file(relative);
	const QString folder = QFileInfo(path).absolutePath();
	const QString base = QFileInfo(path).completeBaseName();
	QDir().mkpath(folder);
	writeTexture(QFileInfo(relative).path() + "/wood.png", QColor(170, 110, 50), QColor(120, 70, 30));
	QFile mtl(folder + "/" + base + ".mtl");
	if (mtl.open(QIODevice::WriteOnly | QIODevice::Truncate))
		mtl.write("newmtl Wood\nKd 0.8 0.6 0.4\nmap_Kd wood.png\n\nnewmtl Stone\nKd 0.5 0.5 0.5\n");
	// a cube of 1 m on the ground: Wood on the sides, Stone on the top and the bottom
	QString obj = QString("mtllib %1.mtl\no Crate\n").arg(base);
	obj += "v -0.5 -0.5 0\nv 0.5 -0.5 0\nv 0.5 0.5 0\nv -0.5 0.5 0\nv -0.5 -0.5 1\nv 0.5 -0.5 1\nv 0.5 0.5 1\nv -0.5 0.5 1\n";
	obj += "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n";
	obj += "vn 0 -1 0\nvn 1 0 0\nvn 0 1 0\nvn -1 0 0\nvn 0 0 1\nvn 0 0 -1\n";
	obj += "usemtl Wood\n";
	obj += "f 1/1/1 2/2/1 6/3/1 5/4/1\nf 2/1/2 3/2/2 7/3/2 6/4/2\nf 3/1/3 4/2/3 8/3/3 7/4/3\nf 4/1/4 1/2/4 5/3/4 8/4/4\n";
	obj += "usemtl Stone\n";
	obj += "f 5/1/5 6/2/5 7/3/5 8/4/5\nf 4/1/6 3/2/6 2/3/6 1/4/6\n";
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(obj.toUtf8());
	return path;
}

QString CIntegrationProject::writeGltfModel(const QString &relative)
{
	const QString path = file(relative);
	QDir().mkpath(QFileInfo(path).absolutePath());
	// two quads standing side by side, each a mesh of its own
	std::vector<float> positions = { -1.1f, 0.f, 0.f, -0.1f, 0.f, 0.f, -0.1f, 0.f, 1.f, -1.1f, 0.f, 1.f,
		0.1f, 0.f, 0.f, 1.1f, 0.f, 0.f, 1.1f, 0.f, 1.f, 0.1f, 0.f, 1.f };
	std::vector<float> normals;
	for (int i = 0; i < 8; ++i)
		normals.insert(normals.end(), { 0.f, -1.f, 0.f });
	// the two meshes share their indices: each accessor of positions starts at its own quad
	const quint16 indices[] = { 0, 1, 2, 0, 2, 3 };
	QByteArray buffer = floats(positions) + floats(normals) + QByteArray((const char *)indices, sizeof(indices));
	const int positionsSize = (int)(positions.size() * sizeof(float));
	const int normalsSize = (int)(normals.size() * sizeof(float));
	const QString json = QString("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],"
	                             "\"nodes\":[{\"name\":\"Left\",\"mesh\":0},{\"name\":\"Right\",\"mesh\":1}],"
	                             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":2},\"indices\":4,\"material\":0}]},"
	                             "{\"primitives\":[{\"attributes\":{\"POSITION\":1,\"NORMAL\":3},\"indices\":4,\"material\":1}]}],"
	                             "\"materials\":[{\"name\":\"Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.1,0.1,1.0]},\"doubleSided\":true},"
	                             "{\"name\":\"Blue\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.1,0.2,0.9,1.0]},\"doubleSided\":true}],"
	                             "\"buffers\":[{\"byteLength\":%1,\"uri\":\"data:application/octet-stream;base64,%2\"}],"
	                             "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%3},{\"buffer\":0,\"byteOffset\":%3,\"byteLength\":%4},"
	                             "{\"buffer\":0,\"byteOffset\":%5,\"byteLength\":12}],"
	                             "\"accessors\":[{\"bufferView\":0,\"byteOffset\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[-1.1,0,0],\"max\":[-0.1,0,1]},"
	                             "{\"bufferView\":0,\"byteOffset\":48,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0.1,0,0],\"max\":[1.1,0,1]},"
	                             "{\"bufferView\":1,\"byteOffset\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
	                             "{\"bufferView\":1,\"byteOffset\":48,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
	                             "{\"bufferView\":2,\"byteOffset\":0,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}]}")
	                         .arg(buffer.size())
	                         .arg(QString::fromLatin1(buffer.toBase64()))
	                         .arg(positionsSize)
	                         .arg(normalsSize)
	                         .arg(positionsSize + normalsSize);
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(json.toUtf8());
	return path;
}

QString CIntegrationProject::writeLitGltfModel(const QString &relative)
{
	const QString path = file(relative);
	QDir().mkpath(QFileInfo(path).absolutePath());
	// one quad around its node's origin, shared by both nodes
	std::vector<float> positions = { -0.5f, 0.f, 0.f, 0.5f, 0.f, 0.f, 0.5f, 0.f, 1.f, -0.5f, 0.f, 1.f };
	std::vector<float> normals;
	for (int i = 0; i < 4; ++i)
		normals.insert(normals.end(), { 0.f, -1.f, 0.f });
	const quint16 indices[] = { 0, 1, 2, 0, 2, 3 };
	QByteArray buffer = floats(positions) + floats(normals) + QByteArray((const char *)indices, sizeof(indices));
	const QString json = QString("{\"asset\":{\"version\":\"2.0\"},\"extensionsUsed\":[\"KHR_lights_punctual\"],"
	                             "\"extensions\":{\"KHR_lights_punctual\":{\"lights\":["
	                             "{\"name\":\"RedLamp\",\"type\":\"point\",\"color\":[1.0,0.1,0.1],\"intensity\":2.0,\"range\":1.0},"
	                             "{\"name\":\"BlueLamp\",\"type\":\"point\",\"color\":[0.1,0.2,1.0],\"intensity\":2.0,\"range\":1.0}]}},"
	                             "\"scene\":0,\"scenes\":[{\"nodes\":[0,1,2,3]}],"
	                             "\"nodes\":[{\"name\":\"Left\",\"mesh\":0,\"translation\":[-0.6,0,0]},{\"name\":\"Right\",\"mesh\":1,\"translation\":[0.6,0,0]},"
	                             "{\"name\":\"RedLamp\",\"translation\":[-0.6,-0.4,0.5],\"extensions\":{\"KHR_lights_punctual\":{\"light\":0}}},"
	                             "{\"name\":\"BlueLamp\",\"translation\":[0.6,-0.4,0.5],\"extensions\":{\"KHR_lights_punctual\":{\"light\":1}}}],"
	                             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0}]},"
	                             "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":1}]}],"
	                             "\"materials\":[{\"name\":\"PaleLeft\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.9,0.9,1.0]},\"doubleSided\":true},"
	                             "{\"name\":\"PaleRight\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.9,0.9,1.0]},\"doubleSided\":true}],"
	                             "\"buffers\":[{\"byteLength\":%1,\"uri\":\"data:application/octet-stream;base64,%2\"}],"
	                             "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},"
	                             "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":12}],"
	                             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[-0.5,0,0],\"max\":[0.5,0,1]},"
	                             "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
	                             "{\"bufferView\":2,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}]}")
	                         .arg(buffer.size())
	                         .arg(QString::fromLatin1(buffer.toBase64()));
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(json.toUtf8());
	return path;
}

bool CIntegrationProject::copyCorpusFile(const QString &relative, QString &error)
{
	const QString corpus = corpusGraphics();
	if (corpus.isEmpty())
	{
		error = "NEL_GRAPHICS_DIR does not name the graphics checkout";
		return false;
	}
	const QString source = corpus + "/" + relative;
	if (!QFileInfo(source).isFile())
	{
		error = QString("'%1' is not in the graphics checkout").arg(source);
		return false;
	}
	const QString target = file(relative);
	QDir().mkpath(QFileInfo(target).absolutePath());
	QFile::remove(target);
	if (!QFile::copy(source, target))
	{
		error = QString("'%1' cannot be copied").arg(source);
		return false;
	}
	m_Copied << relative;

	// the textures its materials name, as the checkout's path rules find them
	const QString corpusRoot = CProject::findRoot(corpus);
	NLMTLDOC::CSession session;
	session.setProbing(false);
	if (!session.useProject(corpusRoot, corpus, &error))
		return false;
	NLMTLDOC::CDocument *document = session.open(source, NLMTLDOC::OpenBlocking, &error);
	if (!document || !document->isLoaded())
	{
		if (document)
			error = document->lastMessage();
		return false;
	}
	std::set<std::string> strings;
	for (NLMTLDOC::TNodeId id : document->nodeIds())
		textureStrings(document->node(id)->params(), strings);
	// and the textures of its flares, which no material holds
	for (const NLMTLDOC::SDocShape &shape : document->shapes())
	{
		const NL3D::CFlareShape *flare = dynamic_cast<const NL3D::CFlareShape *>((NL3D::IShape *)shape.Shape);
		for (uint k = 0; flare && k < NL3D::MaxFlareNum; ++k)
		{
			if (const NL3D::CTextureFile *texture = dynamic_cast<const NL3D::CTextureFile *>(flare->getTexture(k)))
				strings.insert(texture->getFileName());
		}
	}
	// the particle systems its nodes place, from the particle folders of the checkout to the same place here, and the textures
	// their particles name
	for (const NLMTLDOC::SDocParticleSystem &system : document->particleSystems())
	{
		const QString found = CProject::normalisePath(system.Found.File);
		if (!system.Found.Shape || !found.startsWith(corpus + "/", Qt::CaseInsensitive))
			continue;
		const QString relative = found.mid(corpus.size() + 1);
		QDir().mkpath(QFileInfo(file(relative)).absolutePath());
		if (!QFileInfo(file(relative)).exists())
			QFile::copy(found, file(relative));
		m_Copied << relative;
		// its folder a particle folder here too (a project of the workspace lists it in PsSourceDirectories)
		if (!m_ParticleFolders.contains(QFileInfo(relative).path(), Qt::CaseInsensitive))
			m_ParticleFolders << QFileInfo(relative).path();
		QString why;
		std::unique_ptr<NL3D::CParticleSystem> particles(
		    NLMTLDOC::instanciateParticleSystem(*static_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)system.Found.Shape), why));
		NLMTLDOC::SParticleNeeds needs;
		if (particles)
			NLMTLDOC::describeParticleSystem(*particles, needs);
		strings.insert(needs.Textures.begin(), needs.Textures.end());
	}
	QStringList folders;
	for (const QString &folder : session.textureFolders())
		folders << CProject::normalisePath(folder);
	for (const std::string &authored : strings)
	{
		const NLPIPELINE::CAssetPathResult result = session.assetPaths().resolveTexture(authored);
		if (!result.ok())
			continue;
		const QString found = CProject::normalisePath(QString::fromUtf8(result.Path.c_str()));
		if (!found.startsWith(corpus + "/", Qt::CaseInsensitive))
			continue;
		const QString textureRelative = found.mid(corpus.size() + 1);
		const QString copy = file(textureRelative);
		QDir().mkpath(QFileInfo(copy).absolutePath());
		if (!QFileInfo(copy).exists())
			QFile::copy(found, copy);
		m_Copied << textureRelative;
		const QString folder = QFileInfo(found).absolutePath();
		const QString folderRelative = QFileInfo(textureRelative).path();
		if (folders.contains(folder, Qt::CaseInsensitive) && !m_TextureFolders.contains(folderRelative))
			m_TextureFolders << folderRelative;
	}
	writeConfig();
	return true;
}

// ---------------------------------------------------------------------------------------------
// CFakeTextureChooser

bool CFakeTextureChooser::chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen)
{
	Q_UNUSED(parent);
	Q_UNUSED(title);
	++Asked;
	LastCurrent = currentFile;
	chosen = Answer;
	return !Answer.isEmpty();
}

void CFakeTextureChooser::showInFolder(const QString &file)
{
	Q_UNUSED(file);
}

// ---------------------------------------------------------------------------------------------
// CEditorFixture

CEditorFixture::CEditorFixture(TViewportDriver driver)
    : m_Store(Project.scratch().filePath("settings.ini"), QSettings::IniFormat)
    , m_Settings(&m_Store)
    , m_Driver(driver)
{
	// two frames of the same state are equal: no flash of the selection
	m_Settings.setHighlightSelection(false);
	m_Settings.setDriver(driver);
	m_App.reset(new CEditorApp(&m_Settings, driver));
	window()->viewport()->setHiddenWindowFallback(true);
	m_App->documents()->setProbeExecutable(MTLED_EDITOR_EXE);
	m_App->documents()->setProbeCacheFolder(QString());
	m_App->documents()->probe()->setWorkingFolder(Project.scratch().filePath("probe_work/"));
	controller()->setTextureChooser(&m_Chooser);
	// the zones of the lightmap preview are lit by a child process of the editor, not of the test
	controller()->zoneLighting()->setExecutable(MTLED_EDITOR_EXE);
	// Revert and Reload drop the edits as asked; the thumbnails of the real dialog go to the scratch
	controller()->setRevertQuestion([](const QString &, int) { return true; });
	// another file replaces the scene with its edits dropped, never a dialog (the tests of the question set their own)
	controller()->setCloseQuestion([](const QStringList &) { return CSessionController::CloseDiscard; });
	// a rename that changes more than the name of its node is made as asked, never a dialog (the tests of the question set
	// their own)
	window()->nodePage()->setRenameQuestion([](const QString &, const QString &, const QStringList &) { return true; });
	controller()->setThumbnailFolder(Project.scratch().filePath("thumbnails/"));
}

CEditorFixture::~CEditorFixture()
{
	// nothing asks when the tests end
	if (controller())
		controller()->setCloseQuestion([](const QStringList &) { return CSessionController::CloseDiscard; });
	m_App.reset();
}

bool CEditorFixture::start(QString &error, bool stateProject, const QSize &size)
{
	// the project as --root states it; without, it is found from the file opened
	if (stateProject && !m_App->useStatedProject(CProject::stated(Project.root(), QString()), &error))
		return false;
	window()->resize(size);
	window()->show();
	if (!waitUntil([this]() { return viewReady() || !window()->viewport()->problem().isEmpty(); }, 20000))
	{
		error = "the view did not start";
		return false;
	}
	return true;
}

CMainWindow *CEditorFixture::window() const
{
	return m_App ? m_App->window() : nullptr;
}

CSessionController *CEditorFixture::controller() const
{
	return window() ? window()->controller() : nullptr;
}

bool CEditorFixture::viewReady() const
{
	return window()->viewport()->isReady();
}

bool CEditorFixture::open(const QString &relative, QString &error, int msecs)
{
	return openFile(QDir::isAbsolutePath(relative) ? relative : Project.file(relative), error, msecs);
}

bool CEditorFixture::openFile(const QString &path, QString &error, int msecs)
{
	if (!window()->openFile(path, error))
	{
		if (error.isEmpty())
			error = "the question about the unsaved edits was cancelled";
		return false;
	}
	return waitOpen(path, error, msecs);
}

bool CEditorFixture::waitOpen(const QString &path, QString &error, int msecs)
{
	bool failed = false;
	const bool done = waitUntil(
	    [this, path, &failed]() {
		    IEditorDocument *shown = controller()->activeDocument();
		    if (shown && shown->path().compare(QDir::cleanPath(path), Qt::CaseInsensitive) == 0)
			    return true;
		    failed = controller()->sceneState() == CSessionController::SceneFailed;
		    return failed;
	    },
	    msecs);
	if (!done)
	{
		error = "the model did not open in time";
		return false;
	}
	if (failed)
	{
		error = controller()->sceneDetail();
		return false;
	}
	settle(50);
	return true;
}

IEditorDocument *CEditorFixture::active() const
{
	return controller()->activeDocument();
}

NLMTLDOC::CDocument *CEditorFixture::document() const
{
	return active() ? m_App->documents()->document(active()->path()) : nullptr;
}

NLMTLDOC::CDocument *CEditorFixture::document(const QString &relative) const
{
	return m_App->documents()->document(Project.file(relative));
}

TMaterialId CEditorFixture::material(const QString &name) const
{
	return controller()->findMaterial(name);
}

IMaterialEditTarget *CEditorFixture::target() const
{
	IEditorDocument *shown = active();
	return shown ? shown->materials()->editTarget(controller()->editedMaterial()) : nullptr;
}

const NLMTL::CMaterialParams &CEditorFixture::params() const
{
	static const NLMTL::CMaterialParams s_None;
	IMaterialEditTarget *edited = target();
	return edited ? edited->params() : s_None;
}

CMaterialRollouts *CEditorFixture::rollouts() const
{
	return window()->materialPanel()->rollouts();
}

QImage CEditorFixture::frame()
{
	return window()->viewport()->grabFrame();
}

void CEditorFixture::settle(int msecs)
{
	// a revert loads in the background as an open does: it ends first
	waitUntil(
	    [this]() {
		    IDocumentSession *session = controller()->session();
		    for (IEditorDocument *open : session->documents())
			    if (session->isLoading(open->path()))
				    return false;
		    return true;
	    },
	    120000);
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < msecs)
	{
		QApplication::processEvents(QEventLoop::AllEvents, 20);
		QThread::msleep(2);
	}
	if (NLMTLDOC::CDocument *shown = document())
		shown->flushRebuild();
	controller()->samples()->flush();
	QApplication::processEvents();
}

// ---------------------------------------------------------------------------------------------

bool waitUntil(const std::function<bool()> &condition, int msecs)
{
	QElapsedTimer timer;
	timer.start();
	while (!condition())
	{
		if (timer.elapsed() > msecs)
			return false;
		QApplication::processEvents(QEventLoop::AllEvents, 20);
		QThread::msleep(2);
	}
	return true;
}

int differingPixels(const QImage &a, const QImage &b, int tolerance)
{
	if (a.size() != b.size())
		return qMax(a.width() * a.height(), b.width() * b.height());
	int count = 0;
	for (int y = 0; y < a.height(); ++y)
	{
		for (int x = 0; x < a.width(); ++x)
		{
			const QColor p = a.pixelColor(x, y);
			const QColor q = b.pixelColor(x, y);
			if (qAbs(p.red() - q.red()) > tolerance || qAbs(p.green() - q.green()) > tolerance || qAbs(p.blue() - q.blue()) > tolerance)
				++count;
		}
	}
	return count;
}

int foregroundPixels(const QImage &image, const QColor &background)
{
	int count = 0;
	for (int y = 0; y < image.height(); ++y)
	{
		for (int x = 0; x < image.width(); ++x)
		{
			const QColor p = image.pixelColor(x, y);
			if (qAbs(p.red() - background.red()) > 6 || qAbs(p.green() - background.green()) > 6 || qAbs(p.blue() - background.blue()) > 6)
				++count;
		}
	}
	return count;
}
