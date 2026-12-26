/**
 * \file edit_interfaces.h
 * \brief What the panels and the view of the NeL Material Editor need from an open model: the
 * material being edited, the materials of the model, the model itself and the session of open
 * models. ui/document_binding.h implements them over the documents of doc/; the tests of the
 * panels have one in memory (tests/memory_document.h).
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

#ifndef NL_MATERIAL_EDITOR_EDIT_INTERFACES_H
#define NL_MATERIAL_EDITOR_EDIT_INTERFACES_H

#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>
#include <nel/3d/zone.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "nel_material/material_catalogue.h"
#include "nel_material/material_logic.h"
#include "nel_material/material_params.h"
#include "widgets/texture_select_dialog.h"

#include "doc/doc_types.h"
#include "doc/node_props.h"
#include "doc/particle_system.h"
#include "doc/scene_node.h"
#include "viewport/helper_overlay.h"
#include "viewport/viewport_options.h"

#include <string>
#include <vector>

class QUndoStack;

namespace NL3D {
class CAnimation;
class CMaterial;
class IShape;
}

namespace NLMTL {

/// A key of the catalogue in a QHash (found by argument dependent lookup).
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
inline size_t qHash(const CParamKey &key, size_t seed = 0)
#else
inline uint qHash(const CParamKey &key, uint seed = 0)
#endif
{
	return ::qHash(((uint)key.Param * 64u + (uint)key.Field) * 8u + (uint)key.Standard, seed);
}

} // namespace NLMTL

/// A material inside a document: stable across edits, undo and save, never reused for another
/// material of the same document. 0 is no material.
typedef quint64 TMaterialId;

/**
 * How an edit came about, after the convention of the widgets (widgets/interaction.h). A gesture
 * (a spinner drag, a session of the colour selector) is one interaction: Begin, any number of
 * Update, then End (kept) or Cancel (dropped; the panel has sent the value from before the gesture
 * as an Update first). The edit target makes one undo step of an interaction, whatever the number
 * of updates and keys in it. A Single edit is an undo step of its own.
 */
struct SInteraction
{
	enum TPhase
	{
		Single,
		Begin,
		Update,
		End,
		Cancel
	};

	TPhase Phase = Single;
	/// The same for every phase of one gesture; 0 for Single.
	quint64 Id = 0;

	static SInteraction single() { return SInteraction(); }
	static SInteraction make(TPhase phase, quint64 id)
	{
		SInteraction interaction;
		interaction.Phase = phase;
		interaction.Id = id;
		return interaction;
	}
	/// A new id for a gesture, never 0, unique in the process.
	static quint64 newId();
};

/// The preset buttons of the script, each one undo step.
enum TPresetKind
{
	/// The shader type drop-down: iShaderType with the derived flags (value: the shader type).
	PresetShaderType,
	/// "Setup Blend", "Setup Additive", "Setup Alpha Additive" (value: NLMTL::TAlphaPreset).
	PresetAlpha,
	/// "Setup Texture Slots" (value: the Setup Stage preset, NLMTL::TStagePreset).
	PresetStage
};

/// A change of the texmap of a texture slot. Files are absolute paths of files inside the graphics
/// folder; the edit target turns them into the strings the file stores.
struct STextureChange
{
	enum TKind
	{
		/// The file of the slot's bitmap; an empty slot gets a new bitmap texmap.
		SetFile,
		/// The slot holds no texmap any more.
		Clear,
		/// Bitmap to Multi Bitmap or back (NewKind).
		SetKind,
		/// One of the eight files of a multi bitmap (MultiIndex 0..7).
		SetMultiFile,
		ClearMultiFile
	};

	TKind Kind = SetFile;
	/// Texture slot 0..7.
	uint Slot = 0;
	int MultiIndex = -1;
	QString AbsolutePath;
	NLMTL::TTexMapKind NewKind = NLMTL::TexMapBitmap;
};

/// Where an authored texture string leads: the file, or why there is none.
struct STextureResolution
{
	/// Absolute path of the file; empty when the texture does not resolve.
	QString Path;
	/// The resolver's message: what was asked, the rule that failed and the remedy. Set when Path is
	/// empty, and also when the file was found by another rule than its authored path.
	QString Message;

	bool ok() const { return !Path.isEmpty(); }
};

/**
 * One material as the Material panel edits it. The panel shows params() and sends what the user
 * does as requests; it never changes the parameters itself. Every change of the parameters,
 * whoever made it (an edit, undo, redo, a preset, a reload), is announced by paramsChanged(), and
 * the panel takes the values from params() then.
 */
class IMaterialEditTarget : public QObject
{
	Q_OBJECT

public:
	explicit IMaterialEditTarget(QObject *parent = nullptr)
	    : QObject(parent)
	{
	}

	virtual TMaterialId materialId() const = 0;
	/// The title of the panel: the material name and, for a sub-material, the Multi/Sub-Object and
	/// the slot it is in.
	virtual QString title() const = 0;
	virtual const NLMTL::CMaterialParams &params() const = 0;

