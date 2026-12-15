/**
 * \file scene_binding.h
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

#ifndef NL_MATERIAL_EDITOR_SCENE_BINDING_H
#define NL_MATERIAL_EDITOR_SCENE_BINDING_H

#include "ui/edit_interfaces.h"
#include "viewport/display_modes.h"

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QVector>

#include <nel/misc/smart_ptr.h>

#include <nel/3d/material.h>
#include <nel/3d/u_scene.h>

#include <map>
#include <memory>
#include <set>
#include <vector>

class CPanoplyView;
class CViewportCore;

namespace NLMISC {
class CAABBox;
class CBitmap;
}

namespace NL3D {
class CAnimationSet;
class CChannelMixer;
class CMeshBaseInstance;
class IShape;
}

/**
 * What moves by itself in the view while the animation plays, a check each under Play (View > While Playing, the menu
 * of the arrow of the toolbar's Play button), on until it is taken off: the kinds of animation of the scene it moves
 * (NL3D::UScene::TAnimateFlag, of CSceneBinding::AmbientKinds), its name (the settings' view/whilePlaying/<name>, the
 * argument of view.animation, the member of view.state's animation, of app.settings' while_playing and of the event
 * animation_changed, the script's play-<name>), the text and tooltip of its check, and the shapes of the view it
 * moves (Play is there for them). A row of CSceneBinding::playedKinds() is all a new check takes.
 */
struct SPlayedKind
{
	uint32 Kinds;
	const char *Name;
	const char *Text;
	const char *ToolTip;
	/// Whether a shape the view shows moves with these kinds
	bool (*Moves)(const NL3D::IShape &shape);
};

/**
 * Shows the nodes of a document in a CViewportCore and keeps their materials live: when a material
 * of the document changes, its NeL material is built again (IMaterialList::previewMaterial: the
 * resolver's files, the placeholder for a texture that does not resolve) and assigned to
 * CMeshBaseInstance::Materials[index] of every instance showing it; nodes the document builds again
 * replace their instances. The texture set is applied to these materials as the game does
 * (buildNonSelectableVersion of the selectable textures).
 *
 * The selected material can flash for a moment in the view. pick() draws the scene once with one
 * flat colour per material into the back buffer and reads the pixel. The default animations of the
 * nodes (texture matrix tracks among them) play through NL3D's channel mixer and the animated
 * materials of the instances, on the time of the timeline. The scene itself moves with the real time
 * (CViewportCore::setAnimateFlags): flares fade in a still view, and what moves by itself (the water)
 * moves while the animation plays.
 */
class CSceneBinding : public QObject
{
	Q_OBJECT

public:
	/// How long a flash of the selection lasts, in milliseconds.
	static const int FlashDuration = 650;

	explicit CSceneBinding(CViewportCore *core, QObject *parent = nullptr);
	~CSceneBinding() override;

	/// The document shown; null shows nothing (the view's test object comes back).
	void setDocument(IEditorDocument *document);
	IEditorDocument *document() const { return m_Document; }

	/// The view instance of a node; 0 when none.
	uint32 instanceOfNode(quint32 node) const;
	/// The material of the document shown at a material index of an instance; 0 when none.
	TMaterialId materialAt(uint32 instance, uint index) const;
	/// The instances and material indices that show a material.
	QVector<QPair<uint32, uint>> placesOf(TMaterialId id) const;
	/// How many times a material was assigned to instances (tests).
	int assignCount() const { return m_AssignCount; }

	/// Builds and assigns every material again (the driver came, the list changed).
	void refreshMaterials();

	/// The lightmap preview: a node shows a lightmapped shape (its LightMap materials with their
	/// lightmaps; lightmap_preview.h) instead of the document's stand-in. The shape's material indices are
	/// the stand-in's; its LightMap materials show the document's material as the lightmapper's build
	/// makes it (IMaterialList::previewLightmapMaterial) with the shape's lightmap stages, the others the
	/// view's material. False when the node is not shown or the shape's materials do not match it.
	bool setLightmappedShape(quint32 node, const NLMISC::CSmartPtr<NL3D::IShape> &shape, QString *error = nullptr);
	/// Every node back to the document's stand-in: the stand-ins stayed, hidden, with their materials up
	/// to date, so the view draws exactly as before the preview.
	void clearLightmappedShapes();
	bool isLightmapped(quint32 node) const;
	/// The nodes shown, with their names (the preview finds the receivers' nodes by name).
	std::vector<std::pair<quint32, QString>> shownNodes() const;

