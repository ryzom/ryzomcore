// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2008-2014  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#ifndef NLSOUND_ADPCM_XAUDIO2_H
#define NLSOUND_ADPCM_XAUDIO2_H

#include "nel/misc/atomic.h"
#include "nel/misc/smart_ptr.h"
#include "nel/sound/driver/buffer.h"

#include "buffer_xaudio2.h"

namespace NLSOUND {

/**
 * \brief CAdpcmXAudio2
 * \date 2008-09-07 03:53GMT
 * \author Jan Boon (Kaetemi)
 * CAdpcmXAudio2 is a utility class for realtime streaming and decoding of Intel ADPCM data to an XAudio2 source voice.
 *
 * The sample is decoded in chunks into three PCM buffers, which are submitted to the voice in turn. The engine
 * tells when it is done with a buffer (OnBufferEnd), and the next chunks are decoded into the buffers that are
 * free at the start of each pass of the voice (OnVoiceProcessingPassStart), both on the audio thread, and by
 * the main thread when a sample starts. The audio thread must never wait for the main thread, so the decoder
 * state is guarded by a flag that the audio thread only tries to take. When it finds the flag taken, it returns
 * at once and tries again at the next pass. The main thread holds the flag only to start or to stop a sample.
 */
class CAdpcmXAudio2 : public IXAudio2VoiceCallback
{
protected:
	// stuff
	/// Source voice to which the data is sent.
	IXAudio2SourceVoice *_SourceVoice;
	/// ADPCM data, NULL when there is nothing more to decode. (m_Flag)
	const uint8 *_SourceData;
	/// ADPCM data size. (m_Flag)
	uint32 _SourceSize;
	/// Sample data rate.
	uint _SampleRate;
	/// Size in uint8 of one chunk of ADPCM: 50ms (_SampleRate / 40), less when that does not fit a buffer. (m_Flag)
	uint _AdpcmSize;
	/// Current position in ADPCM buffer in uint8. (m_Flag)
	uint _AdpcmIndex;
	
	// other stuff
	/// Decoder state. (m_Flag)
	IBuffer::TADPCMState _State;
	/// Number of buffers.
	static const uint _BufferNb = 3;
	/// Data in buffer (in uint16).
	static const uint _BufferMax = 2400;
	/// Three buffers of up to 50ms of 48kHz 16bit PCM data each. A buffer is only written while it is not queued.
	sint16 _Buffer[_BufferNb][_BufferMax];

	/// The block _SourceData points into, held as long as the sample is set. Only the main thread sets and
	/// releases it, so the audio thread never frees memory. (m_Flag)
	NLMISC::CSmartPtr<CBufferDataXAudio2> m_Data;
	/// Guards the members marked (m_Flag). The main thread takes it, the audio thread only tries to.
	NLMISC::CAtomicFlag m_Flag;
	/// Looping or not.
	NLMISC::CAtomicInt m_Loop;
	/// For each buffer: 1 from before it is submitted until the engine tells it is done with it.
	NLMISC::CAtomicInt m_BufferQueued[_BufferNb];
	/// 1 when there is nothing more to decode: no sample, or all of a sample that does not loop was submitted.
	NLMISC::CAtomicInt m_Consumed;
	/// Result of a submission the engine refused, kept for the main thread to log.
	NLMISC::CAtomicInt m_SubmitError;
	/// Not 0 when the engine reported the end of a buffer that was not queued, kept for the main thread to log.
	NLMISC::CAtomicInt m_BufferError;
public:
	CAdpcmXAudio2(bool loop);
	virtual ~CAdpcmXAudio2();

	/// Create the source voice, it must have this class as callback stuff.
	inline void setSourceVoice(IXAudio2SourceVoice *sourceVoice) { _SourceVoice = sourceVoice; }
	
	/// Set looping state.
	inline void setLooping(bool l) { m_Loop.store(l ? 1 : 0); }
	/// Submit the next ADPCM buffer, only 1 buffer can be submitted at a time! Plays as soon as submitted (if sourcevoice is playing).
	void submitSourceBuffer(CBufferXAudio2 *buffer);
	/// Reset the decoder, clear the queued buffer. Call this before the voice is stopped and flushed: a chunk
	/// that is submitted after a flush is not flushed.
	void flushSourceBuffers();
	/// Log what the audio thread could not log. Called by the main thread.
	void update();
	/// True when the sample was decoded to its end and the engine is done with all of its chunks. Never for loops!
	bool isEnded() const;
	
private:
	/// (Internal) Take the flag, from the main thread.
	void enter();
	/// (Internal) Forget the sample. The flag is held by the caller.
	void clearSample();
	/// (Internal) Decode into the buffers that are free and submit them. The flag is held by the caller.
	void processBuffers();
	
	// XAudio2 Callbacks
	// Called just before this voice's processing pass begins.
	STDMETHOD_(void, OnVoiceProcessingPassStart) (THIS_ UINT32 BytesRequired);
	// Called just after this voice's processing pass ends.
	STDMETHOD_(void, OnVoiceProcessingPassEnd) (THIS);
	// Called when this voice has just finished playing a buffer stream
	// (as marked with the XAUDIO2_END_OF_STREAM flag on the last buffer).
	STDMETHOD_(void, OnStreamEnd) (THIS);
	// Called when this voice is about to start processing a new buffer.
	STDMETHOD_(void, OnBufferStart) (THIS_ void* pBufferContext);
	// Called when this voice has just finished processing a buffer.
	// The buffer can now be reused or destroyed.
	STDMETHOD_(void, OnBufferEnd) (THIS_ void* pBufferContext);
	// Called when this voice has just reached the end position of a loop.
	STDMETHOD_(void, OnLoopEnd) (THIS_ void* pBufferContext);
	// Called in the event of a critical error during voice processing,
	// such as a failing XAPO or an error from the hardware XMA decoder.
	// The voice may have to be destroyed and re-created to recover from
	// the error.  The callback arguments report which buffer was being
	// processed when the error occurred, and its HRESULT code.
	STDMETHOD_(void, OnVoiceError) (THIS_ void* pBufferContext, HRESULT Error);
}; /* class CAdpcmXAudio2 */

} /* namespace NLSOUND */

#endif /* #ifndef NLSOUND_ADPCM_XAUDIO2_H */

/* end of file */
