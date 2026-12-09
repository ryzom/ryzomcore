/**
 * \file scene_props.h
 * \brief The one table that describes every NeL property of a scene node: what the exporters read
 * when the node stores nothing, the type and range, where each kind of file stores it, and the
 * rollout and caption an editor shows it under; typed reads over any storage.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * A node of a scene carries its NeL setup as a set of optional values: an instance group name, a
 * LOD list, the lightmap flags of a light. A .max file stores them as application data entries of
 * the NeL scripts on the node; a model read through assimp stores a few of them in its sidecar or
 * in the node extras of a glTF. The exporters, the editor and the control endpoint read them
 * through this table, so that the value an editor shows for a node that stores nothing is the
 * value the export uses for it.
 *
 * The default of a row is what the reference exporter plugin reads for an absent entry. Where the
 * dialog of that plugin shows something else for an absent entry, the row follows the exporter:
 * the export is what counts.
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

#ifndef NLSCENEPROPS_SCENE_PROPS_H
#define NLSCENEPROPS_SCENE_PROPS_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include <nel/misc/rgba.h>

namespace NLSCENEPROPS {

// ---------------------------------------------------------------------------------------------
// Values

/// A small variant holding the value of one property.
class CPropValue
{
public:
	enum TType
	{
		TypeNone,
		TypeBool,
		TypeInt,
		TypeFloat,
		TypeString,
		TypeColor,
		TypeStringList
	};

	CPropValue()
	    : m_Type(TypeNone)
	    , m_Bool(false)
	    , m_Int(0)
	    , m_Float(0.f)
	{
	}
	static CPropValue fromBool(bool b);
	static CPropValue fromInt(sint32 i);
	static CPropValue fromFloat(float f);
	static CPropValue fromString(const std::string &s);
	static CPropValue fromColor(NLMISC::CRGBA c);
	static CPropValue fromStringList(const std::vector<std::string> &l);

	TType type() const { return m_Type; }
	bool asBool() const { return m_Bool; }
	sint32 asInt() const { return m_Int; }
	float asFloat() const { return m_Float; }
	const std::string &asString() const { return m_String; }
	NLMISC::CRGBA asColor() const { return m_Color; }
	const std::vector<std::string> &asStringList() const { return m_List; }

	bool operator==(const CPropValue &o) const;
	bool operator!=(const CPropValue &o) const { return !(*this == o); }

	/// Readable form for messages ("true", "3", "0.5", "\"name\"", "255 128 0", "[\"a\", \"b\"]").
	std::string toString() const;

private:
	TType m_Type;
	bool m_Bool;
	sint32 m_Int;
	float m_Float;
	std::string m_String;
	NLMISC::CRGBA m_Color;
	std::vector<std::string> m_List;
};

// ---------------------------------------------------------------------------------------------
// The properties

/// Every NeL property of a scene node. The order is the order of the table: by rollout, and inside
/// a rollout as an editor lists them.
enum TNodeProp
{
	// LOD & MRM
	LodNames = 0,
	LodBlendIn,
	LodBlendOut,
	LodCoarseMesh,
	LodDynamicMesh,
	LodDistMax,
	LodBlendLength,
	MrmActive,
	MrmSkinReduction,
	MrmSteps,
	MrmDivisor,
	MrmDistFinest,
	MrmDistMiddle,
	MrmDistCoarsest,
	BoneLodDistance,
	CharacterLod,
	// Accelerator
	AccelType,
	AccelClusterize,
	AccelDynamicPortal,
	AccelFatherVisible,
	AccelVisibleFromFather,
	OcclusionModel,
	OpenOcclusionModel,
	SoundGroup,
	EnvironmentFx,
	AccelAudibleLikeVisible,
	AccelFatherAudible,
	AccelAudibleFromFather,
	// Instance
	InstanceShape,
	InstanceName,
	InstanceGroup,
	DontAddToScene,
	DontExport,
	CameraCollision,
	Collision,
	CollisionExterior,
	// Lighting
	LumelSizeMul,
	SoftShadowRadius,
	SoftShadowConeLength,
	LightLocalAttenuation,
	DontCastShadowInterior,
	DontCastShadowExterior,
	RealtimeLight,
	SunLight,
	LightmapLight,
	LightGroup,
	AnimatedLightName,
	AnimatedLight,
	RealtimeAmbientAddSun,
	// LMC
	LmcEnabled,
	LmcAmbientAlways,
	LmcAmbientSun,
	LmcAmbientNight,
	LmcDiffuseAlways,
	LmcDiffuseSun,
	LmcDiffuseNight,
	// Vegetable
	Vegetable,
	VegetableAlphaBlend,
	VegetableAlphaBlendOnLighted,
	VegetableAlphaBlendOffLighted,
	VegetableAlphaBlendOffDoubleSided,
	VegetableForceBestSidedLighting,
	VegetableBendCenter,
	VegetableBendFactor,
	// VertexProgram
	VertexProgram,
	WindFrequencyScale,
	WindDistanceScale,
	WindFrequency0,
	WindFrequency1,
	WindFrequency2,
	WindFrequencyWindFactor0,
	WindFrequencyWindFactor1,
	WindFrequencyWindFactor2,
	WindDistXY0,
	WindDistXY1,
	WindDistXY2,
	WindDistZ0,
	WindDistZ1,
	WindDistZ2,
	WindBias0,
	WindBias1,
	WindBias2,
	WindSpecular,
	// Misc
	FloatingObject,
	ExportSwt,
	ExportSwtWeight,
	ZoneSymmetry,
	ZoneRotate,
	ZoneUseBoundingBox,
	BoneScale,
	BoneScaleNameExt,
	SkeletonRoot,
	BoneUnheritScale,
	RadialNormal28,
	RadialNormal29,
	RadialNormal30,
	RadialNormal31,
	InterfaceFile,
	InterfaceThreshold,
	InterfaceNormalsFromScene,
	Remanence,
	RemanenceShiftingTexture,
	RemanenceSliceNumber,
	RemanenceSamplingPeriod,
	RemanenceRollupRatio,
	// Animation
	ExportNodeAnimation,
	AnimationPrefixName,
	AnimatedMaterials,
	ExportNoteTrack,
	AutomaticAnimation,
	ExportSssTrack,

	NodePropCount
};

/// The type of a property. An enumeration is an integer with one caption per value.
enum TPropType
{
	PropBool,
	PropInt,
	PropFloat,
	PropString,
	PropColor,
	PropEnum,
	/// A list of names (the LOD list): stored as a count and one entry per name.
	PropStringList
};

/// The rollouts of an editor, in its order. They are the pages of the node properties dialog of
/// the reference exporter plugin.
enum TRollout
{
	RolloutLod,
	RolloutAccelerator,
	RolloutInstance,
	RolloutLighting,
	RolloutLmc,
	RolloutVegetable,
	RolloutVertexProgram,
	RolloutMisc,
	RolloutAnimation,
	RolloutCount
};

/// What a node is, for the question of which properties the export reads on it (a mask).
enum TNodeKinds
{
	/// Geometry and spline shapes: what gives a shape, a collision mesh, a portal or a cluster.
	KindGeometry = 0x1,
	KindLight = 0x2,
	/// A dummy or another helper: an instance of an instance group, nothing else.
	KindHelper = 0x4,
	/// A bone of a skeleton, a part of a biped.
	KindBone = 0x8,
	/// A NeL object: a particle system, a flare, a PACS primitive.
	KindNelObject = 0x10,
	/// A landscape patch.
	KindPatch = 0x20,
	KindCamera = 0x40,
	KindAny = 0x7f
};

/// The largest number of names a LOD list holds: the entries after the tenth name are other
/// properties.
const uint LodNamesMax = 10;

/// How a .max entry gives a switch. The entries are numbers written as text; the reference
/// exporter plugin tests some of them for "not 0" and others for "1", which differ for a value
/// that is neither (the corpus has a few).
enum TMaxRule
{
	/// Not a switch: the value of the entry.
	MaxValue,
	/// On for any number but 0.
	MaxNonZero,
	/// On for the number 1 only.
	MaxEqualsOne,
	/// A bit of the entry that is set when the switch is off.
	MaxInvertedBit
};

/// One row of the table.
struct SNodePropDesc
{
	TNodeProp Id;
	/// The name of the property for the control endpoint, messages and tests ("lod.dist_max").
	const char *Key;
	TPropType Type;
	/// The value the export uses for a node that stores nothing, in the text form of a .max file
	/// ("1", "5", "no occlusion", "255 255 255"; a list: "").
	const char *Default;
	/// The range an editor offers and a write refuses outside of (integers and floats); both 0: none.
	double Min, Max;
	/// A .max file: the application data entry of the NeL scripts on the node (a list: the entry
	/// of its count, the names follow it; 0: a .max file does not store the property), for a
	/// property that is a part of one entry the bits it has there (0: the whole entry), and how a
	/// switch is told from the number.
	uint32 MaxSubId;
	uint32 MaxMask;
	TMaxRule MaxRule;
	/// A model read through assimp: the member of the node's NeL data (sidecar or glTF extras)
	/// that holds it; NULL when nothing on that route reads the property. A switch stored the
	/// other way round ("nel_shape": false for a node that gives no shape) is marked.
	const char *SidecarKey;
	bool SidecarInverted;
	/// The kinds of node the export reads it on (TNodeKinds mask); 0: nothing reads it.
	uint32 Kinds;
	TRollout Rollout;
	/// The group inside the rollout ("" for the rollout's own rows).
	const char *Group;
	/// The label, as the user reads it.
	const char *Caption;
	/// An enumeration: the caption of each value from 0, separated by '|'.
	const char *Items;
};

/// The row of a property.
const SNodePropDesc &nodePropDesc(TNodeProp prop);
/// The property of a key; NodePropCount when there is none.
TNodeProp findNodeProp(const std::string &key);
/// The property a .max entry belongs to, when it is the whole entry (the names of the LOD list
/// count as the list); NodePropCount for an entry no row has, and for the accelerator entry, whose
/// bits are several properties (nodePropsOfMaxEntry lists them).
TNodeProp nodePropOfMaxEntry(uint32 subId);
/// Every property stored in a .max entry.
void nodePropsOfMaxEntry(uint32 subId, std::vector<TNodeProp> &props);
/// The name of a rollout, as the user reads it ("LOD & MRM").
const char *rolloutName(TRollout rollout);
/// The captions of an enumeration.
void nodePropItems(TNodeProp prop, std::vector<std::string> &items);

/// The value the export uses when a node stores nothing.
CPropValue nodePropDefault(TNodeProp prop);

class INodePropSource;

/// A property of a node that names another node of the scene by its name: a name of a LOD list, the pivot of a
/// radial normal group, the node a bone takes its scale from (the bone's own name with the extension).
struct SNodeNameReference
{
	/// The node that names, by its index in the lists given.
	size_t Node;
	TNodeProp Prop;
	/// The name it names.
	std::string Name;
	/// The nodes that have that name (any case, as the modelling program finds a node by its name), by their
	/// indices. One: a reference a tool can follow. None: it names nothing. Several: a mistake in the file, as
	/// which of them the modelling program takes is in nothing the file stores (but for the pivot of a radial normal
	/// group: the builds take the nearest of the nodes of the name, and say so).
	std::vector<size_t> Named;
};
/// Every such reference of the nodes of a scene. \a names: the name each node has in the scene. \a props: what
/// each stores (NULL: a node that stores nothing).
void nodeNameReferences(const std::vector<std::string> &names, const std::vector<const INodePropSource *> &props, std::vector<SNodeNameReference> &refs);
/// Whether a row names the pivot of a radial normal group (RadialNormal28 to RadialNormal31). A name several nodes have
/// is a warning there, not a mistake: the builds take the nearest of the nodes of the name.
bool nodePropIsRadialPivot(TNodeProp prop);
/// The message of a reference whose name several nodes have, for the log of a tool and for an editor: it names
/// the node, the property, the name and the nodes that have it. \a where: what tells each node of the scene from
/// another of its name ("at the top of the scene", "under 'tree'").
std::string ambiguousNodeReferenceText(const std::vector<std::string> &names, const std::vector<std::string> &where, const SNodeNameReference &ref);

/// Whether the shape process reads the property of a node for its shape: what selects the node for a shape, and
/// what its shape is made of. Its lightmap scene and the default animation of a node are outputs of their own
/// (nodePropKeptOutputs). A change of another property changes no shape, in a .max file as in a glTF. A row added
/// to the table is read until it is sorted; a test holds the rows that are not against the sources of the shape
/// process.
bool nodePropReadByShapeProcess(TNodeProp prop);

/// Whether the build of the shapes from a glTF of the .max converter reads the property from the node, so that a
/// change of it in the glTF changes the shapes as the same change in the .max file does. False for a property
/// that went into the data of the conversion (the mesh, an output the file carries as it was written): a change
/// of it is refused by that build, with the property named, where the shape process reads the property
/// (nodePropReadByShapeProcess). A row added to the table is false until its reader is written.
bool nodePropBuiltFromGltf(TNodeProp prop);
/// What keeps a node that has the makings of a shape from giving one, by its own switches, as the shape process
/// reads them (0: nothing does). One function for every reader of the switches: the build from a .max file, the
/// build from a glTF and an editor's import say the same of a node.
enum TNodeShapeSwitch
{
	NodeGivesShape = 0,
	NodeFlaggedOff,
	NodeCollisionMesh,
	NodeCollisionMeshExterior,
	NodeAccelerator
};
TNodeShapeSwitch nodeShapeSwitch(const INodePropSource &source);

/// Whether the property is one of the switches of a node that select it for a shape or keep it out (flagged not to
/// export, a collision mesh, a portal or a cluster): all that the build from a glTF reads from the node of a shape
/// it holds whole as the conversion made it (a water surface, a remanence, a flare).
bool nodePropSelectsShape(TNodeProp prop);

/// The outputs of an export that a glTF of the .max converter holds as the bytes the export of the .max file wrote
/// at the conversion (a mask).
enum TKeptOutput
{
	KeptInstanceGroups = 0x1,
	KeptCollision = 0x2,
	KeptPacsPrimitives = 0x4,
	KeptSkeleton = 0x8,
	KeptSkeletonWeights = 0x10,
	KeptAnimation = 0x20,
	KeptVegetables = 0x40,
	KeptCharacterLods = 0x80,
	KeptZones = 0x100,
	KeptLightmapScene = 0x200,
	/// The default animations the shape process writes of the nodes flagged for automatic animation
	KeptShapeAnimations = 0x400,
	KeptAll = 0x7ff
};
/// Which of those a change of the property on a node may change: the build from the glTF does not write them once
/// such a property differs from what the file was converted with. An output is left out of the mask of a row only
/// where its process does not read the row; a row added to the table has every output until it is sorted. A test
/// holds the masks against the sources each process is built from (the folder of its exporter with what its
/// CMakeLists.txt names of other folders, or the files of the shape library that build it): a row whose entry or
/// name they name has that process's output. What a process reads through a library it links is not scanned.
uint32 nodePropKeptOutputs(TNodeProp prop);

/// Whether a value can be stored for a property: the type fits, a number is inside the range, a
/// list has at most LodNamesMax names. False with the reason in plain words.
bool nodePropAccepts(TNodeProp prop, const CPropValue &value, std::string &why);

// ---------------------------------------------------------------------------------------------
// Reading

/// The values a node stores, whatever the kind of file.
class INodePropSource
{
public:
	virtual ~INodePropSource() { }
	/// The stored value of a property, in the type of its row. False when the node stores none,
	/// or stores a text that is no value of that type: the default applies then, as it does in the
	/// export.
	virtual bool stored(TNodeProp prop, CPropValue &value) const = 0;
};

/// The value of a property as the export reads it: the stored one, else the default.
CPropValue nodePropValue(const INodePropSource &source, TNodeProp prop);
bool nodePropBool(const INodePropSource &source, TNodeProp prop);
sint32 nodePropInt(const INodePropSource &source, TNodeProp prop);
float nodePropFloat(const INodePropSource &source, TNodeProp prop);
std::string nodePropString(const INodePropSource &source, TNodeProp prop);
NLMISC::CRGBA nodePropColor(const INodePropSource &source, TNodeProp prop);
void nodePropStringList(const INodePropSource &source, TNodeProp prop, std::vector<std::string> &list);

} /* namespace NLSCENEPROPS */

#endif /* #ifndef NLSCENEPROPS_SCENE_PROPS_H */

/* end of file */