	/// Empty when the material can be edited; else why not (a Standard material, a file version
	/// that opens read-only, a material without a name...). A material that cannot be edited is
	/// shown with every control disabled and this reason at the top of the panel.
	virtual QString readOnlyReason() const = 0;
	/// That reason is the file of the material being read-only on disk: of every material alike, said once for the file above the
	/// view (IEditorDocument::readOnlyFile) and not on the page of each.
	virtual bool isFileReadOnly() const { return false; }
	/// What is wrong with the material as it is (values the build refuses, textures that do not
	/// resolve...), one message per problem; shown under the title.
	virtual QStringList problems() const = 0;
	/// The TProblemLevel of each line of problems(), in the same order; a line without one is an
	/// error (the default: every line).
	virtual QVector<int> problemLevels() const { return QVector<int>(); }
	/// The full message behind each line of problems() (what the path rules said of a texture: the rule,
	/// the graphics folder), in the same order, for the tooltip; an empty entry when the line says it all.
	virtual QStringList problemDetails() const { return QStringList(); }
	/// Each line of problems() in a few words, in the same order, for the line of the panel whose tooltip and details have the
	/// text; an empty entry (the default: every one) where the line is the text itself, cut where the panel ends.
	virtual QStringList problemLabels() const { return QStringList(); }
	/// How the view shows the material where that depends on the view and not on the material (a LightMap material with Lightmaps off
	/// or on): one of the lines of problems(), and its few words in label. Empty (the default) when there is nothing to say.
	virtual QString viewText(QString *label = nullptr) const
	{
		(void)label;
		return QString();
	}
	/// The controls that take edits. The default is NLMTL::enableState of the parameters, and
	/// nothing for a material that cannot be edited.
	virtual NLMTL::CEnableState enableState() const;
	/// Whether one parameter (or texmap field) of an editable material takes edits; false with the
	/// reason (the script version of the material lacks it, the file holds an animation for it, the
	/// backend cannot write it...). The control is disabled with the reason as its tooltip. The
	/// default: every parameter.
	virtual bool canEditParam(const NLMTL::CParamKey &key, QString &reason) const;
	/// What the export of the file makes of the placement of texture slot \a slot (an offset, a tiling or an angle that is not
	/// exported as the rows show it, keys and what becomes of them), for the tooltip of the rows of the placement; empty when
	/// there is nothing to say. The default is the reading of a .max file (NLMTLDOC::placementNote).
	virtual QString placementNote(uint slot) const;

	/// The file of an authored texture string.
	virtual STextureResolution resolveTexture(const std::string &authored) const = 0;
	/// Whether a texture change of this kind can be made on the slot; false with the reason (a
	/// file version whose texture paths cannot be written, a structural change the backend does not
	/// make...).
	virtual bool canChangeTexture(uint slot, STextureChange::TKind kind, QString &reason) const = 0;

	virtual void requestEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, const SInteraction &interaction) = 0;
	virtual void requestPreset(TPresetKind kind, sint32 value) = 0;
	virtual void requestTextureChange(const STextureChange &change) = 0;

	/// A Standard material can become a NeL Material with the parameters shown for it (a structural
	/// edit); false with the reason. The default: not available.
	virtual bool canConvertToNel(QString &reason) const;
	virtual void requestConvertToNel();
	/// The material is a Standard material, edited in place or not: the window offers its conversion, disabled with the
	/// reason where it cannot be made. The default: no.
	virtual bool isStandardMaterial() const;
	/// What the conversion changes beside the kind of the material, a sentence each, for a material that can be converted
	/// (what takes the new material, what the export makes otherwise of it); none by default.
	virtual QStringList convertConsequences() const;
	/// The material is a Standard material that is edited in place: its page is the short one, with the values the
	/// export reads of it, which are the NeL Basic Parameters of a NeL Material (canEditParam takes those and refuses
	/// the others). exportText, when given, receives what the export makes of the material as it is, in a sentence with its
	/// reasons, exportLabel the same in a few words, for a line of the page. The default: it is none.
	virtual bool isStandardInPlace(QString *exportText = nullptr, QString *exportLabel = nullptr) const;
	/// The range of a number of this material where it is another than the catalogue's (a Standard material has the
	/// ranges of the modelling program, not those of the NeL Material's controls); false keeps the catalogue's. The default: false.
	virtual bool paramRange(const NLMTL::CParamKey &key, float &minimum, float &maximum) const;

	/// The name of the material alone (title() says where a sub-material is).
	virtual QString name() const { return title(); }
	/// The material can be renamed (the name field of the panel takes edits); false with the reason. The
	/// default: not available.
	virtual bool canRename(QString &reason) const;
	/// Renames the material, one undo step; a refusal comes as editRefused.
	virtual void requestRename(const QString &name);

	/// Where the material is used, in words ("on 3 nodes; sub-material 2 of 'Body'", "not on a node: held
	/// by the material editor's sample slots"), for the header of the panel; empty when the document does
	/// not say.
	virtual QString useText() const { return QString(); }

signals:
	/// The values of these keys changed; an empty list means any value may have changed.
	void paramsChanged(const QVector<NLMTL::CParamKey> &keys);
	/// The read-only reason, the problems or the texture resolutions changed.
	void stateChanged();
	/// A request was refused; the reason is for the status bar.
	void editRefused(const QString &reason);
};

/// How serious a line of IMaterialEditTarget::problems() is.
enum TProblemLevel
{
	ProblemInformation,
	ProblemWarning,
	ProblemError
};

/// One thing a panel says about what it shows (CNoteList): a line of a few words, the text behind it.
struct SNote
{
	TProblemLevel Level = ProblemInformation;
	/// The line of the panel, a few words; empty: Text, cut where the panel ends.
	QString Label;
	/// What there is to say in full: the tooltip of the line, and its paragraph of the details. Empty: Label says it all.
	QString Text;
	/// What is behind the text (what the path rules said), for the tooltip and the details; may be empty.
	QString Detail;

	SNote() { }
	SNote(TProblemLevel level, const QString &label, const QString &text = QString(), const QString &detail = QString())
	    : Level(level)
	    , Label(label)
	    , Text(text)
	    , Detail(detail)
	{
	}
	/// The line, before it is cut to the width of the panel.
	QString line() const;
	/// The text and what is behind it.
	QString full() const;
	bool operator==(const SNote &o) const { return Level == o.Level && Label == o.Label && Text == o.Text && Detail == o.Detail; }
	bool operator!=(const SNote &o) const { return !(*this == o); }
};

/// One message of the load of a model (IEditorDocument::loadMessages), for the Messages tab and the log.
struct SLoadMessage
{
	TProblemLevel Level = ProblemInformation;
	/// The message and what to do about it, in plain words.
	QString Text;
	/// What the path rules said in full, for the tooltip; may be empty.
	QString Detail;
	/// The node of the scene it is about, by its name in the file; empty when none.
	QString Node;
	/// The material it is about, and its name; 0 when none.
	TMaterialId Material = 0;
	QString MaterialName;

	/// The message in a few words, for the status bar (may be empty: words() makes them of the text).
	QString Label;

