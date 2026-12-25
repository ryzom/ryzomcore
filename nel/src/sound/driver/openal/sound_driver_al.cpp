// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2012-2014  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopenal.h"
#include "sound_driver_al.h"
#include "buffer_al.h"
#include "listener_al.h"
#include "source_al.h"
#include "ext_al.h"
#include "effect_al.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace std;
using namespace NLMISC;

namespace NLSOUND
{

// Currently, the OpenAL headers are different between Windows and Linux versions !
// AL_INVALID_XXXX are part of the spec, though.
/*#ifdef NL_OS_UNIX
#define AL_INVALID_ENUM AL_ILLEGAL_ENUM
#define AL_INVALID_OPERATION AL_ILLEGAL_COMMAND
#endif*/


#ifdef NL_DEBUG
// Test error in debug mode
void alTestError()
{
	ALuint errcode = alGetError();
	switch (errcode)
	{
	case AL_NO_ERROR : break;
	case AL_INVALID_NAME: nlerror("OpenAL: Invalid name");
	case AL_INVALID_ENUM: nlerror("OpenAL: Invalid enum");
	case AL_INVALID_VALUE: nlerror("OpenAL: Invalid value");
	case AL_INVALID_OPERATION: nlerror("OpenAL: Invalid operation");
	case AL_OUT_OF_MEMORY: nlerror("OpenAL: Out of memory");
	default: nlerror("OpenAL: Unknown error %x", errcode);
	}
}
#endif

#if !FINAL_VERSION
void alTestWarning(const char *src)
{
	ALuint errcode = alGetError();
	switch (errcode)
	{
	case AL_NO_ERROR: break;
	case AL_INVALID_NAME: nlwarning("AL: Invalid Name parameter passed to AL call (%s)", src); break;
	case AL_INVALID_ENUM: nlwarning("AL: Invalid parameter passed to AL call (%s)", src); break;
	case AL_INVALID_VALUE: nlwarning("AL: Invalid enum parameter value (%s)", src); break;
	case AL_INVALID_OPERATION: nlwarning("AL: Illegal call (%s)", src); break;
	case AL_OUT_OF_MEMORY: nlerror("AL: Out of memory (%s)", src); break;
	}
}
#endif

#define INITIAL_BUFFERS 8
#define INITIAL_SOURCES 8
#define BUFFER_ALLOC_RATE 8
#define SOURCE_ALLOC_RATE 8

#define ROLLOFF_FACTOR_DEFAULT 1.0f

// Time between two attempts to reopen the output device, in ms
static const NLMISC::TTime s_ReopenInterval = 1000;
// Attempts to reopen a lost device that follow the loss and each device event of the library at that pace.
// More than one, because a device that was just added may not open at once.
static const uint s_ReopenAttempts = 5;
// Time between two attempts after those, where the library tells device events, in ms
static const NLMISC::TTime s_ReopenIdleInterval = 10000;
// The events of ALC_SOFT_system_events that the driver asks for
static const ALCenum s_DeviceEvents[] = { ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT, ALC_EVENT_TYPE_DEVICE_ADDED_SOFT };

#ifndef NL_STATIC

class CSoundDriverALNelLibrary : public NLMISC::INelLibrary
{
	void onLibraryLoaded(bool /* firstTime */) { }
	void onLibraryUnloaded(bool /* lastTime */) { }
};
NLMISC_DECL_PURE_LIB(CSoundDriverALNelLibrary)

#endif /* #ifndef NL_STATIC */

/*
 * Sound driver instance creation
 */
#ifdef NL_OS_WINDOWS
#ifdef NL_COMP_MINGW
#ifndef NL_STATIC
extern "C"
{
#endif
#endif
// ******************************************************************

#ifdef NL_STATIC
ISoundDriver* createISoundDriverInstanceOpenAl
#else
__declspec(dllexport) ISoundDriver *NLSOUND_createISoundDriverInstance
#endif
	(ISoundDriver::IStringMapperProvider *stringMapper)
{
	return new CSoundDriverAL(stringMapper);
}

// ******************************************************************

#ifdef NL_STATIC
uint32 interfaceVersionOpenAl()
#else
__declspec(dllexport) uint32 NLSOUND_interfaceVersion()
#endif
{
	return ISoundDriver::InterfaceVersion;
}

// ******************************************************************

#ifdef NL_STATIC
void outputProfileOpenAl
#else
__declspec(dllexport) void NLSOUND_outputProfile
#endif
	(string &out)
{
	CSoundDriverAL::getInstance()->writeProfile(out);
}

// ******************************************************************

#ifdef NL_STATIC
ISoundDriver::TDriver getDriverTypeOpenAl()
#else
__declspec(dllexport) ISoundDriver::TDriver NLSOUND_getDriverType()
#endif
{
	return ISoundDriver::DriverOpenAl;
}

// ******************************************************************
#ifdef NL_COMP_MINGW
#ifndef NL_STATIC
}
#endif
#endif
#elif defined (NL_OS_UNIX)

#ifndef NL_STATIC
extern "C"
{
#endif

#ifdef NL_STATIC
ISoundDriver* createISoundDriverInstanceOpenAl(ISoundDriver::IStringMapperProvider *stringMapper)
#else
ISoundDriver* NLSOUND_createISoundDriverInstance(ISoundDriver::IStringMapperProvider *stringMapper)
#endif
{
	return new CSoundDriverAL(stringMapper);
}

uint32 NLSOUND_interfaceVersion ()
{
	return ISoundDriver::InterfaceVersion;
}

#ifndef NL_STATIC
}
#endif

#endif // NL_OS_UNIX

/*
 * Constructor
 */
CSoundDriverAL::CSoundDriverAL(ISoundDriver::IStringMapperProvider *stringMapper) 
: _StringMapper(stringMapper), _AlDevice(nullptr)
    , _AlContext(nullptr)
    , m_DeviceLost(false)
    , m_EventCallback(false)
    , m_DeviceEvents(false)
    , m_ReopenAttempts(0)
    , m_ReopenTime(0)
    , m_DefaultDeviceChanged(0)
    , m_DeviceAdded(0)
    , 
_NbExpBuffers(0), _NbExpSources(0), _RolloffFactor(1.f)
{
	alExtInit();
}

/*
 * Destructor
 */
CSoundDriverAL::~CSoundDriverAL()
{
	// WARNING: Only internal resources are released here, 
	// the created instances must still be released by the user!

	// The event callback is given this driver, so it is taken away first. The library calls it while it holds
	// the lock that setting it takes: when this returns no call is running and none follows.
	if (m_EventCallback)
	{
		AlcEventCallbackSoft(nullptr, nullptr);
		AlcEventControlSoft((ALCsizei)sizeofarray(s_DeviceEvents), s_DeviceEvents, ALC_FALSE);
		m_EventCallback = false;
	}
	
	// Remove the allocated (but not exported) source and buffer names-
	// Release internal resources of all remaining ISource instances
	if (!_Sources.empty())
	{
		nlwarning("AL: _Sources.size(): '%u'", (uint32)_Sources.size());
		set<CSourceAL *>::iterator it(_Sources.begin()), end(_Sources.end());
		for (; it != end; ++it) (*it)->release(); // CSourceAL will be deleted by user
		_Sources.clear();
	}
	if (!_Buffers.empty()) alDeleteBuffers(compactAliveNames(_Buffers, alIsBuffer), &*_Buffers.begin());	
	// Release internal resources of all remaining IEffect instances
	if (!_Effects.empty())
	{
		nlwarning("AL: _Effects.size(): '%u'", (uint32)_Effects.size());
		set<CEffectAL *>::iterator it(_Effects.begin()), end(_Effects.end());
		for (; it != end; ++it) (*it)->release(); // CEffectAL will be deleted by user
		_Effects.clear();
	}

	// OpenAL exit
	if (_AlContext) { alcDestroyContext(_AlContext); _AlContext = nullptr; }
	if (_AlDevice) { alcCloseDevice(_AlDevice); _AlDevice = nullptr; }
}

/// Return a list of available devices for the user. The value at index 0 is empty, and is used for automatic device selection.
void CSoundDriverAL::getDevices(std::vector<std::string> &devices)
{
	devices.push_back(""); // empty

	if (AlEnumerateAllExt)
	{	
		const ALchar* deviceNames = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
		// const ALchar* defaultDevice = NULL;
		if (!deviceNames || !*deviceNames)
		{
			nldebug("AL: No audio devices");
		}
		else
		{
			nldebug("AL: Listing devices: ");
			while(deviceNames && *deviceNames)
			{
				nldebug("AL:   - %s", deviceNames);
				devices.push_back(deviceNames);
				deviceNames += strlen(deviceNames) + 1;
			}
		}
	}
	else
	{
		nldebug("AL: ALC_ENUMERATE_ALL_EXT not present");
	}
}

static const ALchar *getDeviceInternal(const std::string &device)
{
	if (device.empty()) return nullptr;
	if (AlEnumerateAllExt)
	{	
		const ALchar* deviceNames = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
		if (!deviceNames || !*deviceNames)
		{
			nldebug("AL: No audio devices");
		}
		else
		{
			while (deviceNames && *deviceNames)
			{
				if (!strcmp(deviceNames, device.c_str()))
					return deviceNames;
				deviceNames += strlen(deviceNames) + 1;
			}
		}
	}
	else
	{
		nldebug("AL: ALC_ENUMERATE_ALL_EXT not present");
	}
	nldebug("AL: Device '%s' not found", device.c_str());
	return nullptr;
}

/// The device that is open, by its name of getDevices() if the devices are listed.
std::string CSoundDriverAL::getDeviceName() const
{
	if (!_AlDevice)
		return std::string();
	// asked of a device, the list of all devices is the name of that one
	const ALchar *name = alcGetString(_AlDevice, AlEnumerateAllExt ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER);
	if (!name)
	{
		nlwarning("AL: The device that is open has no name");
		return std::string();
	}
	return name;
}

/// Initialize the driver with a user selected device. If device.empty(), the default or most appropriate device is used.
void CSoundDriverAL::initDevice(const std::string &device, ISoundDriver::TSoundOptions options)
{
	// list of supported options in this driver
	// no adpcm, no manual rolloff (for now)
	const sint supportedOptions = 
		OptionSoftwareBuffer
		| OptionManualRolloff
		| OptionLocalBufferCopy
		| OptionHasBufferStreaming
		| OptionReverbEffect
		| OptionFilterEffect;

	// list of forced options in this driver
	const sint forcedOptions = 0;

	// set the options
	_Options = (TSoundOptions)(((sint)options & supportedOptions) | forcedOptions);
	
	/* TODO: multichannel */

	// OpenAL initialization
	const ALchar *dev = getDeviceInternal(device);
	// A device that is asked by a name of the driver stays the output, also when it is lost. Without a name,
	// and with one the driver does not know, the default device is opened, and the output follows it.
	m_ChosenDevice = dev ? device : std::string();
	if (!dev) dev = alcGetString(nullptr, ALC_DEFAULT_DEVICE_SPECIFIER);
	nldebug("AL: Opening device: '%s'", dev == nullptr ? "NULL" : dev);
	_AlDevice = alcOpenDevice(dev);
	if (!_AlDevice) throw ESoundDriver("AL: Failed to open device");
	nldebug("AL: ALC_DEVICE_SPECIFIER: '%s'", alcGetString(_AlDevice, ALC_DEVICE_SPECIFIER));
	//int attrlist[] = { ALC_FREQUENCY, 48000,
	//                   ALC_MONO_SOURCES, 12, 
	//                   ALC_STEREO_SOURCES, 4, 
	//                   ALC_INVALID };
	_AlContext = alcCreateContext(_AlDevice, nullptr); // attrlist);
	if (!_AlContext) { alcCloseDevice(_AlDevice); _AlDevice = nullptr; throw ESoundDriver("AL: Failed to create context"); }
	alcMakeContextCurrent(_AlContext);
	alTestError();

	// Display version information
	const ALchar *alversion, *alrenderer, *alvendor, *alext;
	alversion = alGetString(AL_VERSION);
	alrenderer = alGetString(AL_RENDERER);
	alvendor = alGetString(AL_VENDOR);
	alext = alGetString(AL_EXTENSIONS);
	alTestError();
	nldebug("AL: AL_VERSION: '%s', AL_RENDERER: '%s', AL_VENDOR: '%s'", alversion, alrenderer, alvendor);
	nldebug("AL: AL_EXTENSIONS: %s", alext);

	// Load and display extensions
	alExtInitDevice(_AlDevice);
#if EAX_AVAILABLE
	nlinfo("AL: EAX: %s, EAX-RAM: %s, ALC_EXT_EFX: %s", 
		AlExtEax ? "Present" : "Not available", 
		AlExtXRam ? "Present" : "Not available", 
		AlExtEfx ? "Present" : "Not available");
#else
	nldebug("AL: EAX-RAM: %s, ALC_EXT_EFX: %s", 
		AlExtXRam ? "Present" : "Not available", 
		AlExtEfx ? "Present" : "Not available");
#endif
	alTestError();

	// Device events of the library, for a device that it can reopen
	m_DeviceEvents = false;
	if (AlSoftSystemEvents && AlSoftReopenDevice)
	{
		AlcEventCallbackSoft(eventCallback, this);
		m_EventCallback = true;
		if (AlcEventControlSoft((ALCsizei)sizeofarray(s_DeviceEvents), s_DeviceEvents, ALC_TRUE))
		{
			// Not every backend of the library tells both: without one of them a lost device is tried on a timer
			m_DeviceEvents = AlcEventIsSupportedSoft(ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT, ALC_PLAYBACK_DEVICE_SOFT) == ALC_EVENT_SUPPORTED_SOFT
			    && AlcEventIsSupportedSoft(ALC_EVENT_TYPE_DEVICE_ADDED_SOFT, ALC_PLAYBACK_DEVICE_SOFT) == ALC_EVENT_SUPPORTED_SOFT;
		}
		else
		{
			nlwarning("AL: alcEventControlSOFT failed, the output does not follow a new default device and a lost device is tried on a timer");
			AlcEventCallbackSoft(nullptr, nullptr);
			m_EventCallback = false;
		}
	}
	nlinfo("AL: ALC_EXT_disconnect: %s, ALC_SOFT_reopen_device: %s, ALC_SOFT_system_events: %s, device events of the backend: %s",
	    AlExtDisconnect ? "Present" : "Not available",
	    AlSoftReopenDevice ? "Present" : "Not available",
	    AlSoftSystemEvents ? "Present" : "Not available",
	    m_DeviceEvents ? "Yes" : "No");

	nldebug("AL: Max. sources: %u, Max. effects: %u", (uint32)countMaxSources(), (uint32)countMaxEffects());

	// the sources make their filters with EFX calls (source_al.cpp), as the reverb makes its effect
	if (!AlExtEfx && (getOption(OptionReverbEffect) || getOption(OptionFilterEffect)))
	{
		nlwarning("AL: ALC_EXT_EFX is required, environment effects and filters disabled");
		_Options = (TSoundOptions)((uint)_Options & ~(OptionReverbEffect | OptionFilterEffect));
	}
	else if (getOption(OptionReverbEffect))
	{
		if (!countMaxEffects())
		{		
			nlwarning("AL: No effects available, environment effects disabled");
			_Options = (TSoundOptions)((uint)_Options & ~OptionReverbEffect);
		}
	}

	// Choose the I3DL2 model (same as DirectSound3D if not manual)
	if (getOption(OptionManualRolloff)) alDistanceModel(AL_NONE);
	else alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
	alTestError();

	// Initial buffers and sources allocation
	allocateNewItems(alGenBuffers, alIsBuffer, _Buffers, _NbExpBuffers, INITIAL_BUFFERS);
	alTestError();
}

/// Return options that are enabled (including those that cannot be disabled on this driver).
ISoundDriver::TSoundOptions CSoundDriverAL::getOptions()
{
	return _Options;
}

/// Return if an option is enabled (including those that cannot be disabled on this driver).
bool CSoundDriverAL::getOption(ISoundDriver::TSoundOptions option)
{
	return ((uint)_Options & (uint)option) == (uint)option;
}

/*
 * Allocate nb new items
 */
void CSoundDriverAL::allocateNewItems(TGenFunctionAL algenfunc, TTestFunctionAL altestfunc,
									  vector<ALuint>& names, uint index, uint nb )
{
	nlassert( index == names.size() );
	names.resize( index + nb );
	// FIXME assumption about inner workings of std::vector;
	// &(names[...]) only works with "names.size() - nbalive == 1"
	generateItems( algenfunc, altestfunc, nb, &(names[index]) );
}


/*
 * throwGenException
 */
void ThrowGenException( TGenFunctionAL algenfunc )
{
	if ( algenfunc == alGenBuffers )
		throw ESoundDriverGenBuf();
	else if ( algenfunc == alGenSources )
		throw ESoundDriverGenSrc();
	else
		nlstop;
}

/*
 * Generate nb buffers/sources
 */
void CSoundDriverAL::generateItems( TGenFunctionAL algenfunc, TTestFunctionAL altestfunc, uint nb, ALuint *array )
{
	// array is actually a std::vector element address!
	alClearError();
	algenfunc( nb, array );

	// Error handling
	if ( alGetError() != AL_NO_ERROR )
	{
		ThrowGenException( algenfunc );
	}

	// Check buffers
	uint i;
	for ( i=0; i!=nb; i++ )
	{
		if ( ! altestfunc( array[i] ) )
		{
			ThrowGenException( algenfunc );
		}
	}
}

/*
 * Create a sound buffer
 */
IBuffer *CSoundDriverAL::createBuffer()
{
	CBufferAL *buffer = new CBufferAL(createItem(alGenBuffers, alIsBuffer, _Buffers, _NbExpBuffers, BUFFER_ALLOC_RATE));
	return buffer;
}


/*
 * Create a source
 */
ISource *CSoundDriverAL::createSource()
{
	CSourceAL *sourceAl = new CSourceAL(this);
	_Sources.insert(sourceAl);
	return sourceAl;
}

/// Create a reverb effect
IReverbEffect *CSoundDriverAL::createReverbEffect()
{
	IReverbEffect *ieffect = nullptr;
	CEffectAL *effectal = nullptr;
	
	ALuint slot = AL_NONE;
	alClearError();
	alGenAuxiliaryEffectSlots(1, &slot);
	if (alGetError() != AL_NO_ERROR)
	{
		nlwarning("AL: alGenAuxiliaryEffectSlots failed");
		return nullptr;
	}
	
	ALuint effect = AL_NONE;
	alGenEffects(1, &effect);
	if (alGetError() != AL_NO_ERROR)
	{
		nlwarning("AL: alGenEffects failed");
		alDeleteAuxiliaryEffectSlots(1, &slot);
		return nullptr; /* createEffect */
	}

#if EFX_CREATIVE_AVAILABLE
	alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
	if (alGetError() != AL_NO_ERROR)
	{
		nlinfo("AL: Creative Reverb Effect not supported, falling back to standard Reverb Effect");
	}
	else
	{
		alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, effect); alTestError();
		alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_AUXILIARY_SEND_AUTO, AL_TRUE); alTestError(); // auto only for reverb!
		CCreativeReverbEffectAL *eff = new CCreativeReverbEffectAL(this, effect, slot);
		ieffect = static_cast<IReverbEffect *>(eff);
		effectal = static_cast<CEffectAL *>(eff);
		nlassert(ieffect); nlassert(effectal);
		_Effects.insert(effectal);
		return ieffect;
	}