	/// What a colour of a pick frame stands for: a material index of a node.
	struct SPickCode
	{
		quint32 Node = 0;
		uint Index = 0;
		TMaterialId Material = 0;
	};

	/// The material drawn at a pixel of the view (device pixels, top row 0); 0 for the background, a
	/// shape without a document material, or a view without a driver.
	TMaterialId pick(int x, int y);
	/// What is drawn at every pixel of the view, from one drawing: the code of each pixel, row by row from the
	/// top (0 for the background, else codes[code - 1]); false without a driver. A drag over the view looks
	/// the cursor up in it without drawing again.
	bool pickMap(std::vector<quint32> &pixels, uint &width, uint &height, std::vector<SPickCode> &codes);
	/// The box the nodes are drawn in (world space); false when none of them is shown.
	bool boundsOfNodes(const QVector<quint32> &nodes, NLMISC::CAABBox &box) const;
	/// What is drawn at a pixel: the node (SPreviewNode::Id), its material index there and the document's
	/// material of that index (0 when none); false for the background, a hidden node and a view without a
	/// driver. A pick on a face of a Multi/Sub-Object node gives the node and the sub-material of the face.
	bool pickPlace(int x, int y, quint32 &node, uint &index, TMaterialId &material);

	/// Shows or hides a node: a hidden node's instance is not drawn and not picked, nothing is built again;
	/// it stays hidden when it is built again or lightmapped, until another model is shown.
	void setNodeVisible(quint32 node, bool visible);
	bool isNodeVisible(quint32 node) const;
	/// What of the scene the view shows (SViewportOptions::Shown of the view's options, the view filter): the shapes by
	/// their roles (showCategoryOfRole), the helpers of the lights and of the PACS primitives by their kinds. Follows the
	/// options at the next frame, or at once through applyShown; nothing is built again, the camera stays. A node the
	/// filter leaves out is not drawn, picked, outlined or framed.
	uint32 shown() const { return m_Shown; }
	void applyShown();
	/// Whether the filter shows a node, hidden or not; false for a node the view does not have.
	bool isNodeInShow(quint32 node) const;
	/// Whether the view draws a node: the filter shows it and it is not hidden.
	bool isNodeDrawn(quint32 node) const;
	/// The level of detail the view draws of every multi-LOD shape (SViewportOptions::Lod of the view's options, followed at the next
	/// frame or at once through applyLod): the first level of every shape (finest), the level the game chooses by the distance of the
	/// camera (by distance), or level n of every shape that has it, the last of one that has fewer; a LOD node selected shows its level
	/// in the shapes it is a slot of, until the selection changes (setSelectionLod).
	void applyLod();
	/// The most levels a multi-LOD shape the view shows has; 1 when none shows has levels.
	uint lodLevels() const;
	/// Whether level n (2 and up) is a coarse mesh in some of the shapes that have it, and in all of them.
	void lodCoarseLevels(std::vector<bool> &inSome, std::vector<bool> &inAll) const;
	/// The levels the selection shows, as the view nodes of the shapes and the slots (setSelectionLod); the level (from 1) of the last
	/// of them, 0 when the selection shows none.
	uint lodOfSelection() const;
	/// The levels of the selected LOD nodes: for each shape (its view node), the slot a selected node is of, the one selected last for a
	/// shape with several.
	void setSelectionLod(const std::vector<std::pair<quint32, uint>> &slotsOfViewNodes);
	/// The slot the instance of a node draws now; 0 for a node whose shape has no levels.
	uint lodShownOfNode(quint32 node) const;
	/// A view node of a helper (a light, a PACS primitive: CViewportCore::helpers), not of a shape or a zone.
	static bool isHelperNode(quint32 node) { return node >= HelperViewNodeBase && node < ZoneViewNodeBase; }
	/// The particle systems the view has (IEditorDocument::previewParticles), by the view nodes of the helpers of their
	/// nodes: an instance each, which NeL runs with the real time whenever the view draws it.
	std::vector<quint32> particleNodes() const;
	/// The instance of the particle system of a view node; 0 when it has none, or the view does not draw it (a system the view
	/// does not draw is no instance of its scene).
	uint32 particleInstance(quint32 node) const;
	/// Whether the view draws the particle system of a view node: Particle Systems is shown and the eye of its node is open.
	bool isParticleSystemDrawn(quint32 node) const;
	/// Texture files the view reads changed on disk (written, replaced, there again), after the document took the change
	/// (IEditorDocument::dependenciesChanged: the materials that read them are built again, the particle systems and the
	/// flares that read them made again): each is read again into the driver's texture of its share name, which every
	/// texture of the view of that file uses (the materials, the particles, the water, the samples), and the stand-ins of
	/// the Textures switch are made again from the textures as they are now. The camera, the selection and the eyes stay.
	/// The files are textures: the caller leaves out the files that are particle systems to the model, which the document reads
	/// (IEditorDocument::SDependencies::ParticleSystems, particlesChanged).
	void reloadTextures(const QStringList &files);
	/// How many times reloadTextures read a texture again into the driver (the tests).
	int textureReloads() const { return m_TextureReloads; }
	/// The material drawn at every pixel of the view, row by row from the top, from one drawing;
	/// empty without a driver.
	std::vector<TMaterialId> pickAll();

