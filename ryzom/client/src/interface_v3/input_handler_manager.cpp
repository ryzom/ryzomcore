// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2014-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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



#include "stdpch.h"

#include "nel/misc/i_xml.h"
#include "nel/misc/file.h"

#include "nel/misc/xml_auto_ptr.h"

#include "input_handler_manager.h"
#include "interface_manager.h"
#include "../actions.h"
#include "../input.h"
#include "../client_cfg.h"
#include "../motion/user_controls.h"
#include "../init.h"
#include "../release.h"

#include "../r2/editor.h"
#include "../client_ctrl.h"


///////////
// USING //
///////////
using namespace std;
using namespace NLMISC;

////////////
// GLOBAL //
////////////

extern CActionsManager	Actions;
extern CActionsManager	EditActions;

// Hierarchical timer
H_AUTO_DECL ( RZ_Client_Pump_Events )

CInputHandlerManager* CInputHandlerManager::_Instance = nullptr;


// ***************************************************************************
CInputHandlerManager::CInputHandlerManager()
{
	_EventServer = nullptr;
	_MouseButtonsState = noButton;
	_MouseX = _MouseY = _MouseLastX = _MouseLastY = 0;
	_Focus = true;
	_MouseWheel = 0;
	_SkipInterfaceManager=false;
	_RecoverFocusLost = false;
	m_LastInputTime = CTime::getLocalTime();

	inputHandler.setListener( CInterfaceManager::getInstance() );
	CGroupEditBox::setComboKeyHandler( this );
}

// ***************************************************************************
CInputHandlerManager::~CInputHandlerManager()
{
	CGroupEditBox::setComboKeyHandler(nullptr);
}

// ********************************************************************************************
void CInputHandlerManager::releaseInstance()
{
	if( _Instance )
	{
		delete _Instance;
		_Instance = nullptr;
	}
}

// ***************************************************************************
void CInputHandlerManager::addToServer(NLMISC::CEventServer * server)
{
	_EventServer = server;

	// System
	server->addListener(EventDestroyWindowId,	this);
	server->addListener(EventCloseWindowId,	this);
	server->addListener(EventSetFocusId,	this);
	server->addListener(EventDisplayChangeId,	this);

	// Mouse
	server->addListener(EventMouseMoveId,	this);
	server->addListener(EventMouseDownId,	this);
	server->addListener(EventMouseUpId,		this);
	server->addListener(EventMouseWheelId,	this);
	server->addListener(EventMouseDblClkId,	this);

	// Keyboard
	server->addListener(EventStringId,		this);
	server->addListener(EventCharId,		this);
	server->addListener(EventKeyDownId,		this);
	server->addListener(EventKeyUpId,		this);
}


// ***************************************************************************
void CInputHandlerManager::release()
{
	// System
	_EventServer->removeListener(EventDestroyWindowId,	this);
	_EventServer->removeListener(EventCloseWindowId,	this);
	_EventServer->removeListener(EventSetFocusId,	this);
	_EventServer->removeListener(EventDisplayChangeId,	this);

	// Mouse
	_EventServer->removeListener(EventMouseMoveId,	this);
	_EventServer->removeListener(EventMouseDownId,	this);
	_EventServer->removeListener(EventMouseUpId,	this);
	_EventServer->removeListener(EventMouseWheelId,	this);
	_EventServer->removeListener(EventMouseDblClkId,	this);

	// Keyboard
	_EventServer->removeListener(EventStringId,		this);
	_EventServer->removeListener(EventCharId,		this);
	_EventServer->removeListener(EventKeyDownId,	this);
	_EventServer->removeListener(EventKeyUpId,		this);
}

// ***************************************************************************
// The pointer of the interface shows the buttons a control tool presses, as HandleSystemCursorCapture shows those of
// the mouse
static void showInjectedButtons(const NLMISC::CEvent &event)
{
	CViewPointer *cursor = static_cast<CViewPointer *>(CWidgetManager::getInstance()->getPointer());
	if (cursor == nullptr)
		return;
	if (event == EventMouseDownId)
	{
		const CEventMouseDown &down = static_cast<const CEventMouseDown &>(event);
		cursor->setPointerDown(down.Button == leftButton);
		cursor->setPointerMiddleDown(down.Button == middleButton);
		cursor->setPointerRightDown(down.Button == rightButton);
	}
	else if (event == EventMouseUpId)
	{
		cursor->setPointerDown(false);
		cursor->setPointerMiddleDown(false);
		cursor->setPointerRightDown(false);
	}
}