#endif		

	alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
	if (alGetError() != AL_NO_ERROR)
	{
		nlwarning("AL: Reverb Effect not supported");
		alDeleteAuxiliaryEffectSlots(1, &slot);
		alDeleteEffects(1, &effect);
		return nullptr; /* createEffect */
	}
	else
	{
		alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, effect); alTestError();
		alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_AUXILIARY_SEND_AUTO, AL_TRUE); alTestError(); // auto only for reverb!
		CStandardReverbEffectAL *eff = new CStandardReverbEffectAL(this, effect, slot);
		ieffect = static_cast<IReverbEffect *>(eff);
		effectal = static_cast<CEffectAL *>(eff);
		nlassert(ieffect); nlassert(effectal);
		_Effects.insert(effectal);
		return ieffect;
	}
}


static uint getMaxNumSourcesInternal()
{
	ALuint sources[256];
	memset(sources, 0, sizeofarray(sources));
	uint sourceCount = 0;
	
	alGetError();
	
	for (; sourceCount < 256; ++sourceCount)
	{
		alGenSources(1, &sources[sourceCount]);
		if (alGetError() != AL_NO_ERROR)
			break;
	}
	
	alDeleteSources(sourceCount, sources);
	if (alGetError() != AL_NO_ERROR)
	{
		for (uint i = 0; i < 256; i++)
		{
			alDeleteSources(1, &sources[i]);
		}
	}

	alGetError();

	return sourceCount;
}

