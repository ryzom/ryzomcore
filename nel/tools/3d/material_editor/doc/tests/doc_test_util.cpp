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
#include "../../../pipeline_max/tool_stamp.h"

namespace MTLEDTEST {

std::string graphicsDir()
{
	const char *v = getenv("NEL_GRAPHICS_DIR");
	if (!v || !*v)
		return std::string();
	return NLMISC::CPath::standardizePath(v, true);
}

CScratchProject::CScratchProject(const std::string &name)
    : m_Scratch(name)
{
	m_Scratch.mkdir("root/.nel");
	m_Scratch.write("root/graphics/nel.cfg", "Identifier = \"NL_MTLED_DOC_TEST\";\nDatabaseTextureSearchPaths = { \"textures\" };\n");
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

namespace {

typedef std::vector<std::pair<std::string, std::vector<uint8>>> TStreamList;

bool streamsOf(const std::vector<uint8> &image, TStreamList &streams, uint8 classId[16], bool &haveClassId, bool &hasTimes)
{
	PIPELINE::MAX::CStorageOleIn in;
	if (!in.openMemory(image)) return false;
	streams.clear();
	for (const std::string &name : in.streamNames())
	{
		streams.push_back(std::make_pair(name, std::vector<uint8>()));
		if (!in.readStream(name, streams.back().second)) return false;
	}
	haveClassId = in.getClassId(classId);
	hasTimes = in.hasEntryTimes();
	return true;
}

} // anonymous namespace

bool savedByATool(const std::string &saved, const std::vector<uint8> &original, std::string *why)
{
	std::string reason;
	std::vector<uint8> image;
	TStreamList was, now;
	uint8 idWas[16], idNow[16];
	bool haveWas = false, haveNow = false, timesWas = false, timesNow = false;
	PIPELINE::MAX::SToolStampReport report;
	if (!PIPELINE::MAX::readFileBytes(saved, image, reason)) {}
	else if (!streamsOf(original, was, idWas, haveWas, timesWas))
		reason = "the original is not a compound file";
	else if (!streamsOf(image, now, idNow, haveNow, timesNow))
		reason = "the saved file is not a compound file";
	else if (!PIPELINE::MAX::stampToolSave(was, report, reason)) {}
	else if (timesNow)
		reason = "the saved file's directory holds times";
	else if (haveWas != haveNow || (haveWas && memcmp(idWas, idNow, 16) != 0))
		reason = "the class id differs";
	else if (was.size() != now.size())
		reason = "the number of streams differs";
	else
	{
		for (size_t i = 0; i < was.size() && reason.empty(); ++i)
		{
			if (was[i].first != now[i].first)
				reason = "the order of the streams differs";
			else if (was[i].second != now[i].second)
				reason = "the stream " + (was[i].first[0] == '\05' ? was[i].first.substr(1) : was[i].first) + " differs";
		}
	}
	if (why) *why = reason;
	return reason.empty();
}

} // namespace MTLEDTEST
