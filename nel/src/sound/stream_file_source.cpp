/**
 * \file stream_file_source.cpp
 * \brief CStreamFileSource
 * \date 2012-04-11 09:57GMT
 * \author Jan Boon (Kaetemi)
 * CStreamFileSource
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2012-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This source file has been modified by the following contributors:
// Copyright (C) 2018  Winch Gate Property Limited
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
#include <nel/sound/stream_file_source.h>

// STL includes

// NeL includes
// #include <nel/misc/debug.h>
#include <nel/misc/big_file.h>

// Project includes
#include <nel/sound/audio_mixer_user.h>
#include <nel/sound/audio_decoder.h>

using namespace std;
// using namespace NLMISC;

// #define NLSOUND_STREAM_FILE_DEBUG

namespace NLSOUND {

CStreamFileSource::CStreamFileSource(CStreamFileSound *streamFileSound, bool spawn, TSpawnEndCallback cb, void *cbUserParam, NL3D::CCluster *cluster, CGroupController *groupController)
: CStreamSource(streamFileSound, spawn, cb, cbUserParam, cluster, groupController), m_AudioDecoder(nullptr)
    , m_Paused(false), m_DecodingEnded(false)
{
	m_Thread = NLMISC::IThread::create(this);
}

CStreamFileSource::~CStreamFileSource()
{
	// not stop(), which deletes a spawned source
	stopInt();
	m_Thread->wait(); // thread must have stopped for delete!
	delete m_Thread;
	m_Thread = nullptr;
	delete m_AudioDecoder;
	m_AudioDecoder = nullptr;
}

void CStreamFileSource::play()
{
	// note: CStreamSource will assert crash if already physically playing!


	if (m_WaitingForPlay)
	{
		if (m_Thread->isRunning())
		{
			if (hasFilledBuffersAvailable())
			{
#ifdef NLSOUND_STREAM_FILE_DEBUG
				nldebug("play waiting, play stream %s", getStreamFileSound()->getFilePath().c_str());
#endif
				if (!playInt())
				{
					nldebug("Stream file source playback not possible or necessary for some reason");
					stop();
				}
			}
			else
			{
#ifdef NLSOUND_STREAM_FILE_DEBUG
				nldebug("play waiting, hop onto waiting list %s", getStreamFileSound()->getFilePath().c_str());
#endif
				m_WaitingForPlay = true;
				CAudioMixerUser *mixer = CAudioMixerUser::instance();
				mixer->addSourceWaitingForPlay(this);
			}
		}
		else
		{
			// thread went kaboom while not started playing yet, probably the audiodecoder cannot be started
			// don't play, clear the flag before stop(), this source is the mixer's current waiting entry
			m_WaitingForPlay = false;
			stop();
		}
	}
	else if (!_Playing)
	{
#ifdef NLSOUND_STREAM_FILE_DEBUG
		nldebug("play go %s", getStreamFileSound()->getFilePath().c_str());
#endif
		//if (!m_WaitingForPlay)
		//{
			// thread may be stopping from stop call
			m_Thread->wait();
		//}
		//else
		//{
		//	nlwarning("Already waiting for play");
		//}
		std::string filepath = getStreamFileSound()->getFilePath();
		m_LookupPath = NLMISC::CPath::lookup(filepath, false, false);
		if (m_LookupPath.empty())
		{
			nlwarning("Music file %s does not exist!", filepath.c_str());
			stop();
			return;
		}
		if (!getStreamFileSound()->getAsync())
		{
			if (!prepareDecoder())
			{
				stop();
				return;
			}
		}
		// else load audiodecoder in thread
		m_WaitingForPlay = true;
		m_Thread->start();
		m_Thread->setPriority(NLMISC::ThreadPriorityHighest);
		if (!getStreamFileSound()->getAsync())
		{
			// wait until at least one buffer is ready
			while (!hasFilledBuffersAvailable() && m_WaitingForPlay && m_Thread->isRunning())
			{
#ifdef NLSOUND_STREAM_FILE_DEBUG
				nldebug("wait buffer");
#endif
				NLMISC::nlSleep(100);
			}
			if (m_WaitingForPlay && m_Thread->isRunning())
			{
				bool play = playInt();
				if (!_Playing)
				{
					nlwarning("Failed to synchronously start playing a file stream source");
				}
				if (!play)
					stop();
			}
			else
			{
				// the decoder ended before the first buffer
				m_WaitingForPlay = false;
				stop();
			}
		}
		else
		{
			CAudioMixerUser *mixer = CAudioMixerUser::instance();
			mixer->addSourceWaitingForPlay(this);
		}
	}
	else
	{
		nlwarning("Already playing");
	}

	
	/*if (!m_WaitingForPlay)
	{
		m_WaitingForPlay = true;

		m_Thread->wait(); // thread must have stopped to restart it!

		m_Thread->start();
		m_Thread->setPriority(NLMISC::ThreadPriorityHighest);
	}

	CStreamSource::play();*/
}

