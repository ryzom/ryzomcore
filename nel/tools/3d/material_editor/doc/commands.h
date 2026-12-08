/**
 * \file commands.h
 * \brief The undo commands of a document: every change of the model is one of these on the
 * document's QUndoStack. They hold node ids and values, never pointers into the objects of a backend.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The edit functions of CDocument make and push them; a caller may also make one and push it on
 * CDocument::undoStack() itself (the document checks the edit when the function makes it, not when a
 * command is pushed directly).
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

#ifndef NLMTLDOC_COMMANDS_H
#define NLMTLDOC_COMMANDS_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QUndoCommand>

#include <vector>

#include "doc_types.h"
#include "material_node.h"
#include "node_props.h"
#include "param_diff.h"
#include "scene_node.h"

namespace NLMTLDOC {

class CDocument;

/// Command ids (QUndoCommand::id) of the commands that merge.
enum TCommandId
{
	CommandSetParams = 0x4d01,
	CommandSetNodeProps = 0x4d02
};

/// The base of every command of a document.
class CDocumentCommand : public QUndoCommand
{
public:
	CDocumentCommand(CDocument *document, const QString &text, QUndoCommand *parent = nullptr);
	CDocument *document() const { return m_Document; }
	/// A number no other command of the run has: what names a step of a history once the stack may have replaced it
	/// by another (a push after an undo), whose address may be the same.
	quint64 serial() const { return m_Serial; }
	/// The serial of a command of an undo stack; 0 for one that is not a CDocumentCommand (or none).
	static quint64 serialOf(const QUndoCommand *command);

protected:
	// The document's mutators, for the commands
	void applyParams(TNodeId id, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after);
	const CMaterialNode *node(TNodeId id) const;
	CMaterialNode *mutableNode(TNodeId id);
	void insertNode(const CMaterialNode &node, bool topLevel, int topLevelPosition);
	CMaterialNode removeNode(TNodeId id);
	void replaceNode(const CMaterialNode &node);
	void setSubSlots(TNodeId multi, const std::vector<SSubSlot> &subSlots);
	void notifyStructure();
	bool structureChanged(const SStructuralEdit &edit, bool done);
	void applyMetadataStorage(bool inFile);
	void applyAssignments(const std::vector<SMaterialAssignment> &assignments);
	void applyNodeProps(const std::vector<SNodePropChange> &changes, bool forward);
	void applySceneNodeName(TSceneNodeId id, const QString &name, const std::vector<SNodePropChange> &changes, bool forward);

private:
	CDocument *m_Document;
	quint64 m_Serial;
};

/// A step of the parameters of one node: scalar parameters and texmap fields (key, old, new) and whole
/// animation tracks. Redo sets the new values, undo the old ones.
class CParamsCommand : public CDocumentCommand
{
public:
	/// The step from before to after (only what differs is kept; names are not part of it).
	CParamsCommand(CDocument *document, TNodeId node, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after,
	    const QString &text, QUndoCommand *parent = nullptr);

	TNodeId node() const { return m_Node; }
	const SParamsDiff &diff() const { return m_Diff; }
	/// Nothing changes.
	bool empty() const { return m_Diff.Edits.empty() && m_Diff.Tracks.empty(); }

	void redo() override;
	void undo() override;

protected:
	void apply(bool forward);

	TNodeId m_Node;
	SParamsDiff m_Diff;
};

/// Parameter edits of one gesture or one committed value (CDocument::setParam, setParams, setTrack):
/// commands with the same node and the same non-zero interaction id merge; the merged command keeps
/// the first old values and the last new ones, and becomes obsolete (Qt removes it) when they are
/// equal again.
class CSetParamsCommand : public CParamsCommand
{
public:
	CSetParamsCommand(CDocument *document, TNodeId node, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after,
	    int interaction, const QString &text);

	int interaction() const { return m_Interaction; }
	int id() const override;
	bool mergeWith(const QUndoCommand *other) override;

private:
	int m_Interaction;
};

/// A preset, a shader type or a texmap kind: every parameter it sets as one command; never merges.
class CParamMacroCommand : public CParamsCommand
{
public:
	CParamMacroCommand(CDocument *document, TNodeId node, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after,
	    const QString &text);
};

/// The name of a material.
class CRenameCommand : public CDocumentCommand
{
public:
	CRenameCommand(CDocument *document, TNodeId node, const QString &oldName, const QString &newName);
	TNodeId node() const { return m_Node; }
	void redo() override;
	void undo() override;

private:
	void apply(const QString &name);
	TNodeId m_Node;
	QString m_Old, m_New;
};

/// A new sub-material at a position of a Multi/Sub-Object; undo removes it again (the command keeps
/// the node).
class CInsertSubMaterialCommand : public CDocumentCommand
{
public:
	CInsertSubMaterialCommand(CDocument *document, TNodeId multi, int position, const CMaterialNode &child);
	TNodeId child() const { return m_Child.id(); }
	void redo() override;
	void undo() override;

private:
	TNodeId m_Multi;
	int m_Position;
	CMaterialNode m_Child;
	std::vector<SSubSlot> m_Before;
};

/// Removes the sub-material at a position; a node no other place holds leaves the document and the
/// command keeps it for undo.
class CRemoveSubMaterialCommand : public CDocumentCommand
{
public:
	CRemoveSubMaterialCommand(CDocument *document, TNodeId multi, int position);
	void redo() override;
	void undo() override;

private:
	TNodeId m_Multi;
	int m_Position;
	std::vector<SSubSlot> m_Before;
	bool m_NodeRemoved;
	CMaterialNode m_Removed;
};

/// Moves a sub-material from one position to another.
class CMoveSubMaterialCommand : public CDocumentCommand
{
public:
	CMoveSubMaterialCommand(CDocument *document, TNodeId multi, int from, int to);
	void redo() override;
	void undo() override;

private:
	TNodeId m_Multi;
	std::vector<SSubSlot> m_Before, m_After;
};

/// A new top-level material.
class CNewMaterialCommand : public CDocumentCommand
{
public:
	CNewMaterialCommand(CDocument *document, const CMaterialNode &node);
	TNodeId node() const { return m_Node.id(); }
	void redo() override;
	void undo() override;

private:
	CMaterialNode m_Node;
	int m_Position;
};

/// Where an assimp model's NeL data is saved: in the model file or in the sidecar (the save after it
/// moves the data).
class CMetadataStorageCommand : public CDocumentCommand
{
public:
	CMetadataStorageCommand(CDocument *document, bool inFile);
	void redo() override;
	void undo() override;

private:
	bool m_InFile;
};

/// Materials assigned to nodes or primitives (CDocument::assignMaterial): redo sets the new materials, undo
/// the old ones.
class CAssignMaterialCommand : public CDocumentCommand
{
public:
	/// before and after name the same nodes and primitives, in the same order.
	CAssignMaterialCommand(CDocument *document, const std::vector<SMaterialAssignment> &before, const std::vector<SMaterialAssignment> &after,
	    const QString &text);
	const std::vector<SMaterialAssignment> &assignments() const { return m_After; }
	void redo() override;
	void undo() override;

private:
	std::vector<SMaterialAssignment> m_Before, m_After;
};

/// NeL properties of nodes of the scene (CDocument::setNodeProp, resetNodeProp): redo gives every property of the
/// step its new state (a stored value, or not stored), undo the old one. Commands with the same non-zero interaction
/// id merge (a spinner drag): the merged command keeps the first old states and the last new ones, and becomes
/// obsolete when they are equal again.
class CSetNodePropsCommand : public CDocumentCommand
{
public:
	CSetNodePropsCommand(CDocument *document, const std::vector<SNodePropChange> &changes, int interaction, const QString &text);
	const std::vector<SNodePropChange> &changes() const { return m_Changes; }
	int interaction() const { return m_Interaction; }
	int id() const override;
	bool mergeWith(const QUndoCommand *other) override;
	void redo() override;
	void undo() override;

private:
	std::vector<SNodePropChange> m_Changes;
	int m_Interaction;
};

/// The name of a node of the scene (CDocument::renameSceneNode), with the NeL properties of the nodes whose references by
/// name follow it: redo gives the node the new name and the properties their new states, undo the old ones. Never merges.
class CRenameSceneNodeCommand : public CDocumentCommand
{
public:
	CRenameSceneNodeCommand(CDocument *document, TSceneNodeId node, const QString &oldName, const QString &newName,
	    const std::vector<SNodePropChange> &changes, const QString &text);
	TSceneNodeId node() const { return m_Node; }
	const std::vector<SNodePropChange> &changes() const { return m_Changes; }
	void redo() override;
	void undo() override;

private:
	TSceneNodeId m_Node;
	QString m_Old, m_New;
	std::vector<SNodePropChange> m_Changes;
};

/// A Standard material becomes a NeL Material with the parameters of the plan (CDocument::planConvertStandard). The
/// backend of the file is told of the edit before the material changes, each way; the document told it of the first
/// time itself, before it made the command (CDocument::convertStandard). A redo the backend refuses leaves the material as
/// it is (the backend keeps the refusal, CDocument::structureError).
class CConvertStandardCommand : public CDocumentCommand
{
public:
	CConvertStandardCommand(CDocument *document, const CMaterialNode &before, const CMaterialNode &after, const SStructuralEdit &edit);
	void redo() override;
	void undo() override;

private:
	CMaterialNode m_Before, m_After;
	SStructuralEdit m_Edit;
	bool m_Told;
	/// The last redo was refused by the file: the material stayed as it was
	bool m_Refused;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_COMMANDS_H */

/* end of file */
