// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2021  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.



#ifndef CL_WORLD_BUILDER_H
#define CL_WORLD_BUILDER_H

#include <map>
#include <set>
#include <string>
#include <vector>

#include "nel/misc/types_nl.h"
#include "nel/misc/vector.h"
#include "nel/misc/quat.h"
#include "nel/misc/matrix.h"
#include "nel/misc/rgba.h"
#include "nel/3d/u_instance.h"
#include "nel/3d/u_material.h"
#include "nel/gui/event_descriptor.h"

#include "ig_enum.h"

/**
 * In-game world builder for privileged accounts.
 * Edits the shapes of the scene editor group in edit and previews changes of the fixed decor,
 * which are exported as a list for the level designers. The decor previews stay in the client; scene shapes are
 * saved through the Ark scene form, and "move character here" sends the "a Position" admin command.
 */
class CWorldBuilder : public IIGObserver
{
public:
	enum TObjectType { SceneShape, Decor };
	enum TGizmoMode { Move, Rotate, Scale };

	/** Persistent identity of an edited object. Runtime shape ids are reused after a delete and
	  * reassigned on every load, so the editor never keeps them in its selection or undo history.
	  * Several outposts load the same .ig, so decor also needs the world position of its .ig.
	  * Two Ark scenes may both have a group of the same name.
	  */
	struct CObjectId
	{
		TObjectType		Type;
		std::string		Scene;	// Ark scene of a scene shape, empty on the local shard
		std::string		Group;	// scene group, or .ig file of the decor
		NLMISC::CVector	Place;	// world position of the .ig, decor only
		uint32			Index;	// db_id in the scene group, or instance index in the .ig

		CObjectId() : Type(SceneShape), Place(NLMISC::CVector::Null), Index(0) {}
		CObjectId(TObjectType type, const std::string &group, const NLMISC::CVector &place, uint32 index)
			: Type(type), Group(group), Place(place), Index(index) {}
		bool operator<(const CObjectId &other) const;
		bool operator==(const CObjectId &other) const;
	};

	struct CTransform
	{
		NLMISC::CVector	Pos;
		NLMISC::CQuat	Rot;
		NLMISC::CVector	Scale;
		NLMISC::CMatrix	getMatrix() const;
		bool operator==(const CTransform &other) const { return Pos == other.Pos && Rot == other.Rot && Scale == other.Scale; }
	};

	struct CObjectInfo
	{
		CObjectId	Id;
		std::string	Shape;
		CTransform	Transform;
		bool		Removed;
	};

	CWorldBuilder();

	/// DEV, SGM, GM and EM accounts only; checked by every entry point in every build.
	static bool isAllowed();

	bool isActive() const { return _Active; }
	void open();
	/// The start switch: the windows open now are put away until the builder closes.
	void openWithoutWindows();
	void close();
	void toggle();
	void release();

	/// repeat: a key down sent again while the key is held
	bool handleEvent(const NLGUI::CEventDescriptor &event, bool repeat = false);
	/// The last left click was taken by the builder, so fly mode must not run it as a game action.
	bool ownsClick() const { return _Active && _OwnsClick; }
	/// Short right click in fly mode: open the builder menu over the selection instead of the game one.
	bool openContextMenu();
	/// Once a frame before the render. Also opens the builder when the scene editor starts editing a group,
	/// since the Ark page may replace SceneEditor:editGroup.
	void update();
	/// Draw the selection and the gizmo, in the 3D pass of the main loop.
	void display();

	/// All shape instances are gone (continent change).
	void clearShapes();
	/// Shapes just created by the Lua side (duplicate, palette): one undo step.
	void addedShapes(const std::vector<uint32> &shapeIdx);