void CStreamFileSource::stop()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("stop %s", getStreamFileSound()->getFilePath().c_str());
#endif

	CStreamSource::stopInt();

#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("stopInt ok");
#endif

	if (_Spawn)
	{
		if (_SpawnEndCb != nullptr)
			_SpawnEndCb(this, _CbUserParam);
		m_Thread->wait();
		delete this;
	}

#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("stop ok");
#endif

	// thread will check _Playing to stop
}

bool CStreamFileSource::isPlaying()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("isPlaying");
#endif

	return m_Thread->isRunning();
}

void CStreamFileSource::pause()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("pause");
#endif

	if (!m_Paused)
	{
		// thread checks for this to not delete the audio decoder
		m_Paused = true;
		
		// stop the underlying system
		CStreamSource::stop();

		// thread will check _Playing to stop
	}
	else
	{
		nlwarning("Already paused");
	}
}

void CStreamFileSource::resume()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("resume");
#endif

	if (m_Paused)
	{
		m_Thread->wait(); // thread must have stopped to restart it!
		
		play();
	}
	else
	{
		nlwarning("Not paused");
	}
}

bool CStreamFileSource::isEnded()
{
	return m_DecodingEnded || (!m_Thread->isRunning() && !_Playing && !m_WaitingForPlay && !m_Paused);
}

float CStreamFileSource::getLength()
{
	// there is no decoder before the source plays, and none when the file could not be opened
	if (!m_AudioDecoder)
		return 0.f;
	return m_AudioDecoder->getLength();
}

bool CStreamFileSource::isLoadingAsync()
{
	return m_WaitingForPlay;
}

bool CStreamFileSource::prepareDecoder()
{
	// creates a new decoder or keeps going with the current decoder if the stream was paused

	if (m_Paused)
	{
		// handle paused!
		m_Paused = false;
	}
	else if (m_AudioDecoder) // audio decoder should normally not exist when not paused and starting the thread
	{
		nlwarning("CAudioDecoder already exists, possible thread race bug with pause");			
		delete m_AudioDecoder;
		m_AudioDecoder = nullptr;
	}
	if (!m_AudioDecoder)
	{
		// load the file
		nlassert(!m_LookupPath.empty());
		m_AudioDecoder = IAudioDecoder::createAudioDecoder(m_LookupPath, getStreamFileSound()->getAsync(), getStreamFileSound()->getLooping());
		if (!m_AudioDecoder)
		{
			nlwarning("Failed to create IAudioDecoder, likely invalid format");
			return false;
		}
		// the stream buffers of the sound drivers are mono or stereo, as in CAsyncFileManagerSound::CLoadWavFile::run
		uint8 channels = m_AudioDecoder->getChannels();
		if (channels != 1 && channels != 2)
		{
			nlwarning("Cannot play the music file '%s', its decoder gives %u channels and only mono and stereo are supported", m_LookupPath.c_str(), (uint)channels);
			delete m_AudioDecoder;
			m_AudioDecoder = nullptr;
			return false;
		}
		this->setFormat(m_AudioDecoder->getChannels(), m_AudioDecoder->getBitsPerSample(), (uint32)m_AudioDecoder->getSamplesPerSec());
	}
	uint samples, bytes;
	this->getRecommendedBufferSize(samples, bytes);
	this->preAllocate(bytes * 2);

	return true;
}