/// Return the maximum number of sources that can created
uint CSoundDriverAL::countMaxSources()
{
	// ALC_MONO_SOURCES
	// software allows 256 sources (software audio ftw!)
	// cheap openal cards 32, expensive openal cards 128
	// trying to go too high is safely handled anyways
	return getMaxNumSourcesInternal() + (uint)_Sources.size();
}

/// Return the maximum number of effects that can be created, which is only 1 in openal software mode :(
uint CSoundDriverAL::countMaxEffects()
{
	if (!getOption(OptionReverbEffect)) return 0;
	if (!AlExtEfx) return 0;
	ALCint max_auxiliary_sends;
	alcGetIntegerv(_AlDevice, ALC_MAX_AUXILIARY_SENDS, 1, &max_auxiliary_sends);
	return (uint)max_auxiliary_sends;
}

/*
 * Create a sound buffer or a sound source
 */
ALuint CSoundDriverAL::createItem(TGenFunctionAL algenfunc, TTestFunctionAL altestfunc,
								  vector<ALuint>& names, uint& index, uint allocrate)
{
	nlassert( index <= names.size() );
	if ( index == names.size() )
	{
		// Generate new items
		uint nbalive = compactAliveNames( names, altestfunc );
		if ( nbalive == names.size() )
		{
			// Extend vector of names
			// FIXME? assumption about inner workings of std::vector
			allocateNewItems( algenfunc, altestfunc, names, index, allocrate );
		}
		else
		{
			// Take the room of the deleted names
			nlassert(nbalive < names.size());
			index = nbalive;
			// FIXME assumption about inner workings of std::vector;
			// &(names[...]) only works with "names.size() - nbalive == 1"
			generateItems(algenfunc, altestfunc, (uint)names.size() - nbalive, &(names[nbalive]));
		}
	}

	// Return the name of the item
	nlassert( index < names.size() );
	ALuint itemname = names[index];
	index++;
	return itemname;
}


