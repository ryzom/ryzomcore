/**
 * \file audio_decoder_vorbis.h
 * \brief CAudioDecoderVorbis
 * \date 2012-04-11 09:35GMT
 * \author Jan Boon (Kaetemi)
 * CAudioDecoderVorbis
 */


// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2008-2012  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016  Winch Gate Property Limited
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

#ifndef NLSOUND_AUDIO_DECODER_VORBIS_H
#define NLSOUND_AUDIO_DECODER_VORBIS_H
#include <nel/misc/types_nl.h>

// STL includes

// 3rd Party includes
#ifdef NL_OS_WINDOWS
#	pragma warning( push )
#	pragma warning( disable : 4244 )
#endif
#include <vorbis/vorbisfile.h>
#ifdef NL_OS_WINDOWS
#	pragma warning( pop )
#endif

// NeL includes
#include <nel/sound/audio_decoder.h>

// Project includes

namespace NLSOUND {

/**
 * \brief CAudioDecoderVorbis
 * \date 2008-08-30 11:38GMT
 * \author Jan Boon (Kaetemi)
 * CAudioDecoderVorbis
 * Create trough IAudioDecoder, type "ogg"
 */
class CAudioDecoderVorbis : public IAudioDecoder
{
protected:
	// outside pointers
	NLMISC::IStream *_Stream;

	// pointers
	
	// instances
	OggVorbis_File _OggVorbisFile;
	bool _Loop;
	bool _IsMusicEnded;
	sint32 _StreamOffset;
	sint32 _StreamSize;

private:
	/// False when the stream could not be opened as Ogg Vorbis, or has more channels than can be mixed down
	bool m_IsSupported;
	/// The channels of the stream; getNextBytes mixes more than 2 down to stereo
	uint m_Channels;
	/// The sample rate of the stream, which every link of a chained file must keep
	uint m_SamplesPerSec;

	/// The link that was read last has the channels and rate the output was set up for, else the stream ends
	bool isLinkSupported();

public:
	CAudioDecoderVorbis(NLMISC::IStream *stream, bool loop);
	virtual ~CAudioDecoderVorbis() NL_OVERRIDE;
	inline NLMISC::IStream *getStream() { return _Stream; }
	inline sint32 getStreamSize() { return _StreamSize; }
	inline sint32 getStreamOffset() { return _StreamOffset; }

	/// False when the stream could not be opened as Ogg Vorbis, or has more than 8 channels: it has ended, and nothing
	/// can be read from it
	bool isFormatSupported() const { return m_IsSupported; }

	/// Get information on a music file (only artist and title at the moment).
	static bool getInfo(NLMISC::IStream *stream, std::string &artist, std::string &title, float &length);

	/// Get how many bytes the music buffer requires for output minimum.
	virtual uint32 getRequiredBytes() NL_OVERRIDE;

	/// Get an amount of bytes between minimum and maximum (can be lower than minimum if at end).
	virtual uint32 getNextBytes(uint8 *buffer, uint32 minimum, uint32 maximum) NL_OVERRIDE;

	/// Get the amount of channels (2 is stereo) in output.
	virtual uint8 getChannels() NL_OVERRIDE;

	/// Get the samples per second (often 44100) in output.
	virtual uint getSamplesPerSec() NL_OVERRIDE;

	/// Get the bits per sample (often 16) in output.
	virtual uint8 getBitsPerSample() NL_OVERRIDE;

	/// Get if the music has ended playing (never true if loop).
	virtual bool isMusicEnded() NL_OVERRIDE;

	/// Get the total time in seconds.
	virtual float getLength() NL_OVERRIDE;

	/// Set looping
	virtual void setLooping(bool loop) NL_OVERRIDE;
}; /* class CAudioDecoderVorbis */

} /* namespace NLSOUND */

#endif /* #ifndef NLSOUND_AUDIO_DECODER_VORBIS_H */

/* end of file */