inline bool CStreamFileSource::bufferMore(uint bytes) // buffer from bytes (minimum) to bytes * 2 (maximum)
{
	uint8 *buffer = this->lock(bytes * 2);
	if (buffer)
	{
		uint32 result = m_AudioDecoder->getNextBytes(buffer, bytes, bytes * 2);
		this->unlock(result);
		return true;
	}
	return false;
}

void CStreamFileSource::run()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("run %s", getStreamFileSound()->getFilePath().c_str());
#endif

	try
	{
		if (!decode())
		{
			NLMISC::CBigFile::getInstance().currentThreadFinished();
			return;
		}
	}
	catch (const std::exception &e)
	{
		// nothing above the thread catches: the play ends, not the process
		nlwarning("Music file '%s' stops: %s", m_LookupPath.c_str(), e.what());
	}
	if (m_Paused)
	{
		// don't delete anything
	}
	else
	{
		delete m_AudioDecoder;
		m_AudioDecoder = nullptr;
		// _Playing cannot be used to detect play state because its required in cleanup
		// Using m_AudioDecoder in isEnded() may result race condition (decoder is only created after thread is started)
		m_DecodingEnded = !m_WaitingForPlay;
	}
	// each play runs a new thread, its big file handles stay open until closed here;
	// a decoder never reads through them after opening, its big file member is loaded
	NLMISC::CBigFile::getInstance().currentThreadFinished();
	// drop buffers
	{
		NLMISC::CAutoMutex<NLMISC::CMutex> autoMutex(m_BufferMutex);
		m_FreeBuffers = 3;
		m_NextBuffer = 0;
	}

#ifdef NLSOUND_STREAM_FILE_DEBUG
	nldebug("run end %s", getStreamFileSound()->getFilePath().c_str());
#endif
}

bool CStreamFileSource::decode()
{
#ifdef NLSOUND_STREAM_FILE_DEBUG
	uint dumpI = 0;
#endif

	bool looping = _Looping;
	if (getStreamFileSound()->getAsync())
	{
		if (!prepareDecoder())
			return false;
	}
	// the decoder starts with the sound's looping, setLooping() may have changed it before play()
	m_AudioDecoder->setLooping(looping);
	uint samples, bytes;
	this->getRecommendedBufferSize(samples, bytes);
	uint32 doSleep = 10;
	m_DecodingEnded = false;
	while (isPlayingOrWaiting())
	{
		if (!m_AudioDecoder->isMusicEnded())
		{
#ifdef NLSOUND_STREAM_FILE_DEBUG
			++dumpI;
			if (!(dumpI % 100)) 
			{
				nldebug("buffer %s %s %s", _Playing ? "PLAYING" : "NP", m_WaitingForPlay ? "WAITING" : "NW", getStreamFileSound()->getFilePath().c_str());
				nldebug("gain %f", hasPhysicalSource() ? getPhysicalSource()->getGain() : -1.0f);
			}
#endif

			bool newLooping = _Looping;
			if (looping != newLooping)
			{
				m_AudioDecoder->setLooping(newLooping);
				looping = newLooping;
			}
			
			// reduce sleeping time if nothing was buffered, at least 1 ms
			if (bufferMore(bytes)) doSleep = this->getRecommendedSleepTime();
			else doSleep = max(this->getRecommendedSleepTime() >> 2, (uint32)1); // /4
			NLMISC::nlSleep(doSleep);
		}
		else
		{
			// wait until done playing buffers
			while (this->hasFilledBuffersAvailable() && isPlayingOrWaiting())
			{
#ifdef NLSOUND_STREAM_FILE_DEBUG
				nldebug("music ended, wait until done %s", getStreamFileSound()->getFilePath().c_str());
#endif
				NLMISC::nlSleep(40);
			}
			// stop the physical source
			// if (hasPhysicalSource())
			// 	getPhysicalSource()->stop();
			// the audio mixer will call stop on the logical source
			break;
		}
	}
	return true;
}

bool CStreamFileSource::isPlayingOrWaiting()
{
	NLMISC::CAutoMutex<NLMISC::CMutex> autoMutex(m_BufferMutex);
	return _Playing || m_WaitingForPlay;
}

} /* namespace NLSOUND */

/* end of file */
