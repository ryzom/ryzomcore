/**
 * \file panoply.h
 * \brief The panoply of the build workspace (the color variants of the character textures), as the map process
 * makes them with panoply_maker: its configuration files read without running anything, which textures each
 * panoply of MapPanoplySourceDirectories takes, and one variant of a texture calculated as panoply_maker
 * calculates it (nel_panoply).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The map process of a workspace project builds the panoply when its process.py has "map" in ProcessToComplete
 * and sets MapPanoplyFileList. For each entry of MapPanoplySourceDirectories (the two configuration files, the
 * folder of the textures and the folder of the masks, relative to the project folder and the graphics folder) it
 * writes a configuration that names the folders and holds the text of the two files one after the other, and
 * runs panoply_maker on it. panoply_maker takes every texture of the folder (not its subfolders) whose extension
 * is one of bitmap_extensions, and those of its d4 folder at half size; a texture has a mask of an extension of
 * mask_extensions when "<name>_<extension>.<its extension in lower case>" is in the folder of the masks; it writes
 * a variant for every combination of the colors of the masks the texture has, named after the color ids.
 *
 * The configuration files are NeL configuration files (NLMISC::CConfigFile), but they come from the project
 * folder, which the editor does not trust, and CConfigFile is not made for that: it reads the file whole without
 * a bound, a RootConfigFilename variable makes it read another file at any path, a parse error writes the text
 * into a file debug_<name> of the current folder, and its parser keeps its state in globals of the process (one
 * reader at a time in the process). This reader takes the files as the map process reads them (Python's line ends)
 * and joins them, then follows NeL's preprocessor as CConfigFile reads through it (a line that starts with # is taken
 * out, #define, #ifdef, #ifndef and #endif are followed, #include and #optional, which read other files, are refused),
 * then takes the same tokens as CConfigFile's lexer (with what it skips) and follows the assignments the panoply needs
 * within its bounds: literals (numbers with their signs, strings)
 * and lists of them, = and +=, the last assignment of a name winning, a list taking the type of its first element
 * as CConfigFile's does. An expression (operators, parentheses, the name of another variable) is not calculated:
 * the variable is not known, with the reason, and a configuration that needs it is not used. Text that is no
 * assignment is an error of the file, as it stops panoply_maker.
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

#ifndef NLMTLDOC_PANOPLY_H
#define NLMTLDOC_PANOPLY_H

#include <nel/misc/types_nl.h>

#include "nel_panoply/color_mask.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace NLMISC {
class CBitmap;
}

namespace NLPIPELINE {
class CAssetPaths;
}

namespace NLMTLDOC {

struct SWorkspace;

/// The bounds of the reader of the configuration files: a file larger than PanoplyFileBytes is not read, a string
/// longer than PanoplyStringChars, a list of more than PanoplyListEntries entries, more than PanoplyVariables
/// variables, a value nested (signs, parentheses) deeper than PanoplyNesting and more than PanoplyMasks masks
/// stop the reader with the reason.
constexpr qint64 PanoplyFileBytes = 256 * 1024;
constexpr int PanoplyStringChars = 4096;
constexpr int PanoplyListEntries = 256;
constexpr int PanoplyVariables = 1000;
constexpr int PanoplyNesting = 32;
constexpr int PanoplyMasks = 16;
/// The bounds of the reading of a workspace's panoply settings, whatever the number of entries: at most
/// PanoplyEntries entries are read, the configuration files read hold at most PanoplyWorkspaceBytes in all (each file
/// read once), and the configurations parsed (each pair of files once) at most PanoplyParsedBytes. What is past a bound
/// is not read, and its entries say which bound.
constexpr int PanoplyEntries = 256;
constexpr qint64 PanoplyWorkspaceBytes = 1024 * 1024;
constexpr qint64 PanoplyParsedBytes = 1024 * 1024;
/// The largest side of a texture or mask the editor colors; the largest file it reads for it.
constexpr uint32 PanoplyPictureSide = 8192;
constexpr qint64 PanoplyPictureBytes = 256 * 1024 * 1024;

/// One configuration file of a panoply: its name for the messages and its text.
struct SPanoplyConfigFile
{
	QString Name;
	QByteArray Text;
};

/// A panoply configuration as panoply_maker takes it.
struct SPanoplyConfig
{
	/// mask_extensions in their order, each with its colors (the color ids and the modifiers).
	NLPANOPLY::TColorMaskVect Masks;
	/// bitmap_extensions, in lower case with the dot, each once (".tga").
	std::vector<std::string> BitmapExtensions;
	/// default_separator ("_" when the files do not set it).
	std::string Separator = "_";
	/// output_format ("tga" when the files do not set it): the extension of the files it writes.
	std::string OutputFormat = "tga";

	/// The mask of an extension (exactly as written); -1 when none.
	int maskIndex(const std::string &extension) const;
};

/// Reads the configuration files of a panoply, joined as the map process joins them (the text of each after the
/// one before). False with the reason in error (the file and the line) when they do not give a configuration
/// panoply_maker runs with, or one whose values the reader does not follow; config is then empty.
bool parsePanoplyConfig(const std::vector<SPanoplyConfigFile> &files, SPanoplyConfig &config, QString &error);

/// A panoply of the workspace: an entry of MapPanoplySourceDirectories.
struct SPanoplyEntry
{
	/// The workspace project ("common/characters_maps_hr").
	QString Project;
	/// Where it is written ("common/characters_maps_hr/directories.py:55").
	QString Source;
	/// The strings of the entry as written.
	QStringList Parts;
	/// The configuration files, absolute.
	QStringList ConfigFiles;
	/// The folder of the textures and the folder of the masks: absolute, in the case of the disk, '/' separators,
	/// no final '/'.
	QString TextureFolder;
	QString MaskFolder;
	/// The folder of the textures as written (relative to the graphics folder).
	QString TextureFolderWritten;
	SPanoplyConfig Config;
	/// Whether the map process builds it (its project's process.py runs it, nothing stops the map process before it).
	bool Built = true;
	/// False when the panoply settings of its project cannot all be read: what the build makes of it is not known, and it
	/// takes its folder from an earlier panoply all the same (its colors are not shown).
	bool Known = true;
	/// Whether the editor shows its colors; Reason says why not.
	bool Usable = false;
	QString Reason;
};

/// The panoply of a project's workspace.
struct SPanoplySettings
{
	/// The workspace folder ('<root>/leveldesign/workspace'); empty without a project root.
	QString Workspace;
	bool WorkspaceExists = false;
	/// Every entry of MapPanoplySourceDirectories of the workspace's projects, in the order of the projects and of
	/// their lines, usable or not; an entry the reader of directories.py could not take is among them, not known.
	std::vector<std::shared_ptr<const SPanoplyEntry>> Entries;
	/// The panoply settings whose folders cannot be told (a directories.py not read, an entry or a change of the list
	/// that is not understood without a folder known): one line each.
	QStringList Unknown;
	/// The graphics folder of the project (absolute, no final '/').
	QString Graphics;
	/// The time the reading took.
	qint64 ReadMs = 0;

	int usableCount() const;
};

/// Reads the panoply of a workspace as read by readWorkspace (its MapPanoplySourceDirectories), the process.py of the
/// projects that have one, their configuration files, and resolves the folders by the path rules (one thread at a
/// time, as CAssetPaths). A configuration file must be inside the workspace folder.
SPanoplySettings readPanoplySettings(const SWorkspace &workspace, const NLPIPELINE::CAssetPaths &paths);

/// The listings of the folders of the masks, kept while a scene is shown (the letter case of a mask is resolved
/// in them).
class CPanoplyListings
{
public:
	/// The entries of a folder whose name is a file name in any letter case; empty for a folder that cannot be
	/// listed.
	const QStringList &find(const QString &folder, const QString &fileName);
	void clear() { m_Folders.clear(); }

private:
	/// Per folder, per name in lower case, the names on disk.
	std::map<QString, std::map<QString, QStringList>> m_Folders;
};

/// What the panoply makes of one texture.
struct STexturePanoply
{
	/// The texture file, absolute.
	QString Texture;
	/// The panoply that takes the texture; null when none does (Problem empty) or when the one that takes it last
	/// cannot be used (Problem says why).
	std::shared_ptr<const SPanoplyEntry> Entry;
	/// The texture is in the d4 folder: its variants are written at half its size.
	bool DividedBy2 = false;
	struct SMask
	{
		/// In Entry->Config.Masks.
		int Index = 0;
		/// The mask file, absolute.
		QString File;
	};
	/// The masks the texture has, in the order of mask_extensions; none: the panoply writes it as it is.
	std::vector<SMask> Masks;
	/// Why its variants cannot be shown.
	QString Problem;
	/// Something to know about it (another panoply takes the same folder).
	QString Note;

	bool covered() const { return Entry != nullptr; }
};

/// The panoply of a texture file (absolute): the last panoply of the workspace whose folder holds it (the map
/// process runs them in order and the later one writes over the files of the earlier one), with its masks.
STexturePanoply texturePanoply(const SPanoplySettings &settings, const QString &texturePath, CPanoplyListings &listings);

/// A texture of a panoply entry (in its folder, or its d4 folder) with its masks, whichever entry the game gets it from.
STexturePanoply texturePanoplyOfEntry(const std::shared_ptr<const SPanoplyEntry> &entry, const QString &texturePath, bool dividedBy2, CPanoplyListings &listings);

/// A texture a panoply entry builds.
struct SPanoplyBuildFile
{
	/// Absolute, '/' separators.
	QString File;
	bool DividedBy2 = false;
};

/// The textures of a panoply entry read, the bytes of the textures and masks read to tell where its build stops.
constexpr int PanoplyBuildFiles = 4096;
constexpr qint64 PanoplyScanBytes = 1024LL * 1024 * 1024;

/// The textures a panoply entry builds, in the order the build takes them: the files of its folder of textures whose
/// extension in lower case is one of bitmap_extensions, by the bytes of their names (CPath sorts the listing), then
/// those of its d4 folder the same way. At most PanoplyBuildFiles; more is set when the folders hold more.
std::vector<SPanoplyBuildFile> panoplyBuildOrder(const SPanoplyEntry &entry, bool &more);

/// Where the build of a panoply entry stops: it ends at the first texture whose files it cannot make (a texture or a
/// mask it cannot read, a mask of another size than its texture, a compressed mask, a mask without colors), and the
/// textures after that one in its order get no files from that build.
struct SPanoplyStop
{
	/// The index in the build order of the texture at which the build stops; -1 when it goes on.
	int StopAt = -1;
	QString Reason;
	/// The index of the first texture of which the editor cannot tell whether the build goes past it (a picture larger
	/// than the editor reads, a mask in several letter cases, more bytes than PanoplyScanBytes); -1 when it can tell.
	int UnknownFrom = -1;
	QString UnknownReason;
	qint64 Ms = 0;
};

/// Reads the textures of the build order before the index until, as the build reads them, up to the first at which it
/// stops (any thread).
SPanoplyStop findPanoplyStop(const std::shared_ptr<const SPanoplyEntry> &entry, const std::vector<SPanoplyBuildFile> &order, int until);

/// A choice of colors: per mask extension, the color id ("user" -> "U3"). A mask the choice does not name takes its
/// first color, as the game does for a color slot it is not given.
typedef std::map<std::string, std::string> TPanoplyChoice;

/// What one variant needs: made on the thread of the window, calculated on any thread.
struct SPanoplyVariantJob
{
	QString Texture;
	bool DividedBy2 = false;
	std::vector<QString> MaskFiles;
	std::vector<NLPANOPLY::CColorModifier> Modifiers;
	/// The file panoply_maker writes for it ("fy_hom_armor01_torse_c1_FY_U3.tga").
	QString FileName;
	/// output_format is png: the file is a PNG (else a TGA, whatever the extension).
	bool OutputPng = false;
};

/// The variant of a texture for a choice; false with the reason when the choice names a color the panoply of the
/// texture does not define for one of its masks.
bool makePanoplyVariantJob(const STexturePanoply &texture, const TPanoplyChoice &choice, SPanoplyVariantJob &job, QString &error);

/// The variant as panoply_maker writes it before it is compressed: the source and its masks read as panoply_maker
/// reads them, the color modifiers applied (NLPANOPLY::buildVariant), half its size in the d4 folder, written as
/// panoply_maker writes it (TGA or PNG at the depth of the source: 16 bits lose the alpha and keep 5 bits a color, mip
/// levels go) and read back as the map process reads it to compress it. False with the reason (a file that cannot be
/// read, a mask of another size than its texture, a file of its colors that cannot be read back).
bool computePanoplyVariant(const SPanoplyVariantJob &job, NLMISC::CBitmap &result, QString &error);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_PANOPLY_H */

/* end of file */
