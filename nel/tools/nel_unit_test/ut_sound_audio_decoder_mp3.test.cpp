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

#include "ut_sound_failing_stream.h"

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

void appendUInt32(TBytes &bytes, uint32 value)
{
	for (uint i = 0; i < 4; ++i)
		bytes.push_back((uint8)(value >> (8 * i)));
}

// an ID3v1 tag: the last 128 bytes of a file
TBytes makeId3v1(const char *title, const char *artist)
{
	TBytes tag(128, 0);
	memcpy(&tag[0], "TAG", 3);
	memcpy(&tag[3], title, strlen(title));
	memcpy(&tag[33], artist, strlen(artist));
	return tag;
}

// the header or the footer of an APEv2 tag
TBytes makeApeBlock(uint32 tagSize, uint32 items, uint32 flags)
{
	const char preamble[] = "APETAGEX";
	TBytes block(preamble, preamble + 8);
	appendUInt32(block, 2000);
	appendUInt32(block, tagSize);
	appendUInt32(block, items);
	appendUInt32(block, flags);
	block.resize(32, 0);
	return block;
}

// An APEv2 tag with one binary item, with or without the header that is optional. Its size field counts the items and
// the footer.
TBytes makeApe(const TBytes &value, bool header)
{
	TBytes item;
	appendUInt32(item, (uint32)value.size());
	appendUInt32(item, 2); // the value is binary
	const char key[] = "Cover Art (Front)";
	item.insert(item.end(), key, key + sizeof(key));
	append(item, value);

	const uint32 tagSize = (uint32)item.size() + 32;
	const uint32 hasHeader = header ? 0x80000000u : 0;
	TBytes tag;
	if (header)
		append(tag, makeApeBlock(tagSize, 1, hasHeader | 0x20000000u));
	append(tag, item);
	append(tag, makeApeBlock(tagSize, 1, hasHeader));
	return tag;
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

// bytes that are no MP3 stream
TBytes makeNoise()
{
	TBytes bytes(4096);
	for (size_t i = 0; i < bytes.size(); ++i)
		bytes[i] = (uint8)(i * 31 + 7);
	return bytes;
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

TEST_F(CUTSoundAudioDecoderMp3, infoReadsTheId3v1Tag)
{
	// the title comes first in the tag: the two were swapped
	TBytes file = makeMp3(50);
	append(file, makeId3v1("a title of the tag", "an artist of the tag"));
	CMemStream stream(true);
	fillStream(stream, file);
	std::string artist, title;
	float length = 0.f;
	ASSERT_TRUE(CAudioDecoderMP3::getInfo(&stream, artist, title, length));
	EXPECT_EQ("a title of the tag", title);
	EXPECT_EQ("an artist of the tag", artist);
	EXPECT_FLOAT_EQ(50.f * (float)FrameSamples / 44100.f, length);

	// fields that are full have no end mark
	file = makeMp3(50);
	append(file, makeId3v1("123456789012345678901234567890", "ABCDEFGHIJKLMNOPQRSTUVWXYZABCD"));
	CMemStream fullStream(true);
	fillStream(fullStream, file);
	ASSERT_TRUE(CAudioDecoderMP3::getInfo(&fullStream, artist, title, length));
	EXPECT_EQ("123456789012345678901234567890", title);
	EXPECT_EQ("ABCDEFGHIJKLMNOPQRSTUVWXYZABCD", artist);
}

TEST_F(CUTSoundAudioDecoderMp3, tagsAtTheEndAreNotDecoded)
{
	// The tags were given to the decoder as audio data. The last frame was then lost: the decoder only takes a frame
	// that is followed by another one or by the end of the data. The item of the APEv2 tags holds bytes of the form of
	// frames, which are not to be decoded either.
	const uint frames = 50;
	const TBytes mp3 = makeMp3(frames);
	const TBytes id3 = makeId3v1("title", "artist");
	const TBytes picture = makeMp3(4);
	{
		SCOPED_TRACE("ID3v1");
		TBytes file = mp3;
		append(file, id3);
		EXPECT_EQ(frames * FrameSamples, decodeAll(file));
	}
	for (uint header = 0; header < 2; ++header)
	{
		SCOPED_TRACE(header ? "APEv2 with a header" : "APEv2 without a header");
		TBytes file = mp3;
		append(file, makeApe(picture, header != 0));
		EXPECT_EQ(frames * FrameSamples, decodeAll(file));
		// the ID3v1 tag comes after the APEv2 tag
		append(file, id3);
		EXPECT_EQ(frames * FrameSamples, decodeAll(file));
	}
	{
		// a footer that tells a size larger than the file is no tag: nothing of the file is left out for it
		SCOPED_TRACE("APEv2 footer of an impossible size");
		TBytes file = mp3;
		append(file, makeApeBlock(1000000, 0, 0));
		EXPECT_GE(decodeAll(file), (frames - 1) * FrameSamples);
		file = mp3;
		append(file, makeApeBlock(0xffffffffu, 0, 0x80000000u));
		EXPECT_GE(decodeAll(file), (frames - 1) * FrameSamples);
	}
}

TEST_F(CUTSoundAudioDecoderMp3, readOfOtherDataEnds)
{
	// the decoder of a stream that is no MP3 gave one byte, which went to the sound driver as a buffer
	const TBytes noise = makeNoise();
	CMemStream stream(true);
	fillStream(stream, noise);
	CAudioDecoderMP3 decoder(&stream, false);
	EXPECT_FALSE(decoder.isFormatSupported());
	std::vector<uint8> buffer(4096);
	EXPECT_EQ(0u, decoder.getNextBytes(&buffer[0], 1024, 4096));
	EXPECT_TRUE(decoder.isMusicEnded());
	EXPECT_EQ(0u, decoder.getNextBytes(&buffer[0], 1024, 4096));
}

// With ffmpeg, IAudioDecoder creates the ffmpeg decoder for every file and never this one.
#ifndef NL_UT_SOUND_FFMPEG

TEST_F(CUTSoundAudioDecoderMp3, decoderOfOtherDataIsNotCreated)
{
	// the decoder was created whatever the stream holds
	const TBytes noise = makeNoise();
	CMemStream stream(true);
	fillStream(stream, noise);
	IAudioDecoder *decoder = IAudioDecoder::createAudioDecoder("mp3", &stream, false);
	EXPECT_EQ(nullptr, decoder);
	delete decoder;

	const TBytes mp3 = makeMp3(50);
	CMemStream mp3Stream(true);
	fillStream(mp3Stream, mp3);
	decoder = IAudioDecoder::createAudioDecoder("mp3", &mp3Stream, false);
	EXPECT_NE(nullptr, decoder);
	delete decoder;
}

#endif // NL_UT_SOUND_FFMPEG

TEST_F(CUTSoundAudioDecoderMp3, readErrorEndsTheStream)
{
	// A read of the file that throws went through the decoder and out of the thread that decodes. The stream ends, also
	// when it loops: it would repeat the part of the file that was read.
	const uint frames = 400;
	const TBytes mp3 = makeMp3(frames);
	for (uint loop = 0; loop < 2; ++loop)
	{
		SCOPED_TRACE(loop ? "looping" : "not looping");
		CUTFailingStream stream;
		fillStream(stream, mp3);
		CAudioDecoderMP3 decoder(&stream, loop != 0);
		ASSERT_TRUE(decoder.isFormatSupported());
		stream.BytesLeft = (uint32)mp3.size() / 2;
		uint32 total = 0;
		std::vector<uint8> buffer(16384);
		for (uint calls = 0; calls < 10000 && !decoder.isMusicEnded(); ++calls)
		{
			ASSERT_NO_THROW(total += decoder.getNextBytes(&buffer[0], (uint32)buffer.size() / 2, (uint32)buffer.size()));
		}
		EXPECT_TRUE(decoder.isMusicEnded());
		EXPECT_GT(stream.FailedReads, 0u);
		EXPECT_GT(total, 0u);
		EXPECT_LT(total, frames * FrameSamples * 4);
	}
}

TEST_F(CUTSoundAudioDecoderMp3, readErrorAtOpenGivesNoDecoder)
{
	// the decoder reads the end of the file for its tags when it is made: a read that throws left the constructor
	TBytes file = makeMp3(50);
	append(file, makeId3v1("title", "artist"));
	{
		CUTFailingStream stream;
		fillStream(stream, file);
		stream.BytesLeft = 0;
		CAudioDecoderMP3 *decoder = nullptr;
		ASSERT_NO_THROW(decoder = new CAudioDecoderMP3(&stream, false));
		EXPECT_FALSE(decoder->isFormatSupported());
		EXPECT_GT(stream.FailedReads, 0u);
		std::vector<uint8> buffer(4096);
		EXPECT_EQ(0u, decoder->getNextBytes(&buffer[0], 1024, 4096));
		EXPECT_TRUE(decoder->isMusicEnded());
		delete decoder;
	}
	{
		CUTFailingStream stream;
		fillStream(stream, file);
		stream.BytesLeft = 0;
		std::string artist = "artist", title = "title";
		float length = 1.f;
		bool result = true;
		ASSERT_NO_THROW(result = CAudioDecoderMP3::getInfo(&stream, artist, title, length));
		EXPECT_FALSE(result);
		EXPECT_EQ("", artist);
		EXPECT_EQ("", title);
		EXPECT_EQ(0.f, length);
	}
}

#endif // !defined(NL_OS_WINDOWS) || (NL_COMP_VC_VERSION > 90)
