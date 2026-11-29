/**
 * \file texture_resolver.h
 * \brief The texture names of a material built for the view: authored texture strings to the files
 * to load, through the project's path rules (NLPIPELINE::CAssetPaths), with every string that does
 * not resolve recorded.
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

#ifndef NLMTLDOC_TEXTURE_RESOLVER_H
#define NLMTLDOC_TEXTURE_RESOLVER_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <vector>

#include <nel/pipeline/asset_paths.h>

#include "../../nel_material/material_build.h"

namespace NLMTLDOC {

/**
 * Resolves with CAssetPaths::resolveTexture (the authored path, then the other extensions, then the
 * bare name through the texture folders); when that fails, the bare name in the extra folders (the
 * folder of an assimp model, whose textures are named relative to it). A string that does not
 * resolve gives an empty name: NeL shows its placeholder texture, never another file found by
 * chance; the failure is kept (failures()).
 */
class CAssetTextureResolver : public NLMTL::ITextureResolver
{
public:
	CAssetTextureResolver(const NLPIPELINE::CAssetPaths &paths, const std::vector<std::string> &extraFolders);

	std::string textureFileName(const std::string &authored) const NL_OVERRIDE;

	/// The full result for an authored string (cached).
	const NLPIPELINE::CAssetPathResult &resolve(const std::string &authored) const;
	/// The strings textureFileName was asked for that did not resolve, in the order asked.
	const std::vector<NLPIPELINE::CAssetPathResult> &failures() const { return m_Failures; }

private:
	const NLPIPELINE::CAssetPaths &m_Paths;
	std::vector<std::string> m_ExtraFolders;
	mutable std::map<std::string, NLPIPELINE::CAssetPathResult> m_Cache;
	mutable std::vector<NLPIPELINE::CAssetPathResult> m_Failures;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_TEXTURE_RESOLVER_H */

/* end of file */
