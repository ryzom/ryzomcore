// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "std3d.h"

#include <string>

#include "nel/misc/types_nl.h"
#include "nel/3d/driver.h"
#include "nel/3d/vertex_buffer.h"
#include "nel/3d/landscape_def.h"
#include "nel/misc/algo.h"
#include "nel/misc/displayer.h"

#ifdef NL_OS_WINDOWS
#	ifndef NL_COMP_MINGW
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif // NL_OS_WINDOWS

//#include <cstdio>

using namespace NLMISC;
using namespace std;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{

// ***************************************************************************
const uint32 IDriver::InterfaceVersion = 0x82; // IProgram::m_CompileFailed, the mark of a display (supportBlendConstantAlpha, flushTextureUploads, renderRawLines and renderRawTriangles start at a vertex, getDriverReport, CProgramStats::HeldPrograms, CProgramIndex::NlMaterialAmbient, setLights attenuationInFactors, profileSetupedLights, setDiagnostics, getProgramStats before it)

// ***************************************************************************
IDriver::IDriver() : _SyncTexDrvInfos( "IDriver::_SyncTexDrvInfos" )
{
	_PolygonMode= Filled;
	_StaticMemoryToVRAM=true;
	_ResetCounter=0;
	_WindowActivation = true;
	m_ReportScope = nullptr;
}

// ***************************************************************************
IDriver::~IDriver()
{
	// Must clean up everything before closing driver.
	// Must doing this in release(), so assert here if not done...
	{
		CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
		TTexDrvInfoPtrMap &rTexDrvInfos = access.value();
		nlassert(rTexDrvInfos.empty());
	}

	nlassert(_TexDrvShares.empty());
	nlassert(_MatDrvInfos.empty());
	nlassert(_VBDrvInfos.empty());
	nlassert(_IBDrvInfos.empty());
	nlassert(_GPUPrgDrvInfos.empty());
	nlassert(_UBDrvInfos.empty());
}


// ***************************************************************************
bool		IDriver::release(void)
{
	// Called by derived classes.

	// The report of a display that goes: what the driver chose for it is not true of the next one. A display that
	// is being set (a driver may release what it made so far) or that was refused keeps what it recorded.
	if (m_ReportScope == nullptr && m_Report.DisplayState == CDriverReport::DisplayStarted)
		m_Report.clear();

	// DO THIS FIRST => to auto kill real textures (by smartptr).
	// First, Because must not kill a pointer owned by a CSmartPtr.
	// Release Textures drv.
	ItTexDrvSharePtrList		ittex;
	while( (ittex = _TexDrvShares.begin()) !=_TexDrvShares.end() )
	{
		// NB: at CTextureDrvShare deletion, this->_TexDrvShares is updated (entry deleted);
		delete *ittex;
	}


	// Release refptr of TextureDrvInfos. Should be all null (because of precedent pass).
	{
		CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
		TTexDrvInfoPtrMap &rTexDrvInfos = access.value();

		// must be empty, because precedent pass should have deleted all.
		nlassert(rTexDrvInfos.empty());
	}

	// Release material drv.
	ItMatDrvInfoPtrList		itmat;
	while( (itmat = _MatDrvInfos.begin()) != _MatDrvInfos.end() )
	{
		// NB: at IShader deletion, this->_MatDrvInfos is updated (entry deleted);
		delete *itmat;
	}

	// Release VBs drv.
	ItVBDrvInfoPtrList		itvb;
	while( (itvb = _VBDrvInfos.begin()) != _VBDrvInfos.end() )
	{
		// NB: at IVBDrvInfo deletion, this->_VBDrvInfos is updated (entry deleted);
		delete *itvb;
	}

	// Release IBs drv.
	ItIBDrvInfoPtrList		itib;
	while( (itib = _IBDrvInfos.begin()) != _IBDrvInfos.end() )
	{
		// NB: at IIBDrvInfo deletion, this->_IBDrvInfos is updated (entry deleted);
		delete *itib;
	}

	// Release GPUPrg drv.
	ItGPUPrgDrvInfoPtrList		itGPUPrg;
	while( (itGPUPrg = _GPUPrgDrvInfos.begin()) != _GPUPrgDrvInfos.end() )
	{
		// NB: at IVertexProgramDrvInfos deletion, this->_GPUPrgDrvInfos is updated (entry deleted);
		delete *itGPUPrg;
	}

	// The programs that did not build with this display: the next display tries them again (setCompileFailed)
	m_CompileFailedMark = nullptr;

	// Release UBs drv.
	ItUBDrvInfoPtrList		itub;
	while( (itub = _UBDrvInfos.begin()) != _UBDrvInfos.end() )
	{
		// NB: at IUBDrvInfos deletion, this->_UBDrvInfos is updated (entry deleted);
		delete *itub;
	}

	return true;
}


// ***************************************************************************
GfxMode::GfxMode(uint16 w, uint16 h, uint8 d, bool windowed, bool offscreen, uint frequency, sint8 aa, const std::string &displayDevice)
{
	DisplayDevice = displayDevice;
	Windowed = windowed;
	Width = w;
	Height = h;
	Depth = d;
	OffScreen = offscreen;
	Frequency = frequency;
	AntiAlias = aa;
}

// ***************************************************************************
IDriver::TMessageBoxId IDriver::systemMessageBox (const char* message, const char* title, IDriver::TMessageBoxType type, IDriver::TMessageBoxIcon icon)
{
	static const char* icons[iconCount]=
	{
		"",
		"WAIT:\n",
		"QUESTION:\n",
		"HEY!\n",
		"",
		"WARNING!\n",
		"ERROR!\n",
		"INFORMATION:\n",
		"STOP:\n"
	};
	static const char* messages[typeCount]=
	{
		"Press any key...",
		"(O)k or (C)ancel ?",
		"(Y)es or (N)o ?",
		"(A)bort (R)etry (I)gnore ?",
		"(Y)es (N)o (C)ancel ?",
		"(R)etry (C)ancel ?"
	};
	printf ("%s%s\n%s", icons[icon], title, message);
	for(;;)
	{
		printf ("\n%s", messages[type]);
		int c=getchar();
		if (type==okType)
			return okId;
		switch (c)
		{
		case 'O':
		case 'o':
			if ((type==okType)||(type==okCancelType))
				return okId;
			break;
		case 'C':
		case 'c':
			if ((type==yesNoCancelType)||(type==okCancelType)||(type==retryCancelType))
				return cancelId;
			break;
		case 'Y':
		case 'y':
			if ((type==yesNoCancelType)||(type==yesNoType))
				return yesId;
			break;
		case 'N':
		case 'n':
			if ((type==yesNoCancelType)||(type==yesNoType))
				return noId;
			break;
		case 'A':
		case 'a':
			if (type==abortRetryIgnoreType)
				return abortId;
			break;
		case 'R':
		case 'r':
			if (type==abortRetryIgnoreType)
				return retryId;
			break;
		case 'I':
		case 'i':
			if (type==abortRetryIgnoreType)
				return ignoreId;
			break;
		}
	}
	nlassert (0);		// no!
	return okId;
}




// ***************************************************************************
void			IDriver::removeVBDrvInfoPtr(ItVBDrvInfoPtrList  vbDrvInfoIt)
{
	_VBDrvInfos.erase(vbDrvInfoIt);
}
// ***************************************************************************
void			IDriver::removeIBDrvInfoPtr(ItIBDrvInfoPtrList  ibDrvInfoIt)
{
	_IBDrvInfos.erase(ibDrvInfoIt);
}
// ***************************************************************************
void			IDriver::removeTextureDrvInfoPtr(ItTexDrvInfoPtrMap texDrvInfoIt)
{
	CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
	TTexDrvInfoPtrMap &rTexDrvInfos = access.value();

	rTexDrvInfos.erase(texDrvInfoIt);
}
// ***************************************************************************
void			IDriver::removeTextureDrvSharePtr(ItTexDrvSharePtrList texDrvShareIt)
{
	_TexDrvShares.erase(texDrvShareIt);
}
// ***************************************************************************
void			IDriver::removeMatDrvInfoPtr(ItMatDrvInfoPtrList shaderIt)
{
	_MatDrvInfos.erase(shaderIt);
}
// ***************************************************************************
void			IDriver::removeGPUPrgDrvInfoPtr(ItGPUPrgDrvInfoPtrList gpuPrgDrvInfoIt)
{
	_GPUPrgDrvInfos.erase(gpuPrgDrvInfoIt);
}
// ***************************************************************************
void			IDriver::removeUBDrvInfoPtr(ItUBDrvInfoPtrList ubDrvInfoIt)
{
	_UBDrvInfos.erase(ubDrvInfoIt);
}

// ***************************************************************************
void IDriver::setCompileFailed(IProgram *program)
{
	// a mark of this display, which the program points to until the display goes: the refusal is this display's, as
	// the driver info of a program it builds, not the program's for ever
	if (!m_CompileFailedMark)
		m_CompileFailedMark = new CRefCount();
	program->m_CompileFailed = m_CompileFailedMark;
}

// ***************************************************************************
bool			IDriver::invalidateShareTexture (ITexture &texture)
{
	// Create the shared Name.
	std::string	name;
	getTextureShareName (texture, name);

	// Look for the driver info for this share name
	CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
	TTexDrvInfoPtrMap &rTexDrvInfos = access.value();
	TTexDrvInfoPtrMap::iterator iteDrvInfo = rTexDrvInfos.find (name);
	if (iteDrvInfo != rTexDrvInfos.end())
	{
		// Now parse all shared info
		TTexDrvSharePtrList::iterator shareIte = _TexDrvShares.begin ();
		while (shareIte != _TexDrvShares.end ())
		{
			// Good one ?
			if ((*shareIte)->DrvTexture == iteDrvInfo->second)
			{
				// Remove this one
				TTexDrvSharePtrList::iterator toRemove = shareIte;
				shareIte++;
				delete (*toRemove);
			}
			else
				shareIte++;
		}

		// Ok
		return true;
	}
	return false;
}
// ***************************************************************************
void			IDriver::getTextureShareName (const ITexture& tex, string &output)
{
	// Create the shared Name.
	output= toLowerAscii(tex.getShareName());

	// append format Id of the texture.
	static char	fmt[256];
	smprintf(fmt, 256, "@Fmt:%d", (uint32)tex.getUploadFormat());
	output+= fmt;

	// append mipmap info
	if(tex.mipMapOn())
		output+= "@MMp:On";
	else
		output+= "@MMp:Off";
}

// ***************************************************************************

void			IDriver::setStaticMemoryToVRAM (bool staticMemoryToVRAM)
{
	_StaticMemoryToVRAM=staticMemoryToVRAM;
}

// ***************************************************************************
class CTextureDebugInfo
{
public:
	uint	MemoryCost;
	string	Line;

	bool	operator<(const CTextureDebugInfo &o) const {return Line<o.Line;}
};

class CTextureDebugKey
{
public:
	ITexture::TUploadFormat			UpLoadFormat;
	ITexture::CTextureCategory		*Category;

	bool	operator<(const CTextureDebugKey &o) const
	{
		const	string	&s0= Category?Category->Name:_EmptyString;
		const	string	&s1= o.Category?o.Category->Name:_EmptyString;
		if(s0 == s1)
			return UpLoadFormat<o.UpLoadFormat;
		else
			return s0<s1;
	}

private:
	static std::string				_EmptyString;
};
std::string				CTextureDebugKey::_EmptyString;


// ***************************************************************************
void IDriver::profileTextureUsage(std::vector<std::string> &result)
{
	std::set<ITextureDrvInfos	*>		texSet;
//	uint	i;

	// reserve result, sort by UploadFormat
	map<CTextureDebugKey, vector<CTextureDebugInfo> >	tempInfo;

	// Parse all the DrvShare list
	uint	totalSize= 0;
	ItTexDrvSharePtrList	it= _TexDrvShares.begin();
	for(;it!=_TexDrvShares.end();it++)
	{
		// get TexDrvInfos and owner
		ITextureDrvInfos	*gltext= (ITextureDrvInfos*)(ITextureDrvInfos*)(*it)->DrvTexture;
		ITexture			*text= (*it)->getOwnerTexture();
		nlassert(gltext && text);

		// sort by upload format and texture category
		CTextureDebugKey	infoKey;
		infoKey.UpLoadFormat= text->getUploadFormat();
		nlassert(infoKey.UpLoadFormat<ITexture::UploadFormatCount);
		infoKey.Category= text->getTextureCategory();

		// get the shareName
		string	shareName;
		if(text->supportSharing())
			shareName= toLowerAscii(text->getShareName());
		else
			shareName= "Not Shared";

		// only if not already append to the set
		if(texSet.insert(gltext).second)
		{
			uint	memCost= gltext->getTextureMemoryUsed();
			totalSize+= memCost;
			string	typeStr= typeid(*text).name();
			strFindReplace(typeStr, "class NL3D::", string());
			tempInfo[infoKey].push_back(CTextureDebugInfo());
			tempInfo[infoKey].back().Line= toString("Type: %15s. ShareName: %s. Size: %d Ko",
				typeStr.c_str(),
				shareName.c_str(),
				memCost/1024);
			tempInfo[infoKey].back().MemoryCost= memCost;
		}
	}

	// For convenience, sort
	map<CTextureDebugKey, vector<CTextureDebugInfo> >::iterator		itCat;
	for(itCat= tempInfo.begin();itCat!= tempInfo.end();itCat++)
		sort(itCat->second.begin(), itCat->second.end());

	// Store into result, appending Tag for each Mo reached. +10* is for extra lines and security
	result.clear();
	result.reserve(texSet.size() + 10*(tempInfo.size()) + totalSize/(1024*1024));

	// copy and add tags
	for(itCat= tempInfo.begin();itCat!= tempInfo.end();itCat++)
	{
		const CTextureDebugKey		&infoKey= itCat->first;
		vector<CTextureDebugInfo>	&infoVect= itCat->second;

		string		strUploadFormat;
		switch(infoKey.UpLoadFormat)
		{
		case	ITexture::Auto: strUploadFormat= ("Format: Auto"); break;
		case	ITexture::RGBA8888: strUploadFormat= ("Format: RGBA8888"); break;
		case	ITexture::RGBA4444: strUploadFormat= ("Format: RGBA4444"); break;
		case	ITexture::RGBA5551: strUploadFormat= ("Format: RGBA5551"); break;
		case	ITexture::RGB888: strUploadFormat= ("Format: RGB888"); break;
		case	ITexture::RGB565: strUploadFormat= ("Format: RGB565"); break;
		case	ITexture::DXTC1: strUploadFormat= ("Format: DXTC1"); break;
		case	ITexture::DXTC1Alpha: strUploadFormat= ("Format: DXTC1Alpha"); break;
		case	ITexture::DXTC3: strUploadFormat= ("Format: DXTC3"); break;
		case	ITexture::DXTC5: strUploadFormat= ("Format: DXTC5"); break;
		case	ITexture::Luminance: strUploadFormat= ("Format: Luminance"); break;
		case	ITexture::Alpha: strUploadFormat= ("Format: Alpha"); break;
		case	ITexture::AlphaLuminance: strUploadFormat= ("Format: AlphaLuminance"); break;
		case	ITexture::DsDt: strUploadFormat= ("Format: DsDt"); break;
		default: strUploadFormat= toString("Format??: %d", infoKey.UpLoadFormat); break;
		}

		// header info
		result.push_back(toString("**** %s. %s ****", infoKey.Category?infoKey.Category->Name.c_str():"",
			strUploadFormat.c_str()) );

		// display stats for this format
		uint	tagTotal= 0;
		uint	curTotal= 0;
		for(uint j=0;j<infoVect.size();j++)
		{
			result.push_back(infoVect[j].Line);
			tagTotal+= infoVect[j].MemoryCost;
			curTotal+= infoVect[j].MemoryCost;
			if(tagTotal>=1024*1024)
			{
				result.push_back(toString("---- %.1f Mo", float(curTotal)/(1024*1024)));
				tagTotal= 0;
			}
		}
		// append last line?
		if(tagTotal!=0)
			result.push_back(toString("---- %.1f Mo", float(curTotal)/(1024*1024)));
	}

	// append the total
	result.push_back(toString("**** Total ****"));
	result.push_back(toString("Total: %d Ko", totalSize/1024));
}

// ***************************************************************************
bool IDriver::keepWindowOnMonitors(const std::vector<NLMISC::CRect> &monitors, sint32 &x, sint32 &y, uint32 width, uint32 height)
{
	if (monitors.empty() || width == 0 || height == 0)
		return false;

	// the strip along the top edge of the window, where its title bar is, and the grip: how much of that strip
	// has to be on a monitor for the mouse to move the window
	const sint64 stripHeight = std::min((sint64)height, (sint64)32);
	const sint64 gripWidth = std::min((sint64)width, (sint64)48);
	const sint64 gripHeight = std::min(stripHeight, (sint64)8);

	for (size_t i = 0; i < monitors.size(); ++i)
	{
		const CRect &monitor = monitors[i];

		// a window that covers the whole monitor is where it is wanted, with its title bar above the monitor
		// (a client area as large as the screen)
		if ((sint64)x <= (sint64)monitor.X && (sint64)x + (sint64)width >= (sint64)monitor.X + (sint64)monitor.Width
		    && (sint64)y <= (sint64)monitor.Y && (sint64)y + (sint64)height >= (sint64)monitor.Y + (sint64)monitor.Height)
			return false;

		sint64 left = std::max((sint64)x, (sint64)monitor.X);
		sint64 right = std::min((sint64)x + (sint64)width, (sint64)monitor.X + (sint64)monitor.Width);
		sint64 top = std::max((sint64)y, (sint64)monitor.Y);
		sint64 bottom = std::min((sint64)y + stripHeight, (sint64)monitor.Y + (sint64)monitor.Height);
		if (right - left >= gripWidth && bottom - top >= gripHeight)
			return false;
	}

	// centered on the first monitor; a window larger than the monitor starts at the corner of the monitor
	const CRect &first = monitors[0];
	x = first.X + std::max((sint32)0, ((sint32)first.Width - (sint32)width) / 2);
	y = first.Y + std::max((sint32)0, ((sint32)first.Height - (sint32)height) / 2);
	return true;
}

#ifdef NL_OS_WINDOWS

// ***************************************************************************
static BOOL CALLBACK addMonitorWorkArea(HMONITOR monitor, HDC /* dc */, LPRECT /* rect */, LPARAM param)
{
	std::vector<NLMISC::CRect> *monitors = (std::vector<NLMISC::CRect> *)param;
	MONITORINFO info;
	info.cbSize = sizeof(info);
	if (GetMonitorInfoW(monitor, &info))
	{
		NLMISC::CRect area(info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left, info.rcWork.bottom - info.rcWork.top);
		if (info.dwFlags & MONITORINFOF_PRIMARY)
			monitors->insert(monitors->begin(), area);
		else
			monitors->push_back(area);
	}
	return TRUE;
}

// ***************************************************************************
void IDriver::getMonitorWorkAreas(std::vector<NLMISC::CRect> &monitors)
{
	monitors.clear();
	EnumDisplayMonitors(NULL, NULL, addMonitorWorkArea, (LPARAM)&monitors);
}

#endif // NL_OS_WINDOWS

// ***************************************************************************

// ***************************************************************************
// The driver report

namespace {

/// How many warnings of a refused display the report keeps as the reason: the last ones
const size_t s_MaxFailureWarnings = 8;

/// Keeps the warnings that the thread of a setDisplay logs while it runs
class CDisplayWarnings : public NLMISC::IDisplayer
{
public:
	CDisplayWarnings()
	    : NLMISC::IDisplayer("DRIVER_REPORT")
	    , m_ThreadId(NLMISC::getThreadId())
	{
	}

	/// The warnings, one on a line
	std::string getText() const
	{
		std::string text;
		for (size_t i = 0; i < m_Lines.size(); ++i)
		{
			if (i)
				text += "\n";
			text += m_Lines[i];
		}
		return text;
	}

protected:
	virtual void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) NL_OVERRIDE
	{
		if (args.ThreadId != m_ThreadId || message == nullptr)
			return;
		std::string line = CDriverReport::trimLineEnd(message);
		if (line.empty())
			return;
		// an extension that a driver looks for and does without is no reason of a refusal
		if (line.find("extension '") != std::string::npos && line.find("' was not found") != std::string::npos)
			return;
		if (m_Lines.size() == s_MaxFailureWarnings)
			m_Lines.erase(m_Lines.begin());
		m_Lines.push_back(line);
	}

private:
	size_t m_ThreadId;
	std::vector<std::string> m_Lines;
};

/// The profiles of the programs, with the names the report gives them
struct CProfileName
{
	IProgram::TProfile Profile;
	const char *Name;
};

// clang-format off
const CProfileName s_VertexProfiles[] = {
	{ IProgram::nelvp, "nelvp" }, { IProgram::vs_1_1, "vs_1_1" }, { IProgram::vs_2_0, "vs_2_0" },
	{ IProgram::arbvp1, "arbvp1" }, { IProgram::vp30, "vp30" }, { IProgram::vp40, "vp40" }, { IProgram::gp4vp, "gp4vp" }, { IProgram::gp5vp, "gp5vp" },
	{ IProgram::glsl330v, "glsl330v" }, { IProgram::glsl300esv, "glsl300esv" }, { IProgram::glsl3vi, "glsl3vi" }
};
const CProfileName s_PixelProfiles[] = {
	{ IProgram::ps_1_1, "ps_1_1" }, { IProgram::ps_1_2, "ps_1_2" }, { IProgram::ps_1_3, "ps_1_3" }, { IProgram::ps_1_4, "ps_1_4" }, { IProgram::ps_2_0, "ps_2_0" },
	{ IProgram::arbfp1, "arbfp1" }, { IProgram::fp40, "fp40" }, { IProgram::gp4fp, "gp4fp" }, { IProgram::gp5fp, "gp5fp" },
	{ IProgram::glsl330f, "glsl330f" }, { IProgram::glsl300esf, "glsl300esf" }
};
const CProfileName s_GeometryProfiles[] = {
	{ IProgram::gp4gp, "gp4gp" }, { IProgram::gp5gp, "gp5gp" }, { IProgram::glsl330g, "glsl330g" }
};
// clang-format on

/// The profiles of a list that the driver takes, by their names; stage is VertexProgram, PixelProgram, or ProgramNb
/// for the geometry programs
std::string listProfiles(const IDriver &driver, IDriver::TProgram stage, const CProfileName *names, size_t count)
{
	std::string list;
	for (size_t i = 0; i < count; ++i)
	{
		bool supported;
		if (stage == IDriver::VertexProgram)
			supported = driver.supportVertexProgram(names[i].Profile);
		else if (stage == IDriver::PixelProgram)
			supported = driver.supportPixelProgram(names[i].Profile);
		else
			supported = driver.supportGeometryProgram(names[i].Profile);
		if (!supported)
			continue;
		if (!list.empty())
			list += " ";
		list += names[i].Name;
	}
	return list.empty() ? std::string("none") : list;
}

/// The name of a profile as the report gives it, its number where it has none
std::string profileName(IProgram::TProfile profile)
{
	const CProfileName *const tables[3] = { s_VertexProfiles, s_PixelProfiles, s_GeometryProfiles };
	const size_t counts[3] = { sizeof(s_VertexProfiles) / sizeof(s_VertexProfiles[0]), sizeof(s_PixelProfiles) / sizeof(s_PixelProfiles[0]),
		sizeof(s_GeometryProfiles) / sizeof(s_GeometryProfiles[0]) };
	for (size_t t = 0; t < 3; ++t)
	{
		for (size_t i = 0; i < counts[t]; ++i)
		{
			if (tables[t][i].Profile == profile)
				return tables[t][i].Name;
		}
	}
	return NLMISC::toString("0x%08x", (uint32)profile);
}

bool lessKind(const CDriverReportEntry &a, const CDriverReportEntry &b)
{
	return a.Kind < b.Kind;
}

} // anonymous namespace

