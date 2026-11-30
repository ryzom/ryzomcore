/**
 * \file ctrl_test_client.h
 * \brief A client of a control endpoint for the tests: it finds the endpoint by name in the
 * registry, checks it as nel_mcp does (the pipe of the record's process), and calls methods over the
 * same transport and protocol (NLMISC::CLocalPipe, ctrl_protocol.h).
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

#ifndef NL_MATERIAL_EDITOR_CTRL_TEST_CLIENT_H
#define NL_MATERIAL_EDITOR_CTRL_TEST_CLIENT_H

#include <nel/misc/types_nl.h>
#include <nel/misc/ctrl_protocol.h>
#include <nel/misc/json.h>
#include <nel/misc/local_pipe.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

/// One answer of an endpoint.
struct SCtrlAnswer
{
	/// A result came (not an error, not a timeout, not a closed connection)
	bool Ok = false;
	/// The error of the endpoint, or why there is no answer
	std::string Error;
	/// "result" of the answer (for an error: its details)
	NLMISC::CJsonValue Result;
	/// The whole answer: result, frame, time, state
	NLMISC::CJsonValue Wrapper;
	/// The data frames of the answer: content type and bytes
	std::vector<std::pair<std::string, std::string>> Data;
};

class CCtrlTestClient
{
public:
	CCtrlTestClient();
	~CCtrlTestClient();

	/// Connects to the running endpoint of a name in the registry of this process (NEL_CTRL_REGISTRY),
	/// waiting for it up to timeoutMs; the pipe must be the one of the record's process.
	bool connect(const std::string &name, std::string &error, int timeoutMs = 30000);
	void close();
	bool isOpen() const { return m_Pipe.isOpen(); }

	const NLMISC::CJsonValue &hello() const { return m_Hello; }
	uint32 pid() const { return m_Pid; }

	/// A call and its answer, within timeoutMs
	SCtrlAnswer call(const std::string &method, const NLMISC::CJsonValue &args = NLMISC::CJsonValue(), int timeoutMs = 60000);
	/// A call without waiting; its id
	std::string send(const std::string &method, const NLMISC::CJsonValue &args = NLMISC::CJsonValue());
	SCtrlAnswer wait(const std::string &id, int timeoutMs = 60000);
	/// Bytes as they are, for the tests of what an endpoint refuses
	bool sendRaw(const std::string &bytes);
	/// Reads until the endpoint closes the connection or the time runs out; true when it closed it
	bool waitClosed(int timeoutMs);

	/// The record of the endpoint of a name in the registry, running or not; false when there is none
	static bool findRecord(const std::string &name, NLMISC::CJsonValue &record, std::string &error);

private:
	/// Reads what arrived and files the answers; false when the connection closed or broke
	bool pump(std::string &error);

	NLMISC::CLocalPipe m_Pipe;
	NLMISC::CCtrlMessageReader m_Reader;
	NLMISC::CJsonValue m_Hello;
	uint32 m_Pid;
	uint m_Next;
	std::map<std::string, SCtrlAnswer> m_Answers;
	std::map<std::string, std::vector<std::pair<std::string, std::string>>> m_Data;
};

#endif // NL_MATERIAL_EDITOR_CTRL_TEST_CLIENT_H