	/// What it is about, in words: "Material 'Rock'", "Node 'Patch01'", else "Scene".
	QString subject() const;
	/// What is wrong in one short line, with what it is about.
	QString words() const;
	bool operator==(const SLoadMessage &o) const
	{
		return Level == o.Level && Text == o.Text && Detail == o.Detail && Node == o.Node && Material == o.Material && MaterialName == o.MaterialName;
	}
};

/// One material of the material list.
struct SMaterialEntry
{
	enum TKind
	{
		KindNel,
		/// A material of another class (Standard): shown, not edited.
		KindStandard,
		KindMultiSub
	};

	TMaterialId Id = 0;
	QString Name;
	TKind Kind = KindNel;
	/// The material cannot be edited (readOnlyReason of its edit target).
	bool ReadOnly = false;
	/// Why it cannot be edited or is not what it should be, for the tooltip; empty when all is well.
	QString Problem;
	/// Changes whenever the material (or a sub-material of a Multi/Sub-Object) changes: the key of
	/// the sample images.
	quint64 Revision = 0;
	/// The Multi/Sub-Object a sub-material belongs to, and its slot there; 0 and -1 at the top.
	TMaterialId Parent = 0;
	int ParentSlot = -1;

	/// "NeL Material", "Standard", "Multi/Sub-Object".
	static QString kindName(TKind kind);
};

/// One slot of a Multi/Sub-Object, in the exporter's order.
struct SSubMaterialSlot
{
	/// Position from 0.
	int Slot = 0;
	/// The id the file stores for the slot, shown as in the legacy panel.
	int StoredId = 0;
	/// 0 when the slot is empty.
	TMaterialId Material = 0;
	/// The slot's own name (the legacy Name column); may be empty.
	QString SlotName;
	/// The slot has an on/off switch.
	bool HasEnable = false;
	bool Enabled = true;
};

/**
 * The materials of an open model: the top level ones (a Multi/Sub-Object is one of them) for the
 * Materials grid, the slots of a Multi/Sub-Object for its panel, an edit target per material, and
 * the NeL material of each for the samples and the view.
 */
class IMaterialList : public QObject
{
	Q_OBJECT

public:
	explicit IMaterialList(QObject *parent = nullptr)
	    : QObject(parent)
	{
	}

	virtual QVector<TMaterialId> topLevel() const = 0;
	/// Every material of the model, each once: the materials of the nodes, each Multi/Sub-Object followed
	/// by its sub-materials, then the materials no node uses (held by something else in the file). The
	/// default: the top level ones and their sub-materials.
	virtual QVector<TMaterialId> allMaterials() const;
	/// A node uses the material itself (not only as a sub-material of a Multi/Sub-Object). The default:
	/// the top level ones.
	virtual bool isOnNode(TMaterialId id) const;
	/// The material is a Multi/Sub-Object (without making its whole entry). The default: the kind of its entry.
	virtual bool isMultiSub(TMaterialId id) const;
	/// Where a material is used, in words, for its tooltip ("on 3 nodes; sub-material 2 of 'Body'", "not
	/// on a node: held by the material editor's sample slots"); empty when the list does not say.
	virtual QString useText(TMaterialId id) const
	{
		Q_UNUSED(id);
		return QString();
	}
	/// Why the list is empty, when the scene says more than that it has no material (a scene of landscape
	/// zones only); an empty note otherwise.
	virtual SNote emptyNote() const { return SNote(); }
	/// Any material of the document, sub-materials included; false for an unknown id.
	virtual bool entry(TMaterialId id, SMaterialEntry &out) const = 0;
	/// The slots of a Multi/Sub-Object; empty for another material.
	virtual QVector<SSubMaterialSlot> subMaterials(TMaterialId multi) const = 0;
	/// Whether slots can be added, removed or switched; false with the reason.
	virtual bool canEditStructure(TMaterialId multi, QString &reason) const = 0;
	virtual void requestSubMaterialEnabled(TMaterialId multi, int slot, bool enabled) = 0;
	/// The edit target of a material, owned by the list; null for an unknown id or a
	/// Multi/Sub-Object (its slots are edited one by one).
	virtual IMaterialEditTarget *editTarget(TMaterialId id) = 0;
	/// The material as the view shows it (buildPreviewMaterial); false with the reason. For a
	/// Multi/Sub-Object: the material of its first slot, for the sample.
	virtual bool previewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) = 0;
	/// The material for a sample of it on an object of its own (the sphere of the Materials grid): previewMaterial
	/// with what the meshes of the document carry in their texture coordinates, the crop and the placement of a
	/// map, shown on the sample as on the objects. The default is previewMaterial.
	virtual bool sampleMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error);
	/// The material as the lightmap preview shows it on a lightmapped shape: built as the exporter
	/// builds it for the lightmapper (a LightMap material keeps its shader, unlit), with the textures of
	/// previewMaterial and without lightmaps (the preview gives them). False with the reason; the default
	/// has none.
	virtual bool previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error);

signals:
	/// Materials were added, removed or renamed, or the structure of a Multi/Sub-Object changed.
	void listChanged();
	/// A material changed (its revision did). shapesAffected: the change needs the shapes of the
	/// nodes that use it built again (the view waits for IEditorDocument::nodesRebuilt then).
	void materialChanged(TMaterialId id, bool shapesAffected);
};

/// One node of the model as the view shows it.
/// One level of a multi-LOD shape the view shows: the scene node its slot is built from, the distance its slot reaches and whether it
/// is a coarse mesh (SDocLodLevel).
struct SPreviewLodLevel
{
	quint32 Node = 0;
	float DistMax = 0.f;
	bool Coarse = false;
};