	void setHighlightEnabled(bool enabled);
	bool highlightEnabled() const { return m_HighlightEnabled; }
	/// Flashes a material for a moment (when the highlight is on).
	void flash(TMaterialId id);
	bool isFlashing() const { return m_Flash != 0; }
	/// Flashes nodes for a moment, every material of them (when the highlight is on): the highlight of a
	/// selection of nodes. A flash of a material or of other nodes ends it.
	void flashNodes(const QVector<quint32> &nodes);
	bool isFlashingNodes() const { return !m_FlashNodes.isEmpty() && !m_HeldHighlight; }
	const QVector<quint32> &flashedNodes() const { return m_FlashNodes; }
	/// Highlights nodes steadily until clearHeldHighlight (the target of a drag over the view), whatever the
	/// highlight of the selection is; it ends a flash.
	void setHeldHighlight(const QVector<quint32> &nodes);
	void clearHeldHighlight();
	bool isHighlightHeld() const { return m_HeldHighlight; }

	void setTextureSet(uint index);
	uint textureSet() const { return m_TextureSet; }

	/// The nodes the selection outline goes around (the selected ones): the view outlines the instance each shows, a hidden
	/// node none (CViewportCore::setOutlinedInstances, kept up to date before every frame).
	void setOutlinedNodes(const QVector<quint32> &nodes);
	const QVector<quint32> &outlinedNodes() const { return m_OutlinedNodes; }
	/// The Textures switch of the view's options as the materials of the view show it now: it follows the options at the next
	/// frame (beforeFrame), every material of the view built again with it (display_modes.h). Never an edit of the document.
	TTextureMode shownTextures() const { return m_ShownTextures; }
	/// The stand-ins of the Textures switch: what they know of the textures of the scene (the alpha kept, the textures beyond
	/// its budget).
	const CTextureModes &textureModes() const { return m_TextureModes; }
	/// The bound of the alpha the stand-ins keep (CTextureModes::AlphaBudgetTexels unless set).
	void setTextureAlphaBudget(uint64 texels) { m_TextureModes.setAlphaBudget(texels); }
	void applyTextureMode();
	/// Shows every built material again (the Textures switch, another texture set).
	void reassignAll();
	/// The panoply colors (panoply_view.h): every material shown passes through it after the texture set; null for
	/// none. refreshShownTextures assigns the built materials again when its variants come.
	void setPanoply(const CPanoplyView *panoply) { m_Panoply = panoply; }
	void refreshShownTextures();
	/// The texture files of the built materials of the nodes the view shows (the view filter; every file of a
	/// multi bitmap), absolute.
	QStringList textureFiles() const;

