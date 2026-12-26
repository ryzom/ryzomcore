/**
 * \file document_binding.cpp
 * \brief The editing interfaces of the panels and the view (edit_interfaces.h) on the document
 * model of doc/: CSession, CDocument and its material nodes.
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
#include <QSet>
#include <QUndoStack>

#include "ui/document_binding.h"
#include "doc/path_text.h"
#include "viewport/particle_preview.h"
#include "viewport/preview_material.h"

#include "doc/backend_max.h"
#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/session.h"

#include <nel/misc/path.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

namespace {

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

QString problemText(const NLMTLDOC::SProblem &problem)
{
	return problem.Remedy.isEmpty() ? problem.Text : problem.Text + " " + problem.Remedy;
}

/// A texture of a preview build (absolute names, empty for a miss) as the editor's preview texture.
NL3D::ITexture *previewOf(NL3D::ITexture *texture)
{
	if (!texture)
		return nullptr;
	if (NL3D::CTextureBlend *blend = dynamic_cast<NL3D::CTextureBlend *>(texture))
	{
		// the day and night maps of a water
		for (uint k = 0; k < 2; ++k)
		{
			NL3D::ITexture *part = blend->getBlendtexture(k);
			if (part)
				blend->setBlendTexture(k, previewOf(part));
		}
		return blend;
	}
	if (NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		for (uint face = 0; face < 6; ++face)
		{
			NL3D::ITexture *faceTexture = cube->getTexture((NL3D::CTextureCube::TFace)face);
			if (faceTexture)
				cube->setTexture((NL3D::CTextureCube::TFace)face, previewOf(faceTexture));
		}
		return cube;
	}
	if (NL3D::CTextureMultiFile *multi = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
	{
		// An empty entry is a set without a file or a file that does not resolve: either way the view
		// draws the file of ID 1 for that set (CTextureMultiFile::getTexIndex), as the game does; the
		// slot names the missing file and says so, and the document lists it as a problem
		std::vector<std::string> paths(multi->getNumFileName());
		for (uint i = 0; i < paths.size(); ++i)
			paths[i] = multi->getFileName(i);
		CPreviewMultiTexture *result = new CPreviewMultiTexture();
		(NL3D::ITexture &)*result = (NL3D::ITexture &)*multi;
		result->setEntries(paths, std::vector<bool>(paths.size(), false));
		return result;
	}
	if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
	{
		NL3D::ITexture *result;
		if (file->getFileName().empty())
			result = new CPlaceholderTexture();
		else
			result = new CPreviewTextureFile(file->getFileName());
		(NL3D::ITexture &)*result = (NL3D::ITexture &)*file;
		return result;
	}
	return texture;
}

} // namespace

void usePreviewTextures(NL3D::CMaterial &material)
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture((uint8)stage);
		NL3D::ITexture *replaced = previewOf(texture);
		if (replaced != texture)
			material.setTexture((uint8)stage, replaced);
	}
}

// ---------------------------------------------------------------------------------------------
// CDocumentEditTarget

CDocumentEditTarget::CDocumentEditTarget(CDocumentBindingDocument *owner, NLMTLDOC::TNodeId node)
    : m_Owner(owner)
    , m_Node(node)
{
}

NLMTLDOC::CDocument *CDocumentEditTarget::document() const
{
	return m_Owner->document();
}

QString CDocumentEditTarget::title() const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	if (!node)
		return QString();
	const QString name = node->name().isEmpty() ? QString("(no name)") : node->name();
	const std::vector<NLMTLDOC::TNodeId> parents = doc->parents(m_Node);
	if (parents.empty())
		return name;
	const NLMTLDOC::CMaterialNode *parent = doc->node(parents.front());
	if (!parent)
		return name;
	for (const NLMTLDOC::SSubSlot &slot : parent->subSlots())
	{
		if (slot.Child == m_Node)
			return QString("%1 (%2, ID %3)").arg(name, parent->name(), QString::number(slot.Slot + 1));
	}
	return QString("%1 (%2)").arg(name, parent->name());
}

const NLMTL::CMaterialParams &CDocumentEditTarget::params() const
{
	static const NLMTL::CMaterialParams s_None;
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	return node ? node->params() : s_None;
}

QString CDocumentEditTarget::readOnlyReason() const
{
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
		return QString("The scene is not open any more.");
	QString reason;
	if (doc->canEdit(m_Node, &reason))
		return QString();
	return reason.isEmpty() ? QString("The material cannot be edited.") : reason;
}

bool CDocumentEditTarget::isFileReadOnly() const
{
	const NLMTLDOC::CDocument *doc = document();
	return doc && doc->isLoaded() && !doc->reloading() && doc->openedReadOnly();
}

QString CDocumentEditTarget::viewText(QString *label) const
{
	// a LightMap material: with the Lightmaps switch off (or unavailable for the model) its Normal stand-in (doc/: lightmaps built
	// with the normal shader), lit by the lights of the view; on, the lightmaps of the preview
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	if (!node || node->kind() != NLMTLDOC::NodeNel || node->params().iShaderType != NLMTL::ShaderLightMap)
		return QString();
	QString line, words;
	if (!m_Owner->m_ViewLightmapsUnavailable.isEmpty())
	{
		line = QString("The view shows this material without its lightmaps, as a Normal material lit by the lights of the view: Lightmaps cannot "
		               "be shown for this scene (%1).")
		           .arg(m_Owner->m_ViewLightmapsUnavailable);
		words = "Shown without lightmaps: none for this scene";
	}
	else if (m_Owner->m_ViewLightmaps)
	{
		line = "Lightmaps is on: the view shows this material with the lightmaps calculated in the background, and the one dynamic light the "
		       "game lets reach them (the camera light, marked LM in the Lights tab).";
		words = "Shown with its lightmaps";
	}
	else
	{
		line = "Lightmaps is off: the view shows this material without its lightmaps, as a Normal material lit by the lights of the view. Switch "
		       "Lightmaps on in the Lights tab to see the lightmaps, calculated in the background.";
		words = "Shown without lightmaps: Lightmaps is off";
	}
	if (!node->params().Slots[0].Enabled || node->params().Slots[0].Kind == NLMTL::TexMapNone)
		line += " It has no texture in texture slot 1: with Lightmaps on, the view draws it with a white "
		        "texture in its place.";
	if (label)
		*label = words;
	return line;
}

void CDocumentEditTarget::collectProblems(QStringList &lines, QVector<int> &levels, QStringList *details, QStringList *labels) const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	if (!node)
		return;
	// the full message behind the last line (the rules of a texture path), or its few words
	const auto put = [&lines](QStringList *entries, const QString &text) {
		if (!entries)
			return;
		while (entries->size() < lines.size())
			entries->append(QString());
		entries->last() = text;
	};
	// what keeps a read-only model from being edited (a damaged sidecar) is told with each material
	if (doc->readOnly())
	{
		for (const NLMTLDOC::SProblem &problem : doc->messages())
		{
			if (problem.Severity == NLMTLDOC::SeverityError)
			{
				lines << problemText(problem);
				levels.append(ProblemError);
				put(details, problem.Detail);
				put(labels, problem.Label);
			}
		}
	}
	// information too
	for (const NLMTLDOC::SProblem &problem : node->problems())
	{
		lines << problemText(problem);
		levels.append(problem.Severity == NLMTLDOC::SeverityError ? ProblemError : (problem.Severity == NLMTLDOC::SeverityWarning ? ProblemWarning : ProblemInformation));
		put(details, problem.Detail);
		put(labels, problem.Label);
	}
	QString viewLabel;
	const QString view = viewText(&viewLabel);
	if (!view.isEmpty())
	{
		lines << view;
		levels.append(ProblemInformation);
		put(labels, viewLabel);
	}
	// a water shape the parameters give none for
	for (std::map<int, CDocumentBindingDocument::SWaterView>::const_iterator it = m_Owner->m_Water.begin(); it != m_Owner->m_Water.end(); ++it)
	{
		if (!it->second.Error.isEmpty() && doc->waterMaterial(it->first) == m_Node)
		{
			lines << QString("The view cannot show the water of node '%1': %2").arg(doc->shapes()[it->first].Name, it->second.Error);
			levels.append(ProblemError);
			put(labels, "The view cannot show its water");
		}
	}
	for (QStringList *entries : { details, labels })
		while (entries && entries->size() < lines.size())
			entries->append(QString());
}

QStringList CDocumentEditTarget::problems() const
{
	QStringList lines;
	QVector<int> levels;
	collectProblems(lines, levels);
	return lines;
}

QVector<int> CDocumentEditTarget::problemLevels() const
{
	QStringList lines;
	QVector<int> levels;
	collectProblems(lines, levels);
	return levels;
}

QStringList CDocumentEditTarget::problemDetails() const
{
	QStringList lines;
	QVector<int> levels;
	QStringList details;
	collectProblems(lines, levels, &details);
	return details;
}

QStringList CDocumentEditTarget::problemLabels() const
{
	QStringList lines;
	QVector<int> levels;
	QStringList labels;
	collectProblems(lines, levels, nullptr, &labels);
	return labels;
}

STextureResolution CDocumentEditTarget::resolveTexture(const std::string &authored) const
{
	STextureResolution resolution;
	if (authored.empty())
	{
		resolution.Message = "No file is set.";
		return resolution;
	}
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
	{
		resolution.Message = "The scene is not open any more.";
		return resolution;
	}
	// the rules the document builds the view's materials with (an assimp model's own folder too)
	NLPIPELINE::CAssetPathResult result = doc->resolveTexture(authored);
	if (!result.ok())
	{
		// the folders may have changed since they were listed
		m_Owner->docSession()->forgetListings();
		result = doc->resolveTexture(authored);
	}
	if (result.ok())
		resolution.Path = fromStd(result.Path);
	resolution.Message = fromStd(result.Message);
	if (!result.ok() && !result.Remedy.empty())
		resolution.Message += " " + fromStd(result.Remedy);
	return resolution;
}

bool CDocumentEditTarget::canChangeTexture(uint slot, STextureChange::TKind kind, QString &reason) const
{
	reason = readOnlyReason();
	if (!reason.isEmpty())
		return false;
	if (slot >= NLMTL::NumTextureSlots)
	{
		reason = "There is no such texture slot.";
		return false;
	}
	NLMTLDOC::CDocument *doc = document();
	const NLMTL::CTextureSlot &texture = params().Slots[slot];
	const bool otherKind = texture.Kind == NLMTL::TexMapCube || texture.Kind == NLMTL::TexMapUnsupported;
	// a .max file's texmap of another kind is not cleared or replaced: the editor does not change it there
	const QString otherKindOfMax = texture.Kind == NLMTL::TexMapCube ? QString("The editor does not change a cube map of a .max file: change it in 3ds Max.")
	                                                                 : QString("The editor does not change a texmap of this kind in a .max file: change it in 3ds Max.");
	switch (kind)
	{
	case STextureChange::SetKind:
		if (texture.Kind != NLMTL::TexMapBitmap && texture.Kind != NLMTL::TexMapMultiBitmap)
		{
			reason = "Only a Bitmap or a Multi Bitmap can be switched.";
			return false;
		}
		return doc->canEditParam(m_Node, NLMTL::CParamKey(NLMTL::textureParam(slot), NLMTL::TexFieldKind), &reason);
	case STextureChange::SetMultiFile:
	case STextureChange::ClearMultiFile:
		if (texture.Kind != NLMTL::TexMapMultiBitmap)
		{
			reason = "The slot holds no Multi Bitmap.";
			return false;
		}
		return doc->canEditParam(m_Node, NLMTL::CParamKey(NLMTL::textureParam(slot), NLMTL::TexFieldMultiFile1), &reason);
	case STextureChange::Clear:
		if (texture.Kind == NLMTL::TexMapNone)
		{
			reason = "The slot is empty.";
			return false;
		}
		if (otherKind && doc->kind() == NLMTLDOC::DocumentMax)
		{
			reason = otherKindOfMax;
			return false;
		}
		return doc->canEditParam(m_Node, NLMTL::CParamKey(NLMTL::textureParam(slot), NLMTL::TexFieldKind), &reason);
	default:
		if (otherKind)
		{
			reason = doc->kind() == NLMTLDOC::DocumentMax ? otherKindOfMax : QString("The slot holds a texmap of another kind; clear it first.");
			return false;
		}
		if (!doc->canEditParam(m_Node, NLMTL::CParamKey(NLMTL::textureParam(slot), NLMTL::TexFieldFile), &reason))
		{
			// an empty slot of a .max file takes no new map: the writer's refusal of that (max_writer.cpp, "the slot holds
			// no texmap") in the words of an artist; another refusal stays as it is
			if (texture.Kind == NLMTL::TexMapNone && doc->kind() == NLMTLDOC::DocumentMax && reason.contains("the slot holds no texmap"))
				reason = isStandardInPlace() ? QString("The Diffuse map slot is empty: put a Bitmap into it in 3ds Max, then choose its file here.")
				                             : QString("Texture %1 has no map: add a Bitmap to the slot in 3ds Max, "
				                                       "then choose its file here.")
				                                   .arg(slot + 1);
			return false;
		}
		return true;
	}
}

bool CDocumentEditTarget::canEditParam(const NLMTL::CParamKey &key, QString &reason) const
{
	// the document says it per parameter: its script version, an animation in the file, what the
	// backend can write
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
	{
		reason = "The scene is not open any more.";
		return false;
	}
	return doc->canEditParam(m_Node, key, &reason);
}

QString CDocumentEditTarget::placementNote(uint slot) const
{
	// what the export of this kind of file makes of the keys of the placement (IBackend::placementAnimationNote)
	NLMTLDOC::CDocument *doc = document();
	return doc ? QString::fromStdString(doc->placementNote(m_Node, slot)) : QString();
}

void CDocumentEditTarget::refused(const QString &error)
{
	if (!error.isEmpty())
		emit editRefused(error);
}

void CDocumentEditTarget::requestEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, const SInteraction &interaction)
{
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
		return;
	QString error;
	switch (interaction.Phase)
	{
	case SInteraction::Begin: {
		SGesture gesture;
		gesture.Interaction = doc->newInteraction();
		gesture.Key = key;
		gesture.Start = NLMTL::getValue(params(), key);
		gesture.HasStart = true;
		m_Interactions.insert(interaction.Id, gesture);
		return;
	}
	case SInteraction::End:
		m_Interactions.remove(interaction.Id);
		return;
	case SInteraction::Cancel: {
		// The value stored when the gesture began goes back through the gesture's interaction: the
		// command it merged into ends where it started and leaves the stack (no step, the clean state
		// back), whatever the control showed of the value
		const SGesture gesture = m_Interactions.take(interaction.Id);
		if (gesture.HasStart && !doc->setParam(m_Node, gesture.Key, gesture.Start, gesture.Interaction, &error))
			refused(error);
		return;
	}
	case SInteraction::Update: {
		SGesture &gesture = m_Interactions[interaction.Id];
		if (gesture.Interaction == 0)
		{
			gesture.Interaction = doc->newInteraction();
			gesture.Key = key;
		}
		if (!doc->setParam(m_Node, key, value, gesture.Interaction, &error))
			refused(error);
		return;
	}
	default:
		if (!doc->setParam(m_Node, key, value, 0, &error))
			refused(error);
		return;
	}
}

void CDocumentEditTarget::requestPreset(TPresetKind kind, sint32 value)
{
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
		return;
	QString error;
	bool done = false;
	switch (kind)
	{
	case PresetAlpha:
		done = doc->applyAlphaPreset(m_Node, (NLMTL::TAlphaPreset)value, &error);
		break;
	case PresetStage:
		done = doc->applyStagePreset(m_Node, value, &error);
		break;
	default:
		done = doc->setShaderType(m_Node, value, &error);
		break;
	}
	if (!done)
		refused(error);
}

bool CDocumentEditTarget::authoredOf(const QString &absolutePath, std::string &authored, QString &error) const
{
	// the string a .max file stores: 'R:\graphics\<relative path>' with the case of the file system; a file
	// chosen now may be newer than the folder listings
	m_Owner->docSession()->forgetListings();
	const NLPIPELINE::CAssetPathResult result = m_Owner->docSession()->assetPaths().toAuthoredPath(NLMTLDOC::toUtf8(absolutePath));
	if (!result.ok())
	{
		error = fromStd(result.Message) + (result.Remedy.empty() ? QString() : " " + fromStd(result.Remedy));
		return false;
	}
	authored = result.Authored;
	return true;
}

void CDocumentEditTarget::requestTextureChange(const STextureChange &change)
{
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
		return;
	QString error;
	const NLMTL::TParamId param = NLMTL::textureParam(change.Slot);
	switch (change.Kind)
	{
	case STextureChange::SetFile: {
		std::string authored;
		if (!authoredOf(change.AbsolutePath, authored, error))
			break;
		const NLMTL::TTexMapKind kind = params().Slots[change.Slot].Kind;
		if (kind == NLMTL::TexMapBitmap || kind == NLMTL::TexMapMultiBitmap)
		{
			if (!doc->setParam(m_Node, NLMTL::CParamKey(param, NLMTL::TexFieldFile), NLMTL::CParamValue::fromString(authored), 0, &error))
				refused(error);
			return;
		}
		// a new bitmap texmap with its file: one step, checked whole before it is taken
		if (!doc->setTexMapFile(m_Node, change.Slot, authored, &error))
			refused(error);
		return;
	}
	case STextureChange::Clear:
		if (doc->setTexMapKind(m_Node, change.Slot, NLMTL::TexMapNone, &error))
			return;
		break;
	case STextureChange::SetKind:
		if (doc->setTexMapKind(m_Node, change.Slot, change.NewKind, &error))
			return;
		break;
	case STextureChange::SetMultiFile: {
		std::string authored;
		if (!authoredOf(change.AbsolutePath, authored, error))
			break;
		if (doc->setParam(m_Node, NLMTL::CParamKey(param, (NLMTL::TTexField)(NLMTL::TexFieldMultiFile1 + change.MultiIndex)),
		        NLMTL::CParamValue::fromString(authored), 0, &error))
			return;
		break;
	}
	case STextureChange::ClearMultiFile:
		if (doc->setParam(m_Node, NLMTL::CParamKey(param, (NLMTL::TTexField)(NLMTL::TexFieldMultiFile1 + change.MultiIndex)),
		        NLMTL::CParamValue::fromString(std::string()), 0, &error))
			return;
		break;
	}
	refused(error);
}

bool CDocumentEditTarget::isStandardMaterial() const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	return node && node->kind() == NLMTLDOC::NodeStandard;
}

bool CDocumentEditTarget::canConvertToNel(QString &reason) const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	if (node && node->kind() == NLMTLDOC::NodeUnsupported && !node->readOnlyReason().isEmpty())
	{
		// a NeL Material that is not read: why it is not (said once by the panel, which shows that reason already)
		reason = node->readOnlyReason();
		return false;
	}
	if (!node || node->kind() != NLMTLDOC::NodeStandard)
	{
		reason = "Only a Standard material is converted.";
		return false;
	}
	// what the document and its kind of file say of this material: the check the conversion itself makes
	NLMTLDOC::SConvertPlan plan;
	doc->planConvertStandard(m_Node, plan);
	if (!plan.Taken)
		reason = plan.Reason;
	return plan.Taken;
}

QStringList CDocumentEditTarget::convertConsequences() const
{
	NLMTLDOC::CDocument *doc = document();
	NLMTLDOC::SConvertPlan plan;
	if (doc)
		doc->planConvertStandard(m_Node, plan);
	return plan.Taken ? plan.Consequences : QStringList();
}

bool CDocumentEditTarget::paramRange(const NLMTL::CParamKey &key, float &minimum, float &maximum) const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	// only where the material has a range of its own
	return node && node->kind() == NLMTLDOC::NodeStandard && doc->paramRange(m_Node, key, minimum, maximum);
}

bool CDocumentEditTarget::isStandardInPlace(QString *exportText, QString *exportLabel) const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	if (!node || node->kind() != NLMTLDOC::NodeStandard || !doc->capabilities().CanEditStandard || !node->readOnlyReason().isEmpty())
		return false;
	if (exportText || exportLabel)
	{
		// what the export's own path builds of the material as it is now
		if (exportText)
			exportText->clear();
		if (exportLabel)
			exportLabel->clear();
		NL3D::CMaterial built;
		if (doc->buildMaterial(m_Node, NLMTLDOC::TexturesAsExported, built))
		{
			QStringList parts;
			parts << (built.getShader() == NL3D::CMaterial::Specular ? QString("the Specular shader (it has a Specular map that is switched on; the map itself "
			                                                                   "is not exported)")
			                                                         : QString("the Normal shader"));
			parts << (built.getAlphaTest() ? QString("alpha tested (an opacity below 99, or an Opacity map that is switched on beside a Diffuse map that is "
			                                         "switched on and is a Bitmap or a NeL Multi Bitmap; the alpha is that of the diffuse texture and the "
			                                         "opacity)")
			                               : QString("not alpha tested (an opacity of 99 or more, and no Opacity map that is switched on beside a Diffuse map "
			                                         "that is switched on and is a Bitmap or a NeL Multi Bitmap)"));
			QString texture;
			if (const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(built.getTexture(0)))
				texture = QString::fromUtf8(file->getFileName().c_str());
			else if (const NL3D::CTextureMultiFile *multi = dynamic_cast<const NL3D::CTextureMultiFile *>(built.getTexture(0)))
				texture = multi->getNumFileName() > 0 ? QString::fromUtf8(multi->getFileName(0).c_str()) : QString();
			if (texture.isEmpty())
			{
				// why the export takes no texture of its Diffuse map
				const NLMTL::CTextureSlot &diffuse = node->params().Slots[0];
				QString why;
				if (diffuse.Kind == NLMTL::TexMapNone)
					why = "it has no Diffuse map";
				else if (!diffuse.Enabled)
					why = "its Diffuse map is switched off";
				else if (diffuse.Kind == NLMTL::TexMapBitmap || diffuse.Kind == NLMTL::TexMapMultiBitmap)
					why = "its Diffuse map has no file";
				else
					why = "its Diffuse map is no Bitmap and no NeL Multi Bitmap, the two kinds the export takes a texture of";
				parts << QString("no texture (%1)").arg(why);
			}
			else
			{
				parts << QString("the texture '%1' from its Diffuse map").arg(texture);
			}
			if (exportText)
				*exportText = QString("The export makes of it: %1.").arg(parts.join(", "));
			if (exportLabel)
				*exportLabel = QString("%1 shader, %2, %3")
				                   .arg(built.getShader() == NL3D::CMaterial::Specular ? "Specular" : "Normal", built.getAlphaTest() ? "alpha tested" : "no alpha test",
				                       texture.isEmpty() ? QString("no texture") : QString("'%1'").arg(texture));
		}
	}
	return true;
}

void CDocumentEditTarget::requestConvertToNel()
{
	NLMTLDOC::CDocument *doc = document();
	QString error;
	if (doc && !doc->convertStandard(m_Node, &error))
		refused(error);
}

QString CDocumentEditTarget::name() const
{
	NLMTLDOC::CDocument *doc = document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node(m_Node) : nullptr;
	return node ? node->name() : QString();
}

bool CDocumentEditTarget::canRename(QString &reason) const
{
	NLMTLDOC::CDocument *doc = document();
	if (!doc)
	{
		reason = "The scene is not open any more.";
		return false;
	}
	return doc->canRename(m_Node, &reason);
}

void CDocumentEditTarget::requestRename(const QString &name)
{
	// the command of the endpoint's material.rename: one undo step
	NLMTLDOC::CDocument *doc = document();
	QString error;
	if (doc && !doc->rename(m_Node, name, &error))
		refused(error.isEmpty() ? QString("The material was not renamed.") : error);
}

// ---------------------------------------------------------------------------------------------
// CDocumentMaterialList

QString CDocumentEditTarget::useText() const
{
	NLMTLDOC::CDocument *doc = document();
	return doc && doc->node(m_Node) ? doc->materialUseText(m_Node) : QString();
}

CDocumentMaterialList::CDocumentMaterialList(CDocumentBindingDocument *owner)
    : IMaterialList(owner)
    , m_Owner(owner)
{
}

QVector<TMaterialId> CDocumentMaterialList::topLevel() const
{
	QVector<TMaterialId> ids;
	if (NLMTLDOC::CDocument *doc = m_Owner->document())
	{
		for (NLMTLDOC::TNodeId id : doc->topLevel())
			ids.append(id);
	}
	return ids;
}

QVector<TMaterialId> CDocumentMaterialList::allMaterials() const
{
	QVector<TMaterialId> ids;
	if (NLMTLDOC::CDocument *doc = m_Owner->document())
	{
		for (NLMTLDOC::TNodeId id : doc->materialList())
			ids.append(id);
	}
	return ids;
}

bool CDocumentMaterialList::isOnNode(TMaterialId id) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
		return false;
	if (!m_OnNodeKnown)
	{
		// every material a node or a primitive has now, read once for the whole list
		m_OnNode.clear();
		for (NLMTLDOC::TSceneNodeId node : doc->sceneNodeIds())
		{
			for (NLMTLDOC::TNodeId material : doc->sceneNode(node)->materials())
				m_OnNode.insert(material);
		}
		m_OnNodeKnown = true;
	}
	return m_OnNode.count((NLMTLDOC::TNodeId)id) != 0;
}

bool CDocumentMaterialList::isMultiSub(TMaterialId id) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)id) : nullptr;
	return node && node->kind() == NLMTLDOC::NodeMultiSub;
}

QString CDocumentMaterialList::useText(TMaterialId id) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc && doc->node((NLMTLDOC::TNodeId)id) ? doc->materialUseText((NLMTLDOC::TNodeId)id) : QString();
}

SNote CDocumentMaterialList::emptyNote() const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc || doc->zones().empty())
		return SNote();
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->TakesMaterial)
			return SNote();
	const size_t held = doc->materialList().size();
	QString text = QString("No node of this scene takes a material: its patches are landscape zones, which take their look from the tiles and colors "
	                       "painted on them.");
	if (held != 0)
		text += QString(" The %1 %2 the scene holds elsewhere (3ds Max's Material Editor slots, the scene material library) %3 not listed.")
		            .arg(held)
		            .arg(held == 1 ? "material" : "materials", held == 1 ? "is" : "are");
	return SNote(ProblemInformation, "Landscape zones take no materials", text);
}

bool CDocumentMaterialList::entry(TMaterialId id, SMaterialEntry &out) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)id) : nullptr;
	if (!node)
		return false;
	out = SMaterialEntry();
	out.Id = id;
	out.Name = node->name();
	switch (node->kind())
	{
	case NLMTLDOC::NodeMultiSub:
		out.Kind = SMaterialEntry::KindMultiSub;
		break;
	case NLMTLDOC::NodeNel:
		out.Kind = SMaterialEntry::KindNel;
		break;
	default:
		out.Kind = SMaterialEntry::KindStandard;
		break;
	}
	// the sample of a Multi/Sub-Object shows its sub-materials; a texture file changed on disk draws the sample again
	out.Revision = node->revision() + m_Owner->m_DiskRevisions.value((NLMTLDOC::TNodeId)id);
	for (const NLMTLDOC::SSubSlot &slot : node->subSlots())
	{
		if (const NLMTLDOC::CMaterialNode *child = doc->node(slot.Child))
			out.Revision += child->revision() + m_Owner->m_DiskRevisions.value(slot.Child);
	}
	QString reason;
	if (node->kind() != NLMTLDOC::NodeMultiSub && !doc->canEdit(node->id(), &reason))
	{
		out.ReadOnly = true;
		out.Problem = reason;
	}
	else if (!node->problems().empty() && node->worstSeverity() != NLMTLDOC::SeverityInfo)
	{
		out.Problem = problemText(node->problems().front());
	}
	const std::vector<NLMTLDOC::TNodeId> parents = doc->parents(node->id());
	if (!parents.empty())
	{
		out.Parent = parents.front();
		if (const NLMTLDOC::CMaterialNode *parent = doc->node(parents.front()))
		{
			const std::vector<NLMTLDOC::SSubSlot> &slots_ = parent->subSlots();
			for (size_t i = 0; i < slots_.size(); ++i)
			{
				if (slots_[i].Child == node->id())
					out.ParentSlot = (int)i;
			}
		}
	}
	return true;
}

QVector<SSubMaterialSlot> CDocumentMaterialList::subMaterials(TMaterialId multi) const
{
	QVector<SSubMaterialSlot> result;
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)multi) : nullptr;
	if (!node || node->kind() != NLMTLDOC::NodeMultiSub)
		return result;
	const std::vector<NLMTLDOC::SSubSlot> &slots_ = node->subSlots();
	for (size_t i = 0; i < slots_.size(); ++i)
	{
		SSubMaterialSlot slot;
		slot.Slot = (int)i;
		// the ids the legacy panel shows count from 1: the stored material id, else the stored slot
		slot.StoredId = (slots_[i].MaterialId >= 0 ? slots_[i].MaterialId : slots_[i].Slot) + 1;
		slot.Material = slots_[i].Child;
		slot.HasEnable = slots_[i].HasEnable;
		slot.Enabled = slots_[i].Enabled;
		result.append(slot);
	}
	return result;
}

bool CDocumentMaterialList::canEditStructure(TMaterialId multi, QString &reason) const
{
	Q_UNUSED(multi);
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
		return false;
	if (doc->readOnly())
	{
		reason = doc->readOnlyReason();
		return false;
	}
	if (!doc->capabilities().CanEditSubMaterials)
	{
		reason = doc->capabilities().SubMaterialsUnavailable;
		return false;
	}
	return true;
}

void CDocumentMaterialList::requestSubMaterialEnabled(TMaterialId multi, int slot, bool enabled)
{
	// the switches take edits only with structural edits (canEditStructure), which no backend makes:
	// the panel offers none
	Q_UNUSED(multi);
	Q_UNUSED(slot);
	Q_UNUSED(enabled);
}

IMaterialEditTarget *CDocumentMaterialList::editTarget(TMaterialId id)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)id) : nullptr;
	if (!node || node->kind() == NLMTLDOC::NodeMultiSub)
		return nullptr;
	return m_Owner->target(node->id());
}

bool CDocumentMaterialList::previewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	return viewMaterial(id, material, error, false);
}

bool CDocumentMaterialList::sampleMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	return viewMaterial(id, material, error, true);
}

bool CDocumentMaterialList::viewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error, bool sample)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)id) : nullptr;
	if (!node)
	{
		error = "There is no such material.";
		return false;
	}
	if (node->kind() == NLMTLDOC::NodeMultiSub)
	{
		if (node->subSlots().empty())
		{
			error = "The Multi/Sub-Object has no sub-material.";
			return false;
		}
		return viewMaterial(node->subSlots().front().Child, material, error, sample);
	}
	if (!(sample ? doc->buildSampleMaterial(node->id(), NLMTLDOC::TexturesForPreview, material, &error)
	             : doc->buildMaterial(node->id(), NLMTLDOC::TexturesForPreview, material, &error)))
		return false;
	usePreviewTextures(material);
	// The material of a water shape is not drawn as a material: the water shape takes its maps. Its
	// stages modulated together (as a water material in a Multi/Sub-Object is drawn) are near black,
	// so the sample shows the day environment map the water reflects, unlit.
	for (int shape = 0; shape < (int)doc->shapes().size(); ++shape)
	{
		if (doc->waterMaterial(shape) != node->id())
			continue;
		NLMISC::CSmartPtr<NL3D::ITexture> day = material.getTexture(0);
		material.initUnlit();
		material.setAlphaTest(false);
		material.setTexture(0, day);
		break;
	}
	return true;
}

bool CDocumentMaterialList::previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::CMaterialNode *node = doc ? doc->node((NLMTLDOC::TNodeId)id) : nullptr;
	if (!node || node->kind() == NLMTLDOC::NodeMultiSub)
	{
		error = node ? QString("A Multi/Sub-Object builds no material of its own.") : QString("There is no such material.");
		return false;
	}
	if (!doc->buildLightmapMaterial(node->id(), NLMTLDOC::TexturesForPreview, material, &error))
		return false;
	usePreviewTextures(material);
	return true;
}

// ---------------------------------------------------------------------------------------------
// CDocumentBindingScene

CDocumentBindingScene::CDocumentBindingScene(CDocumentBindingDocument *owner)
    : IEditorScene(owner)
    , m_Owner(owner)
{
}

std::vector<quint32> CDocumentBindingScene::topLevel() const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? std::vector<quint32>(doc->sceneTopLevel().begin(), doc->sceneTopLevel().end()) : std::vector<quint32>();
}

std::vector<quint32> CDocumentBindingScene::nodeIds() const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
		return std::vector<quint32>();
	const std::vector<NLMTLDOC::TSceneNodeId> ids = doc->sceneNodeIds();
	return std::vector<quint32>(ids.begin(), ids.end());
}

const NLMTLDOC::SSceneNode *CDocumentBindingScene::node(quint32 id) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)id) : nullptr;
}

std::vector<quint32> CDocumentBindingScene::selectedNodes() const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? std::vector<quint32>(doc->selectedNodes().begin(), doc->selectedNodes().end()) : std::vector<quint32>();
}

void CDocumentBindingScene::selectNodes(const std::vector<quint32> &nodes, TMaterialId material)
{
	if (NLMTLDOC::CDocument *doc = m_Owner->document())
		doc->selectNodes(std::vector<NLMTLDOC::TSceneNodeId>(nodes.begin(), nodes.end()), (NLMTLDOC::TNodeId)material);
}

TMaterialId CDocumentBindingScene::currentMaterial() const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? (TMaterialId)doc->currentMaterial() : 0;
}

void CDocumentBindingScene::setCurrentMaterial(TMaterialId id)
{
	if (NLMTLDOC::CDocument *doc = m_Owner->document())
		doc->setCurrentMaterial((NLMTLDOC::TNodeId)id);
}

bool CDocumentBindingScene::canAssign(quint32 node, int primitive, TMaterialId material, QString &reason) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		reason = "The scene is not open any more.";
		return false;
	}
	return doc->canAssignMaterial((NLMTLDOC::TSceneNodeId)node, (sint)primitive, (NLMTLDOC::TNodeId)material, &reason);
}

bool CDocumentBindingScene::assign(const std::vector<quint32> &nodes, TMaterialId material, int primitive, QString &error)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		error = "The scene is not open any more.";
		return false;
	}
	return doc->assignMaterial(std::vector<NLMTLDOC::TSceneNodeId>(nodes.begin(), nodes.end()), (NLMTLDOC::TNodeId)material, (sint)primitive, &error);
}

const NLMTLDOC::CNodePropValues *CDocumentBindingScene::nodeProps(quint32 node) const
{
	// (a model whose kind of file stores no node properties has none to show)
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc && doc->capabilities().CanEditNodeProps ? doc->nodeProps((NLMTLDOC::TSceneNodeId)node) : nullptr;
}

bool CDocumentBindingScene::nodePropsEdited(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc && doc->nodePropsEdited((NLMTLDOC::TSceneNodeId)node);
}

bool CDocumentBindingScene::canEditNodeProp(quint32 node, NLSCENEPROPS::TNodeProp prop, QString &reason) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		reason = "No model is open.";
		return false;
	}
	return doc->canEditNodeProp((NLMTLDOC::TSceneNodeId)node, prop, &reason);
}

bool CDocumentBindingScene::isFileReadOnly() const
{
	const NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc && doc->isLoaded() && !doc->reloading() && doc->openedReadOnly();
}

bool CDocumentBindingScene::setNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value,
    const SInteraction &interaction, QString &error)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		error = "No model is open.";
		return false;
	}
	const std::vector<NLMTLDOC::TSceneNodeId> ids(nodes.begin(), nodes.end());
	switch (interaction.Phase)
	{
	case SInteraction::Begin:
		m_Gestures.insert(interaction.Id, doc->newInteraction());
		return true;
	case SInteraction::End:
		m_Gestures.remove(interaction.Id);
		return true;
	case SInteraction::Cancel:
		// every property back to what it was before the gesture, and no step left of it
		doc->cancelNodePropEdits(m_Gestures.take(interaction.Id));
		return true;
	case SInteraction::Update: {
		int &gesture = m_Gestures[interaction.Id];
		if (gesture == 0)
			gesture = doc->newInteraction();
		return doc->setNodeProp(ids, prop, value, gesture, &error);
	}
	default:
		return doc->setNodeProp(ids, prop, value, 0, &error);
	}
}

bool CDocumentBindingScene::resetNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, QString &error)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		error = "No model is open.";
		return false;
	}
	return doc->resetNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(nodes.begin(), nodes.end()), prop, &error);
}

bool CDocumentBindingScene::nodePropEditChanges(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
    QString &reason, bool *keepsStored) const
{
	if (keepsStored)
		*keepsStored = false;
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		reason = "No model is open.";
		return false;
	}
	int changes = 0;
	QString unchanged;
	if (!doc->checkNodePropEdit(std::vector<NLMTLDOC::TSceneNodeId>(nodes.begin(), nodes.end()), prop, value, &reason, &changes, &unchanged, keepsStored))
		return false;
	if (changes > 0)
		return true;
	// taken, and nothing would change
	if (!unchanged.isEmpty())
		reason = unchanged;
	else
		reason = value ? QString("The nodes hold this value already.") : QString("Nothing is stored: the export uses the default already.");
	return false;
}

bool CDocumentBindingScene::resetNodeProps(const std::vector<quint32> &nodes, const std::vector<NLSCENEPROPS::TNodeProp> &props, QString &error)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		error = "No model is open.";
		return false;
	}
	return doc->resetNodeProps(std::vector<NLMTLDOC::TSceneNodeId>(nodes.begin(), nodes.end()), props, &error);
}

std::vector<NLMTLDOC::SNodePropProblem> CDocumentBindingScene::nodePropProblems(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? doc->nodePropProblems((NLMTLDOC::TSceneNodeId)node) : std::vector<NLMTLDOC::SNodePropProblem>();
}

QString CDocumentBindingScene::nodePropNote(quint32 node, NLSCENEPROPS::TNodeProp prop) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? doc->nodePropNote((NLMTLDOC::TSceneNodeId)node, prop) : QString();
}

QString CDocumentBindingScene::nodePropConsequence(quint32 node, NLSCENEPROPS::TNodeProp prop) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? doc->nodePropConsequence((NLMTLDOC::TSceneNodeId)node, prop) : QString();
}

bool CDocumentBindingScene::canRenameNode(quint32 node, QString &reason) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		reason = "No model is open.";
		return false;
	}
	return doc->canRenameSceneNode((NLMTLDOC::TSceneNodeId)node, &reason);
}

bool CDocumentBindingScene::checkRenameNode(quint32 node, const QString &name, QString &reason, int *references, QStringList *consequences,
    int *general) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		reason = "No model is open.";
		return false;
	}
	return doc->checkSceneNodeRename((NLMTLDOC::TSceneNodeId)node, name, &reason, references, consequences, general);
}

bool CDocumentBindingScene::renameNode(quint32 node, const QString &name, QString &error, QStringList *consequences)
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
	{
		error = "No model is open.";
		return false;
	}
	return doc->renameSceneNode((NLMTLDOC::TSceneNodeId)node, name, &error, consequences);
}

bool CDocumentBindingScene::nodeNameEdited(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc && doc->sceneNodeNameEdited((NLMTLDOC::TSceneNodeId)node);
}

QStringList CDocumentBindingScene::nodeNameNotes(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	return doc ? doc->sceneNodeNameNotes((NLMTLDOC::TSceneNodeId)node) : QStringList();
}

namespace {

/// The kind of helper the view draws for each marker of a node (a bit of SSceneNode::Helpers), and its color. The one
/// table that ties the markers of the document to the helpers of the view: a marker added to TSceneHelperKind gets
/// its row here, and its category follows from the kind (helperShowCategory)
struct SMarkerKind
{
	uint32 Bit;
	THelperKind Kind;
	NLMISC::CRGBA Color;
};
const SMarkerKind s_MarkerKinds[] = {
	{ NLMTLDOC::SceneHelperCamera, HelperCamera, NLMISC::CRGBA(205, 210, 220) },
	{ NLMTLDOC::SceneHelperDummy, HelperDummy, NLMISC::CRGBA(190, 196, 208) },
	{ NLMTLDOC::SceneHelperTarget, HelperTarget, NLMISC::CRGBA(205, 210, 220) },
	{ NLMTLDOC::SceneHelperBone, HelperBone, NLMISC::CRGBA(240, 228, 150) },
	{ NLMTLDOC::SceneHelperBoneRoot, HelperBoneRoot, NLMISC::CRGBA(255, 150, 50) },
	{ NLMTLDOC::SceneHelperBoneScale, HelperBoneScale, NLMISC::CRGBA(80, 205, 195) },
	{ NLMTLDOC::SceneHelperPivot, HelperPivot, NLMISC::CRGBA(175, 125, 235) },
	{ NLMTLDOC::SceneHelperInstance, HelperInstance, NLMISC::CRGBA(130, 195, 255) },
	{ NLMTLDOC::SceneHelperParticles, HelperParticles, NLMISC::CRGBA(255, 165, 60) },
	{ NLMTLDOC::SceneHelperLigo, HelperLigo, NLMISC::CRGBA(150, 225, 150) },
	{ NLMTLDOC::SceneHelperLodLevel, HelperLodLevel, NLMISC::CRGBA(235, 235, 235) },
};

/// The categories of the view filter the markers of a mask are shown with
uint32 markerCategories(uint32 helpers)
{
	uint32 categories = 0;
	for (const SMarkerKind &marker : s_MarkerKinds)
		if (helpers & marker.Bit)
			categories |= showBit(helperShowCategory(marker.Kind));
	return categories;
}

/// Whether a category is one of markers, which the editor reads of a .max file (and those of the levels of multi-LOD shapes of a
/// glTF of the converter)
bool isMarkerCategory(TShowCategory category)
{
	for (const SMarkerKind &marker : s_MarkerKinds)
		if (helperShowCategory(marker.Kind) == category)
			return true;
	return false;
}

/// The markers a category shows (TSceneHelperKind bits)
uint32 markerBitsOf(TShowCategory category)
{
	uint32 bits = 0;
	for (const SMarkerKind &marker : s_MarkerKinds)
		if (helperShowCategory(marker.Kind) == category)
			bits |= marker.Bit;
	return bits;
}

/// A shape the export does not write whose node the file hides starts hidden in the view, until its eye shows it
/// (SPreviewNode::StartsHidden): the scene as the modelling program shows it. An exported shape is shown either way.
bool shapeStartsHidden(const NLMTLDOC::CDocument &document, int shape)
{
	if (document.shapes()[shape].Role == NLMTLDOC::ShapeExported)
		return false;
	const NLMTLDOC::SSceneNode *node = document.sceneNode(document.nodeOfShape(shape));
	return node && node->Hidden;
}

/// The categories of the helpers the view draws for a node by what it is: on a light, for a PACS primitive (not for one
/// the export does not write), and its markers. Those of a node the file hides start hidden (previewHiddenHelpers), as a
/// shape the export does not write does.
uint32 helperCategories(const NLMTLDOC::SSceneNode &node)
{
	uint32 categories = 0;
	if (node.FileLight)
		categories |= showBit(ShowLights);
	if ((node.Export & NLMTLDOC::ExportPacs) && node.HelperProblem.isEmpty())
		categories |= showBit(ShowPacs);
	categories |= markerCategories(node.Helpers);
	return categories;
}

/// The helpers of a node the file hides start hidden, but those of a particle system the view draws: the instance group export
/// writes its instance whether the file hides its node or not, as an exported shape is shown either way.
bool helpersStartHidden(const NLMTLDOC::SSceneNode &node)
{
	const bool drawsSystem = (node.Helpers & NLMTLDOC::SceneHelperParticles) && !(node.HelperProblems & NLMTLDOC::SceneHelperParticles);
	return node.Hidden && !drawsSystem;
}

} // namespace

uint32 CDocumentBindingScene::nodeShowCategories(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::SSceneNode *n = doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)node) : nullptr;
	if (!n)
		return 0;
	uint32 categories = 0;
	// its own shapes, and for a LOD the multi-LOD shape of its node
	for (int shape : n->Shapes)
	{
		if (shape >= 0 && shape < (int)doc->shapes().size() && doc->shapes()[shape].Shape)
			categories |= showBit(showCategoryOfRole(doc->shapes()[shape].Role));
	}
	// a patch shows its zone, which the game draws as its landscape
	for (size_t z = 0; z < doc->zones().size(); ++z)
	{
		if (doc->zones()[z].SceneNode == n->Id && !doc->zones()[z].Patches.empty())
			categories |= showBit(ShowZones);
	}
	// the helpers the view draws: on a light, for a PACS primitive (not for one the export does not write), and the
	// markers of the node, each in the category of its kind
	categories |= helperCategories(*n);
	return categories;
}

uint32 CDocumentBindingScene::nodeStartsHiddenCategories(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::SSceneNode *n = doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)node) : nullptr;
	if (!n)
		return 0;
	uint32 categories = 0;
	for (int shape : n->Shapes)
	{
		if (shape >= 0 && shape < (int)doc->shapes().size() && doc->shapes()[shape].Shape && shapeStartsHidden(*doc, shape))
			categories |= showBit(showCategoryOfRole(doc->shapes()[shape].Role));
	}
	// the helpers of a node the file hides start hidden too, its markers among them (previewHiddenHelpers)
	if (helpersStartHidden(*n))
		categories |= helperCategories(*n);
	return categories;
}

uint32 CDocumentBindingScene::nodeUnresolvedCategories(quint32 node) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::SSceneNode *n = doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)node) : nullptr;
	return n ? markerCategories(n->HelperProblems) : 0;
}

QVector<QPair<quint32, uint>> CDocumentBindingScene::nodeLodSlots(quint32 node) const
{
	QVector<QPair<quint32, uint>> found;
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::SSceneNode *n = doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)node) : nullptr;
	if (!n)
		return found;
	for (int shape : n->Shapes)
	{
		if (shape < 0 || shape >= (int)doc->shapes().size())
			continue;
		const std::vector<NLMTLDOC::SDocLodLevel> &levels = doc->shapes()[shape].LodLevels;
		for (size_t s = 1; s < levels.size(); ++s)
			if (levels[s].Node == node)
				found.append(qMakePair((quint32)shape + 1, (uint)s));
	}
	return found;
}

QString CDocumentBindingScene::showCategoryNotShown(TShowCategory category) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (!doc)
		return QString();
	// the helpers the view draws on nodes: where the nodes of a file of this kind do not carry what is drawn, nothing is
	if (category == ShowLights)
		return doc->lightsNotShown();
	if (category == ShowPacs)
		return doc->pacsPrimitivesNotShown();
	// the landscape zones are read of a .max file only, the markers of a category where the load of the file reads them (of a
	// glTF of the converter the levels of its multi-LOD shapes, which the export's own build makes)
	if ((isMarkerCategory(category) && !(doc->markersRead() & markerBitsOf(category))) || (category == ShowZones && doc->kind() != NLMTLDOC::DocumentMax))
		return QString("The editor shows these for a .max file only.");
	return QString();
}

QVector<quint32> CDocumentBindingScene::viewNodes(quint32 node, bool lods) const
{
	// the view shows a shape of the document as node shape + 1 (previewNodes)
	QVector<quint32> result;
	NLMTLDOC::CDocument *doc = m_Owner->document();
	const NLMTLDOC::SSceneNode *n = doc ? doc->sceneNode((NLMTLDOC::TSceneNodeId)node) : nullptr;
	if (!n)
		return result;
	for (int shape : n->Shapes)
	{
		if ((lods || doc->nodeOfShape(shape) == n->Id) && !result.contains((quint32)shape + 1))
			result.append((quint32)shape + 1);
	}
	// a patch shows its zone
	for (size_t z = 0; z < doc->zones().size(); ++z)
	{
		if (doc->zones()[z].SceneNode == n->Id && !doc->zones()[z].Patches.empty())
			result.append(ZoneViewNodeBase + (quint32)z);
	}
	// a light, a PACS primitive and a node with markers show the helpers the view draws for them (one view node for all
	// the helpers of a node)
	if (n->FileLight || ((n->Export & NLMTLDOC::ExportPacs) && n->HelperProblem.isEmpty()) || n->Helpers != 0)
		result.append(HelperViewNodeBase + (quint32)n->Id);
	return result;
}

quint32 CDocumentBindingScene::nodeOfViewNode(quint32 viewNode) const
{
	NLMTLDOC::CDocument *doc = m_Owner->document();
	if (doc && viewNode >= ZoneViewNodeBase)
		return viewNode - ZoneViewNodeBase < doc->zones().size() ? doc->zones()[viewNode - ZoneViewNodeBase].SceneNode : 0;
	// a helper of a node (a light no node was found for has none)
	if (viewNode >= UnboundHelperViewNodeBase)
		return 0;
	if (doc && viewNode >= HelperViewNodeBase)
		return doc->sceneNode((NLMTLDOC::TSceneNodeId)(viewNode - HelperViewNodeBase)) ? viewNode - HelperViewNodeBase : 0;
	return doc && viewNode > 0 ? (quint32)doc->nodeOfShape((int)viewNode - 1) : 0;
}

// ---------------------------------------------------------------------------------------------
// CDocumentBindingDocument

CDocumentBindingDocument::CDocumentBindingDocument(NLMTLDOC::CSession *session, NLMTLDOC::CDocument *document, QObject *parent)
    : IEditorDocument(parent)
    , m_Session(session)
    , m_Document(document)
{
	m_List = new CDocumentMaterialList(this);
	m_Scene = new CDocumentBindingScene(this);
	connect(document, &NLMTLDOC::CDocument::selectionChanged, m_Scene, &IEditorScene::selectionChanged);
	connect(document, &NLMTLDOC::CDocument::currentMaterialChanged, m_Scene, [this](NLMTLDOC::TNodeId id) { emit m_Scene->currentMaterialChanged((TMaterialId)id); });
	connect(document, &NLMTLDOC::CDocument::assignmentChanged, this, [this](const QList<quint32> &nodes) {
		m_List->forgetUses();
		// where the materials are used changed: the header of the Material panel, the sections of the Materials
		// panel
		for (std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator it = m_Targets.begin(); it != m_Targets.end(); ++it)
			emit it->second->stateChanged();
		emit m_Scene->assignmentChanged(nodes);
		// (the notes of their properties follow the material they show)
		emit m_Scene->nodeNotesChanged(nodes);
	});
	connect(document, &NLMTLDOC::CDocument::nodePropsChanged, m_Scene, [this](const QList<quint32> &nodes) { emit m_Scene->nodePropsChanged(nodes); });
	connect(document, &NLMTLDOC::CDocument::sceneNodesChanged, m_Scene, &IEditorScene::nodesChanged);
	connect(document, &NLMTLDOC::CDocument::sceneNodeRenamed, m_Scene, [this](quint32 node, const QList<quint32> &referrers, const QList<int> &) {
		// the names the Material panel says where a material is used under
		m_List->forgetUses();
		for (std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator it = m_Targets.begin(); it != m_Targets.end(); ++it)
			emit it->second->stateChanged();
		emit m_Scene->nodeRenamed(node, referrers);
	});
	// a save: no node has unsaved edits of its properties any more (the mark of the Scene panel, the notes of the Node page)
	connect(document, &NLMTLDOC::CDocument::saved, m_Scene, [this]() { emit m_Scene->nodesChanged(QList<quint32>()); });
	connect(document, &NLMTLDOC::CDocument::fileLightsChanged, this, &IEditorDocument::fileLightsChanged);
	connect(document, &NLMTLDOC::CDocument::zonesChanged, this, &IEditorDocument::zonesChanged);
	connect(document, &NLMTLDOC::CDocument::sceneHelpersChanged, this, &IEditorDocument::helpersChanged);
	connect(document, &NLMTLDOC::CDocument::messagesChanged, this, &IEditorDocument::loadMessagesChanged);
	connect(document, &NLMTLDOC::CDocument::materialChanged, this, &CDocumentBindingDocument::onMaterialChanged);
	connect(document, &NLMTLDOC::CDocument::structureChanged, this, &CDocumentBindingDocument::onStructureChanged);
	connect(document, &NLMTLDOC::CDocument::shapesRebuilt, this, &CDocumentBindingDocument::onShapesRebuilt);
	connect(document, &NLMTLDOC::CDocument::reverted, this, &CDocumentBindingDocument::onReverted);
	connect(document, &NLMTLDOC::CDocument::metadataStorageChanged, this, [this]() {
		// (the next save writes another file)
		checkDisk();
		emit storageChanged();
	});
	connect(document, &NLMTLDOC::CDocument::reverted, this, &IEditorDocument::storageChanged);
	connect(document, &NLMTLDOC::CDocument::saveNotesChanged, this, &IEditorDocument::saveNotesChanged);
	// a .max file's save reads the saved file again, its animations with it
	connect(document, &NLMTLDOC::CDocument::saved, this, &IEditorDocument::animationsChanged);
	m_ChangedOnDisk = document->changedOnDisk();
	m_WritableAgain = false;
}

CDocumentBindingDocument::~CDocumentBindingDocument()
{
}

CDocumentEditTarget *CDocumentBindingDocument::target(NLMTLDOC::TNodeId node)
{
	std::unique_ptr<CDocumentEditTarget> &entry = m_Targets[node];
	if (!entry)
		entry.reset(new CDocumentEditTarget(this, node));
	return entry.get();
}

QString CDocumentBindingDocument::path() const
{
	return m_Document ? m_Document->path() : QString();
}

QUndoStack *CDocumentBindingDocument::undoStack()
{
	return m_Document ? m_Document->undoStack() : nullptr;
}

bool CDocumentBindingDocument::canSave(QString &reason) const
{
	if (!m_Document)
	{
		reason = "The scene is not open any more.";
		return false;
	}
	if (m_Document->readOnly())
	{
		reason = m_Document->readOnlyReason();
		return false;
	}
	if (!m_Document->capabilities().CanSave)
	{
		reason = m_Document->capabilities().SaveUnavailable;
		return false;
	}
	return true;
}

bool CDocumentBindingDocument::save(QString &error)
{
	if (!m_Document)
		return false;
	switch (m_Document->save(NLMTLDOC::SaveIfUnchangedOnDisk, &error))
	{
	case NLMTLDOC::SaveOk:
	case NLMTLDOC::SaveNothingToDo:
		return true;
	case NLMTLDOC::SaveConflict:
		if (error.isEmpty())
			error = QString("'%1' changed on disk since it was loaded: reload it, or overwrite it with the edits.").arg(NLMTLDOC::pathInText(path()));
		checkDisk();
		if (!m_ChangedOnDisk)
		{
			m_ChangedOnDisk = true;
			emit diskStateChanged(true);
		}
		return false;
	default:
		return false;
	}
}

bool CDocumentBindingDocument::overwrite(QString &error)
{
	if (!m_Document)
		return false;
	const NLMTLDOC::TSaveResult result = m_Document->save(NLMTLDOC::SaveOverwrite, &error);
	if (result == NLMTLDOC::SaveNothingToDo)
	{
		// nothing was written: the file on disk stays the newer one
		error = "There are no edits to write over the file; Reload takes the file as it is now.";
		return false;
	}
	if (result != NLMTLDOC::SaveOk)
		return false;
	checkDisk();
	return true;
}

QStringList CDocumentBindingDocument::saveNotes() const
{
	return m_Document ? m_Document->saveNotes() : QStringList();
}

QStringList CDocumentBindingDocument::saveWarnings() const
{
	return m_Document ? m_Document->saveWarnings() : QStringList();
}

QStringList CDocumentBindingDocument::saveFileNotes() const
{
	return m_Document ? m_Document->saveFileNotes() : QStringList();
}

void CDocumentBindingDocument::setThumbnailSource(const std::function<bool(uint width, uint height, std::vector<uint8> &rgb, QString &why)> &source)
{
	if (m_Document)
		m_Document->setThumbnailSource(source);
}

QString CDocumentBindingDocument::thumbnailNote() const
{
	return m_Document ? m_Document->thumbnailNote() : QString();
}

IEditorDocument::SStorageState CDocumentBindingDocument::storageState() const
{
	SStorageState state;
	if (!m_Document)
		return state;
	const NLMTLDOC::SMetadataStorage s = m_Document->metadataStorage();
	state.Shown = s.Applies;
	state.InFile = s.InFile;
	state.Enabled = s.CanChoose;
	state.Reason = s.Reason;
	state.Note = s.Note;
	for (const NLMTLDOC::SProblem &note : s.Notes)
		state.Notes << SNote(note.Severity == NLMTLDOC::SeverityWarning ? ProblemWarning : ProblemInformation, note.Label, note.Text);
	state.Targets = s.Targets;
	return state;
}

bool CDocumentBindingDocument::setStorageInFile(bool inFile, QString &error)
{
	if (!m_Document)
	{
		error = "The scene is not open any more.";
		return false;
	}
	return m_Document->setMetadataStorage(inFile, &error);
}

bool CDocumentBindingDocument::revert(QString &error)
{
	// as the model opened: the probe child and a load in a thread of its own (CDocument::startRevert)
	return m_Document && m_Document->startRevert(&error);
}

bool CDocumentBindingDocument::isChangedOnDisk() const
{
	return m_ChangedOnDisk;
}

QString CDocumentBindingDocument::structureError() const
{
	return m_Document ? m_Document->structureError() : QString();
}

QString CDocumentBindingDocument::overwriteConsequence() const
{
	return m_Document ? m_Document->overwriteConsequence() : QString();
}

bool CDocumentBindingDocument::overwriteWithoutCopy() const
{
	return m_Document && m_Document->overwriteWithoutCopy();
}

bool CDocumentBindingDocument::isWritableAgain() const
{
	return m_WritableAgain;
}

void CDocumentBindingDocument::checkDisk()
{
	if (!m_Document)
		return;
	// a file made writable since it was loaded read-only is a change of the disk too: the bar offers Reload
	const bool writable = !m_Document->isLoading() && m_Document->writableAgain();
	const bool changed = m_Document->changedOnDisk() || writable;
	const QString readOnly = m_Document->isLoading() ? QString() : m_Document->readOnlyFile();
	if (changed != m_ChangedOnDisk || writable != m_WritableAgain || readOnly != m_ReadOnlyFile)
	{
		m_ChangedOnDisk = changed;
		m_WritableAgain = writable;
		m_ReadOnlyFile = readOnly;
		emit diskStateChanged(changed);
	}
}

std::vector<SPreviewZone> CDocumentBindingDocument::previewZones() const
{
	std::vector<SPreviewZone> zones;
	if (!m_Document)
		return zones;
	for (size_t z = 0; z < m_Document->zones().size(); ++z)
	{
		const NLMTLDOC::SDocZone &doc = m_Document->zones()[z];
		if (doc.Patches.empty())
			continue;
		SPreviewZone zone;
		zone.Id = ZoneViewNodeBase + (quint32)z;
		zone.Name = doc.Name;
		zone.Patches = doc.Patches;
		zone.ZoneId = doc.ZoneId;
		// what the export does not write as it is shown (a frozen neighbour, a patch it does not take, a brick it mirrors
		// or moves) is drawn at half its painted colors, so that it is not taken for the exported zone
		if (!doc.Exported)
			for (NL3D::CPatchInfo &patch : zone.Patches)
				for (NL3D::CTileColor &color : patch.TileColors)
					color.Color565 = (uint16)(((color.Color565 >> 1) & 0x7BEF));
		zones.push_back(zone);
	}
	return zones;
}

bool CDocumentBindingDocument::hasPreviewZones() const
{
	if (!m_Document)
		return false;
	for (const NLMTLDOC::SDocZone &zone : m_Document->zones())
		if (!zone.Patches.empty())
			return true;
	return false;
}

const NL3D::CTileBank *CDocumentBindingDocument::landscapeBank() const
{
	return m_Document ? m_Document->zoneBank() : nullptr;
}

QString CDocumentBindingDocument::landscapeProblem() const
{
	return m_Document ? m_Document->zoneBankProblem() : QString();
}

QString CDocumentBindingDocument::landscapeBankFile() const
{
	return m_Document ? m_Document->zoneBankFile() : QString();
}

std::map<std::string, std::string> CDocumentBindingDocument::zoneCasterTextureFiles(QStringList &missing) const
{
	if (!m_Document)
	{
		missing.clear();
		return std::map<std::string, std::string>();
	}
	return m_Document->zoneCasterTextureFiles(missing);
}

std::vector<SPreviewCaster> CDocumentBindingDocument::zoneCasters() const
{
	std::vector<SPreviewCaster> casters;
	if (!m_Document)
		return casters;
	for (const NLMTLDOC::SDocZoneCaster &caster : m_Document->zoneCasters())
	{
		SPreviewCaster c;
		c.Name = caster.Name;
		c.Matrix = caster.Matrix;
		c.Shape = caster.Shape;
		casters.push_back(c);
	}
	return casters;
}

std::vector<SViewHelper> CDocumentBindingDocument::previewHelpers() const
{
	// the PACS primitives of a .max file, as the PACS primitive export places them
	std::vector<SViewHelper> helpers;
	const NLMTLDOC::CMaxBackend *backend = m_Document ? dynamic_cast<const NLMTLDOC::CMaxBackend *>(m_Document->backend()) : nullptr;
	if (!m_Document)
		return helpers;
	// (the primitives and the markers of the scene are read of a .max file; the rows of the levels of the multi-LOD shapes and the
	// cells of the ligo grid, below, are of the document, whatever its file)
	static const std::vector<NLMTLDOC::CMaxBackend::SPacsPrimitive> s_NoPrimitives;
	static const std::vector<NLMTLDOC::SSceneHelper> s_NoMarkers;
	const std::vector<NLMTLDOC::SSceneHelper> &markers = backend ? backend->sceneHelpers() : s_NoMarkers;
	for (const NLMTLDOC::CMaxBackend::SPacsPrimitive &primitive : backend ? backend->pacsPrimitives() : s_NoPrimitives)
	{
		SViewHelper helper;
		helper.ViewNode = HelperViewNodeBase + (quint32)primitive.Node;
		helper.Kind = primitive.Placement.Box ? HelperPacsBox : HelperPacsCylinder;
		helper.Position = primitive.Placement.Position;
		helper.Orientation = primitive.Placement.Orientation;
		helper.Length[0] = primitive.Placement.Length[0];
		helper.Length[1] = primitive.Placement.Length[1];
		helper.Height = primitive.Placement.Height;
		helpers.push_back(helper);
	}
	// the markers of the scene, each as the helper of its kind (the problem marks of the LOD lists go into the rows of the levels, below)
	for (const NLMTLDOC::SSceneHelper &marker : markers)
	{
		if (marker.Kind == NLMTLDOC::SceneHelperLodLevel)
			continue;
		for (const SMarkerKind &kind : s_MarkerKinds)
		{
			if (marker.Kind != kind.Bit)
				continue;
			SViewHelper helper;
			helper.ViewNode = HelperViewNodeBase + (quint32)marker.Node;
			helper.Kind = kind.Kind;
			helper.Position = marker.Position;
			helper.Links = marker.Links;
			// (a line to a node that has a shape of its own goes to the middle of its shape: a mesh that names a pivot)
			for (size_t l = 0; l < marker.LinkNodes.size() && l < helper.Links.size(); ++l)
			{
				const NLMTLDOC::SSceneNode *to = m_Document->sceneNode((NLMTLDOC::TSceneNodeId)marker.LinkNodes[l]);
				for (size_t s = 0; to && s < to->Shapes.size(); ++s)
				{
					const int shape = to->Shapes[s];
					if (shape < 0 || shape >= (int)m_Document->shapes().size() || !m_Document->shapes()[shape].Shape || m_Document->nodeOfShape(shape) != to->Id)
						continue;
					NLMISC::CAABBox box;
					m_Document->shapes()[shape].Shape->getAABBox(box);
					helper.Links[l] = m_Document->shapes()[shape].WorldMatrix * box.getCenter();
					break;
				}
			}
			helper.Axes = marker.Axes;
			helper.Problem = marker.Problem;
			helper.Color = kind.Color;
			helpers.push_back(helper);
		}
	}
	// the levels of the multi-LOD shapes: a numbered mark for each, at the middle of the box of the first level of its shape in the world,
	// under the view node of the node of the level (a click on it selects that node, which then shows its level)
	struct SLodRow
	{
		NLMISC::CVector Anchor;
		/// The numbered marks the row has (none for a shape of one level).
		uint Marks;
		quint32 Group;
	};
	// (the row of the multi-LOD shape of each node with a LOD list)
	std::map<quint32, SLodRow> rowOf;
	for (size_t s = 0; s < m_Document->shapes().size(); ++s)
	{
		const NLMTLDOC::SDocShape &shape = m_Document->shapes()[s];
		NL3D::CMeshMultiLod *multi = shape.Shape ? dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape.Shape) : nullptr;
		if (!multi || shape.LodLevels.empty())
			continue;
		NLMISC::CAABBox box;
		bool coarse = false;
		NL3D::IMeshGeom *first = multi->getNumSlotMesh() > 0 ? multi->getSlotMesh(0, coarse) : nullptr;
		if (first)
			box = first->getBoundingBox().getAABBox();
		else
			multi->getAABBox(box);
		const NLMISC::CVector anchor = shape.WorldMatrix * box.getCenter();
		if (shape.LodLevels[0].Node != 0 && !rowOf.count(shape.LodLevels[0].Node))
			rowOf[shape.LodLevels[0].Node] = SLodRow { anchor, shape.LodLevels.size() >= 2 ? (uint)shape.LodLevels.size() : 0u, (quint32)s + 1 };
		if (shape.LodLevels.size() < 2)
			continue;
		for (size_t l = 0; l < shape.LodLevels.size(); ++l)
		{
			if (shape.LodLevels[l].Node == 0)
				continue;
			SViewHelper helper;
			helper.Kind = HelperLodLevel;
			helper.ViewNode = HelperViewNodeBase + shape.LodLevels[l].Node;
			helper.Position = anchor;
			helper.Level = (uint)l + 1;
			helper.Group = (quint32)s + 1;
			helper.Color = NLMISC::CRGBA(235, 235, 235);
			helpers.push_back(helper);
		}
	}
	// a name of a LOD list that names no node or several: a red question mark for each, after the numbered marks of the row of the
	// multi-LOD shape of the node with the list, else (the node gives no such shape: a name several nodes have builds none) at the
	// node; under the view node of the node with the list, whose Node page says which name
	std::map<quint32, uint> problemsOf;
	for (const NLMTLDOC::SSceneHelper &marker : markers)
	{
		if (marker.Kind != NLMTLDOC::SceneHelperLodLevel)
			continue;
		const uint k = problemsOf[marker.Node]++;
		SViewHelper helper;
		helper.Kind = HelperLodLevel;
		helper.ViewNode = HelperViewNodeBase + marker.Node;
		helper.Problem = true;
		helper.Color = NLMISC::CRGBA(235, 235, 235);
		std::map<quint32, SLodRow>::const_iterator row = rowOf.find(marker.Node);
		if (row != rowOf.end())
		{
			helper.Position = row->second.Anchor;
			helper.Level = row->second.Marks + k + 1;
			helper.Group = row->second.Group;
		}
		else
		{
			helper.Position = marker.Position;
			helper.Level = k + 1;
		}
		helpers.push_back(helper);
	}
	// the cells of the ligo grid of the bricks of the ligo export: one helper for the cells of a brick, which its patch node
	// stands behind, one for each cell of the transition scheme no brick stands on (it has no node)
	{
		NLMISC::CRGBA color(150, 225, 150);
		for (const SMarkerKind &kind : s_MarkerKinds)
			if (kind.Kind == HelperLigo)
				color = kind.Color;
		std::map<sint32, size_t> byZone;
		quint32 unbound = 0;
		for (const NLMTLDOC::SDocLigoCell &cell : m_Document->ligoCells())
		{
			size_t at = 0;
			std::map<sint32, size_t>::const_iterator known = cell.Zone >= 0 ? byZone.find(cell.Zone) : byZone.end();
			if (known != byZone.end())
			{
				at = known->second;
			}
			else
			{
				SViewHelper helper;
				helper.Kind = HelperLigo;
				helper.Color = color;
				helper.CellSize = NLMTLDOC::LigoCellSize;
				helper.Position = NLMISC::CVector((cell.X + 0.5f) * NLMTLDOC::LigoCellSize, (cell.Y + 0.5f) * NLMTLDOC::LigoCellSize, cell.Z);
				if (cell.Zone >= 0 && (size_t)cell.Zone < m_Document->zones().size())
					helper.ViewNode = HelperViewNodeBase + (quint32)m_Document->zones()[cell.Zone].SceneNode;
				else
					helper.ViewNode = UnboundLigoViewNodeBase + unbound++;
				at = helpers.size();
				if (cell.Zone >= 0)
					byZone[cell.Zone] = at;
				helpers.push_back(helper);
			}
			SViewCell view;
			view.X = cell.X;
			view.Y = cell.Y;
			view.Z = cell.Z;
			view.Number = cell.Number;
			view.Problem = cell.Zone < 0;
			helpers[at].Cells.push_back(view);
		}
	}
	return helpers;
}

std::vector<quint32> CDocumentBindingDocument::previewHiddenHelpers() const
{
	// the helpers of the nodes the file hides (one view node for the helpers of a node)
	std::vector<quint32> hidden;
	if (!m_Document)
		return hidden;
	for (NLMTLDOC::TSceneNodeId id : m_Document->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *node = m_Document->sceneNode(id);
		if (node && helpersStartHidden(*node) && helperCategories(*node) != 0)
			hidden.push_back(HelperViewNodeBase + (quint32)id);
	}
	return hidden;
}

std::vector<SPreviewNode> CDocumentBindingDocument::previewNodes() const
{
	std::vector<SPreviewNode> nodes;
	if (!m_Document)
		return nodes;
	const std::vector<NLMTLDOC::SDocShape> &shapes = m_Document->shapes();
	for (size_t i = 0; i < shapes.size(); ++i)
	{
		if (!shapes[i].Shape)
			continue;
		SPreviewNode node;
		// the index of a shape is stable for the life of the document
		node.Id = (quint32)i + 1;
		node.Name = shapes[i].Name;
		node.Role = shapes[i].Role;
		node.StartsHidden = shapeStartsHidden(*m_Document, (int)i);
		node.Shape = shapes[i].Shape;
		// a water shows the parameters of its material, as edited
		if (m_Document->waterMaterial((int)i) != NLMTLDOC::NoNode)
		{
			node.Shape = waterShape((int)i);
			if (!node.Shape)
				continue;
		}
		// a flare shows its textures as the path rules find them
		else if (dynamic_cast<NL3D::CFlareShape *>((NL3D::IShape *)shapes[i].Shape))
		{
			node.Shape = flareShape((int)i);
		}
		node.Matrix = shapes[i].WorldMatrix;
		node.HasAnimation = shapes[i].HasAnimation;
		for (const NLMTLDOC::SDocLodLevel &level : shapes[i].LodLevels)
		{
			SPreviewLodLevel lod;
			lod.Node = level.Node;
			lod.DistMax = level.DistMax;
			lod.Coarse = level.Coarse;
			node.LodLevels.push_back(lod);
		}
		for (NLMTLDOC::TNodeId material : shapes[i].Materials)
			node.Materials.push_back(material);
		nodes.push_back(node);
	}
	return nodes;
}

QString CDocumentBindingDocument::shownAtText() const
{
	if (!m_Document)
		return QString();
	const QString saved = m_Document->timeKnown() && m_Document->timeTicks() != 0 ? m_Document->timeText() : QString();
	if (!m_Document->shownAtFrame0())
		return saved;
	return saved.isEmpty() ? QString("frame 0") : QString("%1, shown at frame 0").arg(saved);
}

bool CDocumentBindingDocument::canShowFrame0(QString *why) const
{
	if (!m_Document)
	{
		if (why)
			*why = "No scene is open.";
		return false;
	}
	return m_Document->canReadAtFrame0(why);
}

bool CDocumentBindingDocument::showsFrame0() const
{
	return m_Document && m_Document->readAtFrame0();
}

bool CDocumentBindingDocument::setShowFrame0(bool on, QString &error)
{
	return m_Document && m_Document->setReadAtFrame0(on, &error);
}

QString CDocumentBindingDocument::loadSummary() const
{
	if (!m_Document)
		return QString();
	// what is wrong in a line for the status bar, and what there is to know of it on the lines under it. (Neither the file nor how
	// many errors there are: the window says both once, before it.)
	QStringList parts, more;
	// the first error about the model as a whole (a damaged sidecar)
	for (const NLMTLDOC::SProblem &problem : m_Document->messages())
	{
		if (problem.Severity != NLMTLDOC::SeverityError)
			continue;
		SLoadMessage message;
		message.Text = problemText(problem);
		message.Label = problem.Label;
		message.Node = problem.Node;
		parts << message.words() + ".";
		more << message.Text;
		break;
	}
	// files, each counted once however many fields and materials name it; the first in plain words, the rules'
	// own messages of all of them under the line (the tooltip of the status bar and the log)
	QSet<QString> files;
	int materials = 0;
	QString first, firstFile;
	QStringList details;
	for (NLMTLDOC::TNodeId id : m_Document->nodeIds())
	{
		bool missing = false;
		for (const NLMTLDOC::SProblem &problem : m_Document->node(id)->problems())
		{
			if (problem.Source == NLMTLDOC::ProblemTexture && problem.Severity == NLMTLDOC::SeverityError && !problem.File.isEmpty())
			{
				if (!files.contains(problem.File.toLower()))
				{
					if (first.isEmpty())
					{
						first = problemText(problem);
						firstFile = QFileInfo(QString(problem.File).replace('\\', '/')).fileName();
					}
					if (!problem.Detail.isEmpty())
						details << problem.Detail;
				}
				files.insert(problem.File.toLower());
				missing = true;
			}
		}
		materials += missing ? 1 : 0;
	}
	const int textures = files.size();
	if (textures == 1)
	{
		parts << QString("The texture '%1' is not found.").arg(firstFile);
		more << QString("%1 The view shows magenta checks in its place.").arg(first);
	}
	else if (textures > 1)
	{
		parts << QString("%1 textures of %2 %3 not found.").arg(textures).arg(materials).arg(materials == 1 ? QString("material are") : QString("materials are"));
		more << QString("The view shows magenta checks in their place, the Material panel lists them. The first: %1").arg(first);
	}
	if (parts.isEmpty())
		return QString();
	return (QStringList(parts.join(' ')) + more + details).join("\n");
}

QVector<SLoadMessage> CDocumentBindingDocument::loadMessages() const
{
	QVector<SLoadMessage> messages;
	if (!m_Document)
		return messages;
	const auto levelOf = [](const NLMTLDOC::SProblem &problem) {
		return problem.Severity == NLMTLDOC::SeverityError ? ProblemError : (problem.Severity == NLMTLDOC::SeverityWarning ? ProblemWarning : ProblemInformation);
	};
	const auto messageOf = [&levelOf](const NLMTLDOC::SProblem &problem) {
		SLoadMessage message;
		message.Level = levelOf(problem);
		message.Text = problemText(problem);
		message.Detail = problem.Detail;
		message.Node = problem.Node;
		message.Label = problem.Label;
		return message;
	};
	// what the view does not show of its particle systems as the game does, once for each file (a system it draws none of, and a
	// file changed on disk that was not read again, are said by the load's messages of their nodes: particleSystemState)
	QVector<SLoadMessage> particles;
	QSet<QString> particleFiles;
	for (const NLMTLDOC::SDocParticleSystem &system : m_Document->particleSystems())
	{
		if (!NLMTLDOC::particleSystemState(system).Drawn || particleFiles.contains(system.Found.File))
			continue;
		particleFiles.insert(system.Found.File);
		particles += particleView(system).Messages;
	}
	for (int level = ProblemError; level >= ProblemInformation; --level)
	{
		// the model as a whole, its particle systems, then each material
		for (const NLMTLDOC::SProblem &problem : m_Document->messages())
			if (levelOf(problem) == level)
				messages.append(messageOf(problem));
		for (const SLoadMessage &message : particles)
			if (message.Level == level)
				messages.append(message);
		for (NLMTLDOC::TNodeId id : m_Document->nodeIds())
		{
			const NLMTLDOC::CMaterialNode *node = m_Document->node(id);
			for (const NLMTLDOC::SProblem &problem : node->problems())
			{
				if (levelOf(problem) != level)
					continue;
				SLoadMessage message = messageOf(problem);
				message.Material = (TMaterialId)id;
				message.MaterialName = node->name();
				messages.append(message);
			}
		}
	}
	return messages;
}

NLMISC::CSmartPtr<NL3D::IShape> CDocumentBindingDocument::waterShape(int shape) const
{
	const NLMTLDOC::TNodeId material = m_Document->waterMaterial(shape);
	const NLMTLDOC::CMaterialNode *node = m_Document->node(material);
	if (!node)
		return nullptr;
	SWaterView &view = m_Water[shape];
	const uint32 shapeRevision = m_Document->shapes()[shape].Revision;
	if (view.Shape && view.MaterialRevision == node->revision() && view.ShapeRevision == shapeRevision)
		return view.Shape;
	view.MaterialRevision = node->revision();
	view.ShapeRevision = shapeRevision;
	view.Shape = nullptr;
	view.Error.clear();
	NLMISC::CSmartPtr<NL3D::IShape> built;
	if (!m_Document->buildWaterShape(shape, NLMTLDOC::TexturesForPreview, built, &view.Error))
		return nullptr;
	// exactly the files the path rules find, the placeholder for a miss
	NL3D::CWaterShape *water = static_cast<NL3D::CWaterShape *>((NL3D::IShape *)built);
	for (uint k = 0; k < 2; ++k)
	{
		if (water->getEnvMap(k))
			water->setEnvMap(k, previewOf(water->getEnvMap(k)));
		if (water->getHeightMap(k))
			water->setHeightMap(k, previewOf(water->getHeightMap(k)));
	}
	if (water->getColorMap())
		water->setColorMap(previewOf(water->getColorMap()));
	view.Shape = built;
	return built;
}

NLMISC::CSmartPtr<NL3D::IShape> CDocumentBindingDocument::flareShape(int shape) const
{
	SFlareView &view = m_Flares[shape];
	const NLMTLDOC::SDocShape &source = m_Document->shapes()[shape];
	if (view.Shape && view.ShapeRevision == source.Revision)
		return view.Shape;
	// a copy the view owns: the document's shape keeps the names the file stores
	const NL3D::CFlareShape *flare = static_cast<const NL3D::CFlareShape *>((NL3D::IShape *)source.Shape);
	NL3D::CFlareShape *copy = new NL3D::CFlareShape(*flare);
	for (uint k = 0; k < NL3D::MaxFlareNum; ++k)
	{
		const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(flare->getTexture(k));
		if (!file)
			continue;
		// exactly the file the path rules find, the placeholder for a miss
		const NLPIPELINE::CAssetPathResult r = m_Document->resolveTexture(file->getFileName());
		NL3D::CTextureFile resolved(*file);
		resolved.setFileName(r.ok() ? r.Path : std::string());
		copy->setTexture(k, previewOf(&resolved));
	}
	view.Shape = copy;
	view.ShapeRevision = source.Revision;
	return view.Shape;
}

const CDocumentBindingDocument::SParticleView &CDocumentBindingDocument::particleView(const NLMTLDOC::SDocParticleSystem &system) const
{
	SParticleView &view = m_ParticleViews[system.Found.File];
	if (view.Made && view.Revision == system.Revision)
		return view;
	view = SParticleView();
	view.Made = true;
	view.Revision = system.Revision;
	if (!system.Found.Shape)
		return view;
	// its textures exactly as the path rules find them, the placeholder for a miss
	const SParticlePreview preview = buildParticlePreview(*system.Found.Shape, [this](const std::string &name, std::string &path, QString &message) {
		const NLPIPELINE::CAssetPathResult found = m_Document->resolveTexture(name);
		if (!found.ok())
		{
			message = QString::fromUtf8(found.Message.c_str());
			return false;
		}
		path = found.Path;
		return true;
	});
	view.Shape = preview.Shape;
	view.TextureFiles = preview.TextureFiles;
	// (and the files a texture not found would be: the view is made again when one appears)
	for (const QString &missing : preview.MissingTextures)
		view.TextureFiles << missingTextureFiles(missing.toUtf8().constData());
	// what the view does not show of it as the game does, once for the file however many nodes place it, the file from the graphics
	// folder as the other messages give theirs
	const QString file = NLMTLDOC::pathInGraphics(system.Found.File, m_Session ? m_Session->graphics() : QString());
	const auto say = [&view, &file](TProblemLevel level, const QString &sentence) {
		view.Notes << sentence;
		SLoadMessage message;
		message.Level = level;
		message.Text = QString("Particle system '%1': %2").arg(file, sentence);
		view.Messages.append(message);
	};
	// (a system that does not load is no system of the view, which the document says: particleSystemState)
	if (!preview.Shape)
		return view;
	for (int k = 0; k < preview.MissingTextures.size(); ++k)
		say(ProblemWarning, QString("its texture '%1' is not found (%2): the view shows magenta checks in its place.").arg(preview.MissingTextures[k], preview.MissingReasons[k]));
	for (const std::string &mesh : preview.Needs.Meshes)
		say(ProblemInformation, QString("its mesh particles draw the shape '%1', which the editor does not read (the shape process writes the shapes of meshes from "
		                                "their .max files): NeL draws its stand-in in its place, a cube.")
		                            .arg(QString::fromUtf8(mesh.c_str())));
	if (preview.Needs.Sounds != 0)
		say(ProblemInformation, QString("the view plays none of its %1: the editor has no sound.").arg(preview.Needs.Sounds == 1 ? QString("sound") : QString("%1 sounds").arg(preview.Needs.Sounds)));
	for (const std::string &vector : preview.Needs.GlobalVectors)
		say(ProblemInformation, QString("its forces or emitters follow the global vector '%1', which the game sets (the wind of its weather); the view sets "
		                                "none, so it is zero.")
		                            .arg(QString::fromUtf8(vector.c_str())));
	for (const std::string &value : preview.Needs.GlobalValues)
		say(ProblemInformation, QString("a user parameter of it takes the global value '%1', which the view leaves at 0.").arg(QString::fromUtf8(value.c_str())));
	if (preview.Needs.Dies)
		say(ProblemInformation, QString("it ends once its particles are gone (its die condition), as in the game: uncheck and check Particle Systems in Show to "
		                                "play it again."));
	return view;
}

std::vector<SPreviewParticleSystem> CDocumentBindingDocument::previewParticles() const
{
	std::vector<SPreviewParticleSystem> systems;
	if (!m_Document)
		return systems;
	for (const NLMTLDOC::SDocParticleSystem &system : m_Document->particleSystems())
	{
		if (!NLMTLDOC::particleSystemState(system).Drawn)
			continue;
		const SParticleView &view = particleView(system);
		if (!view.Shape)
			continue;
		SPreviewParticleSystem preview;
		// under the view node of the helpers of its node, so that its eye hides the system with its icon
		preview.ViewNode = HelperViewNodeBase + system.SceneNode;
		preview.Node = system.SceneNode;
		preview.Shape = view.Shape;
		preview.Matrix = system.Matrix;
		preview.File = system.Found.File;
		preview.Notes = view.Notes;
		systems.push_back(preview);
	}
	return systems;
}

namespace {

/// A path as the system compares paths
QString dependencyKey(const QString &path)
{
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	return clean.toLower();
#else
	return clean;
#endif
}

} // namespace

QStringList CDocumentBindingDocument::materialTextureFiles(NLMTLDOC::TNodeId id) const
{
	QStringList files;
	const NLMTLDOC::CMaterialNode *node = m_Document ? m_Document->node(id) : nullptr;
	if (!node || (node->kind() != NLMTLDOC::NodeNel && node->kind() != NLMTLDOC::NodeStandard))
		return files;
	const NLMTL::CMaterialParams &params = node->params();
	for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
	{
		const NLMTL::CTextureSlot &slot = params.Slots[s];
		std::vector<std::string> strings;
		if (slot.Kind == NLMTL::TexMapBitmap)
			strings.push_back(slot.File);
		else if (slot.Kind == NLMTL::TexMapMultiBitmap)
			strings.assign(slot.MultiFiles, slot.MultiFiles + NLMTL::NumMultiBitmapFiles);
		else if (slot.Kind == NLMTL::TexMapCube)
			strings.assign(slot.CubeFiles, slot.CubeFiles + NLMTL::NumCubeFaces);
		for (const std::string &authored : strings)
		{
			if (authored.empty())
				continue;
			const NLPIPELINE::CAssetPathResult found = m_Document->resolveTexture(authored);
			if (found.ok())
				files << QDir::cleanPath(QString::fromUtf8(found.Path.c_str()));
			else
				files << missingTextureFiles(authored);
		}
	}
	files.removeDuplicates();
	return files;
}

QStringList CDocumentBindingDocument::missingTextureFiles(const std::string &authored) const
{
	QStringList files;
	if (!m_Session || !m_Session->initialised())
		return files;
	// (as findTexture: the name, then the stem with each extension, in each texture folder)
	const QString name = QString::fromUtf8(NLPIPELINE::CAssetPaths::bareName(NLMISC::CPath::standardizePath(authored, false)).c_str());
	if (name.isEmpty())
		return files;
	const QString stem = QFileInfo(name).completeBaseName();
	QStringList names = QStringList() << name;
	for (const char *extension : { "png", "tga", "dds", "jpg" })
		if (!names.contains(stem + "." + extension, Qt::CaseInsensitive))
			names << stem + "." + extension;
	for (const std::string &folder : m_Session->assetPaths().textureFolders())
		for (const QString &file : names)
			files << QDir::cleanPath(QString::fromUtf8(folder.c_str()) + "/" + file);
	return files;
}

QStringList CDocumentBindingDocument::flareTextureFiles(int shape) const
{
	QStringList files;
	const NL3D::CFlareShape *flare = dynamic_cast<const NL3D::CFlareShape *>((NL3D::IShape *)m_Document->shapes()[shape].Shape);
	for (uint k = 0; flare && k < NL3D::MaxFlareNum; ++k)
	{
		const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(flare->getTexture(k));
		if (!file || file->getFileName().empty())
			continue;
		const NLPIPELINE::CAssetPathResult found = m_Document->resolveTexture(file->getFileName());
		if (found.ok())
			files << QDir::cleanPath(QString::fromUtf8(found.Path.c_str()));
	}
	return files;
}

IEditorDocument::SDependencies CDocumentBindingDocument::viewDependencies() const
{
	SDependencies dependencies;
	if (!m_Document)
		return dependencies;
	const auto use = [&dependencies](const QString &file, const QString &what) {
		if (!dependencies.Uses.contains(file))
			dependencies.Files << file;
		if (!dependencies.Uses[file].contains(what))
			dependencies.Uses[file] << what;
	};
	// the texture files of every material, and of the flares
	QHash<NLMTLDOC::TNodeId, SMaterialFiles> known;
	for (NLMTLDOC::TNodeId id : m_Document->nodeIds())
	{
		SMaterialFiles files = m_MaterialFiles.value(id);
		if (!m_MaterialFiles.contains(id) || files.Revision != m_Document->node(id)->revision())
		{
			files.Revision = m_Document->node(id)->revision();
			files.Files = materialTextureFiles(id);
		}
		known.insert(id, files);
		for (const QString &file : files.Files)
			use(file, QString("a texture of '%1'").arg(m_Document->node(id)->name()));
	}
	m_MaterialFiles.swap(known);
	for (size_t s = 0; s < m_Document->shapes().size(); ++s)
		for (const QString &file : flareTextureFiles((int)s))
			use(file, QString("a texture of the flare '%1'").arg(m_Document->shapes()[s].Name));
	// the particle systems and the texture files of their particles; for a system whose file no particle folder has, the file of
	// its name in each particle folder, which is read when it appears; for one whose file was found, the file of its name in each
	// particle folder listed before the folder of that file, which is read in its place when it appears (as a load finds it)
	QStringList particleFolders;
	bool particleFoldersRead = false;
	for (const NLMTLDOC::SDocParticleSystem &system : m_Document->particleSystems())
	{
		const NLMTLDOC::SSceneNode *node = m_Document->sceneNode((NLMTLDOC::TSceneNodeId)system.SceneNode);
		if (!particleFoldersRead)
			particleFolders = NLMTLDOC::particleFolderPaths(m_Document->particleFolders());
		particleFoldersRead = true;
		const QString name = QString::fromUtf8(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)).c_str());
		if (system.Found.File.isEmpty())
		{
			for (const QString &folder : particleFolders)
			{
				// (no particle folder had a file of the name when the model looked for it)
				use(folder + "/" + name, QString("the particle system of '%1', which is not found yet").arg(node ? node->Name : QString()));
				dependencies.Read.insert(folder + "/" + name, NLMTLDOC::SFileStamp());
				dependencies.ParticleSystems << folder + "/" + name;
			}
			continue;
		}
		const QString foundFolder = dependencyKey(QFileInfo(system.Found.File).absolutePath());
		for (const QString &folder : particleFolders)
		{
			if (dependencyKey(folder) == foundFolder)
				break;
			// (no file of the name was there when the model looked for it)
			use(folder + "/" + name, QString("the particle system of '%1', in a particle folder before the one of '%2'").arg(node ? node->Name : QString(), QFileInfo(system.Found.File).fileName()));
			dependencies.Read.insert(folder + "/" + name, NLMTLDOC::SFileStamp());
			dependencies.ParticleSystems << folder + "/" + name;
		}
		use(system.Found.File, QString("the particle system of '%1'").arg(node ? node->Name : QString()));
		dependencies.Read.insert(system.Found.File, system.Found.Read);
		dependencies.ParticleSystems << system.Found.File;
		if (!system.Found.Shape)
			continue;
		for (const QString &file : particleView(system).TextureFiles)
			use(QDir::cleanPath(file), QString("a texture of the particle system '%1'").arg(QFileInfo(system.Found.File).fileName()));
	}
	// the files of the build workspace, whose texture folders the names are looked up in
	if (m_Session && m_Session->initialised())
		for (const NLMTLDOC::SWorkspaceProject &project : m_Session->workspaceFolders().workspace().Projects)
			use(project.File, "the texture folders of a project of the build workspace");
	return dependencies;
}

std::vector<NLMTLDOC::SParticleFileNote> CDocumentBindingDocument::dependenciesChanged(const QStringList &changed, const QStringList &vanished)
{
	// a file of the build workspace: the texture folders are read again, and everything is looked up in them again
	bool folders = false;
	for (const QString &file : changed + vanished)
		folders = folders || NLMTLDOC::isDirectoriesFile(file);
	// the path rules list the folders again: a file gone, or there again
	if (m_Session && folders)
		m_Session->reloadTextureFolders();
	else if (m_Session)
		m_Session->forgetListings();
	return texturesLookedUpAgain(changed, vanished, folders);
}

IEditorDocument::STextureFolderNotice CDocumentBindingDocument::textureFolderNotice() const
{
	STextureFolderNotice notice;
	if (!m_Document || !m_Document->isLoaded() || !m_Session || !m_Session->initialised())
		return notice;
	NLMTLDOC::CWorkspaceFolders &folders = m_Session->workspaceFolders();
	const QString problem = folders.lookupProblem();
	const QStringList unknown = folders.lookupUnknown();
	if (problem.isEmpty() && unknown.isEmpty())
		return notice;
	const auto missing = [](const std::vector<NLMTLDOC::SProblem> &problems) {
		for (const NLMTLDOC::SProblem &p : problems)
			if (p.Source == NLMTLDOC::ProblemTexture && p.Severity == NLMTLDOC::SeverityError)
				return true;
		return false;
	};
	bool some = missing(m_Document->messages());
	for (NLMTLDOC::TNodeId id : m_Document->nodeIds())
		some = some || missing(m_Document->node(id)->problems());
	if (!some)
		return notice;
	notice.Text = problem.isEmpty() ? QString("Not all of the build workspace is understood: the folder of a texture that is not found may be missing.")
	                                : QString("No build workspace: textures are found by their paths only, not by their names.");
	notice.Detail = problem.isEmpty() ? unknown.join("\n") : problem;
	return notice;
}

std::vector<NLMTLDOC::SParticleFileNote> CDocumentBindingDocument::texturesLookedUpAgain(const QStringList &changed, const QStringList &vanished, bool folders)
{
	std::vector<NLMTLDOC::SParticleFileNote> said;
	if (!m_Document)
		return said;
	QSet<QString> keys;
	for (const QString &file : changed + vanished)
		keys.insert(dependencyKey(file));
	const auto reads = [&keys](const QStringList &files) {
		for (const QString &file : files)
			if (keys.contains(dependencyKey(file)))
				return true;
		return false;
	};
	// the particle systems: a file read again; a system whose textures changed made again for the view (a system whose file is
	// gone or does not load stays as it was read)
	bool particles = m_Document->rereadParticleSystems(changed + vanished, said);
	for (std::map<QString, SParticleView>::iterator it = m_ParticleViews.begin(); it != m_ParticleViews.end();)
	{
		if (folders || reads(it->second.TextureFiles))
		{
			it = m_ParticleViews.erase(it);
			particles = true;
		}
		else
		{
			++it;
		}
	}
	// the materials that read one of the files, by the files they read before and now (a file gone, one found again): their
	// problems found again, their samples drawn again, the view's material built again
	const std::vector<NLMTLDOC::TNodeId> problems = m_Document->refreshTextureProblems();
	QSet<NLMTLDOC::TNodeId> materials(problems.begin(), problems.end());
	for (NLMTLDOC::TNodeId id : m_Document->nodeIds())
	{
		const QStringList now = materialTextureFiles(id);
		if (reads(m_MaterialFiles.value(id).Files) || reads(now) || (folders && m_MaterialFiles.value(id).Files != now))
			materials.insert(id);
		m_MaterialFiles[id].Revision = m_Document->node(id)->revision();
		m_MaterialFiles[id].Files = now;
	}
	// a water shape of such a material and a flare that reads a file are made again
	QVector<quint32> rebuilt;
	for (std::map<int, SWaterView>::iterator it = m_Water.begin(); it != m_Water.end();)
	{
		if (materials.contains(m_Document->waterMaterial(it->first)))
		{
			rebuilt << (quint32)it->first + 1;
			it = m_Water.erase(it);
		}
		else
		{
			++it;
		}
	}
	for (std::map<int, SFlareView>::iterator it = m_Flares.begin(); it != m_Flares.end();)
	{
		if (folders || reads(flareTextureFiles(it->first)))
		{
			rebuilt << (quint32)it->first + 1;
			it = m_Flares.erase(it);
		}
		else
		{
			++it;
		}
	}
	for (NLMTLDOC::TNodeId id : materials)
	{
		++m_DiskRevisions[id];
		emit m_List->materialChanged((TMaterialId)id, false);
		std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator target = m_Targets.find(id);
		if (target != m_Targets.end())
			emit target->second->stateChanged();
	}
	if (!rebuilt.isEmpty())
		emit nodesRebuilt(rebuilt);
	if (particles)
		emit particlesChanged();
	return said;
}

NL3D::CAnimation *CDocumentBindingDocument::buildNodeAnimation(quint32 node) const
{
	// the node ids of previewNodes are the shape indices + 1
	return m_Document && node > 0 ? m_Document->buildDefaultAnimation((int)node - 1) : nullptr;
}

void CDocumentBindingDocument::onMaterialChanged(const NLMTLDOC::SMaterialChange &change)
{
	std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator it = m_Targets.find(change.Node);
	if (it != m_Targets.end())
	{
		QVector<NLMTL::CParamKey> keys;
		for (const NLMTL::CParamKey &key : change.Keys)
			keys.append(key);
		// the tracks are values of the texmap fields too; an empty list means any value
		if (!keys.isEmpty() || change.Tracks.empty())
			emit it->second->paramsChanged(keys);
		// the problems of the node are refreshed with every change, the name may have changed
		emit it->second->stateChanged();
	}
	emit m_List->materialChanged(change.Node, (change.Rebuild & NLMTLDOC::RebuildShape) != 0);
	if (m_Document)
	{
		for (NLMTLDOC::TNodeId parent : m_Document->parents(change.Node))
			emit m_List->materialChanged(parent, false);
		// the waters of the material show the change: their nodes come again
		QVector<quint32> waters;
		for (size_t i = 0; i < m_Document->shapes().size(); ++i)
		{
			if (m_Document->waterMaterial((int)i) == change.Node)
				waters.append((quint32)i + 1);
		}
		if (!waters.isEmpty())
			emit nodesRebuilt(waters);
		// the nodes that show the material, itself or in a Multi/Sub-Object: the notes of their properties (the texture animation of a
		// material that exports its texture matrix)
		std::set<NLMTLDOC::TNodeId> holders;
		std::vector<NLMTLDOC::TNodeId> pending(1, change.Node);
		while (!pending.empty())
		{
			const NLMTLDOC::TNodeId at = pending.back();
			pending.pop_back();
			if (!holders.insert(at).second)
				continue;
			for (NLMTLDOC::TNodeId parent : m_Document->parents(at))
				pending.push_back(parent);
		}
		QList<quint32> showing;
		for (NLMTLDOC::TSceneNodeId id : m_Document->sceneNodeIds())
		{
			const NLMTLDOC::SSceneNode *n = m_Document->sceneNode(id);
			// (and the levels of the multi-LOD shape of such a node, whose texture animation is the one of its materials)
			const NLMTLDOC::SSceneNode *lister = n && n->LodOf != NLMTLDOC::NoSceneNode ? m_Document->sceneNode(n->LodOf) : nullptr;
			if (n && (holders.count(n->Material) || (lister && holders.count(lister->Material))))
				showing.append((quint32)id);
		}
		if (!showing.isEmpty())
			emit m_Scene->nodeNotesChanged(showing);
	}
	if (change.NameChanged)
		emit m_List->listChanged();
}

void CDocumentBindingDocument::setViewLightmaps(bool on, const QString &unavailable)
{
	if (on == m_ViewLightmaps && unavailable == m_ViewLightmapsUnavailable)
		return;
	m_ViewLightmaps = on;
	m_ViewLightmapsUnavailable = unavailable;
	// the information line of the LightMap materials says what the view shows now
	for (std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator it = m_Targets.begin(); it != m_Targets.end(); ++it)
	{
		const NLMTLDOC::CMaterialNode *node = m_Document ? m_Document->node(it->first) : nullptr;
		if (node && node->kind() == NLMTLDOC::NodeNel && node->params().iShaderType == NLMTL::ShaderLightMap)
			emit it->second->stateChanged();
	}
}

void CDocumentBindingDocument::onStructureChanged()
{
	// the editor's copies of the file no longer agree, or agree again after a load: the window offers the reload
	const QString broken = m_Document ? m_Document->structureError() : QString();
	if (broken != m_StructureError)
	{
		m_StructureError = broken;
		emit diskStateChanged(m_ChangedOnDisk);
	}
	m_List->forgetUses();
	// targets of nodes that left the document go; the panel drops them with their objects
	for (std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>>::iterator it = m_Targets.begin(); it != m_Targets.end();)
	{
		if (!m_Document || !m_Document->node(it->first))
			it = m_Targets.erase(it);
		else
		{
			emit it->second->stateChanged();
			++it;
		}
	}
	emit m_List->listChanged();
}

void CDocumentBindingDocument::onShapesRebuilt(const QList<int> &shapes)
{
	QVector<quint32> nodes;
	for (int shape : shapes)
		nodes.append((quint32)shape + 1);
	emit nodesRebuilt(nodes);
}

void CDocumentBindingDocument::onReverted()
{
	// the node ids start again from 1: no target holds a valid node any more
	m_Targets.clear();
	m_Water.clear();
	m_Flares.clear();
	m_ParticleViews.clear();
	m_MaterialFiles.clear();
	m_List->forgetUses();
	++m_ContentRevision;
	checkDisk();
	emit m_List->listChanged();
	emit m_Scene->treeChanged();
	emit contentReplaced();
}

// ---------------------------------------------------------------------------------------------
// CDocumentSessionBinding

CDocumentSessionBinding::CDocumentSessionBinding(NLMTLDOC::CSession *session, QObject *parent)
    : IDocumentSession(parent)
    , m_Session(session)
{
	connect(session, &NLMTLDOC::CSession::documentClosed, this, [this](NLMTLDOC::CDocument *document) {
		const QString k = key(document->path());
		if (CDocumentBindingDocument *wrapped = m_Documents.take(k))
		{
			const QString path = document->path();
			delete wrapped;
			emit documentClosed(path);
		}
	});
}

CDocumentSessionBinding::~CDocumentSessionBinding()
{
	qDeleteAll(m_Documents);
	m_Documents.clear();
}

QString CDocumentSessionBinding::key(const QString &path)
{
	QString normalised = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	normalised = normalised.toLower();
#endif
	return normalised;
}

CDocumentBindingDocument *CDocumentSessionBinding::wrap(NLMTLDOC::CDocument *document)
{
	const QString k = key(document->path());
	CDocumentBindingDocument *wrapped = m_Documents.value(k, nullptr);
	if (!wrapped)
	{
		wrapped = new CDocumentBindingDocument(m_Session, document);
		m_Documents.insert(k, wrapped);
		// a revert of the open model shows its progress and its failure as an open does
		const QString path = document->path();
		connect(document, &NLMTLDOC::CDocument::loadStage, wrapped, [this, path](const QString &what) { emit loadProgress(path, what); });
		connect(document, &NLMTLDOC::CDocument::loadFailed, wrapped, [this, path](const QString &message) { emit loadFailed(path, message); });
	}
	return wrapped;
}

CDocumentBindingDocument *CDocumentSessionBinding::shown(const QString &path) const
{
	CDocumentBindingDocument *wrapped = m_Documents.value(key(path), nullptr);
	// a model whose revert failed is open no more: as after a failed open, a selection opens it again
	if (wrapped && (!wrapped->document() || wrapped->document()->loadState() == NLMTLDOC::LoadFailed))
		return nullptr;
	return wrapped;
}

void CDocumentSessionBinding::open(const QString &path)
{
	if (shown(path))
	{
		emit loadFinished(path);
		return;
	}
	if (CDocumentBindingDocument *failed = m_Documents.take(key(path)))
	{
		// its revert failed: the window lets go of it (documentClosed), the document opens again below
		delete failed;
		emit documentClosed(path);
	}
	QString error;
	NLMTLDOC::CDocument *document = m_Session->document(path);
	if (document && document->loadState() == NLMTLDOC::LoadFailed)
	{
		// a model that failed before is tried again, its probe too (what failed may have passed)
		if (m_Session->probe())
			m_Session->probe()->forget(path);
		m_Session->close(document);
		document = nullptr;
	}
	if (!document)
		document = m_Session->open(path, NLMTLDOC::OpenAsync, &error);
	if (!document)
	{
		emit loadFailed(path, error);
		return;
	}
	if (document->isLoaded())
	{
		wrap(document);
		emit loadFinished(path);
		return;
	}
	emit loadStarted(path);
	emit loadProgress(path, document->loadStageText());
	// a model asked for again while it still opens is watched once: one end of its load is told. The
	// watch ends with the load (the wrapper tells the progress of its reverts)
	if (m_Watched.contains(document))
		return;
	m_Watched.insert(document);
	QObject *watch = new QObject(this);
	const auto ended = [this, document, watch]() {
		m_Watched.remove(document);
		watch->deleteLater();
	};
	connect(document, &QObject::destroyed, watch, ended);
	QPointer<NLMTLDOC::CDocument> guarded(document);
	connect(document, &NLMTLDOC::CDocument::loaded, watch, [this, guarded, path, ended]() {
		ended();
		if (!guarded)
			return;
		wrap(guarded);
		emit loadFinished(path);
	});
	connect(document, &NLMTLDOC::CDocument::loadFailed, watch, [this, path, ended](const QString &message) {
		ended();
		emit loadFailed(path, message);
	});
	connect(document, &NLMTLDOC::CDocument::loadStage, watch, [this, path](const QString &what) { emit loadProgress(path, what); });
}

bool CDocumentSessionBinding::isLoading(const QString &path) const
{
	NLMTLDOC::CDocument *document = m_Session->document(path);
	return document && document->isLoading();
}

IEditorDocument *CDocumentSessionBinding::document(const QString &path) const
{
	return shown(path);
}

QList<IEditorDocument *> CDocumentSessionBinding::documents() const
{
	QList<IEditorDocument *> list;
	for (CDocumentBindingDocument *document : m_Documents)
	{
		if (shown(document->path()))
			list.append(document);
	}
	return list;
}

void CDocumentSessionBinding::close(const QString &path)
{
	if (NLMTLDOC::CDocument *document = m_Session->document(path))
		m_Session->close(document);
}

QList<NLMTLUI::STextureFolder> CDocumentSessionBinding::textureFolders(const QString &modelPath) const
{
	// the workspace projects that export the model first, the others by name, the folder of the model (doc/workspace.h)
	QList<NLMTLUI::STextureFolder> folders;
	const NLMTLDOC::STextureFolderList list = m_Session->textureFolderList(modelPath);
	for (const NLMTLDOC::STextureFolderEntry &entry : list.Entries)
	{
		NLMTLUI::STextureFolder folder;
		folder.DisplayPath = entry.Display;
		folder.AbsolutePath = entry.Absolute;
		folder.Group = entry.Group;
		folder.ModelProject = entry.ModelProject;
		folder.Marks = entry.Marks;
		folder.Missing = entry.Missing;
		QStringList tip;
		tip << QString("Named by %1").arg(entry.Sources.join("; "));
		if (entry.Missing)
			tip << QString("This folder cannot be used: %1").arg(entry.Reason);
		folder.ToolTip = tip.join("\n");
		folders.append(folder);
	}
	return folders;
}

IDocumentSession::STextureFolderNotes CDocumentSessionBinding::textureFolderNotes() const
{
	const NLMTLDOC::STextureFolderList list = m_Session->textureFolderList(QString());
	STextureFolderNotes notes;
	notes.Messages = list.Messages;
	notes.Details = list.Details;
	return notes;
}

void CDocumentSessionBinding::refreshTextureFolders()
{
	m_Session->reloadTextureFolders();
	for (CDocumentBindingDocument *document : m_Documents)
		document->texturesLookedUpAgain(QStringList(), QStringList(), true);
}

int CDocumentSessionBinding::textureLookupFolderCount() const
{
	return (int)m_Session->textureFolders().size();
}

QString CDocumentSessionBinding::textureBrowseBase() const
{
	return m_Session->graphics();
}

void CDocumentSessionBinding::setPreferredStorage(bool inFile)
{
	NLMTLDOC::setPreferredMetadataStorage(inFile);
}
