/**
 * \file doc_test_util.cpp
 * \brief See doc_test_util.h.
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

#include "doc_test_util.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QThread>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/ps_face_look_at.h>
#include <nel/3d/ps_located.h>
#include <nel/3d/ps_zone.h>
#include <nel/3d/shape.h>

#include <cstdlib>
#include <cstring>

#include "doc/sidecar.h"
#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/storage_ole.h"
#include "../../../pipeline_max/storage_object.h"
#include "../../../pipeline_max/storage_stream.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/scene_class.h"
#include "../../../pipeline_max/tool_save_compare.h"
#include "../../../pipeline_max/builtin/reference_maker.h"
#include "../../../pipeline_max/builtin/param_block_2.h"

namespace MTLEDTEST {

std::string graphicsDir()
{
	const char *v = getenv("NEL_GRAPHICS_DIR");
	if (!v || !*v)
		return std::string();
	return NLMISC::CPath::standardizePath(v, true);
}

CScratchProject::CScratchProject(const std::string &name, bool withWorkspace)
    : m_Scratch(name)
{
	m_Scratch.mkdir("root/.nel");
	m_Scratch.mkdir("root/graphics");
	if (withWorkspace)
		writeWorkspaceProject("common/textures", "MapSourceDirectories = [ \"textures\" ]\n");
}

std::string CScratchProject::writeWorkspaceProject(const std::string &project, const std::string &content) const
{
	return m_Scratch.write("root/leveldesign/workspace/" + project + "/directories.py", content);
}

std::string CScratchProject::write(const std::string &rel, const std::string &content) const
{
	return m_Scratch.write("root/graphics/" + rel, content);
}

bool CScratchProject::initSession(NLMTLDOC::CSession &session, bool probing) const
{
	session.setProbing(probing);
	QString error;
	return session.useProject(QString::fromStdString(root()), QString::fromStdString(graphics()), &error);
}

std::string fileText(const std::string &path)
{
	std::string text;
	NLMTLDOC::readFileBytes(path, text);
	return text;
}

std::string shapeBytes(NL3D::IShape *shape)
{
	NLMISC::CMemStream s(false);
	NL3D::CShapeStream stream(shape);
	stream.serial(s);
	return std::string((const char *)s.buffer(), (size_t)s.length());
}

QString writeParticleFile(const QString &path, uint extraCollisions, NL3D::ITexture *texture)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *a = new NL3D::CPSLocated;
	NL3D::CPSLocated *b = new NL3D::CPSLocated;
	system->attach(a);
	system->attach(b);
	NL3D::CPSZonePlane *zone = new NL3D::CPSZonePlane;
	b->bind(zone);
	zone->attachTarget(a);
	NL3D::CPSFaceLookAt *face = new NL3D::CPSFaceLookAt;
	a->bind(face);
	static_cast<NL3D::CPSTexturedParticle *>(face)->setTexture(texture);
	for (uint k = 0; k < extraCollisions; ++k)
		a->queryCollisionInfo();
	NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape;
	shape->buildFromPS(*system);
	for (uint k = 0; k < extraCollisions; ++k)
		a->releaseCollisionInfo();
	delete system;
	NLMISC::COFile file;
	if (!file.open(path.toUtf8().constData()))
		return QString();
	NL3D::CShapeStream(shape).serial(file);
	file.close();
	delete shape;
	return path;
}

std::string objText(bool duplicate)
{
	return std::string("mtllib model.mtl\n"
	                   "o Box\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n"
	                   "usemtl Wood\nf 1/1/1 2/2/1 3/3/1\nusemtl Stone\nf 1/1/1 3/3/1 4/1/1\n"
	                   "o Plane\nv 2 0 0\nv 3 0 0\nv 2 1 0\n")
	    + (duplicate ? "usemtl wood\n" : "usemtl Stone\n") + "f 5/1/1 6/2/1 7/3/1\n";
}

std::string mtlText(bool duplicate)
{
	return std::string("newmtl Wood\nKd 0.8 0.6 0.4\nmap_Kd wood.png\n\nnewmtl Stone\nKd 0.5 0.5 0.5\n")
	    + (duplicate ? "\nnewmtl wood\nKd 0.1 0.1 0.1\n" : "");
}

// One triangle: positions, normals, indices (uint16, padded)
static const char *const s_TriangleBuffer = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA=";

std::string gltfText(const std::string &nodes, const std::string &materials, const std::vector<int> &meshMaterials, const std::string &sceneNodes)
{
	std::string meshes;
	for (size_t i = 0; i < meshMaterials.size(); ++i)
	{
		if (i)
			meshes += ",";
		meshes += "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2";
		if (meshMaterials[i] >= 0)
			meshes += ",\"material\":" + NLMISC::toString(meshMaterials[i]);
		meshes += "}]}";
	}
	return std::string("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[") + sceneNodes + "]}],"
	    + "\"nodes\":[" + nodes + "],\"meshes\":[" + meshes + "],\"materials\":[" + materials + "],"
	    + "\"buffers\":[{\"byteLength\":80,\"uri\":\"data:application/octet-stream;base64," + s_TriangleBuffer + "\"}],"
	    + "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
	    + "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":6}],"
	    + "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
	    + "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
	    + "{\"bufferView\":2,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
}

bool processEventsUntil(bool (*condition)(void *), void *data, int msecs)
{
	QElapsedTimer timer;
	timer.start();
	while (!condition(data))
	{
		if (timer.elapsed() > msecs)
			return false;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
		QThread::msleep(5);
	}
	return true;
}

int runProgram(const QString &program, const QStringList &arguments, QString *output, int msecs)
{
	QProcess process;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.insert("NL_REPORT_TOOL", "0");
	env.insert("QT_QPA_PLATFORM", "offscreen");
	process.setProcessEnvironment(env);
	process.setProcessChannelMode(QProcess::MergedChannels);
	process.start(program, arguments);
	if (!process.waitForStarted(30000))
		return -1;
	if (!process.waitForFinished(msecs))
	{
		process.kill();
		process.waitForFinished(5000);
		return -1;
	}
	if (output)
		*output = QString::fromUtf8(process.readAll());
	return process.exitCode();
}

bool savedByATool(const std::string &saved, const std::vector<uint8> &original, std::string *why)
{
	namespace TOOLSAVE = PIPELINE::MAX::TOOLSAVE;
	std::string reason;
	TOOLSAVE::SFileStreams read, expected, written;
	if (TOOLSAVE::readImage(original, read, reason) && TOOLSAVE::asAToolSavesIt(read, expected, reason) && TOOLSAVE::readFile(saved, written, reason))
		TOOLSAVE::compare(expected, written, true, TOOLSAVE::AgainstToolSave, reason);
	if (why) *why = reason;
	return reason.empty();
}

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

namespace {

/// The objects of a Scene stream: the container of the first chunk, parsed into tree; NULL when it has none
const PIPELINE::MAX::CStorageContainer *sceneObjects(const std::vector<uint8> &scene, PIPELINE::MAX::CStorageContainer &tree)
{
	using namespace PIPELINE::MAX;
	CStorageStream s(scene);
	tree.serial(s);
	return tree.chunks().empty() ? nullptr : dynamic_cast<const CStorageContainer *>(tree.chunks().begin()->second);
}

} // anonymous namespace

bool changedObjects(const std::string &before, const std::string &after, std::set<uint32> &changed, std::string &why)
{
	using namespace PIPELINE::MAX;
	TOOLSAVE::SFileStreams read, expected, written;
	// (the tool written as the last saver: what a tool's save writes of the file before)
	if (!TOOLSAVE::readFile(before, read, why) || !TOOLSAVE::asAToolSavesIt(read, expected, why) || !TOOLSAVE::readFile(after, written, why)
	    || !TOOLSAVE::compare(expected, written, false, TOOLSAVE::AgainstToolSave, why))
		return false;
	const std::vector<uint8> *sa = TOOLSAVE::findStream(expected, "Scene"), *sb = TOOLSAVE::findStream(written, "Scene");
	if (!sa || !sb)
	{
		why = "a file has no Scene stream";
		return false;
	}
	CStorageContainer ta, tb;
	const CStorageContainer *oa = sceneObjects(*sa, ta), *ob = sceneObjects(*sb, tb);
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
		if (!same) changed.insert(i);
	}
	return true;
}

void reachable(const std::string &file, const std::set<uint32> &from, std::set<uint32> &out)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	CMaxDocument d;
	std::string err;
	if (!d.load(file, err, false)) return;
	CSceneClassContainer *c = d.scene()->container();
	std::map<const CSceneClass *, uint32> indexOf;
	for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		indexOf[c->getByStorageIndex(i)] = i;
	std::vector<uint32> todo(from.begin(), from.end());
	while (!todo.empty())
	{
		const uint32 i = todo.back();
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

} // namespace MTLEDTEST
