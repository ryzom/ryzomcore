// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#include <nel/misc/command.h>

#include <string>
#include <vector>

using std::string;
using std::vector;

vector<string> callList;

class TTest : public NLMISC::ICommandsHandler
{
protected:
	std::string _Name;

public:
	const std::string &getCommandHandlerName() const
	{
		return _Name;
	}

	void setName(const std::string &name)
	{
		nlassert(_Name.empty());
		_Name = name;

		registerCommandsHandler();
	}

	NLMISC_COMMAND_HANDLER_TABLE_BEGIN(TTest)
	NLMISC_COMMAND_HANDLER_ADD(TTest, theCommand1, "help", "args")
	NLMISC_COMMAND_HANDLER_ADD(TTest, theCommand2, "other help", "other args")
	NLMISC_COMMAND_HANDLER_TABLE_END

	NLMISC_CLASS_COMMAND_DECL(theCommand1)
	{
		callList.push_back(_Name + ".theCommand1");
		return true;
	}

	NLMISC_CLASS_COMMAND_DECL(theCommand2)
	{
		callList.push_back(_Name + ".theCommand2");
		return true;
	}
};

class TTestDerived : public TTest
{
public:
	NLMISC_COMMAND_HANDLER_TABLE_EXTEND_BEGIN(TTestDerived, TTest)
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived, derivedCommand, "help", "args")
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived, commandToOverride, "help", "args")
	NLMISC_COMMAND_HANDLER_TABLE_END

	NLMISC_CLASS_COMMAND_DECL(derivedCommand)
	{
		callList.push_back(_Name + ".derivedCommand");
		return true;
	}

	NLMISC_CLASS_COMMAND_DECL(commandToOverride)
	{
		callList.push_back(_Name + ".commandToOverride");
		return true;
	}
};

class TTestDerived2 : public TTestDerived
{
public:
	NLMISC_COMMAND_HANDLER_TABLE_EXTEND_BEGIN(TTestDerived2, TTestDerived)
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived2, derivedCommand2, "help", "args")
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived2, commandToOverride, "help", "args")
	NLMISC_COMMAND_HANDLER_TABLE_END

	NLMISC_CLASS_COMMAND_DECL(derivedCommand2)
	{
		callList.push_back(_Name + ".derivedCommand2");
		return true;
	}

	NLMISC_CLASS_COMMAND_DECL(commandToOverride)
	{
		callList.push_back(_Name + ".command Overidden");
		return true;
	}
};

class TTestDerived3 : public TTestDerived2
{
	// empty class
};

class TTestDerived4 : public TTestDerived3
{
public:
	NLMISC_COMMAND_HANDLER_TABLE_EXTEND_BEGIN(TTestDerived4, TTestDerived3)
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived4, derivedCommand4, "help", "args")
	NLMISC_COMMAND_HANDLER_ADD(TTestDerived4, theCommand1, "help", "args")
	NLMISC_COMMAND_HANDLER_TABLE_END

	NLMISC_CLASS_COMMAND_DECL(derivedCommand4)
	{
		callList.push_back(_Name + ".derivedCommand4");
		return true;
	}

	NLMISC_CLASS_COMMAND_DECL(theCommand1)
	{
		callList.push_back(_Name + ".recallBase");
		NLMISC_CLASS_COMMAND_CALL_BASE(TTestDerived3, theCommand1);
		return true;
	}
};

class CUTMiscCommand : public testing::Test
{
protected:
	TTest *t1 = nullptr;
	TTest *t2 = nullptr;

	void SetUp() override
	{
		ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
		t1 = nullptr;
		t2 = nullptr;
	}

	void TearDown() override
	{
		delete t1;
		delete t2;
		callList.clear();
	}
};
TEST_F(CUTMiscCommand, derivedClassAndBaseCall)
{
	TTestDerived4 t4;
	t4.setName("T4");

	NLMISC::ICommand::execute("T4.derivedCommand4", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 1);
	ASSERT_EQ(callList[0], "T4.derivedCommand4");

	NLMISC::ICommand::execute("T4.theCommand1", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 3);
	ASSERT_EQ(callList[1], "T4.recallBase");
	ASSERT_EQ(callList[2], "T4.theCommand1");
}