struct SPreviewNode
{
	quint32 Id = 0;
	QString Name;
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// Where the shape is drawn.
	NLMISC::CMatrix Matrix;
	/// For each material of the shape (CMeshBase material index) the material of the document it
	/// shows; 0 for an index no document material maps to.
	std::vector<TMaterialId> Materials;
	/// The node has a default animation (buildNodeAnimation).
	bool HasAnimation = false;
	/// What the shape is to the export: the view filter shows it by this (showCategoryOfRole, CSceneBinding).
	NLMTLDOC::TShapeRole Role = NLMTLDOC::ShapeExported;
	/// The file hides the node, and the export writes no shape of it: the view starts with it hidden, as the eye of
	/// the Scene panel hides a node, so that every category shown is the scene as the modelling program shows it. (The export
	/// writes the shape of a hidden node like any other: an exported node is shown whether the file hides it or not.)
	bool StartsHidden = false;
	/// The levels of a multi-LOD shape, in the order of its slots; empty for a shape that is none, and for a model of another tool,
	/// whose import does not join the nodes of a LOD list (a glTF of the converter has those of the export's own build).
	std::vector<SPreviewLodLevel> LodLevels;
};

/// The category of the view filter a shape of a role is shown with (the roles that are geometry: the lights and the
/// PACS primitives are no shapes, the view draws helpers for them).
inline TShowCategory showCategoryOfRole(NLMTLDOC::TShapeRole role)
{
	switch (role)
	{
	case NLMTLDOC::ShapeCollision:
		return ShowCollisionInterior;
	case NLMTLDOC::ShapeCollisionExterior:
		return ShowCollisionExterior;
	case NLMTLDOC::ShapePortal:
		return ShowPortals;
	case NLMTLDOC::ShapeCluster:
		return ShowClusters;
	case NLMTLDOC::ShapeNotExported:
		return ShowOther;
	default:
		return ShowExported;
	}
}

/// The view nodes of the landscape zones start here (those of shapes are below it).
const quint32 ZoneViewNodeBase = 0x80000000u;
/// (Between the two: the view nodes of the helpers the view draws for the lights and the PACS primitives,
/// HelperViewNodeBase of viewport/helper_overlay.h plus the node of the scene.)

/// A landscape zone of the model in the view (the zone the zone export builds of a patch node).
struct SPreviewZone
{
	/// The view node: ZoneViewNodeBase + the zone's index.
	quint32 Id = 0;
	QString Name;
	/// The patches CZone::build takes, bound within the zone of id ZoneId.
	std::vector<NL3D::CPatchInfo> Patches;
	sint32 ZoneId = 0;
};

/// A mesh that casts shadows on the zones when they are lit (the zone lighter's casters), its shape serialised.
struct SPreviewCaster
{
	QString Name;
	NLMISC::CMatrix Matrix;
	std::shared_ptr<const std::vector<uint8>> Shape;
};

/// A particle system of the model in the view (a .max file): the shape the view draws of the file its node names
/// (viewport/particle_preview.h), where the instance group export places its instance.
struct SPreviewParticleSystem
{
	/// The view node of the helpers of its node (HelperViewNodeBase plus the node): the eye of the node hides the system with
	/// its icon.
	quint32 ViewNode = 0;
	quint32 Node = 0;
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	NLMISC::CMatrix Matrix;
	/// The file it is read from, absolute.
	QString File;
	/// What the view does not show of it as the game does, a sentence each (its sounds, the wind, the files it names that are
	/// not found).
	QStringList Notes;
};

/**
 * The scene of an open model, for the Scene panel and the view: the node tree of the file
 * (NLMTLDOC::SSceneNode: kind, class, what the export makes of it, its material or the materials of
 * its primitives, the shapes it builds), the selection of nodes and the current material (a state of
 * the model, not an edit: no undo step, never saved), and assigning materials to nodes (edits, one
 * undo step each).
 */
class IEditorScene : public QObject
{
	Q_OBJECT

public:
	explicit IEditorScene(QObject *parent = nullptr)
	    : QObject(parent)
	{
	}

	/// The nodes at the top of the tree, in the order of the file.
	virtual std::vector<quint32> topLevel() const = 0;
	/// Every node, ascending ids.
	virtual std::vector<quint32> nodeIds() const = 0;
	/// A node; null for an unknown id. Material and Primitives are the assignments as they are now.
	virtual const NLMTLDOC::SSceneNode *node(quint32 id) const = 0;

	/// The selected nodes, in the order they were selected.
	virtual std::vector<quint32> selectedNodes() const = 0;
	/// Selects nodes (none for an empty list); the current material follows: material when given (the
	/// sub-material of a picked face), else that of the first selected node that has one.
	virtual void selectNodes(const std::vector<quint32> &nodes, TMaterialId material = 0) = 0;
	/// The material the panels show; 0 for none.
	virtual TMaterialId currentMaterial() const = 0;
	/// Sets the current material; the selection of nodes stays.
	virtual void setCurrentMaterial(TMaterialId id) = 0;

	/// Whether a node (a primitive of it; -1: the node, or all its primitives) can take a material (0:
	/// none); false with the reason.
	virtual bool canAssign(quint32 node, int primitive, TMaterialId material, QString &reason) const = 0;
	/// Assigns a material (0: none) to nodes, one undo step named after the material and the nodes;
	/// false with the reason of the first refusal (nothing is assigned then).
	virtual bool assign(const std::vector<quint32> &nodes, TMaterialId material, int primitive, QString &error) = 0;