/*
 * Remove names of deleted buffers and return the number of valid buffers
 */
uint CSoundDriverAL::compactAliveNames( vector<ALuint>& names, TTestFunctionAL altestfunc )
{
	vector<ALuint>::iterator iball, ibcompacted;
	for ( iball=names.begin(), ibcompacted=names.begin(); iball!=names.end(); ++iball )
	{
		// iball is incremented every iteration
		// ibcompacted is not incremented if a buffer is not valid anymore
		// deleteItem() leaves AL_NONE, which alIsBuffer() takes for the valid null buffer
		if ( *iball != AL_NONE && altestfunc( *iball ) )
		{
			*ibcompacted = *iball;
			++ibcompacted;
		}
	}
	nlassert( ibcompacted <= names.end() );
	return (uint)(ibcompacted - names.begin());
}


void CSoundDriverAL::commit3DChanges()
{
	// Sync up sources & listener 3d position.
	if (getOption(OptionManualRolloff))
	{
		for (std::set<CSourceAL *>::iterator it(_Sources.begin()), end(_Sources.end()); it != end; ++it)
			(*it)->updateManualRolloff();
	}

	updateDevice();
}

/// True while the output device is lost
bool CSoundDriverAL::isDeviceLost() const
{
	if (!AlExtDisconnect || !_AlDevice)
		return false;
	ALCint connected = ALC_TRUE;
	alcGetIntegerv(_AlDevice, ALC_CONNECTED, 1, &connected);
	return connected == ALC_FALSE;
}

