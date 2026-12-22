/**
 * \file main.cpp
 * \brief pipeline_max_node_mesh: gives a node of a .max file a mesh in place of its object
 *
 *   pipeline_max_node_mesh get <file.max> <node name>
 *   pipeline_max_node_mesh set <file.max> <out.max> <node name> <mesh.txt>
 *
 * set replaces the object of the node, with the modifiers on it, by an Editable Mesh that holds the mesh of the text file
 * (mesh_text.h describes the form), in the object space of the node, and writes the scene to another file. The node keeps
 * its name, transform, object offset, material, layer, flags and application data. Everything else in the file is byte for
 * byte what a save of the file by a tool writes: the one reference of the node differs, and two objects are added
 * (pipeline_max/node_mesh.h says which, what becomes of the old object, and what is refused). A repair for a node whose
 * object no longer gives the mesh it was made for, such as a compound object the modelling program computes in another way
 * today, when the mesh is known from elsewhere: a collision mesh, an export, another file.
 *
 * get writes the mesh of a node whose object is an Editable Mesh without modifiers to the standard output, in the same
 * form: to see what a file holds, or to start a mesh from one. Map channels, the selection and the hidden state of faces
 * are not in the form; a comment names the map channels left out.
 *
 * Exit code 0 when it was done, 1 when the file, the node or the mesh was refused (the error line says why, nothing is
 * written), 2 for a wrong command line.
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

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/cmd_args.h>
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/max_document.h"
#include "../pipeline_max/node_mesh.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/storage/geom_buffers.h"
#include "../pipeline_max/update1/editable_mesh.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "mesh_text.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace PIPELINE::MAX::UPDATE1;

namespace {

const char *const s_Tool = "pipeline_max_node_mesh";

void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_node_mesh get <file.max> <node name>\n"
	           "       pipeline_max_node_mesh set <file.max> <out.max> <node name> <mesh.txt>\n"
	           "       pipeline_max_node_mesh --help\n"
	           "  get: writes the mesh of a node whose object is an Editable Mesh without modifiers\n"
	           "  set: gives the node the mesh of the text file, as an Editable Mesh, in place of its object and\n"
	           "       the modifiers on it, and writes the scene to <out.max>\n"
	           "  The mesh as text, a line each, '#' starts a comment:\n"
	           "       node_mesh 1 <vertices> <faces>\n"
	           "       v <index> <x> <y> <z>\n"
	           "       f <index> <v0> <v1> <v2> <material id> <smoothing groups> <edge 0-1> <edge 1-2> <edge 2-0>\n"
	           "  Coordinates are in the object space of the node; the material id is the stored one (the modelling\n"
	           "  program shows one more); an edge is 1 when visible.\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(false));
}

std::string nameOf(const CNodeImpl &node)
{
	return ucstring(node.userName()).toUtf8();
}

/// The one node of the name. NULL with why.
CNodeImpl *findNode(CScene &scene, const std::string &name, std::string &why)
{
	CNodeImpl *node = NULL;
	uint found = 0;
	std::string otherCase;
	const CSceneClassContainer *container = scene.container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (!n) continue;
		const std::string its = nameOf(*n);
		if (its == name)
		{
			node = n;
			++found;
		}
		else if (NLMISC::toLowerAscii(its) == NLMISC::toLowerAscii(name))
			otherCase = its;
	}
	if (found == 1) return node;
	if (found)
		why = NLMISC::toString("%u nodes are named '%s', and one is needed: rename the others in the modelling program", found, name.c_str());
	else
		why = "no node is named '" + name + "'" + (otherCase.empty() ? std::string(": give the name as the scene has it") : " (there is a '" + otherCase + "')");
	return NULL;
}

int refused(const std::string &file, const std::string &why)
{
	fprintf(stderr, "ERROR: %s: %s\n", file.c_str(), why.c_str());
	return TOOLARGS::ExitError;
}

int getMesh(CMaxDocument &document, const std::string &name)
{
	std::string why;
	const CNodeImpl *node = findNode(*document.scene(), name, why);
	if (!node) return refused(document.path(), why);
	const CSceneClass *object = node->getReference(1);
	const CEditableMesh *editable = dynamic_cast<const CEditableMesh *>(object);
	if (!editable)
	{
		const std::string is = object ? "of the class " + ucstring(object->classDesc()->displayName()).toUtf8() : std::string("none");
		return refused(document.path(), "the object of the node '" + name + "' is " + is + ": the mesh of an Editable Mesh without modifiers is written");
	}
	CEditableMesh::SMesh mesh;
	if (!editable->mesh(mesh, why)) return refused(document.path(), "the node '" + name + "': " + why);
	std::vector<STORAGE::CGeomBuffers::CMapChannelView> channels;
	editable->geomBuffers()->mapChannels(channels);
	if (!channels.empty())
	{
		std::string list;
		for (size_t i = 0; i < channels.size(); ++i)
			list += NLMISC::toString(" %d", channels[i].Channel);
		printf("# without the map channels of the object:%s\n", list.c_str());
	}
	const std::string text = MESHTEXT::write(mesh);
	return fwrite(text.data(), 1, text.size(), stdout) == text.size() ? TOOLARGS::ExitOk : TOOLARGS::ExitError;
}

int setMesh(CMaxDocument &document, const std::string &target, const std::string &name, const std::string &meshFile)
{
	std::string why;
	std::vector<uint8> bytes;
	CEditableMesh::SMesh mesh;
	if (!readFileBytes(meshFile, bytes, why)) return refused(meshFile, why);
	if (!MESHTEXT::read(std::string(bytes.begin(), bytes.end()), mesh, why)) return refused(meshFile, why);
	CNodeImpl *node = findNode(*document.scene(), name, why);
	if (!node) return refused(document.path(), why);
	SNodeMeshEdit made;
	if (!setNodeMesh(document.scene(), document.classDirectory(), node, mesh, made, why))
		return refused(document.path(), "the node '" + name + "' is not given the mesh: " + why);
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	if (!document.saveCopy(target, why, options)) return refused(target, why);

	std::string was = made.Object;
	for (size_t i = 0; i < made.Modifiers.size(); ++i)
		was += (i ? ", " : " under ") + made.Modifiers[i];
	printf("%s: an Editable Mesh of %u vertices and %u faces (object %u, its controller %u) in place of: %s\n", name.c_str(), (uint32)mesh.Verts.size(),
	    (uint32)mesh.Faces.size(), made.MeshIndex, made.ControllerIndex, was.c_str());
	std::string unused;
	for (size_t i = 0; i < made.Unused.size(); ++i)
		unused += NLMISC::toString(" %u", made.Unused[i]);
	printf("%u objects are used by nothing any more, and stay in the file as they are (the modelling program does not write them again):%s\n",
	    (uint32)made.Unused.size(), unused.c_str());
	return TOOLARGS::ExitOk;
}

} /* anonymous namespace */