	/// The view's nodes (SPreviewNode::Id) that draw a node: the shapes built for it, and with lods also
	/// the multi-LOD shape of the node it is a LOD of.
	virtual QVector<quint32> viewNodes(quint32 node, bool lods) const = 0;
	/// The node a view node is built for (a multi-LOD shape: the node whose LODs it holds); 0 when none.
	virtual quint32 nodeOfViewNode(quint32 viewNode) const = 0;
	/// The multi-LOD shapes a node is a level of beyond the first (a LOD node: the node with the list is the first level of its own),
	/// each as its view node and the slot of the node in it (from 1). None by default.
	virtual QVector<QPair<quint32, uint>> nodeLodSlots(quint32 node) const
	{
		Q_UNUSED(node);
		return QVector<QPair<quint32, uint>>();
	}
	/// The categories of the view filter a node draws something in (a mask of TShowCategory bits): those of its shapes
	/// by their roles (the multi-LOD shape a LOD is a part of among them), of its zone, and of the helper the view draws
	/// for a light or a PACS primitive. By default the exported shapes for every node with view nodes.
	virtual uint32 nodeShowCategories(quint32 node) const;
	/// Whether a node draws something in a view that shows these categories.
	bool nodeDraws(quint32 node, uint32 shown) const { return (nodeShowCategories(node) & shown) != 0; }
	/// The categories among those of a node in which what it draws starts hidden, because the file hides the node (the
	/// view nodes of SPreviewNode::StartsHidden): the Show menu says how many nodes of a category these are. None by
	/// default.
	virtual uint32 nodeStartsHiddenCategories(quint32 node) const
	{
		Q_UNUSED(node);
		return 0;
	}
	/// The categories in which a node holds a reference by name that names no node of the scene, or several (the red
	/// question mark of the view): the Show menu counts them. None by default.
	virtual uint32 nodeUnresolvedCategories(quint32 node) const
	{
		Q_UNUSED(node);
		return 0;
	}
	/// Why the view shows nothing of a category for a file of the kind of this scene, whatever the file holds of it, in
	/// sentences for the user (in a file the .max converter made the node of a light does not carry the light, nor the
	/// node of a PACS primitive its shape: the file keeps both in outputs it carries). Empty for a category the view
	/// shows of this kind of file,
	/// which is every category by default. The Show menu says "not shown for this kind of file" on such an entry, where
	/// another entry has the number of its nodes: no number then means that the file holds none.
	virtual QString showCategoryNotShown(TShowCategory category) const
	{
		Q_UNUSED(category);
		return QString();
	}

	//! \name The NeL properties of the nodes (the rows of NLSCENEPROPS): edits, one undo step each
	//@{
	/// What a node stores of the rows (null for an unknown id, and for a scene without node properties); a row it
	/// does not store exports with the default of the table (CNodePropValues::value gives either).
	virtual const NLMTLDOC::CNodePropValues *nodeProps(quint32 node) const
	{
		Q_UNUSED(node);
		return nullptr;
	}
	/// The properties of a node differ from the file.
	virtual bool nodePropsEdited(quint32 node) const
	{
		Q_UNUSED(node);
		return false;
	}
	/// Whether a property of a node takes edits; false with the reason.
	virtual bool canEditNodeProp(quint32 node, NLSCENEPROPS::TNodeProp prop, QString &reason) const
	{
		Q_UNUSED(node);
		Q_UNUSED(prop);
		reason = "This model has no NeL properties on its nodes to edit.";
		return false;
	}
	/// The nodes take no edits because the file is read-only on disk, as IMaterialEditTarget::isFileReadOnly.
	virtual bool isFileReadOnly() const { return false; }
	/// Stores a value on the nodes of the list the export reads the row on, one undo step (a gesture: one step for
	/// all its updates); false with the reason when it is refused (nothing is stored then).
	virtual bool setNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value,
	    const SInteraction &interaction, QString &error)
	{
		Q_UNUSED(nodes);
		Q_UNUSED(value);
		Q_UNUSED(interaction);
		return canEditNodeProp(0, prop, error);
	}
	/// Takes the property out of the nodes, so that the default applies again: one undo step.
	virtual bool resetNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, QString &error)
	{
		Q_UNUSED(nodes);
		return canEditNodeProp(0, prop, error);
	}
	/// Takes several properties out of the nodes as one undo step (the three levels of a wind tree value).
	virtual bool resetNodeProps(const std::vector<quint32> &nodes, const std::vector<NLSCENEPROPS::TNodeProp> &props, QString &error)
	{
		Q_UNUSED(nodes);
		return !props.empty() && canEditNodeProp(0, props[0], error);
	}
	/// Whether an edit (value; NULL: the property taken out, as resetNodeProp) would be taken and change something,
	/// without making it: false with the reason (why it is refused, or why it changes nothing). keepsStored receives
	/// whether the nodes keep the property stored after it (a file that holds it in one entry with others sets its
	/// default instead of taking it out).
	virtual bool nodePropEditChanges(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    QString &reason, bool *keepsStored = nullptr) const
	{
		Q_UNUSED(nodes);
		Q_UNUSED(value);
		if (keepsStored)
			*keepsStored = false;
		return canEditNodeProp(0, prop, reason);
	}
	/// What is wrong with the properties of a node (a name several nodes have, a name no node has).
	virtual std::vector<NLMTLDOC::SNodePropProblem> nodePropProblems(quint32 node) const
	{
		Q_UNUSED(node);
		return std::vector<NLMTLDOC::SNodePropProblem>();
	}
	/// What an export of this file does not make of a change of the property on the node; empty when it honours it.
	virtual QString nodePropNote(quint32 node, NLSCENEPROPS::TNodeProp prop) const
	{
		Q_UNUSED(node);
		Q_UNUSED(prop);
		return QString();
	}
	/// What the export makes of the property's current value on the node, where it follows a change of it; empty when there
	/// is nothing to say.
	virtual QString nodePropConsequence(quint32 node, NLSCENEPROPS::TNodeProp prop) const
	{
		Q_UNUSED(node);
		Q_UNUSED(prop);
		return QString();
	}
	//@}

	//! \name The names of the nodes: a rename is one undo step, with the references by name that follow it
	//@{
	/// Whether a node takes a new name at all; false with the reason (a model file binds its nodes by their names).
	virtual bool canRenameNode(quint32 node, QString &reason) const
	{
		Q_UNUSED(node);
		reason = "This model does not rename its nodes in the editor.";
		return false;
	}
	/// Whether renameNode would take the name, by the checks of the rename itself; false with the reason. references
	/// receives how many references by name would follow, consequences what the rename would change for the export beyond
	/// the name of the node, a sentence each (NLMTLDOC::CDocument::renameSceneNode), and general how many of them, the last
	/// ones, are said of every node of the kind and computed from nothing of this file: the window asks before it renames
	/// when there are others, with all of them.
	virtual bool checkRenameNode(quint32 node, const QString &name, QString &reason, int *references = nullptr, QStringList *consequences = nullptr,
	    int *general = nullptr) const
	{
		Q_UNUSED(name);
		if (references)
			*references = 0;
		if (consequences)
			consequences->clear();
		if (general)
			*general = 0;
		return canRenameNode(node, reason);
	}
	/// Gives a node another name, one undo step with the references by name that named it; false with the reason (nothing
	/// changes then). It does not ask: consequences receives what the rename changed for the export beyond the name.
	virtual bool renameNode(quint32 node, const QString &name, QString &error, QStringList *consequences = nullptr)
	{
		return checkRenameNode(node, name, error, nullptr, consequences);
	}
	/// The name of the node differs from the file: a rename that is not saved.
	virtual bool nodeNameEdited(quint32 node) const
	{
		Q_UNUSED(node);
		return false;
	}
	/// What is to know of the names of the nodes on a node, as they are (an Instance shape, its own or that of another
	/// node, that names the shape of the name it or that node had); empty when nothing.
	virtual QStringList nodeNameNotes(quint32 node) const
	{
		Q_UNUSED(node);
		return QStringList();
	}
	//@}