	void select(const CObjectId &id, bool add);
	void getSelection(std::vector<CObjectInfo> &dest) const;
	void getObjects(std::vector<CObjectInfo> &dest) const;
	/// Runtime shape id of an editable scene shape, -1 when it is not loaded.
	sint32 getShapeIdx(const CObjectId &id) const;
	/// A shape of the group in edit has no live instance, so the scene form would save wrong values.
	bool hasMissingShapes() const;
	/// After a continent change the runtime ids of the group may belong to new shapes of other scripts.
	bool isGroupStale(const std::string &group) const;
	/// Surface at the screen center, where "move character here" goes without a selection.
	bool getPlacePos(NLMISC::CVector &dest) const;
	/// Surface under the pointer, where the palette places a new shape on a click.
	bool getPointerPlacePos(NLMISC::CVector &dest) const;
	/// The palette has a shape armed: the next left click on the world places it instead of selecting.
	void setPlacing(bool placing) { _Placing = placing; }
	/// Fly mode speed multiplier, set with the wheel while the builder is open.
	float flySpeedFactor() const { return _Active ? _FlySpeed : 1.f; }
	/// Scene editor shapes use Euler angles in ZXY order.
	static NLMISC::CVector toEulerZXY(const NLMISC::CQuat &rot);

	void setGizmoMode(TGizmoMode mode);
	void setLocalSpace(bool local);
	void setSnap(bool snap, float moveStep, float rotateStep);
	void setSurfaceSnap(bool surface, bool alignToNormal);
	void setObjectSnap(bool objectSnap, bool vertexSnap);

	void undo();
	void redo();
	void deleteSelection();
	void dropSelectionToGround();
	void parentSelection();
	void unparentSelection();
	void focusSelection();
	void moveCharacterHere();
	void setGroupVisible(const std::string &group, bool visible);
	bool isGroupHidden(const std::string &group) const { return _HiddenGroups.count(group) != 0; }

	/// Write the decor change list and copy it to the clipboard; false when the file could not be written.
	bool exportDecorChanges(bool &copied);
	void clearDecorChanges();

	// From IIGObserver: a landscape ig streamed in again gets its decor previews back
	virtual void instanceGroupLoaded(NL3D::UInstanceGroup * /* ig */) { }
	virtual void instanceGroupAdded(NL3D::UInstanceGroup *ig);
	virtual void instanceGroupRemoved(NL3D::UInstanceGroup * /* ig */) { }

private:
	struct CDecorChange
	{
		std::string		Shape;
		CTransform		Original;
		CTransform		Current;
		bool			Removed;
		// action read from the list, kept until the loaded .ig gives the original rotation and scale
		std::string		LoadedAction;
		// the loaded .ig holds another shape at this index (patched): the row is only exported
		bool			Unmatched;
		CDecorChange() : Removed(false), Unmatched(false) {}
	};
	// the changes of one continent
	typedef std::map<CObjectId, CDecorChange> TDecorChanges;

	struct CDecorIG
	{
		NL3D::UInstanceGroup	*IG;
		std::string				Name;
		NLMISC::CVector			Place;
	};

	// an object with its instance and .ig resolved, valid until the next frame
	struct CObjectRef
	{
		CObjectId				Id;
		NL3D::UInstance			Instance;
		NL3D::UInstanceGroup	*IG;
	};

	struct CEdit
	{
		enum TKind { Transform, Remove, Add };
		TKind					Kind;
		std::vector<CObjectId>	Objects;
		std::vector<CTransform>	Before;
		std::vector<CTransform>	After;
		// one per object of an Add or Remove: the scene shape record (json) of a removed shape, to create it again
		std::vector<std::string> Records;
	};

	struct CLink
	{
		CObjectId		Parent;
		NLMISC::CMatrix	Offset;
		// shape file and last position of both ends: a replacement shape with the same db_id does not match
		std::string		Shape, ParentShape;
		NLMISC::CVector	Pos, ParentPos;
		// an end is not loaded, so Offset is not known yet
		bool			Pending;
		CLink() : Pending(false) {}
	};

	enum TDrag { NoDrag, ClickPending, BoxSelect, GizmoDrag };

	bool					_Active;
	bool					_PrevFlyMode;
	bool					_OwnsClick;
	TGizmoMode				_GizmoMode;
	bool					_LocalSpace;
	bool					_Snap;
	float					_MoveStep;
	float					_RotateStep;
	bool					_SurfaceSnap;
	bool					_AlignToNormal;
	bool					_ObjectSnap;
	bool					_VertexSnap;
	bool					_Placing;
	float					_FlySpeed;
	bool					_DecorLoaded;
	bool					_LinksLoaded;