// ***************************************************************************
// Esc that nothing used opens the quit dialog of the taskbar's X button (quit_dialog of taskbar.xml). Only in game:
// the interface of the login and the character selection does not have it.
static void openQuitDialog()
{
	if (!CInterfaceManager::getInstance()->isInGame())
		return;
	CAHManager::getInstance()->runActionHandler("enter_modal", nullptr, "group=ui:interface:quit_dialog");
}

// ***************************************************************************
void CInputHandlerManager::operator ()(const NLMISC::CEvent &event)
{
	// The events of a control tool reach the interface whether the window has the focus or not, so what a tool lets go
	// of is released also when the user works in another window; and they never take the mouse capture of the window,
	// which would take the mouse of the user while a tool drags.
	const bool injected = !m_Injected.empty() && m_Injected.erase(&event) != 0;
	if (injected)
		showInjectedButtons(event);
	else
		HandleSystemCursorCapture(event);

	if (event == EventMouseMoveId || event == EventMouseDownId || event == EventMouseUpId || event == EventMouseWheelId
	    || event == EventKeyDownId || event == EventKeyUpId || event == EventCharId || event == EventStringId)
		m_LastInputTime = CTime::getLocalTime();

	if (event == EventDisplayChangeId)
	{
	}

	// Process message to InterfaceManager
	CInterfaceManager *pIM = CInterfaceManager::getInstance();

	if (event==EventSetFocusId)
	{
		CEventSetFocus *pEvent=(CEventSetFocus *)&event;
		if (!pEvent->Get)
		{
			// Deactivate all keys
			_MouseButtonsState = noButton;
			_Focus = false;

			if (!_SkipInterfaceManager)
			{
				// if there was some control capturing the mouse, warn them that they lost the focus
				inputHandler.handleSetFocusEvent( event );
				UserControls.stopFreeLook();
			}
			// be nice with other app : let the mouse reappear (useful in direct 3D mode with no hardware cursor)
			CViewRenderer::getInstance()->getDriver()->showCursor(true);
//			Driver->setSystemArrow();
		}
		else
		{
			_RecoverFocusLost = true; // force to update mouse pos on next click or move
			CViewRenderer::getInstance()->getDriver()->showCursor(IsMouseCursorHardware());
			_Focus = true;
		}

		if(!_SkipInterfaceManager)
		{
			//
			if (R2::getEditor().isInitialized()
					&& (ClientCfg.R2EDEnabled || R2::getEditor().getCurrentTool())
				   )
			{
				R2::getEditor().handleEvent(NLGUI::CEventDescriptorSetFocus(pEvent->Get));
			}
		}

		// re-post
		FilteredEventServer.postEvent( event.clone() );
	}

	// If want to skip the interface Manager
	if(_SkipInterfaceManager)
	{
		// redirect to FilteredEventServer
		FilteredEventServer.postEvent( event.clone() );
		/*	Invalidate Actions managers by simulate keyUp on all. Else can have this scenario:
			- keyDown ("forward" action valide) before teleporting
			- keyUp while teleporting (=> _SkipInterfaceManager==true)
			- action still valide when teleported
		*/
		EditActions.releaseAllKeyNoRunning();
		Actions.releaseAllKeyNoRunning();
		return;
	}

	// **** Event Focus

	// **** Event Keyboard
	if( event == EventKeyDownId ||
			 event == EventKeyUpId ||
			 event == EventCharId ||
			 event == EventStringId)
	{
		// A modal that is open takes the Esc of this keypress (the widget manager closes it when it closes by a key or
		// by Esc), so it must not also open the quit dialog, even when the modal stays
		const bool hadModal = CWidgetManager::getInstance()->hasModal();
		const bool hadCapturedKeyboard = CWidgetManager::getInstance()->getCaptureKeyboard() != nullptr;
		const bool handledByInterface = inputHandler.handleKeyboardEvent( event );
		if (injected)
			ClientCtrl::inputHandled(event, handledByInterface);

		// if not handled, post to Action Manager
		if( !handledByInterface )
		{
			// See if handled by editor
			bool handled = false;
			if (R2::getEditor().isInitialized()
			    && (ClientCfg.R2EDEnabled || R2::getEditor().getCurrentTool())
			   )
			{
				handled = R2::getEditor().handleEvent(NLGUI::CEventDescriptorKey((const CEventKey &) event) );
			}
			if (!handled)
			{
				// Event from the Keyboard (DOWN KEYS)
				if(event == EventKeyDownId)
				{
					CEventKeyDown* downEvent=(CEventKeyDown*)&event;
					bool actionRun = false;
					if (!CWidgetManager::getInstance()->getCaptureKeyboard () || !EditActions.keyPushed (*downEvent))
						actionRun = Actions.keyPushed (*downEvent);

					// Esc that nothing used: not an edit box or the chat (they own it while they have the focus), not
					// a window or modal (closed above), not a key binding (r2ed_cancel_tool in the R2 editor, which
					// is why this is not a key binding of its own: it would replace that one), not Shift+Esc
					// (close_help). It opens the quit dialog.
					if (!actionRun && !hadModal && !hadCapturedKeyboard && downEvent->FirstTime
						&& downEvent->Key == KeyESCAPE
						&& (downEvent->Button & (shiftKeyButton | ctrlKeyButton | altKeyButton)) == 0)
					{
						openQuitDialog();
					}
				}
				// Event from the Keyboard (UP KEYS)
				else if(event == EventKeyUpId)
				{
					CEventKeyUp* upEvent=(CEventKeyUp*)&event;
					EditActions.keyReleased (*upEvent);
					Actions.keyReleased (*upEvent);
				}
			}
		}
		/* if handled, still post released key for the following bug:
				- I press 'Z' to go 'forward' before entering chat
				- I enter chat, keeping Z pressed
				- I release 'Z' in chat (thus handled by pIM->handleEvent())
				- the player continue running...
		*/
		else
		{
			// don't send keydown to action managers
			if(event==EventKeyUpId)
			{
				CEventKeyUp* upEvent=(CEventKeyUp*)&event;
				EditActions.keyReleased (*upEvent);
				Actions.keyReleased (*upEvent);
			}
		}
	}
	// **** Event Mouse of the system while a control tool drives the client and the window has no focus of its own (a
	// window on another desktop): dropped. The interface would take it at the pointer the tool left, as hasFocus()
	// counts the tool as the focus, and a wheel over the action bar turns its page.
	else if (!injected && !_Focus && ClientCtrl::isDriven()
	    && (event == EventMouseMoveId || event == EventMouseDownId || event == EventMouseUpId || event == EventMouseWheelId || event == EventMouseDblClkId))
	{
	}
	// **** Event Mouse
	else if(CWidgetManager::getInstance()->getPointer() && (hasFocus() || injected) /* && CWidgetManager::getInstance()->isMouseHandlingEnabled() */ &&
			( event == EventMouseMoveId ||
			  event == EventMouseDownId ||
			  event == EventMouseUpId ||
			  event == EventMouseWheelId ||
			  event == EventMouseDblClkId )
			)
	{


		CViewPointer &rIP = *static_cast<CViewPointer *>(CWidgetManager::getInstance()->getPointer());

		NLGUI::CEventDescriptorMouse eventDesc;

		sint32 x, y;
		rIP.getPointerDispPos(x, y);
		eventDesc.setX(x);
		eventDesc.setY(y);

		bool handled = false;

		// button down ?
		static volatile bool doTest = false;

		if (!doTest || (doTest && CWidgetManager::getInstance()->isMouseHandlingEnabled()))
		{
			if (event==EventMouseDownId)
			{
				if (_RecoverFocusLost)
				{
					handled |= updateMousePos((CEventMouse&)event); // must update mouse pos here,
																			 // because when app window focus is gained by a mouse click, this is
																			 // the only place where we can retrieve mouse pos before a mouse move
					_RecoverFocusLost = false;
				}
				if (!handled)
				{
					if (R2::getEditor().isInitialized()
					    && (R2::isEditionCurrent() || R2::getEditor().getCurrentTool()))
					{
						const NLMISC::CEventMouseDown *mouseDownEvent = static_cast<const NLMISC::CEventMouseDown *>(&event);
						if (mouseDownEvent->Button & NLMISC::leftButton)
						{
							eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouseleftdown);
							handled |= R2::getEditor().handleEvent(eventDesc);
						}
						if (mouseDownEvent->Button & NLMISC::rightButton)
						{
							eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouserightdown);
							handled |= R2::getEditor().handleEvent(eventDesc);
						}
					}
				}
				handled |= inputHandler.handleMouseButtonDownEvent( event );
			}
			// button up ?
			else if (event==EventMouseUpId)
			{
				handled |= inputHandler.handleMouseButtonUpEvent( event );
			}
			// db click ?
			else if (event == EventMouseDblClkId )
			{
				// TODO: yoyo make it work if needed (for now, seems preferable to manage in each ActionHandler)
				handled |= inputHandler.handleMouseDblClickEvent( event );
			}
			// mouse move?
			else if(event == EventMouseMoveId)
			{
				handled |= updateMousePos((CEventMouse&)event);
			}
			else if (event == EventMouseWheelId)
			{
				handled |= inputHandler.handleMouseWheelEvent( event );
			}
		}
		if (injected)
			ClientCtrl::inputHandled(event, handled);

		// if Event not handled, post to Action Manager
		if (!handled)
		{
			if (R2::getEditor().isInitialized()
			    && (R2::isEditionCurrent() || R2::getEditor().getCurrentTool()))
			{
				if (event == EventMouseDownId)
				{
					const NLMISC::CEventMouseDown *mouseDownEvent = static_cast<const NLMISC::CEventMouseDown *>(&event);
					if (mouseDownEvent->Button & NLMISC::leftButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouseleftdown);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
					if (mouseDownEvent->Button & NLMISC::rightButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouserightdown);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
				}
				else if (event == EventMouseUpId)
				{
					const NLMISC::CEventMouseUp *mouseUpEvent = static_cast<const NLMISC::CEventMouseUp *>(&event);
					if (mouseUpEvent->Button & NLMISC::leftButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouseleftup);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
					if (mouseUpEvent->Button & NLMISC::rightButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouserightup);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
				}
				else if (event == EventMouseDblClkId)
				{
					const NLMISC::CEventMouseDblClk *mouseDblClkEvent = static_cast<const NLMISC::CEventMouseDblClk *>(&event);
					if (mouseDblClkEvent->Button & NLMISC::leftButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouseleftdblclk);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
					if (mouseDblClkEvent->Button & NLMISC::rightButton)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mouserightdblclk);
						handled |= R2::getEditor().handleEvent(eventDesc);
					}
				}
				else
				{
					if (event == EventMouseWheelId)
					{
						const NLMISC::CEventMouseWheel *wheelEvent = static_cast<const NLMISC::CEventMouseWheel *>(&event);
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mousewheel);
						eventDesc.setWheel(wheelEvent->Direction ? 1 : -1);
						handled = R2::getEditor().handleEvent(eventDesc);
					}
					else if (event == EventMouseMoveId)
					{
						eventDesc.setEventTypeExtended(CEventDescriptorMouse::mousemove);
						handled = R2::getEditor().handleEvent(eventDesc);
					}
					else
					{
						nlwarning("R2 unknown mouse event '%s'", event.toString().c_str());
					}
				}
			}
			if (!handled)
			{
				// post to Action Manager
				FilteredEventServer.postEvent(event.clone());
			}
		}
	}
	// **** Others
	else
	{
		// a mouse event of a tool lands here when the interface has no pointer: it did not take it
		if (injected)
			ClientCtrl::inputHandled(event, false);
		FilteredEventServer.postEvent( event.clone() );
	}
}


