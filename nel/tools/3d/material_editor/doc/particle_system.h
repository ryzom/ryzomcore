/**
 * \file particle_system.h
 * \brief The particle systems a scene places: where the files of a project's particle systems are, reading one, and what a
 * system needs from its surroundings.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The instance group export writes a particle system node as an instance whose shape is the file name of the .ps file
 * its object names (MAXSCENE::instanceShapeName). The game finds that shape by its name: the ps process of each project
 * of the build workspace copies the .ps and .shape files of the folders its PsSourceDirectories lists (directories.py),
 * without their subfolders, into one folder of the game data, where NeL finds a file by its name whatever its case. The
 * editor takes the same folders, the particle folders: those of PsSourceDirectories of every project of the workspace
 * (read as the Select Texture dialog reads directories.py, doc/workspace.h), in the order of the projects and of their
 * lines, which the export tools are given too (scene_export.h), and finds a name there the same way. A file of the name
 * in a folder no list names (a subfolder of a listed folder among them) is not copied: the game has no shape of that name
 * and the view draws none, saying where the file is. A project without a build workspace has no particle folders.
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

#include "doc_types.h"

namespace NL3D {
class CParticleSystem;
class CParticleSystemShape;
class CTextureFile;
class IShape;
class ITexture;
}

namespace NLMTLDOC {

struct SWorkspace;

/// A particle folder: a folder PsSourceDirectories of a workspace project lists.
struct SParticleFolder
{
	/// Absolute, '/' separators, no final separator.
	QString Absolute;
	/// As the list writes it, relative to the graphics folder.
	QString Written;
	/// The workspace project ("common/sfx") and where it lists the folder ("common/sfx/directories.py:43").
	QString Project;
	QString Source;
};

/// The particle folders of a project.
struct SParticleFolders
{
	/// The graphics folder (absolute, no final separator).
	QString Graphics;
	/// The build workspace ('<root>/leveldesign/workspace'); empty without a project root.
	QString Workspace;
	bool WorkspaceExists = false;
	/// Each folder once, in the order of the projects and of their lines.
	std::vector<SParticleFolder> Folders;
	/// The entries of PsSourceDirectories the reader of directories.py does not take, and the directories.py it does not
	/// read, one line each ("<file>:<line>: <text>: <reason>"): their folders are not known.
	QStringList Unknown;
};

/// The particle folders of the projects of a workspace as readWorkspace read it (root: the project root, empty for none).
SParticleFolders particleFoldersOf(const QString &root, const SWorkspace &workspace, const QString &graphics);
/// The same, reading the workspace of the project root.
SParticleFolders readParticleFolders(const QString &root, const QString &graphics);
/// The absolute folders: the folders the view watches for the files of the particle systems of a scene.
QStringList particleFolderPaths(const SParticleFolders &folders);

/**
 * The .ps and .shape files of the particle folders (not their subfolders), by their names: what the game data holds under
 * a name; and the files of the folders the ps process does not copy (below the graphics folder's sfx, and the subfolders
 * of the particle folders), which the game does not have.
 */
class CParticleFiles
{
public:
	CParticleFiles() { }
	/// Lists the files of the particle folders, and those of the folders below sfx and below them that no list names.
	explicit CParticleFiles(const SParticleFolders &folders);

	const SParticleFolders &folders() const { return m_Folders; }
	/// The files named as the file name of an authored path (its folders left out, the case of the letters aside), in the
	/// order of the folders; empty when none.
	QStringList find(const std::string &authored) const;
	/// The files of that name the ps process does not copy, sorted.
	QStringList findUncopied(const std::string &authored) const;
	/// The particle folder of a file it found; null for another.
	const SParticleFolder *folderOf(const QString &file) const;
	/// How the folders are named in a sentence: "the 8 folders of PsSourceDirectories of the build workspace ('<path>')".
	QString foldersText() const;

private:
	SParticleFolders m_Folders;
	/// The files by their names in lower case, with the index of their folder.
	std::map<QString, std::vector<std::pair<QString, size_t>>> m_Files;
	/// The files no list names, by their names in lower case.
	std::map<QString, QStringList> m_Uncopied;
};

