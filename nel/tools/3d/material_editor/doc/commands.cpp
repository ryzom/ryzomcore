/**
 * \file commands.cpp
 * \brief See commands.h.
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

#include "commands.h"

#include <nel/misc/debug.h>

#include <atomic>

#include "document.h"

using namespace NLMTL;

namespace NLMTLDOC {

// ---------------------------------------------------------------------------------------------
// CDocumentCommand

namespace {

std::atomic<quint64> s_NextSerial(1);

} // namespace

CDocumentCommand::CDocumentCommand(CDocument *document, const QString &text, QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_Document(document)
    , m_Serial(s_NextSerial++)
{
}

quint64 CDocumentCommand::serialOf(const QUndoCommand *command)
{
	const CDocumentCommand *ours = dynamic_cast<const CDocumentCommand *>(command);
	return ours ? ours->serial() : 0;
}

void CDocumentCommand::applyParams(TNodeId id, const CMaterialParams &before, const CMaterialParams &after)
{
	m_Document->applyEdit(id, before, after);
}

const CMaterialNode *CDocumentCommand::node(TNodeId id) const
{
	return m_Document->node(id);
}

CMaterialNode *CDocumentCommand::mutableNode(TNodeId id)
{
	return m_Document->mutableNode(id);
}

void CDocumentCommand::insertNode(const CMaterialNode &node, bool topLevel, int topLevelPosition)
{
	m_Document->insertNode(node, topLevel, topLevelPosition);
}

CMaterialNode CDocumentCommand::removeNode(TNodeId id)
{
	return m_Document->removeNode(id);
}

void CDocumentCommand::replaceNode(const CMaterialNode &node)
{
	m_Document->replaceNode(node);
}

void CDocumentCommand::setSubSlots(TNodeId multi, const std::vector<SSubSlot> &subSlots)
{
	m_Document->setSubSlots(multi, subSlots);
}

void CDocumentCommand::notifyStructure()
{
	m_Document->notifyStructure();
}

bool CDocumentCommand::structureChanged(const SStructuralEdit &edit, bool done)
{
	return m_Document->backendStructureChanged(edit, done);
}

void CDocumentCommand::applyMetadataStorage(bool inFile)
{
	m_Document->applyMetadataStorage(inFile);
}

void CDocumentCommand::applyAssignments(const std::vector<SMaterialAssignment> &assignments)
{
	m_Document->applyAssignments(assignments);
}

void CDocumentCommand::applyNodeProps(const std::vector<SNodePropChange> &changes, bool forward)
{
	m_Document->applyNodeProps(changes, forward);
}

void CDocumentCommand::applySceneNodeName(TSceneNodeId id, const QString &name, const std::vector<SNodePropChange> &changes, bool forward)
{
	m_Document->applySceneNodeName(id, name, changes, forward);
}

// ---------------------------------------------------------------------------------------------
// Parameters

CParamsCommand::CParamsCommand(CDocument *document, TNodeId node, const CMaterialParams &before, const CMaterialParams &after,
    const QString &text, QUndoCommand *parent)
    : CDocumentCommand(document, text, parent)
    , m_Node(node)
    , m_Diff(diffParams(before, after))
{
	// Names are CRenameCommand's
	m_Diff.NameChanged = false;
	m_Diff.OldName.clear();
	m_Diff.NewName.clear();
}

void CParamsCommand::apply(bool forward)
{
	const CMaterialNode *n = CDocumentCommand::node(m_Node);
	nlassert(n);
	CMaterialParams after = n->params();
	std::string error;
	bool applied = applyDiff(after, m_Diff, forward, &error);
	nlassert(applied);
	(void)applied;
	applyParams(m_Node, n->params(), after);
}

void CParamsCommand::redo()
{
	apply(true);
}

void CParamsCommand::undo()
{
	apply(false);
}

CSetParamsCommand::CSetParamsCommand(CDocument *document, TNodeId node, const CMaterialParams &before, const CMaterialParams &after,
    int interaction, const QString &text)
    : CParamsCommand(document, node, before, after, text)
    , m_Interaction(interaction)
{
}

int CSetParamsCommand::id() const
{
	return m_Interaction != 0 ? CommandSetParams : -1;
}

bool CSetParamsCommand::mergeWith(const QUndoCommand *other)
{
	const CSetParamsCommand *o = dynamic_cast<const CSetParamsCommand *>(other);
	if (!o || o->m_Interaction != m_Interaction || m_Interaction == 0 || o->m_Node != m_Node)
		return false;
	// The first old value of every key, the last new one
	for (size_t i = 0; i < o->m_Diff.Edits.size(); ++i)
	{
		const SParamEdit &e = o->m_Diff.Edits[i];
		bool found = false;
		for (size_t k = 0; k < m_Diff.Edits.size(); ++k)
		{
			if (m_Diff.Edits[k].Key == e.Key)
			{
				m_Diff.Edits[k].New = e.New;
				found = true;
				break;
			}
		}
		if (!found)
			m_Diff.Edits.push_back(e);
	}
	for (size_t i = 0; i < o->m_Diff.Tracks.size(); ++i)
	{
		const STrackEdit &t = o->m_Diff.Tracks[i];
		bool found = false;
		for (size_t k = 0; k < m_Diff.Tracks.size(); ++k)
		{
			if (m_Diff.Tracks[k].Track == t.Track)
			{
				m_Diff.Tracks[k].New = t.New;
				found = true;
				break;
			}
		}
		if (!found)
			m_Diff.Tracks.push_back(t);
	}
	// What went back to its first value is no step any more
	std::vector<SParamEdit> edits;
	for (size_t k = 0; k < m_Diff.Edits.size(); ++k)
		if (m_Diff.Edits[k].Old != m_Diff.Edits[k].New)
			edits.push_back(m_Diff.Edits[k]);
	m_Diff.Edits.swap(edits);
	std::vector<STrackEdit> tracks;
	for (size_t k = 0; k < m_Diff.Tracks.size(); ++k)
		if (m_Diff.Tracks[k].Old != m_Diff.Tracks[k].New)
			tracks.push_back(m_Diff.Tracks[k]);
	m_Diff.Tracks.swap(tracks);
	if (empty())
		setObsolete(true);
	return true;
}

CParamMacroCommand::CParamMacroCommand(CDocument *document, TNodeId node, const CMaterialParams &before, const CMaterialParams &after,
    const QString &text)
    : CParamsCommand(document, node, before, after, text)
{
}

// ---------------------------------------------------------------------------------------------
// Name

CRenameCommand::CRenameCommand(CDocument *document, TNodeId node, const QString &oldName, const QString &newName)
    : CDocumentCommand(document, QString("Rename '%1' to '%2'").arg(oldName, newName))
    , m_Node(node)
    , m_Old(oldName)
    , m_New(newName)
{
}

void CRenameCommand::apply(const QString &name)
{
	const CMaterialNode *n = CDocumentCommand::node(m_Node);
	nlassert(n);
	if (n->kind() == NodeNel)
	{
		CMaterialParams after = n->params();
		after.Name = toUtf8(name);
		applyParams(m_Node, n->params(), after);
	}
	else
	{
		CMaterialNode changed = *n;
		changed.setName(name);
		replaceNode(changed);
	}
}

void CRenameCommand::redo()
{
	apply(m_New);
}

void CRenameCommand::undo()
{
	apply(m_Old);
}

// ---------------------------------------------------------------------------------------------
// Structure

CInsertSubMaterialCommand::CInsertSubMaterialCommand(CDocument *document, TNodeId multi, int position, const CMaterialNode &child)
    : CDocumentCommand(document, QString("Add sub-material '%1'").arg(child.name()))
    , m_Multi(multi)
    , m_Position(position)
    , m_Child(child)
{
	const CMaterialNode *n = node(multi);
	nlassert(n);
	m_Before = n->subSlots();
	if (m_Position < 0 || m_Position > (int)m_Before.size())
		m_Position = (int)m_Before.size();
}

void CInsertSubMaterialCommand::redo()
{
	insertNode(m_Child, false, -1);
	std::vector<SSubSlot> after = m_Before;
	// A new slot after the last stored one
	sint slot = 0;
	for (size_t i = 0; i < after.size(); ++i)
		if (after[i].Slot >= slot)
			slot = after[i].Slot + 1;
	after.insert(after.begin() + m_Position, SSubSlot(slot, m_Child.id()));
	setSubSlots(m_Multi, after);
	notifyStructure();
}

void CInsertSubMaterialCommand::undo()
{
	setSubSlots(m_Multi, m_Before);
	m_Child = removeNode(m_Child.id());
	notifyStructure();
}

CRemoveSubMaterialCommand::CRemoveSubMaterialCommand(CDocument *document, TNodeId multi, int position)
    : CDocumentCommand(document, QString("Remove sub-material %1").arg(position + 1))
    , m_Multi(multi)
    , m_Position(position)
    , m_NodeRemoved(false)
{
	const CMaterialNode *n = node(multi);
	nlassert(n);
	m_Before = n->subSlots();
	nlassert(position >= 0 && position < (int)m_Before.size());
}

void CRemoveSubMaterialCommand::redo()
{
	std::vector<SSubSlot> after = m_Before;
	const TNodeId child = after[m_Position].Child;
	after.erase(after.begin() + m_Position);
	setSubSlots(m_Multi, after);
	// Held elsewhere (another slot, another Multi/Sub-Object, the top level)?
	bool held = false;
	std::vector<TNodeId> parents = document()->parents(child);
	held = !parents.empty();
	const std::vector<TNodeId> &top = document()->topLevel();
	for (size_t i = 0; i < top.size() && !held; ++i)
		held = top[i] == child;
	m_NodeRemoved = !held;
	if (m_NodeRemoved)
		m_Removed = removeNode(child);
	notifyStructure();
}

void CRemoveSubMaterialCommand::undo()
{
	if (m_NodeRemoved)
		insertNode(m_Removed, false, -1);
	setSubSlots(m_Multi, m_Before);
	notifyStructure();
}

CMoveSubMaterialCommand::CMoveSubMaterialCommand(CDocument *document, TNodeId multi, int from, int to)
    : CDocumentCommand(document, QString("Move sub-material %1 to %2").arg(from + 1).arg(to + 1))
    , m_Multi(multi)
{
	const CMaterialNode *n = node(multi);
	nlassert(n);
	m_Before = n->subSlots();
	nlassert(from >= 0 && from < (int)m_Before.size() && to >= 0 && to < (int)m_Before.size());
	// The slot numbers stay in place, the materials move
	m_After = m_Before;
	std::vector<TNodeId> children;
	for (size_t i = 0; i < m_Before.size(); ++i)
		children.push_back(m_Before[i].Child);
	TNodeId moved = children[from];
	children.erase(children.begin() + from);
	children.insert(children.begin() + to, moved);
	for (size_t i = 0; i < m_After.size(); ++i)
		m_After[i].Child = children[i];
}

void CMoveSubMaterialCommand::redo()
{
	setSubSlots(m_Multi, m_After);
	notifyStructure();
}

void CMoveSubMaterialCommand::undo()
{
	setSubSlots(m_Multi, m_Before);
	notifyStructure();
}

CNewMaterialCommand::CNewMaterialCommand(CDocument *document, const CMaterialNode &node)
    : CDocumentCommand(document, QString("New material '%1'").arg(node.name()))
    , m_Node(node)
    , m_Position((int)document->topLevel().size())
{
}

void CNewMaterialCommand::redo()
{
	insertNode(m_Node, true, m_Position);
	notifyStructure();
}

void CNewMaterialCommand::undo()
{
	m_Node = removeNode(m_Node.id());
	notifyStructure();
}

CAssignMaterialCommand::CAssignMaterialCommand(CDocument *document, const std::vector<SMaterialAssignment> &before,
    const std::vector<SMaterialAssignment> &after, const QString &text)
    : CDocumentCommand(document, text)
    , m_Before(before)
    , m_After(after)
{
}

void CAssignMaterialCommand::redo()
{
	applyAssignments(m_After);
}

void CAssignMaterialCommand::undo()
{
	applyAssignments(m_Before);
}

// ---------------------------------------------------------------------------------------------

CConvertStandardCommand::CConvertStandardCommand(CDocument *document, const CMaterialNode &before, const CMaterialNode &after, const SStructuralEdit &edit)
    : CDocumentCommand(document, QString("Convert '%1' to a NeL Material").arg(before.name()))
    , m_Before(before)
    , m_After(after)
    , m_Edit(edit)
    , m_Told(true)
    , m_Refused(false)
{
}

void CConvertStandardCommand::redo()
{
	// the file first, then the material: what is asked of the material while it changes is answered for the file as it is then.
	// A redo the file does not take leaves the material as it is: the backend keeps the refusal, and the document takes no
	// further edit (CDocument::structureError)
	m_Refused = false;
	if (!m_Told)
	{
		SStructuralEdit again = m_Edit;
		again.Again = true;
		m_Refused = !structureChanged(again, true);
	}
	m_Told = false;
	if (m_Refused)
		return;
	replaceNode(m_After);
	notifyStructure();
}

void CConvertStandardCommand::undo()
{
	// (a redo the file did not take made nothing to take back)
	if (m_Refused)
		return;
	structureChanged(m_Edit, false);
	replaceNode(m_Before);
	notifyStructure();
}

CMetadataStorageCommand::CMetadataStorageCommand(CDocument *document, bool inFile)
    : CDocumentCommand(document, inFile ? QString("NeL data in the model file") : QString("NeL data in the sidecar"))
    , m_InFile(inFile)
{
}

void CMetadataStorageCommand::redo()
{
	applyMetadataStorage(m_InFile);
}

void CMetadataStorageCommand::undo()
{
	applyMetadataStorage(!m_InFile);
}

// ---------------------------------------------------------------------------------------------
// Node properties

CSetNodePropsCommand::CSetNodePropsCommand(CDocument *document, const std::vector<SNodePropChange> &changes, int interaction, const QString &text)
    : CDocumentCommand(document, text)
    , m_Changes(changes)
    , m_Interaction(interaction)
{
}

int CSetNodePropsCommand::id() const
{
	return m_Interaction != 0 ? CommandSetNodeProps : -1;
}

bool CSetNodePropsCommand::mergeWith(const QUndoCommand *other)
{
	const CSetNodePropsCommand *o = dynamic_cast<const CSetNodePropsCommand *>(other);
	if (!o || o->m_Interaction != m_Interaction || m_Interaction == 0)
		return false;
	// the first old state of every property of every node, the last new one
	for (const SNodePropChange &c : o->m_Changes)
	{
		bool found = false;
		for (SNodePropChange &mine : m_Changes)
		{
			if (mine.Node == c.Node && mine.Prop == c.Prop)
			{
				mine.After = c.After;
				found = true;
				break;
			}
		}
		if (!found)
			m_Changes.push_back(c);
	}
	// what went back to its first state is no step any more
	std::vector<SNodePropChange> kept;
	for (const SNodePropChange &c : m_Changes)
		if (c.Before != c.After)
			kept.push_back(c);
	m_Changes.swap(kept);
	setText(o->text());
	if (m_Changes.empty())
		setObsolete(true);
	return true;
}

void CSetNodePropsCommand::redo()
{
	applyNodeProps(m_Changes, true);
}

void CSetNodePropsCommand::undo()
{
	applyNodeProps(m_Changes, false);
}

CRenameSceneNodeCommand::CRenameSceneNodeCommand(CDocument *document, TSceneNodeId node, const QString &oldName, const QString &newName,
    const std::vector<SNodePropChange> &changes, const QString &text)
    : CDocumentCommand(document, text)
    , m_Node(node)
    , m_Old(oldName)
    , m_New(newName)
    , m_Changes(changes)
{
}

void CRenameSceneNodeCommand::redo()
{
	applySceneNodeName(m_Node, m_New, m_Changes, true);
}

void CRenameSceneNodeCommand::undo()
{
	applySceneNodeName(m_Node, m_Old, m_Changes, false);
}

} /* namespace NLMTLDOC */

/* end of file */