// ***************************************************************************
bool		CInputHandlerManager::updateMousePos(NLMISC::CEventMouse &event)
{
	if (!IsMouseFreeLook())
		return inputHandler.handleMouseMoveEvent( event );

	return false;
}


// ***************************************************************************
void		CInputHandlerManager::CComboKey::init(const NLGUI::CEventDescriptorKey &rDK)
{
	Key= rDK.getKey();
	CtrlFlags= 0;
	if( rDK.getKeyCtrl() )
		CtrlFlags|= CtrlKey;
	if( rDK.getKeyShift() )
		CtrlFlags|= ShiftKey;
	if( rDK.getKeyAlt() )
		CtrlFlags|= AltKey;
}

// ***************************************************************************
bool		CInputHandlerManager::CComboKey::operator<(const CComboKey &c) const
{
	if(Key!=c.Key)
		return Key<c.Key;
	else
		return CtrlFlags<c.CtrlFlags;
}


// ***************************************************************************
// Tell if this very combo is the shortcut of an action that can run now
static bool isComboOfUsableAction(const CActionsManager &actionsManager, const CCombo &combo)
{
	const CActionsManager::TComboActionMap &comboActions = actionsManager.getComboActionMap();
	CActionsManager::TComboActionMap::const_iterator it = comboActions.find(combo);
	return it != comboActions.end() && actionsManager.isActionPresentInContext(it->second);
}

