// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2008-2023  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdxaudio2.h"

// Project includes
#include "buffer_xaudio2.h"
#include "adpcm_xaudio2.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace std;
// using namespace NLMISC;

namespace NLSOUND {

CAdpcmXAudio2::CAdpcmXAudio2(bool loop) 
: _SourceVoice(NULL), _SourceData(NULL), _SourceSize(0), _SampleRate(0), 
_AdpcmSize(0), _AdpcmIndex(0),
m_Flag(false), m_Loop(loop ? 1 : 0), m_Consumed(1), m_SubmitError(0), m_BufferError(0)
{
	_State.PreviousSample = 0;
	_State.StepIndex = 0;
	for (uint i = 0; i < _BufferNb; ++i) 
		m_BufferQueued[i].store(0);
}

CAdpcmXAudio2::~CAdpcmXAudio2()
{
	
}

/// Submit the next ADPCM buffer, only 1 buffer can be submitted at a time!
void CAdpcmXAudio2::submitSourceBuffer(CBufferXAudio2 *buffer)
{
	uint32 sourceSize = buffer->getSize();
	// One ADPCM byte is two samples, and a chunk must fit one of the PCM buffers.
	uint adpcmSize = min((uint)(buffer->getFrequency() / 40), (uint)(_BufferMax / 2));
	bool valid = buffer->getDataBlock() != NULL && sourceSize != 0 && adpcmSize != 0;

	enter();
	bool replaced = _SourceData != NULL;
	clearSample();
	if (valid)
	{
		// The reference keeps the ADPCM bytes while the audio thread decodes them, whatever happens to the buffer.
		m_Data = buffer->getDataBlock();
		_SourceData = m_Data->getData();
		_SourceSize = sourceSize;
		_AdpcmSize = adpcmSize;
		m_Consumed.store(0);
		// The buffers of a sample that was stopped just before are still queued until the engine has flushed
		// them. This fills the ones that are free, the others are filled at the pass in which they come free.
		// The engine queues what this thread submits at its next pass, before the callbacks of that pass: these
		// chunks stay ahead of the ones the audio thread submits after them.
		processBuffers();
	}
	m_Flag.clear();

	if (replaced)
		nlwarning(NLSOUND_XAUDIO2_PREFIX "Only 1 ADPCM buffer can be submitted at a time! Call flushSourceBuffers first in CSourceXAudio2 stop().");
	if (sourceSize == 0 || buffer->getDataBlock() == NULL)
		nlwarning(NLSOUND_XAUDIO2_PREFIX "Empty ADPCM buffer!");
	else if (adpcmSize == 0)
		nlwarning(NLSOUND_XAUDIO2_PREFIX "Invalid ADPCM buffer frequency %u!", (uint32)buffer->getFrequency());
}

/// Reset the decoder, clear the queued buffer
void CAdpcmXAudio2::flushSourceBuffers()
{
	enter();
	clearSample();
	m_Flag.clear();
}

/// Log what the audio thread could not log.
void CAdpcmXAudio2::update()
{
	if (m_SubmitError.load() != 0)
	{
		HRESULT hr = (HRESULT)m_SubmitError.exchange(0);
		nlwarning(NLSOUND_XAUDIO2_PREFIX "FAILED SubmitSourceBuffer (0x%08x)", (uint32)hr);
	}
	if (m_BufferError.load() != 0)
	{
		uint32 context = (uint32)m_BufferError.exchange(0) - 1;
		nlwarning(NLSOUND_XAUDIO2_PREFIX "The engine reported the end of an ADPCM buffer that was not queued (context %u)", context);
	}
}

/// True when the sample was decoded to its end and the engine is done with all of its chunks.
bool CAdpcmXAudio2::isEnded() const
{
	// m_Consumed is read first: it is set after the last chunk was marked as queued.
	if (m_Consumed.load() == 0)
		return false;
	for (uint i = 0; i < _BufferNb; ++i)
	{
		if (m_BufferQueued[i].load() != 0)
			return false;
	}
	return true;
}

void CAdpcmXAudio2::enter()
{
	// The audio thread holds the flag while it decodes its chunks, which is a matter of microseconds, and it is
	// not held up by this thread. So spin, and only give way when that did not do: on a busy system giving way
	// costs this thread a time slice.
	uint spins = 0;
	while (m_Flag.testAndSet())
	{
		if (++spins > 20000)
			NLMISC::nlYield();
		else
			YieldProcessor();
	}
}

void CAdpcmXAudio2::clearSample()
{
	_SourceData = NULL;
	_SourceSize = 0;
	m_Data = NULL;
	m_Consumed.store(1);
	_State.PreviousSample = 0;
	_State.StepIndex = 0;
	_AdpcmIndex = 0;
}

void CAdpcmXAudio2::processBuffers()
{
	// At most one chunk for each buffer, so the time this takes on the audio thread is bounded.
	uint index = 0;
	while (_SourceData)
	{
		// A buffer the engine still holds is not written to.
		while (index < _BufferNb && m_BufferQueued[index].load() != 0)
			++index;
		if (index == _BufferNb)
			break;

		// ADPCM = 4bit, PCM = 16bit // 1 adpcm byte = 2 samples

		uint maxinbytes = _SourceSize - _AdpcmIndex;
		uint inbytes = min(maxinbytes, _AdpcmSize);

		if (inbytes > 0)
		{
			IBuffer::decodeADPCM(_SourceData + _AdpcmIndex, _Buffer[index], inbytes * 2, _State);

			XAUDIO2_BUFFER xbuffer;
			xbuffer.AudioBytes = inbytes * 4;
			xbuffer.Flags = 0;
			xbuffer.LoopBegin = 0;
			xbuffer.LoopCount = 0;
			xbuffer.LoopLength = 0;
			xbuffer.pAudioData = (BYTE *)_Buffer[index];
			// The context tells OnBufferEnd which buffer it is, counted from 1: a null context is none of them.
			xbuffer.pContext = (void *)(uintptr_t)(index + 1);
			xbuffer.PlayBegin = 0;
			xbuffer.PlayLength = 0;
			m_BufferQueued[index].store(1);
			HRESULT hr = _SourceVoice->SubmitSourceBuffer(&xbuffer);
			if (FAILED(hr))
			{
				// This may be the audio thread, which does not log. Nothing more of this sample is played.
				m_BufferQueued[index].store(0);
				m_SubmitError.store((int)hr);
				_SourceData = NULL;
				m_Consumed.store(1);
				return;
			}

			_AdpcmIndex += inbytes;
			++index;
		}

		if (inbytes != _AdpcmSize) // end of buffer
		{
			_State.PreviousSample = 0;
			_State.StepIndex = 0;
			_AdpcmIndex = 0;
			if (m_Loop.load() == 0)
			{
				// The reference to the data stays until the main thread lets go of it.
				_SourceData = NULL;
				m_Consumed.store(1);
			}
		}
	}
}

void CAdpcmXAudio2::OnVoiceProcessingPassStart(UINT32 /* BytesRequired */)
{	
	// This is the audio thread, and all audio processing waits for it: no lock it could wait on, no blocking call.
	// It is called at every pass of a voice that is started, after the buffers that ended or were flushed were
	// reported to OnBufferEnd. What is submitted here plays from this pass on.
	
	// Nothing to decode, or nowhere to decode to.
	if (m_Consumed.load() != 0)
		return;
	bool anyFree = false;
	for (uint i = 0; i < _BufferNb; ++i)
	{
		if (m_BufferQueued[i].load() == 0)
			anyFree = true;
	}
	if (!anyFree)
		return;

	// The main thread holds the flag only while it starts or stops a sample. Then nothing is done here: the next
	// pass tries again, and two more chunks are queued meanwhile. The main thread does not feed a voice that
	// runs in its place, because the engine queues what the main thread submits only at its next pass, behind
	// what this callback submits before: the chunks would change places.
	if (m_Flag.testAndSet())
		return;
	processBuffers();
	m_Flag.clear();
}

void CAdpcmXAudio2::OnVoiceProcessingPassEnd()
{ 

}

void CAdpcmXAudio2::OnStreamEnd()
{
	
}

void CAdpcmXAudio2::OnBufferStart(void * /* pBufferContext */)
{
}

void CAdpcmXAudio2::OnBufferEnd(void *pBufferContext)
{
	// The engine is done with this buffer, whatever sample was decoded into it. This is also called for the
	// buffers that were flushed, on a voice that is stopped too.
	// Nothing is submitted from here: while the engine flushes a voice it drops what is submitted from this
	// callback too, so a chunk given here for a flushed buffer would be lost, and the next one, without end for
	// a loop. The next chunks are submitted from OnVoiceProcessingPassStart.
	uintptr_t context = (uintptr_t)pBufferContext;
	if (context >= 1 && context <= _BufferNb && m_BufferQueued[context - 1].exchange(0) != 0)
		return;
	// Not a buffer that was submitted here and not yet reported: the count of what the engine holds can no longer
	// be relied on. The main thread logs it.
	m_BufferError.store((int)(context & 0xFFFF) + 1);
}

void CAdpcmXAudio2::OnLoopEnd(void * /* pBufferContext */)
{
	
}

void CAdpcmXAudio2::OnVoiceError(void * /* pBufferContext */, HRESULT /* Error */)
{ 
	
}

} /* namespace NLSOUND */

/* end of file */
