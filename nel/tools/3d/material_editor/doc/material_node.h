/**
 * \file material_node.h
 * \brief One material of an open model file: a NeL material with its script-level parameters, a
 * material of another class shown read-only, a Multi/Sub-Object with its sub-material slots, or a
 * material the editor cannot read.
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

#ifndef NLMTLDOC_MATERIAL_NODE_H
#define NLMTLDOC_MATERIAL_NODE_H

#include <nel/misc/types_nl.h>

#include <QString>

#include <vector>

#include "doc_types.h"

namespace NLMTLDOC {

enum TNodeKind
{
	/// A NeL Material: params() are its parameters, edited through the document's commands.
	NodeNel,
	/// A material of another class (the exporter's Standard material path, also NeL Materials of
	/// script versions before 14): shown read-only; params() are what its built material determines
	/// (NLMTL::importFromBuiltMaterial), for display. "Convert to NeL Material" is a structural edit.
	NodeStandard,
	/// A Multi/Sub-Object: subSlots() are its sub-materials; it has no parameters of its own.
	NodeMultiSub,
	/// A NeL Material the editor cannot read (a script version without a parameter table): the
	/// exporter builds it as its default material. readOnlyReason() says why.
	NodeUnsupported
};

/// How the material of an assimp model was found (none for .max files).
enum TBinding
{
	/// A .max material: the scene object itself.
	BindingNone,
	/// From the nel_material_script object of the sidecar entry with its name, or of the material's own
	/// NeL data in a glTF model file (the authoring record).
	BindingScript,
	/// From the built nel_* keys of such an entry that has no nel_material_script object (written by
	/// another tool, the .max converter among them): the parameters the built material determines; the
	/// rest has the values of a new material. Saving an edit writes the full record.
	BindingImported,
	/// No NeL data: a new material's parameters, seeded from the importer's conversion of the model's
	/// own material (colours, opacity, two-sided, the diffuse texture). Saving an edit writes its data.
	BindingConverted,
	/// The model's material has no name: a sidecar binds by name, so it cannot be edited until it is
	/// named in the source file.
	BindingUnnamed,
	/// Another material of the model has the same name (ASCII case-insensitive): the model's slots
	/// that use it get that material, and it cannot be edited on its own until it is renamed in the
	/// source file.
	BindingDuplicate
};

/// One sub-material of a Multi/Sub-Object, in the exporter's build order (the compacted list: empty
/// slots and slots that hold no material are left out).
struct SSubSlot
{
	/// The slot in the Multi/Sub-Object, from 0 (the stored order of the file; for an assimp file, or
	/// a new slot, the position).
	sint Slot;
	/// The sub-material.
	TNodeId Child;
	/// The material id the file stores for the slot (the id of the faces in the modelling program,
	/// from 0); -1 when it stores none. The exporter maps the faces by position, not by this id.
	sint MaterialId;
	/// The file stores an on/off switch for the slot, and its state. The exporter builds the
	/// sub-material whether it is on or off.
	bool HasEnable;
	bool Enabled;

	SSubSlot()
	    : Slot(-1)
	    , Child(NoNode)
	    , MaterialId(-1)
	    , HasEnable(false)
	    , Enabled(true)
	{
	}
	SSubSlot(sint slot, TNodeId child)
	    : Slot(slot)
	    , Child(child)
	    , MaterialId(-1)
	    , HasEnable(false)
	    , Enabled(true)
	{
	}
	bool operator==(const SSubSlot &o) const
	{
		return Slot == o.Slot && Child == o.Child && MaterialId == o.MaterialId && HasEnable == o.HasEnable && Enabled == o.Enabled;
	}
	bool operator!=(const SSubSlot &o) const { return !(*this == o); }
};

/**
 * A material node. The document hands out const nodes only: a node changes through the commands of
 * the document's undo stack (commands.h) and nothing else. The setters are for the backends, which
 * build the nodes of a document they load, and for the commands.
 */
class CMaterialNode
{
public:
	CMaterialNode();

	TNodeId id() const { return m_Id; }
	TNodeKind kind() const { return m_Kind; }
	/// The material name as the file stores it.
	const QString &name() const { return m_Name; }
	/// NodeNel: the parameters (their Name is name()). NodeStandard: the parameters its built material
	/// determines, read-only. Other kinds: default parameters, not used.
	const NLMTL::CMaterialParams &params() const { return m_Params; }
	/// Increases on every change of the node (an undo is a change too). For caches of material
	/// samples: a sample made at revision r is current while revision() == r.
	uint32 revision() const { return m_Revision; }
	/// NodeMultiSub: the sub-materials in build order.
	const std::vector<SSubSlot> &subSlots() const { return m_SubSlots; }
	/// NodeMultiSub: the number of sub-materials the Multi/Sub-Object stores (larger than
	/// subSlots().size() when some slots are empty).
	uint32 storedSubCount() const { return m_StoredSubCount; }
	TBinding binding() const { return m_Binding; }
	/// The index of the material in the model file (the assimp material index); -1 for .max files.
	sint sourceIndex() const { return m_SourceIndex; }
	/// Why the node itself cannot be edited (its kind, its binding, a sidecar entry with errors);
	/// empty when it can. CDocument::canEdit adds the reasons of the document.
	const QString &readOnlyReason() const { return m_ReadOnlyReason; }
	/// The problems of the node, by source (load messages first).
	const std::vector<SProblem> &problems() const { return m_Problems; }
	/// The worst severity among problems(), SeverityInfo when there are none.
	TSeverity worstSeverity() const;

	/// Field by field: kind, name, parameters (notes included), sub-material slots and count, binding,
	/// source index and read-only reason. The id, the revision and the problems are not compared.
	/// difference receives the first field that differs.
	bool sameContent(const CMaterialNode &o, QString *difference = nullptr) const;

	// Setters (backends and commands)
	void setId(TNodeId id) { m_Id = id; }
	void setKind(TNodeKind kind) { m_Kind = kind; }
	/// Also the Name of params() for a NeL material.
	void setName(const QString &name);
	void setParams(const NLMTL::CMaterialParams &params) { m_Params = params; }
	NLMTL::CMaterialParams &mutableParams() { return m_Params; }
	void setSubSlots(const std::vector<SSubSlot> &subSlots) { m_SubSlots = subSlots; }
	void setStoredSubCount(uint32 count) { m_StoredSubCount = count; }
	void setBinding(TBinding binding) { m_Binding = binding; }
	void setSourceIndex(sint index) { m_SourceIndex = index; }
	void setReadOnlyReason(const QString &reason) { m_ReadOnlyReason = reason; }
	void bumpRevision() { ++m_Revision; }
	void addProblem(const SProblem &problem) { m_Problems.push_back(problem); }
	/// Replaces the problems of one source.
	void setProblems(TProblemSource source, const std::vector<SProblem> &problems);

private:
	TNodeId m_Id;
	TNodeKind m_Kind;
	QString m_Name;
	NLMTL::CMaterialParams m_Params;
	uint32 m_Revision;
	std::vector<SSubSlot> m_SubSlots;
	uint32 m_StoredSubCount;
	TBinding m_Binding;
	sint m_SourceIndex;
	QString m_ReadOnlyReason;
	std::vector<SProblem> m_Problems;
};

/// Short names for messages and tests ("nel", "standard", "multi_sub", "unsupported"; "none",
/// "script", "imported", "converted", "unnamed", "duplicate").
const char *nodeKindName(TNodeKind kind);
const char *bindingName(TBinding binding);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_MATERIAL_NODE_H */

/* end of file */