// ***************************************************************************
bool CInputHandlerManager::isComboKeyChat(const NLGUI::CEventDescriptorKey &edk) const
{
	CComboKey	ckey;
	ckey.init(edk);
	if (_ComboKeyChat.find(ckey) != _ComboKeyChat.end())
		return true;

	// AltGr types the third character of a key, and Windows reports AltGr as Ctrl+Alt. So with both pressed, a key
	// that types without them still types. Left to the actions, the key would make valid the actions bound to it
	// with fewer modifiers (CActionsManager::updateKeyButton): typing AltGr+S would walk the character backward.
	// A Ctrl+Alt combo that is itself the shortcut of a usable action stays a shortcut.
	const uint32 altGrFlags = CComboKey::CtrlKey | CComboKey::AltKey;
	if ((ckey.CtrlFlags & altGrFlags) == altGrFlags)
	{
		CComboKey typedKey = ckey;
		typedKey.CtrlFlags &= ~altGrFlags;
		if (_ComboKeyChat.find(typedKey) != _ComboKeyChat.end())
		{
			CCombo combo;
			combo.init(ckey.Key, (TKeyButton)(ctrlKeyButton | altKeyButton | ((ckey.CtrlFlags & CComboKey::ShiftKey) ? shiftKeyButton : noKeyButton)));
			return !isComboOfUsableAction(EditActions, combo) && !isComboOfUsableAction(Actions, combo);
		}
	}

	return false;
}