int main(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: a node name can hold any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	if (argc < 2)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	const std::string command = argv[1];
	if (TOOLARGS::isHelp(command))
	{
		usage(stdout);
		return TOOLARGS::ExitOk;
	}
	if (TOOLARGS::refused(s_Tool, command, NULL)) return TOOLARGS::ExitUsage;
	const bool set = command == "set";
	if (!set && command != "get")
	{
		fprintf(stderr, "ERROR: unknown command '%s' (%s --help lists what it takes)\n", command.c_str(), s_Tool);
		return TOOLARGS::ExitUsage;
	}
	const int count = set ? 6 : 4;
	// the files: an option there is none (a node may have any name)
	for (int i = 2; i < argc && i < (set ? 4 : 3); ++i)
		if (TOOLARGS::refused(s_Tool, argv[i], NULL)) return TOOLARGS::ExitUsage;
	if (argc > count)
	{
		TOOLARGS::sayUnexpected(s_Tool, argv[count]);
		return TOOLARGS::ExitUsage;
	}
	if (argc < count)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	const std::string source = argv[2];
	if (set && CMaxDocument::samePath(source, argv[3]))
	{
		fprintf(stderr, "ERROR: the edit is written to another file than '%s': name one\n", source.c_str());
		return TOOLARGS::ExitUsage;
	}
	CMaxDocument document;
	std::string err;
	if (!document.load(source, err, true)) return refused(source, err);
	return set ? setMesh(document, argv[3], argv[4], argv[5]) : getMesh(document, argv[3]);
}

/* end of file */