/// What the editor found of the file a particle system names: the file of the particle folders the view shows, the other
/// files of that name, and why the view draws none.
struct SParticleFileLookup
{
	/// The first file of the name by the order of the folders, absolute; empty when none has the name.
	QString File;
	/// The other files of the name in the particle folders.
	QStringList Others;
	/// When no particle folder has the name: the files of that name in folders the ps process does not copy.
	QStringList Uncopied;
	/// The shape read from File; null when no file has the name or the file does not read.
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// File as it was when it was last read (stamped before the read, whether it loaded or not); not there when no file has the
	/// name. The watch of the view starts from it (IEditorDocument::viewDependencies), so that a change made between the read
	/// and the start of the watch is taken.
	SFileStamp Read;
	/// Why the view draws none, as words of what the export makes of the node ("in none of the particle folders of the
	/// project", the reader's error); empty when the shape was read.
	QString Problem;
	/// The reader's error when File does not read (readParticleShape), without its final period; empty when it reads or when no
	/// file has the name.
	QString ReadError;
};

/// Finds the file of an authored path in the particle folders and reads its shape. Any thread.
SParticleFileLookup lookUpParticleFile(const CParticleFiles &files, const std::string &authored);

/// What the ps processes make of the files of a lookup's name in the particle folders (Others not empty), as a sentence: the
/// ps process of one project copies its folders into one folder of the game data in the order of its list, replacing a copy
/// only with a newer file (copyFilesExtNoSubdirIfNeeded), so it keeps the file of the folder it lists first until another of
/// them changes after that copy; the processes of several projects copy into folders of their own.
QString particleCopiesText(const CParticleFiles &files, const SParticleFileLookup &lookup);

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
	/// Why the system of the shape read does not load (instanciateParticleSystem, which the document asks on the thread of the
	/// window after each read); empty when it does or when no shape was read.
	QString SystemError;
};

/// Whether the view draws a particle system, and why not or what is wrong with the file it draws.
struct SParticleSystemState
{
	/// The view draws a system of the file: its shape was read and its system loads (the one read last when the file changed
	/// on disk and does not load now).
	bool Drawn = false;
	/// Empty when the view draws the file as it is on disk; else words that follow "that file is" for a file not found, or
	/// "that file is '<file>', " for one found ("which does not load (...), so the view draws none").
	QString Problem;
};

/// The one decision of what the view does with a particle system, which every statement of it reads: the problem mark of its
/// node and its Export line (the backend), the messages of the load, the count of the systems not drawn in View > Show, the
/// helpers that start hidden, the systems the view makes (previewParticles) and particles.problem of the endpoint.
SParticleSystemState particleSystemState(const SDocParticleSystem &system);

/// What the export makes of the node of a particle system, for its Export line: the file its object names, the shape \a shapeName
/// an instance group places for it, the file the view shows (from the graphics folder) or why it draws none; and in a few words
/// the shape, and that its file is not found or does not load.
void particleExportWords(const SDocParticleSystem &system, const QString &shapeName, const QString &graphics, QString &text, QString &label);

/// What a reading of particle system files again (CDocument::rereadParticleSystems) says of a file the watch gave whose system
/// the view does not draw as the file is now: a file that changed or appeared and does not load, a file gone. The status bar,
/// the log and files_changed of the endpoint say it, as the node says particleSystemState after the same reading.
struct SParticleFileNote
{
	/// The file, absolute ('/' separators).
	QString File;
	/// Why, words that follow the file: "does not load (...)", "is no longer on disk".
	QString Why;
	/// The file is gone (Why "is no longer on disk").
	bool Gone = false;
	/// What the view shows meanwhile, words that follow a colon ("the view keeps the particle system it read last until the file
	/// loads", "the view draws none until the file loads", the other file of its name read in place of a file gone).
	QString Meanwhile;
	/// Another file of the name of a file gone, read in its place, when it does not load (absolute), with why ("does not load
	/// (...)"); empty otherwise.
	QString Other;
	QString OtherWhy;
	bool operator==(const SParticleFileNote &o) const
	{
		return File == o.File && Why == o.Why && Gone == o.Gone && Meanwhile == o.Meanwhile && Other == o.Other && OtherWhy == o.OtherWhy;
	}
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