// ***************************************************************************
bool CInputHandlerManager::readInputConfigFile(const std::string & fileName)
{
	// parse the XML input config file to build the events to actions map
	CIXml read;
	CIFile file;
	xmlNodePtr root;
	if (!file.open(fileName))
	{
		nlinfo(" could not open file %s",fileName.c_str());
	}
	try
	{
		read.init (file);
		root = read.getRootNode();

	}
	catch (const Exception &e)
	{
		// Output error
		root = nullptr;
		nlwarning ("CFormLoader: Error while loading the xml input file : %s", e.what());
	}
	if (!root)
	{
		nlinfo ("no root element in xml file %s",fileName.c_str());
		return false;
	}
	//the root node name should be input_config
	if (strcmp( (char*)root->name,"input_config") )
	{
		nlinfo("in a xml input config, the root node must be <input_config>");
		return false;
	}

	//get all system nodes
	xmlNodePtr cur = root->xmlChildrenNode;
	while (cur)
	{
		// Read all combo_key_chat setup.
		if ( !strcmp((char*)cur->name,"combo_key_chat") )
			parseComboKeyChat(cur);

		cur= cur->next;
	}

	return true;
}


// ***************************************************************************
bool CInputHandlerManager::hasFocus() const
{
	return _Focus || ClientCtrl::isDriven();
}

// ***************************************************************************
void	CInputHandlerManager::pumpEvents()
{
	H_AUTO_USE ( RZ_Client_Pump_Events )

	nlassert(_EventServer);

	// the input of a control tool (--ctrl-listen) is posted at a pump the interface handles, in the order it came, and
	// never in pumpEventsNoIM, so a loading screen does not take it
	if (ClientCtrl::isActive())
	{
		std::vector<NLMISC::CEvent *> injected;
		ClientCtrl::takeInput(injected);
		for (uint i = 0; i < injected.size(); ++i)
		{
			m_Injected.insert(injected[i]);
			_EventServer->postEvent(injected[i]);
		}
	}

	// pump the src EventServer
	_EventServer->pump(true);
	m_Injected.clear();

	// pump the filtered ones
	FilteredEventServer.pump();

	// the calls of a control tool (--ctrl-listen), after the pump: never from inside a listener,
	// since the event server asserts on a pump within a pump
	ClientCtrl::update(true);
}