TEST_F(CUTMiscCommand, derivedClass)
{
	TTestDerived t1;
	t1.setName("T1");
	TTestDerived2 t2;
	t2.setName("T2");

	NLMISC::ICommand::execute("T1.theCommand1", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 1);
	ASSERT_EQ(callList[0], "T1.theCommand1");

	NLMISC::ICommand::execute("T1.derivedCommand", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 2);
	ASSERT_EQ(callList[1], "T1.derivedCommand");

	NLMISC::ICommand::execute("T1.commandToOverride", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 3);
	ASSERT_EQ(callList[2], "T1.commandToOverride");

	NLMISC::ICommand::execute("T2.theCommand1", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 4);
	ASSERT_EQ(callList[3], "T2.theCommand1");

	NLMISC::ICommand::execute("T2.derivedCommand", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 5);
	ASSERT_EQ(callList[4], "T2.derivedCommand");

	NLMISC::ICommand::execute("T2.commandToOverride", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 6);
	ASSERT_EQ(callList[5], "T2.command Overidden");
}

TEST_F(CUTMiscCommand, createOneInstance)
{
	t1 = new TTest;
	t1->setName("inst1");

	ASSERT_TRUE(callList.empty());

	NLMISC::ICommand::execute("inst1.theCommand1", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 1);
	ASSERT_EQ(callList[0], "inst1.theCommand1");

	NLMISC::ICommand::execute("inst1.theCommand2", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 2);
	ASSERT_EQ(callList[0], "inst1.theCommand1");
	ASSERT_EQ(callList[1], "inst1.theCommand2");

	// createAnotherInstance
	t2 = new TTest;
	t2->setName("inst2");

	ASSERT_EQ(callList.size(), 2);

	NLMISC::ICommand::execute("inst2.theCommand1", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 3);
	ASSERT_EQ(callList[0], "inst1.theCommand1");
	ASSERT_EQ(callList[1], "inst1.theCommand2");
	ASSERT_EQ(callList[2], "inst2.theCommand1");

	NLMISC::ICommand::execute("inst2.theCommand2", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 4);
	ASSERT_EQ(callList[0], "inst1.theCommand1");
	ASSERT_EQ(callList[1], "inst1.theCommand2");
	ASSERT_EQ(callList[2], "inst2.theCommand1");
	ASSERT_EQ(callList[3], "inst2.theCommand2");

	// deleteOneInstance
	delete t1;
	t1 = nullptr;

	NLMISC::ICommand::execute("inst1.theCommand2", *NLMISC::InfoLog);
	ASSERT_EQ(callList.size(), 4);
	ASSERT_EQ(callList[0], "inst1.theCommand1");
	ASSERT_EQ(callList[1], "inst1.theCommand2");
	ASSERT_EQ(callList[2], "inst2.theCommand1");
	ASSERT_EQ(callList[3], "inst2.theCommand2");
}

// The command line as text: parsing, escaping an argument, composing a line

NLMISC_COMMAND(utRecordArgs, "records its arguments", "<args>")
{
	string call = "utRecordArgs";
	for (size_t i = 0; i < args.size(); ++i)
		call += "|" + args[i];
	callList.push_back(call);
	callList.push_back(rawCommandString);
	return true;
}

NLMISC_COMMAND(utRecordPlain, "records its arguments, control characters off", "<args>")
{
	string call = "utRecordPlain";
	for (size_t i = 0; i < args.size(); ++i)
		call += "|" + args[i];
	callList.push_back(call);
	return true;
}

class CUTMiscCommandLine : public testing::Test
{
protected:
	NLMISC::CLog m_Log;

	void SetUp() override
	{
		ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
		NLMISC::ICommand::enableControlCharForCommand("utRecordPlain", false);
		callList.clear();
	}

	void TearDown() override
	{
		NLMISC::ICommand::enableControlCharForCommand("utRecordPlain", true);
		callList.clear();
	}

	/// The values an argument must come through with
	static vector<string> values()
	{
		vector<string> v;
		v.push_back("plain");
		v.push_back("");
		v.push_back("two words");
		v.push_back(" lead and trail ");
		v.push_back("a;b");
		v.push_back(";");
		v.push_back("\"quoted\"");
		v.push_back("a\"b");
		v.push_back("\"");
		v.push_back("back\\slash");
		v.push_back("\\");
		v.push_back("ends\\");
		v.push_back("line\nend");
		v.push_back("\r\n");
		v.push_back("tab\there");
		v.push_back("x; utRecordArgs injected");
		v.push_back("\"; utRecordArgs injected; \"");
		v.push_back("\\\"; utRecordArgs injected");
		v.push_back("\xc3\xa9t\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e");
		return v;
	}
};

