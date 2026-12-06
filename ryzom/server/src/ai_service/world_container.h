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



#ifndef NL_WORLD_CONTAINER_H
#define NL_WORLD_CONTAINER_H

#include "ai_share/world_map.h"
/*
#include "nel/misc/types_nl.h"
#include "nel/misc/stream.h"

#include <string>
*/
/**
 * The whole World Container, manager for collision and pathfinding for AI
 * This class is not a singleton.
 * \author Benjamin Legros
 * \author Nevrax France
 * \date 2003
 */
class CWorldContainer
{
protected:

	/// List of merged continents
	static std::vector<std::string>		_ContinentNames;

	/// Three world maps, one for each type of creature (1, 3 and 5 meters width)
	static RYAI_MAP_CRUNCH::CWorldMap	_WorldMaps;

public:
	static	inline	const	RYAI_MAP_CRUNCH::CWorldMap&	getWorldMap()
	{
		return	_WorldMaps;
	}

	static	inline	RYAI_MAP_CRUNCH::CWorldMap&	getWorldMapNoCst()
	{
		return	_WorldMaps;
	}
	
	/// Constructor
	CWorldContainer();

	/// Clear up
	static void	clear();

	/// \name Continent management
	// @{

	/// Merge a continent, like "fyros" or "matis"
	static void	loadContinent(const std::string &name);
	/// Get the list of merged continents
	static std::vector<std::string> &getContinentList() {return _ContinentNames; }

	// @}

//	static	uint32	getMapSize(double physicalRadius)
//	{
//		return	0;
////		if (physicalRadius<=0.5)
////			return	0;
////		if (physicalRadius>1.5)
////			return	2;
////		return	1;
//	}

	class CPosValidator
	{
	public:
		CPosValidator()				{}
		virtual	~CPosValidator()	{}
		virtual	bool	check(const RYAI_MAP_CRUNCH::CWorldPosition& wpos) const=0;
	protected:		
	private:
	};
	class CPosValidatorDefault
		:public	CPosValidator
	{
	public:
		CPosValidatorDefault()		{}
		virtual	~CPosValidatorDefault() NL_OVERRIDE		{}
		virtual	bool	check(const RYAI_MAP_CRUNCH::CWorldPosition& wpos) const NL_OVERRIDE
		{	return	true;	}
	protected:		
	private:
	};

	template	<class T>
	static	bool	calcNearestWPosFromPosAnRadius	(const	AITYPES::TVerticalPos &verticalPos, const	RYAI_MAP_CRUNCH::CWorldMap	&worldMap, RYAI_MAP_CRUNCH::CWorldPosition& wpos, const T &pos, float radius, uint32 tries, const	CPosValidator	&validator)
	{
		H_AUTO(CalcNearestWPos)
		bool	foundValidPlace=false;
		uint32	incTries=0;
		
		while (	!foundValidPlace
			&&	incTries<tries)
		{
			double	rad=(radius*incTries)/tries;
			CAIVector	rndPos(pos.x()+rad*cos((double)incTries),pos.y()+rad*sin((double)incTries));
			foundValidPlace=worldMap.setWorldPosition(verticalPos, wpos,rndPos);
			if	(foundValidPlace)
				foundValidPlace=validator.check(wpos);
			incTries++;
		}
		return	incTries<tries;
	}
	
	template	<class T>
	static	bool	calcNearestWPosFromPosAnRadius	(const	AITYPES::TVerticalPos &verticalPos, RYAI_MAP_CRUNCH::CWorldPosition& wpos, const T &pos, float radius, uint32 tries, const	CPosValidator	&validator)
	{
		return	calcNearestWPosFromPosAnRadius(verticalPos, getWorldMap(), wpos, pos, radius, tries, validator);
	}
	
	template	<class T>
	static	bool	calcNearestWPosFromPosAnRadius	(sint verticalPos, const	RYAI_MAP_CRUNCH::CWorldMap	&worldMap, RYAI_MAP_CRUNCH::CWorldPosition& wpos, const T &pos, float radius, uint32 tries, const	CPosValidator	&validator)
	{
		H_AUTO(CalcNearestWPos)
		bool	foundValidPlace=false;
		uint32	incTries=0;
		
		while (	!foundValidPlace
			&&	incTries<tries)
		{
			double	rad=(radius*incTries)/tries;
			CAIVector	rndPos(pos.x()+rad*cos((double)incTries),pos.y()+rad*sin((double)incTries));
			foundValidPlace=worldMap.setWorldPosition((sint32)verticalPos, wpos,rndPos);
			if	(foundValidPlace)
				foundValidPlace=validator.check(wpos);
			incTries++;
		}
		return	incTries<tries;
	}
	
	template	<class T>
	static	bool	calcNearestWPosFromPosAnRadius	(sint verticalPos, RYAI_MAP_CRUNCH::CWorldPosition& wpos, const T &pos, float radius, uint32 tries, const	CPosValidator	&validator)
	{
		return	calcNearestWPosFromPosAnRadius(verticalPos, getWorldMap(), wpos, pos, radius, tries, validator);
	}
	
	/// As calcNearestWPosFromPosAnRadius, each try on the layer nearest to a height in millimetres
	/// (CWorldMap::setWorldPositionNearestHeight): for the positions of a Ring scenario, which carry the heights the
	/// editor gave them. The height was measured distance metres from pos at most; a try further from that
	/// place, or with no layer near the height, takes the layer of the vertical pos rule fallback.
	template <class T>
	static bool calcNearestWPosAtHeight(sint32 height, double distance, AITYPES::TVerticalPos fallback, const RYAI_MAP_CRUNCH::CWorldMap &worldMap, RYAI_MAP_CRUNCH::CWorldPosition &wpos, const T &pos, float radius, uint32 tries, const CPosValidator &validator)
	{
		H_AUTO(CalcNearestWPosAtHeight)
		for (uint32 incTries = 0; incTries < tries; ++incTries)
		{
			double rad = (radius * incTries) / tries;
			CAIVector rndPos(pos.x() + rad * cos((double)incTries), pos.y() + rad * sin((double)incTries));
			if (worldMap.setWorldPositionNearestHeight(height, distance + rad, fallback, wpos, rndPos) && validator.check(wpos))
				return true;
		}
		return false;
	}

	template <class T>
	static bool calcNearestWPosAtHeight(sint32 height, double distance, AITYPES::TVerticalPos fallback, RYAI_MAP_CRUNCH::CWorldPosition &wpos, const T &pos, float radius, uint32 tries, const CPosValidator &validator)
	{
		return calcNearestWPosAtHeight(height, distance, fallback, getWorldMap(), wpos, pos, radius, tries, validator);
	}

	/// Puts wpos on a layer at its 2D position that a bot at start can walk to with the A* flags denyFlags (the
	/// path finding's test: both in one master topology): wpos itself when it is one, else the other layers there in
	/// the order of the vertical pos rule, from the top down, from the bottom up for the rule lower. A position of a
	/// primitive without a height (none of the classic primitives has one) takes its layer by the rule alone, which
	/// can be a walkway or a roof above the floor the bot walks on. Returns false, leaving wpos, when none is.
	static bool findReachableLayer(AITYPES::TVerticalPos verticalPos, const RYAI_MAP_CRUNCH::CWorldPosition &start, RYAI_MAP_CRUNCH::TAStarFlag denyFlags, RYAI_MAP_CRUNCH::CWorldPosition &wpos);
};


#endif // NL_WORLD_CONTAINER_H

/* End of world_container.h */
