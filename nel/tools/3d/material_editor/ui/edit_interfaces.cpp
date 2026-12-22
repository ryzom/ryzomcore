/**
 * \file edit_interfaces.cpp
 * \brief What the panels and the view of the NeL Material Editor need from an open model.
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

#include <QAtomicInteger>
#include <QRegularExpression>
#include <QUndoStack>

#include "ui/edit_interfaces.h"
#include "ui/note_list.h"

#include "doc/param_diff.h"

quint64 SInteraction::newId()
{
	static QAtomicInteger<quint64> s_Next(0);
	return ++s_Next;
}

QString SNote::line() const
{
	QString line = Label.isEmpty() ? Text : Label;
	return line.replace('\n', ' ');
}

QString SNote::full() const
{
	const QString &text = Text.isEmpty() ? Label : Text;
	return Detail.isEmpty() ? text : text + "\n" + Detail;
}

NLMTL::CEnableState IMaterialEditTarget::enableState() const
{
	if (!readOnlyReason().isEmpty())
	{
		// nothing takes edits; what is shown stays as the parameters say
		NLMTL::CEnableState state = NLMTL::enableState(params());
		for (uint i = 0; i < (uint)NLMTL::ParamCount; ++i)
			state.Enabled[i] = false;
		state.AlphaPresets = false;
		state.StagePresets = false;
		state.VertexProgram = false;
		return state;
	}
	NLMTL::CEnableState state = NLMTL::enableState(params());
	// the maps of a Standard material are none of the script's texture slots: its rules for those (a slot that is
	// off greys its texture, a shader without the stage hides the slot) are not about them
	if (isStandardInPlace())
	{
		for (uint slot = 0; slot < 2; ++slot)
		{
			for (NLMTL::TParamId id : { NLMTL::enableSlotParam(slot), NLMTL::textureParam(slot) })
			{
				state.Enabled[id] = true;
				state.Visible[id] = true;
			}
		}
	}
	// the presets and the vertex program are the NeL Material's
	if (params().Kind != NLMTL::MaterialNel)
	{
		state.AlphaPresets = false;
		state.StagePresets = false;
		state.VertexProgram = false;
	}
	return state;
}

bool IMaterialEditTarget::canEditParam(const NLMTL::CParamKey &key, QString &reason) const
{
	Q_UNUSED(key);
	Q_UNUSED(reason);
	return true;
}

QString IMaterialEditTarget::placementNote(uint slot) const
{
	return QString::fromStdString(NLMTLDOC::placementNote(params(), slot));
}

uint32 IEditorScene::nodeShowCategories(quint32 node) const
{
	return viewNodes(node, true).isEmpty() ? 0 : showBit(ShowExported);
}

QVector<TMaterialId> IMaterialList::allMaterials() const
{
	QVector<TMaterialId> all;
	for (TMaterialId id : topLevel())
	{
		if (!all.contains(id))
			all.append(id);
		for (const SSubMaterialSlot &slot : subMaterials(id))
		{
			if (slot.Material != 0 && !all.contains(slot.Material))
				all.append(slot.Material);
		}
	}
	return all;
}

bool IMaterialList::isOnNode(TMaterialId id) const
{
	return topLevel().contains(id);
}

bool IMaterialList::isMultiSub(TMaterialId id) const
{
	SMaterialEntry found;
	return entry(id, found) && found.Kind == SMaterialEntry::KindMultiSub;
}

bool IMaterialList::sampleMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	return previewMaterial(id, material, error);
}

bool IMaterialList::previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	Q_UNUSED(id);
	Q_UNUSED(material);
	error = QStringLiteral("This model gives no lightmapped material.");
	return false;
}

bool IMaterialEditTarget::canConvertToNel(QString &reason) const
{
	reason = QStringLiteral("A Standard material cannot be converted here.");
	return false;
}

void IMaterialEditTarget::requestConvertToNel()
{
}

bool IMaterialEditTarget::isStandardMaterial() const
{
	return false;
}

QStringList IMaterialEditTarget::convertConsequences() const
{
	return QStringList();
}

bool IMaterialEditTarget::isStandardInPlace(QString *exportText, QString *exportLabel) const
{
	Q_UNUSED(exportText);
	Q_UNUSED(exportLabel);
	return false;
}

bool IMaterialEditTarget::paramRange(const NLMTL::CParamKey &key, float &minimum, float &maximum) const
{
	Q_UNUSED(key);
	Q_UNUSED(minimum);
	Q_UNUSED(maximum);
	return false;
}

bool IMaterialEditTarget::canRename(QString &reason) const
{
	reason = QStringLiteral("This material cannot be renamed here.");
	return false;
}

void IMaterialEditTarget::requestRename(const QString &name)
{
	Q_UNUSED(name);
	QString reason;
	canRename(reason);
	emit editRefused(reason);
}

QString SMaterialEntry::kindName(TKind kind)
{
	switch (kind)
	{
	case KindStandard:
		return QStringLiteral("Standard");
	case KindMultiSub:
		return QStringLiteral("Multi/Sub-Object");
	default:
		return QStringLiteral("NeL Material");
	}
}

QString SLoadMessage::subject() const
{
	if (Material != 0)
		return QString("Material '%1'").arg(MaterialName);
	if (!Node.isEmpty())
		return QString("Node '%1'").arg(Node);
	return QStringLiteral("Scene");
}

QString SLoadMessage::words() const
{
	QString text = Label;
	if (text.isEmpty())
	{
		// (what it is about stands before a colon in many of them, and what is wrong after it)
		text = Text;
		static const QRegularExpression about("^(?:Node|The node|Material) '[^']*': ");
		text.remove(about);
		text = shortReason(text);
	}
	if ((Material == 0 && Node.isEmpty()) || text.contains("'" + (Material != 0 ? MaterialName : Node) + "'"))
		return text.left(1).toUpper() + text.mid(1);
	return subject() + ": " + text;
}

bool IEditorDocument::isDirty() const
{
	QUndoStack *stack = const_cast<IEditorDocument *>(this)->undoStack();
	return stack && !stack->isClean();
}

NL3D::CAnimation *IEditorDocument::buildNodeAnimation(quint32 node) const
{
	Q_UNUSED(node);
	return nullptr;
}
