// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include <nel/misc/debug.h>
#include <nel/misc/mem_stream.h>

#include <nel/sound/audio_decoder.h>

// the MP3 decoder is not built with Visual C++ 2008 and earlier
#if !defined(NL_OS_WINDOWS) || (NL_COMP_VC_VERSION > 90)

#include <nel/sound/audio_decoder_mp3.h>

using NLMISC::CMemStream;
using NLSOUND::CAudioDecoderMP3;
using NLSOUND::IAudioDecoder;

// The MP3 decoder reads from a stream and needs no audio device. The streams are built in memory, from frames of
// silence, which need no encoder.

namespace {

typedef std::vector<uint8> TBytes;

// the samples per channel of a frame of MPEG-1 layer III
const uint FrameSamples = 1152;
// the bytes of a frame of 128 kbit/s at 44.1 kHz without padding
const uint FrameBytes = 417;

// A stream of frames of MPEG-1 layer III, 128 kbit/s, 44.1 kHz, stereo. All that follows the header of a frame is 0:
// the side information then says that the frame has no data, and the frame decodes to silence.
TBytes makeMp3(uint frames)
{
	TBytes bytes(frames * FrameBytes, 0);
	for (uint i = 0; i < frames; ++i)
	{
		uint8 *frame = &bytes[i * FrameBytes];
		frame[0] = 0xff;
		frame[1] = 0xfb;
		frame[2] = 0x90;
	}
	return bytes;
}

void append(TBytes &bytes, const TBytes &more)
{
	bytes.insert(bytes.end(), more.begin(), more.end());
}

void fillStream(CMemStream &stream, const TBytes &bytes)
{
	stream.fill(&bytes[0], (uint32)bytes.size());
}

// Reads the stream to its end and returns the sample frames it gave. The calls are counted, so that a stream that does
// not end fails the test.
uint decodeAll(IAudioDecoder &decoder)
{
	uint bytes = 0;
	std::vector<uint8> buffer(16384);
	for (uint calls = 0; calls < 10000 && !decoder.isMusicEnded(); ++calls)
		bytes += decoder.getNextBytes(&buffer[0], (uint32)buffer.size() / 2, (uint32)buffer.size());
	EXPECT_TRUE(decoder.isMusicEnded());
	return bytes / 4;
}

uint decodeAll(const TBytes &file)
{
	CMemStream stream(true);
	fillStream(stream, file);
	CAudioDecoderMP3 decoder(&stream, false);
	EXPECT_TRUE(decoder.isFormatSupported());
	if (!decoder.isFormatSupported())
		return 0;
	EXPECT_EQ(2, decoder.getChannels());
	EXPECT_EQ(16, decoder.getBitsPerSample());
	EXPECT_EQ(44100u, decoder.getSamplesPerSec());
	return decodeAll(decoder);
}

} // namespace

class CUTSoundAudioDecoderMp3 : public testing::Test
{
protected:
	void SetUp() override
	{
		NLMISC::createDebug();
	}
};

TEST_F(CUTSoundAudioDecoderMp3, silentFramesDecode)
{
	// what the other tests build on: every frame of the stream is decoded
	const uint frames = 50;
	EXPECT_EQ(frames * FrameSamples, decodeAll(makeMp3(frames)));
}

TEST_F(CUTSoundAudioDecoderMp3, loopGoesOnAfterTheEnd)
{
	// a looping stream ended after its first pass
	const uint frames = 50;
	const TBytes mp3 = makeMp3(frames);
	CMemStream stream(true);
	fillStream(stream, mp3);
	CAudioDecoderMP3 decoder(&stream, true);
	ASSERT_TRUE(decoder.isFormatSupported());
	// three and a half passes, in reads that do not end where a pass ends
	std::vector<uint8> buffer(4000);
	const uint32 wanted = frames * FrameSamples * 4 * 7 / 2;
	uint32 total = 0;
	for (uint calls = 0; calls < 10000 && total < wanted; ++calls)
	{
		const uint32 bytes = decoder.getNextBytes(&buffer[0], (uint32)buffer.size(), (uint32)buffer.size());
		ASSERT_EQ(buffer.size(), bytes) << "after " << total << " bytes";
		ASSERT_FALSE(decoder.isMusicEnded()) << "after " << total << " bytes";
		total += bytes;
	}
	EXPECT_GE(total, wanted);

	// without looping, the stream ends where it ends
	decoder.setLooping(false);
	const uint rest = decodeAll(decoder);
	EXPECT_LE(rest, frames * FrameSamples);
}

TEST_F(CUTSoundAudioDecoderMp3, streamThatStartsInsideItsFile)
{
	// The stream is given at the place where its MP3 data starts, here after other frames. A seek to the start of the
	// data went to the start of the file: the length counted the frames in front of the data too.
	const uint framesInFront = 10;
	const uint frames = 50;
	TBytes file = makeMp3(framesInFront);
	append(file, makeMp3(frames));
	CMemStream stream(true);
	fillStream(stream, file);
	stream.seek(framesInFront * FrameBytes, NLMISC::IStream::begin);
	CAudioDecoderMP3 decoder(&stream, false);
	ASSERT_TRUE(decoder.isFormatSupported());
	EXPECT_FLOAT_EQ((float)(frames * FrameSamples) / 44100.f, decoder.getLength());
	EXPECT_EQ(frames * FrameSamples, decodeAll(decoder));
}

#endif // !defined(NL_OS_WINDOWS) || (NL_COMP_VC_VERSION > 90)