/// Callback of ALC_SOFT_system_events
void ALC_APIENTRY CSoundDriverAL::eventCallback(ALCenum eventType, ALCenum deviceType, ALCdevice * /* device */, ALCsizei /* length */, const ALCchar * /* message */, void *userParam)
{
	// This runs on the thread that tells the library of device changes, while the library holds its event lock
	// and its backend may hold its list of devices, which opening a device takes too. It must not wait for
	// anything: it only leaves word for updateDevice.
	if (deviceType != ALC_PLAYBACK_DEVICE_SOFT)
		return;
	CSoundDriverAL *soundDriver = static_cast<CSoundDriverAL *>(userParam);
	if (eventType == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT)
		soundDriver->m_DefaultDeviceChanged.store(1);
	else if (eventType == ALC_EVENT_TYPE_DEVICE_ADDED_SOFT)
		soundDriver->m_DeviceAdded.store(1);
}

/// Find a lost device and a new default device, and reopen the device when that is due
void CSoundDriverAL::updateDevice()
{
	if (!_AlDevice)
		return;

	bool defaultDeviceChanged = false;
	bool deviceAdded = false;
	if (m_EventCallback)
	{
		defaultDeviceChanged = m_DefaultDeviceChanged.exchange(0) != 0;
		deviceAdded = m_DeviceAdded.exchange(0) != 0;
	}

	if (!m_DeviceLost && isDeviceLost())
	{
		m_DeviceLost = true;
		std::string name = getDeviceName();
		if (!AlSoftReopenDevice)
			nlwarning("AL: The output device '%s' is lost. This OpenAL cannot reopen a device (ALC_SOFT_reopen_device): there is no sound until the sound is started again", name.c_str());
		else if (m_ChosenDevice.empty())
			nlwarning("AL: The output device '%s' is lost. There is no sound until a default device can be opened", name.c_str());
		else
			nlwarning("AL: The output device '%s' is lost. It was chosen by name: there is no sound until it is available again", name.c_str());
		// The first attempt is made at once: the default device may be another one already, and a device
		// that changed its format is lost while it is still there
		m_ReopenAttempts = s_ReopenAttempts;
		m_ReopenTime = 0;
	}

	if (!AlSoftReopenDevice)
		return;

	NLMISC::TTime interval = s_ReopenInterval;
	if (m_DeviceLost)
	{
		// An added device may be the one that was lost, a new default device is one to open
		if (defaultDeviceChanged || deviceAdded)
			m_ReopenAttempts = s_ReopenAttempts;
		// After these attempts a library that tells device events is left to tell the next one. The device
		// is still tried now and then: one that is there and cannot be opened, because another program has
		// it for itself, can be opened again without any event. Without events every second is an attempt.
		if (!m_ReopenAttempts && m_DeviceEvents)
			interval = s_ReopenIdleInterval;
	}
	else
	{
		// The output follows the default device. A device chosen by name stays where it is.
		if (defaultDeviceChanged && m_ChosenDevice.empty())
			m_ReopenAttempts = 1;
		if (!m_ReopenAttempts)
			return;
	}

	NLMISC::TTime now = NLMISC::CTime::getLocalTime();
	if (m_ReopenTime && now >= m_ReopenTime && (now - m_ReopenTime) < interval)
		return;
	m_ReopenTime = now;
	bool firstAttempt = (m_ReopenAttempts == s_ReopenAttempts) || !m_DeviceLost;
	if (m_ReopenAttempts)
		--m_ReopenAttempts;
	reopenDevice(firstAttempt);
}