// ***************************************************************************
void	CInputHandlerManager::pumpEventsNoIM()
{
	nlassert(_EventServer);

	// the input of a control tool was meant for the interface, which this pump skips: what waits is dropped, apart from
	// its releases, and its calls fail
	if (ClientCtrl::isActive())
		ClientCtrl::dropInputForLoading();

	// Set Mode to skip InterfaceManager Handling
	_SkipInterfaceManager= true;

	// pump the src EventServer
	_EventServer->pump(true);

	// pump the filtered ones
	FilteredEventServer.pump(true);

	// reset
	_SkipInterfaceManager= false;

	// the calls of a control tool (--ctrl-listen); a loading screen has no interface to act on
	ClientCtrl::update(false);
}


// ***************************************************************************
void	CInputHandlerManager::resetPos (sint x, sint y)
{
	_MouseLastX = x;
	_MouseX = x;
	_MouseY = y;
	_MouseLastY = y;

}


// ***************************************************************************
void CInputHandlerManager::parseComboKeyChat(xmlNodePtr cur)
{
	xmlNodePtr keySon = cur->xmlChildrenNode;
	while (keySon)
	{
		// check its a key
		if ( strcmp((char*)keySon->name,"key") )
		{
			keySon= keySon->next;
			continue;
		}

		vector<CComboKey> v;
		parseKey(keySon, v);

		for (uint i = 0; i < v.size(); ++i)
			_ComboKeyChat.insert(v[i]);

		// next
		keySon= keySon->next;
	}
}


// ***************************************************************************
void CInputHandlerManager::parseKey(xmlNodePtr cur, std::vector<CComboKey> &out)
{
	// read it
	CXMLAutoPtr prop;
	string	keyStr;
	string	flagStr;

	// read id
	prop= (char*) xmlGetProp( cur, (xmlChar*) "id" );
	if(prop)
		keyStr= (const char*)prop;

	// read flags
	prop= (char*) xmlGetProp( cur, (xmlChar*) "mod" );
	if(prop)
		flagStr= (const char*)prop;


	// Build the Key
	CComboKey	comboKey;
	// If an hexa code, translate
	if( keyStr.find("0x")!=string::npos )
	{
		sint	value;
		sscanf(keyStr.c_str(), "%x", &value);
		comboKey.Key= (TKey)value;
	}
	// else translate from enum
	else
	{
		comboKey.Key= CEventKey::getKeyFromString(keyStr);
	}

	// If valid key
	if(comboKey.Key==NLMISC::KeyCount)
	{
		nlwarning("Unknown Key Id in xml input file: %s", keyStr.c_str());
	}
	else
	{
		// Test All flags if match flagStr
		for(uint i=0;i<8;i++)
		{
			comboKey.CtrlFlags= i;

			// Test if Control match
			if(comboKey.CtrlFlags & CComboKey::CtrlKey)
			{
				// If don't find c or C, abort
				if( flagStr.find('c')== string::npos && flagStr.find('C')== string::npos )
					continue;
			}
			else
			{
				// if find 'c', then abort
				if( flagStr.find('c')!= string::npos )
					continue;
			}

			// Test if Shift match
			if(comboKey.CtrlFlags & CComboKey::ShiftKey)
			{
				// If don't find s or S, abort
				if( flagStr.find('s')== string::npos && flagStr.find('S')== string::npos )
					continue;
			}
			else
			{
				// if find 's', then abort
				if( flagStr.find('s')!= string::npos )
					continue;
			}

			// Test if Alt match
			if(comboKey.CtrlFlags & CComboKey::AltKey)
			{
				// If don't find a or A, abort
				if( flagStr.find('a')== string::npos && flagStr.find('A')== string::npos )
					continue;
			}
			else
			{
				// if find 'a', then abort
				if( flagStr.find('a')!= string::npos )
					continue;
			}

			// If pass, Insert this combo
			out.push_back(comboKey);
		}
	}
}