// ***************************************************************************
void IDriver::setNoSourceTaken(IProgram *program, TProgram stage, const IProgram::TProfile *taken, uint count)
{
	// the program by its sources, the name of each where it has one, and its profile
	std::string sources;
	for (size_t i = 0; i < program->getSourceNb(); ++i)
	{
		const IProgram::CSource *source = program->getSource(i);
		if (!sources.empty())
			sources += ", ";
		if (!source->DisplayName.empty())
			sources += "'" + source->DisplayName + "' ";
		sources += "(" + profileName(source->Profile) + ")";
	}
	if (sources.empty())
		sources = "without sources";
	std::string takenNames;
	for (uint i = 0; i < count; ++i)
	{
		if (!takenNames.empty())
			takenNames += " ";
		takenNames += profileName(taken[i]);
	}
	if (takenNames.empty())
		takenNames = "none";
	nlwarning("%s: the %s program %s is not built, it has no source of a profile this display takes (%s)", getDriverInformation(),
	    stage == VertexProgram ? "vertex" : "pixel", sources.c_str(), takenNames.c_str());
	setCompileFailed(program);
}

// ***************************************************************************
IDriver::CDisplayReportScope::CDisplayReportScope(IDriver &driver)
    : m_Driver(driver)
    , m_Outer(driver.m_ReportScope)
    , m_Warnings(nullptr)
    , m_Log(nullptr)
{
	// a setDisplay that calls another one of the driver is one display
	if (m_Outer != nullptr)
		return;
	m_Driver.m_ReportScope = this;
	m_Driver.m_Report.clear();
	// The logs may not be there yet (a driver that is linked into the program and has logged nothing so far). The
	// warnings are taken whatever the application filters out of its log: the reason of a refusal is among them.
	NLMISC::createDebug();
	m_Log = NLMISC::WarningLog;
	m_Warnings = new CDisplayWarnings();
	m_Log->addDisplayer(m_Warnings, true);
}

