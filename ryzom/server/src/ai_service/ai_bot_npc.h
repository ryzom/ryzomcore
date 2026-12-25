// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#ifndef RYAI_BOT_NPC_H
#define RYAI_BOT_NPC_H

#include "game_share/msg_ais_egs_gen.h"
#include "ai_bot.h"
#include "owners.h"
#include "npc_description_msg.h"
#include "states.h"
#include "ai_player.h"

class CBotNpc;
class CNpc;
class CSpawnGroupNpc;
class CBotPlayer;
class CPlayerControlNpc;

//////////////////////////////////////////////////////////////////////////////
// CSpawnBotNpc                                                             //
//////////////////////////////////////////////////////////////////////////////

class CSpawnBotNpc
: public NLMISC::CDbgRefCount<CSpawnBotNpc>
, public CSpawnBot
, public CPetOwner
{
public:
	CSpawnBotNpc(TDataSetRow const& row, CBot& owner, NLMISC::CEntityId const& id, float radius, uint32 level, RYAI_MAP_CRUNCH::TAStarFlag denyFlags);
	
	void update(uint32 ticks);
	
	CSpawnGroupNpc& spawnGrp() const;
	
	// Accessors for NPC dynamic parameters -----------------------------
	void setCurrentChatProfile(CNpcChatProfileImp* chatProfile);

	void updateChat(CAIState const* state);
	
	virtual void processEvent(CCombatInterface::CEvent const& event) NL_OVERRIDE;
	
	CAIEntityPhysical& getPhysical() NL_OVERRIDE { return *this; }
	
	/// @name Chat parameter management 
	//@{
	void beginBotChat(CBotPlayer* plr);
	void endBotChat(CBotPlayer* plr);
	void beginDynChat() { ++_NbCurrentDynChats; }
	void endDynChat() { --_NbCurrentDynChats; }
	//@}
	
	// Return the active bot chats
	std::vector<CBotPlayer*>& getActiveChats() { return _ActiveChats; }
	
	// Return the number of dyn chats (these chats are not managed by the AIS)
	uint getNbActiveDynChats() { return _NbCurrentDynChats; }
	
	/// Dispatching message to EGS to describe chat possibilities
	void sendInfoToEGS() const NL_OVERRIDE;
	
	virtual std::vector<std::string> getMultiLineInfoString() const NL_OVERRIDE;
	
	CBotNpc& getPersistent() const;
	
	virtual RYZOMID::TTypeId getRyzomType() const NL_OVERRIDE { return RYZOMID::npc; }
	
	virtual	bool isBotAttackable() const NL_OVERRIDE;
	
	virtual void propagateAggro() const NL_OVERRIDE;
	
	float getReturnDistCheck() const NL_OVERRIDE;

	void setPlayerController(CBotPlayer* player);

	void setFacing(CAngle theta);

	void setUserModelId(const std::string &id);

	std::string getUserModelId();

	void setCustomLootTableId(const std::string &id);

	std::string getCustomLootTableId();

	void setPrimAlias(uint32 alias);
	uint32 getPrimAlias() const;

private:
	/// Posture and idle animations of the equipment (MODE and ANIMS); hasMoved: the bot moved in this update
	void updatePose(bool hasMoved);

private:
	std::vector<CBotPlayer*> _ActiveChats;	// vector of ptrs to players currently chatting with bot
	float _OldHpPercentage; // Fix for HP triggers
	
	CNpcChatProfileImp	_CurrentChatProfile;
	sint32				_NbCurrentDynChats;
	NLMISC::CSmartPtr<CPlayerControlNpc>	_PlayerController;
	uint32 _FacingTick;
	CAngle	_FacingTheta;

	/// The mode that updatePose gave to the bot, and the tick of its next change (0: not decided yet)
	MBEHAV::EMode	m_PoseMode;
	uint32			m_PoseNextTick;

	std::string	_UserModelId;
	std::string _CustomLootTableId;
	uint32		_PrimAlias;
};

//////////////////////////////////////////////////////////////////////////////
// CBotNpcSheet                                                             //
//////////////////////////////////////////////////////////////////////////////