signals:
	/// The whole tree was replaced (a revert, a reload): every node may be another.
	void treeChanged();
	void selectionChanged();
	void currentMaterialChanged(TMaterialId id);
	/// The materials of these nodes changed (an assignment, its undo or redo).
	void assignmentChanged(const QList<quint32> &nodes);
	/// NeL properties of these nodes changed (an edit, its undo or redo).
	void nodePropsChanged(const QList<quint32> &nodes);
	/// What the export makes of these nodes was read again after an edit (SSceneNode::Export, ExportText, LodOf,
	/// InstanceGroup and the shapes they build). An empty list is every node: a save, after which none has unsaved edits.
	void nodesChanged(const QList<quint32> &nodes);
	/// A node was renamed (an edit, its undo or redo): the node, and the nodes whose NeL properties named it and follow it
	/// (no nodePropsChanged for the step).
	void nodeRenamed(quint32 node, const QList<quint32> &referrers);
	/// A material these nodes show was edited (an edit, its undo or redo): what the notes of their properties say may have
	/// changed (nodePropNote, nodePropConsequence).
	void nodeNotesChanged(const QList<quint32> &nodes);
};

/**
 * One open model. Dirty is the undo stack not being clean: saving sets the clean index, undoing
 * past it makes the document dirty again.
 */
class IEditorDocument : public QObject
{
	Q_OBJECT

public:
	explicit IEditorDocument(QObject *parent = nullptr)
	    : QObject(parent)
	{
	}

	/// The model file, absolute, forward slashes.
	virtual QString path() const = 0;
	virtual IMaterialList *materials() = 0;
	/// The node tree of the model, its selection and assignments; null for a model that gives none.
	virtual IEditorScene *scene() { return nullptr; }
	virtual QUndoStack *undoStack() = 0;
	bool isDirty() const;

	/// Whether the document can be saved; false with the reason (the backend does not write this
	/// file version, a glTF that belongs to a .max...).
	virtual bool canSave(QString &reason) const = 0;
	/// Writes the document when it is dirty. Refuses when the file changed on disk since it was
	/// loaded (isChangedOnDisk turns true; the user chooses reload or overwrite). False with the
	/// reason.
	virtual bool save(QString &error) = 0;
	/// Saves over a file that changed on disk.
	virtual bool overwrite(QString &error) = 0;
	/// What overwrite does to the version on disk now, in a sentence for the user before they choose it (whether a copy
	/// of it is kept, and where); empty when there is nothing to say.
	virtual QString overwriteConsequence() const { return QString(); }
	/// The version on disk now would be replaced without a copy: shown without hovering.
	virtual bool overwriteWithoutCopy() const { return false; }
	/// Loads the file again, dropping the edits and the undo history (also the answer to a change
	/// on disk). contentReplaced() follows.
	virtual bool revert(QString &error) = 0;
	/// The file's size or time differ from the values at load; checkDisk() looks again.
	virtual bool isChangedOnDisk() const = 0;
	virtual void checkDisk() = 0;
	/// isChangedOnDisk holds because the model, read-only on disk when it was loaded, can be written now: a
	/// reload opens it for editing (the file itself did not change).
	virtual bool isWritableAgain() const { return false; }
	/// The file a save writes (the model, or its sidecar) when it is read-only on disk, as checkDisk() found it last: a model
	/// opened so takes no edit (canSave has the reason), one that could be written then, or keeps its data in a sidecar, takes
	/// them, and they are in the window alone until the file can be written. Empty when it can be. A change is told by
	/// diskStateChanged.
	virtual QString readOnlyFile() const { return QString(); }
	/// Why the texture folders are not known, in a few words and in full, while a texture of the model is not found: there is no
	/// build workspace, or not all of it is understood. Text is empty when there is nothing to say.
	struct STextureFolderNotice
	{
		QString Text;
		QString Detail;
	};
	virtual STextureFolderNotice textureFolderNotice() const { return STextureFolderNotice(); }
	/// Why the model takes no further edit and no save until it is loaded again: the editor's own copies of the file no longer
	/// agree (with the remedy); empty when they do. The window offers the reload, as for a change on disk (diskStateChanged).
	virtual QString structureError() const { return QString(); }

	/// Increases whenever the whole content is replaced (contentReplaced: a revert, a reload): what was
	/// read from one load of the model (its lights) holds while it stays.
	virtual quint64 contentRevision() const { return 0; }

