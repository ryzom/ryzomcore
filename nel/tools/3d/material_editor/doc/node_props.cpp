/**
 * \file node_props.cpp
 * \brief The NeL properties of the nodes of an open model file as document data.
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

#include "node_props.h"

#include <QStringList>

using namespace NLSCENEPROPS;

namespace NLMTLDOC {

bool CNodePropValues::stored(TNodeProp prop, CPropValue &value) const
{
	std::map<TNodeProp, CPropValue>::const_iterator it = m_Values.find(prop);
	if (it == m_Values.end())
		return false;
	value = it->second;
	return true;
}

SNodePropState CNodePropValues::state(TNodeProp prop) const
{
	std::map<TNodeProp, CPropValue>::const_iterator it = m_Values.find(prop);
	return it == m_Values.end() ? SNodePropState() : SNodePropState(it->second);
}

void CNodePropValues::setState(TNodeProp prop, const SNodePropState &state)
{
	if (state.Stored)
		m_Values[prop] = state.Value;
	else
		m_Values.erase(prop);
}

std::vector<TNodeProp> CNodePropValues::storedProps() const
{
	std::vector<TNodeProp> props;
	for (std::map<TNodeProp, CPropValue>::const_iterator it = m_Values.begin(); it != m_Values.end(); ++it)
		props.push_back(it->first);
	return props;
}

uint32 nodePropKinds(TSceneNodeKind kind, uint32 exportFlags)
{
	uint32 kinds = 0;
	switch (kind)
	{
	case SceneNodeMesh:
	case SceneNodeShape:
	// (a node that shows an object of another file is given the rows of geometry: what its object is in that file is
	// not known here)
	case SceneNodeXRef:
		kinds = KindGeometry;
		break;
	case SceneNodePatch:
		kinds = KindPatch;
		break;
	case SceneNodeLight:
		kinds = KindLight;
		break;
	case SceneNodeCamera:
		kinds = KindCamera;
		break;
	case SceneNodeHelper:
	case SceneNodePlain:
		kinds = KindHelper;
		break;
	case SceneNodeBone:
		kinds = KindBone;
		break;
	case SceneNodeParticles:
	case SceneNodeNelObject:
		kinds = KindNelObject;
		break;
	case SceneNodeTarget:
	case SceneNodeOther:
		break;
	}
	// the skeleton process takes every node under the root of a skeleton as a bone
	if (exportFlags & ExportSkeleton)
		kinds |= KindBone;
	return kinds;
}

bool nodePropApplies(const SSceneNode &node, TNodeProp prop)
{
	return (nodePropDesc(prop).Kinds & node.PropKinds) != 0;
}

bool lodListReadForShape(const INodePropSource &props, bool namedByLodList)
{
	return !namedByLodList && nodeShapeSwitch(props) == NodeGivesShape;
}

QString lodListUnreadWords(const INodePropSource &props, bool namedByLodList)
{
	if (namedByLodList)
		return "is a LOD itself";
	switch (nodeShapeSwitch(props))
	{
	case NodeFlaggedOff: return "is flagged not to export";
	case NodeAccelerator: return "is a portal or a cluster";
	case NodeCollisionMesh:
	case NodeCollisionMeshExterior: return "is a collision mesh";
	case NodeGivesShape: break;
	}
	return QString();
}

QString nodePropKindWords(const SSceneNode &node)
{
	switch (node.Kind)
	{
	case SceneNodeMesh: return "a mesh";
	case SceneNodePatch: return "a landscape patch";
	case SceneNodeShape: return "a shape";
	case SceneNodeLight: return "a light";
	case SceneNodeCamera: return "a camera";
	case SceneNodeHelper: return "a helper";
	case SceneNodeBone: return "a bone";
	case SceneNodeParticles: return "a particle system";
	case SceneNodeTarget: return "a target";
	case SceneNodeXRef: return "an object of another file";
	case SceneNodeNelObject: return "a NeL object";
	case SceneNodePlain: return "a node without an object";
	default: return "a node of this kind";
	}
}

QString nodePropLabel(TNodeProp prop)
{
	const SNodePropDesc &d = nodePropDesc(prop);
	const QString caption = QString::fromUtf8(d.Caption);
	// the rows of a rollout that share a caption are told apart by their group
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const SNodePropDesc &o = nodePropDesc((TNodeProp)p);
		if ((TNodeProp)p != prop && o.Rollout == d.Rollout && caption == QString::fromUtf8(o.Caption) && d.Group[0])
			return QString("%1 of the %2").arg(caption, QString::fromUtf8(d.Group));
	}
	// a switch named "Enable" says nothing without its group
	if (caption == "Enable" && d.Group[0])
		return QString::fromUtf8(d.Group);
	return caption;
}

QString nodePropValueText(TNodeProp prop, const CPropValue &value)
{
	const SNodePropDesc &d = nodePropDesc(prop);
	switch (value.type())
	{
	case CPropValue::TypeBool:
		return value.asBool() ? QString("on") : QString("off");
	case CPropValue::TypeInt:
		if (d.Type == PropEnum)
		{
			std::vector<std::string> items;
			nodePropItems(prop, items);
			if (value.asInt() >= 0 && (size_t)value.asInt() < items.size())
				return fromUtf8(items[(size_t)value.asInt()]);
		}
		return QString::number(value.asInt());
	case CPropValue::TypeFloat:
		return QString::number((double)value.asFloat(), 'g', 7);
	case CPropValue::TypeString:
		return QString("'%1'").arg(fromUtf8(value.asString()));
	case CPropValue::TypeColor:
		return QString("%1 %2 %3").arg(value.asColor().R).arg(value.asColor().G).arg(value.asColor().B);
	case CPropValue::TypeStringList: {
		QStringList names;
		for (const std::string &name : value.asStringList())
			names << QString("'%1'").arg(fromUtf8(name));
		return names.isEmpty() ? QString("none") : names.join(", ");
	}
	default:
		return QString();
	}
}

bool nodePropNamesFile(TNodeProp prop)
{
	// the instance group and the collision meshes of a group are written under its name
	return prop == InstanceGroup;
}

} /* namespace NLMTLDOC */

/* end of file */