TEST_F(CUTMiscCommandLine, parseSplitsCommandsAndArguments)
{
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("first a  b ;second \"c d\" e\\;f;  third", commands, m_Log, true));
	ASSERT_EQ(commands.size(), 3u);
	EXPECT_EQ(commands[0].CommandName, "first");
	ASSERT_EQ(commands[0].CommandArgs.size(), 2u);
	EXPECT_EQ(commands[0].CommandArgs[0], "a");
	EXPECT_EQ(commands[0].CommandArgs[1], "b");
	EXPECT_EQ(commands[0].RawCommandString, "first a  b ");
	EXPECT_EQ(commands[1].CommandName, "second");
	ASSERT_EQ(commands[1].CommandArgs.size(), 2u);
	EXPECT_EQ(commands[1].CommandArgs[0], "c d");
	EXPECT_EQ(commands[1].CommandArgs[1], "e;f");
	EXPECT_EQ(commands[1].RawCommandString, "second \"c d\" e\\;f");
	EXPECT_EQ(commands[2].CommandName, "third");
	EXPECT_TRUE(commands[2].CommandArgs.empty());
	// nothing ran
	EXPECT_TRUE(callList.empty());
}

TEST_F(CUTMiscCommandLine, parseKeepsAnEmptyQuotedArgument)
{
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("cmd \"\" x \"\"", commands, m_Log, true));
	ASSERT_EQ(commands.size(), 1u);
	ASSERT_EQ(commands[0].CommandArgs.size(), 3u);
	EXPECT_EQ(commands[0].CommandArgs[0], "");
	EXPECT_EQ(commands[0].CommandArgs[1], "x");
	EXPECT_EQ(commands[0].CommandArgs[2], "");
}