	/// The nodes the view shows.
	virtual std::vector<SPreviewNode> previewNodes() const = 0;
	/// What the view draws over the scene for the nodes of the model that are no shapes and no lights: its PACS
	/// primitives, the markers of its nodes, the numbered marks of the levels of its multi-LOD shapes and the cells of
	/// the ligo grid, each with the view node HelperViewNodeBase plus its node. They follow the edits: the view takes
	/// them again when nodes are built again (nodesRebuilt), when the markers are others (helpersChanged) and when the
	/// zones are (zonesChanged). (The helpers of the lights are made from the lights of the file the lighting reads,
	/// SLight::SceneNode.) None by default.
	virtual std::vector<SViewHelper> previewHelpers() const { return std::vector<SViewHelper>(); }
	/// The view nodes of the helpers whose nodes the file hides (a light, a PACS primitive): the view starts with them
	/// hidden, as the eye of the Scene panel hides a node, until their eyes show them, so that every category shown is
	/// the scene as the modelling program shows it (as SPreviewNode::StartsHidden of a shape the export does not write).
	/// None by default.
	virtual std::vector<quint32> previewHiddenHelpers() const { return std::vector<quint32>(); }
	/// The landscape zones the view shows, and the tile bank they are drawn with (null when there is none:
	/// landscapeProblem says why, and the view shows the zones in a way that cannot be taken for the landscape).
	virtual std::vector<SPreviewZone> previewZones() const { return std::vector<SPreviewZone>(); }
	/// Whether previewZones() has any, without making them.
	virtual bool hasPreviewZones() const { return !previewZones().empty(); }
	virtual const NL3D::CTileBank *landscapeBank() const { return nullptr; }
	virtual QString landscapeProblem() const { return QString(); }
	/// The source file of the tile bank.
	virtual QString landscapeBankFile() const { return QString(); }
	/// The meshes that cast shadows on the zones when they are lit.
	virtual std::vector<SPreviewCaster> zoneCasters() const { return std::vector<SPreviewCaster>(); }
	/// The particle systems the view draws, those whose files are found and read (a system the view draws none of has the
	/// problem mark of its marker, and its Export line says why). None by default.
	virtual std::vector<SPreviewParticleSystem> previewParticles() const { return std::vector<SPreviewParticleSystem>(); }
	/// What the files the view reads besides the model are to the model, for the watch of them on disk (ui/dependency_watcher.h).
	struct SDependencies
	{
		/// Every file, absolute.
		QStringList Files;
		/// What each is, in words ("a texture of 'Rock'", "the particle system of 'Splash'"), by the file as Files has it.
		QMap<QString, QStringList> Uses;
		/// The files the model read or looked for itself (the particle systems), as they were then, by the file as Files has
		/// it: the watch of a file starts from it, so that a change made between the read and the start of the watch is taken
		/// (one that is there now and was not, or the other way round, too). The others are watched from how they are when the
		/// watch starts.
		QMap<QString, NLMTLDOC::SFileStamp> Read;
		/// The files that are particle systems to the model, as Files has them: the file each system read, and the file of its
		/// name in each particle folder for a system none of them has. Never a texture, whether the view draws the system or not;
		/// every other file is one, but for the files of the build workspace (NLMTLDOC::isDirectoriesFile).
		QStringList ParticleSystems;
	};
	/// The files the view reads besides the model: the texture files of every material as the path rules find them (every
	/// texture set of a multi bitmap, the faces of a cube), of the flares, the .ps files of the particle systems and the
	/// texture files of their particles; and the directories.py files, which name the folders textures are looked up in. None
	/// by default.
	virtual SDependencies viewDependencies() const { return SDependencies(); }
	/// Files of viewDependencies changed on disk (changed: written, replaced or there again; vanished: gone): what reads them
	/// reads them again, so that the view, the samples, the panels and the Messages tab follow (a material whose textures
	/// name one is told as changed, IMaterialList::materialChanged without shapes to build, its problems found again; a
	/// particle system reads its file again, particlesChanged; a flare is built again, nodesRebuilt). Nothing of the model
	/// changes and no undo step is made. Returns a note for each particle system file the view does not draw as it is now (one
	/// that changed or appeared and does not load, one gone), with why and what the view shows meanwhile
	/// (CDocument::rereadParticleSystems). Nothing by default.
	virtual std::vector<NLMTLDOC::SParticleFileNote> dependenciesChanged(const QStringList &changed, const QStringList &vanished)
	{
		Q_UNUSED(changed);
		Q_UNUSED(vanished);
		return std::vector<NLMTLDOC::SParticleFileNote>();
	}
	/// The files of their alpha-test textures by the names the shapes give them; missing: those not found.
	virtual std::map<std::string, std::string> zoneCasterTextureFiles(QStringList &missing) const
	{
		missing.clear();
		return std::map<std::string, std::string>();
	}
	/// The default animation of a node (texture matrix tracks included); the caller owns it. Null
	/// when the node has none.
	virtual NL3D::CAnimation *buildNodeAnimation(quint32 node) const;
	/// One line about what is wrong with the model as a whole after it opened (its first error, the textures that are not found,
	/// counted), without the file and without the number of its errors, which the window says before it; empty when nothing is.
	/// Lines after it hold the details (what the path rules said), for the tooltip of the status bar.
	virtual QString loadSummary() const { return QString(); }
	/// The time the scene is shown at where the file was saved at another time than its first frame ("frame 50", or
	/// "frame 50, shown at frame 0" where it is shown at frame 0), which the status bar says once it is open; empty
	/// otherwise
	virtual QString shownAtText() const { return QString(); }
	/// Whether the scene can be shown at frame 0 instead of the frame its file was saved at (View > Show Frame 0): a .max
	/// file saved at another frame, or one that stores none; why otherwise
	virtual bool canShowFrame0(QString *why = nullptr) const
	{
		if (why)
			*why = "Only the scene of a .max file is read at a time.";
		return false;
	}
	/// The scene is shown at frame 0, or will be once it is loaded again (setShowFrame0)
	virtual bool showsFrame0() const { return false; }
	/// Shows the scene at frame 0, or at the frame its file was saved at again: the file is loaded again, as Revert loads it
	/// (contentReplaced follows); refused with the reason for a scene with unsaved edits, one that loads, and one
	/// canShowFrame0 refuses
	virtual bool setShowFrame0(bool on, QString &error)
	{
		(void)on;
		canShowFrame0(&error);
		return false;
	}
	/// Every message of the last load, the errors first, then the warnings, then the notes; in each, those about the model as
	/// a whole before those of its materials (in the order of the file). The Messages tab of the window lists them, and the
	/// log has them at their levels.
	virtual QVector<SLoadMessage> loadMessages() const { return QVector<SLoadMessage>(); }
	/// What the last save said besides its result, one line each, whether it wrote or failed (what it
	/// kept as it was and why, what it could not keep in step); empty before a save, after one with
	/// nothing to say and after a revert. saveNotesChanged() tells a change.
	virtual QStringList saveNotes() const { return QStringList(); }
	/// Of saveNotes() the lines that need attention: what a save did not write or keep, or changed besides the edit.
	virtual QStringList saveWarnings() const { return saveNotes(); }
	/// And what became of the files (a backup written, where the data went), which the status bar says with the save.
	virtual QStringList saveFileNotes() const { return QStringList(); }
	/// Where a save takes the picture of the file's thumbnail from: the view of the scene, set by the window before a save
	/// of the model it shows (an empty function: none). The models without a thumbnail ignore it.
	virtual void setThumbnailSource(const std::function<bool(uint width, uint height, std::vector<uint8> &rgb, QString &why)> &source)
	{
		(void)source;
	}
	/// After a save: why the file's thumbnail was kept as it was; empty when the save wrote it or the model has none.
	virtual QString thumbnailNote() const { return QString(); }