	// editable scene shapes, read from the SceneEditor tables
	std::map<uint32, CObjectId>			_ShapeIds;
	std::map<CObjectId, uint32>			_ShapeIdx;
	std::set<CObjectId>					_MissingShapes;
	std::string							_SceneId;
	std::map<std::string, const void *>	_GroupTables;
	// group tables of the last continent, whose runtime shape ids are no longer theirs
	std::set<const void *>				_StaleGroupTables;
	// group in edit seen last frame, to open the builder once per new edit
	const void							*_EditGroupTable;
	std::set<std::string>				_HiddenGroups;
	// ids of the windows put away by the start switch
	std::vector<std::string>			_HiddenWindows;

	std::vector<CObjectId>			_Selection;
	std::map<std::string, TDecorChanges>	_DecorChanges;
	// village igs do not always notify their add (repeated names), so their set is compared each frame
	uint							_VillageIGCount;
	size_t							_VillageIGSum;
	// a landscape ig was added this frame
	bool							_IGAdded;
	// an ig was added last frame (updateStreamedIGs)
	bool							_IGStreamed;
	std::map<CObjectId, CLink>		_Links;
	std::vector<CEdit>				_Undo;
	std::vector<CEdit>				_Redo;

	TDrag					_Drag;
	sint					_DragAxis;
	sint32					_DragStartX;
	sint32					_DragStartY;
	NLMISC::CMatrix			_DragGizmo;
	float					_DragGizmoSize;
	float					_DragStartParam;
	std::vector<CTransform>	_DragStart;
	std::vector<CObjectId>	_DragFollowers;
	std::vector<CTransform>	_DragFollowStart;
	std::vector<NLMISC::CVector>	_SnapPoints;

	// vertex snap of a free move: the objects that stay in place, with their world box, and the vertices of
	// those that came near the selection, in cells of _VertexRadius
	struct CVertexTarget
	{
		CObjectId		Id;
		NLMISC::CVector	Min, Max;
		bool			Loaded;
	};
	typedef std::map<uint64, std::vector<NLMISC::CVector> > TVertexGrid;
	std::vector<CVertexTarget>		_VertexTargets;
	TVertexGrid						_VertexGrid;
	float							_VertexRadius;
	// the nearest pair of a dragged vertex and a target vertex, joined when closer than the snap distance
	bool							_VertexPair;
	bool							_VertexJoined;
	NLMISC::CVector					_PairFrom, _PairTo;
	// unique local vertices of each shape file read for the vertex snap, empty when it has none
	std::map<std::string, std::vector<NLMISC::CVector> >	_ShapeVertices;

	NL3D::UMaterial			_LineMat;

	bool canOpen() const;

	// scene shapes
	/// true when the shapes read differ from the last read
	bool readSceneEditor();
	/// takes the objects of this type, of this group unless it is empty, out of the undo and redo entries; an entry
	/// left without objects is dropped
	void dropEdits(TObjectType type, const std::string &group);
	void groupReloaded(const std::string &group);

	// object access
	void getDecorIGs(std::vector<CDecorIG> &dest) const;
	static NL3D::UInstanceGroup *findIG(const std::vector<CDecorIG> &igs, const CObjectId &id);
	CObjectRef resolve(const CObjectId &id) const;
	CObjectRef resolve(const std::vector<CDecorIG> &igs, const CObjectId &id) const;
	bool getTransform(const CObjectId &id, CTransform &dest) const;
	bool getTransform(const CObjectRef &object, CTransform &dest) const;
	/// false when the object is not loaded
	bool setTransform(const std::vector<CDecorIG> &igs, const CObjectId &id, const CTransform &transform);
	void updateLinkOffset(const CObjectId &child);
	/// moved: the objects set by the caller, which do not follow their parent
	bool setTransformWithChildren(const std::vector<CDecorIG> &igs, const CObjectId &id, const CTransform &transform,
		const std::vector<CObjectId> &moved);
	bool getWorldBox(const CObjectId &id, NLMISC::CMatrix &boxMatrix) const;
	bool getWorldBox(const CObjectRef &object, NLMISC::CMatrix &boxMatrix) const;
	std::string getShapeName(const CObjectId &id) const;
	bool isSelected(const CObjectId &id) const;
	void setDecorRemoved(const std::vector<CDecorIG> &igs, const CObjectId &id, bool removed);
	TDecorChanges &getContinentDecorChanges();
	/// NULL when the current continent has no changes
	const TDecorChanges *findContinentDecorChanges() const;
	const CDecorChange *findDecorChange(const CObjectId &id) const;
	CDecorChange *getDecorChange(const std::vector<CDecorIG> &igs, const CObjectId &id);
	static bool matchDecor(NL3D::UInstanceGroup *ig, uint index, CDecorChange &change);
	void applyDecorChange(NL3D::UInstanceGroup *ig, const CObjectId &id, const CDecorChange &change) const;
	void restoreDecor(NL3D::UInstanceGroup *ig, const CObjectId &id) const;
	static void showDecor(NL3D::UInstanceGroup *ig, uint index, bool show);
	/// shows or hides the objects of the layer as _HiddenGroups says; a removed object stays hidden
	void updateDecorLayer(const CDecorIG &ig) const;
	void applyDecorPreviews(bool apply);
	void updateStreamedIGs();
	void resolveLinks();
	void loadDecorChanges();
	void loadLinks();
	void saveLinks() const;
	void onChange();