/// One attempt to reopen the device
void CSoundDriverAL::reopenDevice(bool logFailure)
{
	bool wasLost = m_DeviceLost;

	// A name is looked up by the library among the devices that are there now, and the attempt fails when it is
	// not one of them: no other device is opened for a device that was chosen. Without a name the library opens
	// the default device of this moment. The attributes are those the context was made with.
	const ALCchar *name = m_ChosenDevice.empty() ? nullptr : m_ChosenDevice.c_str();
	bool reopened = AlcReopenDeviceSoft(_AlDevice, name, nullptr) == ALC_TRUE;
	ALCenum error = alcGetError(_AlDevice);

	// The library also tells success for a device that it opened and could not start, which is lost at once
	if (!reopened || isDeviceLost())
	{
		if (!wasLost)
			nlwarning("AL: Failed to move the output to the new default device (ALC error 0x%x), the device is '%s'", (uint)error, getDeviceName().c_str());
		else if (logFailure)
			nlinfo("AL: The output device cannot be opened yet (ALC error 0x%x)", (uint)error);
		return;
	}

	m_ReopenAttempts = 0;
	std::string deviceName = getDeviceName();
	if (!wasLost)
	{
		// The library kept the playing sources over the change
		nlinfo("AL: The output follows the default device: '%s'", deviceName.c_str());
		return;
	}

	m_DeviceLost = false;
	if (m_ChosenDevice.empty())
		nlinfo("AL: The output is back, on the default device: '%s'", deviceName.c_str());
	else
		nlinfo("AL: The output device is back: '%s'", deviceName.c_str());

	// The library stopped every source when the device was lost
	for (std::set<CSourceAL *>::iterator it(_Sources.begin()), end(_Sources.end()); it != end; ++it)
		(*it)->restoreAfterDeviceLoss();
}