// ***************************************************************************
IDriver::CDisplayReportScope::~CDisplayReportScope()
{
	if (m_Outer != nullptr)
		return;
	m_Log->removeDisplayer(m_Warnings);
	if (m_Driver.m_Report.DisplayState != CDriverReport::DisplayStarted)
	{
		m_Driver.m_Report.DisplayState = CDriverReport::DisplayRefused;
		m_Driver.m_Report.DisplayFailure = static_cast<CDisplayWarnings *>(m_Warnings)->getText();
	}
	delete m_Warnings;
	m_Driver.m_ReportScope = nullptr;
}

// ***************************************************************************
void IDriver::CDisplayReportScope::started()
{
	if (m_Outer != nullptr)
		m_Outer->started();
	else
		m_Driver.m_Report.DisplayState = CDriverReport::DisplayStarted;
}

// ***************************************************************************
void IDriver::recordDecision(const char *key, const char *label, const std::string &value, const std::string &reason, bool warning)
{
	m_Report.add(CDriverReportEntry::Decision, key, label, value, reason);
	if (warning)
		nlwarning("3D: %s: %s%s%s%s", label, value.c_str(), reason.empty() ? "" : " (", reason.c_str(), reason.empty() ? "" : ")");
	else
		nlinfo("3D: %s: %s%s%s%s", label, value.c_str(), reason.empty() ? "" : " (", reason.c_str(), reason.empty() ? "" : ")");
}

