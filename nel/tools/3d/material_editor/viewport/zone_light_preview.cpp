/**
 * \file zone_light_preview.cpp
 * \brief The lightmap preview of the landscape zones: their lumels calculated by the zone lighter's library code.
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

#include "viewport/zone_light_preview.h"

#include "ui/edit_interfaces.h"
#include "doc/landscape.h"
#include "doc/path_text.h"
#include "doc/user_folders.h"
#include "ui/lighting_controller.h"
#include "viewport/lighting.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/zone_view.h"

#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/time_nl.h>
#include <nel/3d/landscape.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/tile_bank.h>
#include <nel/3d/zone_lighter.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <map>
#include <exception>
#include <thread>

#ifdef Q_OS_WIN
#include <stdlib.h>
#include <windows.h>
#endif

const int CZoneLightPreview::LimitMinutes;

namespace {

/// The sun the zones are lit with, from the lighting as it is (not the last frame drawn, which may be older): the
/// scene's sun when it stands in the world (the Scene or the File set), else the Sun of the Scene set, switched on or
/// not: a sun that moves with the camera (a View light) is never baked. name says which light it is.
NLMISC::CVector worldSun(const SLighting &lighting, const SLightingSpace &space, QString &name)
{
	SLightingFrame frame;
	realiseLighting(lighting, space, frame);
	const SLight *sun = !frame.SunId.empty() && frame.SunId.compare(0, 5, "view.") != 0 ? lighting.find(frame.SunId) : nullptr;
	if (sun && sun->Set == LightSetFile)
	{
		name = QString("the file's light '%1'").arg(QString::fromUtf8(sun->Name.c_str()));
		return frame.SunDirection.normed();
	}
	name = QString("the Scene Sun");
	return worldSunDirection(lighting, frame);
}

/// The version of the request file.
const uint32 RequestVersion = 1;

} // namespace

int runZoneLightChild(const QString &request)
{
#ifdef Q_OS_WIN
	// a stop of the libraries ends the process without a dialog, as the probe child (the editor waits for it)
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	NL3D::registerSerial3d();
	try
	{
		NLMISC::CIFile in;
		if (!in.open(request.toUtf8().constData()))
			return 1;
		uint32 version = 0;
		in.serial(version);
		if (version != RequestVersion)
			return 1;
		// the tile bank made from its source as the editor's load makes it (doc/landscape.h)
		std::string bankFile;
		in.serial(bankFile);
		NLMTLDOC::SZoneBankPlace place;
		place.Path = QString::fromUtf8(bankFile.c_str());
		NL3D::CLandscape landscape;
		landscape.init();
		QStringList missing;
		QString bankError;
		if (!NLMTLDOC::loadZoneBank(place, landscape.TileBank, missing, bankError))
			throw NLMISC::Exception(bankError.toStdString());
		landscape.initTileBanks();
		uint32 zones = 0;
		in.serial(zones);
		std::vector<uint> ids;
		for (uint32 z = 0; z < zones; ++z)
		{
			NL3D::CZone zone;
			zone.serial(in);
			ids.push_back(zone.getZoneId());
			landscape.addZone(zone);
		}
		NL3D::CZoneLighter lighter;
		lighter.init();
		// the files of the casters' alpha-test textures, found by the editor as the view finds textures
		std::map<std::string, std::string> textureFiles;
		in.serialCont(textureFiles);
		// the shadow casters: the meshes of the file's instance groups, then the landscape itself
		std::vector<NL3D::CZoneLighter::CTriangle> obstacles;
		std::vector<NLMISC::CSmartPtr<NL3D::IShape>> shapes;
		// the alpha-test textures that cannot be opened: the lighter would cut their shadows with NeL's stand-in
		QStringList unreadable;
		uint32 casters = 0;
		in.serial(casters);
		for (uint32 c = 0; c < casters; ++c)
		{
			NLMISC::CMatrix matrix;
			in.serial(matrix);
			// each shape was written by a stream of its own (its pointer table): read from one of its own
			std::vector<uint8> bytes;
			in.serialCont(bytes);
			NLMISC::CMemStream stream(true);
			stream.fill(bytes.empty() ? nullptr : &bytes[0], (uint32)bytes.size());
			NL3D::CShapeStream shape;
			shape.serial(stream);
			shapes.push_back(shape.getShapePointer());
			if (NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)shapes.back()))
			{
				for (uint m = 0; m < mesh->getNbMaterial(); ++m)
				{
					NL3D::ITexture *texture = mesh->getMaterial(m).getTexture(0);
					if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
					{
						std::map<std::string, std::string>::const_iterator it = textureFiles.find(file->getFileName());
						if (it != textureFiles.end())
							file->setFileName(it->second);
						if (mesh->getMaterial(m).getAlphaTest() && !NLMISC::CFile::fileExists(file->getFileName())
						    && !unreadable.contains(QString::fromUtf8(file->getFileName().c_str())))
							unreadable << QString::fromUtf8(file->getFileName().c_str());
					}
					else if (NL3D::CTextureMultiFile *multi = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
					{
						for (uint f = 0; f < multi->getNumFileName(); ++f)
						{
							std::map<std::string, std::string>::const_iterator it = textureFiles.find(multi->getFileName(f));
							if (it != textureFiles.end())
								multi->setFileName(f, it->second.c_str());
						}
					}
				}
			}
			if (shapes.back())
				lighter.addTriangles(*shapes.back(), matrix, obstacles);
		}
		lighter.addTriangles(landscape, ids, 0, obstacles);
		if (!unreadable.isEmpty())
		{
			QFile list(QFileInfo(request).absolutePath() + "/unreadable");
			if (list.open(QIODevice::WriteOnly))
				list.write(unreadable.join(QChar(10)).toUtf8());
		}
		// the zone lighter's settings, shadows and the sky as a final build has them; the sun of the view
		NL3D::CZoneLighter::CLightDesc desc;
		in.serial(desc.SunDirection);
		in.serial(desc.SunCenter);
		uint32 threads = 1;
		in.serial(threads);
		desc.Shadow = true;
		desc.SkyContribution = true;
		desc.SunContribution = true;
		desc.NumCPU = threads;
		const QString folder = QFileInfo(request).absolutePath();
		for (size_t z = 0; z < ids.size(); ++z)
		{
			const QString base = QString("%1/zone%2").arg(folder, QString::number(z));
			try
			{
				NL3D::CZone output;
				lighter.light(landscape, output, ids[z], desc, obstacles, ids);
				// written beside, then renamed: the editor never reads half a zone
				NLMISC::COFile out;
				if (!out.open((base + ".part").toUtf8().constData()))
					throw NLMISC::Exception("the result cannot be written into " + (base + ".part").toStdString());
				output.serial(out);
				out.close();
				if (!QFile::rename(base + ".part", base + ".zone"))
					throw NLMISC::Exception("the result cannot be renamed to " + (base + ".zone").toStdString());
			}
			catch (const std::exception &e)
			{
				QFile error(base + ".error");
				if (error.open(QIODevice::WriteOnly))
					error.write(e.what());
			}
			// The editor reads the result of the zone once this file is there, not once the result has its name: the system
			// keeps a handle of the rename open for a moment after the new name shows, and a read that opens the file in that
			// moment is refused (permission denied). Here the rename has returned and the files are closed.
			QFile ready(base + ".ready");
			if (!ready.open(QIODevice::WriteOnly))
				throw NLMISC::Exception("the result of a zone cannot be announced: the file " + (base + ".ready").toStdString() + " cannot be written");
		}
		QFile done(folder + "/done");
		if (!done.open(QIODevice::WriteOnly))
			throw NLMISC::Exception("the end of the landscape lighting cannot be announced: the file " + (folder + "/done").toStdString() + " cannot be written ("
			    + done.errorString().toStdString() + ")");
	}
	catch (const std::exception &e)
	{
		QFile error(QFileInfo(request).absolutePath() + "/failed");
		if (error.open(QIODevice::WriteOnly))
			error.write(e.what());
		return 1;
	}
	return 0;
}

bool readZoneLightFile(const QString &path, QString &text, QString &error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		error = QString("'%1' cannot be opened (%2)").arg(NLMTLDOC::pathInText(path), file.errorString());
		return false;
	}
	const QByteArray bytes = file.readAll();
	if (file.error() != QFileDevice::NoError)
	{
		error = QString("'%1' cannot be read (%2)").arg(NLMTLDOC::pathInText(path), file.errorString());
		return false;
	}
	text = QString::fromUtf8(bytes);
	return true;
}

void evictZoneLightCache()
{
	QString error;
	const QString root = NLMTLDOC::userFolder(&error);
	if (root.isEmpty())
		return;
	const QDateTime limit = QDateTime::currentDateTime().addDays(-NLMTLDOC::CacheFolderDays);
	QDir cache(root + "/cache/zone_light");
	for (const QFileInfo &folder : cache.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
	{
		if (folder.lastModified() >= limit)
			continue;
		if (QDir(folder.absoluteFilePath()).removeRecursively())
			nlinfo("Material editor: the landscape lighting folder '%s' left by an editor that stopped is removed", folder.absoluteFilePath().toUtf8().constData());
		else
			nlwarning("Material editor: the landscape lighting folder '%s' cannot be removed", folder.absoluteFilePath().toUtf8().constData());
	}
}

CZoneLightPreview::CZoneLightPreview(CLightingController *lighting, CSceneBinding *scene, CViewportCore *core, QObject *parent)
    : QObject(parent)
    , m_Lighting(lighting)
    , m_Scene(scene)
    , m_Core(core)
    , m_Executable(QCoreApplication::applicationFilePath())
{
	m_Settle.setSingleShot(true);
	m_Settle.setInterval(250);
	connect(&m_Settle, &QTimer::timeout, this, &CZoneLightPreview::start);
	m_Poll.setInterval(100);
	connect(&m_Poll, &QTimer::timeout, this, &CZoneLightPreview::poll);
	// a calculation that never ends is stopped and said
	m_Limit.setSingleShot(true);
	m_Limit.setInterval(LimitMinutes * 60 * 1000);
	connect(&m_Limit, &QTimer::timeout, this, [this]() {
		if (!m_Process)
			return;
		disconnect(m_Process, nullptr, this, nullptr);
		m_Process->kill();
		m_Process->waitForFinished(5000);
		poll();
		m_Status.Failures << QString("the landscape lighting took longer than %1 minutes and was stopped").arg(LimitMinutes);
		takeEnd();
	});
	connect(m_Lighting, &CLightingController::lightingChanged, this, &CZoneLightPreview::onLightingChanged);
}

CZoneLightPreview::~CZoneLightPreview()
{
	shutdown();
}

void CZoneLightPreview::setDocument(IEditorDocument *document)
{
	cancel();
	if (m_Document)
		disconnect(m_Document.data(), &IEditorDocument::zonesChanged, this, &CZoneLightPreview::onZonesChanged);
	m_Document = document;
	if (document)
		connect(document, &IEditorDocument::zonesChanged, this, &CZoneLightPreview::onZonesChanged);
	m_On = false;
	m_Status = SStatus();
	m_Core->setLandscapeStaticLighting(false);
	onLightingChanged();
	// whether the Lightmaps switch has zones to light follows the model shown, whether the switch is on or not
	emit changed();
}

void CZoneLightPreview::onZonesChanged()
{
	// the view shows the zones of the model as they are now, unlit (CSceneBinding made them again): a calculation that
	// runs, and the lumels of one that ended, are of the zones before, so the zones are lit again where the switch is on
	cancel();
	m_Core->setLandscapeStaticLighting(false);
	m_On = false;
	m_Status = SStatus();
	onLightingChanged();
	// (whether the Lightmaps switch has zones to light follows the zones of the model)
	emit changed();
}

bool CZoneLightPreview::available(QString *reason) const
{
	QString why;
	if (!m_Document || !m_Document->hasPreviewZones())
		why = "The scene has no landscape zones.";
	else if (!m_Document->landscapeBank())
		why = QString("The landscape zones are not lit without their tile bank. %1").arg(m_Document->landscapeProblem());
	if (reason)
		*reason = why;
	return why.isEmpty();
}

void CZoneLightPreview::onLightingChanged()
{
	const SLighting &lighting = m_Lighting->lighting();
	const bool zones = m_Document && m_Document->hasPreviewZones();
	const bool on = lighting.Lightmaps && zones && m_Document->landscapeBank();
	if (!on)
	{
		if (m_On || m_Status.State != "off" || (lighting.Lightmaps && zones))
		{
			cancel();
			restore();
			m_On = false;
			m_Status = SStatus();
			if (lighting.Lightmaps && zones)
				m_Status.State = "none";
			setText();
			emit changed();
		}
		return;
	}
	QString sunName;
	const NLMISC::CVector sun = worldSun(lighting, m_Core->lightingSpace(), sunName);
	m_SunName = sunName;
	if (m_On && (sun - m_SunDirection).norm() < 1e-4f)
		return;
	m_On = true;
	m_SunDirection = sun;
	cancel();
	m_Status.State = "waiting";
	setText();
	emit changed();
	m_Settle.start();
}

void CZoneLightPreview::start()
{
	if (!m_On || !m_Document)
		return;
	const std::vector<SPreviewZone> zones = m_Document->previewZones();
	const NL3D::CTileBank *bank = m_Document->landscapeBank();
	if (zones.empty() || !bank)
		return;
	m_Status = SStatus();
	m_Status.Total = (uint)zones.size();
	// the request: the bank, the zones under their view ids, the casters, the sun
	QString error;
	const QString root = NLMTLDOC::userFolder(&error);
	if (root.isEmpty())
	{
		// no folder of its own is picked: the reason names the folder, the rule and the remedy
		m_Status.State = "failed";
		m_Status.Failures << QString("The landscape cannot be lit: %1").arg(error);
		setText();
		emit changed();
		emit finished(m_Status.State);
		return;
	}
	m_Folder = QString("%1/cache/zone_light/%2-%3").arg(root, QString::number(QCoreApplication::applicationPid()), QString::number(++m_Generation));
	QDir().mkpath(m_Folder);
	const std::vector<SPreviewCaster> casters = m_UseCasters ? m_Document->zoneCasters() : std::vector<SPreviewCaster>();
	try
	{
		NLMISC::COFile out;
		if (root.isEmpty() || !out.open((m_Folder + "/request").toUtf8().constData()))
			throw NLMISC::Exception(QString("The landscape cannot be lit: the editor's cache folder '%1' cannot be written.").arg(m_Folder).toStdString());
		uint32 version = RequestVersion;
		out.serial(version);
		std::string bankFile = m_Document->landscapeBankFile().toStdString();
		out.serial(bankFile);
		uint32 count = (uint32)zones.size();
		out.serial(count);
		for (size_t z = 0; z < zones.size(); ++z)
		{
			NL3D::CZone zone;
			buildViewZone(zones[z].Patches, zones[z].ZoneId, (uint16)(z + 1), zone);
			zone.serial(out);
		}
		std::map<std::string, std::string> textureFiles = m_Document->zoneCasterTextureFiles(m_Status.MissingTextures);
		if (!m_UseCasterTextures)
			textureFiles.clear();
		out.serialCont(textureFiles);
		count = (uint32)casters.size();
		out.serial(count);
		for (const SPreviewCaster &caster : casters)
		{
			NLMISC::CMatrix matrix = caster.Matrix;
			out.serial(matrix);
			std::vector<uint8> bytes = *caster.Shape;
			out.serialCont(bytes);
		}
		NLMISC::CVector sun = m_SunDirection;
		NLMISC::CAABBox box;
		NLMISC::CVector centre = m_Scene->boundsOfNodes(QVector<quint32>() << zones.front().Id, box) ? box.getCenter() : NLMISC::CVector::Null;
		out.serial(sun);
		out.serial(centre);
		uint32 threads = std::max(1u, std::thread::hardware_concurrency() > 1 ? std::thread::hardware_concurrency() - 1 : 1u);
		out.serial(threads);
		out.close();
	}
	catch (const std::exception &e)
	{
		m_Status.State = "failed";
		m_Status.Failures << QString::fromUtf8(e.what());
		setText();
		emit changed();
		emit finished(m_Status.State);
		return;
	}
	m_Status.State = "calculating";
	m_Status.Casters = (uint)casters.size();
	m_Started = NLMISC::CTime::getLocalTime();
	m_Next = 0;
	m_Process = new QProcess(this);
	m_Process->setProgram(m_Executable);
	m_Process->setArguments(QStringList() << "--zone-light" << m_Folder + "/request");
	m_Process->setWorkingDirectory(m_Folder);
	connect(m_Process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this]() {
		poll();
		takeEnd();
	});
	connect(m_Process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
		// a program that does not start gives no end of its own
		if (error != QProcess::FailedToStart || !m_Process)
			return;
		// the program is the editor itself: said without its place on disk
		m_Status.Failures << QString("The landscape lighting could not start: %1").arg(m_Process->errorString());
		takeEnd();
	});
	m_Process->start();
	m_Poll.start();
	m_Limit.start();
	setText();
	emit changed();
}

void CZoneLightPreview::poll()
{
	if (!m_On || !m_Document || m_Folder.isEmpty())
		return;
	const std::vector<SPreviewZone> zones = m_Document->previewZones();
	while (m_Next < m_Status.Total)
	{
		// (the child makes the .ready file when the result of the zone, the zone or its error, is written and closed)
		const QString base = QString("%1/zone%2").arg(m_Folder, QString::number(m_Next));
		if (!QFileInfo(base + ".ready").isFile())
			break;
		if (QFileInfo(base + ".zone").isFile())
		{
			NL3D::CZone zone;
			try
			{
				NLMISC::CIFile in;
				if (!in.open((base + ".zone").toUtf8().constData()))
					throw NLMISC::Exception("the result cannot be read");
				zone.serial(in);
				std::vector<NL3D::CPatchInfo> patches;
				std::vector<NL3D::CBorderVertex> borders;
				zone.retrieve(patches, borders);
				QString broken;
				if (!NLMTLDOC::checkZonePatches(patches, (sint32)(m_Next + 1), broken))
					throw NLMISC::Exception(broken.toStdString());
				// the view's zone of the same id (CSceneBinding::addZones gives them in this order), its lumels the
				// zone lighter's
				m_Core->setLandscapeZone((uint16)(m_Next + 1), patches, (sint32)(m_Next + 1));
				m_Core->setLandscapeStaticLighting(true);
			}
			catch (const std::exception &e)
			{
				m_Status.Failures << QString("'%1': %2").arg(m_Next < zones.size() ? zones[m_Next].Name : QString(), QString::fromUtf8(e.what()));
			}
		}
		else if (QFileInfo(base + ".error").isFile())
		{
			QString reason, why;
			if (!readZoneLightFile(base + ".error", reason, why))
				reason = QString("the landscape lighting failed, and the reason it left cannot be read: %1. Turn the Lightmaps switch off and on to light it again").arg(why);
			m_Status.Failures << QString("'%1': %2").arg(m_Next < zones.size() ? zones[m_Next].Name : QString(), reason);
		}
		else
		{
			m_Status.Failures << QString("'%1': the landscape lighting left no result for the zone").arg(m_Next < zones.size() ? zones[m_Next].Name : QString());
		}
		++m_Next;
		++m_Status.Done;
		m_Status.Seconds = (double)(NLMISC::CTime::getLocalTime() - m_Started) / 1000.0;
		setText();
		emit changed();
	}
}

void CZoneLightPreview::takeEnd()
{
	m_Poll.stop();
	m_Limit.stop();
	if (!m_Process)
		return;
	const bool crashed = m_Process->exitStatus() != QProcess::NormalExit || m_Process->exitCode() != 0;
	const int exitCode = m_Process->exitCode();
	m_Process->deleteLater();
	m_Process = nullptr;
	if (QFileInfo(m_Folder + "/failed").isFile())
	{
		QString reason, why;
		if (!readZoneLightFile(m_Folder + "/failed", reason, why))
			reason = QString("The landscape lighting failed, and the reason it left cannot be read: %1. Turn the Lightmaps switch off and on to light the landscape again").arg(why);
		m_Status.Failures << reason;
	}
	else if (crashed && m_Status.Done < m_Status.Total)
	{
		m_Status.Failures << QString("the landscape lighting stopped before it finished (exit code %1)").arg(exitCode);
	}
	QFile unreadable(m_Folder + "/unreadable");
	if (unreadable.open(QIODevice::ReadOnly))
		for (const QString &name : QString::fromUtf8(unreadable.readAll()).split(QChar(10), Qt::SkipEmptyParts))
			if (!m_Status.MissingTextures.join(" ").contains(name))
				m_Status.MissingTextures << QString("'%1'").arg(name);
	unreadable.close();
	removeFolder();
	m_Status.State = m_Status.Failures.isEmpty() && m_Status.Done == m_Status.Total ? "done" : "failed";
	m_Status.Seconds = (double)(NLMISC::CTime::getLocalTime() - m_Started) / 1000.0;
	setText();
	emit changed();
	emit finished(m_Status.State);
}

void CZoneLightPreview::restore()
{
	m_Core->setLandscapeStaticLighting(false);
	if (!m_Document)
		return;
	const std::vector<SPreviewZone> zones = m_Document->previewZones();
	if (m_Core->hasLandscape())
		for (size_t z = 0; z < zones.size(); ++z)
			m_Core->setLandscapeZone((uint16)(z + 1), zones[z].Patches, zones[z].ZoneId);
}

void CZoneLightPreview::cancel()
{
	m_Settle.stop();
	m_Poll.stop();
	m_Limit.stop();
	if (m_Process)
	{
		disconnect(m_Process, nullptr, this, nullptr);
		m_Process->kill();
		m_Process->waitForFinished(5000);
		delete m_Process;
		m_Process = nullptr;
	}
	removeFolder();
}

void CZoneLightPreview::shutdown()
{
	cancel();
}

void CZoneLightPreview::removeFolder()
{
	if (!m_Folder.isEmpty())
		QDir(m_Folder).removeRecursively();
	m_Folder.clear();
}

void CZoneLightPreview::setText()
{
	// what the tools have and this scene alone does not, and what the lighting takes from the editor instead
	const QString alone = QString("This scene alone, lit by %1, without neighbour zones, continent placement or the scene's point lights, the sky at "
	                              "the default intensity (0.25; the builds use 0.20); material edits made since the scene was opened do not change the shadows.")
	                          .arg(m_SunName.isEmpty() ? QString("the Scene Sun") : m_SunName);
	QString missing;
	if (!m_Status.MissingTextures.isEmpty())
		missing = QString(" %1 shadow texture(s) not found, so those shadows differ from the export's: %2.")
		              .arg(m_Status.MissingTextures.size())
		              .arg(m_Status.MissingTextures.join(", "));
	const uint zone = std::min(m_Status.Done + 1, m_Status.Total);
	m_Status.Label.clear();
	if (m_Status.State == "off")
		m_Status.Text.clear();
	else if (m_Status.State == "none")
	{
		m_Status.Text = QString("Landscape: not lit, its tile bank is not found (the Messages tab says where it is looked for).");
		m_Status.Label = "Landscape: no tile bank";
	}
	else if (m_Status.State == "waiting")
		m_Status.Text = QString("Landscape: waiting for the changes to settle.");
	else if (m_Status.State == "calculating")
		m_Status.Label = QString("Landscape: lighting zone %1 of %2").arg(zone).arg(m_Status.Total);
	else
		m_Status.Label = QString("Landscape: %1 of %2 zones lit in %3 s").arg(m_Status.Done - (uint)m_Status.Failures.size()).arg(m_Status.Total).arg(m_Status.Seconds, 0, 'f', 1);
	if (m_Status.State == "calculating")
		m_Status.Text = QString("Landscape: lighting zone %1 of %2, %3 meshes casting shadows. %4%5")
		                    .arg(zone)
		                    .arg(m_Status.Total)
		                    .arg(m_Status.Casters)
		                    .arg(alone, missing);
	else if (m_Status.Label.isEmpty())
		m_Status.Label = m_Status.Text.endsWith('.') ? m_Status.Text.left(m_Status.Text.size() - 1) : m_Status.Text;
	else if (m_Status.State != "none")
		m_Status.Text = QString("Landscape: %1 of %2 zones lit in %3 s%4, %5 meshes casting shadows. %6%7")
		                    .arg(m_Status.Done - (uint)m_Status.Failures.size())
		                    .arg(m_Status.Total)
		                    .arg(m_Status.Seconds, 0, 'f', 1)
		                    .arg(m_Status.Failures.isEmpty() ? QString() : QString(", %1 failed").arg(m_Status.Failures.size()))
		                    .arg(m_Status.Casters)
		                    .arg(alone, missing);
}
