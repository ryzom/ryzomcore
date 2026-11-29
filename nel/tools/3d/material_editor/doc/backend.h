/**
 * \file backend.h
 * \brief The interface between a document and the code that reads, builds and writes one kind of
 * model file: .max scenes (backend_max) and the files assimp reads with their materials sidecar
 * (backend_assimp).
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

#ifndef NLMTLDOC_BACKEND_H
#define NLMTLDOC_BACKEND_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <memory>
#include <utility>
#include <vector>

#include "doc_types.h"
#include "material_node.h"

namespace NL3D {
class CAnimation;
class CMaterial;
}

namespace NLPIPELINE {
class CAssetPaths;
}

namespace NLMTLDOC {

class CDocument;

/// What a backend is given to load a file.
struct SLoadContext
{
	/// The model file, absolute, '/' separators.
	QString Path;
	/// The project's graphics folder (no trailing slash) and path rules.
	QString Graphics;
	const NLPIPELINE::CAssetPaths *AssetPaths;
	SDocumentOptions Options;

	SLoadContext()
	    : AssetPaths(nullptr)
	{
	}
};

/// What a backend loaded; the document takes it over.
struct SLoadResult
{
	bool Ok;
	/// Why the load failed.
	QString Error;
	/// Messages about the file (the nodes carry their own).
	std::vector<SProblem> Messages;
	/// Not empty: the document opens read-only for this reason.
	QString ReadOnlyReason;
	/// The sidecar of an assimp file.
	QString SidecarPath;
	/// The nodes, with ids from 1 (CMaterialNode::id); TopLevel in order.
	std::vector<CMaterialNode> Nodes;
	std::vector<TNodeId> TopLevel;
	std::vector<SDocShape> Shapes;
	/// The files the document depends on (the model, the sidecar even when it does not exist yet): the
	/// document compares their stamps before it saves.
	QStringList Files;

	SLoadResult()
	    : Ok(false)
	{
	}
};

/// One rebuilt shape: its index in the document's shapes and its new content.
typedef std::pair<int, SDocShape> TShapeUpdate;

class IBackend
{
public:
	virtual ~IBackend() { }

	virtual TDocumentKind kind() const = 0;
	virtual SBackendCapabilities capabilities() const = 0;

	/// Reads and builds the file. A revert calls it again; it then drops everything an earlier load
	/// held (the node ids start at 1 again).
	virtual bool load(const SLoadContext &context, SLoadResult &result) = 0;

	/// The material of a node that is not built from its parameters (a Standard material as the
	/// exporter builds it, the default material of an unsupported one): false when it is built from its
	/// parameters (a NeL material) or has none.
	virtual bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const
	{
		(void)id;
		(void)material;
		return false;
	}

	/// Refines the generic rebuild flags of a change (genericRebuild) for this backend's build.
	virtual uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
	{
		(void)document;
		(void)change;
		return generic;
	}

	/// Builds the shapes that use the nodes again from the document's current parameters; updates
	/// receives every shape that was built again (a shape that now gives none has a NULL Shape and
	/// its SkipReason). False, with the reason, when nothing could be built.
	virtual bool rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
	    QString &error)
	    = 0;

	/// Writes the document's materials and verifies what was written by reading it back. The document
	/// checked the capabilities, the dirty state and the files on disk before. False, with the reason,
	/// when the write or the verification failed; the files on disk are then the ones from before.
	virtual bool save(const CDocument &document, QString &error) = 0;

	/// After a successful save: the files that were written (the document records their new stamps).
	virtual QStringList writtenFiles() const { return QStringList(); }

	/// The default animation of a shape (SDocShape::HasAnimation) as the game plays it: the tracks the
	/// shape process writes for its node. NULL when it has none; the caller owns it.
	virtual NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const
	{
		(void)document;
		(void)shape;
		return nullptr;
	}
};

/// The backend for a model file by its extension: .max, or one the assimp importer reads. NULL, with
/// the reason, for any other file or when the editor was built without that backend.
std::unique_ptr<IBackend> createBackend(const QString &path, QString *error = nullptr);

/// The kind a file would open as; false for a file that is not a model file.
bool modelFileKind(const QString &path, TDocumentKind &kind);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_H */

/* end of file */