	/// Where a model keeps the NeL data of its materials: the selector of the Material panel.
	struct SStorageState
	{
		/// The model has the choice (a model read through assimp; a .max file holds its materials).
		bool Shown = false;
		/// The next save writes into the model file, else into the sidecar.
		bool InFile = false;
		/// The user may switch it; Reason says why not.
		bool Enabled = false;
		QString Reason;
		/// What to know about the place (both hold data, the data moves on the next save, an assignment goes
		/// into the model file, the values of sidecar entries nobody edited that the next save replaces).
		QString Note;
		/// What of the note the panel has a line for: what the next save moves or replaces, that both places hold data.
		QVector<SNote> Notes;
		/// The files a save writes and what goes into each, and that it replaces values of the sidecar; empty
		/// when it is one file and replaces nothing.
		QString Targets;
	};
	virtual SStorageState storageState() const { return SStorageState(); }

	/// What the view shows of the LightMap materials now: their lightmaps (the Lightmaps switch on), or
	/// their Normal stand-ins (off, or unavailable for this model with the reason). The materials say it
	/// (their information line) and tell the change (IMaterialEditTarget::stateChanged).
	virtual void setViewLightmaps(bool on, const QString &unavailable)
	{
		Q_UNUSED(on);
		Q_UNUSED(unavailable);
	}
	/// Puts the data in the other place on the next save (one undo step). False with the reason.
	virtual bool setStorageInFile(bool inFile, QString &error)
	{
		Q_UNUSED(inFile);
		error = "This model has no choice of where its NeL data is saved.";
		return false;
	}

signals:
	/// The whole content was replaced (revert, reload): materials, nodes and the undo stack.
	void contentReplaced();
	/// storageState() changed.
	void storageChanged();
	/// saveNotes() was set (a save reached the file, a revert cleared them).
	void saveNotesChanged();
	void diskStateChanged(bool changed);
	/// The shapes of these nodes were built again (previewNodes has them).
	void nodesRebuilt(const QVector<quint32> &nodes);
	/// The default animations of the nodes (buildNodeAnimation) are those of another reading of the file:
	/// a save read the saved file again.
	void animationsChanged();
	/// The lights of the model were read again: an edit of the NeL properties of a light (its switches, its group)
	/// changed what the File set of the lighting takes of them.
	void fileLightsChanged();
	/// The landscape zones of the model (previewZones) are others: the rename of a patch changed what the zone export
	/// makes of the patches.
	void zonesChanged();
	/// The markers of the nodes (previewHelpers) are others: an edit of the properties or the names of the nodes changed
	/// what a name of a LOD list, of a bone scale reference or of a radial pivot finds.
	void helpersChanged();
	/// The particle systems the view draws (previewParticles) are others: a file they read changed on disk.
	void particlesChanged();
	/// What the load said of the model (loadMessages) is other: a rename gave the skeleton its root, or took it.
	void loadMessagesChanged();
};

/**
 * The models open in a session. Opening runs in the background (a probe child, then the load);
 * the window stays responsive and follows the signals.
 */
class IDocumentSession : public QObject
{
	Q_OBJECT

public:
	explicit IDocumentSession(QObject *parent = nullptr)
	    : QObject(parent)
	{
	}

	/// Starts opening a model; loadFinished or loadFailed follows (also for a model that is open
	/// already: loadFinished at once).
	virtual void open(const QString &path) = 0;
	virtual bool isLoading(const QString &path) const = 0;
	/// The open document of a path; null when it is not open.
	virtual IEditorDocument *document(const QString &path) const = 0;
	virtual QList<IEditorDocument *> documents() const = 0;
	/// Closes a document (its edits are dropped).
	virtual void close(const QString &path) = 0;

	/// The folders of the Select Texture dialog for a model: the texture folders of the projects of
	/// the build workspace, in which textures are looked up by their names, grouped by project (those
	/// that export the model first), then the folder of the model.
	virtual QList<NLMTLUI::STextureFolder> textureFolders(const QString &modelPath) const = 0;
	/// What the dialog says about its folders once: why there is no workspace, how many entries of it
	/// were not understood (Details: each of them, with its file and line).
	struct STextureFolderNotes
	{
		QStringList Messages;
		QStringList Details;
	};
	virtual STextureFolderNotes textureFolderNotes() const { return STextureFolderNotes(); }
	/// Reads the folders again (the Refresh of the dialog); the textures of the open models are looked up in them again, and
	/// what shows one that is found otherwise now is told as changed, as by IEditorDocument::dependenciesChanged.
	virtual void refreshTextureFolders() { }
	/// The number of the folders textures are looked up in by their names.
	virtual int textureLookupFolderCount() const { return 0; }
	/// The folder the free browse entry of the dialog starts in: the graphics folder.
	virtual QString textureBrowseBase() const = 0;
	/// Where a glTF model that holds NeL data in neither place keeps it, for the models opened after the
	/// call (the editor's setting): in the file itself, else in its sidecar.
	virtual void setPreferredStorage(bool inFile) { Q_UNUSED(inFile); }

signals:
	void loadStarted(const QString &path);
	void loadProgress(const QString &path, const QString &message);
	void loadFinished(const QString &path);
	void loadFailed(const QString &path, const QString &reason);
	void documentClosed(const QString &path);
};

#endif // NL_MATERIAL_EDITOR_EDIT_INTERFACES_H
