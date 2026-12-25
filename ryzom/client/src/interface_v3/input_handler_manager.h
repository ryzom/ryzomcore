// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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



#ifndef NL_INPUT_HANDLER_MANAGER_H
#define NL_INPUT_HANDLER_MANAGER_H

#include "nel/misc/event_server.h"
#include <vector>
#include <map>
#include <set>
#include <string>
#include "nel/gui/event_descriptor.h"
#include "nel/gui/input_handler.h"
#include "nel/gui/group_editbox.h"

// Forward declarations for libxml2
typedef struct _xmlNode xmlNode;
typedef xmlNode *xmlNodePtr;


/**
 * CInputManager. Class used to manage Input Handlers. its purpose is to manage all input handler
 * CInputManager get hardware events from input handlers, when they call CInputManager::ProcessEvent
 * CInputMangager convert the incoming events into actions and call the appropriate control's callback
 *
 * This conversion is made through the reading of a config file describing the association between events and actions
 * \author Nicolas Brigand
 * \author Nevrax France
 * \date 2002
 */


class CInputHandlerManager : public NLMISC::IEventListener, public CGroupEditBox::IComboKeyHandler
{
public:
	/// The EventServer Filled with Filtered Messages the InterfaceManager didn't catch
	NLMISC::CEventServer	FilteredEventServer;

public:
	/**
	 * getInstance because this class is a singleton
	 */
	static CInputHandlerManager* getInstance()
	{
		if (_Instance == nullptr)
			_Instance = new CInputHandlerManager();
		return _Instance;
	}

	// release singleton
	static void releaseInstance();

	/**
	 * set the input server
	 * \param server : the input event server
	 */
	void addToServer(NLMISC::CEventServer * server);


	/**
	 * release all data members
	 */
	void release();


	/**
	 * callback operator called when a low-level hardware event is received
	 *	EventServer
	 * \param event : the event received
	 */
	void operator ()(const NLMISC::CEvent& event) NL_OVERRIDE;


	/**
	 * read the input config file.
	 * \param fileName : name of the config file
	 * \return true if no error occurred
	 */
	bool	readInputConfigFile(const std::string & fileName);


	/** Return true if the event is handled by Text Edition in the interface Manager
	 *	All Events are stored in the xml input config file.
	 *	Basics events such as KeyA, KeyB etc.. should be in this config file.
	 *	Combo Keys like Ctrl+A (select all) should be in this config file too.
	 */
	bool	isComboKeyChat(const NLGUI::CEventDescriptorKey &edk) const NL_OVERRIDE;


	/** Pump The Events of The setuped EventServer (ie Driver->EventServer).
	 *	Then pump the filtered ones
	 *	The input of a control tool (--ctrl-listen) is posted at the start of this pump only.
	 */
	void	pumpEvents();

	/** Same as pumpEvents() but the messages are not processed by the InterfaceManager, but directly
	 *	posted to FilteredEventServer
	 *	The input of a control tool that waits is dropped here, apart from its releases, as it was meant for the interface.
	 */
	void	pumpEventsNoIM();

	/** Reset the position of the mouse
	*/
	void	resetPos (sint x, sint y);

	/** The pointer may not be where the system cursor is (the interface saw no mouse move for a while, as during
	 *	a loading screen): a click that comes before the next mouse move first brings the pointer to its own
	 *	position, as the click that gives the window the focus does. A click acts where the pointer is.
	 */
	void	recoverMousePos() { _RecoverFocusLost = true; }


	// the window has the focus, or a control tool drives the client (--ctrl-listen): its input counts as focused
	bool hasFocus() const;

	// the local time of the last event of the mouse or the keyboard, of a control tool too
	NLMISC::TTime getLastInputTime() const { return m_LastInputTime; }

private:

	/**
	 * private constructor for singleton
	 */
	CInputHandlerManager();

	// destructor
	~CInputHandlerManager() NL_OVERRIDE;

	///the singleton's instance
	static CInputHandlerManager* _Instance;

	///pointer to an event server
	NLMISC::CEventServer* _EventServer;

	// Mouse Infos
	NLMISC::TMouseButton	_MouseButtonsState;

	sint32					_MouseX, _MouseY;
	sint32					_MouseLastX, _MouseLastY;
	sint32					_MouseWheel;

	bool					_Focus;
	bool					_SkipInterfaceManager;
	bool					_RecoverFocusLost;

	// when the last event of the mouse or the keyboard came
	NLMISC::TTime m_LastInputTime;

	// the events of a control tool (--ctrl-listen) in the pump that posted them: they pass the focus test, and leave
	// the mouse capture of the window alone
	std::set<const NLMISC::CEvent *> m_Injected;

	// CComboKey
	class	CComboKey
	{
	public:
		enum TControlFlag
		{
			CtrlKey= 1,
			ShiftKey= 2,
			AltKey= 4,
		};

	public:
		NLMISC::TKey	Key;
		uint32			CtrlFlags;

	public:
		CComboKey()
		{
			CtrlFlags= 0;
		}
		void		init(const NLGUI::CEventDescriptorKey &rDK);
		bool		operator<(const CComboKey &c) const;
	};

	// List of key used in Text edition
	std::set<CComboKey>		_ComboKeyChat;

private:

	void parseComboKeyChat(xmlNodePtr cur);
	void parseKey(xmlNodePtr cur, std::vector<CComboKey> &out);

	// return true if handled
	bool updateMousePos(NLMISC::CEventMouse &event);

	NLGUI::CInputHandler inputHandler;

};

#endif // NL_INPUT_HANDLER_MANAGER_H

/* End of input_handler_manager.h */