class CBotNpcSheet
: public AISHEETS::CCreatureProxy
{
public:
	CBotNpcSheet(AISHEETS::ICreatureCPtr const& sheet)
	: AISHEETS::CCreatureProxy(sheet)
	, _LeftItem(NLMISC::CSheetId::Unknown)
	, _RightItem(NLMISC::CSheetId::Unknown)
	, _ColorHead(0)
	, _ColorArms(0)
	, _ColorHands(0)
	, _ColorBody(0)
	, _ColorLegs(0)
	, _ColorFeets(0)
	{
		reset();
	}
	
	///@name ICreature overloads
	//@{
	virtual uint8 ColorHead() const NL_OVERRIDE { return _ColorHead; }
	virtual uint8 ColorArms() const NL_OVERRIDE { return _ColorArms; }
	virtual uint8 ColorHands() const NL_OVERRIDE { return _ColorHands; }
	virtual uint8 ColorBody() const NL_OVERRIDE { return _ColorBody; }
	virtual uint8 ColorLegs() const NL_OVERRIDE { return _ColorLegs; }
	virtual uint8 ColorFeets() const NL_OVERRIDE { return _ColorFeets; }
	
	virtual NLMISC::CSheetId const& LeftItem() const NL_OVERRIDE
	{
		if (_LeftItem!=NLMISC::CSheetId::Unknown)
			return _LeftItem;
		else
			return this->CCreatureProxy::LeftItem();
	}
	virtual NLMISC::CSheetId const& RightItem() const NL_OVERRIDE
	{
		if (_RightItem!=NLMISC::CSheetId::Unknown)
			return _RightItem;
		else
			return this->CCreatureProxy::RightItem();
	}
	//@}
	
	///@name Setters
	//@{
	void setColorHead(uint8 val) { _ColorHead = val; }
	void setColorArms(uint8 val) { _ColorArms = val; }
	void setColorHands(uint8 val) { _ColorHands = val; }
	void setColorBody(uint8 val) { _ColorBody = val; }
	void setColorLegs(uint8 val) { _ColorLegs = val; }
	void setColorFeets(uint8 val) { _ColorFeets = val; }
	
	void setLeftItem(NLMISC::CSheetId const& val) { _LeftItem = val; }
	void setRightItem(NLMISC::CSheetId const& val) { _RightItem = val; }
	//@}

	void reset()
	{
		if (_Sheet)
		{
			_LeftItem = _Sheet->LeftItem();
			_RightItem = _Sheet->RightItem();
			_ColorHead = _Sheet->ColorHead();
			_ColorArms = _Sheet->ColorArms();
			_ColorHands = _Sheet->ColorHands();
			_ColorBody = _Sheet->ColorBody();
			_ColorLegs = _Sheet->ColorLegs();
			_ColorFeets = _Sheet->ColorFeets();
		}
	}
		
private:	
	NLMISC::CSheetId	_LeftItem;
	NLMISC::CSheetId	_RightItem;
	uint8				_ColorHead;
	uint8				_ColorArms;
	uint8				_ColorHands;	
	uint8				_ColorBody;
	uint8				_ColorLegs;
	uint8				_ColorFeets;
};
typedef NLMISC::CSmartPtr<CBotNpcSheet> CBotNpcSheetPtr;
typedef NLMISC::CSmartPtr<CBotNpcSheet const> CBotNpcSheetCPtr;

//////////////////////////////////////////////////////////////////////////////
// CBotNpc                                                                  //
//////////////////////////////////////////////////////////////////////////////