	/// Whether a node of the document has a default animation: read from the document once per load, rebuild of nodes,
	/// change of its animations or of a material (a generic model's animations are keys of its materials), not per frame.
	bool hasAnimation() const;
	/// Plays the animations of the nodes, and moves what moves by itself in the view (the played kinds); stopped, the
	/// animations are back at their start and only the kinds of CViewportCore::StillKinds move.
	void setAnimationPlaying(bool playing);
	bool isAnimationPlaying() const { return m_Playing; }
	/// Evaluates the animations at a time, in seconds (the timeline; the tests); the time loops over
	/// the length of each animation.
	void evaluateAnimation(double seconds);
	/// The time the animations of the nodes were last evaluated at, in seconds: 0 when a model is shown and when Play
	/// stops.
	double animationTime() const { return m_AnimationTime; }

	/// What moves by itself in the view while the animation plays, besides the animations of the nodes: the kinds of
	/// NL3D::UScene::TAnimateFlag that a game's scene moves on its own. The automatic animation of a shape is the
	/// animation of its node here, which the timeline plays: the view leaves it out of the scene's time, so that the
	/// scene does not set the time of the node's mixer.
	static constexpr uint32 AmbientKinds = NL3D::UScene::AnimateParticles | NL3D::UScene::AnimateWater | NL3D::UScene::AnimateWind
	    | NL3D::UScene::AnimateLightmaps | NL3D::UScene::AnimateTrails;
	/// The ambient kinds that move while the animation plays (the checks under Play in the window); all of them by
	/// default.
	void setPlayedKinds(uint32 kinds);
	uint32 playedKinds() const { return m_PlayedKinds; }
	/// The checks under Play in the window, one row each (SPlayedKind).
	static const std::vector<SPlayedKind> &playedKindTable();
	/// The kinds of the rows of playedKindTable() whose shapes the view shows (whether their checks are on or off).
	uint32 shownPlayedKinds() const;
	/// Whether Play moves anything in the view: the animations of the nodes, or a shape that a check that is on moves.
	/// animationAvailable tells a change.
	bool playable() const;
	/// The times the animations of the shown nodes cover, in seconds; false when there is none.
	bool animationRange(double &begin, double &end);
	/// For the tests: the animations taken from the document (once per node and load of the model, again
	/// for a node built again or a material of it changed), and the times one was bound to an instance (a
	/// node that shows another instance, a lightmapped shape, is bound again).
	int animationBuilds() const { return m_AnimationBuilds; }
	int animationBinds() const { return m_AnimationBinds; }

	/// Before each frame of the view: the flash and the playback move on.
	void beforeFrame();

signals:
	void animationAvailable(bool available);
	/// The document shown, or none: after setDocument, a revert or a reload, and when it goes.
	void documentShown(IEditorDocument *document);
	/// Something the view does not show as it should, said for the user (once, when it is new): textures shown without their
	/// alpha in Checker and Textures Off.
	void viewProblem(const QString &text);
	/// A material was built again (its textures may have changed).
	void materialsBuilt();
	/// The view filter changed which nodes the view draws.
	void shownNodesChanged();
	/// The levels the view offers (lodLevels, lodCoarseLevels) or the level the selection shows (lodOfSelection) changed.
	void lodShownChanged();

private:
	struct SNodeInstance
	{
		uint32 Instance = 0;
		std::vector<TMaterialId> Materials;
		QString Name;
		NLMISC::CMatrix Matrix;
		/// The lightmapped shape the node shows and its instance; the stand-in's instance is hidden then.
		NLMISC::CSmartPtr<NL3D::IShape> Lightmapped;
		uint32 LightmappedInstance = 0;
		/// The levels of a multi-LOD shape (SPreviewNode::LodLevels).
		std::vector<SPreviewLodLevel> LodLevels;
		/// A landscape zone: its id in the view's landscape; Landscape when the landscape draws it, Instance then
		/// being the mesh of its patches that only the pick frames draw (without a tile bank the mesh shows it).
		uint16 ZoneView = 0;
		bool Landscape = false;
		/// What the shape is to the export: the view filter shows it by this, and a collision mesh is drawn in the look
		/// of its role (its Materials are 0 then: it shows none of the document).
		NLMTLDOC::TShapeRole Role = NLMTLDOC::ShapeExported;
		/// The instance drawn.
		uint32 shown() const { return LightmappedInstance ? LightmappedInstance : Instance; }
	};

