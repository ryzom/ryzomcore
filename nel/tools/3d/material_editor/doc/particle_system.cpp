/**
 * \file particle_system.cpp
 * \brief The particle systems a scene places: where the files of a project's particle systems are, reading one, and what a
 * system needs from its surroundings.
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

#include "doc/particle_system.h"

#include <algorithm>
#include <exception>
#include <new>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/ps_direction.h>
#include <nel/3d/ps_light.h>
#include <nel/3d/ps_located.h>
#include <nel/3d/ps_mesh.h>
#include <nel/3d/ps_particle_basic.h>
#include <nel/3d/ps_sound.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_bump.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_grouped.h>

#include "doc/path_text.h"

namespace NLMTLDOC {

namespace {

QString fromUtf8(const std::string &text)
{
	return QString::fromUtf8(text.c_str(), (int)text.size());
}

/// The bound objects of every located of a system.
void forEachBindable(NL3D::CParticleSystem &system, const std::function<void(NL3D::CPSLocatedBindable &)> &visit)
{
	for (uint32 p = 0; p < system.getNbProcess(); ++p)
	{
		NL3D::CPSLocated *located = dynamic_cast<NL3D::CPSLocated *>(system.getProcess(p));
		if (!located)
			continue;
		for (uint32 b = 0; b < located->getNbBoundObjects(); ++b)
		{
			if (NL3D::CPSLocatedBindable *bindable = located->getBoundObject(b))
				visit(*bindable);
		}
	}
}

/// Every texture of a bound object, as the place that holds it: its getter and its setter.
struct STextureSlot
{
	std::function<NL3D::ITexture *()> Get;
	std::function<void(NL3D::ITexture *)> Set;
};

/// The textures a bound object holds: the single texture or the animated group of a textured particle, the texture of one
/// whose texture is not animated, and the second texture and its alternate of a multi-textured particle.
std::vector<STextureSlot> textureSlots(NL3D::CPSLocatedBindable &bindable)
{
	std::vector<STextureSlot> held;
	if (NL3D::CPSTexturedParticle *textured = dynamic_cast<NL3D::CPSTexturedParticle *>(&bindable))
	{
		if (textured->getTextureGroup())
		{
			// (the group is changed in place: setting another one would take its frame scheme away)
			NL3D::CTextureGrouped *group = textured->getTextureGroup();
			held.push_back(STextureSlot { [group]() { return (NL3D::ITexture *)group; }, [](NL3D::ITexture *) {} });
		}
		else if (textured->getTexture())
		{
			held.push_back(STextureSlot { [textured]() { return textured->getTexture(); }, [textured](NL3D::ITexture *texture) { textured->setTexture(texture); } });
		}
	}
	if (NL3D::CPSTexturedParticleNoAnim *plain = dynamic_cast<NL3D::CPSTexturedParticleNoAnim *>(&bindable))
	{
		if (plain->getTexture())
			held.push_back(STextureSlot { [plain]() { return plain->getTexture(); }, [plain](NL3D::ITexture *texture) { plain->setTexture(texture); } });
	}
	if (NL3D::CPSMultiTexturedParticle *multi = dynamic_cast<NL3D::CPSMultiTexturedParticle *>(&bindable))
	{
		if (multi->getTexture2())
			held.push_back(STextureSlot { [multi]() { return multi->getTexture2(); }, [multi](NL3D::ITexture *texture) { multi->setTexture2(texture); } });
		if (multi->getTexture2Alternate())
			held.push_back(
			    STextureSlot { [multi]() { return multi->getTexture2Alternate(); }, [multi](NL3D::ITexture *texture) { multi->setTexture2Alternate(texture); } });
	}
	return held;
}

/// The texture files a texture is made of: itself, the textures of an animated group, the height map of a bump texture.
void textureFiles(NL3D::ITexture *texture, std::vector<NL3D::CTextureFile *> &files)
{
	if (!texture)
		return;
	if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
	{
		files.push_back(file);
	}
	else if (NL3D::CTextureGrouped *group = dynamic_cast<NL3D::CTextureGrouped *>(texture))
	{
		std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> parts(group->getNbTextures());
		if (!parts.empty())
			group->getTextures(&parts[0]);
		for (const NLMISC::CSmartPtr<NL3D::ITexture> &part : parts)
			textureFiles(part, files);
	}
	else if (NL3D::CTextureBump *bump = dynamic_cast<NL3D::CTextureBump *>(texture))
	{
		textureFiles(bump->getHeightMap(), files);
	}
}

/// A texture with each of its texture files replaced: a file by what replace gives, the textures of an animated group and
/// the height map of a bump texture in place.
NL3D::ITexture *replacedTexture(NL3D::ITexture *texture, const std::function<NL3D::ITexture *(NL3D::CTextureFile &)> &replace)
{
	if (!texture)
		return texture;
	if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
		return replace(*file);
	if (NL3D::CTextureGrouped *group = dynamic_cast<NL3D::CTextureGrouped *>(texture))
	{
		std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> parts(group->getNbTextures());
		if (parts.empty())
			return group;
		group->getTextures(&parts[0]);
		for (NLMISC::CSmartPtr<NL3D::ITexture> &part : parts)
			part = replacedTexture(part, replace);
		// (not checked here: the group compares the sizes of its textures when it is made, and is NeL's dummy texture when they
		// differ, as in the game)
		group->setTextures(&parts[0], (uint)parts.size(), false);
		return group;
	}
	if (NL3D::CTextureBump *bump = dynamic_cast<NL3D::CTextureBump *>(texture))
	{
		if (bump->getHeightMap())
			bump->setHeightMap(replacedTexture(bump->getHeightMap(), replace));
		return bump;
	}
	return texture;
}

/// The names of the shapes of a constrained mesh particle as it holds them: its accessors load the shapes from the shape bank
/// of the scene of the system first, which a system made without a scene has not (a member pointer taken through a class
/// of its own reaches the protected list without that).
struct CConstraintMeshNames : public NL3D::CPSConstraintMesh
{
	static const TMeshNameVect &of(const NL3D::CPSConstraintMesh &mesh) { return mesh.*(&CConstraintMeshNames::_MeshShapeFileName); }
};

void addOnce(std::vector<std::string> &list, const std::string &value)
{
	if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end())
		list.push_back(value);
}

} // namespace

QStringList particleFolders(const QString &graphics)
{
	QStringList folders;
	QDirIterator it(graphics + "/sfx", QStringList() << "*.ps", QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		const QString folder = QFileInfo(it.next()).absolutePath();
		if (!folders.contains(folder))
			folders << folder;
	}
	folders.sort();
	return folders;
}

CParticleFiles::CParticleFiles(const QString &graphics)
    : m_Graphics(graphics)
    , m_Folders(particleFolders(graphics))
{
	for (const QString &folder : m_Folders)
	{
		const QFileInfoList files = QDir(folder).entryInfoList(QStringList() << "*.ps" << "*.shape", QDir::Files, QDir::Name);
		for (const QFileInfo &file : files)
			m_Files[file.fileName().toLower()].append(file.absoluteFilePath());
	}
}

QStringList CParticleFiles::find(const std::string &authored) const
{
	// the folders of the path stored are left out, as the export writes the file name alone (MAXSCENE::instanceShapeName)
	std::string name = NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(authored, false));
	std::map<QString, QStringList>::const_iterator found = m_Files.find(fromUtf8(name).toLower());
	return found == m_Files.end() ? QStringList() : found->second;
}

QString CParticleFiles::foldersText() const
{
	if (m_Folders.isEmpty())
		return QString("the folders below '%1' that hold .ps files (it has none)").arg(pathInText(m_Graphics + "/sfx"));
	return QString("the %1 below '%2' that hold .ps files")
	    .arg(m_Folders.size() == 1 ? QString("folder") : QString("%1 folders").arg(m_Folders.size()), pathInText(m_Graphics + "/sfx"));
}

bool readParticleShape(const QString &path, NLMISC::CSmartPtr<NL3D::IShape> &shape, QString &error)
{
	shape = nullptr;
	NL3D::CShapeStream stream;
	try
	{
		NLMISC::CIFile file;
		if (!file.open(path.toUtf8().constData()))
		{
			error = QString("'%1' cannot be opened.").arg(pathInText(path));
			return false;
		}
		file.serial(stream);
	}
	catch (const std::bad_alloc &)
	{
		delete stream.getShapePointer();
		error = QString("'%1' does not read as a particle system: it asks for more memory than there is.").arg(pathInText(path));
		return false;
	}
	catch (const std::exception &e)
	{
		// (NLMISC::Exception among them)
		delete stream.getShapePointer();
		error = QString("'%1' does not read as a particle system: %2.").arg(pathInText(path), QString::fromUtf8(e.what()));
		return false;
	}
	NLMISC::CSmartPtr<NL3D::IShape> read = stream.getShapePointer();
	if (!dynamic_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)read))
	{
		error = QString("'%1' holds a shape of another kind (%2), not a particle system.")
		            .arg(pathInText(path), read ? QString::fromUtf8(read->getClassName().c_str()) : QString("none"));
		return false;
	}
	shape = read;
	return true;
}

SParticleFileLookup lookUpParticleFile(const CParticleFiles &files, const std::string &authored)
{
	SParticleFileLookup lookup;
	const QStringList found = files.find(authored);
	if (found.isEmpty())
	{
		lookup.Problem = QString("in none of %1, so the view draws none").arg(files.foldersText());
		return lookup;
	}
	lookup.File = found.first();
	lookup.Others = found.mid(1);
	QString error;
	if (!readParticleShape(lookup.File, lookup.Shape, error))
		lookup.Problem = QString("which does not load (%1), so the view draws none").arg(error.endsWith('.') ? error.left(error.size() - 1) : error);
	return lookup;
}

NL3D::CParticleSystem *instanciateParticleSystem(NL3D::CParticleSystemShape &shape, QString &error)
{
	// The shape writes the bytes of its system after its version, and reads them back so: the system is read from them as
	// CParticleSystemShape::instanciatePS reads it, without a scene. Whatever the read throws is the reason the system does not
	// load (NeL's particle readers throw a stream error for bytes that do not hold what they expect, and bound what they allocate
	// by what the stream holds); what it made of the system is left allocated, as instanciatePS leaves it: the destructors of the
	// particle classes check what their objects hold of each other, which a damaged stream breaks.
	NL3D::CParticleSystem *system = nullptr;
	try
	{
		NLMISC::CMemStream written(false);
		shape.serial(written);
		NLMISC::CMemStream read(true);
		read.fill(written.buffer(), written.length());
		read.serialVersion(6);
		std::vector<uint8> bytes;
		read.serialCont(bytes);
		if (bytes.empty())
		{
			error = "the particle system holds no system";
			return nullptr;
		}
		NLMISC::CMemStream proto(true);
		proto.fill(&bytes[0], (uint32)bytes.size());
		proto.serialPtr(system);
	}
	catch (const std::bad_alloc &)
	{
		error = "its system asks for more memory than there is";
		return nullptr;
	}
	catch (const std::exception &e)
	{
		// (NLMISC::Exception among them)
		error = QString::fromUtf8(e.what());
		return nullptr;
	}
	if (!system)
		error = "the particle system holds no system";
	return system;
}

void describeParticleSystem(NL3D::CParticleSystem &system, SParticleNeeds &needs)
{
	needs = SParticleNeeds();
	forEachBindable(system, [&needs](NL3D::CPSLocatedBindable &bindable) {
		for (const STextureSlot &slot : textureSlots(bindable))
		{
			std::vector<NL3D::CTextureFile *> files;
			textureFiles(slot.Get(), files);
			for (NL3D::CTextureFile *file : files)
				addOnce(needs.Textures, file->getFileName());
		}
		if (const NL3D::CPSConstraintMesh *meshes = dynamic_cast<const NL3D::CPSConstraintMesh *>(&bindable))
		{
			for (const std::string &name : CConstraintMeshNames::of(*meshes))
				addOnce(needs.Meshes, name);
		}
		else if (NL3D::CPSMesh *mesh = dynamic_cast<NL3D::CPSMesh *>(&bindable))
		{
			addOnce(needs.Meshes, mesh->getShape());
		}
		if (dynamic_cast<NL3D::CPSSound *>(&bindable))
			++needs.Sounds;
		if (dynamic_cast<NL3D::CPSLight *>(&bindable))
			++needs.Lights;
		if (const NL3D::CPSDirection *direction = dynamic_cast<const NL3D::CPSDirection *>(&bindable))
			addOnce(needs.GlobalVectors, direction->getGlobalVectorValueName());
	});
	for (uint k = 0; k < NL3D::MaxPSUserParam; ++k)
		addOnce(needs.GlobalValues, system.getGlobalValueName(k));
	needs.DestroyedOutOfRange = system.getDestroyModelWhenOutOfRange();
	needs.MaxViewDist = system.getMaxViewDist();
	needs.Dies = system.getDestroyCondition() != NL3D::CParticleSystem::none && system.getAnimType() != NL3D::CParticleSystem::AnimAlways;
}

void replaceParticleTextures(NL3D::CParticleSystem &system, const std::function<NL3D::ITexture *(NL3D::CTextureFile &)> &replace)
{
	forEachBindable(system, [&replace](NL3D::CPSLocatedBindable &bindable) {
		for (const STextureSlot &slot : textureSlots(bindable))
		{
			NL3D::ITexture *texture = slot.Get();
			NL3D::ITexture *replaced = replacedTexture(texture, replace);
			if (replaced != texture)
				slot.Set(replaced);
		}
	});
}

NL3D::CParticleSystemShape *particleShapeFrom(NL3D::CParticleSystemShape &source, NL3D::CParticleSystem &system)
{
	NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape();
	shape->buildFromPS(system);
	for (uint k = 0; k < 4; ++k)
		shape->getUserParamDefaultTrack(k)->setDefaultValue(source.getUserParamDefaultTrack(k)->getDefaultValue());
	shape->getDefaultTriggerTrack()->setDefaultValue(source.getDefaultTriggerTrack()->getDefaultValue());
	shape->getDefaultPos()->setDefaultValue(source.getDefaultPos()->getDefaultValue());
	shape->getDefaultScale()->setDefaultValue(source.getDefaultScale()->getDefaultValue());
	shape->getDefaultRotQuat()->setDefaultValue(source.getDefaultRotQuat()->getDefaultValue());
	return shape;
}

} /* namespace NLMTLDOC */

/* end of file */
