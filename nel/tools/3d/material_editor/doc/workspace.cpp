/**
 * \file workspace.cpp
 * \brief See workspace.h.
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

#include "workspace.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/debug.h>
#include <nel/pipeline/asset_paths.h>

#include <algorithm>
#include <set>

namespace NLMTLDOC {

const char *TextureSearchPathsGroup = "Texture search paths of nel.cfg";

namespace {

// clang-format off
const char *s_ListNames[WorkspaceListCount] = {
	"MapSourceDirectories",
	"MapUncompressedSourceDirectories",
	"MapPanoplySourceDirectories",
	"WaterMapSourceDirectories",
	"ShapeSourceDirectories",
	"VegetSourceDirectories",
	"IgOtherSourceDirectories",
	"IgLandSourceDirectories",
	"ClodSourceDirectories",
};
const char *s_ListMarks[WorkspaceListCount] = {
	"map",
	"uncompressed",
	"panoply",
	"water",
	"shape",
	"veget",
	"ig other",
	"ig land",
	"clod",
};
// clang-format on

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

/// Two spellings of one folder are one folder where the file system ignores case.
QString folderKey(const QString &path)
{
	QString key = QDir::cleanPath(path);
#ifdef Q_OS_WIN
	key = key.toLower();
#endif
	return key;
}

QString cleanFolder(QString folder)
{
	folder.replace('\\', '/');
	folder = folder.trimmed();
	while (folder.size() > 1 && folder.endsWith('/') && !folder.endsWith(":/"))
		folder.chop(1);
	return folder;
}

// ---------------------------------------------------------------------------------------------
// The tokens of the part of Python the files are written in

enum TTokenKind
{
	TokenName,
	TokenString,
	TokenNumber,
	TokenOp,
	TokenNewline
};

struct SToken
{
	TTokenKind Kind = TokenOp;
	QString Text;
	/// A string without the f or b prefix: a value as written.
	bool Plain = true;
	int Line = 0;
	int Start = 0;
	int End = 0;
	/// The first token of a logical line: the column it starts at; -1 for the others.
	int Indent = -1;
};

bool isNameStart(QChar c)
{
	return c.isLetter() || c == QLatin1Char('_');
}

bool isNameChar(QChar c)
{
	return c.isLetterOrNumber() || c == QLatin1Char('_');
}

/// Whether a name in front of a quote is a string prefix, and what it makes of the string.
bool stringPrefix(const QString &name, bool &raw, bool &plain)
{
	const QString lower = name.toLower();
	static const char *s_Prefixes[] = { "r", "u", "f", "b", "rb", "br", "fr", "rf" };
	for (const char *prefix : s_Prefixes)
	{
		if (lower == QLatin1String(prefix))
		{
			raw = lower.contains('r');
			plain = !lower.contains('f') && !lower.contains('b');
			return true;
		}
	}
	return false;
}

/// A string literal from its opening quote at i; i moves past its end.
bool readString(const QString &text, int &i, int &line, bool raw, QString &value, QString &error)
{
	const int n = text.size();
	const QChar quote = text[i];
	const bool triple = i + 2 < n && text[i + 1] == quote && text[i + 2] == quote;
	const int startLine = line;
	i += triple ? 3 : 1;
	value.clear();
	for (;;)
	{
		if (i >= n || (!triple && (text[i] == QLatin1Char('\n') || text[i] == QLatin1Char('\r'))))
		{
			error = QString("line %1: a string that does not end on its line").arg(startLine);
			return false;
		}
		const QChar c = text[i];
		if (c == QLatin1Char('\\') && i + 1 < n)
		{
			const QChar e = text[i + 1];
			// a backslash at the end of a line goes on with the next one (a file with \r\n as with \n)
			if (e == QLatin1Char('\n') || (e == QLatin1Char('\r') && i + 2 < n && text[i + 2] == QLatin1Char('\n')))
			{
				++line;
				i += e == QLatin1Char('\r') ? 3 : 2;
				continue;
			}
			if (raw)
			{
				value += c;
				value += e;
				i += 2;
				continue;
			}
			switch (e.unicode())
			{
			case 'n': value += QLatin1Char('\n'); break;
			case 't': value += QLatin1Char('\t'); break;
			case 'r': value += QLatin1Char('\r'); break;
			case '\\': value += QLatin1Char('\\'); break;
			case '\'': value += QLatin1Char('\''); break;
			case '"': value += QLatin1Char('"'); break;
			default:
				// Python keeps an escape it does not know as it is written
				value += c;
				value += e;
				break;
			}
			i += 2;
			continue;
		}
		if (c == quote && (!triple || (i + 2 < n && text[i + 1] == quote && text[i + 2] == quote)))
		{
			i += triple ? 3 : 1;
			return true;
		}
		if (c == QLatin1Char('\n'))
			++line;
		value += c;
		++i;
	}
}

bool tokenize(const QString &text, std::vector<SToken> &tokens, QString &error)
{
	const int n = text.size();
	int i = 0;
	int line = 1;
	int depth = 0;
	/// The line of the outermost bracket that is open
	int openedAt = 0;
	int indent = 0;
	bool lineStart = true;
	bool lineHasTokens = false;
	const auto newline = [&]() {
		if (lineHasTokens)
		{
			SToken token;
			token.Kind = TokenNewline;
			token.Line = line;
			token.Start = token.End = i;
			tokens.push_back(token);
		}
		lineHasTokens = false;
		lineStart = true;
	};
	while (i < n)
	{
		if (lineStart && depth == 0)
		{
			indent = 0;
			while (i < n && (text[i] == QLatin1Char(' ') || text[i] == QLatin1Char('\t') || text[i] == QLatin1Char('\f')))
			{
				indent = text[i] == QLatin1Char('\t') ? (indent / 8 + 1) * 8 : indent + 1;
				++i;
			}
			lineStart = false;
			continue;
		}
		const QChar c = text[i];
		if (c == QLatin1Char('\n'))
		{
			++i;
			if (depth == 0)
				newline();
			++line;
			continue;
		}
		if (c == QLatin1Char('\r') || c == QLatin1Char(' ') || c == QLatin1Char('\t') || c == QLatin1Char('\f'))
		{
			++i;
			continue;
		}
		if (c == QLatin1Char('#'))
		{
			while (i < n && text[i] != QLatin1Char('\n'))
				++i;
			continue;
		}
		if (c == QLatin1Char('\\'))
		{
			// a line that goes on on the next one
			int j = i + 1;
			if (j < n && text[j] == QLatin1Char('\r'))
				++j;
			if (j < n && text[j] == QLatin1Char('\n'))
			{
				i = j + 1;
				++line;
				continue;
			}
		}
		SToken token;
		token.Line = line;
		token.Start = i;
		token.Indent = lineHasTokens ? -1 : indent;
		if (isNameStart(c))
		{
			int j = i;
			while (j < n && isNameChar(text[j]))
				++j;
			const QString name = text.mid(i, j - i);
			bool raw = false;
			bool plain = true;
			if (j < n && (text[j] == QLatin1Char('"') || text[j] == QLatin1Char('\'')) && stringPrefix(name, raw, plain))
			{
				i = j;
				token.Kind = TokenString;
				token.Plain = plain;
				if (!readString(text, i, line, raw, token.Text, error))
					return false;
			}
			else
			{
				token.Kind = TokenName;
				token.Text = name;
				i = j;
			}
		}
		else if (c == QLatin1Char('"') || c == QLatin1Char('\''))
		{
			token.Kind = TokenString;
			if (!readString(text, i, line, false, token.Text, error))
				return false;
		}
		else if (c.isDigit())
		{
			int j = i;
			while (j < n && (text[j].isLetterOrNumber() || text[j] == QLatin1Char('.') || text[j] == QLatin1Char('_')))
				++j;
			token.Kind = TokenNumber;
			token.Text = text.mid(i, j - i);
			i = j;
		}
		else
		{
			token.Kind = TokenOp;
			static const char *s_Pairs[] = { "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "==", "!=", "<=", ">=", "**", "//", "->", ":=", "<<", ">>" };
			QString op(c);
			if (i + 1 < n)
			{
				const QString pair = text.mid(i, 2);
				for (const char *candidate : s_Pairs)
				{
					if (pair == QLatin1String(candidate))
						op = pair;
				}
			}
			if (op == QLatin1String("[") || op == QLatin1String("(") || op == QLatin1String("{"))
			{
				if (depth++ == 0)
					openedAt = line;
			}
			else if ((op == QLatin1String("]") || op == QLatin1String(")") || op == QLatin1String("}")) && depth > 0)
				--depth;
			token.Text = op;
			i += op.size();
		}
		token.End = i;
		tokens.push_back(token);
		lineHasTokens = true;
	}
	if (depth > 0)
	{
		// the rest of the file would be one statement
		error = QString("line %1: a bracket that does not close").arg(openedAt);
		return false;
	}
	newline();
	return true;
}

// ---------------------------------------------------------------------------------------------
// The statements

typedef std::vector<SToken>::const_iterator TTokenIt;

bool isOp(const SToken &token, const char *op)
{
	return token.Kind == TokenOp && token.Text == QLatin1String(op);
}

int depthChange(const SToken &token)
{
	if (token.Kind != TokenOp)
		return 0;
	if (token.Text == QLatin1String("[") || token.Text == QLatin1String("(") || token.Text == QLatin1String("{"))
		return 1;
	if (token.Text == QLatin1String("]") || token.Text == QLatin1String(")") || token.Text == QLatin1String("}"))
		return -1;
	return 0;
}

/// Splits [begin, end) at an operator outside brackets.
std::vector<std::pair<TTokenIt, TTokenIt>> splitAt(TTokenIt begin, TTokenIt end, const char *op)
{
	std::vector<std::pair<TTokenIt, TTokenIt>> parts;
	int depth = 0;
	TTokenIt start = begin;
	for (TTokenIt it = begin; it != end; ++it)
	{
		if (depth == 0 && isOp(*it, op))
		{
			parts.push_back(std::make_pair(start, it));
			start = it + 1;
			continue;
		}
		depth += depthChange(*it);
	}
	parts.push_back(std::make_pair(start, end));
	return parts;
}

/// The tokens are one bracketed list: [begin] is '[' and its match is the last one.
bool isListLiteral(TTokenIt begin, TTokenIt end)
{
	if (begin == end || !isOp(*begin, "[") || !isOp(*(end - 1), "]"))
		return false;
	int depth = 0;
	for (TTokenIt it = begin; it != end; ++it)
	{
		depth += depthChange(*it);
		if (depth == 0 && it + 1 != end)
			return false;
	}
	return true;
}

/// =, or an augmented assignment (+=, -=...), not a comparison
bool isAssignment(const SToken &token)
{
	return token.Kind == TokenOp && token.Text.endsWith('=') && token.Text != QLatin1String("==") && token.Text != QLatin1String("!=")
	    && token.Text != QLatin1String("<=") && token.Text != QLatin1String(">=");
}

bool isBlockKeyword(const QString &name)
{
	static const char *s_Keywords[] = { "for", "while", "if", "elif", "else", "try", "except", "finally", "with", "def", "class", "async" };
	for (const char *keyword : s_Keywords)
	{
		if (name == QLatin1String(keyword))
			return true;
	}
	return false;
}

int listOf(const QString &name)
{
	for (int i = 0; i < WorkspaceListCount; ++i)
	{
		if (name == QLatin1String(s_ListNames[i]))
			return i;
	}
	return -1;
}

/// An entry of a list of directories.py as the reader evaluated it.
struct SListItem
{
	QString Text;
	/// The line that wrote it (for a copy made by a loop, the line of the loop's body).
	int Line = 0;
};

/// The value a name of directories.py holds at a line of the file, as far as the reader follows it.
struct SNameValue
{
	enum TKind
	{
		String,
		List,
		Unknown
	};
	TKind Kind = Unknown;
	/// String: its text.
	QString Text;
	/// List: its entries the reader understood, in the order Python gives them.
	std::vector<SListItem> Items;
	/// List: its entries that were not understood (said where they are written).
	int NotUnderstood = 0;
	/// List: its entries are lists (the panoplies); no loop of the reader goes over them.
	bool Nested = false;
	/// Unknown: why.
	QString Reason;
	/// The line of the assignment that gave the value.
	int Line = 0;
};

/// A block (for, if...) a line is in.
struct SBlock
{
	int Indent = 0;
	QString Keyword;
	int Line = 0;
	/// A for loop the reader does not follow: why.
	QString Why;
};

/// The variable of a loop the reader follows, and its value in one pass.
struct SLoopValue
{
	QString Name;
	QString Text;
};

class CParser
{
public:
	CParser(const QString &text, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped)
	    : m_Text(text)
	    , m_Project(project)
	    , m_Skipped(skipped)
	{
	}

	/// A statement: at the top level of the file (block null), or in a block the reader does not run.
	void statement(TTokenIt begin, TTokenIt end, const SBlock *block)
	{
		if (begin == end)
			return;
		const int line = begin->Line;
		// imports are not followed: a name of `from module import *` is unknown, which a name the file does not assign
		// says; a name imported by its name holds what the reader cannot know
		if (begin->Kind == TokenName && begin->Text == QLatin1String("from"))
		{
			TTokenIt names = begin;
			while (names != end && !(names->Kind == TokenName && names->Text == QLatin1String("import")))
				++names;
			if (names == end)
				return;
			const QString module = source(begin + 1, names);
			++names;
			if (names != end && isOp(*names, "*"))
			{
				m_StarImports << QString("from %1 import *").arg(module);
				return;
			}
			TTokenIt namesEnd = end;
			if (names != end && isOp(*names, "(") && isOp(*(end - 1), ")"))
			{
				++names;
				--namesEnd;
			}
			for (const std::pair<TTokenIt, TTokenIt> &name : splitAt(names, namesEnd, ","))
			{
				// NAME, or NAME as OTHER, in parentheses or not
				TTokenIt last = name.second;
				while (last != name.first && (last - 1)->Kind != TokenName)
					--last;
				if (last != name.first)
					forget((last - 1)->Text, line, QString("it is imported from %1, which the reader does not follow").arg(module));
			}
			return;
		}
		// one target, one assignment: NAME = value, NAME += value
		const bool single = begin->Kind == TokenName && begin + 1 != end && isAssignment(*(begin + 1)) && !hasAssignment(begin + 2, end);
		const QString target = single ? begin->Text : QString();
		// what else the statement may change: the lists it hands to a function or a method, deletes from, assigns
		// into, and the names it assigns as one of several targets
		changes(begin, end, target, block);
		if (!single)
			return;
		const int list = listOf(target);
		if (block)
		{
			if (list >= 0)
			{
				skip(begin, end, target, blockReason(*block));
				notUnderstood(target, 1);
			}
			else
			{
				forget(target, line, blockReason(*block));
			}
			return;
		}
		const QString op = (begin + 1)->Text;
		if (op != QLatin1String("=") && op != QLatin1String("+="))
		{
			if (list >= 0)
			{
				skip(begin, end, target, QString("the operator %1, not = or +=").arg(op));
				notUnderstood(target, 1);
			}
			else
			{
				forget(target, line, QString("it is changed with %1").arg(op));
			}
			return;
		}
		if (list >= 0)
			assignList((TWorkspaceList)list, target, op == QLatin1String("+="), begin + 2, end, nullptr);
		else
			assignName(target, op == QLatin1String("+="), begin + 2, end, line);
	}

	/// The header of a block the reader does not run: the variable of a loop holds what the reader cannot know.
	void blockHeader(TTokenIt begin, TTokenIt colon, const SBlock &block)
	{
		if (begin == colon || begin->Kind != TokenName)
			return;
		const QString reason = blockReason(block);
		if (begin->Text == QLatin1String("for"))
		{
			for (TTokenIt it = begin + 1; it != colon && !(it->Kind == TokenName && it->Text == QLatin1String("in")); ++it)
			{
				if (it->Kind == TokenName)
					forget(it->Text, begin->Line, reason);
			}
		}
		else if ((begin->Text == QLatin1String("def") || begin->Text == QLatin1String("class")) && begin + 1 != colon && (begin + 1)->Kind == TokenName)
		{
			forget((begin + 1)->Text, begin->Line, reason);
		}
		// a list that heads a loop or a condition is only read
	}

	/// The loop `for NAME in LIST:` over a list the file built so far, whose body only appends to lists (NAME += [...]),
	/// done as Python does it. False, with nothing done, for another loop: why says what it does that the reader
	/// does not follow.
	bool loop(TTokenIt begin, TTokenIt colon, const std::vector<std::pair<TTokenIt, TTokenIt>> &body, QString &why)
	{
		const int line = begin->Line;
		if (colon - begin != 4 || (begin + 1)->Kind != TokenName || (begin + 2)->Kind != TokenName || (begin + 2)->Text != QLatin1String("in")
		    || (begin + 3)->Kind != TokenName)
		{
			why = "it is not of the form 'for NAME in LIST:'";
			return false;
		}
		const QString variable = (begin + 1)->Text;
		const QString over = (begin + 3)->Text;
		std::map<QString, SNameValue>::const_iterator from = m_Names.find(over);
		if (from == m_Names.end())
		{
			why = QString("it goes over %1, which is unknown: %2").arg(over, notAssigned(line));
			return false;
		}
		if (from->second.Kind == SNameValue::Unknown)
		{
			why = QString("it goes over %1, which is not understood: %2").arg(over, from->second.Reason);
			return false;
		}
		if (from->second.Kind != SNameValue::List || from->second.Nested)
		{
			why = QString("it goes over %1, which is not a list of strings").arg(over);
			return false;
		}
		// the body: appends of a list literal to a list the file built (the loop variable as an entry, or in an entry)
		for (const std::pair<TTokenIt, TTokenIt> &statement : body)
		{
			const TTokenIt s = statement.first;
			const TTokenIt e = statement.second;
			const bool append = e - s >= 3 && s->Kind == TokenName && isOp(*(s + 1), "+=") && isListLiteral(s + 2, e);
			if (!append)
			{
				why = QString("its body does more than append to a list (line %1: %2)").arg(s->Line).arg(source(s, e));
				return false;
			}
			std::map<QString, SNameValue>::const_iterator into = m_Names.find(s->Text);
			if (into == m_Names.end() || into->second.Kind != SNameValue::List || into->second.Nested)
			{
				why = QString("it appends to %1, which is not a list the file built before (line %2)").arg(s->Text).arg(s->Line);
				return false;
			}
		}
		// done: every pass appends, the entries of the source as they are before the loop
		const std::vector<SListItem> items = from->second.Items;
		const int sourceNotUnderstood = from->second.NotUnderstood;
		for (size_t pass = 0; pass < items.size(); ++pass)
		{
			SLoopValue value;
			value.Name = variable;
			value.Text = items[pass].Text;
			for (const std::pair<TTokenIt, TTokenIt> &statement : body)
			{
				const QString into = statement.first->Text;
				const int list = listOf(into);
				// an entry the reader does not understand is said once, not in every pass
				m_Quiet = pass > 0;
				if (list >= 0)
					assignList((TWorkspaceList)list, into, true, statement.first + 2, statement.second, &value);
				else
					assignName(into, true, statement.first + 2, statement.second, statement.first->Line, &value);
				m_Quiet = false;
			}
		}
		// a source with entries that were not understood: the copies of those are missing too
		if (sourceNotUnderstood > 0)
		{
			for (const std::pair<TTokenIt, TTokenIt> &statement : body)
			{
				const QString into = statement.first->Text;
				if (listOf(into) < 0)
					continue;
				skip(begin, colon, into,
				    QString("the loop copies %1, of which %2 %3 not understood (said where %1 is written): %4 missing here too")
				        .arg(over)
				        .arg(sourceNotUnderstood)
				        .arg(sourceNotUnderstood == 1 ? QString("entry was") : QString("entries were"))
				        .arg(sourceNotUnderstood == 1 ? QString("it is") : QString("they are")));
				notUnderstood(into, sourceNotUnderstood);
			}
		}
		// after the loop, its variable holds the last entry
		if (!items.empty())
		{
			SNameValue last;
			last.Kind = SNameValue::String;
			last.Text = items.back().Text;
			last.Line = line;
			m_Names[variable] = last;
		}
		return true;
	}

	/// The entries in the order of the lines that write them.
	void finish()
	{
		std::stable_sort(m_Project.Entries.begin(), m_Project.Entries.end(), [](const SWorkspaceEntry &a, const SWorkspaceEntry &b) { return a.Line < b.Line; });
	}

private:
	QString source(TTokenIt begin, TTokenIt end) const
	{
		if (begin == end)
			return QString();
		return m_Text.mid(begin->Start, (end - 1)->End - begin->Start).simplified();
	}

	void skip(TTokenIt begin, TTokenIt end, const QString &list, const QString &reason)
	{
		if (m_Quiet)
			return;
		SWorkspaceSkip s;
		s.File = m_Project.File;
		s.Project = m_Project.Name;
		s.Line = begin != end ? begin->Line : 0;
		s.List = list;
		s.Text = source(begin, end);
		s.Reason = reason;
		m_Skipped.push_back(s);
	}

	static QString blockReason(const SBlock &block)
	{
		if (!block.Why.isEmpty())
			return QString("inside the 'for' loop of line %1, which the reader does not follow: %2").arg(block.Line).arg(block.Why);
		return QString("inside the '%1' block of line %2: the reader does not run the code that decides it").arg(block.Keyword).arg(block.Line);
	}

	/// Why a name has no value at a line.
	QString notAssigned(int line) const
	{
		QString reason = QString("this file does not assign it before line %1").arg(line);
		if (!m_StarImports.isEmpty())
			reason += QString(" (it may come from '%1', which the reader does not follow)").arg(m_StarImports.join("', '"));
		return reason;
	}

	/// An assignment at one of the targets (=, +=, -=...), outside brackets.
	static bool hasAssignment(TTokenIt begin, TTokenIt end)
	{
		int depth = 0;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (depth == 0 && isAssignment(*it))
				return true;
			depth += depthChange(*it);
		}
		return false;
	}

	/// The name holds what the reader cannot know from here on.
	void forget(const QString &name, int line, const QString &reason)
	{
		SNameValue value;
		value.Kind = SNameValue::Unknown;
		value.Reason = QString("%1 (line %2)").arg(reason).arg(line);
		value.Line = line;
		m_Names[name] = value;
	}

	/// Entries of one of the lists were not understood: a loop that copies it says so.
	void notUnderstood(const QString &name, int count)
	{
		std::map<QString, SNameValue>::iterator it = m_Names.find(name);
		if (it != m_Names.end() && it->second.Kind == SNameValue::List)
			it->second.NotUnderstood += count;
	}

	/// The lists and names a statement changes other than its single target: deleted from, assigned into (a
	/// subscript), handed to a function or a method, one of several targets. One of the reader's lists is said,
	/// another list or name holds what the reader cannot know from there on.
	void changes(TTokenIt begin, TTokenIt end, const QString &target, const SBlock *block)
	{
		const int line = begin->Line;
		const bool deletion = begin->Kind == TokenName && begin->Text == QLatin1String("del");
		// the end of the targets: the last assignment outside brackets
		TTokenIt targetsEnd = begin;
		{
			int depth = 0;
			for (TTokenIt it = begin; it != end; ++it)
			{
				if (depth == 0 && isAssignment(*it))
					targetsEnd = it + 1;
				depth += depthChange(*it);
			}
		}
		std::vector<bool> calls;
		int depth = 0;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (isOp(*it, "(") || isOp(*it, "[") || isOp(*it, "{"))
			{
				const bool call = isOp(*it, "(") && it != begin && ((it - 1)->Kind == TokenName || isOp(*(it - 1), ")") || isOp(*(it - 1), "]"));
				calls.push_back(call);
				++depth;
				continue;
			}
			if (depthChange(*it) < 0)
			{
				if (!calls.empty())
					calls.pop_back();
				--depth;
				continue;
			}
			if (it->Kind != TokenName || (it == begin && it->Text == target))
				continue;
			// a name, not an attribute of something (os.path)
			if (it != begin && isOp(*(it - 1), "."))
				continue;
			const QString name = it->Text;
			const bool next = it + 1 != end;
			QString how;
			bool rebound = false;
			// a target: NAME =, NAME, (a tuple), NAME: type = (an annotation)
			if (it < targetsEnd && depth == 0 && next && (isAssignment(*(it + 1)) || isOp(*(it + 1), ",") || (it == begin && isOp(*(it + 1), ":"))) && it + 1 < targetsEnd)
			{
				how = "not of the form NAME = [...] or NAME += [...]";
				rebound = true;
			}
			else if (it < targetsEnd && next && (isOp(*(it + 1), "[") || isOp(*(it + 1), ".")) && it == begin)
			{
				how = isOp(*(it + 1), "[") ? QString("an assignment into the list (a subscript), not = or +=") : QString("a change through an attribute of the list");
			}
			else if (deletion)
			{
				how = "a deletion from the list, which the reader does not follow";
			}
			else if (it == begin && next && isOp(*(it + 1), ".") && listOf(name) >= 0)
			{
				how = "not an assignment with = or += (a method call, which may change the list)";
			}
			else if (next && isOp(*(it + 1), ".") && it + 3 < end && (it + 2)->Kind == TokenName && isOp(*(it + 3), "("))
			{
				how = "a method call on the list, which may change it: the reader does not run it";
			}
			else if (std::find(calls.begin(), calls.end(), true) != calls.end())
			{
				how = "the list is passed to a function, which may change it: the reader does not run it";
			}
			if (how.isEmpty())
				continue;
			const int list = listOf(name);
			if (list >= 0)
			{
				skip(begin, end, name, block ? blockReason(*block) : how);
				notUnderstood(name, 1);
				continue;
			}
			// another name: assigned anew, or a list changed in a way the reader does not follow (a string does not
			// change in place)
			std::map<QString, SNameValue>::const_iterator known = m_Names.find(name);
			const bool changedList = known != m_Names.end() && known->second.Kind == SNameValue::List;
			if (!rebound && !changedList)
				continue;
			if (block)
				forget(name, line, blockReason(*block));
			else
				forget(name, line, rebound ? QString("an assignment the reader does not follow (one of several targets, or an annotation)") : how);
		}
	}

	/// The term is one name.
	static bool isName(TTokenIt begin, TTokenIt end)
	{
		return end - begin == 1 && begin->Kind == TokenName;
	}

	/// The term is wrapped in parentheses that match: ( ... )
	static bool isParenthesised(TTokenIt begin, TTokenIt end)
	{
		if (end - begin < 2 || !isOp(*begin, "(") || !isOp(*(end - 1), ")"))
			return false;
		int depth = 0;
		for (TTokenIt it = begin; it != end; ++it)
		{
			depth += depthChange(*it);
			if (depth == 0 && it + 1 != end)
				return false;
		}
		return true;
	}

	/// What a part of an expression is that the reader does not evaluate.
	static QString construct(TTokenIt begin, TTokenIt end)
	{
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (isOp(*it, "(") && it != begin && (it - 1)->Kind == TokenName)
			{
				if (it - 1 != begin && isOp(*(it - 2), "."))
					return QString("a method call (.%1(...)), which the reader does not run").arg((it - 1)->Text);
				return QString("a function call (%1(...)), which the reader does not run").arg((it - 1)->Text);
			}
		}
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (isOp(*it, ".") && it + 1 != end && (it + 1)->Kind == TokenName)
				return QString("an attribute or a method (.%1), which the reader does not follow").arg((it + 1)->Text);
			if (isOp(*it, "%"))
				return "the % operator, which the reader does not evaluate";
			if (isOp(*it, "["))
				return it == begin ? QString("a list, where a string is expected") : QString("a subscript or a slice, which the reader does not evaluate");
			if (it->Kind == TokenString && !it->Plain)
				return "a formatted or bytes string, which the reader does not evaluate";
			if (it->Kind == TokenNumber)
				return QString("the number %1, not a string").arg(it->Text);
			if (it->Kind == TokenOp && it->Text != QLatin1String("(") && it->Text != QLatin1String(")"))
				return QString("the operator %1, which the reader does not evaluate").arg(it->Text);
			if (it->Kind == TokenName && (it->Text == QLatin1String("if") || it->Text == QLatin1String("lambda") || it->Text == QLatin1String("for")))
				return QString("an expression with '%1', which the reader does not evaluate").arg(it->Text);
		}
		return "an expression the reader does not evaluate";
	}

	/// A string: literals, names this file assigned a string before (or the variable of the loop), joined with +,
	/// in parentheses or not. False with the reason otherwise.
	bool evaluate(TTokenIt begin, TTokenIt end, const SLoopValue *loopValue, QString &out, QString &reason) const
	{
		out.clear();
		if (begin == end)
		{
			reason = "an empty entry";
			return false;
		}
		const int line = begin->Line;
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
		{
			if (term.first == term.second)
			{
				reason = "a + without a value on one of its sides";
				return false;
			}
			if (isParenthesised(term.first, term.second))
			{
				QString inner;
				if (!evaluate(term.first + 1, term.second - 1, loopValue, inner, reason))
					return false;
				out += inner;
				continue;
			}
			if (isName(term.first, term.second))
			{
				const QString name = term.first->Text;
				if (loopValue && name == loopValue->Name)
				{
					out += loopValue->Text;
					continue;
				}
				std::map<QString, SNameValue>::const_iterator value = m_Names.find(name);
				if (value == m_Names.end())
				{
					reason = QString("%1 is unknown: %2").arg(name, notAssigned(line));
					return false;
				}
				if (value->second.Kind == SNameValue::Unknown)
				{
					reason = QString("%1 is not understood: %2").arg(name, value->second.Reason);
					return false;
				}
				if (value->second.Kind != SNameValue::String)
				{
					reason = QString("%1 is a list (line %2), not a string").arg(name).arg(value->second.Line);
					return false;
				}
				out += value->second.Text;
				continue;
			}
			// string literals, one or several written side by side ("a" "b")
			bool literals = true;
			for (TTokenIt it = term.first; it != term.second && literals; ++it)
				literals = it->Kind == TokenString && it->Plain;
			if (!literals)
			{
				reason = construct(term.first, term.second);
				return false;
			}
			for (TTokenIt it = term.first; it != term.second; ++it)
				out += it->Text;
		}
		return true;
	}

	/// One entry of one of the reader's lists, appended to items; said when it is not understood.
	void element(TWorkspaceList list, const QString &name, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue, std::vector<SListItem> &items, int &notUnderstoodCount)
	{
		SListItem item;
		item.Line = begin->Line;
		QString reason;
		if (list != WorkspaceMapPanoply)
		{
			if (!evaluate(begin, end, loopValue, item.Text, reason))
			{
				skip(begin, end, name, reason);
				++notUnderstoodCount;
				return;
			}
		}
		else
		{
			// a panoply: a list of the two configuration files, the folder of the textures and the folder of the
			// masks, written as one list or as lists joined with +
			QStringList strings;
			for (const std::pair<TTokenIt, TTokenIt> &part : splitAt(begin, end, "+"))
			{
				if (!isListLiteral(part.first, part.second))
				{
					skip(begin, end, name, "a panoply entry is a list of strings: the two configuration files, the folder of the textures and the folder of the masks");
					++notUnderstoodCount;
					return;
				}
				for (const std::pair<TTokenIt, TTokenIt> &entry : splitAt(part.first + 1, part.second - 1, ","))
				{
					if (entry.first == entry.second)
						continue;
					QString text;
					if (!evaluate(entry.first, entry.second, loopValue, text, reason))
					{
						skip(begin, end, name, reason);
						++notUnderstoodCount;
						return;
					}
					strings << text;
				}
			}
			if (strings.size() < 3)
			{
				skip(begin, end, name, "a panoply entry has its folder of textures third, after the two configuration files: this one has fewer entries");
				++notUnderstoodCount;
				return;
			}
			item.Text = strings[2];
		}
		if (cleanFolder(item.Text).isEmpty())
		{
			skip(begin, end, name, "an empty folder name");
			++notUnderstoodCount;
			return;
		}
		items.push_back(item);
	}

	/// The entries of the project for one of the reader's lists, from its value.
	void syncEntries(TWorkspaceList list, const SNameValue &value)
	{
		std::vector<SWorkspaceEntry> &entries = m_Project.Entries;
		entries.erase(std::remove_if(entries.begin(), entries.end(), [list](const SWorkspaceEntry &e) { return e.List == list; }), entries.end());
		for (const SListItem &item : value.Items)
		{
			SWorkspaceEntry entry;
			entry.Folder = cleanFolder(item.Text);
			entry.List = list;
			entry.Line = item.Line;
			entries.push_back(entry);
		}
	}

	/// NAME = value or NAME += value for one of the reader's lists: list literals and the list itself joined with +;
	/// every entry or term not understood is said.
	void assignList(TWorkspaceList list, const QString &name, bool append, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue)
	{
		if (begin == end)
		{
			skip(begin - 1, end, name, "nothing is assigned");
			return;
		}
		std::map<QString, SNameValue>::iterator current = m_Names.find(name);
		const bool known = current != m_Names.end() && current->second.Kind == SNameValue::List;
		if (append && !known)
		{
			// += to a list the file did not build: what it would add to is not known
			skip(begin - 2, end, name,
			    current == m_Names.end() ? QString("an append to %1, which is unknown: %2").arg(name, notAssigned(begin->Line))
			                             : QString("an append to %1, which is not understood: %2").arg(name, current->second.Reason));
			return;
		}
		SNameValue value;
		value.Kind = SNameValue::List;
		value.Nested = list == WorkspaceMapPanoply;
		value.Line = begin->Line;
		if (append)
		{
			value.Items = current->second.Items;
			value.NotUnderstood = current->second.NotUnderstood;
		}
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
		{
			if (term.first == term.second)
			{
				skip(begin, end, name, "a + without a value on one of its sides");
				++value.NotUnderstood;
				continue;
			}
			// the list itself (NAME = NAME + [...]): what it held, in its place
			if (isName(term.first, term.second) && term.first->Text == name)
			{
				if (known)
				{
					value.Items.insert(value.Items.end(), current->second.Items.begin(), current->second.Items.end());
					value.NotUnderstood += current->second.NotUnderstood;
				}
				else
				{
					const QString why = current == m_Names.end() ? QString("%1 is unknown: %2").arg(name, notAssigned(term.first->Line))
					                                             : QString("%1 is not understood: %2").arg(name, current->second.Reason);
					skip(term.first, term.second, name, why);
					++value.NotUnderstood;
				}
				continue;
			}
			if (!isListLiteral(term.first, term.second))
			{
				if (isName(term.first, term.second))
					skip(term.first, term.second, name, QString("the list %1, which the reader does not follow").arg(term.first->Text));
				else if (term.second - term.first == 1 && term.first->Kind == TokenString)
					skip(term.first, term.second, name, "a string, not a list of them");
				else
					skip(term.first, term.second, name, QString("not a list of strings: %1").arg(construct(term.first, term.second)));
				++value.NotUnderstood;
				continue;
			}
			const std::vector<std::pair<TTokenIt, TTokenIt>> entries = splitAt(term.first + 1, term.second - 1, ",");
			for (size_t i = 0; i < entries.size(); ++i)
			{
				// a final comma leaves an empty last entry
				if (entries[i].first == entries[i].second && i + 1 == entries.size())
					continue;
				if (entries[i].first == entries[i].second)
				{
					skip(term.first, term.second, name, "an empty entry");
					++value.NotUnderstood;
					continue;
				}
				element(list, name, entries[i].first, entries[i].second, loopValue, value.Items, value.NotUnderstood);
			}
		}
		m_Names[name] = value;
		syncEntries(list, value);
	}

	/// NAME = value or NAME += value for another name: a string, or a list of strings; what the reader does not
	/// understand makes the name unknown, said where it is used.
	void assignName(const QString &name, bool append, TTokenIt begin, TTokenIt end, int line, const SLoopValue *loopValue = nullptr)
	{
		std::map<QString, SNameValue>::iterator current = m_Names.find(name);
		// a list: list literals and the list itself joined with +
		bool listValue = false;
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
			listValue = listValue || isListLiteral(term.first, term.second);
		if (!listValue)
		{
			if (append)
			{
				forget(name, line, current != m_Names.end() && current->second.Kind == SNameValue::List ? QString("an append of something else than a list") : QString("it is changed with +="));
				return;
			}
			SNameValue value;
			value.Line = line;
			QString reason;
			if (evaluate(begin, end, loopValue, value.Text, reason))
			{
				value.Kind = SNameValue::String;
				m_Names[name] = value;
			}
			else
			{
				forget(name, line, reason);
			}
			return;
		}
		SNameValue value;
		value.Kind = SNameValue::List;
		value.Line = line;
		if (append)
		{
			if (current == m_Names.end() || current->second.Kind != SNameValue::List)
			{
				forget(name, line, current == m_Names.end() ? QString("an append to an unknown list: %1").arg(notAssigned(line)) : QString("an append to something else than a list"));
				return;
			}
			value = current->second;
		}
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
		{
			if (isName(term.first, term.second) && term.first->Text == name && current != m_Names.end() && current->second.Kind == SNameValue::List)
			{
				value.Items.insert(value.Items.end(), current->second.Items.begin(), current->second.Items.end());
				value.NotUnderstood += current->second.NotUnderstood;
				continue;
			}
			if (!isListLiteral(term.first, term.second))
			{
				forget(name, line, QString("not a list of strings: %1").arg(isName(term.first, term.second) ? QString("the list %1, which the reader does not follow").arg(term.first->Text) : construct(term.first, term.second)));
				return;
			}
			const std::vector<std::pair<TTokenIt, TTokenIt>> entries = splitAt(term.first + 1, term.second - 1, ",");
			for (size_t i = 0; i < entries.size(); ++i)
			{
				if (entries[i].first == entries[i].second)
					continue;
				SListItem item;
				item.Line = entries[i].first->Line;
				QString reason;
				if (evaluate(entries[i].first, entries[i].second, loopValue, item.Text, reason))
					value.Items.push_back(item);
				else
					++value.NotUnderstood;
			}
		}
		m_Names[name] = value;
	}

	const QString &m_Text;
	SWorkspaceProject &m_Project;
	std::vector<SWorkspaceSkip> &m_Skipped;
	/// The value of every name the file assigned so far, as far as the reader follows it.
	std::map<QString, SNameValue> m_Names;
	/// The `from module import *` of the file: names it may give.
	QStringList m_StarImports;
	/// The passes of a loop after the first: what is not understood was said in the first.
	bool m_Quiet = false;
};

} // namespace

const char *workspaceListName(TWorkspaceList list)
{
	return list >= 0 && list < WorkspaceListCount ? s_ListNames[list] : "";
}

const char *workspaceListMark(TWorkspaceList list)
{
	return list >= 0 && list < WorkspaceListCount ? s_ListMarks[list] : "";
}

bool isTextureList(TWorkspaceList list)
{
	return list == WorkspaceMap || list == WorkspaceMapUncompressed || list == WorkspaceMapPanoply || list == WorkspaceWaterMap;
}

int SWorkspace::count(TWorkspaceList list) const
{
	int count = 0;
	for (const SWorkspaceProject &project : Projects)
	{
		for (const SWorkspaceEntry &entry : project.Entries)
			count += entry.List == list ? 1 : 0;
	}
	return count;
}

std::map<QString, int> SWorkspace::skippedPerList() const
{
	std::map<QString, int> counts;
	for (const SWorkspaceSkip &skip : Skipped)
		++counts[skip.List];
	return counts;
}

bool parseWorkspaceDirectories(const QByteArray &bytes, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped, QString &error)
{
	const QString text = QString::fromUtf8(bytes);
	std::vector<SToken> tokens;
	const bool complete = tokenize(text, tokens, error);
	CParser parser(text, project, skipped);

	// the logical lines
	struct SLine
	{
		TTokenIt Begin;
		TTokenIt End;
		int Indent;
	};
	std::vector<SLine> lines;
	TTokenIt lineBegin = tokens.begin();
	for (TTokenIt it = tokens.begin(); it != tokens.end(); ++it)
	{
		if (it->Kind != TokenNewline)
			continue;
		if (lineBegin != it)
		{
			SLine line;
			line.Begin = lineBegin;
			line.End = it;
			line.Indent = lineBegin->Indent < 0 ? 0 : lineBegin->Indent;
			lines.push_back(line);
		}
		lineBegin = it + 1;
	}
	const auto isHeader = [](const SLine &line) { return line.Begin->Kind == TokenName && isBlockKeyword(line.Begin->Text); };
	const auto colonOf = [](const SLine &line) {
		int depth = 0;
		for (TTokenIt t = line.Begin; t != line.End; ++t)
		{
			if (depth == 0 && isOp(*t, ":"))
				return t;
			depth += depthChange(*t);
		}
		return line.End;
	};

	// the statements in the order of the file, and the blocks (for, if...) they are in by their indentation
	std::vector<SBlock> blocks;
	for (size_t l = 0; l < lines.size(); ++l)
	{
		const SLine &line = lines[l];
		while (!blocks.empty() && blocks.back().Indent >= line.Indent)
			blocks.pop_back();
		TTokenIt first = line.Begin;
		if (isHeader(line))
		{
			const TTokenIt colon = colonOf(line);
			SBlock block;
			block.Indent = line.Indent;
			block.Keyword = line.Begin->Text;
			block.Line = line.Begin->Line;
			first = colon == line.End ? line.End : colon + 1;
			if (blocks.empty() && block.Keyword == QLatin1String("for") && colon != line.End)
			{
				// a loop at the top level: its body is what follows the colon and the lines indented under it
				std::vector<std::pair<TTokenIt, TTokenIt>> body;
				for (const std::pair<TTokenIt, TTokenIt> &statement : splitAt(first, line.End, ";"))
				{
					if (statement.first != statement.second)
						body.push_back(statement);
				}
				size_t next = l + 1;
				bool nested = false;
				for (; next < lines.size() && lines[next].Indent > line.Indent; ++next)
				{
					nested = nested || isHeader(lines[next]);
					for (const std::pair<TTokenIt, TTokenIt> &statement : splitAt(lines[next].Begin, lines[next].End, ";"))
					{
						if (statement.first != statement.second)
							body.push_back(statement);
					}
				}
				QString why;
				if (nested)
					why = "its body holds another block";
				else if (parser.loop(line.Begin, colon, body, why))
				{
					l = next - 1;
					continue;
				}
				block.Why = why;
			}
			parser.blockHeader(line.Begin, colon, block);
			blocks.push_back(block);
		}
		// in a loop the reader does not follow, that loop is the reason, whatever block inside it the line is in
		const SBlock *inside = blocks.empty() ? nullptr : &blocks.back();
		for (const SBlock &block : blocks)
		{
			if (!block.Why.isEmpty())
			{
				inside = &block;
				break;
			}
		}
		for (const std::pair<TTokenIt, TTokenIt> &statement : splitAt(first, line.End, ";"))
			parser.statement(statement.first, statement.second, inside);
	}
	parser.finish();
	return complete;
}

QString workspaceFolderOfRoot(const QString &root)
{
	return root.isEmpty() ? QString() : QDir::cleanPath(QDir(root).filePath("leveldesign/workspace"));
}

SWorkspace readWorkspace(const QString &workspaceFolder)
{
	QElapsedTimer timer;
	timer.start();
	SWorkspace workspace;
	workspace.Folder = QDir::cleanPath(workspaceFolder);
	workspace.Exists = !workspaceFolder.isEmpty() && QFileInfo(workspaceFolder).isDir();
	if (workspace.Exists)
	{
		const QDir base(workspace.Folder);
		QDirIterator it(workspace.Folder, QStringList() << "directories.py", QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			const QString file = QDir::cleanPath(it.next());
			SWorkspaceProject project;
			project.File = file;
			project.Name = base.relativeFilePath(QFileInfo(file).absolutePath());
			if (project.Name.isEmpty())
				project.Name = ".";
			QFile f(file);
			if (!f.open(QIODevice::ReadOnly))
			{
				workspace.Errors << QString("'%1' cannot be read: %2").arg(QDir::toNativeSeparators(file), f.errorString());
				continue;
			}
			QString error;
			if (!parseWorkspaceDirectories(f.readAll(), project, workspace.Skipped, error))
				workspace.Errors << QString("'%1', %2: the reader stops there; the folders before it are taken").arg(QDir::toNativeSeparators(file), error);
			workspace.Projects.push_back(project);
		}
		std::sort(workspace.Projects.begin(), workspace.Projects.end(),
		    [](const SWorkspaceProject &a, const SWorkspaceProject &b) { return a.Name.compare(b.Name, Qt::CaseInsensitive) < 0; });
		std::stable_sort(workspace.Skipped.begin(), workspace.Skipped.end(), [](const SWorkspaceSkip &a, const SWorkspaceSkip &b) {
			const int byProject = a.Project.compare(b.Project, Qt::CaseInsensitive);
			return byProject != 0 ? byProject < 0 : a.Line < b.Line;
		});
	}
	workspace.ReadMs = timer.elapsed();
	return workspace;
}

// ---------------------------------------------------------------------------------------------
// CWorkspaceFolders

CWorkspaceFolders::CWorkspaceFolders()
{
}

void CWorkspaceFolders::setProject(const QString &root, const QString &graphics, const QStringList &textureSearchPaths)
{
	m_Root = root;
	m_Graphics = QDir::cleanPath(graphics);
	m_SearchPaths = textureSearchPaths;
	reload();
}

void CWorkspaceFolders::reload()
{
	m_Read = false;
	m_Workspace = SWorkspace();
	m_Paths.reset();
	m_PathsError.clear();
	m_Resolved.clear();
}

void CWorkspaceFolders::ensureRead()
{
	if (m_Read)
		return;
	m_Read = true;
	m_Workspace = readWorkspace(workspaceFolderOfRoot(m_Root));
	// the path rules of the project, with listings of their own: the loads in the background use the session's
	m_Paths.reset(new NLPIPELINE::CAssetPaths());
	std::string error;
	if (!m_Graphics.isEmpty() && !m_Paths->initFromGraphicsFolder(m_Graphics.toUtf8().constData(), error))
		m_PathsError = fromStd(error);
	nlinfo("Material editor: the build workspace '%s': %s, %u projects, %u entries not understood, read in %d ms",
	    m_Workspace.Folder.toUtf8().constData(), m_Workspace.Exists ? "found" : "not there", (uint)m_Workspace.Projects.size(),
	    (uint)m_Workspace.Skipped.size(), (int)m_Workspace.ReadMs);
	for (const SWorkspaceSkip &skip : m_Workspace.Skipped)
		nlinfo("Material editor: %s:%d: %s: '%s' is not taken: %s", skip.File.toUtf8().constData(), skip.Line, skip.List.toUtf8().constData(),
		    skip.Text.toUtf8().constData(), skip.Reason.toUtf8().constData());
	for (const QString &error : m_Workspace.Errors)
		nlwarning("Material editor: %s", error.toUtf8().constData());
}

const SWorkspace &CWorkspaceFolders::workspace()
{
	ensureRead();
	return m_Workspace;
}

const CWorkspaceFolders::SResolved &CWorkspaceFolders::resolve(const QString &folder)
{
	std::map<QString, SResolved>::const_iterator found = m_Resolved.find(folder);
	if (found != m_Resolved.end())
		return found->second;
	SResolved &r = m_Resolved[folder];
	if (!m_Paths || !m_Paths->valid())
	{
		r.Error = m_PathsError.isEmpty() ? QString("there is no graphics folder") : m_PathsError;
		return r;
	}
	std::string real, error;
	if (m_Paths->resolveFolder(folder.toUtf8().constData(), real, error))
	{
		r.Ok = true;
		r.Absolute = cleanFolder(fromStd(real));
		// cut in bytes of the UTF-8 path, then converted: a graphics folder with other letters than ASCII
		r.Relative = cleanFolder(fromStd(real.substr(m_Paths->graphicsFolder().size())));
	}
	else
	{
		r.Error = fromStd(error);
	}
	return r;
}

STextureFolderList CWorkspaceFolders::list(const QString &modelPath)
{
	ensureRead();
	QElapsedTimer timer;
	timer.start();
	STextureFolderList result;
	const QString modelFolder = modelPath.isEmpty() ? QString() : cleanFolder(QFileInfo(modelPath).absolutePath());
	const QDir graphics(m_Graphics);

	// what the dialog says once
	const bool usable = m_Workspace.Exists && !m_Workspace.Projects.empty();
	if (m_Root.isEmpty())
		result.Messages << "No build workspace: the editor works on a graphics folder without a project root (--graphics), so the folders are the texture "
		                   "search paths of graphics/nel.cfg. In a project, the texture folders of each workspace project come from "
		                   "<root>/leveldesign/workspace.";
	else if (!m_Workspace.Exists)
		result.Messages << QString("No build workspace: '%1' does not exist, so the folders are the texture search paths of graphics/nel.cfg.")
		                       .arg(QDir::toNativeSeparators(m_Workspace.Folder));
	else if (m_Workspace.Projects.empty())
		result.Messages << QString("The build workspace '%1' holds no directories.py, so the folders are the texture search paths of graphics/nel.cfg.")
		                       .arg(QDir::toNativeSeparators(m_Workspace.Folder));
	for (const QString &error : m_Workspace.Errors)
		result.Messages << error;
	if (!m_Workspace.Skipped.empty())
	{
		result.Messages << QString("%1 %2 of the build workspace %3 not understood and left out: the reader follows strings and the names each "
		                           "file assigns, not code it would have to run.")
		                       .arg((int)m_Workspace.Skipped.size())
		                       .arg(m_Workspace.Skipped.size() == 1 ? QString("entry") : QString("entries"))
		                       .arg(m_Workspace.Skipped.size() == 1 ? QString("was") : QString("were"));
		const QDir base(m_Workspace.Folder);
		for (const SWorkspaceSkip &skip : m_Workspace.Skipped)
			result.Details << QString("%1:%2: %3: %4: %5").arg(base.relativeFilePath(skip.File)).arg(skip.Line).arg(skip.List, skip.Text, skip.Reason);
	}
	if (!m_PathsError.isEmpty())
		result.Messages << QString("The letter case of the folders cannot be checked: %1").arg(m_PathsError);

	std::set<QString> named;
	if (usable)
	{
		// the projects that export the model: they list its folder among their .max files
		std::vector<const SWorkspaceProject *> ordered;
		std::vector<bool> ofModel;
		for (int pass = 0; pass < 2; ++pass)
		{
			for (const SWorkspaceProject &project : m_Workspace.Projects)
			{
				bool textures = false;
				bool model = false;
				for (const SWorkspaceEntry &entry : project.Entries)
				{
					if (isTextureList(entry.List))
					{
						textures = true;
						continue;
					}
					if (modelFolder.isEmpty())
						continue;
					const SResolved &r = resolve(entry.Folder);
					if (r.Ok && folderKey(r.Absolute) == folderKey(modelFolder))
						model = true;
				}
				if (textures && model == (pass == 0))
				{
					ordered.push_back(&project);
					ofModel.push_back(model);
				}
			}
		}
		const QDir base(m_Workspace.Folder);
		for (size_t p = 0; p < ordered.size(); ++p)
		{
			const SWorkspaceProject &project = *ordered[p];
			std::map<QString, size_t> inGroup;
			for (const SWorkspaceEntry &entry : project.Entries)
			{
				if (!isTextureList(entry.List))
					continue;
				const SResolved &r = resolve(entry.Folder);
				const QString absolute = r.Ok ? r.Absolute : QDir::cleanPath(graphics.filePath(entry.Folder));
				const QString key = folderKey(absolute);
				const QString source = QString("%1:%2, %3").arg(base.relativeFilePath(project.File)).arg(entry.Line).arg(QString::fromLatin1(workspaceListName(entry.List)));
				const QString mark = QString::fromLatin1(workspaceListMark(entry.List));
				std::map<QString, size_t>::const_iterator known = inGroup.find(key);
				if (known != inGroup.end())
				{
					STextureFolderEntry &e = result.Entries[known->second];
					if (!e.Marks.contains(mark))
						e.Marks << mark;
					e.Sources << source;
					continue;
				}
				STextureFolderEntry e;
				e.Group = project.Name;
				e.ModelProject = ofModel[p];
				e.Display = (r.Ok ? r.Relative : entry.Folder) + "/";
				e.Absolute = absolute;
				e.Marks << mark;
				e.Missing = !r.Ok;
				e.Reason = r.Error;
				e.Sources << source;
				inGroup[key] = result.Entries.size();
				result.Entries.push_back(e);
				named.insert(key);
			}
		}
	}

	// the texture search paths of nel.cfg, with which texture names resolve when a model loads
	for (const QString &folder : m_SearchPaths)
	{
		const QString absolute = cleanFolder(QDir::cleanPath(folder));
		const QString key = folderKey(absolute);
		if (named.count(key))
			continue;
		named.insert(key);
		STextureFolderEntry e;
		e.Group = usable ? QString::fromLatin1(TextureSearchPathsGroup) : QString();
		e.Display = graphics.relativeFilePath(absolute) + "/";
		e.Absolute = absolute;
		e.Sources << "DatabaseTextureSearchPaths of graphics/nel.cfg";
		result.Entries.push_back(e);
	}

	// the folder of the model
	if (!modelFolder.isEmpty() && !named.count(folderKey(modelFolder)))
	{
		STextureFolderEntry e;
		e.ModelFolder = true;
		e.Display = graphics.relativeFilePath(modelFolder) + "/";
		e.Marks << "folder of the model";
		e.Absolute = modelFolder;
		e.Sources << "the folder of the model";
		result.Entries.push_back(e);
	}
	m_ResolveMs = timer.elapsed();
	return result;
}

} /* namespace NLMTLDOC */

/* end of file */