	/// The default animation of a node, taken from the document once per load of the model (again when
	/// its shape is built again or a material it shows changes); its mixer is bound to the instance the
	/// node shows (the stand-in or its lightmapped shape) and made again when that instance changes.
	struct SAnimation
	{
		quint32 Node = 0;
		std::unique_ptr<NL3D::CAnimationSet> Set;
		uint AnimationId = 0;
		/// Declared after the set, so destroyed before it.
		NLMISC::CSmartPtr<NL3D::CChannelMixer> Mixer;
		/// The instance the mixer is bound to, 0 when none.
		uint32 Instance = 0;
		double Begin = 0.0;
		double End = 0.0;
	};

	/// A material index of an instance a flash of nodes tints, and its material when the flash began.
	struct SFlashPlace
	{
		uint32 Instance = 0;
		uint Index = 0;
		TMaterialId Material = 0;
		NL3D::CMaterial Original;
	};

	void load();
	void unload();
	/// Draws the scene with one flat colour per material index of each node shown and reads it back; codes
	/// receives what each colour stands for (colour c is codes[c - 1]).
	bool drawPickFrame(NLMISC::CBitmap &frame, std::vector<SPickCode> &codes);
	void applyVisibility(quint32 node);
	bool roleShown(NLMTLDOC::TShapeRole role) const;
	/// Whether the view filter shows a node of the view: a landscape zone by Landscape Zones, a shape by its role.
	bool entryShown(const SNodeInstance &entry) const;
	/// The kinds of helpers the filter shows, the hidden and the selected ones, given to the view.
	void applyHelperState();
	/// The materials of the look of its role on the instance of a collision mesh (again when the driver came).
	void applyRoleLook(const SNodeInstance &entry);
	void stopNodeFlash();
	void addNode(const SPreviewNode &node);
	/// The particle systems of the document, an instance each where the instance group export places it.
	void addParticles();
	/// Makes the instance of a particle system or takes it out of the scene by the filter and the eye of its node: a system
	/// shown again plays from its start (one that ended by its die condition too).
	void applyParticleVisibility(quint32 node);
	/// The particle systems of the document are others (a file they read changed on disk): their instances are made again.
	void onParticlesChanged();
	/// The landscape zones of the document: in the view's landscape with the document's tile bank, else as the
	/// mesh of their patches in the checks of a texture not found. withBank: the landscape of the view takes the tile
	/// bank of the document (a load); without it the landscape stays as it is, with the bank it has.
	void addZones(bool withBank = true);
	void buildMaterial(TMaterialId id);
	void assign(TMaterialId id, const NL3D::CMaterial &material);
	/// The material a place of a lightmapped node shows for the document's material: its lightmap build
	/// with the shape's lightmap stages; false when the place shows the view's material.
	bool lightmappedMaterial(const SNodeInstance &node, uint index, TMaterialId id, NL3D::CMaterial &shown);
	const SNodeInstance *nodeOfInstance(uint32 instance) const;
	NL3D::CMaterial withTextureSet(const NL3D::CMaterial &material) const;
	/// A material as the view shows it: its texture set, then the Textures switch.
	NL3D::CMaterial shownMaterial(const NL3D::CMaterial &material);
	void updateOutline();
	NL3D::CMeshBaseInstance *meshInstance(uint32 instance) const;
	void onMaterialChanged(TMaterialId id);
	void onNodesRebuilt(const QVector<quint32> &nodes);
	/// The zones of the document are others (IEditorDocument::zonesChanged): those of the view are made again from them.
	void onZonesChanged();
	/// The helpers the document gives are taken again (IEditorDocument::helpersChanged, and after nodes are built again: the rows
	/// of the levels of a multi-LOD shape are its levels, a line of a pivot goes to the middle of the shape of its mesh).
	void refreshHelpers();
	void stopFlash();
	/// The animations of the nodes a flash tints hold still while it lasts: an animated material of the
	/// instance writes all its values when its animation moves, which would take the tint away.
	void holdFlashedAnimations();
	void releaseHeldAnimations();
	/// The nodes that show a material (a flash of a material).
	QVector<quint32> nodesShowing(TMaterialId id) const;
	/// Takes the animations of the nodes that have none yet and binds those that are not bound.
	void setupAnimations();
	void releaseAnimations();
	SAnimation *animationOf(quint32 node);
	/// The mixer of a node's animation goes (before the instance it refers to does).
	void unbindAnimation(quint32 node);
	/// A node's animation goes: it is taken from the document again (its shape was built again, a
	/// material it shows changed).
	void eraseAnimation(quint32 node);
	/// A mixer for the instance the node of the animation shows.
	void bindAnimation(SAnimation &entry);