class CBotNpc
: public CBot
, public CKeyWordOwner
{
public:
	friend class CSpawnBotNpc; // allows CSpawnBotNpc to acceed his definition.
	
public:
	CBotNpc(CGroup* owner, CAIAliasDescriptionNode* alias = NULL);
	CBotNpc(CGroup* owner, uint32 alias, std::string const& name);
	virtual ~CBotNpc() NL_OVERRIDE;
	
	void init();
	
	RYZOMID::TTypeId getRyzomType() const NL_OVERRIDE { return RYZOMID::npc; }
	
	CSpawnBotNpc* getSpawn();
	CSpawnBotNpc const* getSpawn() const;
	
	CAIS::CCounter& getSpawnCounter() NL_OVERRIDE;
	
	void calcSpawnPos(RYAI_MAP_CRUNCH::CWorldMap const& worldMap);
	
	void getSpawnPos(CAIVector& triedPos, RYAI_MAP_CRUNCH::CWorldPosition& pos, RYAI_MAP_CRUNCH::CWorldMap const& worldMap, CAngle& spawnTheta) NL_OVERRIDE;
	
	CSpawnBot* getSpawnBot(TDataSetRow const& row, NLMISC::CEntityId const& id, float radius) NL_OVERRIDE;
	
	// spawn & despawn --------------------------------------------------
	virtual bool spawn() NL_OVERRIDE;
	virtual void despawnBot() NL_OVERRIDE;
	
	bool reSpawn(bool sendMessage = true) NL_OVERRIDE;
	
	//------------------------------------------------------------
	// accessing the parent mgr, group, etc 
	CGroupNpc& grp() const;
	
	// Carried equipment management -------------------------------------
	void equipmentInit();
	void equipmentAdd(std::string const& kit);
	
	/// The posture of the bot at rest, NORMAL (standing) when its equipment has no MODE
	MBEHAV::EMode getPosture() const { return m_Posture; }
	/// The modes the bot takes now and then at rest, none when its equipment has no ANIMS
	std::vector<MBEHAV::EMode> const& getIdleModes() const { return m_IdleModes; }
	/// A random time in seconds between two idle modes, and in one
	uint32 getIdleWait() const;
	uint32 getIdleHold() const;
	
	// Write accessors for NPC base parameters --------------------------
	void setStartPos(double x, double y, float theta, AITYPES::TVerticalPos verticalPos);
	/// The height in millimetres of the start position: the bot spawns on the layer nearest to it, not on the one
	/// its vertical pos rule takes (a bot of a Ring scenario). setStartPos forgets it.
	void setStartHeight(sint32 height);
	
	void setColour(uint8 colour);
	void setColours(std::string colours);

	void setVisualProperties(std::string input);

	/// Reads the ANIMS of the equipment: "eat,rest | wait 20-40 | hold 5-10", times in seconds
	void setIdleModes(std::string const& input);

	inline void setMaxHitRangeForPlayer(float maxHitRange) { _MaxHitRangeForPC = maxHitRange; }
//	void setMissionStepIconHidden(bool hide) { _MissionIconFlags.IsMissionStepIconDisplayable = !hide; }
//	void setMissionGiverIconHidden(bool hide) { _MissionIconFlags.IsMissionGiverIconDisplayable = !hide; }
	
	// Read accessors for NPC base parameters ---------------------------
	NLMISC::CSheetId getStats() const { return getSheet()->SheetId(); }
	CAIPos const& getStartPos() const { return _StartPos; }
	AITYPES::TVerticalPos getStartVerticalPos() const { return _VerticalPos; }
	/// The start position on the layer of its height; not valid for a bot without one
	RYAI_MAP_CRUNCH::CWorldPosition getStartWorldPos() const;
	
	// Callback called on state change of parent group (including changes to/from punctual states)
	
	// the update routine (delegates control to the _aiProfile object) --
	//	void update(uint32 ticks);
	
	// do nothing for 'ticks' ticks
	// return number of ticks of movement time left after destination reached (or 0)


	void sendVPA();
	void sendVisualProperties();
	
	void newChat();
	
	NLMISC::CSmartPtr<CNpcChatProfileImp> const& getChat() const { return _ChatProfile; }
	void setUserModelId(const std::string &userModelId);
	std::string getUserModelId();

	void setCustomLootTableId(const std::string &customLootTableId);
	std::string getCustomLootTableId();

	void setPrimAlias(uint32 alias);
	uint32 getPrimAlias() const;
	
//	void fillDescriptionMsg(CNpcBotDescriptionImp& msg) const;
	void fillDescriptionMsg(RYMSG::TGenNpcDescMsg& msg) const;
	
	
	virtual std::string	getOneLineInfoString() const NL_OVERRIDE { return std::string("NPC bot '") + getName() + "'"; }
	
	virtual AISHEETS::ICreatureCPtr getSheet() const NL_OVERRIDE { return _Sheet.getPtr(); }

	virtual void setSheet(AISHEETS::ICreatureCPtr const& sheet) NL_OVERRIDE;

	virtual bool isSheetValid() const NL_OVERRIDE
	{
		return _Sheet!=NULL && _Sheet->isValid();
	}
	
	void setOutpostSide(OUTPOSTENUMS::TPVPSide side) { _OutpostSide = side; }
	
	virtual bool getFaunaBotUseBotName() const NL_OVERRIDE;
	
protected:
	virtual void sheetChanged() NL_OVERRIDE;
	bool finalizeSpawnNpc();
	virtual void initAdditionalMirrorValues() NL_OVERRIDE;
		
protected:
	// stuff supplied by CAIBot ------------------
	// sheet (.creature) for game parameters
	// position & orientation
	// mode and behaviour
	
	// A static bot object with a fauna sheet must not display SheetName but botobject name
	bool _FaunaBotUseBotName;

//	struct
//	{
//		/// Allows to hide icons for current missions steps having interactions with this NPC
//		bool		IsMissionStepIconDisplayable : 1;
//
//		/// Allows to hide icons for missions proposed by this NPC
//		bool		IsMissionGiverIconDisplayable : 1;
//	} _MissionIconFlags;

	// look parameters ---------------------------
	bool			_Hat;
	
	// see getPosture and getIdleModes, times in seconds
	MBEHAV::EMode	m_Posture;
	std::vector<MBEHAV::EMode>	m_IdleModes;
	uint32			m_IdleWaitMin;
	uint32			m_IdleWaitMax;
	uint32			m_IdleHoldMin;
	uint32			m_IdleHoldMax;
	
	bool			_useVisualProperties; // true => use VisualPropertyA, B, C instead of alternate VPA
	uint64			_VisualPropertyA;
	uint64			_VisualPropertyB;
	uint64			_VisualPropertyC;
	
	CBotNpcSheetPtr	_Sheet;
	
	
	// spawn place -------------------------------
	CAIPos _StartPos;
	bool m_HasStartHeight;
	sint32 m_StartHeight;
	/// that no layer is near the start height was reported (once for each height, not at every respawn)
	bool m_StartHeightReported;
	
	std::vector<NLMISC::CSheetId> _LootList;

	// static chat parameters --------------------
	NLMISC::CSmartPtr<CNpcChatProfileImp> _ChatProfile;
	
	// Outpost side
	OUTPOSTENUMS::TPVPSide _OutpostSide;

	// Max range a PC can hit this bot
	float _MaxHitRangeForPC;

	//userModelId used for this bot
	std::string _UserModelId;

	std::string _CustomLootTableId;

	uint32 _PrimAlias;
};

#endif
