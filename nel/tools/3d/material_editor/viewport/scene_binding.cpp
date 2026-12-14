/**
 * \file scene_binding.cpp
 * \brief The open document in the view: its shapes, the live materials, the texture set, the
 * highlight of the selected material, picking, and the playback of the texture animations.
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

#include "viewport/scene_binding.h"
#include "viewport/panoply_view.h"
#include "viewport/preview_material.h"
#include "viewport/viewport_core.h"
#include "viewport/zone_view.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>

#include <QFileInfo>

#include <set>

#include <nel/3d/animation.h>
#include <nel/3d/animation_set.h>
#include <nel/3d/channel_mixer.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_base_instance.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/mesh_multi_lod_instance.h>
#include <nel/3d/particle_system_model.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/texture_bump.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_grouped.h>
#include <nel/3d/texture_mem.h>
#include <nel/3d/transform_shape.h>
#include <nel/3d/water_shape.h>

#include <algorithm>
#include <cmath>

const int CSceneBinding::FlashDuration;

namespace {

bool isWater(const NL3D::IShape &shape)
{
	return dynamic_cast<const NL3D::CWaterShape *>(&shape) != nullptr;
}

/// The colour of the flash.
const NLMISC::CRGBA s_FlashColour(255, 170, 40);

/// The flat material of a pick code: the colour comes from a texture of one pixel, which no vertex
/// colour and no light changes.
NL3D::CMaterial pickMaterial(uint32 code, bool doubleSided)
{
	uint8 *pixel = new uint8[4];
	pixel[0] = (uint8)(code & 0xff);
	pixel[1] = (uint8)((code >> 8) & 0xff);
	pixel[2] = (uint8)((code >> 16) & 0xff);
	pixel[3] = 255;
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(pixel, 4, true, false, 1, 1);
	texture->setShareName(NLMISC::toString("nl_material_editor:pick:%u", code));
	texture->setFilterMode(NL3D::ITexture::Nearest, NL3D::ITexture::NearestMipMapOff);
	NL3D::CMaterial material;
	material.initUnlit();
	material.setColor(NLMISC::CRGBA::White);
	material.setTexture(0, texture);
	material.texEnvOpRGB(0, NL3D::CMaterial::Replace);
	material.texEnvArg0RGB(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcColor);
	material.texEnvOpAlpha(0, NL3D::CMaterial::Replace);
	material.texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
	material.setDoubleSided(doubleSided);
	material.setZWrite(true);
	material.setBlend(false);
	material.setAlphaTest(false);
	return material;
}

/// The render passes of an instance from the materials it has now, by the rule NL3D sets them with
/// when it makes the instance from its shape (CMeshBase::compileRunTime): in the opaque pass when
/// one of its materials does not blend, in the transparent pass when one blends; each pass then
/// draws the materials whose blend flag matches it. The flag is CMaterial::getBlend() alone (Alpha
/// Blend of the NeL Material; opacity, blend functions and alpha test do not move a material to
/// another pass). A multi LOD instance keeps the passes the view gives it (both).
void updatePasses(NL3D::CMeshBaseInstance *instance)
{
	if (!instance || dynamic_cast<NL3D::CMeshMultiLodInstance *>(instance))
		return;
	bool opaque = false;
	bool transparent = false;
	for (uint i = 0; i < instance->Materials.size(); ++i)
	{
		if (instance->Materials[i].getBlend())
			transparent = true;
		else
			opaque = true;
	}
	instance->setOpacity(opaque);
	instance->setTransparency(transparent);
}

/// The texture of the first stage of a LightMap material that has none: white, so that the lightmaps
/// show as they are. The Direct3D driver stops on a LightMap material without one (CDriverD3D::setShaderTexture
/// reads the texture before it looks whether there is one), and the OpenGL 3 driver draws it black.
NL3D::ITexture *whiteLightmapBase()
{
	uint8 *pixel = new uint8[4];
	pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(pixel, 4, true, false, 1, 1);
	texture->setShareName("nl_material_editor:lightmap:white");
	return texture;
}

NLMISC::CRGBA mix(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b, float t)
{
	NLMISC::CRGBA result;
	result.blendFromui(a, b, (uint)(t * 256.f));
	result.A = a.A;
	return result;
}

/// The time of the slot of an animation from begin to end at a time of the timeline (from 0): it loops over its length
NL3D::TAnimationTime loopedTime(double begin, double end, double seconds)
{
	const double length = end - begin;
	return (NL3D::TAnimationTime)(length > 0.0 ? begin + std::fmod(std::max(0.0, seconds), length) : begin);
}

} // namespace

CSceneBinding::CSceneBinding(CViewportCore *core, QObject *parent)
    : QObject(parent)
    , m_Core(core)
{
}

CSceneBinding::~CSceneBinding()
{
	releaseAnimations();
}

namespace {

/// A role whose shapes the view draws in a look of its own, not with the materials of the document: the collision
/// meshes, the portals and the clusters, which the game never draws.
bool roleHasOwnLook(NLMTLDOC::TShapeRole role)
{
	return role == NLMTLDOC::ShapeCollision || role == NLMTLDOC::ShapeCollisionExterior || role == NLMTLDOC::ShapePortal || role == NLMTLDOC::ShapeCluster;
}

/// The color of a role that has a look of its own: green for the collision of an interior, blue for that of the
/// exterior, yellow for a portal, cyan for a cluster.
NLMISC::CRGBA roleLookColor(NLMTLDOC::TShapeRole role)
{
	switch (role)
	{
	case NLMTLDOC::ShapeCollisionExterior:
		return NLMISC::CRGBA(70, 130, 255);
	case NLMTLDOC::ShapePortal:
		return NLMISC::CRGBA(255, 215, 50);
	case NLMTLDOC::ShapeCluster:
		return NLMISC::CRGBA(40, 215, 225);
	default:
		return NLMISC::CRGBA(70, 215, 105);
	}
}

/// The look of a role that has one: its flat color (roleLookColor), lit by the lights of the view so that its form
/// reads, translucent so that what it covers is seen, both sides drawn.
NL3D::CMaterial roleLook(NLMTLDOC::TShapeRole role)
{
	const NLMISC::CRGBA color = roleLookColor(role);
	const NLMISC::CRGBA ambient((uint8)(color.R * 6 / 10), (uint8)(color.G * 6 / 10), (uint8)(color.B * 6 / 10));
	NL3D::CMaterial look;
	look.initLighted();
	look.setLighting(true, NLMISC::CRGBA::Black, ambient, color, NLMISC::CRGBA::Black, 10.f);
	look.setOpacity(150);
	look.setBlend(true);
	look.setSrcBlend(NL3D::CMaterial::srcalpha);
	look.setDstBlend(NL3D::CMaterial::invsrcalpha);
	look.setZWrite(false);
	look.setDoubleSided(true);
	return look;
}

} // namespace

void CSceneBinding::setDocument(IEditorDocument *document)
{
	if (m_Document)
	{
		disconnect(m_Document, nullptr, this, nullptr);
		if (m_Document->materials())
			disconnect(m_Document->materials(), nullptr, this, nullptr);
	}
	// what was hidden or outlined was of the other model
	if (document != m_Document)
		m_OutlinedNodes.clear();
	m_Document = document;
	m_HiddenNodes.clear();
	if (document)
	{
		IMaterialList *list = document->materials();
		connect(list, &IMaterialList::materialChanged, this, [this](TMaterialId id) { onMaterialChanged(id); });
		connect(list, &IMaterialList::listChanged, this, &CSceneBinding::refreshMaterials);
		connect(document, &IEditorDocument::nodesRebuilt, this, &CSceneBinding::onNodesRebuilt);
		connect(document, &IEditorDocument::zonesChanged, this, &CSceneBinding::onZonesChanged);
		connect(document, &IEditorDocument::helpersChanged, this, &CSceneBinding::refreshHelpers);
		connect(document, &IEditorDocument::particlesChanged, this, &CSceneBinding::onParticlesChanged);
		connect(document, &IEditorDocument::contentReplaced, this, &CSceneBinding::load);
		connect(document, &IEditorDocument::animationsChanged, this, [this]() {
			// taken again from the document, which read them again
			m_HasAnimation = -1;
			const bool taken = !m_Animations.empty();
			releaseAnimations();
			if (taken || m_Playing)
				setupAnimations();
		});
		connect(document, &QObject::destroyed, this, [this]() {
			m_Document = nullptr;
			unload();
			emit documentShown(nullptr);
		});
	}
	load();
}

void CSceneBinding::unload()
{
	releaseAnimations();
	m_HasAnimation = -1;
	m_Playing = false;
	m_AnimationTime = 0.0;
	applyAnimateFlags();
	m_Flash = 0;
	// the places hold materials of the instances that go
	m_FlashNodes.clear();
	m_FlashPlaces.clear();
	m_HeldHighlight = false;
	m_HeldAnimations.clear();
	m_Nodes.clear();
	m_Particles.clear();
	m_SelectionLod.clear();
	m_Built.clear();
	m_BuiltLightmap.clear();
	m_Core->clear();
	m_Core->setDocumentHelpers(std::vector<SViewHelper>());
	updateOutline();
}

void CSceneBinding::load()
{
	// playing goes on with what comes (another model, the file again after a revert), so that Play
	// says what the view does
	const bool playing = m_Playing;
	unload();
	if (!m_Document)
	{
		// no scene: the view is empty (the window shows its start page instead)
		emit animationAvailable(false);
		emit documentShown(nullptr);
		return;
	}
	m_Shown = m_Core->options().Shown;
	const std::vector<SPreviewNode> nodes = m_Document->previewNodes();
	for (const SPreviewNode &node : nodes)
	{
		// what the file hides of the nodes the export does not write starts hidden, until its eye shows it
		if (node.StartsHidden)
			m_HiddenNodes.insert(node.Id);
		addNode(node);
	}
	addZones();
	// what the view draws for the nodes that are no shapes (the helpers of the lights come with the lighting); the helper
	// of a node the file hides starts hidden, until its eye shows it
	m_HelpersStartedHidden.clear();
	for (quint32 helper : m_Document->previewHiddenHelpers())
	{
		m_HiddenNodes.insert(helper);
		m_HelpersStartedHidden.insert(helper);
	}
	// (a particle system is under the view node of the helpers of its node: hidden with them)
	addParticles();
	m_Core->setDocumentHelpers(m_Document->previewHelpers());
	applyHelperState();
	applyLod();
	// a new model: the three-quarter view on all of it
	m_Core->resetView();
	// the sizes of its textures read again, the Textures switch as it is now
	m_TextureModes.clear();
	m_ShownTextures = m_Core->options().Textures;
	refreshMaterials();
	updateOutline();
	// Play moves the animations of the nodes and what moves by itself (the checks under Play)
	const bool available = playable();
	if (playing && available)
	{
		m_Playing = true;
		setupAnimations();
		m_PlayClock.start();
		applyAnimateFlags();
	}
	emit animationAvailable(available);
	emit documentShown(m_Document);
}

void CSceneBinding::addNode(const SPreviewNode &node)
{
	if (!node.Shape)
		return;
	SNodeInstance &entry = m_Nodes[node.Id];
	entry.Instance = m_Core->addInstance(node.Shape, node.Matrix);
	entry.Materials = node.Materials;
	entry.Name = node.Name;
	entry.Matrix = node.Matrix;
	entry.Role = node.Role;
	entry.LodLevels = node.LodLevels;
	// a collision mesh is drawn in the look of its role, with none of the materials of the document
	if (roleHasOwnLook(node.Role))
	{
		entry.Materials.assign(node.Materials.size(), 0);
		applyRoleLook(entry);
	}
	applyVisibility(node.Id);
	applyLodOf(node.Id);
}

void CSceneBinding::addParticles()
{
	for (const SPreviewParticleSystem &system : m_Document->previewParticles())
	{
		if (!system.Shape)
			continue;
		SParticleInstance &entry = m_Particles[system.ViewNode];
		entry.Source = system;
		entry.Instance = 0;
		entry.Drawn = false;
		applyParticleVisibility(system.ViewNode);
	}
}

void CSceneBinding::applyParticleVisibility(quint32 node)
{
	std::map<quint32, SParticleInstance>::iterator it = m_Particles.find(node);
	if (it == m_Particles.end())
		return;
	SParticleInstance &entry = it->second;
	const bool drawn = (m_Shown & showBit(ShowParticles)) != 0 && !m_HiddenNodes.count(node);
	if (drawn == entry.Drawn)
		return;
	entry.Drawn = drawn;
	// A system the view does not draw is no instance of its scene: a hidden system would stand still with the lights it
	// emitted lighting the scene (they follow the visibility of their system as it runs). One drawn again is made again, and
	// plays from its start (also one that ended by its die condition, which NeL never runs again).
	if (entry.Instance)
		m_Core->removeInstance(entry.Instance);
	entry.Instance = drawn ? m_Core->addInstance(entry.Source.Shape, entry.Source.Matrix) : 0;
}

void CSceneBinding::onParticlesChanged()
{
	if (!m_Document)
		return;
	// the instances go and come back with the systems as they are now; the eyes and the filter stay
	for (std::map<quint32, SParticleInstance>::iterator it = m_Particles.begin(); it != m_Particles.end(); ++it)
		m_Core->removeInstance(it->second.Instance);
	m_Particles.clear();
	addParticles();
}

namespace {

/// The key of a texture file as the view's textures name it (CPreviewTextureFile::getShareName)
std::string textureFileKey(const std::string &path)
{
	return NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(path, false));
}

/// The textures of files a texture is made of: itself, the faces of a cube, the parts of a blend, the textures of an animated
/// group, the height map of a bump texture
void collectTextureFiles(NL3D::ITexture *texture, std::map<std::string, NLMISC::CSmartPtr<NL3D::ITexture>> &found)
{
	if (!texture)
		return;
	if (CPreviewTextureFile *file = dynamic_cast<CPreviewTextureFile *>(texture))
	{
		if (!file->path().empty())
			found.insert(std::make_pair(textureFileKey(file->path()), NLMISC::CSmartPtr<NL3D::ITexture>(file)));
	}
	else if (NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		for (uint face = 0; face < 6; ++face)
			collectTextureFiles(cube->getTexture((NL3D::CTextureCube::TFace)face), found);
	}
	else if (NL3D::CTextureBlend *blend = dynamic_cast<NL3D::CTextureBlend *>(texture))
	{
		for (uint k = 0; k < 2; ++k)
			collectTextureFiles(blend->getBlendtexture(k), found);
	}
	else if (NL3D::CTextureGrouped *group = dynamic_cast<NL3D::CTextureGrouped *>(texture))
	{
		std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> parts(group->getNbTextures());
		if (!parts.empty())
			group->getTextures(&parts[0]);
		for (const NLMISC::CSmartPtr<NL3D::ITexture> &part : parts)
			collectTextureFiles(part, found);
	}
	else if (NL3D::CTextureBump *bump = dynamic_cast<NL3D::CTextureBump *>(texture))
	{
		collectTextureFiles(bump->getHeightMap(), found);
	}
}

void collectMaterialTextureFiles(const NL3D::CMaterial &material, std::map<std::string, NLMISC::CSmartPtr<NL3D::ITexture>> &found)
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
		collectTextureFiles(material.getTexture((uint8)stage), found);
}

} // namespace

void CSceneBinding::reloadTextures(const QStringList &files)
{
	// (the .ps file of a particle system is no texture: its system is made again from the document)
	std::set<std::string> systems;
	for (std::map<quint32, SParticleInstance>::const_iterator it = m_Particles.begin(); it != m_Particles.end(); ++it)
		systems.insert(textureFileKey(it->second.Source.File.toUtf8().constData()));
	std::set<std::string> wanted;
	for (const QString &file : files)
	{
		const std::string key = textureFileKey(file.toUtf8().constData());
		if (QFileInfo(file).isFile() && !systems.count(key))
			wanted.insert(key);
	}
	if (!wanted.empty())
	{
		// a texture of each file as the view has it (with the settings its material or particle gave it), else one made for the
		// file: the driver reads the file again into the texture they all share by their name
		std::map<std::string, NLMISC::CSmartPtr<NL3D::ITexture>> found;
		for (const QMap<TMaterialId, NL3D::CMaterial> *built : { &m_Built, &m_BuiltLightmap })
			for (QMap<TMaterialId, NL3D::CMaterial>::const_iterator it = built->constBegin(); it != built->constEnd(); ++it)
				collectMaterialTextureFiles(it.value(), found);
		for (uint32 id : m_Core->instanceIds())
		{
			if (NL3D::CMeshBaseInstance *mesh = meshInstance(id))
			{
				for (const NL3D::CMaterial &material : mesh->Materials)
					collectMaterialTextureFiles(material, found);
			}
			NL3D::IShape *shape = m_Core->shape(id);
			if (NL3D::CParticleSystemShape *particles = dynamic_cast<NL3D::CParticleSystemShape *>(shape))
			{
				for (uint k = 0; k < particles->getNumCachedTextures(); ++k)
					collectTextureFiles(particles->getCachedTexture(k), found);
			}
			else if (NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>(shape))
			{
				for (uint k = 0; k < 2; ++k)
				{
					collectTextureFiles(water->getEnvMap(k), found);
					collectTextureFiles(water->getHeightMap(k), found);
				}
				collectTextureFiles(water->getColorMap(), found);
			}
			else if (NL3D::CFlareShape *flare = dynamic_cast<NL3D::CFlareShape *>(shape))
			{
				for (uint k = 0; k < NL3D::MaxFlareNum; ++k)
					collectTextureFiles(flare->getTexture(k), found);
			}
		}
		for (const QString &file : files)
		{
			const std::string key = textureFileKey(file.toUtf8().constData());
			if (!wanted.count(key))
				continue;
			std::map<std::string, NLMISC::CSmartPtr<NL3D::ITexture>>::const_iterator texture = found.find(key);
			NLMISC::CSmartPtr<NL3D::ITexture> reloaded = texture != found.end() ? texture->second : NLMISC::CSmartPtr<NL3D::ITexture>(new CPreviewTextureFile(file.toUtf8().constData()));
			m_Core->reloadTexture(*reloaded);
			++m_TextureReloads;
			wanted.erase(key);
		}
	}
	// the stand-ins of the Textures switch keep what they read of the textures (their sizes, their alpha): made again
	m_TextureModes.clear();
	if (m_ShownTextures != TexturesShown)
		reassignAll();
}

std::vector<quint32> CSceneBinding::particleNodes() const
{
	std::vector<quint32> nodes;
	for (std::map<quint32, SParticleInstance>::const_iterator it = m_Particles.begin(); it != m_Particles.end(); ++it)
		nodes.push_back(it->first);
	return nodes;
}

uint32 CSceneBinding::particleInstance(quint32 node) const
{
	std::map<quint32, SParticleInstance>::const_iterator it = m_Particles.find(node);
	return it == m_Particles.end() ? 0 : it->second.Instance;
}

bool CSceneBinding::isParticleSystemDrawn(quint32 node) const
{
	std::map<quint32, SParticleInstance>::const_iterator it = m_Particles.find(node);
	return it != m_Particles.end() && it->second.Drawn;
}

void CSceneBinding::addZones(bool withBank)
{
	const std::vector<SPreviewZone> zones = m_Document->previewZones();
	if (zones.empty())
		return;
	const NL3D::CTileBank *bank = m_Document->landscapeBank();
	// (the landscape is made anew with a bank it is given: its zones and their textures go)
	if (withBank || (bank != nullptr) != m_Core->hasLandscape())
		m_Core->setLandscapeBank(bank);
	// the mesh of the patches: drawn by the pick frames only when the landscape shows the zone, else in the checks
	// of a texture not found, unlit, so that it cannot be taken for the landscape
	NL3D::CMaterial material;
	material.initUnlit();
	material.setDoubleSided(true);
	if (!bank)
		material.setTexture(0, new CPlaceholderTexture());
	uint16 viewId = 1;
	for (const SPreviewZone &zone : zones)
	{
		SNodeInstance &entry = m_Nodes[zone.Id];
		entry.Instance = m_Core->addInstance(buildZoneMesh(zone.Patches, material), NLMISC::CMatrix::Identity);
		entry.Materials.assign(1, 0);
		entry.Name = zone.Name;
		entry.ZoneView = viewId;
		entry.Landscape = bank != nullptr;
		if (bank)
			m_Core->setLandscapeZone(viewId, zone.Patches, zone.ZoneId);
		++viewId;
		applyVisibility(zone.Id);
	}
}

void CSceneBinding::applyVisibility(quint32 node)
{
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	if (it == m_Nodes.end())
		return;
	const bool visible = isNodeDrawn(node);
	// Frame All frames what the view shows
	m_Core->setInstanceFramed(it->second.Instance, visible);
	if (it->second.LightmappedInstance)
		m_Core->setInstanceFramed(it->second.LightmappedInstance, visible);
	if (it->second.Landscape)
	{
		// the landscape draws the zone, its mesh is for the pick frames
		m_Core->setInstanceVisible(it->second.Instance, false);
		m_Core->setLandscapeZoneVisible(it->second.ZoneView, visible);
		return;
	}
	// a lightmapped node shows its lightmapped shape, its stand-in stays hidden
	if (it->second.LightmappedInstance)
	{
		m_Core->setInstanceVisible(it->second.Instance, false);
		m_Core->setInstanceVisible(it->second.LightmappedInstance, visible);
	}
	else
	{
		m_Core->setInstanceVisible(it->second.Instance, visible);
	}
}

void CSceneBinding::setNodeVisible(quint32 node, bool visible)
{
	if (visible)
		m_HiddenNodes.erase(node);
	else
		m_HiddenNodes.insert(node);
	if (isHelperNode(node))
	{
		applyHelperState();
		applyParticleVisibility(node);
	}
	applyVisibility(node);
	// a hidden node has no outline
	updateOutline();
}

bool CSceneBinding::isNodeVisible(quint32 node) const
{
	return !m_HiddenNodes.count(node);
}

bool CSceneBinding::roleShown(NLMTLDOC::TShapeRole role) const
{
	return (m_Shown & showBit(showCategoryOfRole(role))) != 0;
}

bool CSceneBinding::entryShown(const SNodeInstance &entry) const
{
	// a landscape zone is shown by its own category, a shape by its role
	return entry.ZoneView != 0 ? (m_Shown & showBit(ShowZones)) != 0 : roleShown(entry.Role);
}

bool CSceneBinding::isNodeDrawn(quint32 node) const
{
	if (isHelperNode(node))
		return m_Core->helpers().isDrawn(node);
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	return it != m_Nodes.end() && !m_HiddenNodes.count(node) && entryShown(it->second);
}

bool CSceneBinding::isNodeInShow(quint32 node) const
{
	if (isHelperNode(node))
		return m_Core->helpers().isShown(node);
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	return it != m_Nodes.end() && entryShown(it->second);
}

sint CSceneBinding::lodSlotOf(quint32 node) const
{
	// a LOD node selected shows its level, the last one selected of a shape having its way
	for (std::vector<std::pair<quint32, uint>>::const_reverse_iterator it = m_SelectionLod.rbegin(); it != m_SelectionLod.rend(); ++it)
		if (it->first == node)
			return (sint)it->second;
	const sint32 lod = m_Core->options().Lod;
	if (lod >= 2)
		return (sint)lod - 1;
	return lod == LodByDistance ? -1 : 0;
}

void CSceneBinding::applyLodOf(quint32 node)
{
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	if (it == m_Nodes.end() || it->second.ZoneView != 0)
		return;
	for (uint32 instance : { it->second.Instance, it->second.LightmappedInstance })
		if (instance != 0 && m_Core->instanceIsMultiLod(instance))
			m_Core->setInstanceLod(instance, lodSlotOf(node));
}

void CSceneBinding::applyLod()
{
	const sint32 lod = m_Core->options().Lod;
	m_AppliedLod = lod;
	m_Core->setLodByDistance(lod == LodByDistance);
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		applyLodOf(it->first);
	// the framing and the outline are those of the level shown
	updateOutline();
	const uint levels = lodLevels();
	std::vector<bool> some, all;
	lodCoarseLevels(some, all);
	if (levels != m_ReportedLodLevels || some != m_ReportedCoarseSome || all != m_ReportedCoarseAll)
	{
		m_ReportedLodLevels = levels;
		m_ReportedCoarseSome = some;
		m_ReportedCoarseAll = all;
		emit lodShownChanged();
	}
}

uint CSceneBinding::lodLevels() const
{
	uint levels = 1;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.ZoneView != 0 || !isNodeInShow(it->first))
			continue;
		levels = std::max(levels, m_Core->instanceLodCount(it->second.Instance));
	}
	return levels;
}

void CSceneBinding::lodCoarseLevels(std::vector<bool> &inSome, std::vector<bool> &inAll) const
{
	// level n (the slot n - 1) of the shapes shown that have levels
	const uint levels = lodLevels();
	inSome.assign(levels + 1, false);
	inAll.assign(levels + 1, true);
	std::vector<uint> have(levels + 1, 0);
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.ZoneView != 0 || !isNodeInShow(it->first))
			continue;
		for (size_t s = 0; s < it->second.LodLevels.size() && s < levels; ++s)
		{
			++have[s + 1];
			if (it->second.LodLevels[s].Coarse)
				inSome[s + 1] = true;
			else
				inAll[s + 1] = false;
		}
	}
	for (uint level = 0; level <= levels; ++level)
		if (have[level] == 0)
			inAll[level] = false;
}

uint CSceneBinding::lodOfSelection() const
{
	return m_SelectionLod.empty() ? 0 : m_SelectionLod.back().second + 1;
}

void CSceneBinding::setSelectionLod(const std::vector<std::pair<quint32, uint>> &slotsOfViewNodes)
{
	if (slotsOfViewNodes == m_SelectionLod)
		return;
	m_SelectionLod = slotsOfViewNodes;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		applyLodOf(it->first);
	emit lodShownChanged();
}

uint CSceneBinding::lodShownOfNode(quint32 node) const
{
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	return it == m_Nodes.end() ? 0 : m_Core->instanceLodShown(it->second.shown());
}

void CSceneBinding::applyShown()
{
	const uint32 shown = m_Core->options().Shown;
	if (shown == m_Shown)
		return;
	m_Shown = shown;
	// a flash holds the materials of instances that may go out of the view
	stopNodeFlash();
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		applyVisibility(it->first);
	for (const quint32 node : particleNodes())
		applyParticleVisibility(node);
	applyHelperState();
	// (the levels the shapes shown have)
	applyLod();
	updateOutline();
	// Play is there for what the view shows
	emit animationAvailable(playable());
	emit shownNodesChanged();
}

void CSceneBinding::applyHelperState()
{
	CHelperOverlay &helpers = m_Core->helpers();
	// (each kind of helper by the category of the view filter it is shown with)
	for (int kind = 0; kind < HelperKindCount; ++kind)
		helpers.setKindShown((THelperKind)kind, (m_Shown & showBit(helperShowCategory((THelperKind)kind))) != 0);
	std::set<quint32> hidden, selected;
	for (quint32 node : m_HiddenNodes)
		if (isHelperNode(node))
			hidden.insert(node);
	for (quint32 node : m_OutlinedNodes)
		if (isHelperNode(node))
			selected.insert(node);
	helpers.setHidden(hidden);
	helpers.setSelected(selected);
}

void CSceneBinding::applyRoleLook(const SNodeInstance &entry)
{
	if (!roleHasOwnLook(entry.Role))
		return;
	NL3D::CMeshBaseInstance *instance = meshInstance(entry.Instance);
	if (!instance)
		return;
	const NL3D::CMaterial look = roleLook(entry.Role);
	for (uint i = 0; i < instance->Materials.size(); ++i)
		instance->Materials[i] = look;
	updatePasses(instance);
}

bool CSceneBinding::setLightmappedShape(quint32 node, const NLMISC::CSmartPtr<NL3D::IShape> &shape, QString *error)
{
	std::map<quint32, SNodeInstance>::iterator it = m_Nodes.find(node);
	if (it == m_Nodes.end() || !m_Document)
	{
		if (error)
			*error = QString("node %1 is not shown").arg(node);
		return false;
	}
	SNodeInstance &entry = it->second;
	if (shape)
	{
		const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>((const NL3D::IShape *)shape);
		if (!mesh || mesh->getNbMaterial() != entry.Materials.size())
		{
			if (error)
				*error = QString("the lightmapped shape has %1 materials, the view's %2").arg(mesh ? mesh->getNbMaterial() : 0).arg(entry.Materials.size());
			return false;
		}
	}
	if (entry.Lightmapped == shape)
		return true;
	// a flash of the node holds places of the instance it showed
	if (m_FlashNodes.contains(node))
		stopNodeFlash();
	// the node's animation stays: its mixer goes with the instance it refers to, and a new one follows the
	// instance shown now
	unbindAnimation(node);
	if (entry.LightmappedInstance)
		m_Core->removeInstance(entry.LightmappedInstance);
	entry.LightmappedInstance = 0;
	entry.Lightmapped = shape;
	// the stand-in stays, hidden, so that it comes back exactly as it was
	if (shape)
		entry.LightmappedInstance = m_Core->addInstance(shape, entry.Matrix);
	applyLodOf(node);
	applyVisibility(node);
	// the outline goes around the instance shown now
	updateOutline();
	QVector<TMaterialId> touched;
	for (TMaterialId id : entry.Materials)
	{
		if (id != 0 && !touched.contains(id))
			touched.append(id);
	}
	for (TMaterialId id : touched)
		buildMaterial(id);
	if (SAnimation *animation = animationOf(node))
		bindAnimation(*animation);
	return true;
}

void CSceneBinding::clearLightmappedShapes()
{
	std::vector<quint32> lightmapped;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.Lightmapped)
			lightmapped.push_back(it->first);
	}
	for (quint32 node : lightmapped)
		setLightmappedShape(node, nullptr);
}

bool CSceneBinding::isLightmapped(quint32 node) const
{
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	return it != m_Nodes.end() && it->second.Lightmapped;
}

std::vector<std::pair<quint32, QString>> CSceneBinding::shownNodes() const
{
	std::vector<std::pair<quint32, QString>> nodes;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		if (it->second.ZoneView == 0 && it->second.Role == NLMTLDOC::ShapeExported)
			nodes.push_back(std::make_pair(it->first, it->second.Name));
	return nodes;
}

const CSceneBinding::SNodeInstance *CSceneBinding::nodeOfInstance(uint32 instance) const
{
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.Instance == instance || (it->second.LightmappedInstance != 0 && it->second.LightmappedInstance == instance))
			return &it->second;
	}
	return nullptr;
}

bool CSceneBinding::lightmappedMaterial(const SNodeInstance &node, uint index, TMaterialId id, NL3D::CMaterial &shown)
{
	const NL3D::CMeshBase *mesh = node.Lightmapped ? dynamic_cast<const NL3D::CMeshBase *>((const NL3D::IShape *)node.Lightmapped) : nullptr;
	if (!mesh || index >= mesh->getNbMaterial() || mesh->getMaterial(index).getShader() != NL3D::CMaterial::LightMap)
		return false;
	const NL3D::CMaterial &lightmapped = mesh->getMaterial(index);
	if (!m_BuiltLightmap.contains(id))
	{
		NL3D::CMaterial built;
		QString error;
		if (!m_Document->materials()->previewLightmapMaterial(id, built, error))
		{
			// the panel lists why; the view shows that something is wrong
			NL3D::CMaterial failed;
			buildErrorMaterial(failed);
			m_BuiltLightmap[id] = failed;
		}
		else
		{
			m_BuiltLightmap[id] = built;
		}
	}
	shown = shownMaterial(m_BuiltLightmap[id]);
	if (shown.getShader() != NL3D::CMaterial::LightMap)
		return true;
	if (!shown.getTexture(0))
		shown.setTexture(0, whiteLightmapBase());
	// the lightmaps of the shape, as the lightmapper set the material up (unlit, white)
	for (uint stage = 0; stage < lightmapped._LightMaps.size(); ++stage)
	{
		shown.setLightMap(stage, lightmapped._LightMaps[stage].Texture);
		shown.setLMCColors(stage, lightmapped._LightMaps[stage].LMCAmbient, lightmapped._LightMaps[stage].LMCDiffuse);
	}
	shown.setLightMapMulx2(lightmapped._LightMapsMulx2);
	shown.setLighting(false);
	shown.setColor(NLMISC::CRGBA(255, 255, 255, 255));
	return true;
}

uint32 CSceneBinding::instanceOfNode(quint32 node) const
{
	std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
	return it == m_Nodes.end() ? 0 : it->second.shown();
}

TMaterialId CSceneBinding::materialAt(uint32 instance, uint index) const
{
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (it->second.shown() == instance)
			return index < it->second.Materials.size() ? it->second.Materials[index] : 0;
	}
	return 0;
}

QVector<QPair<uint32, uint>> CSceneBinding::placesOf(TMaterialId id) const
{
	QVector<QPair<uint32, uint>> places;
	if (id == 0)
		return places;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		for (uint i = 0; i < it->second.Materials.size(); ++i)
		{
			if (it->second.Materials[i] == id)
				places.append(qMakePair(it->second.shown(), i));
		}
	}
	return places;
}

NL3D::CMeshBaseInstance *CSceneBinding::meshInstance(uint32 instance) const
{
	NL3D::UInstance handle = m_Core->instance(instance);
	if (handle.empty())
		return nullptr;
	return dynamic_cast<NL3D::CMeshBaseInstance *>(handle.getObjectPtr());
}

NL3D::CMaterial CSceneBinding::shownMaterial(const NL3D::CMaterial &material)
{
	NL3D::CMaterial shown = withTextureSet(material);
	m_TextureModes.apply(shown, m_ShownTextures);
	return shown;
}

void CSceneBinding::applyTextureMode()
{
	m_ShownTextures = m_Core->options().Textures;
	// a flash holds the materials it tints as they were shown: they are shown again as the switch makes them
	stopFlash();
	stopNodeFlash();
	reassignAll();
}

void CSceneBinding::reassignAll()
{
	// every material of the view: the stand-ins' budget counts the textures they show now (with the textures shown, what was
	// read of them is kept for the next switch)
	const bool pass = m_ShownTextures != TexturesShown;
	if (pass)
		m_TextureModes.beginPass();
	for (QMap<TMaterialId, NL3D::CMaterial>::const_iterator it = m_Built.constBegin(); it != m_Built.constEnd(); ++it)
		assign(it.key(), it.value());
	if (pass)
		m_TextureModes.endPass();
}

void CSceneBinding::setOutlinedNodes(const QVector<quint32> &nodes)
{
	m_OutlinedNodes = nodes;
	updateOutline();
}

void CSceneBinding::updateOutline()
{
	// a selected helper is drawn brighter (it is no instance: the outline goes around none)
	applyHelperState();
	// a zone the landscape draws is outlined through the mesh of its patches, which the view keeps hidden
	std::vector<uint32> instances, standIns;
	for (quint32 node : m_OutlinedNodes)
	{
		std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(node);
		if (it == m_Nodes.end() || !isNodeDrawn(node))
			continue;
		if (it->second.Landscape)
			standIns.push_back(it->second.Instance);
		else
			instances.push_back(it->second.shown());
	}
	m_Core->setOutlinedInstances(instances, standIns);
}

NL3D::CMaterial CSceneBinding::withTextureSet(const NL3D::CMaterial &material) const
{
	// as CMeshBaseInstance::selectTextureSet does with the shape's materials
	NL3D::CMaterial result = material;
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = result.getTexture((uint8)stage);
		if (texture && texture->isSelectable())
			result.setTexture((uint8)stage, texture->buildNonSelectableVersion(m_TextureSet));
	}
	// the textures in the panoply colors chosen
	if (m_Panoply)
		m_Panoply->apply(result);
	return result;
}

QStringList CSceneBinding::textureFiles() const
{
	// the materials of the nodes the view shows (the view filter), whether their eye hides them or not
	std::set<TMaterialId> shown;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		if (entryShown(it->second))
			shown.insert(it->second.Materials.begin(), it->second.Materials.end());
	QStringList files;
	for (const QMap<TMaterialId, NL3D::CMaterial> *built : { &m_Built, &m_BuiltLightmap })
	{
		for (QMap<TMaterialId, NL3D::CMaterial>::const_iterator it = built->constBegin(); it != built->constEnd(); ++it)
		{
			if (!shown.count(it.key()))
				continue;
			for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
			{
				NL3D::ITexture *texture = it.value().getTexture((uint8)stage);
				if (const CPreviewTextureFile *file = dynamic_cast<const CPreviewTextureFile *>(texture))
					files << QString::fromUtf8(file->path().c_str());
				else if (const CPreviewMultiTexture *multi = dynamic_cast<const CPreviewMultiTexture *>(texture))
				{
					for (uint i = 0; i < multi->entryCount(); ++i)
					{
						if (!multi->entryPath(i).empty())
							files << QString::fromUtf8(multi->entryPath(i).c_str());
					}
				}
			}
		}
	}
	files.removeDuplicates();
	return files;
}

void CSceneBinding::assign(TMaterialId id, const NL3D::CMaterial &material)
{
	// every instance of the places, the hidden stand-in of a lightmapped node too (it is shown again as
	// it is)
	QVector<QPair<uint32, uint>> places;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end() && id != 0; ++it)
	{
		for (uint i = 0; i < it->second.Materials.size(); ++i)
		{
			if (it->second.Materials[i] != id)
				continue;
			places.append(qMakePair(it->second.Instance, i));
			if (it->second.LightmappedInstance)
				places.append(qMakePair(it->second.LightmappedInstance, i));
		}
	}
	if (places.isEmpty())
		return;
	const NL3D::CMaterial shown = shownMaterial(material);
	for (const QPair<uint32, uint> &place : places)
	{
		NL3D::CMeshBaseInstance *instance = meshInstance(place.first);
		// a water shape or another class without a material list shows what its build made
		if (!instance || place.second >= instance->Materials.size())
			continue;
		// a LightMap material of a lightmapped node: with its lightmaps
		const SNodeInstance *node = nodeOfInstance(place.first);
		NL3D::CMaterial lightmapped;
		if (node && node->LightmappedInstance == place.first && lightmappedMaterial(*node, place.second, id, lightmapped))
			instance->Materials[place.second] = lightmapped;
		else
			instance->Materials[place.second] = shown;
		// a material that starts or stops blending moves its surfaces to the other pass
		updatePasses(instance);
		// an animated material puts the defaults of its shape back on every evaluation: they follow the edit
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)instance->Shape);
		if (NL3D::CMaterialBase *animated = mesh ? mesh->getAnimatedMaterial(place.second) : nullptr)
			animated->copyFromMaterial(&instance->Materials[place.second]);
		++m_AssignCount;
	}
}

void CSceneBinding::buildMaterial(TMaterialId id)
{
	if (!m_Document || id == 0)
		return;
	NL3D::CMaterial material;
	QString error;
	if (!m_Document->materials()->previewMaterial(id, material, error))
	{
		// the panel lists why; the view shows that something is wrong
		NL3D::CMaterial failed;
		buildErrorMaterial(failed);
		material = failed;
	}
	m_Built[id] = material;
	assign(id, material);
	emit materialsBuilt();
}

void CSceneBinding::refreshMaterials()
{
	if (!m_Document)
		return;
	m_Built.clear();
	m_BuiltLightmap.clear();
	QVector<TMaterialId> ids;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		for (TMaterialId id : it->second.Materials)
		{
			if (id != 0 && !ids.contains(id))
				ids.append(id);
		}
	}
	for (TMaterialId id : ids)
		buildMaterial(id);
	// the instances may be new ones under the same ids (the driver came again): the looks of the collision meshes are
	// put on them again, and the mixers are made again
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		applyRoleLook(it->second);
	for (std::unique_ptr<SAnimation> &entry : m_Animations)
	{
		entry->Mixer = nullptr;
		entry->Instance = 0;
	}
	if (m_Playing || !m_Animations.empty())
		setupAnimations();
}

void CSceneBinding::onMaterialChanged(TMaterialId id)
{
	m_HasAnimation = -1;
	m_BuiltLightmap.remove(id);
	if (m_Flash == id)
		stopFlash();
	if (!placesOf(id).isEmpty())
		buildMaterial(id);
	// the animations of the nodes that show it are taken again: a generic model's come from the keys of its
	// materials
	bool dropped = false;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end() && id != 0; ++it)
	{
		if (std::find(it->second.Materials.begin(), it->second.Materials.end(), id) != it->second.Materials.end() && animationOf(it->first))
		{
			eraseAnimation(it->first);
			dropped = true;
		}
	}
	// taken again at once when the others are there (playing or not: the timeline evaluates them)
	if (dropped && (m_Playing || !m_Animations.empty()))
		setupAnimations();
}

void CSceneBinding::onNodesRebuilt(const QVector<quint32> &rebuilt)
{
	if (!m_Document)
		return;
	m_HasAnimation = -1;
	// a flash of these nodes holds places of the instances that go
	for (quint32 id : rebuilt)
		if (m_FlashNodes.contains(id))
			stopNodeFlash();
	// the instances of the rebuilt nodes go, also those whose node now gives no shape; their animations go
	// first (their mixers refer to the instances) and are taken again from the shapes built now
	for (quint32 id : rebuilt)
	{
		eraseAnimation(id);
		std::map<quint32, SNodeInstance>::iterator it = m_Nodes.find(id);
		if (it != m_Nodes.end())
		{
			m_Core->removeInstance(it->second.Instance);
			if (it->second.LightmappedInstance)
				m_Core->removeInstance(it->second.LightmappedInstance);
			m_Nodes.erase(it);
		}
	}
	const std::vector<SPreviewNode> nodes = m_Document->previewNodes();
	QVector<TMaterialId> touched;
	for (const SPreviewNode &node : nodes)
	{
		if (!rebuilt.contains(node.Id))
			continue;
		addNode(node);
		for (TMaterialId id : node.Materials)
		{
			if (id != 0 && !touched.contains(id))
				touched.append(id);
		}
	}
	for (TMaterialId id : touched)
	{
		m_BuiltLightmap.remove(id);
		buildMaterial(id);
	}
	if (m_Playing || !m_Animations.empty())
		setupAnimations();
	// the nodes built again show other instances; the numbered marks of the levels are those of the shapes as they are now
	refreshHelpers();
}

void CSceneBinding::refreshHelpers()
{
	if (!m_Document)
		return;
	// the helper an edit gives to a node the file hides starts hidden, as a load would show it, with a particle system of the node;
	// the helper of a node that started hidden before keeps what its eye says
	for (quint32 helper : m_Document->previewHiddenHelpers())
	{
		if (!m_HelpersStartedHidden.insert(helper).second)
			continue;
		m_HiddenNodes.insert(helper);
		applyParticleVisibility(helper);
	}
	m_Core->setDocumentHelpers(m_Document->previewHelpers());
	applyHelperState();
	updateOutline();
}

void CSceneBinding::onZonesChanged()
{
	if (!m_Document)
		return;
	// the zones of the document are others (what the zone export makes of the patches followed the rename of a patch):
	// those the view has go, out of the landscape and with the meshes of their patches, and are made again from the
	// document's. The eyes of the nodes stay, the landscape keeps its tile bank, nothing else of the view is touched
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		// (a flash of a zone holds places of the instance that goes)
		if (it->second.ZoneView != 0 && m_FlashNodes.contains(it->first))
		{
			stopNodeFlash();
			break;
		}
	}
	for (std::map<quint32, SNodeInstance>::iterator it = m_Nodes.begin(); it != m_Nodes.end();)
	{
		if (it->second.ZoneView == 0)
		{
			++it;
			continue;
		}
		m_Core->removeInstance(it->second.Instance);
		if (it->second.Landscape)
			m_Core->removeLandscapeZone(it->second.ZoneView);
		it = m_Nodes.erase(it);
	}
	addZones(false);
	// (the cells of the ligo grid of the bricks are read with the zones)
	refreshHelpers();
}

TMaterialId CSceneBinding::pick(int x, int y)
{
	quint32 node;
	uint index;
	TMaterialId material = 0;
	pickPlace(x, y, node, index, material);
	return material;
}

bool CSceneBinding::pickPlace(int x, int y, quint32 &node, uint &index, TMaterialId &material)
{
	node = 0;
	index = 0;
	material = 0;
	if (!m_Core->isReady() || x < 0 || y < 0 || x >= (int)m_Core->width() || y >= (int)m_Core->height())
		return false;
	// a helper is drawn over the scene, also where a surface covers it: its icon and its lines are picked first, as
	// the view draws them now (the kinds shown, the eyes and the camera may have changed since the last frame)
	if (const quint32 helper = m_Core->pickHelper(x, y))
	{
		node = helper;
		return true;
	}
	NLMISC::CBitmap frame;
	std::vector<SPickCode> codes;
	if (!drawPickFrame(frame, codes) || frame.getWidth() <= (uint32)x || frame.getHeight() <= (uint32)y)
		return false;
	const NLMISC::CRGBA pixel = frame.getPixelColor((sint)x, (sint)y);
	const uint32 code = (uint32)pixel.R | ((uint32)pixel.G << 8) | ((uint32)pixel.B << 16);
	if (code < 1 || code > codes.size())
		return false;
	node = codes[code - 1].Node;
	index = codes[code - 1].Index;
	material = codes[code - 1].Material;
	return true;
}

bool CSceneBinding::pickMap(std::vector<quint32> &pixels, uint &width, uint &height, std::vector<SPickCode> &codes)
{
	pixels.clear();
	width = height = 0;
	NLMISC::CBitmap frame;
	if (!m_Core->isReady() || !drawPickFrame(frame, codes))
		return false;
	width = frame.getWidth();
	height = frame.getHeight();
	pixels.resize((size_t)width * height, 0);
	for (uint32 y = 0; y < height; ++y)
	{
		for (uint32 x = 0; x < width; ++x)
		{
			const NLMISC::CRGBA pixel = frame.getPixelColor((sint)x, (sint)y);
			const uint32 code = (uint32)pixel.R | ((uint32)pixel.G << 8) | ((uint32)pixel.B << 16);
			pixels[(size_t)y * width + x] = code >= 1 && code <= codes.size() ? code : 0;
		}
	}
	return true;
}

bool CSceneBinding::boundsOfNodes(const QVector<quint32> &nodes, NLMISC::CAABBox &box) const
{
	std::vector<uint32> instances;
	for (quint32 id : nodes)
	{
		std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(id);
		if (it != m_Nodes.end() && isNodeDrawn(id))
			instances.push_back(it->second.shown());
	}
	bool any = m_Core->instanceBounds(instances, box);
	// a helper: the light with its handles, the primitive
	for (quint32 id : nodes)
	{
		NLMISC::CAABBox own;
		if (!isHelperNode(id) || !isNodeDrawn(id) || !m_Core->helpers().bounds(id, own, true))
			continue;
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, own) : own;
		any = true;
	}
	// a particle system: the box of its shape (the one it was saved with, else a cube of two metres) where it is
	for (quint32 id : nodes)
	{
		NLMISC::CAABBox own;
		if (!isParticleSystemDrawn(id) || !m_Core->instanceBounds(std::vector<uint32>(1, particleInstance(id)), own))
			continue;
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, own) : own;
		any = true;
	}
	return any;
}

std::vector<TMaterialId> CSceneBinding::pickAll()
{
	std::vector<TMaterialId> result;
	NLMISC::CBitmap frame;
	std::vector<SPickCode> codes;
	if (!m_Core->isReady() || !drawPickFrame(frame, codes))
		return result;
	result.resize((size_t)frame.getWidth() * frame.getHeight(), 0);
	for (uint32 y = 0; y < frame.getHeight(); ++y)
	{
		for (uint32 x = 0; x < frame.getWidth(); ++x)
		{
			const NLMISC::CRGBA pixel = frame.getPixelColor((sint)x, (sint)y);
			const uint32 code = (uint32)pixel.R | ((uint32)pixel.G << 8) | ((uint32)pixel.B << 16);
			result[(size_t)y * frame.getWidth() + x] = code >= 1 && code <= codes.size() ? codes[code - 1].Material : 0;
		}
	}
	return result;
}

bool CSceneBinding::drawPickFrame(NLMISC::CBitmap &frame, std::vector<SPickCode> &codes)
{
	codes.clear();
	// every material index of every node shown in a colour of its own; the rest hidden
	struct SSaved
	{
		NL3D::CMeshBaseInstance *Instance;
		uint Index;
		NL3D::CMaterial Material;
	};
	std::vector<SSaved> saved;
	std::vector<NL3D::UInstance> hidden;
	// the zones the landscape draws are picked by the meshes of their patches, which take the depth in its place
	std::vector<uint32> zoneMeshes;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		// a hidden node, and one the view's switch leaves out, is not drawn, not picked
		if (!isNodeDrawn(it->first))
			continue;
		if (it->second.Landscape)
		{
			m_Core->setInstanceVisible(it->second.Instance, true);
			zoneMeshes.push_back(it->second.Instance);
		}
		NL3D::CMeshBaseInstance *instance = meshInstance(it->second.shown());
		if (!instance)
		{
			NL3D::UInstance handle = m_Core->instance(it->second.shown());
			if (!handle.empty())
			{
				handle.hide();
				hidden.push_back(handle);
			}
			continue;
		}
		for (uint i = 0; i < instance->Materials.size(); ++i)
		{
			SPickCode place;
			place.Node = it->first;
			place.Index = i;
			place.Material = i < it->second.Materials.size() ? it->second.Materials[i] : 0;
			codes.push_back(place);
			const uint32 code = (uint32)codes.size();
			SSaved entry;
			entry.Instance = instance;
			entry.Index = i;
			entry.Material = instance->Materials[i];
			saved.push_back(entry);
			instance->Materials[i] = pickMaterial(code, entry.Material.getDoubleSided());
		}
		// the pick colours are opaque: a mesh whose materials all blend is drawn in the opaque pass too
		updatePasses(instance);
	}
	// a particle system is picked by its icon, as a helper (pickPlace): its particles are no part of a frame of codes
	for (std::map<quint32, SParticleInstance>::const_iterator it = m_Particles.begin(); it != m_Particles.end(); ++it)
	{
		NL3D::UInstance handle = it->second.Drawn ? m_Core->instance(it->second.Instance) : NL3D::UInstance();
		if (!handle.empty())
		{
			handle.hide();
			hidden.push_back(handle);
		}
	}
	// the view of the drawing as the user sees it, on black, without the grid, the edges of the wireframe and the outline:
	// the faces are picked in every display mode
	const SViewportOptions options = m_Core->options();
	SViewportOptions flat = options;
	flat.Background = NLMISC::CRGBA::Black;
	flat.Grid = false;
	flat.Surface = SurfaceShaded;
	flat.Outline = false;
	m_Core->setOptions(flat);
	m_Core->setLandscapeVisible(false);
	// (the helpers are no part of a frame of codes: pickPlace finds them by their place on the screen)
	m_Core->setHelpersEnabled(false);
	const bool drawn = m_Core->render(false);
	m_Core->setHelpersEnabled(true);
	if (drawn)
		m_Core->readBack(frame);
	m_Core->setLandscapeVisible(true);
	for (uint32 mesh : zoneMeshes)
		m_Core->setInstanceVisible(mesh, false);
	m_Core->setOptions(options);
	for (const SSaved &entry : saved)
		entry.Instance->Materials[entry.Index] = entry.Material;
	for (const SSaved &entry : saved)
		updatePasses(entry.Instance);
	for (NL3D::UInstance &handle : hidden)
		handle.show();
	return drawn;
}

void CSceneBinding::setHighlightEnabled(bool enabled)
{
	m_HighlightEnabled = enabled;
	if (!enabled)
	{
		stopFlash();
		stopNodeFlash();
	}
}

void CSceneBinding::flash(TMaterialId id)
{
	stopFlash();
	stopNodeFlash();
	if (!m_HighlightEnabled || id == 0 || !m_Built.contains(id))
		return;
	m_Flash = id;
	m_FlashClock.start();
	holdFlashedAnimations();
}

QVector<quint32> CSceneBinding::nodesShowing(TMaterialId id) const
{
	QVector<quint32> nodes;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
	{
		if (std::find(it->second.Materials.begin(), it->second.Materials.end(), id) != it->second.Materials.end())
			nodes.append(it->first);
	}
	return nodes;
}

void CSceneBinding::holdFlashedAnimations()
{
	// the animation of a flashed node waits while the flash lasts: its mixer at weight 0 evaluates nothing,
	// so the animated materials of the instance do not write their values over the tint
	releaseHeldAnimations();
	const QVector<quint32> nodes = m_Flash != 0 ? nodesShowing(m_Flash) : m_FlashNodes;
	for (quint32 node : nodes)
	{
		SAnimation *entry = animationOf(node);
		if (!entry || !entry->Mixer)
			continue;
		entry->Mixer->setSlotWeight(0, 0.f);
		m_HeldAnimations.insert(node);
	}
}

void CSceneBinding::releaseHeldAnimations()
{
	for (quint32 node : m_HeldAnimations)
	{
		SAnimation *entry = animationOf(node);
		if (entry && entry->Mixer)
			entry->Mixer->setSlotWeight(0, 1.f);
	}
	m_HeldAnimations.clear();
}

void CSceneBinding::setHeldHighlight(const QVector<quint32> &nodes)
{
	const bool highlight = m_HighlightEnabled;
	// the target of a drag shows whatever the highlight of the selection is
	m_HighlightEnabled = true;
	flashNodes(nodes);
	m_HighlightEnabled = highlight;
	m_HeldHighlight = !m_FlashNodes.isEmpty();
}

void CSceneBinding::clearHeldHighlight()
{
	if (!m_HeldHighlight)
		return;
	stopNodeFlash();
}

void CSceneBinding::flashNodes(const QVector<quint32> &nodes)
{
	stopFlash();
	stopNodeFlash();
	if (!m_HighlightEnabled)
		return;
	// every material index of the instance each node shows, as it is now
	for (quint32 id : nodes)
	{
		std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.find(id);
		if (it == m_Nodes.end() || !isNodeDrawn(id) || m_FlashNodes.contains(id))
			continue;
		NL3D::CMeshBaseInstance *instance = meshInstance(it->second.shown());
		if (!instance)
			continue;
		m_FlashNodes.append(id);
		for (uint i = 0; i < instance->Materials.size(); ++i)
		{
			SFlashPlace place;
			place.Instance = it->second.shown();
			place.Index = i;
			place.Material = i < it->second.Materials.size() ? it->second.Materials[i] : 0;
			place.Original = instance->Materials[i];
			m_FlashPlaces.push_back(place);
		}
	}
	if (!m_FlashNodes.isEmpty())
	{
		m_NodeFlashClock.start();
		holdFlashedAnimations();
	}
}

void CSceneBinding::stopNodeFlash()
{
	m_HeldHighlight = false;
	if (m_FlashNodes.isEmpty() && m_FlashPlaces.empty())
		return;
	releaseHeldAnimations();
	m_FlashNodes.clear();
	// the document's materials as they are built now (an edit during the flash included), the others as
	// they were
	QVector<TMaterialId> ids;
	for (const SFlashPlace &place : m_FlashPlaces)
	{
		if (place.Material != 0)
		{
			if (!ids.contains(place.Material))
				ids.append(place.Material);
			continue;
		}
		NL3D::CMeshBaseInstance *instance = meshInstance(place.Instance);
		if (instance && place.Index < instance->Materials.size())
			instance->Materials[place.Index] = place.Original;
	}
	m_FlashPlaces.clear();
	for (TMaterialId id : ids)
		if (m_Built.contains(id))
			assign(id, m_Built[id]);
}

void CSceneBinding::stopFlash()
{
	if (m_Flash == 0)
		return;
	releaseHeldAnimations();
	const TMaterialId id = m_Flash;
	m_Flash = 0;
	if (m_Built.contains(id))
		assign(id, m_Built[id]);
}

void CSceneBinding::refreshShownTextures()
{
	// as a switch of the Textures mode: the stand-ins take the new variants, and their budget counts what is shown
	reassignAll();
}

void CSceneBinding::setTextureSet(uint index)
{
	m_TextureSet = index;
	// the materials no document material is bound to take the set from their shape; the bound ones
	// from their built material
	m_Core->selectTextureSet(index);
	reassignAll();
}

void CSceneBinding::beforeFrame()
{
	// the Textures switch changed since the materials were shown (the window, the endpoint)
	if (m_Core->options().Textures != m_ShownTextures)
		applyTextureMode();
	// and what of the scene is shown
	applyShown();
	// and the level of detail
	if (m_Core->options().Lod != m_AppliedLod)
		applyLod();
	// the level each multi-LOD shape draws, for the marks of its levels (By Distance follows the camera, a frame late)
	std::map<quint32, uint> drawnLevels;
	for (std::map<quint32, SNodeInstance>::const_iterator it = m_Nodes.begin(); it != m_Nodes.end(); ++it)
		if (it->second.LodLevels.size() >= 2)
			drawnLevels[it->first] = m_Core->instanceLodShown(it->second.shown()) + 1;
	m_Core->helpers().setLodShown(drawnLevels);
	// what the stand-ins could not keep, once it is new
	if (m_TextureModes.problem() != m_ReportedTextureProblem)
	{
		m_ReportedTextureProblem = m_TextureModes.problem();
		if (!m_ReportedTextureProblem.empty())
			emit viewProblem(QString::fromUtf8(m_ReportedTextureProblem.c_str()));
	}
	if (m_Flash != 0)
	{
		const qint64 elapsed = m_FlashClock.elapsed();
		if (elapsed >= FlashDuration || !m_Built.contains(m_Flash))
		{
			stopFlash();
		}
		else
		{
			// up and down once
			const float t = sinf((float)NLMISC::Pi * (float)elapsed / (float)FlashDuration);
			NL3D::CMaterial tinted = m_Built[m_Flash];
			if (tinted.isLighted())
				tinted.setEmissive(mix(tinted.getEmissive(), s_FlashColour, t * 0.85f));
			else
				tinted.setColor(mix(tinted.getColor(), s_FlashColour, t * 0.85f));
			assign(m_Flash, tinted);
		}
	}
	if (!m_FlashNodes.isEmpty())
	{
		const qint64 elapsed = m_NodeFlashClock.elapsed();
		if (elapsed >= FlashDuration && !m_HeldHighlight)
		{
			stopNodeFlash();
		}
		else
		{
			// up and down once, or held at the middle for the target of a drag
			const float t = m_HeldHighlight ? 0.7f : sinf((float)NLMISC::Pi * (float)elapsed / (float)FlashDuration);
			for (const SFlashPlace &place : m_FlashPlaces)
			{
				NL3D::CMeshBaseInstance *instance = meshInstance(place.Instance);
				if (!instance || place.Index >= instance->Materials.size())
					continue;
				NL3D::CMaterial tinted = place.Original;
				if (tinted.isLighted())
					tinted.setEmissive(mix(tinted.getEmissive(), s_FlashColour, t * 0.85f));
				else
					tinted.setColor(mix(tinted.getColor(), s_FlashColour, t * 0.85f));
				instance->Materials[place.Index] = tinted;
			}
		}
	}
	if (m_Playing)
		evaluateAnimation((double)m_PlayClock.elapsed() / 1000.0);
}

// ---------------------------------------------------------------------------------------------
// Animation

bool CSceneBinding::hasAnimation() const
{
	if (!m_Document)
		return false;
	// every frame of Play asks while no animation of a node is set up (water alone moves): the nodes are copied once
	if (m_HasAnimation < 0)
	{
		m_HasAnimation = 0;
		const std::vector<SPreviewNode> nodes = m_Document->previewNodes();
		for (const SPreviewNode &node : nodes)
		{
			if (node.HasAnimation)
				m_HasAnimation = 1;
		}
	}
	return m_HasAnimation != 0;
}

void CSceneBinding::releaseAnimations()
{
	// the mixers refer to the values of the instances: they go first
	m_Animations.clear();
}

CSceneBinding::SAnimation *CSceneBinding::animationOf(quint32 node)
{
	for (std::unique_ptr<SAnimation> &entry : m_Animations)
	{
		if (entry->Node == node)
			return entry.get();
	}
	return nullptr;
}

void CSceneBinding::unbindAnimation(quint32 node)
{
	if (SAnimation *entry = animationOf(node))
	{
		entry->Mixer = nullptr;
		entry->Instance = 0;
	}
}

void CSceneBinding::eraseAnimation(quint32 node)
{
	for (size_t i = 0; i < m_Animations.size(); ++i)
	{
		if (m_Animations[i]->Node == node)
		{
			// the mixer before the set it plays
			m_Animations[i]->Mixer = nullptr;
			m_Animations.erase(m_Animations.begin() + i);
			return;
		}
	}
}

void CSceneBinding::bindAnimation(SAnimation &entry)
{
	const uint32 shown = instanceOfNode(entry.Node);
	if (entry.Mixer && entry.Instance == shown)
		return;
	entry.Mixer = nullptr;
	entry.Instance = 0;
	NL3D::UInstance handle = m_Core->instance(shown);
	if (!entry.Set || handle.empty())
		return;
	entry.Mixer = new NL3D::CChannelMixer();
	entry.Mixer->setAnimationSet(entry.Set.get());
	// the material tracks reach the animated materials of the instance (the transform keeps the matrix
	// the view placed it with)
	handle.getObjectPtr()->registerToChannelMixer(entry.Mixer, "");
	entry.Mixer->setSlotAnimation(0, entry.AnimationId);
	// at the time of the timeline from the start: the scene sets the time of no mixer of the view, not even of a shape that
	// plays its animation by itself
	entry.Mixer->setSlotTime(0, loopedTime(entry.Begin, entry.End, m_AnimationTime));
	// a node that a flash tints waits until it ends
	if (m_HeldAnimations.count(entry.Node))
		entry.Mixer->setSlotWeight(0, 0.f);
	entry.Instance = shown;
	++m_AnimationBinds;
}

void CSceneBinding::setupAnimations()
{
	if (!m_Document)
	{
		releaseAnimations();
		return;
	}
	const std::vector<SPreviewNode> nodes = m_Document->previewNodes();
	for (const SPreviewNode &node : nodes)
	{
		if (!node.HasAnimation || m_Nodes.find(node.Id) == m_Nodes.end())
			continue;
		SAnimation *entry = animationOf(node.Id);
		if (!entry)
		{
			// once per node and load of the model (also when it gives none): the document gives what its
			// load read
			NL3D::CAnimation *animation = m_Document->buildNodeAnimation(node.Id);
			++m_AnimationBuilds;
			std::unique_ptr<SAnimation> made(new SAnimation());
			made->Node = node.Id;
			if (animation)
			{
				made->Begin = animation->getBeginTime();
				made->End = animation->getEndTime();
				made->Set.reset(new NL3D::CAnimationSet());
				made->AnimationId = made->Set->addAnimation(node.Name.toUtf8().constData(), animation);
				made->Set->build();
			}
			entry = made.get();
			m_Animations.push_back(std::move(made));
		}
		bindAnimation(*entry);
	}
}

void CSceneBinding::setAnimationPlaying(bool playing)
{
	if (playing == m_Playing)
		return;
	m_Playing = playing;
	if (playing)
	{
		setupAnimations();
		m_PlayClock.start();
	}
	else
	{
		// back to the start, as the file shows it: the next frame draws it (the mixers stay until
		// the nodes change)
		evaluateAnimation(0.0);
	}
	applyAnimateFlags();
}

const std::vector<SPlayedKind> &CSceneBinding::playedKindTable()
{
	static const std::vector<SPlayedKind> table = {
		{ NL3D::UScene::AnimateWater, "water", "&Water", "Water moves while the animation plays: its bump and displace maps scroll at the speeds of its material", isWater },
	};
	return table;
}

uint32 CSceneBinding::shownPlayedKinds() const
{
	if (!m_Document)
		return 0;
	uint32 shown = 0;
	const std::vector<SPreviewNode> nodes = m_Document->previewNodes();
	for (const SPreviewNode &node : nodes)
	{
		for (const SPlayedKind &row : playedKindTable())
		{
			if (node.Shape && isNodeInShow(node.Id) && row.Moves(*node.Shape))
				shown |= row.Kinds;
		}
	}
	return shown;
}

bool CSceneBinding::playable() const
{
	return hasAnimation() || (shownPlayedKinds() & m_PlayedKinds) != 0;
}

void CSceneBinding::setPlayedKinds(uint32 kinds)
{
	kinds &= AmbientKinds;
	if (kinds == m_PlayedKinds)
		return;
	m_PlayedKinds = kinds;
	applyAnimateFlags();
	// a check taken off can leave Play nothing to move, a check put back can give it something
	if (m_Document)
		emit animationAvailable(playable());
}

void CSceneBinding::applyAnimateFlags()
{
	m_Core->setAnimateFlags(CViewportCore::StillKinds | (m_Playing ? m_PlayedKinds : 0));
}

bool CSceneBinding::animationRange(double &begin, double &end)
{
	if (m_Animations.empty() && m_Document && hasAnimation())
		setupAnimations();
	bool any = false;
	for (const std::unique_ptr<SAnimation> &entry : m_Animations)
	{
		if (!entry->Set)
			continue;
		begin = any ? std::min(begin, entry->Begin) : entry->Begin;
		end = any ? std::max(end, entry->End) : entry->End;
		any = true;
	}
	return any;
}

void CSceneBinding::evaluateAnimation(double seconds)
{
	if (m_Animations.empty() && m_Document && hasAnimation())
		setupAnimations();
	// A shape that plays its animation by itself (the automatic animation of a waterfall) takes the
	// time of its slot as the others: the view leaves the automatic animations out of the scene's time
	// (AmbientKinds), so the scene does not set the time of the mixer
	m_AnimationTime = std::max(0.0, seconds);
	for (const std::unique_ptr<SAnimation> &entry : m_Animations)
	{
		if (!entry->Mixer)
			continue;
		entry->Mixer->setSlotTime(0, loopedTime(entry->Begin, entry->End, m_AnimationTime));
		// the transform channels; the detail ones (the animated materials) are evaluated by the scene
		// for the instances it draws
		entry->Mixer->eval(false);
	}
}
