/**
 * \file scripted_plugin.h
 * \brief CScriptedPlugin
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The storage shared by the objects of scripted plugins (the NeL Material, the NeL Multi
 * Bitmap): the script version chunk and the parameter blocks located through the definition the
 * file stores in its Config stream.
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

#ifndef PIPELINE_SCRIPTED_PLUGIN_H
#define PIPELINE_SCRIPTED_PLUGIN_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "../config.h"

namespace PIPELINE {
namespace MAX {
class CSceneClass;
namespace BUILTIN {

class CReferenceMaker;
class CParamBlock2;

/**
 * \brief CScriptedPlugin
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * An object of a scripted plugin stores chunk 0x0010 = { u32 script version, u32 block count }
 * among its own chunks, and its parameter blocks as ParamBlock2 references. The definition the
 * file was saved with (CConfig::findScriptClass) gives each block its reference index, its block
 * id and its parameters in declaration order: the id a record carries is the position of its
 * parameter in the block (corpus: every NeL Material and NeL Multi Bitmap of the graphics
 * repository matches its stored definition this way).
 */
class CScriptedPlugin
{
public:
	/// The script version and block count of the object (its 0x0010 chunk); false when absent
	static bool scriptVersion(const CSceneClass *obj, uint32 &version, uint32 &blockCount);

	/// The block of a definition on the object: the reference at the block's reference index,
	/// with a header of the block's id; NULL otherwise
	static CParamBlock2 *definedBlock(const CReferenceMaker *obj, const SScriptBlockDef &block);
	/// Each block of the definition at its reference index, with its header, its block id, its
	/// declared parameter count, and records whose ids are in the block and whose types are those
	/// of the definition's keywords. False with why otherwise.
	static bool checkBlocks(const CReferenceMaker *obj, const SScriptClassDef &def, std::string &why);
	/// The first count blocks of the definition are the first count positional blocks of the
	/// object (CParamBlock2::positionalBlocks: the order a reader by position sees them in); false
	/// with why naming the first that is not.
	static bool checkPositionalBlocks(const CReferenceMaker *obj, const SScriptClassDef &def, uint count, std::string &why);

	/// A parameter where a reader expects it: the index of its block in the definition and its id
	struct SExpectedParam
	{
		std::string Name;
		uint Block;
		uint16 Id;
	};
	/// The definition puts every parameter where the reader expects it; false with why at the
	/// first that it does not
	static bool checkDefinitionIds(const SScriptClassDef &def, const std::vector<SExpectedParam> &expected, std::string &why);

	/// A parameter by its script name: the block that holds it (definedBlock) and its id. False
	/// with err when the name is unknown or the block is missing.
	static bool findParam(const CReferenceMaker *obj, const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err);

}; /* class CScriptedPlugin */

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_SCRIPTED_PLUGIN_H */

/* end of file */