TEST_F(CUTMiscCommandLine, parseOfAnEmptyLineIsNoCommand)
{
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("  ; ;\t", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
}

TEST_F(CUTMiscCommandLine, parseRefusesALineItCannotRead)
{
	vector<NLMISC::CParsedCommand> commands;
	EXPECT_FALSE(NLMISC::ICommand::parseCommandLine("ok a; cmd \"not closed", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
	EXPECT_FALSE(NLMISC::ICommand::parseCommandLine("cmd a\\q", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
	EXPECT_FALSE(NLMISC::ICommand::parseCommandLine("cmd \"a\\q\"", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
	EXPECT_FALSE(NLMISC::ICommand::parseCommandLine("cmd a\\", commands, m_Log, true));
	EXPECT_TRUE(commands.empty());
	// and execute() runs nothing of such a line
	EXPECT_FALSE(NLMISC::ICommand::execute("utRecordArgs a; utRecordArgs \"not closed", m_Log, true));
	EXPECT_TRUE(callList.empty());
}

TEST_F(CUTMiscCommandLine, parseWithControlCharactersOff)
{
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("utRecordPlain hello; \"i am busy\" \\never \"\" ; utRecordArgs x", commands, m_Log, true));
	ASSERT_EQ(commands.size(), 1u);
	EXPECT_EQ(commands[0].CommandName, "utRecordPlain");
	ASSERT_EQ(commands[0].CommandArgs.size(), 9u);
	EXPECT_EQ(commands[0].CommandArgs[0], "hello;");
	EXPECT_EQ(commands[0].CommandArgs[1], "\"i");
	EXPECT_EQ(commands[0].CommandArgs[2], "am");
	EXPECT_EQ(commands[0].CommandArgs[3], "busy\"");
	EXPECT_EQ(commands[0].CommandArgs[4], "\\never");
	EXPECT_EQ(commands[0].CommandArgs[5], "\"\"");
	EXPECT_EQ(commands[0].CommandArgs[6], ";");
	EXPECT_EQ(commands[0].CommandArgs[7], "utRecordArgs");
	EXPECT_EQ(commands[0].CommandArgs[8], "x");
	// a command before it still ends at its semicolon
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine("utRecordArgs a;utRecordPlain b;c", commands, m_Log, true));
	ASSERT_EQ(commands.size(), 2u);
	ASSERT_EQ(commands[1].CommandArgs.size(), 1u);
	EXPECT_EQ(commands[1].CommandArgs[0], "b;c");
}

TEST_F(CUTMiscCommandLine, escapedArgumentReadsBack)
{
	const vector<string> v = values();
	for (size_t i = 0; i < v.size(); ++i)
	{
		SCOPED_TRACE(v[i]);
		// alone, and with a command after it that must stay the only other command
		const string line = "cmd " + NLMISC::ICommand::escapeArg(v[i]) + " tail;next";
		vector<NLMISC::CParsedCommand> commands;
		ASSERT_TRUE(NLMISC::ICommand::parseCommandLine(line, commands, m_Log, true));
		ASSERT_EQ(commands.size(), 2u);
		EXPECT_EQ(commands[0].CommandName, "cmd");
		ASSERT_EQ(commands[0].CommandArgs.size(), 2u);
		EXPECT_EQ(commands[0].CommandArgs[0], v[i]);
		EXPECT_EQ(commands[0].CommandArgs[1], "tail");
		EXPECT_EQ(commands[1].CommandName, "next");
		EXPECT_TRUE(commands[1].CommandArgs.empty());
	}
	// an argument that needs nothing is left as it is
	EXPECT_EQ(NLMISC::ICommand::escapeArg("plain"), "plain");
	EXPECT_EQ(NLMISC::ICommand::escapeArg("p|a=i.n$"), "p|a=i.n$");
	EXPECT_EQ(NLMISC::ICommand::escapeArg(""), "\"\"");
}

TEST_F(CUTMiscCommandLine, composedLineReadsBack)
{
	const vector<string> v = values();
	string line;
	ASSERT_TRUE(NLMISC::ICommand::composeCommandLine("utRecordArgs", v, line));
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine(line, commands, m_Log, true));
	ASSERT_EQ(commands.size(), 1u);
	EXPECT_EQ(commands[0].CommandName, "utRecordArgs");
	EXPECT_EQ(commands[0].CommandArgs, v);
	EXPECT_EQ(commands[0].RawCommandString, line);

	// a name that needs quotes
	ASSERT_TRUE(NLMISC::ICommand::composeCommandLine("two words", vector<string>(1, "a b"), line));
	EXPECT_EQ(line, "\"two words\" \"a b\"");
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine(line, commands, m_Log, true));
	ASSERT_EQ(commands.size(), 1u);
	EXPECT_EQ(commands[0].CommandName, "two words");
	ASSERT_EQ(commands[0].CommandArgs.size(), 1u);
	EXPECT_EQ(commands[0].CommandArgs[0], "a b");
}

TEST_F(CUTMiscCommandLine, composeWithControlCharactersOff)
{
	vector<string> args;
	args.push_back("hello;");
	args.push_back("\"quoted\"");
	args.push_back("back\\slash");
	string line;
	EXPECT_TRUE(NLMISC::ICommand::composeCommandLine("utRecordPlain", args, line));
	EXPECT_EQ(line, "utRecordPlain hello; \"quoted\" back\\slash");
	vector<NLMISC::CParsedCommand> commands;
	ASSERT_TRUE(NLMISC::ICommand::parseCommandLine(line, commands, m_Log, true));
	ASSERT_EQ(commands.size(), 1u);
	EXPECT_EQ(commands[0].CommandArgs, args);

	// what such a command cannot take as one argument
	args.clear();
	args.push_back("two words");
	EXPECT_FALSE(NLMISC::ICommand::composeCommandLine("utRecordPlain", args, line));
	EXPECT_EQ(line, "utRecordPlain two words");
	args.clear();
	args.push_back("");
	EXPECT_FALSE(NLMISC::ICommand::composeCommandLine("utRecordPlain", args, line));
}

TEST_F(CUTMiscCommandLine, executeRunsWhatParseGives)
{
	ASSERT_TRUE(NLMISC::ICommand::execute("utRecordArgs \"a;b\" \"\" c; utRecordPlain d;e \"f", m_Log, true));
	ASSERT_EQ(callList.size(), 3u);
	EXPECT_EQ(callList[0], "utRecordArgs|a;b||c");
	EXPECT_EQ(callList[1], "utRecordArgs \"a;b\" \"\" c");
	EXPECT_EQ(callList[2], "utRecordPlain|d;e|\"f");
}

TEST_F(CUTMiscCommandLine, executeParsedRunsOneCommandWithoutParsing)
{
	NLMISC::CParsedCommand command;
	command.CommandName = "utRecordArgs";
	command.CommandArgs.push_back("x; utRecordArgs injected");
	command.CommandArgs.push_back("");
	command.RawCommandString = "utRecordArgs as given";
	ASSERT_TRUE(NLMISC::ICommand::executeParsed(command, m_Log, true));
	ASSERT_EQ(callList.size(), 2u);
	EXPECT_EQ(callList[0], "utRecordArgs|x; utRecordArgs injected|");
	EXPECT_EQ(callList[1], "utRecordArgs as given");

	command.CommandName = "utNoSuchCommand";
	EXPECT_FALSE(NLMISC::ICommand::executeParsed(command, m_Log, true));
}

TEST_F(CUTMiscCommandLine, executeArgsGivesTheComposedLineAsRawString)
{
	vector<string> args;
	args.push_back("a b");
	args.push_back("");
	args.push_back("c;d");
	ASSERT_TRUE(NLMISC::ICommand::executeArgs("utRecordArgs", args, m_Log, true));
	ASSERT_EQ(callList.size(), 2u);
	EXPECT_EQ(callList[0], "utRecordArgs|a b||c;d");
	EXPECT_EQ(callList[1], "utRecordArgs \"a b\" \"\" \"c;d\"");
}