/// Write information about the driver to the output stream.
void CSoundDriverAL::writeProfile(std::string& out)
{
	out = toString("OpenAL\n");
	out += toString("Source size: %u\n", (uint32)_Sources.size());
	out += toString("Effects size: %u\n", (uint32)_Effects.size());

	// TODO: write other useful information like OpenAL version and supported extensions
}

// Does not create a sound loader .. what does it do then?
void CSoundDriverAL::startBench()
{
	NLMISC::CHTimer::startBench();
}

void CSoundDriverAL::endBench()
{
	NLMISC::CHTimer::endBench();
}

void CSoundDriverAL::displayBench(NLMISC::CLog *log)
{
	NLMISC::CHTimer::displayHierarchicalByExecutionPathSorted(log, CHTimer::TotalTime, true, 48, 2);
	NLMISC::CHTimer::displayHierarchical(log, true, 48, 2);
	NLMISC::CHTimer::displayByExecutionPath(log, CHTimer::TotalTime);
	NLMISC::CHTimer::display(log, CHTimer::TotalTime);
}

/// Remove a buffer
void CSoundDriverAL::removeBuffer(CBufferAL *buffer)
{
	nlassert(buffer != NULL);
	if (!deleteItem( buffer->bufferName(), alDeleteBuffers, _Buffers))
		nlwarning("AL: Deleting buffer: name not found");
}