// ***************************************************************************
void IDriver::recordReportEntry(CDriverReportEntry::TKind kind, const char *key, const char *label, const std::string &value, const std::string &reason)
{
	m_Report.add(kind, key, label, value, reason);
}

// ***************************************************************************
void IDriver::recordExtensions(const std::vector<std::string> &lists)
{
	m_Report.setExtensions(lists);
}

// ***************************************************************************
void IDriver::getDriverReport(CDriverReport &report)
{
	// the driver, then what the display recorded: its state, the choices of the driver, what the driver said of its
	// device
	report.clear();
	report.add(CDriverReportEntry::Identity, "driver", "NeL driver", getDriverInformation());
	report.DisplayState = m_Report.DisplayState;
	report.DisplayFailure = m_Report.DisplayFailure;
	report.Entries.insert(report.Entries.end(), m_Report.Entries.begin(), m_Report.Entries.end());
	report.Extensions = m_Report.Extensions;

	if (report.DisplayState == CDriverReport::DisplayStarted)
	{
		// *** What the application gets: the parts of the rendering that the engine and the game switch on what
		// the driver tells. Each line is the test the engine makes.

		// CBloomEffect, and the bloom of the game
		const bool bloom = supportBloomEffect();
		report.addYesNo(CDriverReportEntry::Feature, "bloom", "Bloom", bloom,
		    bloom ? "" : "the driver cannot draw the scene into a texture and filter it on this device");

		// CFXAA draws when the driver has the render targets of the bloom, textures of any size, and one of the
		// profiles its pixel program is written in
		const bool anySize = supportNonPowerOfTwoTextures();
		const bool fxaaProgram = supportPixelProgram(IProgram::glsl300esf) || supportPixelProgram(IProgram::glsl330f)
		    || supportPixelProgram(IProgram::arbfp1) || supportPixelProgram(IProgram::ps_2_0);
		const bool fxaa = bloom && anySize && fxaaProgram;
		const char *fxaaReason = "";
		if (!bloom)
			fxaaReason = "needs what the bloom needs";
		else if (!anySize)
			fxaaReason = "needs textures whose sizes are not powers of two";
		else if (!fxaaProgram)
			fxaaReason = "the driver takes none of the pixel programs of the filter (glsl300esf, glsl330f, arbfp1, ps_2_0)";
		report.addYesNo(CDriverReportEntry::Feature, "fxaa", "FXAA antialiasing", fxaa, fxaaReason);

		// CSkeletonModel and CMeshMRM skin and geomorph on the graphics card with a program insert and the bones in
		// a uniform block (UDriver::supportGPUSkinning)
		const bool programInserts = supportVertexProgram(IProgram::glsl3vi);
		const bool largeBlocks = supportLargeUBOArrays();
		report.addYesNo(CDriverReportEntry::Feature, "gpu_skinning", "GPU skinning", programInserts && largeBlocks,
		    (programInserts && largeBlocks) ? "" : (!programInserts ? "the characters are skinned on the processor: the driver has no vertex program inserts (glsl3vi)" : "the characters are skinned on the processor: large arrays in uniform blocks are too slow on this device"));

		// CWaterModel draws the water flat, with its texture only, without it
		const bool waterShader = supportWaterShader();
		report.addYesNo(CDriverReportEntry::Feature, "water_shader", "Water with waves and reflections", waterShader,
		    waterShader ? "" : "the water is drawn flat, with its environment map as a texture");

		// CWaterReflectionManager draws the scene into the reflection only when the vertex programs clip
		const bool clip = supportVertexProgramClipPlanes();
		report.addYesNo(CDriverReportEntry::Feature, "water_scene_reflections", "Water that reflects the scene", waterShader && clip,
		    (waterShader && clip) ? "" : (waterShader ? "the water reflects its environment map: the vertex programs of this device do not clip" : "needs the water with waves and reflections"));

		// CMeshVPPerPixelLight, for a device that runs the vertex programs itself, with or without specular as the
		// mesh asks; and the materials with the per pixel lighting shaders
		const bool pplPrograms = !isVertexProgramEmulated();
		const bool pplSpecular = pplPrograms && supportPerPixelLighting(true);
		const bool pplNoSpecular = pplPrograms && supportPerPixelLighting(false);
		if (pplSpecular && pplNoSpecular)
			report.add(CDriverReportEntry::Feature, "per_pixel_lighting", "Per-pixel lighting of the meshes made for it", "yes");
		else if (pplSpecular)
			report.add(CDriverReportEntry::Feature, "per_pixel_lighting", "Per-pixel lighting of the meshes made for it", "with specular only",
			    "the meshes that ask for it without specular are lit per vertex instead");
		else if (pplNoSpecular)
			report.add(CDriverReportEntry::Feature, "per_pixel_lighting", "Per-pixel lighting of the meshes made for it", "without specular",
			    "the meshes that ask for it with specular are lit per vertex instead");
		else
			report.add(CDriverReportEntry::Feature, "per_pixel_lighting", "Per-pixel lighting of the meshes made for it", "no", "these meshes are lit per vertex instead");

		// CFlareModel does not draw without the queries: reading the depth buffer back is too slow
		const bool queries = supportOcclusionQuery();
		report.addYesNo(CDriverReportEntry::Feature, "lens_flares", "Lens flares", queries,
		    queries ? "" : "the flares are not drawn: the device has no occlusion queries");

		// CLandscape draws with its vertex programs when the device runs them itself, and the vegetation needs them
		// and large enough vertex buffers
		const bool landscapePrograms = !isVertexProgramEmulated() && supportVertexProgram(IProgram::nelvp);
		report.addYesNo(CDriverReportEntry::Feature, "landscape_vertex_programs", "Landscape drawn with vertex programs", landscapePrograms,
		    landscapePrograms ? "" : "the landscape is transformed on the processor, which is slower");
		const bool vegetation = landscapePrograms && getMaxVerticesByVertexBufferHard() >= (uint)NL3D_LANDSCAPE_VEGETABLE_MAX_AGP_VERTEX_MAX;
		report.addYesNo(CDriverReportEntry::Feature, "micro_vegetation", "Micro-vegetation", vegetation,
		    vegetation ? "" : (landscapePrograms ? "the vertex buffers of the device are too small for it" : "needs the landscape drawn with vertex programs"));

		// the particles that bend what is behind them (CPSMultiTexturedParticle), else drawn without the effect
		const bool bumpParticles = supportTextureAddrMode(CMaterial::OffsetTexture) || supportEMBM();
		report.addYesNo(CDriverReportEntry::Feature, "particle_bump", "Particles with environment bump mapping", bumpParticles,
		    bumpParticles ? "" : "these particles are drawn with their alternate texture, without the effect");

		// the gamma, contrast and luminosity of the game
		const bool monitorColors = supportMonitorColorProperties();
		report.addYesNo(CDriverReportEntry::Feature, "monitor_colors", "Gamma, contrast and luminosity", monitorColors,
		    monitorColors ? "" : "the settings of the game have no effect");

		// *** What the device and the driver can do
		report.add(CDriverReportEntry::Capability, "vertex_program_profiles", "Vertex program profiles", listProfiles(*this, IDriver::VertexProgram, s_VertexProfiles, sizeof(s_VertexProfiles) / sizeof(s_VertexProfiles[0])));
		report.add(CDriverReportEntry::Capability, "pixel_program_profiles", "Pixel program profiles", listProfiles(*this, IDriver::PixelProgram, s_PixelProfiles, sizeof(s_PixelProfiles) / sizeof(s_PixelProfiles[0])));
		report.add(CDriverReportEntry::Capability, "geometry_program_profiles", "Geometry program profiles", listProfiles(*this, IDriver::ProgramNb, s_GeometryProfiles, sizeof(s_GeometryProfiles) / sizeof(s_GeometryProfiles[0])));
		report.addYesNo(CDriverReportEntry::Capability, "vertex_programs_emulated", "Vertex programs run on the processor", isVertexProgramEmulated());
		report.addYesNo(CDriverReportEntry::Capability, "builtin_uniform_blocks", "Uniform blocks of the engine in user programs", supportBuiltinUBO());
		if (programInserts || supportBuiltinUBO())
			report.addYesNo(CDriverReportEntry::Capability, "large_uniform_block_arrays", "Large arrays in uniform blocks", largeBlocks);
		report.addYesNo(CDriverReportEntry::Capability, "non_power_of_two_textures", "Textures of any size", anySize);
		report.addYesNo(CDriverReportEntry::Capability, "occlusion_queries", "Occlusion queries", queries);
		report.addYesNo(CDriverReportEntry::Capability, "vertex_program_clip_planes", "Clip planes with vertex programs", clip);
		report.addYesNo(CDriverReportEntry::Capability, "world_space_per_pixel_lighting", "Per-pixel lighting in world space", supportWorldSpacePPL());
		report.addYesNo(CDriverReportEntry::Capability, "cloud_single_pass", "Clouds drawn in one pass", supportCloudRenderSinglePass());
		report.addYesNo(CDriverReportEntry::Capability, "texture_shaders", "Texture shaders", supportTextureShaders());
		report.addYesNo(CDriverReportEntry::Capability, "embm", "Environment map bump mapping", supportEMBM());
		report.addYesNo(CDriverReportEntry::Capability, "mad_operator", "Multiply-add texture operator", supportMADOperator());
		report.addYesNo(CDriverReportEntry::Capability, "blend_constant_color", "Constant blend colour", supportBlendConstantColor());
		report.addYesNo(CDriverReportEntry::Capability, "blend_constant_alpha", "Constant blend alpha (the fade of a level of detail)", supportBlendConstantAlpha());
		report.addYesNo(CDriverReportEntry::Capability, "vertex_program_double_sided_color", "Two-sided colours from vertex programs", supportVertexProgramDoubleSidedColor());
		report.addYesNo(CDriverReportEntry::Capability, "vertex_buffer_hard", "Vertex buffers in the memory of the device", supportVertexBufferHard());
		report.addYesNo(CDriverReportEntry::Capability, "volatile_vertex_buffers", "Volatile vertex buffers", supportVolatileVertexBuffer());
		report.addYesNo(CDriverReportEntry::Capability, "index_offset", "Index offset in draw calls", supportIndexOffset());
		report.addYesNo(CDriverReportEntry::Capability, "triple_buffer_pipeline", "Frames pipelined over three buffers", isTripleBufferPipelined());

		// *** The numbers that bound what is drawn
		report.addNumber(CDriverReportEntry::Limit, "texture_stages", "Texture stages of a material", getNbTextureStages());
		const uint lightTable = getMaxLightTableSize();
		if (lightTable == (uint)~0)
			report.add(CDriverReportEntry::Limit, "light_table_size", "Lights of the scene in the light table", "no limit");
		else
			report.addNumber(CDriverReportEntry::Limit, "light_table_size", "Lights of the scene in the light table", lightTable);
		report.addNumber(CDriverReportEntry::Limit, "lights", "Lights on a model at a time", getMaxLight());
		const uint anisotropy = getAnisotropicFilterMaximum();
		if (anisotropy == 0)
			report.add(CDriverReportEntry::Limit, "anisotropic_filter_maximum", "Anisotropic filter", "none");
		else
			report.add(CDriverReportEntry::Limit, "anisotropic_filter_maximum", "Anisotropic filter", NLMISC::toString("up to %ux", anisotropy));
		// (the number the landscape asks before it grows its vegetation, whatever memory the buffers are in)
		const uint maxVertices = getMaxVerticesByVertexBufferHard();
		const char *verticesReason = supportVertexBufferHard() ? "" : (maxVertices == 0 ? "the driver has no vertex buffers in the memory of the device" : "in main memory: the driver has no vertex buffers in the memory of the device");
		if (maxVertices == 0)
			report.add(CDriverReportEntry::Limit, "vertex_buffer_vertices", "Vertices in a vertex buffer", "none", verticesReason);
		else if (maxVertices == std::numeric_limits<uint32>::max())
			report.add(CDriverReportEntry::Limit, "vertex_buffer_vertices", "Vertices in a vertex buffer", "no limit", verticesReason);
		else
			report.addNumber(CDriverReportEntry::Limit, "vertex_buffer_vertices", "Vertices in a vertex buffer", maxVertices, verticesReason);

		// what only the driver knows
		fillDriverReport(report);
	}

	// by kind, each kind in the order the lines were added
	std::stable_sort(report.Entries.begin(), report.Entries.end(), lessKind);
}
}
