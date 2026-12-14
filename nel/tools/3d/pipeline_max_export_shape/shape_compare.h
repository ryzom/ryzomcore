/**
 * \file shape_compare.h
 * \brief The comparison of two shapes as parsed, field by field, within the float noise of two builds (the compare
 * mode of the shape tool, which the corpus scripts count against a reference export): meshes, MRM meshes, the levels
 * of multi-LOD meshes, water and remanence shapes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Grok 4.5
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_MAX_EXPORT_SHAPE_SHAPE_COMPARE_H
#define PIPELINE_MAX_EXPORT_SHAPE_SHAPE_COMPARE_H

#include <nel/misc/types_nl.h>

#include <string>

namespace NL3D {
class IShape;
}

namespace SHAPECOMPARE {

/// What a comparison leaves out, for the references whose fields cannot all match by design
enum TMask
{
	MaskNone,
	/// The reference was lightmapped at its export (lightmap textures and a second UV set added, the vertices
	/// deduplicated on it): the fields the lightmapper does not touch are compared (--compare-lightmap-mask)
	MaskLightmap,
	/// The UVs of the reference are garbage (the mapping modifier the old export read from uninitialised memory): what
	/// such UVs cannot change is compared, not the UV values, the vertex sets nor the index content (--compare-mapext-mask)
	MaskMapExt
};

/// The verdict of a comparison
enum TVerdict
{
	/// The fields are equal
	VerdictEqual = 0,
	/// The fields differ within the float noise of two builds (the x87 build of the export plugin against SSE2): the
	/// values of the buffers within 2e-6 or 32 ulp (normals within 1e-4), the transform within the same, everything
	/// else equal
	VerdictFloatNoise = 1,
	/// A field differs
	VerdictDiffers = 2
};

/// The result of the comparison of two loaded shapes
struct CComparison
{
	TVerdict Verdict;
	/// The lines that say what differs, each with its end of line
	std::string Text;

	CComparison()
	    : Verdict(VerdictEqual)
	{
	}
};

/// Compares two loaded shapes field by field (the shapes are only read)
void compareShapes(NL3D::IShape *a, NL3D::IShape *b, TMask mask, CComparison &comparison);

/// The shape of a file, or nullptr when it cannot be read (the reason on stderr); the caller deletes it
NL3D::IShape *loadShapeFile(const std::string &path);

/** The compare mode of the tool: the bytes of the files, then the fields of their shapes. The output is the line
 *	IDENTICAL, or the line DIFF with the sizes, the lines of the fields that differ and the line VERDICT FLOATEQ or
 *	VERDICT DIFF. Returns 0 for identical bytes and for VERDICT FLOATEQ, 1 for VERDICT DIFF, 2 when a file cannot be
 *	opened.
 */
int compareShapeFiles(const std::string &a, const std::string &b, TMask mask, std::string &output);

} /* namespace SHAPECOMPARE */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_SHAPE_COMPARE_H */

/* end of file */
