/**
 * \file node_props.h
 * \brief The NeL properties of the nodes of an open model file as document data: what each node
 * stores of the rows of the property table (NLSCENEPROPS), one change of one property, what is wrong
 * with a property of a node, and which rows the export reads on which node.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef NLMTLDOC_NODE_PROPS_H
#define NLMTLDOC_NODE_PROPS_H

#include <nel/misc/types_nl.h>

#include <QString>

#include <map>
#include <vector>

#include "doc_types.h"
#include "scene_node.h"

#include "../../nel_scene_props/scene_props.h"

namespace NLMTLDOC {

/// Whether a node stores a property, and the value it stores then. A node that stores none exports
/// with the default of the row (NLSCENEPROPS::nodePropDefault).
struct SNodePropState
{
	bool Stored;
	NLSCENEPROPS::CPropValue Value;

	SNodePropState()
	    : Stored(false)
	{
	}
	explicit SNodePropState(const NLSCENEPROPS::CPropValue &value)
	    : Stored(true)
	    , Value(value)
	{
	}
	bool operator==(const SNodePropState &o) const { return Stored == o.Stored && (!Stored || Value == o.Value); }
	bool operator!=(const SNodePropState &o) const { return !(*this == o); }
};

/// What one node stores of the rows of the table, whatever the kind of file: the source the document,
/// the window and the control endpoint read the properties of a node through.
class CNodePropValues : public NLSCENEPROPS::INodePropSource
{
public:
	bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const override;
	SNodePropState state(NLSCENEPROPS::TNodeProp prop) const;
	void setState(NLSCENEPROPS::TNodeProp prop, const SNodePropState &state);
	/// The value the export reads: the stored one, else the default of the row.
	NLSCENEPROPS::CPropValue value(NLSCENEPROPS::TNodeProp prop) const { return NLSCENEPROPS::nodePropValue(*this, prop); }
	/// The rows the node stores, in the order of the table.
	std::vector<NLSCENEPROPS::TNodeProp> storedProps() const;
	bool empty() const { return m_Values.empty(); }
	bool operator==(const CNodePropValues &o) const { return m_Values == o.m_Values; }
	bool operator!=(const CNodePropValues &o) const { return !(*this == o); }

private:
	std::map<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue> m_Values;
};

/// One property of one node, before and after a step of the document.
struct SNodePropChange
{
	TSceneNodeId Node;
	NLSCENEPROPS::TNodeProp Prop;
	SNodePropState Before, After;

	SNodePropChange()
	    : Node(NoSceneNode)
	    , Prop(NLSCENEPROPS::NodePropCount)
	{
	}
};

/// One property of one node, by its place alone.
typedef std::pair<TSceneNodeId, NLSCENEPROPS::TNodeProp> TNodePropRef;

/// What is wrong with a property of a node (a name several nodes have, a name no node has, a LOD list that leads back
/// to its node).
struct SNodePropProblem
{
	NLSCENEPROPS::TNodeProp Prop;
	TSeverity Severity;
	QString Text;
	/// The name of the property it is about, as the node stores it (a name of the LOD list); empty for none.
	QString Name;

	SNodePropProblem()
	    : Prop(NLSCENEPROPS::NodePropCount)
	    , Severity(SeverityError)
	{
	}
	bool operator==(const SNodePropProblem &o) const { return Prop == o.Prop && Severity == o.Severity && Text == o.Text && Name == o.Name; }
};

/// The kinds of node (NLSCENEPROPS::TNodeKinds, a mask) a node of the scene is to the export, by what it is
/// and what the export makes of it: a part of a skeleton is a bone whatever its object is.
uint32 nodePropKinds(TSceneNodeKind kind, uint32 exportFlags);
/// Whether the export reads a row on a node (the kinds of the row against SSceneNode::PropKinds).
bool nodePropApplies(const SSceneNode &node, NLSCENEPROPS::TNodeProp prop);
/// What a node is, for a sentence about a row the export does not read on it ("a light", "a helper").
QString nodePropKindWords(const SSceneNode &node);

/// Whether the shape process reads the LOD list of a node for a shape. It builds the shape of a node with the LOD list
/// of that node alone, so a list is read where its node gives a shape of its own: a node that no LOD list names (a
/// node a LOD list names is a LOD, without a shape of its own, and the nodes of a ring of lists are such) and that its
/// own switches do not keep out of the shapes (flagged not to export, a collision mesh, a portal or a cluster:
/// NLSCENEPROPS::nodeShapeSwitch, the rule of the shape process). The one answer for the document (what a rename says
/// of a LOD, the problems of the LOD lists) and for a backend (what the export makes of a LOD). \a props: what the
/// node stores; \a namedByLodList: a LOD list of the scene names the node.
bool lodListReadForShape(const NLSCENEPROPS::INodePropSource &props, bool namedByLodList);
/// Why no build reads the LOD list of a node (lodListReadForShape is false), for a sentence, after the name of the
/// node: "is a LOD itself", "is flagged not to export", "is a collision mesh", "is a portal or a cluster".
QString lodListUnreadWords(const NLSCENEPROPS::INodePropSource &props, bool namedByLodList);

/// The caption of a row for a sentence and an undo step: the caption of the table, with its group where
/// two rows of a rollout share a caption ("Ambient of the Sun group").
QString nodePropLabel(NLSCENEPROPS::TNodeProp prop);
/// A value in the words of the window ("on", "off", "Portal", "150", "'street'", "255 128 0", "'a', 'b'").
QString nodePropValueText(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value);

/// The properties whose text ends up as the name of a file of the build: a name the export tools refuse is
/// refused at the edit.
bool nodePropNamesFile(NLSCENEPROPS::TNodeProp prop);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_NODE_PROPS_H */

/* end of file */