/// Remove a source
void CSoundDriverAL::removeSource(CSourceAL *source)
{
	if (_Sources.find(source) != _Sources.end()) _Sources.erase(source);
	else nlwarning("AL: removeSource already called");
}

/// Remove an effect
void CSoundDriverAL::removeEffect(CEffectAL *effect)
{
	if (_Effects.find(effect) != _Effects.end()) _Effects.erase(effect);
	else nlwarning("AL: removeEffect already called");
}

/// Delete a buffer or a source
bool CSoundDriverAL::deleteItem( ALuint name, TDeleteFunctionAL aldeletefunc, vector<ALuint>& names )
{
	vector<ALuint>::iterator ibn = find( names.begin(), names.end(), name );
	if ( ibn == names.end() )
	{
		return false;
	}
	aldeletefunc( 1, &*ibn );
	*ibn = AL_NONE;
	alTestError();
	return true;
}

/// Create the listener instance
IListener *CSoundDriverAL::createListener()
{
	nlassert(!CListenerAL::isInitialized());
	return new CListenerAL();
}

/// Apply changes of rolloff factor to all sources
void CSoundDriverAL::applyRolloffFactor( float f )
{
	_RolloffFactor = f;
	if (!getOption(OptionManualRolloff))
	{
		set<CSourceAL *>::iterator it(_Sources.begin()), end(_Sources.end());
		for (; it != end; ++it) alSourcef((*it)->getSource(), AL_ROLLOFF_FACTOR, _RolloffFactor);
		alTestError();
	}
}

/// Helper for loadWavFile()
TSampleFormat ALtoNLSoundFormat( ALenum alformat )
{
	switch ( alformat )
	{
	case AL_FORMAT_MONO8 : return Mono8;
	case AL_FORMAT_MONO16 : return Mono16;
	case AL_FORMAT_STEREO8 : return Stereo8;
	case AL_FORMAT_STEREO16 : return Stereo16;
	default : nlstop; return Mono8;
	}
}

} // NLSOUND
