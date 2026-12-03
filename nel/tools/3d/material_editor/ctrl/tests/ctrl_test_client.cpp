/**
 * \file ctrl_test_client.cpp
 * \brief See ctrl_test_client.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "ctrl_test_client.h"

#include <nel/misc/common.h>
#include <nel/misc/time_nl.h>

using NLMISC::CJsonValue;

CCtrlTestClient::CCtrlTestClient()
    : m_Reader(256 * 1024 * 1024, 256 * 1024 * 1024)
    , m_Pid(0)
    , m_Next(0)
{
}

CCtrlTestClient::~CCtrlTestClient()
{
	close();
}

void CCtrlTestClient::close()
{
	m_Pipe.close();
	m_Reader.clear();
	m_Answers.clear();
	m_Data.clear();
}

bool CCtrlTestClient::findRecord(const std::string &name, CJsonValue &record, std::string &error)
{
	std::string dir;
	if (!NLMISC::CCtrlRegistry::getDirectory(dir, false, error))
		return false;
	std::vector<std::string> paths;
	NLMISC::CCtrlRegistry::listRecords(dir, paths);
	bool found = false;
	for (const std::string &path : paths)
	{
		CJsonValue candidate;
		std::string readError;
		if (!NLMISC::CCtrlRegistry::readRecord(path, candidate, readError) || candidate.get("name").getString() != name)
			continue;
		const uint32 pid = (uint32)candidate.get("pid").getInt(0);
		const bool alive = NLMISC::CCtrlRegistry::probeProcess(pid, (uint64)candidate.get("start_time").getInt(0)) == NLMISC::CCtrlRegistry::ProcessRunning;
		// a running one before any other
		if (!found || (alive && candidate.get("state").getString() == "running"))
		{
			record = candidate;
			found = true;
			if (alive && candidate.get("state").getString() == "running")
				break;
		}
	}
	if (!found)
		error = "no record of '" + name + "' in '" + dir + "'";
	return found;
}

bool CCtrlTestClient::connect(const std::string &name, std::string &error, int timeoutMs)
{
	close();
	const NLMISC::TTime deadline = NLMISC::CTime::getLocalTime() + timeoutMs;
	for (;;)
	{
		CJsonValue record;
		if (findRecord(name, record, error) && record.get("state").getString() == "running")
		{
			std::string dir;
			NLMISC::CCtrlRegistry::getDirectory(dir, false, error);
			m_Pid = (uint32)record.get("pid").getInt(0);
			const std::string path = NLMISC::CCtrlRegistry::endpointPath(dir, name, m_Pid);
			if (record.get("endpoint").getString() != path)
			{
				error = "the record names the endpoint '" + record.get("endpoint").getString() + "', not '" + path + "'";
				return false;
			}
			if (m_Pipe.connect(path, error))
			{
				uint32 peer = 0;
				if (!m_Pipe.getPeerProcessId(peer, error) || peer != m_Pid)
				{
					error = NLMISC::toString("the pipe is held by process %u, not by %u of the record", peer, m_Pid);
					m_Pipe.close();
					return false;
				}
				break;
			}
		}
		else if (record.get("state").getString() == "failed")
		{
			error = "the endpoint failed to start: " + record.get("error").getString();
			return false;
		}
		if (NLMISC::CTime::getLocalTime() >= deadline)
		{
			error = "'" + name + "' did not listen in time: " + error;
			return false;
		}
		NLMISC::nlSleep(50);
	}
	// its greeting first
	while (NLMISC::CTime::getLocalTime() < deadline)
	{
		if (!m_Pipe.readAvailable(m_Reader.buffer(), 4 * 1024 * 1024))
		{
			error = "the endpoint closed the connection before its greeting";
			return false;
		}
		NLMISC::CCtrlMessage message;
		std::string readError;
		if (m_Reader.next(message, readError))
		{
			if (message.Fields.size() < 3 || message.Fields[0] != "hello" || !m_Hello.parse(message.Fields[2], readError))
			{
				error = "the endpoint did not begin with its greeting";
				return false;
			}
			std::vector<std::string> fields;
			fields.push_back("hello");
			fields.push_back(NLMISC::toString("%u", NLMISC::CtrlProtocolVersion));
			fields.push_back("nl_material_editor_ctrl_test");
			return m_Pipe.write(NLMISC::joinCtrlLine(fields) + "\n", 10000);
		}
		if (!readError.empty())
		{
			error = readError;
			return false;
		}
		NLMISC::nlSleep(2);
	}
	error = "no greeting in time";
	return false;
}

std::string CCtrlTestClient::send(const std::string &method, const CJsonValue &args)
{
	const std::string id = NLMISC::toString("%u", ++m_Next);
	std::vector<std::string> fields;
	fields.push_back("call");
	fields.push_back(id);
	fields.push_back(method);
	fields.push_back(args.isNull() ? std::string("{}") : args.toString());
	m_Pipe.write(NLMISC::joinCtrlLine(fields) + "\n", 10000);
	return id;
}

bool CCtrlTestClient::sendRaw(const std::string &bytes)
{
	return m_Pipe.write(bytes, 20000);
}

bool CCtrlTestClient::pump(std::string &error)
{
	const bool open = m_Pipe.isOpen() && m_Pipe.readAvailable(m_Reader.buffer(), 16 * 1024 * 1024);
	NLMISC::CCtrlMessage message;
	std::string readError;
	while (m_Reader.next(message, readError))
	{
		if (message.IsData)
		{
			if (message.Fields.size() >= 3)
			{
				const std::string call = message.Fields[1].substr(0, message.Fields[1].find('.'));
				m_Data[call].push_back(std::make_pair(message.Fields[2], message.Data));
			}
			continue;
		}
		if (message.Fields.size() < 2 || (message.Fields[0] != "result" && message.Fields[0] != "error"))
			continue;
		SCtrlAnswer answer;
		const bool isError = message.Fields[0] == "error";
		const std::string json = isError ? (message.Fields.size() >= 4 ? message.Fields[3] : std::string()) : (message.Fields.size() >= 3 ? message.Fields[2] : std::string());
		std::string parseError;
		if (!json.empty() && !answer.Wrapper.parse(json, parseError))
			answer.Error = "the answer is not JSON: " + parseError;
		answer.Result = answer.Wrapper.get("result");
		answer.Ok = !isError && answer.Error.empty();
		if (isError)
			answer.Error = message.Fields.size() >= 3 ? message.Fields[2] : std::string("error");
		answer.Data = m_Data[message.Fields[1]];
		m_Data.erase(message.Fields[1]);
		m_Answers[message.Fields[1]] = answer;
	}
	if (!readError.empty())
	{
		error = "the stream broke: " + readError;
		m_Pipe.close();
		return false;
	}
	if (!open)
	{
		error = "the endpoint closed the connection";
		return false;
	}
	return true;
}

SCtrlAnswer CCtrlTestClient::wait(const std::string &id, int timeoutMs)
{
	const NLMISC::TTime deadline = NLMISC::CTime::getLocalTime() + timeoutMs;
	for (;;)
	{
		std::string error;
		const bool open = pump(error);
		std::map<std::string, SCtrlAnswer>::iterator it = m_Answers.find(id);
		if (it != m_Answers.end())
		{
			SCtrlAnswer answer = it->second;
			m_Answers.erase(it);
			return answer;
		}
		if (!open)
		{
			SCtrlAnswer answer;
			answer.Error = error;
			return answer;
		}
		if (NLMISC::CTime::getLocalTime() >= deadline)
		{
			SCtrlAnswer answer;
			answer.Error = NLMISC::toString("no answer within %d ms", timeoutMs);
			return answer;
		}
		NLMISC::nlSleep(1);
	}
}

SCtrlAnswer CCtrlTestClient::call(const std::string &method, const CJsonValue &args, int timeoutMs)
{
	return wait(send(method, args), timeoutMs);
}

bool CCtrlTestClient::waitClosed(int timeoutMs)
{
	const NLMISC::TTime deadline = NLMISC::CTime::getLocalTime() + timeoutMs;
	while (NLMISC::CTime::getLocalTime() < deadline)
	{
		std::string error;
		if (!pump(error))
			return true;
		NLMISC::nlSleep(5);
	}
	return false;
}