	// picking
	void getCandidates(std::vector<CObjectRef> &dest) const;
	bool pickObject(sint32 x, sint32 y, CObjectId &dest) const;
	void boxSelect(sint32 x0, sint32 y0, sint32 x1, sint32 y1, bool add);
	bool movesWithSelection(const CObjectId &id) const;
	bool isDecorRemoved(const CObjectId &id) const;
	bool reachesChild(const CObjectId &parent, const CObjectId &child) const;
	bool rayObjects(const std::vector<CDecorIG> &igs, const NLMISC::CVector &origin, const NLMISC::CVector &dir, float &dist) const;
	bool raySurface(sint32 x, sint32 y, NLMISC::CVector &pos, NLMISC::CVector *normal = NULL, bool *onObject = NULL) const;
	void getSnapPoints(std::vector<NLMISC::CVector> &dest) const;
	bool snapToObject(sint32 x, sint32 y, NLMISC::CVector &dest) const;
	const std::vector<NLMISC::CVector> &getShapeVertices(const std::string &shape);
	void startVertexSnap();
	/// the nearest pair within _VertexRadius of the selection as it stands now and a target
	bool findVertexPair(const std::vector<CDecorIG> &igs, NLMISC::CVector &from, NLMISC::CVector &to);

	// gizmo
	bool getGizmo(const std::vector<CDecorIG> &igs, NLMISC::CMatrix &gizmo, float &size) const;
	sint pickGizmoAxis(const std::vector<CDecorIG> &igs, sint32 x, sint32 y) const;
	void startDrag(const std::vector<CDecorIG> &igs, sint axis, sint32 x, sint32 y);
	void updateDrag(sint32 x, sint32 y);
	void endDrag();
	void getFollowers(const std::vector<CDecorIG> &igs, std::vector<CObjectId> &ids, std::vector<CTransform> &transforms) const;
	void pushTransformEdit(CEdit &edit, const std::vector<CObjectId> &followers, const std::vector<CTransform> &followStart);
	void stopDrag();
	void cancelDrag();
	void shapeEdited(const CObjectId &id) const;
	/// false when the pointer gives no ray or no screen place for the axis
	bool axisParam(const NLMISC::CVector &origin, const NLMISC::CVector &axis, sint32 x, sint32 y, float &param) const;
	bool screenAngle(const NLMISC::CVector &origin, sint32 x, sint32 y, float &angle) const;

	void pushEdit(const CEdit &edit);
	void applyEdit(CEdit &edit, bool undo);
	void drawBox(const NLMISC::CMatrix &box, NLMISC::CRGBA color);
	/// a line facing the camera, GizmoLinePixels wide on screen
	void drawThickLine(const NLMISC::CVector &v0, const NLMISC::CVector &v1, NLMISC::CRGBA color);
	void drawGizmo(const NLMISC::CMatrix &gizmo, float size, sint hoverAxis);
};

extern CWorldBuilder WorldBuilder;

#endif // CL_WORLD_BUILDER_H
