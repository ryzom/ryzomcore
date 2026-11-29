/**
 * \file texture_resolver.cpp
 * \brief See texture_resolver.h.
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

#include "texture_resolver.h"

using NLPIPELINE::CAssetPathResult;

namespace NLMTLDOC {

CAssetTextureResolver::CAssetTextureResolver(const NLPIPELINE::CAssetPaths &paths, const std::vector<std::string> &extraFolders)
    : m_Paths(paths)
    , m_ExtraFolders(extraFolders)
{
}

const CAssetPathResult &CAssetTextureResolver::resolve(const std::string &authored) const
{
	std::map<std::string, CAssetPathResult>::const_iterator it = m_Cache.find(authored);
	if (it != m_Cache.end())
		return it->second;
	CAssetPathResult result = m_Paths.resolveTexture(authored);
	if (!result.ok() && !m_ExtraFolders.empty() && result.Failure != CAssetPathResult::FailureEmpty
	    && result.Failure != CAssetPathResult::FailureParentComponent && result.Failure != CAssetPathResult::FailureOutsideGraphics)
	{
		// The folder of the model: an assimp model names its textures relative to itself
		CAssetPathResult local = m_Paths.findTexture(authored, &m_ExtraFolders);
		if (local.ok())
		{
			local.Authored = authored;
			local.PathRule = result.Rule;
			local.PathFailure = result.Failure;
			if (local.Message.empty())
				local.Message = result.Message;
			result = local;
		}
	}
	return m_Cache.insert(std::make_pair(authored, result)).first->second;
}

std::string CAssetTextureResolver::textureFileName(const std::string &authored) const
{
	const CAssetPathResult &result = resolve(authored);
	if (result.ok())
		return result.Path;
	for (size_t i = 0; i < m_Failures.size(); ++i)
		if (m_Failures[i].Authored == authored)
			return std::string();
	m_Failures.push_back(result);
	return std::string();
}

} /* namespace NLMTLDOC */

/* end of file */
