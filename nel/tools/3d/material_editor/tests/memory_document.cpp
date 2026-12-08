/**
 * \file memory_document.cpp
 * \brief Documents held in memory: the implementation of the editing interfaces that the tests and
 * the --script mode use, and that the editor runs on while no loader is connected.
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

#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <QUndoCommand>
#include <QUndoStack>

#include "memory_document.h"
#include "viewport/test_sphere.h"

#include "nel_material/material_build.h"

#include <nel/misc/file.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>

#include <algorithm>

namespace {

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

/// One undo step of a memory document: values set on one material. The steps of one interaction
/// merge; a step that ends where it started is dropped.
class CMemoryCommand : public QUndoCommand
{
public:
	CMemoryCommand(CMemoryDocument *document, TMaterialId material, const QString &text, const QVector<CMemoryDocument::SChange> &changes,
	    quint64 interaction)
	    : QUndoCommand(text)
	    , m_Document(document)
	    , m_Material(material)
	    , m_Changes(changes)
	    , m_Interaction(interaction)
	{
		updateObsolete();
	}

	int id() const override { return 0x4D45; }

	void redo() override { m_Document->applyChanges(m_Material, m_Changes, true); }
	void undo() override { m_Document->applyChanges(m_Material, m_Changes, false); }

	bool mergeWith(const QUndoCommand *other) override
	{
		const CMemoryCommand *next = static_cast<const CMemoryCommand *>(other);
		if (m_Interaction == 0 || next->m_Interaction != m_Interaction || next->m_Material != m_Material)
			return false;
		for (const CMemoryDocument::SChange &change : next->m_Changes)
		{
			bool found = false;
			for (CMemoryDocument::SChange &mine : m_Changes)
			{
				if (mine.Key == change.Key)
				{
					mine.New = change.New;
					found = true;
					break;
				}
			}
			if (!found)
				m_Changes.append(change);
		}
		updateObsolete();
		return true;
	}

private:
	void updateObsolete()
	{
		bool changes = false;
		for (const CMemoryDocument::SChange &change : m_Changes)
			changes = changes || change.Old != change.New;
		setObsolete(!changes);
	}

	CMemoryDocument *m_Document;
	TMaterialId m_Material;
	QVector<CMemoryDocument::SChange> m_Changes;
	quint64 m_Interaction;
};

/// One assignment of a memory document: the materials of nodes before and after.
class CMemoryAssignCommand : public QUndoCommand
{
public:
	CMemoryAssignCommand(CMemoryDocument *document, const QString &text, const QMap<quint32, TMaterialId> &before, const QMap<quint32, TMaterialId> &after)
	    : QUndoCommand(text)
	    , m_Document(document)
	    , m_Before(before)
	    , m_After(after)
	{
	}
	void redo() override { m_Document->applyAssignment(m_After); }
	void undo() override { m_Document->applyAssignment(m_Before); }

private:
	CMemoryDocument *m_Document;
	QMap<quint32, TMaterialId> m_Before;
	QMap<quint32, TMaterialId> m_After;
};

QVector<CMemoryDocument::SChange> toChanges(const NLMTL::CMaterialParams &params, const std::vector<NLMTL::CParamChange> &list)
{
	QVector<CMemoryDocument::SChange> changes;
	for (const NLMTL::CParamChange &change : list)
	{
		CMemoryDocument::SChange entry;
		entry.Key = change.Key;
		entry.Old = NLMTL::getValue(params, change.Key);
		entry.New = change.Value;
		changes.append(entry);
	}
	return changes;
}

/// The texmap fields that differ between two states of a slot.
QVector<CMemoryDocument::SChange> slotChanges(uint slot, const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after)
{
	QVector<CMemoryDocument::SChange> changes;
	for (uint field = 0; field < (uint)NLMTL::NumTexFields; ++field)
	{
		const NLMTL::CTexFieldInfo &info = NLMTL::texFieldInfo((NLMTL::TTexField)field);
		if (info.ReadOnly)
			continue;
		CMemoryDocument::SChange change;
		change.Key = NLMTL::CParamKey(NLMTL::textureParam(slot), (NLMTL::TTexField)field);
		change.Old = NLMTL::getTexField(before, (NLMTL::TTexField)field);
		change.New = NLMTL::getTexField(after, (NLMTL::TTexField)field);
		if (change.Old != change.New)
			changes.append(change);
	}
	return changes;
}

QString presetText(TPresetKind kind)
{
	switch (kind)
	{
	case PresetAlpha:
		return QStringLiteral("Alpha Preset");
	case PresetStage:
		return QStringLiteral("Setup Texture Slots");
	default:
		return QStringLiteral("Shader Type");
	}
}

QString keyText(const NLMTL::CParamKey &key)
{
	// (a value of a Standard material is no parameter of the script)
	if (key.isStandardField())
		return fromStd(NLMTL::standardFieldInfo(key.Standard).Label);
	const NLMTL::CParamInfo &info = NLMTL::paramInfo(key.Param);
	if (key.isTexField())
		return fromStd(NLMTL::texFieldInfo(key.Field).Label) + " " + QString::number(info.Slot + 1);
	if (!info.Label.empty())
		return fromStd(info.Label);
	return fromStd(info.Name);
}

} // namespace

bool keyAffectsShapes(const NLMTL::CParamKey &key)
{
	// (a map of a Standard material: the export's path builds it again from the scene, as the document's own rule)
	if (key.isStandardField())
		return true;
	if (key.isTexField())
	{
		switch (key.Field)
		{
		case NLMTL::TexFieldKind:
		case NLMTL::TexFieldUOffset:
		case NLMTL::TexFieldVOffset:
		case NLMTL::TexFieldUTiling:
		case NLMTL::TexFieldVTiling:
		case NLMTL::TexFieldUAngle:
		case NLMTL::TexFieldVAngle:
		case NLMTL::TexFieldWAngle:
		case NLMTL::TexFieldMapChannel:
		case NLMTL::TexFieldCropApply:
		case NLMTL::TexFieldCropU:
		case NLMTL::TexFieldCropV:
		case NLMTL::TexFieldCropW:
		case NLMTL::TexFieldCropH:
			return true;
		default:
			return false;
		}
	}
	const NLMTL::TParamId param = key.Param;
	if (param >= NLMTL::P_bEnableSlot_1 && param < NLMTL::P_bEnableSlot_1 + (int)NLMTL::NumTextureSlots)
		return true;
	if (param >= NLMTL::P_bTexGen_1 && param < NLMTL::P_bTexGen_1 + (int)NLMTL::NumTextureSlots)
		return true;
	switch (param)
	{
	case NLMTL::P_iShaderType:
	case NLMTL::P_bLightMap:
	case NLMTL::P_bWater:
	case NLMTL::P_iLightMapChannel:
	case NLMTL::P_bColorVertex:
	case NLMTL::P_bAlphaVertex:
	case NLMTL::P_iAlphaVertexChannel:
	case NLMTL::P_bExportTextureMatrix:
		return true;
	default:
		return false;
	}
}

// ---------------------------------------------------------------------------------------------
// CMemoryTextureResolver

bool CMemoryTextureResolver::setGraphicsFolder(const QString &graphics, const QStringList &textureFolders, QString &error)
{
	std::string message;
	if (!m_Paths.initFromGraphicsFolder(graphics.toUtf8().constData(), message))
	{
		error = fromStd(message);
		return false;
	}
	std::vector<std::string> folders;
	for (const QString &folder : textureFolders)
		folders.push_back(folder.toUtf8().constData());
	m_Paths.setTextureFolders(folders);
	return true;
}

bool CMemoryTextureResolver::resolvePreviewTexture(const std::string &authored, std::string &path, std::string &message) const
{
	const STextureResolution resolution = resolve(authored);
	path = resolution.Path.toUtf8().constData();
	message = resolution.Message.toUtf8().constData();
	return resolution.ok();
}

STextureResolution CMemoryTextureResolver::resolve(const std::string &authored) const
{
	STextureResolution resolution = resolveOnce(authored);
	if (!resolution.ok() && m_Paths.valid() && !authored.empty())
	{
		// the folders may have changed since they were listed
		m_Paths.clearCache();
		resolution = resolveOnce(authored);
	}
	return resolution;
}

STextureResolution CMemoryTextureResolver::resolveOnce(const std::string &authored) const
{
	STextureResolution resolution;
	if (authored.empty())
	{
		resolution.Message = QStringLiteral("No file is set.");
		return resolution;
	}
	if (m_Paths.valid())
	{
		const NLPIPELINE::CAssetPathResult result = m_Paths.resolveTexture(authored);
		if (result.ok())
		{
			resolution.Path = fromStd(result.Path);
			resolution.Message = fromStd(result.Message);
		}
		else
		{
			resolution.Message = fromStd(result.Message);
			if (!result.Remedy.empty())
				resolution.Message += " " + fromStd(result.Remedy);
		}
		return resolution;
	}
	const QFileInfo info(fromStd(authored));
	if (info.isAbsolute() && info.isFile())
	{
		resolution.Path = QDir::fromNativeSeparators(info.absoluteFilePath());
		return resolution;
	}
	resolution.Message = QString("The texture '%1' is not found: without a graphics folder only an absolute path to an existing file resolves. "
	                             "Open the model from a project.")
	                         .arg(fromStd(authored));
	return resolution;
}

std::string CMemoryTextureResolver::authoredOf(const QString &absolutePath) const
{
	if (m_Paths.valid())
	{
		// a file chosen now may be newer than the listings
		m_Paths.clearCache();
		const NLPIPELINE::CAssetPathResult result = m_Paths.toAuthoredPath(absolutePath.toUtf8().constData());
		if (result.ok())
			return result.Authored;
	}
	return QDir::fromNativeSeparators(absolutePath).toUtf8().constData();
}

// ---------------------------------------------------------------------------------------------
// CMemoryEditTarget

CMemoryEditTarget::CMemoryEditTarget(CMemoryDocument *document, TMaterialId id)
    : IMaterialEditTarget(document)
    , m_Document(document)
    , m_Id(id)
{
}

QString CMemoryEditTarget::name() const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	return material ? material->Entry.Name : QString();
}

bool CMemoryEditTarget::canConvertToNel(QString &reason) const
{
	// a read-only material gives its reason for the conversion too, as a read-only document does
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	if (material && !material->ReadOnlyReason.isEmpty())
	{
		reason = material->ReadOnlyReason;
		return false;
	}
	return IMaterialEditTarget::canConvertToNel(reason);
}

bool CMemoryEditTarget::isStandardMaterial() const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	return material && material->Params.Kind == NLMTL::MaterialOther && material->Slots.isEmpty();
}

QString CMemoryEditTarget::title() const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	if (!material)
		return QString();
	const QString name = material->Entry.Name.isEmpty() ? QStringLiteral("(no name)") : material->Entry.Name;
	if (material->Entry.Parent != 0)
	{
		const CMemoryDocument::SMaterial *parent = m_Document->material(material->Entry.Parent);
		int storedId = material->Entry.ParentSlot + 1;
		if (parent && material->Entry.ParentSlot >= 0 && material->Entry.ParentSlot < parent->Slots.size())
			storedId = parent->Slots[material->Entry.ParentSlot].StoredId;
		return QString("%1 (%2, ID %3)").arg(name, parent ? parent->Entry.Name : QString(), QString::number(storedId));
	}
	return name;
}

const NLMTL::CMaterialParams &CMemoryEditTarget::params() const
{
	static const NLMTL::CMaterialParams s_None;
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	return material ? material->Params : s_None;
}

QString CMemoryEditTarget::useText() const
{
	return m_Document->materials()->useText(m_Id);
}

QString CMemoryEditTarget::readOnlyReason() const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(m_Id);
	if (!material)
		return QStringLiteral("The material is not in the document any more.");
	// as a document read-only as a whole: its reason before the class of the material
	if (!material->ReadOnlyReason.isEmpty())
		return material->ReadOnlyReason;
	if (material->Params.Kind == NLMTL::MaterialOther)
		return QStringLiteral("A Standard material: the editor edits NeL Materials. Make it a NeL Material in 3ds Max "
		                      "to edit it here.");
	return material->ReadOnlyReason;
}

QStringList CMemoryEditTarget::problems() const
{
	return m_Document->materialProblems(m_Id);
}

QVector<int> CMemoryEditTarget::problemLevels() const
{
	// the leveled ones, then the others as errors
	const CMemoryDocument::SMaterial *entry = m_Document->material(m_Id);
	QVector<int> levels = entry ? entry->Levels : QVector<int>();
	while (levels.size() < m_Document->materialProblems(m_Id).size())
		levels.append(ProblemError);
	return levels;
}

STextureResolution CMemoryEditTarget::resolveTexture(const std::string &authored) const
{
	return m_Document->m_Resolver.resolve(authored);
}

bool CMemoryEditTarget::canChangeTexture(uint slot, STextureChange::TKind kind, QString &reason) const
{
	const QString readOnly = readOnlyReason();
	if (!readOnly.isEmpty())
	{
		reason = readOnly;
		return false;
	}
	if (slot >= NLMTL::NumTextureSlots)
	{
		reason = QStringLiteral("There is no such texture slot.");
		return false;
	}
	const NLMTL::CTextureSlot &texture = params().Slots[slot];
	switch (kind)
	{
	case STextureChange::SetKind:
		if (!m_Document->m_KindChangeable)
		{
			reason = QStringLiteral("The editor does not change a Bitmap into a Multi Bitmap in this file: change it in 3ds Max.");
			return false;
		}
		if (texture.Kind != NLMTL::TexMapBitmap && texture.Kind != NLMTL::TexMapMultiBitmap)
		{
			reason = QStringLiteral("Only a Bitmap or a Multi Bitmap can be switched.");
			return false;
		}
		return true;
	case STextureChange::SetMultiFile:
	case STextureChange::ClearMultiFile:
		if (texture.Kind != NLMTL::TexMapMultiBitmap)
		{
			reason = QStringLiteral("The slot holds no Multi Bitmap.");
			return false;
		}
		return true;
	case STextureChange::Clear:
		if (texture.Kind == NLMTL::TexMapNone)
		{
			reason = QStringLiteral("The slot is empty.");
			return false;
		}
		return true;
	default:
		if (texture.Kind == NLMTL::TexMapCube || texture.Kind == NLMTL::TexMapUnsupported)
		{
			reason = QStringLiteral("The slot holds a texmap of another kind; clear it first.");
			return false;
		}
		return true;
	}
}

void CMemoryEditTarget::requestEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, const SInteraction &interaction)
{
	SEditRequest request;
	request.Kind = SEditRequest::KindEdit;
	request.Material = m_Id;
	request.Key = key;
	request.Value = value;
	request.Interaction = interaction;
	m_Document->record(request);
	if (!readOnlyReason().isEmpty())
		return;
	if (interaction.Phase != SInteraction::Single && interaction.Phase != SInteraction::Update)
		return;
	CMemoryDocument::SChange change;
	change.Key = key;
	change.Old = NLMTL::getValue(params(), key);
	change.New = value;
	NLMTL::CMaterialParams check = params();
	std::string error;
	if (!NLMTL::setValue(check, key, value, &error))
	{
		nlwarning("Material editor: an edit of %s was refused: %s", NLMTL::paramKeyName(key).c_str(), error.c_str());
		return;
	}
	m_Document->pushChanges(m_Id, keyText(key), QVector<CMemoryDocument::SChange>() << change,
	    interaction.Phase == SInteraction::Update ? interaction.Id : 0);
}

void CMemoryEditTarget::requestPreset(TPresetKind kind, sint32 value)
{
	SEditRequest request;
	request.Kind = SEditRequest::KindPreset;
	request.Material = m_Id;
	request.Preset = kind;
	request.PresetValue = value;
	m_Document->record(request);
	if (!readOnlyReason().isEmpty())
		return;
	std::vector<NLMTL::CParamChange> list;
	switch (kind)
	{
	case PresetAlpha:
		list = NLMTL::alphaPresetChanges(params(), (NLMTL::TAlphaPreset)value);
		break;
	case PresetStage:
		list = NLMTL::stagePresetChanges(params(), value);
		break;
	default:
		list = NLMTL::shaderTypeChanges(params(), value);
		break;
	}
	m_Document->pushChanges(m_Id, presetText(kind), toChanges(params(), list), 0);
}

void CMemoryEditTarget::requestTextureChange(const STextureChange &change)
{
	SEditRequest request;
	request.Kind = SEditRequest::KindTexture;
	request.Material = m_Id;
	request.Texture = change;
	m_Document->record(request);
	QString reason;
	if (!canChangeTexture(change.Slot, change.Kind, reason))
		return;
	const NLMTL::CTextureSlot &before = params().Slots[change.Slot];
	NLMTL::CTextureSlot after = before;
	QString text;
	switch (change.Kind)
	{
	case STextureChange::SetFile:
		if (after.Kind != NLMTL::TexMapBitmap && after.Kind != NLMTL::TexMapMultiBitmap)
		{
			after.resetTexMap();
			after.Kind = NLMTL::TexMapBitmap;
			after.Name = QString("Map #%1").arg(++m_Document->m_MapCounter).toUtf8().constData();
		}
		after.File = m_Document->m_Resolver.authoredOf(change.AbsolutePath);
		text = QStringLiteral("Texture %1").arg(change.Slot + 1);
		break;
	case STextureChange::Clear:
		after.resetTexMap();
		text = QStringLiteral("Clear Texture %1").arg(change.Slot + 1);
		break;
	case STextureChange::SetKind:
		if (change.NewKind == NLMTL::TexMapMultiBitmap && after.Kind == NLMTL::TexMapBitmap)
		{
			// as the script's conversion macro: the bitmap's file becomes the first set
			after.Kind = NLMTL::TexMapMultiBitmap;
			after.MultiFiles[0] = after.File;
		}
		else if (change.NewKind == NLMTL::TexMapBitmap && after.Kind == NLMTL::TexMapMultiBitmap)
		{
			after.Kind = NLMTL::TexMapBitmap;
			if (after.File.empty())
				after.File = after.MultiFiles[0];
			for (uint i = 0; i < NLMTL::NumMultiBitmapFiles; ++i)
				after.MultiFiles[i].clear();
		}
		text = change.NewKind == NLMTL::TexMapMultiBitmap ? QStringLiteral("Multi Bitmap") : QStringLiteral("Bitmap");
		break;
	case STextureChange::SetMultiFile:
		if (change.MultiIndex < 0 || change.MultiIndex >= (int)NLMTL::NumMultiBitmapFiles)
			return;
		after.MultiFiles[change.MultiIndex] = m_Document->m_Resolver.authoredOf(change.AbsolutePath);
		text = QStringLiteral("Bitmap ID %1").arg(change.MultiIndex + 1);
		break;
	case STextureChange::ClearMultiFile:
		if (change.MultiIndex < 0 || change.MultiIndex >= (int)NLMTL::NumMultiBitmapFiles)
			return;
		after.MultiFiles[change.MultiIndex].clear();
		text = QStringLiteral("Clear Bitmap ID %1").arg(change.MultiIndex + 1);
		break;
	}
	m_Document->pushChanges(m_Id, text, slotChanges(change.Slot, before, after), 0);
}

// ---------------------------------------------------------------------------------------------
// CMemoryMaterialList

CMemoryMaterialList::CMemoryMaterialList(CMemoryDocument *document)
    : IMaterialList(document)
    , m_Document(document)
{
}

QVector<TMaterialId> CMemoryMaterialList::topLevel() const
{
	return m_Document->m_TopLevel;
}

QVector<TMaterialId> CMemoryMaterialList::allMaterials() const
{
	QVector<TMaterialId> all = IMaterialList::allMaterials();
	for (TMaterialId id : m_Document->m_Held)
	{
		if (!all.contains(id))
			all.append(id);
	}
	return all;
}

bool CMemoryMaterialList::isOnNode(TMaterialId id) const
{
	// the materials the nodes have now (an assignment moves a material); one an assignment took from every node it was
	// on is on no node; the others as the top level says (the demo lists materials no node shows on the top level)
	for (const NLMTLDOC::SSceneNode &node : m_Document->m_SceneNodes)
	{
		if (node.Material == id)
			return true;
	}
	return !m_Document->m_FirstNodeMaterials.contains(id) && topLevel().contains(id);
}

QString CMemoryMaterialList::useText(TMaterialId id) const
{
	if (m_Document->m_Holders.contains(id))
		return QString("not on a node: held by %1").arg(m_Document->m_Holders.value(id));
	int nodes = 0;
	for (const NLMTLDOC::SSceneNode &node : m_Document->m_SceneNodes)
		nodes += node.Material == id ? 1 : 0;
	return nodes > 0 ? QString("on %1 %2").arg(nodes).arg(nodes == 1 ? QString("node") : QString("nodes")) : QString();
}

bool CMemoryMaterialList::entry(TMaterialId id, SMaterialEntry &out) const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(id);
	if (!material)
		return false;
	out = material->Entry;
	const QString readOnly = material->Target ? material->Target->readOnlyReason() : material->ReadOnlyReason;
	out.ReadOnly = !readOnly.isEmpty();
	out.Problem = !readOnly.isEmpty() ? readOnly : material->Problem;
	return true;
}

QVector<SSubMaterialSlot> CMemoryMaterialList::subMaterials(TMaterialId multi) const
{
	const CMemoryDocument::SMaterial *material = m_Document->material(multi);
	return material ? material->Slots : QVector<SSubMaterialSlot>();
}

bool CMemoryMaterialList::canEditStructure(TMaterialId multi, QString &reason) const
{
	Q_UNUSED(multi);
	if (!m_Document->m_StructureEditable)
	{
		reason = QStringLiteral("The editor does not add, remove or switch sub-materials: change them in 3ds Max.");
		return false;
	}
	return true;
}

void CMemoryMaterialList::requestSubMaterialEnabled(TMaterialId multi, int slot, bool enabled)
{
	SEditRequest request;
	request.Kind = SEditRequest::KindSubMaterialEnabled;
	request.Material = multi;
	request.SubSlot = slot;
	request.SubEnabled = enabled;
	m_Document->record(request);
	QString reason;
	CMemoryDocument::SMaterial *material = m_Document->material(multi);
	if (!material || slot < 0 || slot >= material->Slots.size() || !canEditStructure(multi, reason))
		return;
	material->Slots[slot].Enabled = enabled;
	m_Document->bumpRevision(multi);
	emit listChanged();
}

IMaterialEditTarget *CMemoryMaterialList::editTarget(TMaterialId id)
{
	CMemoryDocument::SMaterial *material = m_Document->material(id);
	if (!material || material->Entry.Kind == SMaterialEntry::KindMultiSub)
		return nullptr;
	return material->Target.get();
}

bool CMemoryMaterialList::previewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	const CMemoryDocument::SMaterial *entry = m_Document->material(id);
	if (!entry)
	{
		error = QStringLiteral("There is no such material.");
		return false;
	}
	if (entry->Entry.Kind == SMaterialEntry::KindMultiSub)
	{
		for (const SSubMaterialSlot &slot : entry->Slots)
		{
			if (slot.Material != 0)
				return previewMaterial(slot.Material, material, error);
		}
		error = QStringLiteral("The Multi/Sub-Object has no sub-material.");
		return false;
	}
	if (entry->Params.Kind == NLMTL::MaterialOther)
	{
		// what the exporter makes of a Standard material is not in the parameter set: a plain grey
		material.initLighted();
		material.setLighting(true);
		material.setAmbient(NLMISC::CRGBA(100, 100, 100));
		material.setDiffuse(NLMISC::CRGBA(150, 150, 150));
		return true;
	}
	std::vector<std::string> errors;
	if (!buildPreviewMaterial(entry->Params, m_Document->m_Resolver, material, nullptr, errors, nullptr))
	{
		QStringList lines;
		for (const std::string &line : errors)
			lines << fromStd(line);
		error = lines.join("\n");
		return false;
	}
	return true;
}

bool CMemoryMaterialList::previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	const CMemoryDocument::SMaterial *entry = m_Document->material(id);
	if (!entry || entry->Entry.Kind == SMaterialEntry::KindMultiSub || entry->Params.Kind == NLMTL::MaterialOther)
	{
		error = QStringLiteral("There is no NeL material of this id.");
		return false;
	}
	std::vector<std::string> errors;
	if (!buildPreviewMaterial(entry->Params, m_Document->m_Resolver, material, nullptr, errors, nullptr, true))
	{
		error = errors.empty() ? QStringLiteral("The material does not build.") : fromStd(errors.front());
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// CMemoryDocument

CMemoryDocument::CMemoryDocument(const QString &path, QObject *parent)
    : IEditorDocument(parent)
    , m_Path(path)
{
	m_List = new CMemoryMaterialList(this);
	m_Scene = new CMemoryScene(this);
	m_UndoStack = new QUndoStack(this);
}

CMemoryDocument::~CMemoryDocument()
{
	// the commands refer to the materials
	m_UndoStack->clear();
	qDeleteAll(m_Materials);
}

CMemoryDocument::SMaterial *CMemoryDocument::material(TMaterialId id)
{
	return m_Materials.value(id, nullptr);
}

const CMemoryDocument::SMaterial *CMemoryDocument::material(TMaterialId id) const
{
	return m_Materials.value(id, nullptr);
}

TMaterialId CMemoryDocument::newMaterial(const NLMTL::CMaterialParams &params, TMaterialId parent, int parentSlot)
{
	const TMaterialId id = m_NextId++;
	SMaterial *entry = new SMaterial();
	entry->Entry.Id = id;
	entry->Entry.Name = fromStd(params.Name);
	entry->Entry.Kind = params.Kind == NLMTL::MaterialOther ? SMaterialEntry::KindStandard : SMaterialEntry::KindNel;
	entry->Entry.Parent = parent;
	entry->Entry.ParentSlot = parentSlot;
	entry->Entry.Revision = 1;
	entry->Params = params;
	entry->Target.reset(new CMemoryEditTarget(this, id));
	m_Materials.insert(id, entry);
	m_Loaded.insert(id, params);
	return id;
}

TMaterialId CMemoryDocument::addMaterial(const NLMTL::CMaterialParams &params)
{
	const TMaterialId id = newMaterial(params, 0, -1);
	m_TopLevel.append(id);
	emit m_List->listChanged();
	return id;
}

TMaterialId CMemoryDocument::addMultiSub(const QString &name, const QVector<NLMTL::CMaterialParams> &subMaterials)
{
	const TMaterialId id = m_NextId++;
	SMaterial *entry = new SMaterial();
	entry->Entry.Id = id;
	entry->Entry.Name = name;
	entry->Entry.Kind = SMaterialEntry::KindMultiSub;
	entry->Entry.Revision = 1;
	entry->Params.Name = name.toUtf8().constData();
	m_Materials.insert(id, entry);
	for (int i = 0; i < subMaterials.size(); ++i)
	{
		SSubMaterialSlot slot;
		slot.Slot = i;
		slot.StoredId = i + 1;
		slot.Material = newMaterial(subMaterials[i], id, i);
		slot.HasEnable = true;
		slot.Enabled = true;
		entry->Slots.append(slot);
	}
	m_TopLevel.append(id);
	emit m_List->listChanged();
	return id;
}

QVector<TMaterialId> CMemoryDocument::subMaterialIds(TMaterialId multi) const
{
	QVector<TMaterialId> ids;
	if (const SMaterial *entry = material(multi))
	{
		for (const SSubMaterialSlot &slot : entry->Slots)
			ids.append(slot.Material);
	}
	return ids;
}

void CMemoryDocument::setReadOnly(TMaterialId id, const QString &reason)
{
	if (SMaterial *entry = material(id))
	{
		entry->ReadOnlyReason = reason;
		if (entry->Target)
			emit entry->Target->stateChanged();
		emit m_List->listChanged();
	}
}

void CMemoryDocument::setLeveledProblems(TMaterialId id, const QStringList &problems, const QVector<int> &levels)
{
	if (SMaterial *entry = material(id))
	{
		entry->LeveledProblems = problems;
		entry->Levels = levels;
		if (entry->Target)
			emit entry->Target->stateChanged();
		emit m_List->listChanged();
	}
}

void CMemoryDocument::setProblem(TMaterialId id, const QString &problem)
{
	if (SMaterial *entry = material(id))
	{
		entry->Problem = problem;
		if (entry->Target)
			emit entry->Target->stateChanged();
		emit m_List->listChanged();
	}
}

bool CMemoryDocument::setGraphicsFolder(const QString &graphics, const QStringList &textureFolders, QString &error)
{
	if (!m_Resolver.setGraphicsFolder(graphics, textureFolders, error))
		return false;
	for (SMaterial *entry : m_Materials)
	{
		if (entry->Target)
			emit entry->Target->stateChanged();
	}
	return true;
}

quint32 CMemoryDocument::addNode(const QString &name, NL3D::IShape *shape, const NLMISC::CMatrix &matrix, const std::vector<TMaterialId> &materials, quint32 parent)
{
	const quint32 id = m_NextNode++;
	SNode &node = m_Nodes[id];
	node.Node.Id = id;
	node.Node.Name = name;
	node.Node.Shape = shape;
	node.Node.Matrix = matrix;
	node.Node.Materials = materials;
	// the mesh node of the scene: its material, or the Multi/Sub-Object its materials are the slots of
	NLMTLDOC::SSceneNode &scene = m_SceneNodes[id];
	scene.Id = id;
	scene.Parent = parent;
	scene.Name = name;
	scene.Kind = NLMTLDOC::SceneNodeMesh;
	scene.ClassName = "Editable Mesh";
	scene.Export = NLMTLDOC::ExportShape;
	scene.ExportText = "a shape";
	scene.TakesMaterial = true;
	scene.ShapeProcess = true;
	// the place of its shape among the shapes of the document
	scene.Shapes.push_back(m_Nodes.size() - 1);
	TMaterialId shown = materials.empty() ? 0 : materials.front();
	bool same = true;
	for (TMaterialId material : materials)
		same = same && material == shown;
	const SMaterial *first = material(shown);
	if (!same && first && first->Entry.Parent != 0)
		shown = first->Entry.Parent;
	scene.Material = (NLMTLDOC::TNodeId)shown;
	m_FirstNodeMaterials.insert(shown);
	if (parent != 0 && m_SceneNodes.contains(parent))
		m_SceneNodes[parent].Children.push_back(id);
	else
		m_SceneTop.push_back(id);
	return id;
}

quint32 CMemoryDocument::addSceneNode(const QString &name, NLMTLDOC::TSceneNodeKind kind, quint32 parent)
{
	const quint32 id = m_NextNode++;
	NLMTLDOC::SSceneNode &scene = m_SceneNodes[id];
	scene.Id = id;
	scene.Parent = parent;
	scene.Name = name;
	scene.Kind = kind;
	scene.ClassName = kind == NLMTLDOC::SceneNodeBone ? QString("Bone") : (kind == NLMTLDOC::SceneNodeLight ? QString("Omni") : QString("Dummy"));
	scene.ExportText = kind == NLMTLDOC::SceneNodeBone ? QString("a part of a skeleton") : QString("not exported: no shape builder for it");
	scene.Export = kind == NLMTLDOC::SceneNodeBone ? NLMTLDOC::ExportSkeleton : NLMTLDOC::ExportNone;
	scene.TakesMaterial = false;
	scene.MaterialUnavailable = QString("a %1 draws nothing and takes no material").arg(kind == NLMTLDOC::SceneNodeBone ? "bone" : "helper");
	if (parent != 0 && m_SceneNodes.contains(parent))
		m_SceneNodes[parent].Children.push_back(id);
	else
		m_SceneTop.push_back(id);
	return id;
}

TMaterialId CMemoryDocument::addHeldMaterial(const NLMTL::CMaterialParams &params, const QString &holder)
{
	const TMaterialId id = newMaterial(params, 0, -1);
	m_Held.append(id);
	m_Holders.insert(id, holder);
	emit m_List->listChanged();
	return id;
}

void CMemoryDocument::applyAssignment(const QMap<quint32, TMaterialId> &materials)
{
	QList<quint32> changed;
	QVector<quint32> rebuilt;
	for (QMap<quint32, TMaterialId>::const_iterator it = materials.constBegin(); it != materials.constEnd(); ++it)
	{
		if (!m_SceneNodes.contains(it.key()))
			continue;
		m_SceneNodes[it.key()].Material = (NLMTLDOC::TNodeId)it.value();
		changed.append(it.key());
		// the shape shows the material at each of its indices (a Multi/Sub-Object its slots, wrapping)
		if (m_Nodes.contains(it.key()))
		{
			std::vector<TMaterialId> &indices = m_Nodes[it.key()].Node.Materials;
			const SMaterial *entry = material(it.value());
			for (size_t i = 0; i < indices.size(); ++i)
			{
				if (entry && entry->Entry.Kind == SMaterialEntry::KindMultiSub && !entry->Slots.isEmpty())
					indices[i] = entry->Slots[(int)(i % entry->Slots.size())].Material;
				else
					indices[i] = it.value();
			}
			rebuilt.append(it.key());
		}
	}
	if (!rebuilt.isEmpty())
		emit nodesRebuilt(rebuilt);
	emit m_Scene->assignmentChanged(changed);
}

// ---------------------------------------------------------------------------------------------
// CMemoryScene

CMemoryScene::CMemoryScene(CMemoryDocument *document)
    : IEditorScene(document)
    , m_Document(document)
{
}

std::vector<quint32> CMemoryScene::topLevel() const
{
	return m_Document->m_SceneTop;
}

std::vector<quint32> CMemoryScene::nodeIds() const
{
	std::vector<quint32> ids;
	for (QMap<quint32, NLMTLDOC::SSceneNode>::const_iterator it = m_Document->m_SceneNodes.constBegin(); it != m_Document->m_SceneNodes.constEnd(); ++it)
		ids.push_back(it.key());
	return ids;
}

const NLMTLDOC::SSceneNode *CMemoryScene::node(quint32 id) const
{
	QMap<quint32, NLMTLDOC::SSceneNode>::const_iterator it = m_Document->m_SceneNodes.constFind(id);
	return it == m_Document->m_SceneNodes.constEnd() ? nullptr : &it.value();
}

void CMemoryScene::selectNodes(const std::vector<quint32> &nodes, TMaterialId material)
{
	std::vector<quint32> selection;
	for (quint32 id : nodes)
	{
		if (node(id) && std::find(selection.begin(), selection.end(), id) == selection.end())
			selection.push_back(id);
	}
	TMaterialId current = m_Current;
	if (material != 0)
		current = material;
	else
	{
		for (quint32 id : selection)
		{
			if (node(id)->Material != 0)
			{
				current = node(id)->Material;
				break;
			}
		}
	}
	const bool selectionChanges = selection != m_Selection;
	const bool currentChanges = current != m_Current;
	m_Selection = selection;
	m_Current = current;
	if (selectionChanges)
		emit selectionChanged();
	if (currentChanges)
		emit currentMaterialChanged(current);
}

void CMemoryScene::setCurrentMaterial(TMaterialId id)
{
	if (id == m_Current)
		return;
	m_Current = id;
	emit currentMaterialChanged(id);
}

bool CMemoryScene::canAssign(quint32 id, int primitive, TMaterialId material, QString &reason) const
{
	Q_UNUSED(primitive);
	++m_AssignChecks;
	const NLMTLDOC::SSceneNode *n = node(id);
	SMaterialEntry entry;
	if (!n)
		reason = "There is no such node.";
	else if (!n->TakesMaterial)
		reason = n->MaterialUnavailable;
	else if (material != 0 && !m_Document->materials()->entry(material, entry))
		reason = "There is no such material.";
	else if (!m_Document->m_AssignRefusal.isEmpty())
		reason = m_Document->m_AssignRefusal;
	else
		return true;
	return false;
}

bool CMemoryScene::assign(const std::vector<quint32> &nodes, TMaterialId material, int primitive, QString &error)
{
	QMap<quint32, TMaterialId> before, after;
	QStringList names;
	for (quint32 id : nodes)
	{
		if (!canAssign(id, primitive, material, error))
			return false;
		before.insert(id, node(id)->Material);
		after.insert(id, material);
		names << node(id)->Name;
	}
	if (before == after)
		return true;
	SMaterialEntry entry;
	m_Document->materials()->entry(material, entry);
	const QString text = material != 0 ? QString("Assign '%1' to %2").arg(entry.Name, names.join(", ")) : QString("Remove the material of %1").arg(names.join(", "));
	m_Document->undoStack()->push(new CMemoryAssignCommand(m_Document, text, before, after));
	return true;
}

QVector<quint32> CMemoryScene::viewNodes(quint32 id, bool lods) const
{
	Q_UNUSED(lods);
	QVector<quint32> views;
	if (m_Document->m_Nodes.contains(id))
		views.append(id);
	return views;
}

quint32 CMemoryScene::nodeOfViewNode(quint32 viewNode) const
{
	return m_Document->m_Nodes.contains(viewNode) ? viewNode : 0;
}

void CMemoryDocument::simulateDiskChange(bool changed)
{
	m_DiskChangePending = changed;
}

const NLMTL::CMaterialParams *CMemoryDocument::params(TMaterialId id) const
{
	const SMaterial *entry = material(id);
	return entry ? &entry->Params : nullptr;
}

TMaterialId CMemoryDocument::findMaterial(const QString &name) const
{
	for (QMap<TMaterialId, SMaterial *>::const_iterator it = m_Materials.constBegin(); it != m_Materials.constEnd(); ++it)
	{
		if (it.value()->Entry.Name == name)
			return it.key();
	}
	return 0;
}

QStringList CMemoryDocument::materialProblems(TMaterialId id) const
{
	QStringList problems;
	const SMaterial *entry = material(id);
	if (!entry)
		return problems;
	problems << entry->LeveledProblems;
	if (!entry->Problem.isEmpty())
		problems << entry->Problem;
	if (entry->Params.Kind != NLMTL::MaterialNel)
		return problems;
	std::vector<std::string> errors;
	NLMTL::CBuildOptions options;
	NLMTL::checkBuildValues(entry->Params, options, errors);
	for (const std::string &error : errors)
		problems << fromStd(error);
	for (uint i = 0; i < NLMTL::NumTextureSlots; ++i)
	{
		const NLMTL::CTextureSlot &slot = entry->Params.Slots[i];
		if (!slot.Enabled)
			continue;
		if (slot.Kind == NLMTL::TexMapBitmap)
		{
			const STextureResolution resolution = m_Resolver.resolve(slot.File);
			if (!resolution.ok())
				problems << QString("Texture %1: %2").arg(i + 1).arg(resolution.Message);
		}
		else if (slot.Kind == NLMTL::TexMapMultiBitmap)
		{
			for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
			{
				if (slot.MultiFiles[k].empty())
					continue;
				const STextureResolution resolution = m_Resolver.resolve(slot.MultiFiles[k]);
				if (!resolution.ok())
					problems << QString("Texture %1, ID %2: %3").arg(i + 1).arg(k + 1).arg(resolution.Message);
			}
		}
	}
	return problems;
}

void CMemoryDocument::bumpRevision(TMaterialId id)
{
	SMaterial *entry = material(id);
	if (!entry)
		return;
	++entry->Entry.Revision;
	// the sample of a Multi/Sub-Object shows its sub-materials
	if (entry->Entry.Parent != 0)
	{
		if (SMaterial *parent = material(entry->Entry.Parent))
			++parent->Entry.Revision;
	}
}

QVector<quint32> CMemoryDocument::nodesUsing(TMaterialId id) const
{
	QVector<quint32> nodes;
	for (QMap<quint32, SNode>::const_iterator it = m_Nodes.constBegin(); it != m_Nodes.constEnd(); ++it)
	{
		for (TMaterialId used : it.value().Node.Materials)
		{
			if (used == id)
			{
				nodes.append(it.key());
				break;
			}
		}
	}
	return nodes;
}

void CMemoryDocument::applyChanges(TMaterialId id, const QVector<SChange> &changes, bool forward)
{
	SMaterial *entry = material(id);
	if (!entry)
		return;
	QVector<NLMTL::CParamKey> keys;
	bool shapes = false;
	for (int i = 0; i < changes.size(); ++i)
	{
		const SChange &change = changes[forward ? i : changes.size() - 1 - i];
		std::string error;
		if (!NLMTL::setValue(entry->Params, change.Key, forward ? change.New : change.Old, &error))
			nlwarning("Material editor: %s", error.c_str());
		keys.append(change.Key);
		shapes = shapes || keyAffectsShapes(change.Key);
	}
	bumpRevision(id);
	emit entry->Target->paramsChanged(keys);
	emit m_List->materialChanged(id, shapes);
	if (entry->Entry.Parent != 0)
		emit m_List->materialChanged(entry->Entry.Parent, false);
	if (shapes)
	{
		const QVector<quint32> nodes = nodesUsing(id);
		if (m_Rebuilder)
		{
			for (quint32 node : nodes)
			{
				NL3D::IShape *shape = m_Rebuilder(node);
				if (shape)
					m_Nodes[node].Node.Shape = shape;
			}
		}
		if (!nodes.isEmpty())
			emit nodesRebuilt(nodes);
	}
}

void CMemoryDocument::pushChanges(TMaterialId id, const QString &text, const QVector<SChange> &changes, quint64 interaction)
{
	if (changes.isEmpty())
		return;
	m_UndoStack->push(new CMemoryCommand(this, id, text, changes, interaction));
}

bool CMemoryDocument::canSave(QString &reason) const
{
	if (!m_SaveRefusal.isEmpty())
	{
		reason = m_SaveRefusal;
		return false;
	}
	return true;
}

bool CMemoryDocument::save(QString &error)
{
	if (!canSave(error))
		return false;
	checkDisk();
	if (m_ChangedOnDisk)
	{
		error = QString("'%1' changed on disk since it was loaded: reload it, or overwrite it with the edits.").arg(QDir::toNativeSeparators(m_Path));
		return false;
	}
	++m_SaveCount;
	m_UndoStack->setClean();
	return true;
}

bool CMemoryDocument::overwrite(QString &error)
{
	if (!canSave(error))
		return false;
	++m_SaveCount;
	m_DiskChangePending = false;
	if (m_ChangedOnDisk)
	{
		m_ChangedOnDisk = false;
		emit diskStateChanged(false);
	}
	m_UndoStack->setClean();
	return true;
}

bool CMemoryDocument::revert(QString &error)
{
	Q_UNUSED(error);
	++m_RevertCount;
	m_UndoStack->clear();
	for (QMap<TMaterialId, NLMTL::CMaterialParams>::const_iterator it = m_Loaded.constBegin(); it != m_Loaded.constEnd(); ++it)
	{
		if (SMaterial *entry = material(it.key()))
		{
			entry->Params = it.value();
			++entry->Entry.Revision;
		}
	}
	for (SMaterial *entry : m_Materials)
		++entry->Entry.Revision;
	m_DiskChangePending = false;
	if (m_ChangedOnDisk)
	{
		m_ChangedOnDisk = false;
		emit diskStateChanged(false);
	}
	emit contentReplaced();
	return true;
}

void CMemoryDocument::checkDisk()
{
	if (m_DiskChangePending && !m_ChangedOnDisk)
	{
		m_ChangedOnDisk = true;
		emit diskStateChanged(true);
	}
}

std::vector<SPreviewNode> CMemoryDocument::previewNodes() const
{
	++m_PreviewNodesCalls;
	std::vector<SPreviewNode> nodes;
	for (QMap<quint32, SNode>::const_iterator it = m_Nodes.constBegin(); it != m_Nodes.constEnd(); ++it)
		nodes.push_back(it.value().Node);
	return nodes;
}

// ---------------------------------------------------------------------------------------------
// CMemorySession

CMemorySession::CMemorySession(QObject *parent)
    : IDocumentSession(parent)
    , m_NoLoader(QStringLiteral("This build of the editor cannot open models."))
{
}

CMemorySession::~CMemorySession()
{
}

QString CMemorySession::key(const QString &path)
{
	QString normalised = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	normalised = normalised.toLower();
#endif
	return normalised;
}

void CMemorySession::setFallback(IDocumentSession *fallback)
{
	if (m_Fallback)
		disconnect(m_Fallback, nullptr, this, nullptr);
	m_Fallback = fallback;
	if (!fallback)
		return;
	connect(fallback, &IDocumentSession::loadStarted, this, &IDocumentSession::loadStarted);
	connect(fallback, &IDocumentSession::loadProgress, this, &IDocumentSession::loadProgress);
	connect(fallback, &IDocumentSession::loadFinished, this, &IDocumentSession::loadFinished);
	connect(fallback, &IDocumentSession::loadFailed, this, &IDocumentSession::loadFailed);
	connect(fallback, &IDocumentSession::documentClosed, this, &IDocumentSession::documentClosed);
}

void CMemorySession::addDocument(CMemoryDocument *document)
{
	document->setParent(this);
	m_Prepared.insert(key(document->path()), document);
}

void CMemorySession::setLoadFailure(const QString &path, const QString &reason)
{
	m_Failures.insert(key(path), reason);
}

CMemoryDocument *CMemorySession::prepared(const QString &path) const
{
	return m_Prepared.value(key(path), nullptr);
}

void CMemorySession::open(const QString &path)
{
	const QString k = key(path);
	if (m_Open.contains(k))
	{
		emit loadFinished(path);
		return;
	}
	if (m_Loading.contains(k))
		return;
	if (m_Fallback && !m_Prepared.contains(k) && !m_Failures.contains(k))
	{
		m_Fallback->open(path);
		return;
	}
	m_Loading.append(k);
	emit loadStarted(path);
	// the answer comes from the event loop, as from a real load in the background
	QTimer::singleShot(0, this, [this, path]() { finishOpen(path); });
}

void CMemorySession::finishOpen(const QString &path)
{
	const QString k = key(path);
	if (!m_Loading.removeOne(k))
		return;
	if (m_Failures.contains(k))
	{
		emit loadFailed(path, m_Failures.value(k));
		return;
	}
	if (!m_Prepared.contains(k))
	{
		emit loadFailed(path, m_NoLoader);
		return;
	}
	emit loadProgress(path, QStringLiteral("Loading"));
	m_Open.append(k);
	emit loadFinished(path);
}

bool CMemorySession::isLoading(const QString &path) const
{
	return m_Loading.contains(key(path)) || (m_Fallback && m_Fallback->isLoading(path));
}

IEditorDocument *CMemorySession::document(const QString &path) const
{
	const QString k = key(path);
	if (m_Open.contains(k))
		return m_Prepared.value(k, nullptr);
	return m_Fallback ? m_Fallback->document(path) : nullptr;
}

QList<IEditorDocument *> CMemorySession::documents() const
{
	QList<IEditorDocument *> list;
	for (const QString &k : m_Open)
		list.append(m_Prepared.value(k));
	if (m_Fallback)
		list.append(m_Fallback->documents());
	return list;
}

void CMemorySession::close(const QString &path)
{
	if (m_Open.removeOne(key(path)))
		emit documentClosed(path);
	else if (m_Fallback)
		m_Fallback->close(path);
}

QList<NLMTLUI::STextureFolder> CMemorySession::textureFolders(const QString &modelPath) const
{
	if (m_Fallback && !m_Prepared.contains(key(modelPath)))
		return m_Fallback->textureFolders(modelPath);
	QList<NLMTLUI::STextureFolder> folders = m_TextureFolders;
	if (!modelPath.isEmpty())
	{
		NLMTLUI::STextureFolder own;
		own.AbsolutePath = QFileInfo(modelPath).absolutePath();
		own.DisplayPath = QFileInfo(modelPath).dir().dirName() + QStringLiteral("/ (folder of the model)");
		bool listed = false;
		for (const NLMTLUI::STextureFolder &folder : folders)
			listed = listed || key(folder.AbsolutePath) == key(own.AbsolutePath);
		if (!listed)
			folders.append(own);
	}
	return folders;
}

// ---------------------------------------------------------------------------------------------

CMemoryDocument *createDemoDocument(const QString &path, QObject *parent)
{
	CMemoryDocument *document = new CMemoryDocument(path, parent);

	NLMTL::CMaterialParams stone = NLMTL::newMaterialParams("stone_wall");
	stone.Version = NLMTL::ScriptVersion14;
	stone.cDiffuse = NLMTL::CColorF(0.62f, 0.58f, 0.52f);
	stone.Slots[0].Kind = NLMTL::TexMapBitmap;
	stone.Slots[0].Name = "Map #1";
	stone.Slots[0].File = "R:\\graphics\\stuff\\decors\\_textures\\stone_wall.tga";
	const TMaterialId stoneId = document->addMaterial(stone);

	NLMTL::CMaterialParams glass = NLMTL::newMaterialParams("glass");
	glass.Version = NLMTL::ScriptVersion14;
	glass.cDiffuse = NLMTL::CColorF(0.35f, 0.55f, 0.85f);
	glass.bAlphaBlend = true;
	NLMTL::applyAlphaPreset(glass, NLMTL::AlphaPresetBlend);
	glass.pOpacity = 0.5f;
	glass.Slots[0].Enabled = false;
	document->addMaterial(glass);

	NLMTL::CMaterialParams water = NLMTL::newMaterialParams("water_surface");
	NLMTL::applyShaderType(water, NLMTL::ShaderWater);
	water.cDiffuse = NLMTL::CColorF(0.2f, 0.4f, 0.5f);
	document->addMaterial(water);

	QVector<NLMTL::CMaterialParams> subs;
	NLMTL::CMaterialParams roof = NLMTL::newMaterialParams("roof_tiles");
	roof.Version = NLMTL::ScriptVersion14;
	roof.cDiffuse = NLMTL::CColorF(0.66f, 0.25f, 0.18f);
	roof.Slots[0].Enabled = false;
	subs << roof;
	NLMTL::CMaterialParams door = NLMTL::newMaterialParams("door_wood");
	door.Version = NLMTL::ScriptVersion14;
	door.cDiffuse = NLMTL::CColorF(0.45f, 0.3f, 0.16f);
	door.Slots[0].Kind = NLMTL::TexMapMultiBitmap;
	door.Slots[0].Name = "Map #4";
	door.Slots[0].MultiFiles[0] = "R:\\graphics\\stuff\\decors\\_textures\\door_spring.tga";
	door.Slots[0].MultiFiles[1] = "R:\\graphics\\stuff\\decors\\_textures\\door_winter.tga";
	subs << door;
	NLMTL::CMaterialParams window = NLMTL::newMaterialParams("window_trim");
	window.Version = NLMTL::ScriptVersion14;
	NLMTL::applyShaderType(window, NLMTL::ShaderUserColor);
	window.cUserColor = NLMTL::CColorF(0.9f, 0.8f, 0.2f);
	window.Slots[0].Enabled = false;
	subs << window;
	const TMaterialId building = document->addMultiSub("building", subs);

	NLMTL::CMaterialParams standard;
	standard.Kind = NLMTL::MaterialOther;
	standard.Name = "legacy_standard";
	document->addMaterial(standard);

	NLMTL::CMaterialParams locked = NLMTL::newMaterialParams("locked_trim");
	locked.Version = NLMTL::ScriptVersion14;
	locked.cDiffuse = NLMTL::CColorF(0.3f, 0.6f, 0.3f);
	locked.Slots[0].Enabled = false;
	const TMaterialId lockedId = document->addMaterial(locked);
	document->setReadOnly(lockedId, QStringLiteral("This material's texture paths are kept in a part of the file the editor does not write."));

	// two balls: the stone one, and one in the three bands of the building
	NLMISC::CMatrix left;
	left.identity();
	left.setPos(NLMISC::CVector(-0.6f, 0.f, 0.f));
	document->addNode("stone_ball", buildSphereMesh(0.5f, 32, 16, testObjectMaterial()), left, std::vector<TMaterialId>(1, stoneId));
	NLMISC::CMatrix right;
	right.identity();
	right.setPos(NLMISC::CVector(0.6f, 0.f, 0.f));
	const QVector<TMaterialId> parts = document->subMaterialIds(building);
	document->addNode("building_ball", buildBandedSphereMesh(0.5f, 32, 16, std::vector<NL3D::CMaterial>(parts.size(), testObjectMaterial())), right,
	    std::vector<TMaterialId>(parts.begin(), parts.end()));
	return document;
}
