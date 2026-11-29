/**
 * \file material_node.cpp
 * \brief See material_node.h.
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

#include "material_node.h"

#include "param_diff.h"

namespace NLMTLDOC {

CMaterialNode::CMaterialNode()
    : m_Id(NoNode)
    , m_Kind(NodeNel)
    , m_Revision(0)
    , m_StoredSubCount(0)
    , m_Binding(BindingNone)
    , m_SourceIndex(-1)
{
}

void CMaterialNode::setName(const QString &name)
{
	m_Name = name;
	m_Params.Name = toUtf8(name);
}

TSeverity CMaterialNode::worstSeverity() const
{
	TSeverity worst = SeverityInfo;
	for (size_t i = 0; i < m_Problems.size(); ++i)
		if (m_Problems[i].Severity > worst)
			worst = m_Problems[i].Severity;
	return worst;
}

void CMaterialNode::setProblems(TProblemSource source, const std::vector<SProblem> &problems)
{
	std::vector<SProblem> kept;
	for (size_t i = 0; i < m_Problems.size(); ++i)
		if (m_Problems[i].Source != source)
			kept.push_back(m_Problems[i]);
	for (size_t i = 0; i < problems.size(); ++i)
	{
		SProblem p = problems[i];
		p.Source = source;
		kept.push_back(p);
	}
	m_Problems.swap(kept);
}

bool CMaterialNode::sameContent(const CMaterialNode &o, QString *difference) const
{
	QString what;
	if (m_Kind != o.m_Kind)
		what = QString("kind %1 / %2").arg(nodeKindName(m_Kind), nodeKindName(o.m_Kind));
	else if (m_Name != o.m_Name)
		what = QString("name '%1' / '%2'").arg(m_Name, o.m_Name);
	else if (m_Binding != o.m_Binding)
		what = QString("binding %1 / %2").arg(bindingName(m_Binding), bindingName(o.m_Binding));
	else if (m_SourceIndex != o.m_SourceIndex)
		what = QString("source index %1 / %2").arg(m_SourceIndex).arg(o.m_SourceIndex);
	else if (m_ReadOnlyReason != o.m_ReadOnlyReason)
		what = QString("read-only reason '%1' / '%2'").arg(m_ReadOnlyReason, o.m_ReadOnlyReason);
	else if (m_StoredSubCount != o.m_StoredSubCount)
		what = QString("stored sub-material count %1 / %2").arg(m_StoredSubCount).arg(o.m_StoredSubCount);
	else if (m_SubSlots != o.m_SubSlots)
		what = "sub-material slots";
	else if (m_Params.Kind != o.m_Params.Kind || m_Params.Version != o.m_Params.Version)
		what = QString("parameter kind or script version (%1 / %2)").arg(m_Params.Version).arg(o.m_Params.Version);
	else if (!(m_Params.Notes == o.m_Params.Notes))
		what = "parameter notes";
	else if (m_Params != o.m_Params)
	{
		SParamsDiff diff = diffParams(m_Params, o.m_Params);
		if (!diff.Edits.empty())
		{
			const SParamEdit &e = diff.Edits[0];
			std::string name = NLMTL::paramInfo(e.Key.Param).Name;
			if (e.Key.isTexField())
				name += "." + NLMTL::texFieldInfo(e.Key.Field).Name;
			what = QString("%1 %2 / %3").arg(fromUtf8(name), fromUtf8(e.Old.toString()), fromUtf8(e.New.toString()));
		}
		else if (!diff.Tracks.empty())
		{
			what = QString("track %1 of slot %2").arg((int)diff.Tracks[0].Track.Coord).arg(diff.Tracks[0].Track.Slot + 1);
		}
		else
		{
			what = "parameters";
		}
	}
	if (what.isEmpty())
		return true;
	if (difference)
		*difference = QString("material %1 '%2': %3").arg(m_Id).arg(m_Name, what);
	return false;
}

const char *nodeKindName(TNodeKind kind)
{
	switch (kind)
	{
	case NodeNel:
		return "nel";
	case NodeStandard:
		return "standard";
	case NodeMultiSub:
		return "multi_sub";
	case NodeUnsupported:
		return "unsupported";
	}
	return "?";
}

const char *bindingName(TBinding binding)
{
	switch (binding)
	{
	case BindingNone:
		return "none";
	case BindingScript:
		return "script";
	case BindingImported:
		return "imported";
	case BindingConverted:
		return "converted";
	case BindingUnnamed:
		return "unnamed";
	case BindingDuplicate:
		return "duplicate";
	}
	return "?";
}

} /* namespace NLMTLDOC */

/* end of file */
