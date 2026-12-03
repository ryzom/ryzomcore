// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2021  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013-2014  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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


#include "stdpch.h"
#include "nel/gui/group_editbox.h"
#include "nel/misc/command.h"
#include "nel/misc/utf_string_view.h"
#include "nel/gui/view_text.h"
#include "nel/misc/xml_auto_ptr.h"
#include "nel/gui/interface_options.h"
#include "nel/gui/ctrl_draggable.h"
#include "nel/gui/group_container_base.h"
#include "nel/gui/lua_ihm.h"
#include "nel/gui/widget_manager.h"
#include "nel/gui/view_renderer.h"
#include "nel/gui/db_manager.h"
#include "nel/gui/interface_factory.h"
#include "nel/gui/action_handler.h"

using namespace std;
using namespace NLMISC;
using namespace NL3D;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NLGUI
{


	/////////////
	// STATICS //
	/////////////

	sint32         CGroupEditBox::_SelectCursorPos = 0;
	CGroupEditBox *CGroupEditBox::_MenuFather = nullptr;
	CGroupEditBox::IComboKeyHandler* CGroupEditBox::comboKeyHandler = nullptr;

	// The OS clipboard contains only text; keep its tags locally.
	struct CTextClipboard
	{
		::u32string Text;
		std::vector<CGroupEditBox::CTextTag> TextTags;
	};
	static CTextClipboard TextClipboard;

	// For now, just trim unsupported codepoints to make emoji fallback to text form
	static u32char supportedCodepoint(u32char c)
	{
		if (c >= 0xFE00 && c < 0xFE10)
			return 0; // Variation Selectors, unsupported
		else if (c >= 0xE0100 && c < 0xE01F0)
			return 0; // Variation Selectors Supplement, unsupported
		else if (c >= 0x200B && c < 0x2010)
			return 0; // ZERO WIDTH JOINER, etcetera, unsupported
		else if (c >= 0x2028 && c < 0x202F)
			return 0; // PARAGRAPH SEPARATOR, etcetera, unsupported
		else if (c >= 0x2060 && c < 0x2070)
			return 0; // WORD JOINER, etcetera, unsupported
		else if (c == 0xFEFF)
			return 0; // BOM, unsupported
		else if ((c & 0xFC00) == 0xD800)
			return 0xFFFD; // UTF-16 surrogate, unmatched pair, invalid, set to replacement character
		else if ((c & 0xFC00) == 0xDC00)
			return 0xFFFD; // UTF-16 surrogate, unmatched pair, invalid, set to replacement character
		return c;
	}

	// For now, just trim unsupported codepoints to make emoji fallback to text form
	static ::u32string trimUnsupported(const ::u32string str)
	{
		::u32string res;
		res.reserve(str.size());
		for (::u32string::const_iterator it(str.begin()), end(str.end()); it != end; ++it)
		{
			u32char c = supportedCodepoint(*it);
			if (c) // This also trims NUL
				res.push_back(c);
		}
		return res;
	}

	static void appendEscapedTaggedText(::u32string &dest, const ::u32string &src,
		const ::u32string &colorTag)
	{
		for (::u32string::const_iterator it = src.begin(); it != src.end(); ++it)
		{
			dest += *it;
			if (*it == '@')
				dest += colorTag;
		}
	}

	static ::u32string toColorTag(NLMISC::CRGBA color)
	{
		static const char ConvTable[] = "0123456789ABCDEF";
		return CUtfStringView(NLMISC::toString("@{%c%c%c%c}",
			ConvTable[color.R >> 4], ConvTable[color.G >> 4],
			ConvTable[color.B >> 4], ConvTable[color.A >> 4])).toUtf32();
	}

	static bool isTextTagReplaced(const CGroupEditBox::CTextTag &tag, uint32 start, uint32 length)
	{
		const uint32 tagEnd = tag.Start + tag.Length;
		if (length == 0)
			return start > tag.Start && start < tagEnd;
		return start < tagEnd && start + length > tag.Start;
	}

	// ----------------------------------------------------------------------------
	NLMISC_REGISTER_OBJECT(CViewBase, CGroupEditBox, std::string, "edit_box");

	CGroupEditBox::CGroupEditBox(const TCtorParam &param) :
									CGroupEditBoxBase(param),
									_BlinkTime(0.f),
									_CursorPos(0),
									_MaxNumChar(std::numeric_limits<uint32>::max()),
									_MaxNumBytes(0),
									_MaxNumReturn(std::numeric_limits<uint32>::max()),
									_MaxFloatPrec(20),
									_MaxCharsSize(32768),
									_FirstVisibleChar(0),
									_LastVisibleChar(0),
									_SelectingText(false),
									_ViewText(nullptr)
        ,
									_HadTextTags(false),
									_InputRevision(0),
									_MaxHistoric(0),
									_CurrentHistoricIndex(-1),
									_PrevNumLine(1),
									_EntryType(Text),
									_Setupped(false),
									_BypassNextKey(false),
									_BlinkState(false),
									_CursorAtPreviousLineEnd(false),
									_LooseFocusOnEnter(true),
									_ResetFocusOnHide(false),
									_BackupFatherContainerPos(false),
									_WantReturn(false),
									_ClearOnEscape(false),
									_Savable(true),
									_DefaultInputString(false),
									_Frozen(false),
									_CanRedo(false),
									_CanUndo(false),
									_CursorTexID(-1),
									_CursorWidth(0),
									_IntegerMinValue(INT_MIN),
									_IntegerMaxValue(INT_MAX),
									_PositiveIntegerMinValue(0),
									_PositiveIntegerMaxValue(UINT_MAX),
									_ViewTextDeltaX(0)

	{
		_Prompt = ::u32string(1, (u32char)'>');
		_BackSelectColor= CRGBA::White;
		_TextSelectColor= CRGBA::Black;
	}

	// ----------------------------------------------------------------------------
	CGroupEditBox::~CGroupEditBox()
	{
		if (this == _CurrSelection) _CurrSelection = nullptr;
		if (CWidgetManager::getInstance()->getCaptureKeyboard() == this || CWidgetManager::getInstance()->getOldCaptureKeyboard() == this)
		{
			CWidgetManager::getInstance()->resetCaptureKeyboard();
		}
	}

	std::string CGroupEditBox::getProperty( const std::string &name ) const
	{
		if( name == "onchange" )
		{
			return _AHOnChange;
		}
		else
		if( name == "onchange_params" )
		{
			return _ParamsOnChange;
		}
		else
		if( name == "on_focus_lost" )
		{
			return _AHOnFocusLost;
		}
		else
		if( name == "on_focus_lost_params" )
		{
			return _AHOnFocusLostParams;
		}
		else
		if( name == "on_focus" )
		{
			return _AHOnFocus;
		}
		else
		if( name == "on_focus_params" )
		{
			return _AHOnFocusParams;
		}
		else
		if( name == "max_num_chars" )
		{
			return toString( _MaxNumChar );
		}
		else
		if( name == "max_num_bytes" )
		{
			return toString( _MaxNumBytes );
		}
		else
		if( name == "max_num_return" )
		{
			return toString( _MaxNumReturn );
		}
		else
		if( name == "max_chars_size" )
		{
			return toString( _MaxCharsSize );
		}
		else
		if( name == "enter_loose_focus" )
		{
			return toString( _LooseFocusOnEnter );
		}
		else
		if( name == "enter_recover_focus" )
		{
			return toString( _RecoverFocusOnEnter );
		}
		else
		if( name == "prompt" )
		{
			return CUtfStringView(_Prompt).toUtf8();
		}
		else
		if( name == "enter_type" )
		{
			switch( _EntryType )
			{
			case Integer:
				return "integer";
				break;

			case PositiveInteger:
				return "positive_integer";
				break;

			case Float:
				return "float";
				break;

			case PositiveFloat:
				return "positive_float";
				break;

			case Alpha:
				return "alpha";
				break;

			case AlphaNum:
				return "alpha_num";
				break;

			case AlphaNumSpace:
				return "alpha_num_space";
				break;

			case Password:
				return "password";
				break;

			case Filename:
				return "filename";
				break;

			case PlayerName:
				return "playername";
				break;

			default:
				break;
			}
			
			return "text";
		}
		else
		if( name == "menu_r" )
		{
			return _ListMenuRight;
		}
		else
		if( name == "max_historic" )
		{
			return toString( _MaxHistoric );
		}
		else
		if( name == "backup_father_container_pos" )
		{
			return toString( _BackupFatherContainerPos );
		}
		else
		if( name == "want_return" )
		{
			return toString( _WantReturn );
		}
		else
		if( name == "clear_on_escape" )
		{
			return toString( _ClearOnEscape );
		}
		else
		if( name == "savable" )
		{
			return toString( _Savable );
		}
		else
		if( name == "max_float_prec" )
		{
			return toString( _MaxFloatPrec );
		}
		else
		if( name == "negative_filter" )
		{
			std::string s;
			s.reserve( _NegativeFilter.size() );

			std::vector< u32char >::const_iterator itr;
			for (itr = _NegativeFilter.begin(); itr != _NegativeFilter.end(); ++itr)
				CUtfStringView::append(s, *itr);
			
			return s;
		}
		else
			return CInterfaceGroup::getProperty( name );
	}

	void CGroupEditBox::setProperty( const std::string &name, const std::string &value )
	{
		if( name == "onchange" )
		{
			_AHOnChange = value;
			return;
		}
		else
		if( name == "onchange_params" )
		{
			_ParamsOnChange = value;
			return;
		}
		else
		if( name == "on_focus_lost" )
		{
			_AHOnFocusLost = value;
			return;
		}
		else
		if( name == "on_focus_lost_params" )
		{
			_AHOnFocusLostParams = value;
			return;
		}
		else
		if( name == "on_focus" )
		{
			_AHOnFocus = value;
			return;
		}
		else
		if( name == "on_focus_params" )
		{
			_AHOnFocusParams = value;
			return;
		}
		else
		if( name == "max_num_chars" )
		{
			uint32 i;
			if( fromString( value, i ) )
				_MaxNumChar = i;
			return;
		}
		else
		if( name == "max_num_bytes" )
		{
			uint32 i;
			if( fromString( value, i ) )
				_MaxNumBytes = i;
			return;
		}
		else
		if( name == "max_num_return" )
		{
			uint32 i;
			if( fromString( value, i ) )
				_MaxNumReturn = i;
			return;
		}
		else
		if( name == "max_chars_size" )
		{
			sint32 i;
			if( fromString( value, i ) )
				_MaxCharsSize = i;
			return;
		}
		else
		if( name == "enter_loose_focus" )
		{
			bool b;
			if( fromString( value, b ) )
				_LooseFocusOnEnter = b;
			return;
		}
		else
		if( name == "enter_recover_focus" )
		{
			bool b;
			if( fromString( value, b ) )
				_RecoverFocusOnEnter = b;
			return;
		}
		else
		if( name == "prompt" )
		{
			_Prompt = CUtfStringView(value).toUtf32();
			return;
		}
		else
		if( name == "enter_type" )
		{
			if( value == "integer" )
				_EntryType = Integer;
			else
			if( value == "positive_integer" )
				_EntryType = PositiveInteger;
			else
			if( value == "float" )
				_EntryType = Float;
			else
			if( value == "positive_float" )
				_EntryType = PositiveFloat;
			else
			if( value == "alpha" )
				_EntryType = Alpha;
			else
			if( value == "alpha_num" )
				_EntryType = AlphaNum;
			else
			if( value == "alpha_num_space" )
				_EntryType = AlphaNumSpace;
			else
			if( value == "password" )
				_EntryType = Password;
			else
			if( value == "filename" )
				_EntryType = Filename;
			else
			if( value == "playername" )
				_EntryType = PlayerName;

			return;
		}
		else
		if( name == "menu_r" )
		{
			_ListMenuRight = value;
			return;
		}
		else
		if( name == "max_historic" )
		{
			uint32 i;
			if( fromString( value, i ) )
				_MaxHistoric = i;
			return;
		}
		else
		if( name == "backup_father_container_pos" )
		{
			bool b;
			if( fromString( value, b ) )
				_BackupFatherContainerPos = b;
			return;
		}
		else
		if( name == "want_return" )
		{
			bool b;
			if( fromString( value, b ) )
				_WantReturn = b;
			return;
		}
		else
		if( name == "clear_on_escape" )
		{
			bool b;
			if( fromString( value, b ) )
				_ClearOnEscape = b;
			return;
		}
		else
		if( name == "savable" )
		{
			bool b;
			if( fromString( value, b ) )
				_Savable = b;
			return;
		}
		else
		if( name == "max_float_prec" )
		{
			uint32 i;
			if( fromString( value, i ) )
				_MaxFloatPrec = i;
			return;
		}
		else
		if( name == "negative_filter" )
		{
			_NegativeFilter.clear();
			::u32string::size_type i;
			::u32string ustr = CUtfStringView(value).toUtf32();
			for( i = 0; i < ustr.size(); i++ )
				_NegativeFilter.push_back(ustr[i]);
		}
		else
			CInterfaceGroup::setProperty( name, value );
	}

	xmlNodePtr CGroupEditBox::serialize( xmlNodePtr parentNode, const char *type ) const
	{
		xmlNodePtr node = CInterfaceGroup::serialize( parentNode, type );
		if( node == nullptr)
			return nullptr;

		xmlSetProp( node, BAD_CAST "type", BAD_CAST "edit_box" );
		xmlSetProp( node, BAD_CAST "onchange", BAD_CAST _AHOnChange.c_str() );
		xmlSetProp( node, BAD_CAST "onchange_params", BAD_CAST _ParamsOnChange.c_str() );
		xmlSetProp( node, BAD_CAST "on_focus_lost", BAD_CAST _AHOnFocusLost.c_str() );
		xmlSetProp( node, BAD_CAST "on_focus_lost_params", BAD_CAST _AHOnFocusLostParams.c_str() );
		xmlSetProp( node, BAD_CAST "on_focus", BAD_CAST _AHOnFocus.c_str() );
		xmlSetProp( node, BAD_CAST "on_focus_params", BAD_CAST _AHOnFocusParams.c_str() );
		xmlSetProp( node, BAD_CAST "max_num_chars", BAD_CAST toString( _MaxNumChar ).c_str() );
		xmlSetProp( node, BAD_CAST "max_num_bytes", BAD_CAST toString( _MaxNumBytes ).c_str() );
		xmlSetProp( node, BAD_CAST "max_num_return", BAD_CAST toString( _MaxNumReturn ).c_str() );
		xmlSetProp( node, BAD_CAST "max_chars_size", BAD_CAST toString( _MaxCharsSize ).c_str() );
		xmlSetProp( node, BAD_CAST "enter_loose_focus", BAD_CAST toString( _LooseFocusOnEnter ).c_str() );
		xmlSetProp( node, BAD_CAST "enter_recover_focus", BAD_CAST toString( _RecoverFocusOnEnter ).c_str() );
		xmlSetProp( node, BAD_CAST "prompt", BAD_CAST CUtfStringView(_Prompt).toUtf8().c_str() );

		std::string e;
		switch( _EntryType )
		{
		case Integer:
			e = "integer";
			break;

		case PositiveInteger:
			e = "positive_integer";
			break;

		case Float:
			e = "float";
			break;

		case PositiveFloat:
			e = "positive_float";
			break;

		case Alpha:
			e = "alpha";
			break;

		case AlphaNum:
			e = "alpha_num";
			break;

		case AlphaNumSpace:
			e = "alpha_num_space";
			break;

		case Password:
			e = "password";
			break;

		case Filename:
			e = "filename";
			break;

		case PlayerName:
			e = "playername";
			break;

		default:
			break;
		}

		xmlSetProp( node, BAD_CAST "enter_type", BAD_CAST e.c_str() );
		xmlSetProp( node, BAD_CAST "menu_r", BAD_CAST _ListMenuRight.c_str() );
		xmlSetProp( node, BAD_CAST "max_historic", BAD_CAST toString( _MaxHistoric ).c_str() );
		xmlSetProp( node, BAD_CAST "backup_father_container_pos",
			BAD_CAST toString( _BackupFatherContainerPos ).c_str() );
		xmlSetProp( node, BAD_CAST "want_return", BAD_CAST toString( _WantReturn ).c_str() );
		xmlSetProp( node, BAD_CAST "clear_on_escape", BAD_CAST toString( _ClearOnEscape ).c_str() );
		xmlSetProp( node, BAD_CAST "savable", BAD_CAST toString( _Savable ).c_str() );
		xmlSetProp( node, BAD_CAST "max_float_prec", BAD_CAST toString( _MaxFloatPrec ).c_str() );

		std::string s;
		s.reserve( _NegativeFilter.size() );

		std::vector< u32char >::const_iterator itr;
		for( itr = _NegativeFilter.begin(); itr != _NegativeFilter.end(); ++itr )
			CUtfStringView::append(s, *itr);

		xmlSetProp( node, BAD_CAST "negative_filter", BAD_CAST s.c_str() );

		return node;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::parse(xmlNodePtr cur, CInterfaceGroup * parentGroup)
	{
		if(!CInterfaceGroup::parse(cur, parentGroup))
			return false;
		CXMLAutoPtr prop;

		if (! CInterfaceGroup::parse(cur,parentGroup) )
		{
			string tmp = "cannot parse view:"+getId()+", parent:"+parentGroup->getId();
			nlinfo("%s", tmp.c_str());
			return false;
		}

		// NB: use InterfaceGroup "OnEnter" data. Different script params for an historic reason
		CAHManager::getInstance()->parseAH(cur, "onenter", "params", _AHOnEnter, _AHOnEnterParams);

		if( editorMode )
		{
			prop = (char*) xmlGetProp( cur, BAD_CAST "onenter" );
			if (prop)
				mapAHString( "onenter", std::string( (const char*)prop ) );
		}

		prop = (char*) xmlGetProp( cur, (xmlChar*)"onchange" );
		if (prop) _AHOnChange = (const char *) prop;
		prop = (char*) xmlGetProp( cur, (xmlChar*)"onchange_params" );
		if (prop) _ParamsOnChange = (const char *) prop;

		prop = (char*) xmlGetProp( cur, (xmlChar*)"on_focus_lost" );
		if (prop) _AHOnFocusLost = (const char *) prop;
		prop = (char*) xmlGetProp( cur, (xmlChar*)"on_focus_lost_params" );
		if (prop) _AHOnFocusLostParams = (const char *) prop;

		prop = (char*) xmlGetProp( cur, (xmlChar*)"on_focus" );
		if (prop) _AHOnFocus = (const char *) prop;
		prop = (char*) xmlGetProp( cur, (xmlChar*)"on_focus_params" );
		if (prop) _AHOnFocusParams = (const char *) prop;

		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_num_chars" );
		if (prop) fromString((const char*)prop, _MaxNumChar);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_num_bytes" );
		if (prop) fromString((const char*)prop, _MaxNumBytes);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_num_return" );
		if (prop) fromString((const char*)prop, _MaxNumReturn);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_chars_size" );
		if (prop) fromString((const char*)prop, _MaxCharsSize);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"enter_loose_focus" );
		if (prop) _LooseFocusOnEnter = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"enter_recover_focus" );
		if (prop) _RecoverFocusOnEnter = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"reset_focus_on_hide" );
		if (prop) _ResetFocusOnHide = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"prompt" );
		if (prop) _Prompt = CUtfStringView((const char*)prop).toUtf32();

		prop = (char*) xmlGetProp( cur, (xmlChar*)"entry_type" );
		_EntryType = Text;
		if (prop)
		{
			if (stricmp(prop, "text") == 0) _EntryType = Text;
			else if (stricmp(prop, "integer") == 0) _EntryType = Integer;
			else if (stricmp(prop, "positive_integer") == 0) _EntryType = PositiveInteger;
			else if (stricmp(prop, "float") == 0) _EntryType = Float;
			else if (stricmp(prop, "positive_float") == 0) _EntryType = PositiveFloat;
			else if (stricmp(prop, "alpha") == 0) _EntryType = Alpha;
			else if (stricmp(prop, "alpha_num") == 0) _EntryType = AlphaNum;
			else if (stricmp(prop, "alpha_num_space") == 0) _EntryType = AlphaNumSpace;
			else if (stricmp(prop, "password") == 0) _EntryType = Password;
			else if (stricmp(prop, "filename") == 0) _EntryType = Filename;
			else if (stricmp(prop, "playername") == 0) _EntryType = PlayerName;
			else
				nlwarning("<CGroupEditBox::parse> Unknown entry type %s", (const char *) prop);
		}

		prop = (char*) xmlGetProp( cur, (xmlChar*)"menu_r" );
		if (prop) _ListMenuRight = toLowerAscii((const char *) prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_historic" );
		if (prop) fromString((const char*)prop, _MaxHistoric);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"backup_father_container_pos" );
		if (prop) _BackupFatherContainerPos = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"want_return" );
		if (prop) _WantReturn = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"clear_on_escape" );
		if (prop) _ClearOnEscape = convertBool(prop);

		prop = (char*) xmlGetProp( cur, (xmlChar*)"savable" );
		if (prop) _Savable = convertBool(prop);

		// For float conversion only
		prop = (char*) xmlGetProp( cur, (xmlChar*)"max_float_prec" );
		if (prop)
		{
			fromString((const char*)prop, _MaxFloatPrec);
			_MaxFloatPrec = min((uint32)20, _MaxFloatPrec);
		}

		// negative characters filter
		prop = (char*) xmlGetProp( cur, (xmlChar*)"negative_filter" );
		if (prop)
		{
			_NegativeFilter.clear();
			::u32string::size_type i;
			::u32string ustr = CUtfStringView(prop).toUtf32();
			for( i = 0; i < ustr.size(); i++ )
				_NegativeFilter.push_back(ustr[i]);
		}

		return true;
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::draw ()
	{
		//
		CViewRenderer &rVR = *CViewRenderer::getInstance();
		//
		/*CRGBA col;
		col.modulateFromColor(CRGBA(64,64,64,255), pIM->getGlobalColorForContent());
		rVR.drawRotFlipBitmap (_RenderLayer, _XReal, _YReal, _WReal, _HReal, 0, false, rVR.getBlankTextureId(), col );
		*/

		// Frozen? display text in "grayed"
		CRGBA	bkupTextColor;
		if(_Frozen && _ViewText)
		{
			bkupTextColor= _ViewText->getColor();
			CRGBA	grayed= bkupTextColor;
			grayed.A>>=2;
			_ViewText->setColor(grayed);
		}

		// draw the group and thus the text
		CInterfaceGroup::draw();

		// restore the text color if changed
		if(_Frozen && _ViewText)
			_ViewText->setColor(bkupTextColor);

		// no text setuped? abort
		if (!_ViewText) return;

		// Display the selection if needed
		if (_CurrSelection == this && _SelectCursorPos!=_CursorPos)
		{
			// flush so that selection quad is covering text
			rVR.flush();

			sint32	blankTextId= rVR.getBlankTextureId();
			CRGBA	col= _BackSelectColor;
			col.A= CWidgetManager::getInstance()->getGlobalColorForContent().A;
			sint32	minPos= min(_CursorPos, _SelectCursorPos) + (sint32)_Prompt.length();
			sint32	maxPos= max(_CursorPos, _SelectCursorPos) + (sint32)_Prompt.length();

			// get its position on screen
			float cxMinPos, cyMinPos;
			float cxMaxPos, cyMaxPos;
			float height;
			_ViewText->getCharacterPositionFromIndex(minPos, false, cxMinPos, cyMinPos, height);
			_ViewText->getCharacterPositionFromIndex(maxPos, false, cxMaxPos, cyMaxPos, height);

			// Multiline selection if cy different!
			if(cyMinPos!=cyMaxPos)
			{
				nlassert(cyMaxPos<cyMinPos);
				// draw the 1st quad from the first line from min pos to end of line
				rVR.drawRotFlipBitmap(_RenderLayer, _ViewText->getXReal() + cxMinPos, _ViewText->getYReal() + cyMinPos, _ViewText->getW()-cxMinPos, height, 0, 0, blankTextId, col);

				// Draw One quad for all lines into the big selection (if any)
				sint32	cyBigQuad= cyMaxPos+height;
				if(cyBigQuad<cyMinPos)
				{
					rVR.drawRotFlipBitmap(_RenderLayer, _ViewText->getXReal(), _ViewText->getYReal() + cyBigQuad, _ViewText->getW(), cyMinPos-cyBigQuad, 0, 0, blankTextId, col);
				}

				// draw the 3rd quad from the last line from start of line to max pos
				rVR.drawRotFlipBitmap(_RenderLayer, _ViewText->getXReal(), _ViewText->getYReal() + cyMaxPos, cxMaxPos, height, 0, 0, blankTextId, col);
			}
			else
			{
				rVR.drawRotFlipBitmap(_RenderLayer, _ViewText->getXReal() + cxMinPos, _ViewText->getYReal() + cyMinPos, cxMaxPos-cxMinPos, height, 0, 0, blankTextId, col);
			}

			// Draw The Selection String in black
			CRGBA	bkup= _ViewText->getColor();
			_ViewText->setColor(_TextSelectColor);
			_ViewText->enableStringSelection(minPos, maxPos);
			// redraw just this string,clipped by the group
			CInterfaceGroup::drawElement(_ViewText);
			// bkup
			_ViewText->setColor(bkup);
			_ViewText->disableStringSelection();
		}

		// Display the cursor if needed
		if (CWidgetManager::getInstance()->getCaptureKeyboard () == this)
		{
			const CWidgetManager::SInterfaceTimes &times = CWidgetManager::getInstance()->getInterfaceTimes();

			_BlinkTime += ( static_cast< float >( times.frameDiffMs ) / 1000.0f );
			if (_BlinkTime > 0.25f)
			{
				_BlinkTime = fmodf(_BlinkTime, 0.25f);
				_BlinkState = !_BlinkState;
			}
			if (_BlinkState) // is the cursor shown ?
			{
				// get its position on screen
				float cx, cy;
				float height;
				_ViewText->getCharacterPositionFromIndex(_CursorPos + (sint)_Prompt.length(), _CursorAtPreviousLineEnd, cx, cy, height);
				// display the cursor
				// get the texture for the cursor
				if (_CursorTexID == -1)
				{
					_CursorTexID = rVR.getTextureIdFromName("text_cursor.tga");
					sint32 dummyCursorHeight;
					rVR.getTextureSizeFromId(_CursorTexID, _CursorWidth, dummyCursorHeight);
				}
				// draw in a layer after to be on TOP of the text
				sint32 cursorx = std::max((sint) 0, (sint)(cx - (_CursorWidth >> 1)));
				rVR.drawRotFlipBitmap(_RenderLayer+1, _ViewText->getXReal() + cursorx, _ViewText->getYReal() + cy, 3, height, 0, 0, _CursorTexID);
			}
		}
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::copyToClipboard(const ::u32string &text, const std::vector<CTextTag> &textTags)
	{
		size_t previousEnd = 0;
		for (std::vector<CTextTag>::const_iterator it = textTags.begin(); it != textTags.end(); ++it)
		{
			if (it->Length == 0 || it->Start < previousEnd || it->Start > text.size() ||
				it->Length > text.size() - it->Start)
				return false;
			previousEnd = it->Start + it->Length;
		}

		if (!CViewRenderer::getInstance()->getDriver()->copyTextToClipboard(CUtfStringView(text).toUtf8()))
			return false;
		TextClipboard.Text = text;
		TextClipboard.TextTags = textTags;
		return true;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::copy()
	{
		if (_CurrSelection != this)
		{
			nlwarning("Selection can only be on focus");
			return false;
		}
		stopParentBlink();

		const uint32 minPos = (uint32)min(_CursorPos, _SelectCursorPos);
		const uint32 maxPos = (uint32)max(_CursorPos, _SelectCursorPos);
		std::vector<CTextTag> textTags;
		for (std::vector<CTextTag>::const_iterator it = _TextTags.begin(); it != _TextTags.end(); ++it)
		{
			if (it->Start >= minPos && it->Start <= maxPos && it->Length <= maxPos - it->Start)
			{
				CTextTag tag = *it;
				tag.Start -= minPos;
				textTags.push_back(tag);
			}
		}
		if (copyToClipboard(CUtfStringView(getSelection()).toUtf32(), textTags))
		{
			nlinfo ("Chat input was copied in the clipboard");
			return true;
		}
		return false;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::paste(uint32 maxTextTags)
	{
		string sString;

		if (CViewRenderer::getInstance()->getDriver()->pasteTextFromClipboard(sString))
		{
			const ::u32string text = CUtfStringView(sString).toUtf32();
			const std::vector<CTextTag> *textTags = nullptr;
			// Keep tags only when the pasted text exactly matches the copied text.
			if (text == TextClipboard.Text)
				textTags = &TextClipboard.TextTags;
			else
			{
				TextClipboard.Text.clear();
				TextClipboard.TextTags.clear();
			}
			return appendStringFromClipboard(sString, textTags, maxTextTags);
		}
		return true;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::appendStringFromClipboard(const std::string &str,
		const std::vector<CTextTag> *textTags, uint32 maxTextTags)
	{
		stopParentBlink();
		makeTopWindow();

		if (_CurrSelection != nullptr && _CurrSelection != this)
			nlwarning("Selection can only be on focus");
		const sint32 insertionStart = _CurrSelection == this ?
			min(_CursorPos, _SelectCursorPos) : _CursorPos;
		const sint32 insertionEnd = _CurrSelection == this ?
			max(_CursorPos, _SelectCursorPos) : _CursorPos;
		const bool tagged = maxTextTags && textTags && !textTags->empty();
		if (tagged)
		{
			size_t tagCount = textTags->size();
			for (std::vector<CTextTag>::const_iterator it = _TextTags.begin(); it != _TextTags.end(); ++it)
			{
				if (!isTextTagReplaced(*it, (uint32)insertionStart, (uint32)(insertionEnd - insertionStart)))
					++tagCount;
			}
			if (tagCount > maxTextTags)
				return false;
		}
		if (!writeString(str, true, false, !tagged))
			return false;
		_CurrSelection = nullptr;
		_SelectCursorPos = _CursorPos;

		if (tagged)
		{
			_HadTextTags = true;
			std::vector<CTextTag> insertedTags = *textTags;
			for (std::vector<CTextTag>::iterator it = insertedTags.begin(); it != insertedTags.end(); ++it)
				it->Start += insertionStart;
			std::vector<CTextTag>::iterator position = _TextTags.begin();
			while (position != _TextTags.end() && position->Start < insertedTags[0].Start)
				++position;
			_TextTags.insert(position, insertedTags.begin(), insertedTags.end());
			setupDisplayText();
			invalidateCoords();
		}
		nlinfo ("Chat input was pasted from the clipboard");

		triggerOnChangeAH();

		_CursorAtPreviousLineEnd = false;
		return true;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::writeString(const std::string &str16, bool replace, bool atEnd, bool allowPartial)
	{
		// For now, just trim unsupported codepoints to make emoji fallback to text form
		::u32string str = trimUnsupported(CUtfStringView(str16).toUtf32());
		sint length = (sint)str.length();

		::u32string toAppend;
		// filter character depending on the entry type
		switch (_EntryType)
		{
			case Text:
			case Password:
			{
				if (_NegativeFilter.empty())
				{
					toAppend = str;
				}
				else
				{
					for (sint k = 0; k < length; ++k)
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
				// remove '\r' characters
				toAppend.erase(std::remove(toAppend.begin(), toAppend.end(), (u32char) '\r'), toAppend.end());

			}
			break;
			case PositiveInteger:
			case PositiveFloat:
			{
				for (sint k = 0; k < length; ++k)
				{
					if ((str[k] < 0x80 && isdigit((int)str[k])) || str[k]== ' ' ||
						(_EntryType==PositiveFloat && str[k]=='.') )
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case Integer:
			case Float:
			{
				for (sint k = 0; k < length; ++k)
				{
					if ((str[k] < 0x80 && isdigit((int)str[k])) || str[k]== ' ' || str[k]== '-' ||
						(_EntryType==Float && str[k]=='.') )
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case AlphaNumSpace:
			{
				for (sint k = 0; k < length; ++k)
				{
					if (isValidAlphaNumSpace(str[k]))
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case AlphaNum:
			{
				for (sint k = 0; k < length; ++k)
				{
					if (isValidAlphaNum(str[k]))
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case Alpha:
			{
				for (sint k = 0; k < length; ++k)
				{
					if (isValidAlpha(str[k]))
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case Filename:
			{
				for (sint k = 0; k < length; ++k)
				{
					if (isValidFilenameChar(str[k]))
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
			break;
			case PlayerName:
			{
				for (sint k = 0; k < length; ++k)
				{
					if (isValidPlayerNameChar(str[k]))
					{
						if (!isFiltered(str[k]))
						{
							toAppend += str[k];
						}
					}
				}
			}
		}
		length = (sint)toAppend.size();
		sint32	minPos;
		sint32	maxPos;
		if (_CurrSelection == this)
		{
			minPos = min(_CursorPos, _SelectCursorPos);
			maxPos = max(_CursorPos, _SelectCursorPos);
		}
		else
		{
			minPos = _CursorPos;
			maxPos = _CursorPos;
		}

		const uint32 replacedLength = replace ? (uint32)(maxPos - minPos) : 0;
		const uint32 keptLength = (uint32)_InputString.length() - replacedLength;
		if (keptLength >= _MaxNumChar)
			length = 0;
		else if ((uint32)length > _MaxNumChar - keptLength)
			length = (sint)(_MaxNumChar - keptLength);
		::u32string toAdd = toAppend.substr(0, length);
		if (_MaxNumBytes && length)
		{
			sint baseBytes = CUtfStringView(_InputString).toUtf8().length();
			if (replacedLength)
				baseBytes -= CUtfStringView(_InputString.substr(minPos, replacedLength)).toUtf8().length();
			sint bytes = baseBytes + CUtfStringView(toAdd).toUtf8().length();
			while (length > 0 && bytes > _MaxNumBytes)
			{
				length -= std::max((int)(bytes - _MaxNumBytes) >> 2, 1);
				if (length < 0)
					length = 0;
				toAdd = toAdd.substr(0, length);
				bytes = baseBytes + CUtfStringView(toAdd).toUtf8().length();
			}
		}

		if (!allowPartial && toAdd != CUtfStringView(str16).toUtf32())
			return false;
		if (toAdd.empty() && (!replace || minPos == maxPos))
			return true;

		// a pasted number is refused when out of bounds, like a typed digit
		const ::u32string previousInput = _InputString;
		const std::vector<CTextTag> previousTextTags = _TextTags;
		const sint32 previousCursorPos = _CursorPos;
		const sint32 previousSelectCursorPos = _SelectCursorPos;

		if (replace)
		{
			updateTextTags(minPos, maxPos - minPos, (uint32)toAdd.length());
			_InputString = _InputString.substr(0, minPos) + toAdd + _InputString.substr(maxPos);
			_CursorPos = minPos+(sint32)toAdd.length();
		}
		else
		{
			if (atEnd)
			{
				updateTextTags(maxPos, 0, (uint32)toAdd.length());
				_InputString = _InputString.substr(0, maxPos) + toAdd + _InputString.substr(maxPos);
				_CursorPos = maxPos;
				_SelectCursorPos = _CursorPos;

			}
			else
			{
				updateTextTags(minPos, 0, (uint32)toAdd.length());
				_InputString = _InputString.substr(0, minPos) + toAdd + _InputString.substr(minPos);
				_CursorPos = minPos+(sint32)toAdd.length();
				_SelectCursorPos = maxPos+(sint32)toAdd.length();
			}
		}

		if (!isWithinBounds(_InputString))
		{
			_InputString = previousInput;
			_TextTags = previousTextTags;
			_CursorPos = previousCursorPos;
			_SelectCursorPos = previousSelectCursorPos;
			return false;
		}
		++_InputRevision;
		return true;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::isWithinBounds(const ::u32string &str) const
	{
		bool bounded = (_EntryType == Integer && (_IntegerMinValue != INT_MIN || _IntegerMaxValue != INT_MAX))
			|| (_EntryType == PositiveInteger && (_PositiveIntegerMinValue != 0 || _PositiveIntegerMaxValue != UINT_MAX));
		if (!bounded)
			return true;

		// a string without digits counts as 0, digits that do not parse are a number too large for the type
		std::string utf8 = CUtfStringView(str).toUtf8();
		bool hasDigits = utf8.find_first_of("0123456789") != std::string::npos;
		if (_EntryType == Integer)
		{
			sint32 value;
			if (!fromString(utf8, value) && hasDigits)
				return false;
			return value >= _IntegerMinValue && value <= _IntegerMaxValue;
		}
		uint32 value;
		if (!fromString(utf8, value) && hasDigits)
			return false;
		return value >= _PositiveIntegerMinValue && value <= _PositiveIntegerMaxValue;
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::handleEventChar(const NLGUI::CEventDescriptorKey &rEDK)
	{
		stopParentBlink();
		switch(rEDK.getChar())
		{
			case KeyESCAPE:
				_CurrentHistoricIndex= -1;
				// stop selection
				_CurrSelection = nullptr;
				_CursorAtPreviousLineEnd = false;
				if (_ClearOnEscape)
				{
					setInputStringRef(::u32string());
					triggerOnChangeAH();
				}
				CWidgetManager::getInstance()->setCaptureKeyboard(nullptr);
			break;
			case KeyTAB:
				makeTopWindow();
			break;
			// OTHER
			default:
				bool isKeyRETURN = !rEDK.getKeyCtrl() && rEDK.getChar() == KeyRETURN;
				if (isKeyRETURN && !_WantReturn)
				{
					// update historic.
					if(_MaxHistoric)
					{
						if( !_InputString.empty() )
						{
							_Historic.push_front(_InputString);
							if(_Historic.size()>_MaxHistoric)
								_Historic.pop_back();
						}
						_CurrentHistoricIndex= -1;
					}

					_CursorPos = 0;
					// loose the keyboard focus
					if (NLGUI::CDBManager::getInstance()->getDbProp("UI:SAVE:CHAT:ENTER_DONT_QUIT_CB")->getValue32() == 0)
					{
						if(_LooseFocusOnEnter)
							CWidgetManager::getInstance()->setCaptureKeyboard(nullptr);
					}
					// stop selection
					_CurrSelection = nullptr;
					_CursorAtPreviousLineEnd = false;
					CAHManager::getInstance()->runActionHandler(_AHOnEnter, this, _AHOnEnterParams);
				}
				else
				{
					// If the char is not alphanumeric -> return.
					//		if(!isalnum(ec.Char))
					//			return
					if( (rEDK.getChar()>=32) || isKeyRETURN )
					{
						if (isKeyRETURN)
						{
							//u32string	copyStr= _InputString;
							//if ((uint) std::count(copyStr.begin(), copyStr.end(), '\n') >= _MaxNumReturn)
							if ((uint)std::count(_InputString.begin(), _InputString.end(), '\n') >= _MaxNumReturn)
								break;
						}

						// if selection is activated, then cut the selection
						if(_CurrSelection != nullptr)
						{
							if (_CurrSelection != this)
							{
								nlwarning("Selection can only be on focus");
							}
							cutSelection();
						}

						u32char c = isKeyRETURN ? '\n' : rEDK.getChar();
						if (isFiltered(c)) return;
						c = supportedCodepoint(c);
						if (!c) return; // For now, just trim unsupported codepoints to make emoji fallback to text form
						switch(_EntryType)
						{
							case Integer:
								if (c > 255 || !(c =='-' || c==' ' || isdigit((int) c)))
									return;
							break;
							case PositiveInteger:
								if (c > 255 || !(c == ' ' || isdigit((int) c)))
									return;
							break;
							case Float:
								if (c > 255 || !(c =='-' || c==' ' || c=='.' || isdigit((int) c)))
									return;
								break;
							case PositiveFloat:
								if (c > 255 || !(c == ' ' || c=='.' || isdigit((int) c)))
									return;
								break;
							case AlphaNumSpace:
								if (!isValidAlphaNumSpace(c))
									return;
							break;
							case AlphaNum:
								if (!isValidAlphaNum(c))
									return;
							break;
							case Alpha:
								if (!isValidAlpha(c))
									return;
							break;
							case Filename:
								if (!isValidFilenameChar(c))
									return;
								break;
							case PlayerName:
								if (!isValidPlayerNameChar(c))
									return;
							break;
							default:
								break;
						}
						// verify integer bounds
						if (_EntryType == Integer || _EntryType == PositiveInteger)
						{
							// estimate new string
							::u32string copyStr = _InputString;
							copyStr.insert(copyStr.begin() + _CursorPos, c);
							// if out of bounds, abort char
							if (!isWithinBounds(copyStr))
								return;
						}
						// verify max num char
						if ((uint) _InputString.length() < _MaxNumChar)
						{
							if (!_MaxNumBytes || CUtfStringView(_InputString + c).toUtf8().size() <= _MaxNumBytes)
							{
								makeTopWindow();
								updateTextTags(_CursorPos, 0, 1);
								::u32string::iterator it = _InputString.begin() + _CursorPos;
								_InputString.insert(it, c);
								++_CursorPos;
								++_InputRevision;
								triggerOnChangeAH();
							}
						}
						if (isKeyRETURN)
						{
							CAHManager::getInstance()->runActionHandler(_AHOnEnter, this, _AHOnEnterParams);
						}
					}
					_CursorAtPreviousLineEnd = false;
				}
			break;
		}
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::handleEventString(const NLGUI::CEventDescriptorKey &rEDK)
	{
		appendStringFromClipboard(rEDK.getString(), nullptr, 0);
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::handleEventKeyDown(const NLGUI::CEventDescriptorKey &rEDK)
	{
		// Standard clipboard / selection shortcuts. Fired at the widget level so
		// every embedder gets them without an external key-binding layer.
		if (!rEDK.getKeyCtrl() || rEDK.getKeyAlt())
			return false;
		bool hasSel = (_CurrSelection == this) && (_SelectCursorPos != _CursorPos);
		switch (rEDK.getKey())
		{
			case NLMISC::KeyA:
				setSelectionAll();
				return true;
			case NLMISC::KeyC:
				if (hasSel) copy();
				return true;
			case NLMISC::KeyX:
				if (hasSel)
				{
					copy();
					cutSelection();
				}
				return true;
			case NLMISC::KeyV:
				paste();
				return true;
			default:
				return false;
		}
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::undo()
	{
		if (CWidgetManager::getInstance()->getCaptureKeyboard() != this) return false;
		if (!_CanUndo) return false;
		_ModifiedInputString = _InputString;
		_ModifiedTextTags = _TextTags;
		setInputStringRef(_StartInputString);
		_TextTags = _StartTextTags;
		setupDisplayText();
		_CanUndo = false;
		_CanRedo = true;
		setCursorPos((sint32)_InputString.length());
		setSelectionAll();
		return true;
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::redo()
	{
		if (CWidgetManager::getInstance()->getCaptureKeyboard() != this) return false;
		if (!_CanRedo) return false;
		setInputStringRef(_ModifiedInputString);
		_TextTags = _ModifiedTextTags;
		setupDisplayText();
		_CanUndo = true;
		_CanRedo = false;
		setCursorPos((sint32)_InputString.length());
		setSelectionAll();
		return true;
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::triggerOnChangeAH()
	{
		_CanUndo = true;
		_CanRedo = false;
		
		if (!_AHOnChange.empty())
			CAHManager::getInstance()->runActionHandler(_AHOnChange, this, _ParamsOnChange);

	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::expand()
	{
		if ((_EntryType == Integer) ||
			(_EntryType == PositiveInteger) ||
			(_EntryType == Float) ||
			(_EntryType == PositiveFloat) ||
			(_EntryType == AlphaNumSpace) ||
			(_EntryType == AlphaNum) ||
			(_EntryType == Alpha) ||
			(_EntryType == Filename) ||
			(_EntryType == PlayerName)
			)
			return false;

		if(!_InputString.empty())
		{
			if (_InputString[0] == '/')
			{
				makeTopWindow();
				// for french, deutsch and russian, be aware of unicode
				//std::string command = CUtfStringView(_InputString.substr(1)).toUtf8();
				//ICommand::expand(command);
				// then back to u32string
				//_InputString = CUtfStringView('/' + command).toUtf32();
				//_InputString = _InputString;
				//_CursorPos = (sint32)_InputString.length();
				//_CursorAtPreviousLineEnd = false;
				triggerOnChangeAH();
				return true;
			}
		}
		return false;
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::back()
	{
		makeTopWindow();
		// if selection is activated and not same cursors pos, then cut the selection
		if(_CurrSelection != nullptr && _CursorPos != _SelectCursorPos)
		{
			if (_CurrSelection != this)
			{
				nlwarning("Selection can only be on focus");
			}
			cutSelection();
			_CursorAtPreviousLineEnd = false;
		}
		// else delete last character
		else if(_InputString.size () > 0 && _CursorPos != 0)
		{
			updateTextTags(_CursorPos - 1, 1, 0);
			::u32string::iterator it = _InputString.begin() + (_CursorPos - 1);
			_InputString.erase(it);
			-- _CursorPos;
			_CursorAtPreviousLineEnd = false;
			++_InputRevision;
			triggerOnChangeAH();
		}
		// must stop selection in all case
		if (_CurrSelection)
		{
			if (_CurrSelection != this)
			{
				nlwarning("Selection can only be on focus");
			}
			_CurrSelection = nullptr;
		}
	}

	// ----------------------------------------------------------------------------
	bool CGroupEditBox::handleEvent (const NLGUI::CEventDescriptor& event)
	{
		if (!_Active || !_ViewText)
			return false;
		if (event.getType() == NLGUI::CEventDescriptor::key)
		{
			if (_BypassNextKey)
			{
				_BypassNextKey = false;
				return true;
			}
			///////////////
			// KEY EVENT //
			///////////////
			const NLGUI::CEventDescriptorKey &rEDK = (const NLGUI::CEventDescriptorKey&)event;
			bool keyDownHandled = false;
			switch(rEDK.getKeyEventType())
			{
				case NLGUI::CEventDescriptorKey::keychar: handleEventChar(rEDK); break;
				case NLGUI::CEventDescriptorKey::keystring: handleEventString(rEDK); break;
				case NLGUI::CEventDescriptorKey::keydown: keyDownHandled = handleEventKeyDown(rEDK); break;
				default: break;
			}
			// update the text
			setInputStringRef(_InputString);

			// if event of type char or string, consider handle all of them; a
			// keydown is only consumed when a shortcut actually fired
			if( rEDK.getKeyEventType()==NLGUI::CEventDescriptorKey::keychar || rEDK.getKeyEventType()==NLGUI::CEventDescriptorKey::keystring )
				return true;
			if( keyDownHandled )
				return true;
			// Else filter the EventKeyDown AND EventKeyUp.
			else
			{
				// Look into the input handler Manager if the key combo has to be considered as handled
				if( ( CGroupEditBox::comboKeyHandler != nullptr) && comboKeyHandler->isComboKeyChat(rEDK) )
					return true;
				else
					return false;
			}
		}
		else
		if (event.getType() == NLGUI::CEventDescriptor::mouse)
		{
			/////////////////
			// MOUSE EVENT //
			/////////////////
			const NLGUI::CEventDescriptorMouse &eventDesc = (const NLGUI::CEventDescriptorMouse &)event;

			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouserightup)
			{
				if (CWidgetManager::getInstance()->getCapturePointerRight() == this)
				{
					CWidgetManager::getInstance()->setCapturePointerRight(nullptr);
					if (!_ListMenuRight.empty())
					{
						if (CCtrlDraggable::getDraggedSheet() == nullptr)
						{
							_MenuFather = this;
							CWidgetManager::getInstance()->enableModalWindow (this, _ListMenuRight);
							stopParentBlink();
						}
					}
					return true;
				}
				else
				{
					return false;
				}
			}

			// if click, and not frozen, then get the focus
			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouseleftup && !_Frozen)
			{
				_SelectingText = false;
				if (_SelectCursorPos == _CursorPos)
					_CurrSelection = nullptr;
				
				return true;
			}

			if (!isIn(eventDesc.getX(), eventDesc.getY()))
				return false;

			// if click, and not frozen, then get the focus
			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouseleftdown && !_Frozen)
			{
				if( getEditorMode() )
				{
					return CViewBase::handleEvent( event );
				}

				_SelectingText = true;
				stopParentBlink();
				CWidgetManager::getInstance()->setCaptureKeyboard (this);
				CWidgetManager::getInstance()->setCapturePointerLeft (this);
				// set the right cursor position
				uint newCurPos;
				bool cursorAtPreviousLineEnd;
				_ViewText->getCharacterIndexFromPosition(eventDesc.getX() - _ViewText->getXReal(), eventDesc.getY() - _ViewText->getYReal(), newCurPos, cursorAtPreviousLineEnd);
				_CursorAtPreviousLineEnd = cursorAtPreviousLineEnd;
				_CursorPos = newCurPos;
				_CursorPos -= (sint32)_Prompt.length();
				_CursorPos = std::max(_CursorPos, sint32(0));
				_SelectCursorPos = _CursorPos;
				_CurrSelection = nullptr;

				return true;
			}
			// if click, and not frozen, then get the focus
			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mousemove && !_Frozen && _SelectingText)
			{
				// set the right cursor position
				uint newCurPos;
				bool cursorAtPreviousLineEnd;
				_CurrSelection = this;
				_ViewText->getCharacterIndexFromPosition(eventDesc.getX() - _ViewText->getXReal(), eventDesc.getY() - _ViewText->getYReal(), newCurPos, cursorAtPreviousLineEnd);
				_SelectCursorPos = newCurPos;
				_SelectCursorPos -= (sint32)_Prompt.length();
				_SelectCursorPos = std::max(_SelectCursorPos, sint32(0));
				return true;
			}

			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouserightdown)
			{
				CWidgetManager::getInstance()->setCapturePointerRight(this);
				return true;
			}
		}
		else
		{
			//////////////////
			// SYSTEM EVENT //
			//////////////////
			const NLGUI::CEventDescriptorSystem &eventDesc = (const NLGUI::CEventDescriptorSystem &)event;
			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorSystem::activecalledonparent)
			{
				NLGUI::CEventDescriptorActiveCalledOnParent &activeEvent = (NLGUI::CEventDescriptorActiveCalledOnParent &) eventDesc;
				if (activeEvent.getActive() == false && _ResetFocusOnHide)
				{
					CWidgetManager::getInstance()->resetCaptureKeyboard();
					// If a selection was shown, reset it
					if (_CurrSelection == this) _CurrSelection = nullptr;
				}
				CInterfaceGroup::handleEvent(activeEvent);
			}

		}
		return false;
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::setupDisplayText()
	{
		if (_ViewText)
		{
			std::string usTmp;
			if (_EntryType == Password)
			{
				usTmp = CUtfStringView(_Prompt + ::u32string(_InputString.size(), 0x2022)).toUtf8();
			}
			else
			{
				if (_TextTags.empty() && !_HadTextTags)
				{
					usTmp = CUtfStringView(_Prompt + _InputString).toUtf8();
				}
				else
				{
					// Letter colors modulate the view color, so untagged text stays white.
					const ::u32string baseColorTag32 = toColorTag(NLMISC::CRGBA::White);
					::u32string text = baseColorTag32;
					appendEscapedTaggedText(text, _Prompt, baseColorTag32);
					uint32 pos = 0;
					for (std::vector<CTextTag>::const_iterator it = _TextTags.begin(); it != _TextTags.end(); ++it)
					{
						appendEscapedTaggedText(text, _InputString.substr(pos, it->Start - pos), baseColorTag32);
						const ::u32string colorTag32 = toColorTag(it->Color);
						text += colorTag32;
						appendEscapedTaggedText(text, _InputString.substr(it->Start, it->Length), colorTag32);
						text += baseColorTag32;
						pos = it->Start + it->Length;
					}
					appendEscapedTaggedText(text, _InputString.substr(pos), baseColorTag32);
					usTmp = CUtfStringView(text).toUtf8();
				}
			}
			if ((_TextTags.empty() && !_HadTextTags) || _EntryType == Password)
				_ViewText->setText (usTmp);
			else
				_ViewText->setSingleLineTextFormatTaged(usTmp);
		}
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::checkCoords()
	{
		if( !editorMode )
			setupDisplayText();

		CInterfaceGroup::checkCoords();
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::updateCoords()
	{
		if (!_Setupped)
		{
			setup();
			_Setupped = true;
		}
		CInterfaceGroup::updateCoords();

		if (_ViewText)
		{
			bool bRecalc = false;

			// if the length of the view text exceed the max w we allow, cut it
			while (_ViewText->getWReal() > _MaxCharsSize)
			{
				// Suppr last char
				updateTextTags((uint32)_InputString.size() - 1, 1, 0);
				_InputString = _InputString.substr(0, _InputString.size()-1);
				++_InputRevision;

				setupDisplayText();

				_ViewText->updateCoords();
				bRecalc = true;
			}

			// if the length of the view text exceed our real size, ensure the Cursor position is at least visible
			sint32 viewTextNewX = _ViewText->getX();
			if (_ViewText->getWReal() > _WReal)
			{
				// Check if cursor visible
				float xCursVT, xCurs, yTmp, hTmp;
				// Get the cursor pos from the BL of the viewtext
				_ViewText->getCharacterPositionFromIndex(_CursorPos+(sint)_Prompt.size(), false, xCursVT, yTmp, hTmp);
				// Get the cursor pos from the BL of the edit box
				xCurs = xCursVT - (_XReal - _ViewText->getXReal());
				// If the cursor is outside the edit box move the view text to show the cursor
				if (xCurs > _WReal)
				{
					viewTextNewX = _ViewTextDeltaX - (xCursVT - _WReal);
				}
				if (xCurs < 0)
				{
					if ((xCursVT + xCurs) < 0)
						viewTextNewX = _ViewTextDeltaX;
					else
						viewTextNewX = _ViewTextDeltaX - (xCursVT + xCurs);
				}
				if (_CursorPos == 0)
				{
					viewTextNewX = _ViewTextDeltaX;
				}
			}
			else
			{
				viewTextNewX = _ViewTextDeltaX;
			}

			// if X position changed, must recompute
			if (viewTextNewX != _ViewText->getX())
			{
				_ViewText->setX(viewTextNewX);
				bRecalc = true;
			}

			// recompute position
			if (bRecalc)
				CInterfaceGroup::updateCoords();
		}

		if (_BackupFatherContainerPos)
		{
			CGroupContainerBase *gc = static_cast< CGroupContainerBase* >( getEnclosingContainer() );
		
			if (gc && !gc->getTouchFlag(true))
			{

				if (_ViewText && _ViewText->getNumLine() <= 1)
				{
					if (_PrevNumLine > 1)
					{
						gc->restorePosition();
						CInterfaceGroup::updateCoords();
					}
				}
				else
				{
					if (_PrevNumLine <= 1)
					{
						gc->backupPosition();
					}
				}
				_PrevNumLine = _ViewText->getNumLine();
			}
			else
			{
				gc->backupPosition();
			}
		}
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::clearViews()
	{
		CInterfaceGroup::clearViews();
	}

	// ----------------------------------------------------------------------------

	void CGroupEditBox::createViewText()
	{
		nlwarning("Interface: CGroupEditBox: text 'edit_text' missing or bad type");
		nlwarning( "Trying to create a new 'edit_text' for %s", getId().c_str() );
		_ViewText = dynamic_cast< CViewText* >( CInterfaceFactory::createClass( "text" ) );
		if( _ViewText == nullptr)
		{
			nlwarning( "Failed to create new 'edit_text' for %s", getId().c_str() );
			return;
		}

		_ViewText->setParent( this );
		_ViewText->setIdRecurse( "edit_text" );
		_ViewText->setTextLocalized( "", false );
		_ViewText->setPosRef( Hotspot_ML );
		_ViewText->setParentPosRef( Hotspot_ML );
		addView( _ViewText );

		sint32 w,h;
		w = std::max( sint32( _ViewText->getFontWidth() * CUtfStringView(_ViewText->getText()).count() ), getW() );
		h = std::max( sint32(  _ViewText->getFontHeight() ), getH() );
					
		setH( h );
		setW( w );
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::setup()
	{
		// bind to the controls
		if( _ViewText == nullptr)
			_ViewText = dynamic_cast<CViewText *>(CInterfaceGroup::getView("edit_text"));

		if(_ViewText == nullptr)
			createViewText();

		_ViewText->setEditorSelectable( false );

		// For MultiLine editbox, clip the end space, else weird when edit space at end of line (nothing happens)
		if(_ViewText)
			_ViewText->setMultiLineClipEndSpace(true);

		// Bakcup the delta X of this view text
		if(_ViewText)
			_ViewTextDeltaX= _ViewText->getX();
		else
			_ViewTextDeltaX= 0;

		// read options
		CInterfaceOptions *pIO = CWidgetManager::getInstance()->getOptions("text_selection");
		if (pIO != nullptr)
		{
			_BackSelectColor= pIO->getValColor("back_select_color");
			_TextSelectColor= pIO->getValColor("text_select_color");
		}
	}


	// ----------------------------------------------------------------------------
	void CGroupEditBox::setPrompt(const std::string &s)
	{ 
		_Prompt = CUtfStringView(s).toUtf32(); 
	}


	// ----------------------------------------------------------------------------
	void CGroupEditBox::setInputString(const std::string &str)
	{
		if (!_TextTags.empty())
			++_InputRevision;
		_TextTags.clear();
		setInputStringRef(CUtfStringView(str).toUtf32());
	}
	void CGroupEditBox::setInputStringRef(const ::u32string &str)
	{
		if (str != _InputString)
		{
			++_InputRevision;
			_TextTags.clear();
		}
		_InputString = str;
		if (_CursorPos > (sint32) str.length())
		{
			_CursorPos = (sint32)str.length();
			_CursorAtPreviousLineEnd = false;
		}
		if (!_ViewText) return;
		setupDisplayText();

		invalidateCoords();
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::addTextTag(uint32 start, uint32 length, NLMISC::CRGBA color,
		const std::string &reference)
	{
		if (length == 0 || start > _InputString.size() || length > _InputString.size() - start)
			return;
		CTextTag tag;
		tag.Start = start;
		tag.Length = length;
		tag.Reference = reference;
		tag.Color = color;
		std::vector<CTextTag>::iterator it = _TextTags.begin();
		while (it != _TextTags.end() && it->Start < start)
			++it;
		if ((it != _TextTags.begin() && (it - 1)->Start + (it - 1)->Length > start) ||
			(it != _TextTags.end() && start + length > it->Start))
			return;
		_TextTags.insert(it, tag);
		_HadTextTags = true;
		++_InputRevision;
		setupDisplayText();
		invalidateCoords();
		triggerOnChangeAH();
	}

	// ----------------------------------------------------------------------------
	void CGroupEditBox::updateTextTags(uint32 start, uint32 oldLength, uint32 newLength)
	{
		const uint32 oldEnd = start + oldLength;
		const sint32 delta = (sint32)newLength - (sint32)oldLength;
		for (std::vector<CTextTag>::iterator it = _TextTags.begin(); it != _TextTags.end();)
		{
			if (isTextTagReplaced(*it, start, oldLength))
			{
				it = _TextTags.erase(it);
				continue;
			}
			if (it->Start >= oldEnd)
				it->Start = (uint32)((sint32)it->Start + delta);
			++it;
		}
	}


	// ***************************************************************************
	void	CGroupEditBox::setDefaultInputString(const std::string &str)
	{
		_DefaultInputString= true;
		setInputString(str);
	}

	// ***************************************************************************
	sint32		CGroupEditBox::getInputStringAsInt() const
	{
		sint32 value;
		fromString(getInputString(), value);
		return value;
	}

	// ***************************************************************************
	void		CGroupEditBox::setInputStringAsInt(sint32 val)
	{
		setInputString(NLMISC::toString(val));
	}

	// ***************************************************************************
	sint64		CGroupEditBox::getInputStringAsInt64() const
	{
		sint64 value;
		fromString(getInputString(), value);
		return value;
	}

	// ***************************************************************************
	void		CGroupEditBox::setInputStringAsInt64(sint64 val)
	{
		setInputString(NLMISC::toString(val));
	}

	// ***************************************************************************
	float		CGroupEditBox::getInputStringAsFloat() const
	{
		float value;
		fromString(getInputString(), value);
		return value;
	}

	// ***************************************************************************
	void		CGroupEditBox::setInputStringAsFloat(float val)
	{
		string	fmt= "%." + NLMISC::toString(_MaxFloatPrec) + "f";
		setInputString(NLMISC::toString(fmt.c_str(), val));
	}

	// ***************************************************************************
	void CGroupEditBox::cutSelection()
	{
		ptrdiff_t	minPos= min(_CursorPos, _SelectCursorPos);
		ptrdiff_t	maxPos= max(_CursorPos, _SelectCursorPos);
		// cut the selection
		if(!_InputString.empty())
		{
			const size_t tagCount = _TextTags.size();
			updateTextTags((uint32)minPos, (uint32)(maxPos - minPos), 0);
			if (minPos != maxPos || _TextTags.size() != tagCount)
				++_InputRevision;
			_InputString= _InputString.substr(0, minPos) + _InputString.substr(maxPos);
		}
		_CurrSelection = nullptr;
		_CursorPos= minPos;
		triggerOnChangeAH();
	}

	// ***************************************************************************
	std::string	CGroupEditBox::getSelection()
	{
		ptrdiff_t	minPos= min(_CursorPos, _SelectCursorPos);
		ptrdiff_t	maxPos= max(_CursorPos, _SelectCursorPos);
		// get the selection
		return CUtfStringView(_InputString.substr(minPos, maxPos-minPos)).toUtf8();
	}



	// ***************************************************************************
	void		CGroupEditBox::setSelectionAll()
	{
		if(!_InputString.empty())
		{
			_CurrSelection = this;
			_SelectCursorPos= 0;
			_CursorPos= (sint32)_InputString.size();
			_CursorAtPreviousLineEnd = false;
		}
	}

	// ***************************************************************************
	void CGroupEditBox::setActive(bool active)
	{
		if (!active && _ResetFocusOnHide)
			CWidgetManager::getInstance()->resetCaptureKeyboard();

		CInterfaceGroup::setActive(active);
	}

	// ***************************************************************************
	std::string CGroupEditBox::getPrompt() const
	{
		return NLMISC::CUtfStringView(_Prompt).toUtf8();
	}

	// ***************************************************************************
	std::string CGroupEditBox::getInputString() const
	{
		return NLMISC::CUtfStringView(_InputString).toUtf8();
	}

	// ***************************************************************************
	sint32 CGroupEditBox::getCursorPosUtf8() const
	{
		sint32 pos = _CursorPos;
		if (pos <= 0)
			return 0;
		if (pos > (sint32)_InputString.length())
			pos = (sint32)_InputString.length();
		// Length in bytes of the UTF-8 encoding of everything left of the cursor.
		return (sint32)NLMISC::CUtfStringView(_InputString.substr(0, pos)).toUtf8().length();
	}

	// ***************************************************************************
	void CGroupEditBox::setCursorPosUtf8(sint32 pos)
	{
		if (pos <= 0)
		{
			_CursorPos = 0;
		}
		else
		{
			std::string utf8 = NLMISC::CUtfStringView(_InputString).toUtf8();
			if (pos >= (sint32)utf8.length())
			{
				_CursorPos = (sint32)_InputString.length();
			}
			else
			{
				// A caller may hand us an offset that lands inside a multi-byte
				// sequence; snap back to the start of that character so the
				// prefix stays decodable.
				while (pos > 0 && ((unsigned char)utf8[pos] & 0xC0) == 0x80)
					--pos;
				_CursorPos = (sint32)NLMISC::CUtfStringView(utf8.substr(0, pos)).toUtf32().length();
			}
		}
		// Collapse the selection, otherwise the span between the old anchor and
		// the caret we just moved would stay highlighted.
		_SelectCursorPos = _CursorPos;
		_CursorAtPreviousLineEnd = false;
	}

	// ***************************************************************************
	void CGroupEditBox::setCommand(const std::string &command, bool execute)
	{
		// do nothing if frozen
		if(_Frozen)
			return;

		// set the string and maybe execute
		setInputString('/' + command);
		if (execute)
		{
			// stop selection
			_CurrSelection = nullptr;
			_CursorAtPreviousLineEnd = false;
			CAHManager::getInstance()->runActionHandler(_AHOnEnter, this, _AHOnEnterParams);
		}
		else
		{
			CWidgetManager::getInstance()->setCaptureKeyboard (this);
			_CursorPos = (sint32)_InputString.length();
		}
	}

	// ***************************************************************************
	void CGroupEditBox::makeTopWindow()
	{
		CInterfaceGroup *root = getRootWindow();
		if(root)
			CWidgetManager::getInstance()->setTopWindow(root);
	}

	// ***************************************************************************
	void CGroupEditBox::clearAllEditBox()
	{
		if (!_InputString.empty() || !_TextTags.empty())
			++_InputRevision;
		_InputString.clear();
		_TextTags.clear();
		_CursorPos = 0;
		_CursorAtPreviousLineEnd = false;
		if (!_ViewText) return;
		setupDisplayText();
		invalidateCoords();
	}

	// ***************************************************************************
	sint32	CGroupEditBox::getMaxUsedW() const
	{
		return _W;
	}

	// ***************************************************************************
	sint32	CGroupEditBox::getMinUsedW() const
	{
		return _W;
	}

	// ***************************************************************************
	bool CGroupEditBox::wantSerialConfig() const
	{
		return _Savable && !_InputString.empty();
	}

	// ***************************************************************************
	void CGroupEditBox::serialConfig(NLMISC::IStream &f)
	{
		uint version = f.serialVersion(1);
		if(_DefaultInputString)		// Don't want to save the default input
		{
			_DefaultInputString= false;
			_InputString.clear();
			_TextTags.clear();
		}
		if (version < 1)
		{
			ucstring str; // Compatibility
			if (!f.isReading())
				str = CUtfStringView(_InputString).toUtf16();
			f.serial(str);
			if (f.isReading())
				_InputString = CUtfStringView(str).toUtf32();
		}
		else
		{
			std::string str;
			if (!f.isReading())
				str = CUtfStringView(_InputString).toUtf8();
			f.serial(str);
			if (f.isReading())
				_InputString = CUtfStringView(str).toUtf32();
		}
		f.serial(_CursorPos);
		f.serial(_PrevNumLine);
		if (f.isReading())
		{
			_TextTags.clear();
			setInputStringRef(_InputString);

		}
		// serial selection
		bool isSelected = (_CurrSelection == this);
		f.serial(isSelected);
		if (isSelected)
		{
			_CurrSelection = this;
			f.serial(_SelectCursorPos);
		}
	}

	// ***************************************************************************
	void CGroupEditBox::onQuit()
	{
		// clear the text and restore backup pos before final save
		setInputStringRef(::u32string());
		_CurrSelection = nullptr;
	}

	// ***************************************************************************
	void CGroupEditBox::onLoadConfig()
	{
		// config is not saved when there's an empty string, so restore that default state.
		setInputStringRef(::u32string());
		_CurrSelection = nullptr;
		_PrevNumLine = 1;
	}


	// ***************************************************************************
	void CGroupEditBox::elementCaptured(CCtrlBase *capturedElement)
	{
		// If the input string is the default one, then reset it
		if(capturedElement == this)
		{
			if (_DefaultInputString)
			{
				_DefaultInputString= false;
				setInputStringRef(::u32string());
			}
			_CanRedo = false;
			_CanUndo = false;
			_StartInputString = _ModifiedInputString = _InputString;
			_StartTextTags = _ModifiedTextTags = _TextTags;
		}
		CInterfaceGroup::elementCaptured(capturedElement);
	}

	// ***************************************************************************
	void CGroupEditBox::onKeyboardCaptureLost()
	{
		if (!_AHOnFocusLost.empty())
			CAHManager::getInstance()->runActionHandler(_AHOnFocusLost, this, _AHOnFocusLostParams);

	}

	// ***************************************************************************
	int CGroupEditBox::luaSetSelectionAll(CLuaState &ls)
	{
		const char *funcName = "setSelectionAll";
		CLuaIHM::checkArgCount(ls, funcName, 0);
		setSelectionAll();
		return 0;
	}

	// ***************************************************************************
	void CGroupEditBox::setFocusOnText()
	{
		// do nothing if frozen
		if(_Frozen)
			return;

		// else set the focus
		CWidgetManager::getInstance()->setCaptureKeyboard (this);

		_CurrSelection = this;
		_SelectCursorPos= (sint32)_InputString.size();
		_CursorPos= (sint32)_InputString.size();
		_CursorAtPreviousLineEnd = false;
	}

	// ***************************************************************************
	int CGroupEditBox::luaSetFocusOnText(CLuaState &ls)
	{
		const char *funcName = "setFocusOnText";
		CLuaIHM::checkArgCount(ls, funcName, 0);

		setFocusOnText();

		return 0;
	}

	// ***************************************************************************
	int CGroupEditBox::luaCancelFocusOnText(CLuaState &ls)
	{
		const char *funcName = "cancelFocusOnText";
		CLuaIHM::checkArgCount(ls, funcName, 0);

		if (CWidgetManager::getInstance()->getCaptureKeyboard()==this || CWidgetManager::getInstance()->getOldCaptureKeyboard()==this)
			CWidgetManager::getInstance()->resetCaptureKeyboard();

		_CurrSelection = nullptr;
		_SelectCursorPos= 0;
		_CursorPos= 0;
		_CursorAtPreviousLineEnd = false;

		return 0;
	}

	// ***************************************************************************
	int CGroupEditBox::luaSetupDisplayText(CLuaState &ls)
	{
		const char *funcName = "setupDisplayText";
		CLuaIHM::checkArgCount(ls, funcName, 0);
		setupDisplayText();
		return 0;
	}

	// ***************************************************************************
	void CGroupEditBox::setColor(NLMISC::CRGBA col)
	{
		if (_ViewText)
			_ViewText->setColor(col);
	}

	// ***************************************************************************
	void CGroupEditBox::setFrozen (bool state)
	{
		_Frozen= state;

		// if frozen, loose the focus
		if(_Frozen)
		{
			// stop capture and selection
			CWidgetManager::getInstance()->setCaptureKeyboard (nullptr);
			if(_CurrSelection==this)	_CurrSelection = nullptr;
			// do not allow to recover focus
			if (CWidgetManager::getInstance()->getOldCaptureKeyboard() == this)
			{
				CWidgetManager::getInstance()->resetCaptureKeyboard();
			}
		}
	}

	// Right-click menu handlers. Operate on the edit box that opened the menu
	// (tracked by _MenuFather in the right-click branch of handleEvent).
	class CAHEditboxCopy : public IActionHandler
	{
		virtual void execute(CCtrlBase * /* pCaller */, const std::string & /* params */) NL_OVERRIDE
		{
			CGroupEditBox *eb = CGroupEditBox::getMenuFather();
			if (eb) eb->copy();
		}
	};
	REGISTER_ACTION_HANDLER(CAHEditboxCopy, "editbox_copy");

	class CAHEditboxCut : public IActionHandler
	{
		virtual void execute(CCtrlBase * /* pCaller */, const std::string & /* params */) NL_OVERRIDE
		{
			CGroupEditBox *eb = CGroupEditBox::getMenuFather();
			if (!eb) return;
			eb->copy();
			eb->cutSelection();
		}
	};
	REGISTER_ACTION_HANDLER(CAHEditboxCut, "editbox_cut");

	class CAHEditboxPaste : public IActionHandler
	{
		virtual void execute(CCtrlBase * /* pCaller */, const std::string & /* params */) NL_OVERRIDE
		{
			CGroupEditBox *eb = CGroupEditBox::getMenuFather();
			if (eb) eb->paste();
		}
	};
	REGISTER_ACTION_HANDLER(CAHEditboxPaste, "editbox_paste");

	class CAHEditboxSelectAll : public IActionHandler
	{
		virtual void execute(CCtrlBase * /* pCaller */, const std::string & /* params */) NL_OVERRIDE
		{
			CGroupEditBox *eb = CGroupEditBox::getMenuFather();
			if (eb) eb->setSelectionAll();
		}
	};
	REGISTER_ACTION_HANDLER(CAHEditboxSelectAll, "editbox_select_all");
}

