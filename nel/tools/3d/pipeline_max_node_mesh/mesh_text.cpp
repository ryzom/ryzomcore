/**
 * \file mesh_text.cpp
 * \brief A mesh of triangles as text: the form pipeline_max_node_mesh reads and writes
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include "mesh_text.h"

#include <nel/misc/common.h>

#include <cstdlib>
#include <vector>

using PIPELINE::MAX::UPDATE1::CEditableMesh;

namespace MESHTEXT {

namespace {

const char *const s_Form = "node_mesh";
const char *const s_Version = "1";

/// A whole number of 32 bits, 0 or more: decimal digits, or 0x and hexadecimal ones when hexadecimal is taken
bool parseUint(const std::string &field, bool hexadecimal, uint32 &value)
{
	const bool hex = hexadecimal && field.size() > 2 && field[0] == '0' && (field[1] == 'x' || field[1] == 'X');
	const std::string digits = NLMISC::toLowerAscii(hex ? field.substr(2) : field);
	if (digits.empty() || digits.size() > (hex ? 8u : 10u) || digits.find_first_not_of(hex ? "0123456789abcdef" : "0123456789") != std::string::npos)
		return false;
	uint64 v = 0;
	for (size_t i = 0; i < digits.size(); ++i)
		v = v * (hex ? 16 : 10) + (uint)(digits[i] <= '9' ? digits[i] - '0' : digits[i] - 'a' + 10);
	if (v > 0xffffffffu) return false;
	value = (uint32)v;
	return true;
}

bool parseFloat(const std::string &field, float &value)
{
	char *end = NULL;
	const double d = strtod(field.c_str(), &end);
	if (field.empty() || !end || *end != 0) return false;
	value = (float)d;
	return NLMISC::isValidDouble(value) != 0;
}

std::string atLine(uint line, const std::string &what)
{
	return NLMISC::toString("line %u: %s", line, what.c_str());
}

} /* anonymous namespace */

bool read(const std::string &text, TMesh &mesh, std::string &why)
{
	mesh = TMesh();
	bool begun = false;
	uint32 vertices = 0, faces = 0;
	uint line = 0;
	for (std::string::size_type at = 0; at < text.size();)
	{
		std::string::size_type end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		std::string content = text.substr(at, end - at);
		at = end + 1;
		++line;
		const std::string::size_type comment = content.find('#');
		if (comment != std::string::npos) content.resize(comment);
		for (std::string::size_type i = 0; i < content.size(); ++i)
			if (content[i] == '\t' || content[i] == '\r') content[i] = ' ';
		std::vector<std::string> fields;
		NLMISC::explode(content, std::string(" "), fields, true);
		if (fields.empty()) continue;

		if (!begun)
		{
			if (fields[0] != s_Form || fields.size() != 4)
			{
				why = atLine(line, NLMISC::toString("the text begins with '%s %s <vertices> <faces>', this is '%s'", s_Form, s_Version, fields[0].c_str()));
				return false;
			}
			if (fields[1] != s_Version)
			{
				why = atLine(line, NLMISC::toString("the text is of the version '%s' of the form, the version %s is read", fields[1].c_str(), s_Version));
				return false;
			}
			if (!parseUint(fields[2], false, vertices) || !parseUint(fields[3], false, faces))
			{
				why = atLine(line, "the number of the vertices and that of the faces are whole numbers");
				return false;
			}
			begun = true;
			continue;
		}
		if (fields[0] == "v")
		{
			uint32 index = 0;
			NLMISC::CVector v;
			if (!mesh.Faces.empty())
			{
				why = atLine(line, "a vertex after the first face: the vertices come before the faces");
				return false;
			}
			if (fields.size() != 5 || !parseUint(fields[1], false, index) || !parseFloat(fields[2], v.x) || !parseFloat(fields[3], v.y) || !parseFloat(fields[4], v.z))
			{
				why = atLine(line, "a vertex is 'v <index> <x> <y> <z>', the coordinates finite numbers");
				return false;
			}
			if (index != mesh.Verts.size())
			{
				why = atLine(line, NLMISC::toString("the vertex %u is given where the vertex %u belongs", index, (uint32)mesh.Verts.size()));
				return false;
			}
			mesh.Verts.push_back(v);
		}
		else if (fields[0] == "f")
		{
			uint32 index = 0, material = 0;
			CEditableMesh::SFace f;
			bool ok = fields.size() == 10 && parseUint(fields[1], false, index);
			for (uint c = 0; c < 3 && ok; ++c)
				ok = parseUint(fields[2 + c], false, f.V[c]);
			ok = ok && parseUint(fields[5], false, material) && material <= 0xffff && parseUint(fields[6], true, f.SmoothingGroups);
			for (uint e = 0; e < 3 && ok; ++e)
			{
				ok = fields[7 + e] == "0" || fields[7 + e] == "1";
				if (ok && fields[7 + e] == "1") f.VisibleEdges |= (uint8)(1 << e);
			}
			if (!ok)
			{
				why = atLine(line, "a face is 'f <index> <v0> <v1> <v2> <material id> <smoothing groups> <edge 0-1> <edge 1-2> <edge 2-0>', the material id "
				                   "0 to 65535, an edge 0 or 1");
				return false;
			}
			f.MaterialId = (uint16)material;
			if (index != mesh.Faces.size())
			{
				why = atLine(line, NLMISC::toString("the face %u is given where the face %u belongs", index, (uint32)mesh.Faces.size()));
				return false;
			}
			mesh.Faces.push_back(f);
		}
		else
		{
			why = atLine(line, "a line is a vertex ('v') or a face ('f'), this is '" + fields[0] + "'");
			return false;
		}
	}
	if (!begun)
	{
		why = NLMISC::toString("the text is empty: it begins with '%s %s <vertices> <faces>'", s_Form, s_Version);
		return false;
	}
	if (mesh.Verts.size() != vertices || mesh.Faces.size() != faces)
	{
		why = NLMISC::toString("the text says %u vertices and %u faces, and holds %u and %u", vertices, faces, (uint32)mesh.Verts.size(), (uint32)mesh.Faces.size());
		return false;
	}
	return CEditableMesh::checkMesh(mesh, why);
}

std::string write(const TMesh &mesh)
{
	std::string text = NLMISC::toString("%s %s %u %u\n", s_Form, s_Version, (uint32)mesh.Verts.size(), (uint32)mesh.Faces.size());
	for (size_t i = 0; i < mesh.Verts.size(); ++i)
		text += NLMISC::toString("v %u %.9g %.9g %.9g\n", (uint32)i, mesh.Verts[i].x, mesh.Verts[i].y, mesh.Verts[i].z);
	for (size_t i = 0; i < mesh.Faces.size(); ++i)
	{
		const CEditableMesh::SFace &f = mesh.Faces[i];
		text += NLMISC::toString("f %u %u %u %u %u 0x%x %u %u %u\n", (uint32)i, f.V[0], f.V[1], f.V[2], (uint32)f.MaterialId, f.SmoothingGroups,
		    (uint32)(f.VisibleEdges & 1), (uint32)(f.VisibleEdges >> 1 & 1), (uint32)(f.VisibleEdges >> 2 & 1));
	}
	return text;
}

} /* namespace MESHTEXT */

/* end of file */