	CViewportCore *m_Core;
	QPointer<IEditorDocument> m_Document;
	std::map<quint32, SNodeInstance> m_Nodes;
	/// A particle system in the view: what the document gave, its instance, and whether the view draws it.
	struct SParticleInstance
	{
		SPreviewParticleSystem Source;
		uint32 Instance = 0;
		bool Drawn = false;
	};
	std::map<quint32, SParticleInstance> m_Particles;
	int m_TextureReloads = 0;
	/// The built material of each document material, before the texture set.
	QMap<TMaterialId, NL3D::CMaterial> m_Built;
	/// Their lightmap builds (previewLightmapMaterial), for the places of lightmapped nodes; a failed
	/// build keeps the error material.
	QMap<TMaterialId, NL3D::CMaterial> m_BuiltLightmap;
	uint m_TextureSet = 0;
	const CPanoplyView *m_Panoply = nullptr;
	int m_AssignCount = 0;
	TTextureMode m_ShownTextures = TexturesShown;
	/// The level of detail applied to the instances (applyLod), and the levels the selection shows.
	sint32 m_AppliedLod = 0;
	std::vector<std::pair<quint32, uint>> m_SelectionLod;
	uint m_ReportedLodLevels = 1;
	std::vector<bool> m_ReportedCoarseSome, m_ReportedCoarseAll;
	/// The slot a node's instances are told: the level the selection gives it, else the one of the view's option.
	sint lodSlotOf(quint32 node) const;
	/// Tells the instances of a node their slot.
	void applyLodOf(quint32 node);
	uint32 m_Shown = ShowExportedOnly;
	CTextureModes m_TextureModes;
	std::string m_ReportedTextureProblem;
	QVector<quint32> m_OutlinedNodes;

	bool m_HighlightEnabled = true;
	TMaterialId m_Flash = 0;
	QElapsedTimer m_FlashClock;
	QVector<quint32> m_FlashNodes;
	std::vector<SFlashPlace> m_FlashPlaces;
	QElapsedTimer m_NodeFlashClock;
	/// The flash of nodes is the steady highlight of setHeldHighlight.
	bool m_HeldHighlight = false;
	/// The nodes whose animation holds still for a flash (their mixers' weight is 0).
	std::set<quint32> m_HeldAnimations;
	std::set<quint32> m_HiddenNodes;
	/// The helper view nodes of the nodes the file hides that started hidden since the model was loaded
	/// (previewHiddenHelpers): one an edit gives a helper later starts hidden then, one that started hidden keeps its eye.
	std::set<quint32> m_HelpersStartedHidden;

	bool m_Playing = false;
	/// hasAnimation() as last read from the document; -1 when it is to be read again.
	mutable int m_HasAnimation = -1;
	QElapsedTimer m_PlayClock;
	double m_AnimationTime = 0.0;
	uint32 m_PlayedKinds = AmbientKinds;
	/// The kinds of animation the view moves after Play and the played kinds (CViewportCore::setAnimateFlags).
	void applyAnimateFlags();
	std::vector<std::unique_ptr<SAnimation>> m_Animations;
	int m_AnimationBuilds = 0;
	int m_AnimationBinds = 0;
};

#endif // NL_MATERIAL_EDITOR_SCENE_BINDING_H
