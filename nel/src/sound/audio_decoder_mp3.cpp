// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2018-2019  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2019  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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


#include "stdsound.h"

#if !defined(NL_OS_WINDOWS) || (NL_COMP_VC_VERSION > 90) /* VS2008 does not have stdint.h */

#include <nel/sound/audio_decoder_mp3.h>

#define DR_MP3_IMPLEMENTATION
#include <nel/sound/decoder/dr_mp3.h>

using namespace std;
using namespace NLMISC;
using namespace NLSOUND;

namespace NLSOUND {

// callback for drmp3
static size_t drmp3_read(void* pUserData, void* pBufferOut, size_t bytesToRead)
{
	NLSOUND::CAudioDecoderMP3 *decoder = static_cast<NLSOUND::CAudioDecoderMP3 *>(pUserData);
	NLMISC::IStream *stream = decoder->getStream();
	nlassert(stream->isReading());

	uint32 available = decoder->getStreamSize() - stream->getPos();
	if (available == 0)
		return 0;

	if (bytesToRead > available)
		bytesToRead = available;

	// an exception must not go through the decoder, a failed read ends the music, a looping one too
	try
	{
		stream->serialBuffer((uint8 *)pBufferOut, bytesToRead);
	}
	catch (const NLMISC::EStream &e)
	{
		nlwarning("MP3: Cannot read '%s': %s", stream->getStreamName().c_str(), e.what());
		decoder->setLooping(false);
		return 0;
	}
	return bytesToRead;
}

// callback for drmp3
static drmp3_bool32 drmp3_seek(void* pUserData, int offset, drmp3_seek_origin origin)
{
	NLSOUND::CAudioDecoderMP3 *decoder = static_cast<NLSOUND::CAudioDecoderMP3 *>(pUserData);
	NLMISC::IStream *stream = decoder->getStream();
	nlassert(stream->isReading());

	NLMISC::IStream::TSeekOrigin seekOrigin;
	if (origin == drmp3_seek_origin_start)
	{
		// the mp3 data can start inside the stream
		seekOrigin = NLMISC::IStream::begin;
		offset += decoder->getStreamOffset();
	}
	else if (origin == drmp3_seek_origin_current)
		seekOrigin = NLMISC::IStream::current;
	else
		return false;

	return stream->seek((sint32)offset, seekOrigin);
}

// these should always be 44100Hz/16bit/2ch
#define MP3_SAMPLE_RATE 44100
#define MP3_BITS_PER_SAMPLE 16
#define MP3_CHANNELS 2

CAudioDecoderMP3::CAudioDecoderMP3(NLMISC::IStream *stream, bool loop)
: IAudioDecoder(),
	_Stream(stream), _Loop(loop), _IsMusicEnded(false), _StreamSize(0), _IsSupported(false), _PCMFrameCount(0)
{
	// the decoder is asked for its channels and rate also when it could not be set up
	memset(&_Decoder, 0, sizeof(_Decoder));

	_StreamOffset = stream->getPos();
	stream->seek(0, NLMISC::IStream::end);
	_StreamSize = stream->getPos();

	// The tags at the end are no audio. The decoder only takes a frame that is followed by another frame or by the end
	// of the data: with a tag behind it, the last frame is lost. An ID3v1 tag is the last 128 bytes, an APEv2 tag ends
	// with a footer of 32 bytes in front of it.
	try
	{
		uint8 trailer[32];
		if (_StreamSize - _StreamOffset >= 128)
		{
			stream->seek(_StreamSize - 128, NLMISC::IStream::begin);
			stream->serialBuffer(trailer, 3);
			if (trailer[0] == 'T' && trailer[1] == 'A' && trailer[2] == 'G')
				_StreamSize -= 128;
		}
		if (_StreamSize - _StreamOffset >= 32)
		{
			stream->seek(_StreamSize - 32, NLMISC::IStream::begin);
			stream->serialBuffer(trailer, 32);
			if (memcmp(trailer, "APETAGEX", 8) == 0)
			{
				// the tag size counts the items and the footer, a header of 32 bytes comes on top when flag bit 31 is set
				uint32 tagSize = trailer[12] | (trailer[13] << 8) | (trailer[14] << 16) | ((uint32)trailer[15] << 24);
				uint32 headerSize = (trailer[23] & 0x80) ? 32 : 0;
				uint32 dataSize = (uint32)(_StreamSize - _StreamOffset);
				// a footer that tells a size its tag cannot have is no tag
				if (tagSize >= 32 && tagSize <= dataSize && headerSize <= dataSize - tagSize)
					_StreamSize -= (sint32)(tagSize + headerSize);
			}
		}
		stream->seek(_StreamOffset, NLMISC::IStream::begin);
	}
	catch (const NLMISC::EStream &e)
	{
		// a file that cannot be read cannot be played: the decoder stays unsupported
		nlwarning("MP3: Cannot read '%s': %s", stream->getStreamName().c_str(), e.what());
		return;
	}

	drmp3_config config;
	config.outputChannels = MP3_CHANNELS;
	config.outputSampleRate = MP3_SAMPLE_RATE;

	_IsSupported = drmp3_init(&_Decoder, &drmp3_read, &drmp3_seek, this, &config);
	if (!_IsSupported)
	{
		nlwarning("MP3: Cannot open '%s' as MP3", stream->getStreamName().c_str());
	}
}

CAudioDecoderMP3::~CAudioDecoderMP3()
{
	if (_IsSupported)
	{
		drmp3_uninit(&_Decoder);
	}
}

bool CAudioDecoderMP3::isFormatSupported() const
{
	return _IsSupported;
}

/// Get information on a music file.
bool CAudioDecoderMP3::getInfo(NLMISC::IStream *stream, std::string &artist, std::string &title, float &length)
{
	CAudioDecoderMP3 mp3(stream, false);
	if (!mp3.isFormatSupported())
	{
		title.clear();
		artist.clear();
		length = 0.f;

		return false;
	}
	length = mp3.getLength();

	// ID3v1
	try
	{
		stream->seek(-128, NLMISC::IStream::end);
		uint8 buf[128];
		stream->serialBuffer(buf, 128);

		if(buf[0] == 'T' && buf[1] == 'A' && buf[2] == 'G')
		{
			uint i;
			for(i = 0; i < 30; ++i) if (buf[3+i] == '\0') break;
			title.assign((char *)&buf[3], i);

			for(i = 0; i < 30; ++i) if (buf[33+i] == '\0') break;
			artist.assign((char *)&buf[33], i);
		}
	}
	catch (const NLMISC::EStream &e)
	{
		// the length is known, the file has no tag that can be read
		nlwarning("MP3: Cannot read the tag of '%s': %s", stream->getStreamName().c_str(), e.what());
	}

	return true;
}

uint32 CAudioDecoderMP3::getRequiredBytes()
{
	return 0; // no minimum requirement of bytes to buffer out
}

uint32 CAudioDecoderMP3::getNextBytes(uint8 *buffer, uint32 minimum, uint32 maximum)
{
	if (_IsMusicEnded) return 0;
	nlassert(minimum <= maximum); // can't have this..

	// supported can be set false if there is an issue creating converter
	if (!_IsSupported)
	{
		_IsMusicEnded = true;
		return 0;
	}

	sint16 *pFrameBufferOut = (sint16 *)buffer;
	uint32 bytesPerFrame = MP3_BITS_PER_SAMPLE / 8 * _Decoder.channels;

	uint32 totalFramesRead = 0;
	uint32 framesToRead = minimum / bytesPerFrame;
	bool rewound = false;
	while(framesToRead > 0)
	{
		float tempBuffer[4096];
		uint64 tempFrames = drmp3_countof(tempBuffer) / _Decoder.channels;

		if (tempFrames > framesToRead)
			tempFrames = framesToRead;

		tempFrames = drmp3_read_pcm_frames_f32(&_Decoder, tempFrames, tempBuffer);
		if (tempFrames == 0)
		{
			// a failed rewind, or a file without frames, would read the end again forever
			if (!_Loop || rewound)
				break;
			if (!drmp3_seek_to_pcm_frame(&_Decoder, 0))
			{
				nlwarning("MP3: Cannot rewind '%s' to loop it", _Stream->getStreamName().c_str());
				break;
			}
			rewound = true;
			continue;
		}
		rewound = false;

		drmp3dec_f32_to_s16(tempBuffer, pFrameBufferOut, tempFrames * _Decoder.channels);
		pFrameBufferOut += tempFrames * _Decoder.channels;

		framesToRead -= tempFrames;
		totalFramesRead += tempFrames;
	}

	_IsMusicEnded = (framesToRead > 0);
	return totalFramesRead * bytesPerFrame;
}

uint8 CAudioDecoderMP3::getChannels()
{
	return _Decoder.channels;
}

uint CAudioDecoderMP3::getSamplesPerSec()
{
	return _Decoder.sampleRate;
}

uint8 CAudioDecoderMP3::getBitsPerSample()
{
	return MP3_BITS_PER_SAMPLE;
}

bool CAudioDecoderMP3::isMusicEnded()
{
	return _IsMusicEnded;
}

float CAudioDecoderMP3::getLength()
{
	// cached because drmp3_get_pcm_frame_count is reading full file
	if (_PCMFrameCount == 0)
	{
		_PCMFrameCount = drmp3_get_pcm_frame_count(&_Decoder);
	}

	return _PCMFrameCount / (float) _Decoder.sampleRate;
}

void CAudioDecoderMP3::setLooping(bool loop)
{
	 _Loop = loop;
}

} /* namespace NLSOUND */

#endif /* (NL_COMP_VC_VERSION > 90) */

/* end of file */
