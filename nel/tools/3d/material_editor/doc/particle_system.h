/**
 * \file particle_system.h
 * \brief The particle systems a scene places: where the files of a project's particle systems are, reading one, and what a
 * system needs from its surroundings.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The instance group export writes a particle system node as an instance whose shape is the file name of the .ps file
 * its object names (MAXSCENE::instanceShapeName). The game finds that shape by its name: the ps process copies the .ps
 * and .shape files of the particle folders of the project into one folder of the game data, where NeL finds a file by
 * its name whatever its case. The editor takes the same folders: those below the graphics folder's sfx that hold .ps
 * files, which the export tools are given too (scene_export.h), and finds a name there the same way.
 *
 * Reading the shape of a file (readParticleShape) copies its bytes and may run in any thread. Making the system of a
 * shape (instanciateParticleSystem) creates the objects of the particle system classes, which share state with the
 * systems the view draws: the thread of the window only.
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

#ifndef NLMTLDOC_PARTICLE_SYSTEM_H
#define NLMTLDOC_PARTICLE_SYSTEM_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <QString>
#include <QStringList>

namespace NL3D {
class CParticleSystem;
class CParticleSystemShape;
class CTextureFile;
class IShape;
class ITexture;
}

namespace NLMTLDOC {

/// The folders below the graphics folder's sfx that hold particle systems, sorted: the folders the instance group tool is
/// given for the shapes of its particle system instances, and where the editor finds a system by its name.
QStringList particleFolders(const QString &graphics);

/**
 * The .ps and .shape files of the particle folders of a graphics folder (particleFolders), by their names: what the game
 * data holds under a name.
 */
class CParticleFiles
{
public:
	CParticleFiles() { }
	/// Lists the files of the particle folders of a graphics folder.
	explicit CParticleFiles(const QString &graphics);

	const QString &graphics() const { return m_Graphics; }
	const QStringList &folders() const { return m_Folders; }
	/// The files named as the file name of an authored path (its folders left out, the case of the letters aside), in the
	/// order of the folders; empty when none.
	QStringList find(const std::string &authored) const;
	/// How the folders are named in a sentence: "the 16 folders below '<graphics>/sfx' that hold .ps files".
	QString foldersText() const;

private:
	QString m_Graphics;
	QStringList m_Folders;
	/// The files by their names in lower case.
	std::map<QString, QStringList> m_Files;
};

/// What the editor found of the file a particle system names: the file of the particle folders the view shows, the other
/// files of that name, and why the view draws none.
struct SParticleFileLookup
{
	/// The first file of the name by the order of the folders, absolute; empty when none has the name.
	QString File;
	/// The other files of the name.
	QStringList Others;
	/// The shape read from File; null when no file has the name or the file does not read.
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// Why the view draws none, as words of what the export makes of the node ("in none of the particle folders of the
	/// project", the reader's error); empty when the shape was read.
	QString Problem;
};

/// Finds the file of an authored path in the particle folders and reads its shape. Any thread.
SParticleFileLookup lookUpParticleFile(const CParticleFiles &files, const std::string &authored);

/// A particle system a node of the scene places (a .max file): the file its object names and what the editor found of it.
struct SDocParticleSystem
{
	/// Its node.
	uint32 SceneNode = 0;
	/// The file its object names, as the file stores it.
	std::string Authored;
	/// Where the instance group export places it (MAXSCENE::getNodeTM).
	NLMISC::CMatrix Matrix;
	SParticleFileLookup Found;
	/// Increases whenever the file is read again.
	uint32 Revision = 0;
	/// Why the file changed on disk was not read again ("is no longer on disk", "does not load (...)"), while the shape is the one
	/// read last; empty when the shape is the file as it is.
	QString Stale;
};

/// Reads the shape of a .ps file: false with the reason (the file cannot be opened, the reader's error, a shape of
/// another kind). Any thread: it copies the bytes of the system and makes none of its objects.
bool readParticleShape(const QString &path, NLMISC::CSmartPtr<NL3D::IShape> &shape, QString &error);

/// The system of a particle system shape, as NeL makes one for an instance; null with the reason when its bytes do not read
/// (whatever the read throws: the stream error of NeL's readers, a failed allocation), which leaves nothing of the read to the
/// caller. The caller owns it. The thread of the window only.
NL3D::CParticleSystem *instanciateParticleSystem(NL3D::CParticleSystemShape &shape, QString &error);

/// What a particle system needs from its surroundings and the files it names besides itself.
struct SParticleNeeds
{
	/// The texture names its particles hold (of single textures, of the textures of an animated group, of the height map of a
	/// bump texture), each once, in the order met.
	std::vector<std::string> Textures;
	/// The shapes its mesh particles draw, by their names, each once.
	std::vector<std::string> Meshes;
	/// The sound emitters it has.
	uint Sounds = 0;
	/// The lights it emits.
	uint Lights = 0;
	/// The global values its user parameters are bound to (CParticleSystem::bindGlobalValueToUserParam), and the global
	/// vectors its forces and emitters follow (the game sets "WIND" from its weather).
	std::vector<std::string> GlobalValues;
	std::vector<std::string> GlobalVectors;
	/// The system is deleted once it is farther from the camera than its view distance (MaxViewDist), and once its particles
	/// are gone by its die condition.
	bool DestroyedOutOfRange = false;
	float MaxViewDist = 0.f;
	bool Dies = false;
};
void describeParticleSystem(NL3D::CParticleSystem &system, SParticleNeeds &needs);

/// Replaces every texture file its particles hold (single textures, the textures of an animated group, the height map of
/// a bump texture) by what replace gives for it.
void replaceParticleTextures(NL3D::CParticleSystem &system, const std::function<NL3D::ITexture *(NL3D::CTextureFile &)> &replace);

/// A particle system shape made from a system, with the default tracks of the shape it came from (its user parameters,
/// its trigger, its place). The caller owns it.
NL3D::CParticleSystemShape *particleShapeFrom(NL3D::CParticleSystemShape &source, NL3D::CParticleSystem &system);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_PARTICLE_SYSTEM_H */

/* end of file */
