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
#include "doc/path_text.h"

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
	"PsSourceDirectories",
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
	"ps",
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
	/// A string with an escape the reader does not decode (\N{...}): why it is not a value.
	QString Problem;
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

/// The value of the hexadecimal digits at text[i, i + count); false when they are not that many digits.
bool hexDigits(const QString &text, int i, int count, uint &value)
{
	value = 0;
	if (i + count > text.size())
		return false;
	for (int k = 0; k < count; ++k)
	{
		const ushort c = text[i + k].unicode();
		uint digit;
		if (c >= '0' && c <= '9')
			digit = c - '0';
		else if (c >= 'a' && c <= 'f')
			digit = c - 'a' + 10;
		else if (c >= 'A' && c <= 'F')
			digit = c - 'A' + 10;
		else
			return false;
		value = value * 16 + digit;
	}
	return true;
}

/// A string literal from its opening quote at i; i moves past its end. The escapes are decoded as Python decodes
/// them in a str literal; one it does not decode (\N{...}) is said in problem.
bool readString(const QString &text, int &i, int &line, bool raw, QString &value, QString &problem, QString &error)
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
			// a backslash at the end of a line (a file with \r\n as with \n): the string goes on with the next one, the
			// backslash and the line end kept in a raw string
			if (e == QLatin1Char('\n') || (e == QLatin1Char('\r') && i + 2 < n && text[i + 2] == QLatin1Char('\n')))
			{
				if (raw)
				{
					value += c;
					value += QLatin1Char('\n');
				}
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
			i += 2;
			switch (e.unicode())
			{
			case 'n': value += QLatin1Char('\n'); break;
			case 't': value += QLatin1Char('\t'); break;
			case 'r': value += QLatin1Char('\r'); break;
			case 'a': value += QChar(0x07); break;
			case 'b': value += QChar(0x08); break;
			case 'f': value += QChar(0x0c); break;
			case 'v': value += QChar(0x0b); break;
			case '\\': value += QLatin1Char('\\'); break;
			case '\'': value += QLatin1Char('\''); break;
			case '"': value += QLatin1Char('"'); break;
			case '0':
			case '1':
			case '2':
			case '3':
			case '4':
			case '5':
			case '6':
			case '7': {
				// up to three octal digits
				uint code = e.unicode() - '0';
				for (int k = 0; k < 2 && i < n && text[i] >= QLatin1Char('0') && text[i] <= QLatin1Char('7'); ++k, ++i)
					code = code * 8 + (text[i].unicode() - '0');
				value += QChar(code);
				break;
			}
			case 'x':
			case 'u':
			case 'U': {
				const int count = e == QLatin1Char('x') ? 2 : (e == QLatin1Char('u') ? 4 : 8);
				uint code = 0;
				if (!hexDigits(text, i, count, code) || code > 0x10ffff)
				{
					if (problem.isEmpty())
						problem = QString("an escape \\%1 without its %2 hexadecimal digits, which Python refuses").arg(e).arg(count);
					break;
				}
				i += count;
				const char32_t character = code;
				value += QString::fromUcs4(&character, 1);
				break;
			}
			case 'N':
				// a character by its name: the reader has no table of the names
				if (problem.isEmpty())
					problem = "an escape \\N{...} (a character by its name), which the editor does not read";
				break;
			default:
				// Python keeps an escape it does not know as it is written
				value += c;
				value += e;
				break;
			}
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
				if (!readString(text, i, line, raw, token.Text, token.Problem, error))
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
			if (!readString(text, i, line, false, token.Text, token.Problem, error))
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
	/// A panoply: its strings (the two configuration files, the folder of the textures, the folder of the masks).
	QStringList Parts;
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
	/// List: its entries that were not understood, and changes of it the reader does not follow.
	int NotUnderstood = 0;
	/// List, not one of the reader's: why the first of those was not understood (said nowhere else).
	QString FirstReason;
	/// List: its entries are lists (the panoplies); no loop of the reader goes over them.
	bool Nested = false;
	/// Unknown: why.
	QString Reason;
	/// The line of the assignment that gave the value.
	int Line = 0;
	/// Unknown: the value is None.
	bool None = false;
	/// Unknown: the value is a number literal, this one as written (no string, as None is none).
	QString Number;
	/// Unknown: the name was a list the reader followed before the change it does not follow, with these entries.
	bool WasList = false;
	std::vector<SListItem> Before;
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
		if (begin->Kind == TokenName && (begin->Text == QLatin1String("from") || begin->Text == QLatin1String("import")))
		{
			imports(begin, end, block);
			return;
		}
		// one target, one assignment: NAME = value, NAME += value
		const bool single = begin->Kind == TokenName && begin + 1 != end && isAssignment(*(begin + 1)) && !isOp(*(begin + 1), ":=") && !hasAssignment(begin + 2, end);
		const QString target = single ? begin->Text : QString();
		// what else the statement may change: the lists it hands to a function or a method, deletes from, assigns
		// into, and the names it assigns as one of several targets
		changes(begin, end, target, block);
		if (!single)
			return;
		const QString op = (begin + 1)->Text;
		const int list = listOf(target);
		if (block)
		{
			// = gives the name another value; += and the others change the list it names, under all its names
			if (op == QLatin1String("="))
				rebind(target, begin, end, blockReason(*block));
			else
				changed(target, begin, end, blockReason(*block));
			return;
		}
		if (op != QLatin1String("=") && op != QLatin1String("+="))
		{
			changed(target, begin, end, list >= 0 ? QString("the operator %1, not = or +=").arg(op) : QString("it is changed with %1").arg(op));
			return;
		}
		if (list >= 0)
			assignList((TWorkspaceList)list, target, op == QLatin1String("+="), begin + 2, end, nullptr);
		else
			assignName(target, op == QLatin1String("+="), begin + 2, end, nullptr);
	}

	/// The header of a block: the expressions it runs (a function given one of the lists), and the names it binds,
	/// which hold what the reader cannot know (the variable of a loop it does not follow, `as NAME`, a pattern of case).
	/// enclosing: the block the header is in, null at the top level.
	void blockHeader(TTokenIt begin, TTokenIt colon, const SBlock &block, const SBlock *enclosing)
	{
		if (begin == colon || begin->Kind != TokenName)
			return;
		const QString keyword = begin->Text;
		const QString reason = blockReason(block);
		if (keyword == QLatin1String("def") || keyword == QLatin1String("class") || keyword == QLatin1String("async"))
		{
			TTokenIt name = begin + 1;
			while (name != colon && name->Kind == TokenName && (name->Text == QLatin1String("def") || name->Text == QLatin1String("for") || name->Text == QLatin1String("with")))
				++name;
			if (name != colon && name->Kind == TokenName)
				rebind(name->Text, begin, colon, reason);
			return;
		}
		TTokenIt expression = begin + 1;
		if (keyword == QLatin1String("for"))
		{
			TTokenIt in = begin + 1;
			while (in != colon && !(in->Kind == TokenName && in->Text == QLatin1String("in")))
				++in;
			for (TTokenIt it = begin + 1; it != in; ++it)
			{
				if (it->Kind == TokenName)
					rebind(it->Text, begin, colon, reason);
			}
			expression = in == colon ? colon : in + 1;
		}
		else if (keyword == QLatin1String("case"))
		{
			// the names of a pattern are bound by it (a capture); a dotted name is a value it compares with
			for (TTokenIt it = begin + 1; it != colon; ++it)
			{
				if (it->Kind != TokenName || it->Text == QLatin1String("if") || it->Text == QLatin1String("as") || it->Text == QLatin1String("_"))
					continue;
				const bool dotted = (it != begin && isOp(*(it - 1), ".")) || (it + 1 != colon && (isOp(*(it + 1), ".") || isOp(*(it + 1), "(")));
				if (!dotted)
					rebind(it->Text, begin, colon, reason);
			}
			return;
		}
		// `with x as NAME:`, `except E as NAME:`
		for (TTokenIt it = begin + 1; it != colon; ++it)
		{
			if (it->Kind == TokenName && it->Text == QLatin1String("as"))
			{
				for (TTokenIt name = it + 1; name != colon && !isOp(*name, ","); ++name)
				{
					if (name->Kind == TokenName)
						rebind(name->Text, begin, colon, reason);
				}
			}
		}
		// what the header runs: in the enclosing block, before the block's own lines
		changes(expression, colon, QString(), enclosing);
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
			why = from->second.Nested ? QString("it goes over %1, a list of panoplies, which the editor does not follow in a loop").arg(over)
			                          : QString("it goes over %1, which is not a list of strings").arg(over);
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
				why = QString("its body does more than append to a list (line %1: %2)").arg(QString::number(s->Line), source(s, e));
				return false;
			}
			std::map<QString, SNameValue>::const_iterator into = m_Names.find(s->Text);
			if (into == m_Names.end() || into->second.Kind != SNameValue::List)
			{
				why = QString("it appends to %1, which is not a list the file built before (line %2)").arg(s->Text, QString::number(s->Line));
				return false;
			}
			if (into->second.Nested)
			{
				why = QString("it appends to %1, a list of panoplies, which the editor does not follow in a loop (line %2)").arg(s->Text, QString::number(s->Line));
				return false;
			}
		}
		// the passes: a loop, and the loops of the file in all, are bounded
		if (from->second.Items.size() > (size_t)WorkspaceLoopPasses)
		{
			why = QString("it would run %1 passes, more than %2").arg(QString::number(from->second.Items.size()), QString::number(WorkspaceLoopPasses));
			return false;
		}
		if (m_Passes + from->second.Items.size() > (size_t)WorkspaceFilePasses)
		{
			why = QString("the loops of the file would run more than %1 passes in all").arg(WorkspaceFilePasses);
			return false;
		}
		m_Passes += from->second.Items.size();
		// done: every pass appends, the entries of the source as they are before the loop; what a pass does not
		// understand is said with the value of the pass
		const std::vector<SListItem> items = from->second.Items;
		const int sourceNotUnderstood = from->second.NotUnderstood;
		const QString sourceReason = from->second.FirstReason;
		for (size_t pass = 0; pass < items.size(); ++pass)
		{
			SLoopValue value;
			value.Name = variable;
			value.Text = items[pass].Text;
			m_PassNote = QString(" (in the pass with %1 = '%2')").arg(variable, value.Text);
			for (const std::pair<TTokenIt, TTokenIt> &statement : body)
			{
				const QString into = statement.first->Text;
				const int list = listOf(into);
				if (list >= 0)
					assignList((TWorkspaceList)list, into, true, statement.first + 2, statement.second, &value);
				else
					assignName(into, true, statement.first + 2, statement.second, &value);
			}
			m_PassNote.clear();
		}
		// a source with entries that were not understood: the copies of those are missing too
		if (sourceNotUnderstood > 0)
		{
			const QString count = sourceNotUnderstood == 1 ? QString("1 entry was") : QString("%1 entries were").arg(sourceNotUnderstood);
			const QString where = listOf(over) >= 0 ? QString("said where %1 is written").arg(over) : QString("the first: %1").arg(sourceReason);
			for (const std::pair<TTokenIt, TTokenIt> &statement : body)
			{
				const QString into = statement.first->Text;
				if (listOf(into) >= 0)
					skip(begin, colon, into, QString("the loop copies %1, of which %2 not understood (%3): the copies of those are missing here too").arg(over, count, where));
				notUnderstood(into, sourceNotUnderstood, QString("the loop of line %1 copies %2, of which %3 not understood (%4)").arg(QString::number(line), over, count, where));
			}
		}
		// after the loop, its variable holds the last entry, when the reader knows which it is
		if (sourceNotUnderstood > 0)
		{
			rebind(variable, begin, colon, QString("the loop of line %1 leaves it with the last entry of %2, which may be one that was not understood").arg(QString::number(line), over));
		}
		else if (!items.empty())
		{
			unbind(variable);
			SNameValue last;
			last.Kind = SNameValue::String;
			last.Text = items.back().Text;
			last.Line = line;
			m_Names[variable] = last;
		}
		return true;
	}

private:
	QString source(TTokenIt begin, TTokenIt end) const
	{
		if (begin == end)
			return QString();
		return m_Text.mid(begin->Start, (end - 1)->End - begin->Start).simplified();
	}

	void skip(TTokenIt begin, TTokenIt end, const QString &list, const QString &reason, const QStringList *panoplyParts = nullptr)
	{
		SWorkspaceSkip s;
		s.File = m_Project.File;
		s.Project = m_Project.Name;
		s.Line = begin != end ? begin->Line : 0;
		s.List = list;
		s.Text = source(begin, end) + m_PassNote;
		s.Reason = reason;
		if (panoplyParts)
		{
			s.PanoplyEntry = true;
			s.Parts = *panoplyParts;
		}
		m_Skipped.push_back(s);
	}

	static QString blockReason(const SBlock &block)
	{
		if (!block.Why.isEmpty())
			return QString("inside the 'for' loop of line %1, which the editor does not follow: %2").arg(QString::number(block.Line), block.Why);
		return QString("inside the '%1' block of line %2: the editor does not run the code that decides whether it applies").arg(block.Keyword, QString::number(block.Line));
	}

	/// Why a name has no value at a line.
	QString notAssigned(int line) const
	{
		QString reason = QString("this file does not assign it before line %1").arg(line);
		if (!m_StarImports.isEmpty())
			reason += QString(" (it may come from '%1', which the editor does not read)").arg(m_StarImports.join("', '"));
		return reason;
	}

	/// An assignment at one of the targets (=, +=, -=...), outside brackets.
	static bool hasAssignment(TTokenIt begin, TTokenIt end)
	{
		int depth = 0;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (depth == 0 && isAssignment(*it) && !isOp(*it, ":="))
				return true;
			depth += depthChange(*it);
		}
		return false;
	}

	/// `from module import ...` and `import module`: not followed. A name of `from module import *` is unknown, which a
	/// name the file does not assign says, and every name known so far may get another value from it; a name imported by
	/// its name holds what the reader cannot know.
	void imports(TTokenIt begin, TTokenIt end, const SBlock *block)
	{
		const int line = begin->Line;
		TTokenIt names = begin;
		QString module;
		if (begin->Text == QLatin1String("from"))
		{
			while (names != end && !(names->Kind == TokenName && names->Text == QLatin1String("import")))
				++names;
			if (names == end)
				return;
			module = source(begin + 1, names);
		}
		++names;
		if (names != end && isOp(*names, "*"))
		{
			const QString import = QString("from %1 import *").arg(module);
			m_StarImports << import;
			std::vector<QString> known;
			for (const std::pair<const QString, SNameValue> &name : m_Names)
				known.push_back(name.first);
			for (const QString &name : known)
				rebind(name, begin, end, block ? blockReason(*block) : QString("'%1' at line %2 may give it another value, which the editor does not read").arg(import, QString::number(line)));
			return;
		}
		TTokenIt namesEnd = end;
		if (names != end && isOp(*names, "(") && isOp(*(end - 1), ")"))
		{
			++names;
			--namesEnd;
		}
		for (const std::pair<TTokenIt, TTokenIt> &part : splitAt(names, namesEnd, ","))
		{
			if (part.first == part.second)
				continue;
			// NAME as OTHER binds OTHER; `import a.b` binds a; `from m import NAME` binds NAME
			TTokenIt bound = part.first;
			for (TTokenIt it = part.first; it != part.second; ++it)
			{
				if (it->Kind == TokenName && it->Text == QLatin1String("as") && it + 1 != part.second)
					bound = it + 1;
			}
			if (bound->Kind != TokenName)
				continue;
			// the module: of `from module import`, or the dotted name before `as`
			const QString from = module.isEmpty() ? source(part.first, bound == part.first ? part.second : bound - 1) : module;
			rebind(bound->Text, begin, end, block ? blockReason(*block) : QString("it is imported from %1, which the editor does not read").arg(from));
		}
	}

	/// The name a list is first known by, for a name that is another name of it (X = LIST).
	QString origin(const QString &name) const
	{
		std::map<QString, QString>::const_iterator alias = m_Aliases.find(name);
		return alias == m_Aliases.end() ? name : alias->second;
	}

	/// The names of the list a name names: the name it is first known by and its other names.
	QStringList sharers(const QString &name) const
	{
		const QString first = origin(name);
		QStringList names;
		names << first;
		for (const std::pair<const QString, QString> &alias : m_Aliases)
		{
			if (alias.second == first && alias.first != first)
				names << alias.first;
		}
		return names;
	}

	/// The name stops naming the list it named: another value is given to it. Its other names keep that list.
	void unbind(const QString &name)
	{
		std::map<QString, QString>::iterator alias = m_Aliases.find(name);
		if (alias != m_Aliases.end())
		{
			m_Aliases.erase(alias);
			return;
		}
		// the first name of a list with other names: the next of those becomes its first name
		QString next;
		for (std::map<QString, QString>::iterator it = m_Aliases.begin(); it != m_Aliases.end();)
		{
			if (it->second != name)
			{
				++it;
				continue;
			}
			if (next.isEmpty())
			{
				next = it->first;
				it = m_Aliases.erase(it);
				continue;
			}
			it->second = next;
			++it;
		}
	}

	/// A name gets a value the reader cannot know. One of the reader's lists is said, its entries taken before stay
	/// listed; another name is unknown from there on.
	void rebind(const QString &name, TTokenIt begin, TTokenIt end, const QString &reason)
	{
		unbind(name);
		if (listOf(name) >= 0)
		{
			skip(begin, end, name, reason);
			notUnderstood(name, 1, reason);
			return;
		}
		SNameValue value;
		keepBefore(name, value);
		value.Kind = SNameValue::Unknown;
		value.Reason = QString("%1 (line %2)").arg(reason, QString::number(begin->Line));
		value.Line = begin->Line;
		m_Names[name] = value;
	}

	/// The list a name names changes in a way the reader does not follow, under all its names: one of the reader's
	/// lists is said, its entries taken before stay listed; another list is unknown from there on. A name that is not a
	/// list holds another value (`+=` on a string).
	void changed(const QString &name, TTokenIt begin, TTokenIt end, const QString &reason)
	{
		for (const QString &sharer : sharers(name))
		{
			const QString why = sharer == name ? reason : QString("a change through its other name %1: %2").arg(name, reason);
			if (listOf(sharer) >= 0)
			{
				skip(begin, end, sharer, why);
				notUnderstood(sharer, 1, why);
				continue;
			}
			SNameValue value;
			keepBefore(sharer, value);
			value.Kind = SNameValue::Unknown;
			value.Reason = QString("%1 (line %2)").arg(why, QString::number(begin->Line));
			value.Line = begin->Line;
			m_Names[sharer] = value;
		}
	}

	/// A name becomes unknown: what it held as a list the reader followed is kept (SNameValue::Before).
	void keepBefore(const QString &name, SNameValue &value) const
	{
		std::map<QString, SNameValue>::const_iterator old = m_Names.find(name);
		if (old == m_Names.end())
			return;
		if (old->second.Kind == SNameValue::List && old->second.NotUnderstood == 0)
		{
			value.WasList = true;
			value.Before = old->second.Items;
		}
		else if (old->second.Kind == SNameValue::Unknown && old->second.WasList)
		{
			value.WasList = true;
			value.Before = old->second.Before;
		}
	}

	/// Entries of a list were not understood: a loop that copies it says so.
	void notUnderstood(const QString &name, int count, const QString &reason)
	{
		std::map<QString, SNameValue>::iterator it = m_Names.find(name);
		if (it == m_Names.end() || it->second.Kind != SNameValue::List)
			return;
		it->second.NotUnderstood += count;
		if (it->second.FirstReason.isEmpty())
			it->second.FirstReason = reason;
	}

	/// The lists and names a statement (or the expression of a block's header) changes other than its single target:
	/// deleted, assigned into (a subscript, an attribute), handed to a function or a method, one of several targets, a
	/// target of :=.
	void changes(TTokenIt begin, TTokenIt end, const QString &target, const SBlock *block)
	{
		if (begin == end)
			return;
		const bool deletion = begin->Kind == TokenName && begin->Text == QLatin1String("del");
		// NAME: type = value: the name is the target, the type is not
		const bool annotation = begin->Kind == TokenName && begin + 1 != end && isOp(*(begin + 1), ":");
		// the end of the targets: the last assignment outside brackets
		TTokenIt targetsEnd = begin;
		{
			int depth = 0;
			for (TTokenIt it = begin; it != end; ++it)
			{
				if (depth == 0 && isAssignment(*it) && !isOp(*it, ":="))
					targetsEnd = it + 1;
				depth += depthChange(*it);
			}
		}
		// the open brackets: a call (after a name, ')' or ']'), a call of a builtin that only reads its arguments
		// (sorted(LIST)), a subscript (a '[' there), or a group (a tuple, a list)
		static const char *s_ReadingBuiltins[] = { "len", "sorted", "list", "tuple", "set", "frozenset", "reversed", "enumerate", "zip", "str", "repr", "print", "min", "max", "any", "all", "isinstance" };
		std::vector<char> brackets;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (isOp(*it, "(") || isOp(*it, "[") || isOp(*it, "{"))
			{
				const bool after = it != begin && ((it - 1)->Kind == TokenName || isOp(*(it - 1), ")") || isOp(*(it - 1), "]"));
				char kind = after && isOp(*it, "(") ? 'c' : (after && isOp(*it, "[") ? 's' : 'g');
				if (kind == 'c' && (it - 1)->Kind == TokenName && !(it - 1 != begin && isOp(*(it - 2), ".")))
				{
					for (const char *builtin : s_ReadingBuiltins)
					{
						if ((it - 1)->Text == QLatin1String(builtin))
							kind = 'r';
					}
				}
				brackets.push_back(kind);
				continue;
			}
			if (depthChange(*it) < 0)
			{
				if (!brackets.empty())
					brackets.pop_back();
				continue;
			}
			if (it->Kind != TokenName || (it == begin && it->Text == target))
				continue;
			// a name, not an attribute of something (os.path), nor the keyword of the statement
			if ((it != begin && isOp(*(it - 1), ".")) || (it == begin && deletion))
				continue;
			const QString name = it->Text;
			const bool next = it + 1 != end;
			const bool grouped = std::find_if(brackets.begin(), brackets.end(), [](char kind) { return kind != 'g'; }) == brackets.end();
			const bool inCall = std::find(brackets.begin(), brackets.end(), 'c') != brackets.end();
			QString how;
			bool rebound = false;
			if (next && isOp(*(it + 1), ":="))
			{
				how = "an assignment with :=, which the editor does not follow";
				rebound = true;
			}
			else if (it < targetsEnd && it + 1 < targetsEnd && grouped && next && (!annotation || it == begin)
			    && (isAssignment(*(it + 1)) || isOp(*(it + 1), ",") || (!brackets.empty() && depthChange(*(it + 1)) < 0) || (it == begin && isOp(*(it + 1), ":"))))
			{
				// a target: NAME =, one of a tuple or a list of targets, NAME: type = (an annotation)
				how = "an assignment the editor does not follow (one of several targets, or an annotation)";
				rebound = true;
			}
			else if (it < targetsEnd && it == begin && next && (isOp(*(it + 1), "[") || isOp(*(it + 1), ".")))
			{
				how = isOp(*(it + 1), "[") ? QString("an assignment into the list (a subscript), not = or +=") : QString("a change through an attribute of the list");
			}
			else if (deletion && brackets.empty())
			{
				if (next && (isOp(*(it + 1), "[") || isOp(*(it + 1), ".")))
				{
					how = "a deletion from the list, which the editor does not follow";
				}
				else
				{
					how = "a deletion of the name";
					rebound = true;
				}
			}
			else if (it == begin && next && isOp(*(it + 1), ".") && listOf(name) >= 0)
			{
				how = "not an assignment with = or += (a method call, which may change the list)";
			}
			else if (next && isOp(*(it + 1), ".") && it + 3 < end && (it + 2)->Kind == TokenName && isOp(*(it + 3), "("))
			{
				how = "a method call on the list, which may change it: the editor does not run it";
			}
			else if (inCall)
			{
				how = "the list is passed to a function, which may change it: the editor does not run it";
			}
			if (how.isEmpty())
				continue;
			const QString reason = block ? blockReason(*block) : how;
			if (rebound)
			{
				rebind(name, begin, end, reason);
				continue;
			}
			// a change in place: only a list changes so (a string does not)
			std::map<QString, SNameValue>::const_iterator known = m_Names.find(name);
			const bool list = listOf(name) >= 0 || (known != m_Names.end() && known->second.Kind == SNameValue::List) || m_Aliases.count(name) > 0;
			if (list)
				changed(name, begin, end, reason);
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
					return QString("a method call (.%1(...)), which the editor does not run").arg((it - 1)->Text);
				return QString("a function call (%1(...)), which the editor does not run").arg((it - 1)->Text);
			}
		}
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (isOp(*it, ".") && it + 1 != end && (it + 1)->Kind == TokenName)
				return QString("an attribute or a method (.%1), which the editor does not follow").arg((it + 1)->Text);
			if (isOp(*it, "%"))
				return "the % operator, which the editor does not calculate";
			if (isOp(*it, "["))
				return it == begin ? QString("a list, where a string is expected") : QString("a subscript or a slice, which the editor does not calculate");
			if (it->Kind == TokenString && !it->Plain)
				return "a formatted or bytes string, which the editor does not calculate";
			if (it->Kind == TokenNumber)
				return QString("the number %1, not a string").arg(it->Text);
			if (it->Kind == TokenOp && it->Text != QLatin1String("(") && it->Text != QLatin1String(")"))
				return QString("the operator %1, which the editor does not calculate").arg(it->Text);
			if (it->Kind == TokenName && (it->Text == QLatin1String("if") || it->Text == QLatin1String("lambda") || it->Text == QLatin1String("for")))
				return QString("an expression with '%1', which the editor does not calculate").arg(it->Text);
		}
		return "an expression the editor does not calculate";
	}

	/// A string: literals, names this file assigned a string before (or the variable of the loop), joined with +,
	/// in parentheses or not. False with the reason otherwise.
	/// A string value longer than a path can be (WorkspaceStringChars): true, with the reason.
	static bool tooLong(const QString &value, QString &reason)
	{
		if (value.size() <= WorkspaceStringChars)
			return false;
		reason = QString("the value is longer than %1 characters, more than a path can be").arg(WorkspaceStringChars);
		return true;
	}

	bool evaluate(TTokenIt begin, TTokenIt end, const SLoopValue *loopValue, QString &out, QString &reason, int nesting = 0) const
	{
		out.clear();
		if (begin == end)
		{
			reason = "an empty entry";
			return false;
		}
		if (nesting > 100)
		{
			reason = "parentheses nested more than 100 deep";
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
				if (!evaluate(term.first + 1, term.second - 1, loopValue, inner, reason, nesting + 1))
					return false;
				out += inner;
				if (tooLong(out, reason))
					return false;
				continue;
			}
			if (isName(term.first, term.second))
			{
				const QString name = term.first->Text;
				if (loopValue && name == loopValue->Name)
				{
					out += loopValue->Text;
					if (tooLong(out, reason))
						return false;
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
					reason = QString("%1 is a list (line %2), not a string").arg(name, QString::number(value->second.Line));
					return false;
				}
				out += value->second.Text;
				if (tooLong(out, reason))
					return false;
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
			{
				if (!it->Problem.isEmpty())
				{
					reason = it->Problem;
					return false;
				}
				out += it->Text;
				if (tooLong(out, reason))
					return false;
			}
		}
		return true;
	}

	/// One entry of one of the reader's lists, appended to items; said when it is not understood.
	void element(TWorkspaceList list, const QString &name, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue, SNameValue &value)
	{
		SListItem item;
		item.Line = begin->Line;
		QString reason;
		if (list != WorkspaceMapPanoply)
		{
			if (!evaluate(begin, end, loopValue, item.Text, reason))
			{
				notUnderstoodEntry(name, begin, end, reason, value);
				return;
			}
		}
		else
		{
			// a panoply: a list of the two configuration files, the folder of the textures and the folder of the
			// masks, written as one list or as lists joined with +
			// the strings it holds as far as they are understood (a null string for one that is not), kept with what is
			// said of an entry that is not taken: whether the map process gets past it depends on them
			QStringList strings;
			QString firstReason;
			for (const std::pair<TTokenIt, TTokenIt> &part : splitAt(begin, end, "+"))
			{
				if (!isListLiteral(part.first, part.second))
				{
					QString what;
					if (isName(part.first, part.second))
						what = QString("%1 is a name, which the editor does not follow there").arg(part.first->Text);
					else if (part.second - part.first == 1 && part.first->Kind == TokenString)
						what = "this one is a string";
					else
						what = construct(part.first, part.second);
					notUnderstoodEntry(name, begin, end,
					    QString("a panoply entry is a list of strings: the two configuration files, the folder of the textures and the folder of the masks; %1").arg(what), value);
					return;
				}
				for (const std::pair<TTokenIt, TTokenIt> &entry : splitAt(part.first + 1, part.second - 1, ","))
				{
					if (entry.first == entry.second)
						continue;
					QString text = QStringLiteral("");
					if (!evaluate(entry.first, entry.second, loopValue, text, reason))
					{
						if (firstReason.isEmpty())
							firstReason = reason;
						strings << QString();
						continue;
					}
					strings << text;
				}
			}
			if (!firstReason.isEmpty())
			{
				notUnderstoodEntry(name, begin, end, firstReason, value, &strings);
				return;
			}
			if (strings.size() < 3)
			{
				notUnderstoodEntry(name, begin, end, "a panoply entry has its folder of textures third, after the two configuration files: this one has fewer entries", value,
				    &strings);
				return;
			}
			item.Text = strings[2];
			item.Parts = strings;
		}
		if (cleanFolder(item.Text).isEmpty())
		{
			notUnderstoodEntry(name, begin, end, "an empty folder name", value);
			return;
		}
		value.Items.push_back(item);
	}

	/// An entry of a list that is not understood: said for one of the reader's lists, counted for any.
	void notUnderstoodEntry(const QString &name, TTokenIt begin, TTokenIt end, const QString &reason, SNameValue &value, const QStringList *panoplyParts = nullptr)
	{
		if (listOf(name) >= 0)
			skip(begin, end, name, reason, panoplyParts);
		++value.NotUnderstood;
		if (value.FirstReason.isEmpty())
			value.FirstReason = QString("line %1: %2").arg(QString::number(begin->Line), reason);
	}

	/// The entries of the project for one of the reader's lists, from its value, where its entries were (the lists in
	/// the order of their first entries, each list's entries in the order Python gives them).
	void syncEntries(TWorkspaceList list, const SNameValue &value)
	{
		std::vector<SWorkspaceEntry> &entries = m_Project.Entries;
		std::vector<SWorkspaceEntry>::iterator first = std::find_if(entries.begin(), entries.end(), [list](const SWorkspaceEntry &e) { return e.List == list; });
		const size_t at = first - entries.begin();
		entries.erase(std::remove_if(entries.begin(), entries.end(), [list](const SWorkspaceEntry &e) { return e.List == list; }), entries.end());
		std::vector<SWorkspaceEntry> fresh;
		// the file keeps its first WorkspaceFileEntries entries in all
		const size_t room = entries.size() < (size_t)WorkspaceFileEntries ? (size_t)WorkspaceFileEntries - entries.size() : 0;
		for (const SListItem &item : value.Items)
		{
			if (fresh.size() >= room)
			{
				SWorkspaceSkip s;
				s.File = m_Project.File;
				s.Project = m_Project.Name;
				s.Line = item.Line;
				s.List = QString::fromLatin1(workspaceListName(list));
				s.Text = item.Text;
				s.Reason = QString("the file holds more than %1 entries in all: the rest is not taken").arg(WorkspaceFileEntries);
				m_Skipped.push_back(s);
				break;
			}
			SWorkspaceEntry entry;
			entry.Folder = cleanFolder(item.Text);
			entry.List = list;
			entry.Line = item.Line;
			entry.Parts = item.Parts;
			fresh.push_back(entry);
		}
		entries.insert(entries.begin() + std::min(at, entries.size()), fresh.begin(), fresh.end());
	}

	/// The value of a list expression: list literals (each entry a string, or a panoply for that list) and the list
	/// itself, joined with +. For one of the reader's lists every entry or term not understood is said; for another
	/// name a term that is not a list literal makes it false with the reason.
	bool listValue(const QString &name, TWorkspaceList list, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue, SNameValue &value, QString &reason)
	{
		const bool ours = list != WorkspaceListCount;
		std::map<QString, SNameValue>::const_iterator current = m_Names.find(name);
		// a list keeps its first WorkspaceListEntries entries; what is beyond them is said once
		bool full = false;
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
		{
			if ((int)value.Items.size() >= WorkspaceListEntries)
			{
				full = true;
				break;
			}
			if (term.first == term.second)
			{
				if (!ours)
				{
					reason = "a + without a value on one of its sides";
					return false;
				}
				notUnderstoodEntry(name, begin, end, "a + without a value on one of its sides", value);
				continue;
			}
			// the list itself (NAME = NAME + [...]): what it held, in its place
			if (isName(term.first, term.second) && term.first->Text == name)
			{
				if (current != m_Names.end() && current->second.Kind == SNameValue::List)
				{
					const size_t room = (size_t)WorkspaceListEntries - value.Items.size();
					const size_t taken = std::min(room, current->second.Items.size());
					full = full || current->second.Items.size() > room;
					value.Items.insert(value.Items.end(), current->second.Items.begin(), current->second.Items.begin() + taken);
					value.NotUnderstood += current->second.NotUnderstood;
					if (value.FirstReason.isEmpty())
						value.FirstReason = current->second.FirstReason;
					continue;
				}
				const QString why = current == m_Names.end() ? QString("%1 is unknown: %2").arg(name, notAssigned(term.first->Line))
				                                             : QString("%1 is not understood: %2").arg(name, current->second.Reason);
				if (!ours)
				{
					reason = why;
					return false;
				}
				notUnderstoodEntry(name, term.first, term.second, why, value);
				continue;
			}
			if (!isListLiteral(term.first, term.second))
			{
				QString why;
				if (isName(term.first, term.second))
					why = QString("the list %1, which the editor does not follow (a list by two names, or joined with another)").arg(term.first->Text);
				else if (term.second - term.first == 1 && term.first->Kind == TokenString)
					why = "a string, not a list of them";
				else
					why = QString("not a list of strings: %1").arg(construct(term.first, term.second));
				if (!ours)
				{
					reason = why;
					return false;
				}
				notUnderstoodEntry(name, term.first, term.second, why, value);
				continue;
			}
			const std::vector<std::pair<TTokenIt, TTokenIt>> entries = splitAt(term.first + 1, term.second - 1, ",");
			for (size_t i = 0; i < entries.size(); ++i)
			{
				// a final comma leaves an empty last entry
				if (entries[i].first == entries[i].second && i + 1 == entries.size())
					continue;
				if ((int)value.Items.size() >= WorkspaceListEntries)
				{
					full = true;
					break;
				}
				if (entries[i].first == entries[i].second)
				{
					notUnderstoodEntry(name, term.first, term.second, "an empty entry", value);
					continue;
				}
				if (ours)
				{
					element(list, name, entries[i].first, entries[i].second, loopValue, value);
					continue;
				}
				SListItem item;
				item.Line = entries[i].first->Line;
				QString why;
				if (evaluate(entries[i].first, entries[i].second, loopValue, item.Text, why))
					value.Items.push_back(item);
				else
					notUnderstoodEntry(name, entries[i].first, entries[i].second, why, value);
			}
		}
		if (full)
		{
			const QString why = QString("the list holds more than %1 entries: the rest is not taken").arg(WorkspaceListEntries);
			if (!ours)
			{
				reason = why;
				return false;
			}
			skip(begin, end, name, why);
			++value.NotUnderstood;
			if (value.FirstReason.isEmpty())
				value.FirstReason = why;
		}
		return true;
	}

	/// A list that is another name of a list (X = LIST): its first name, or empty.
	QString aliasedList(TTokenIt begin, TTokenIt end) const
	{
		if (!isName(begin, end))
			return QString();
		const QString name = begin->Text;
		std::map<QString, SNameValue>::const_iterator value = m_Names.find(name);
		if (listOf(name) >= 0 || m_Aliases.count(name) > 0 || (value != m_Names.end() && value->second.Kind == SNameValue::List))
			return origin(name);
		return QString();
	}

	/// The list of a followed += changed: its other names name the same list, which changed for them in a way the
	/// reader does not follow.
	void sharedChanged(const QString &name, TTokenIt begin, TTokenIt end)
	{
		for (const QString &sharer : sharers(name))
		{
			if (sharer == name)
				continue;
			const QString why = QString("a change through its other name %1, which the editor does not follow").arg(name);
			if (listOf(sharer) >= 0)
			{
				skip(begin, end, sharer, why);
				notUnderstood(sharer, 1, why);
				continue;
			}
			SNameValue value;
			keepBefore(sharer, value);
			value.Kind = SNameValue::Unknown;
			value.Reason = QString("%1 (line %2)").arg(why, QString::number(begin->Line));
			value.Line = begin->Line;
			m_Names[sharer] = value;
		}
	}

	/// NAME = value or NAME += value for one of the reader's lists: list literals and the list itself joined with +;
	/// every entry or term not understood is said.
	void assignList(TWorkspaceList list, const QString &name, bool append, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue)
	{
		const TTokenIt statement = begin - 2;
		if (begin == end)
		{
			skip(statement, end, name, "nothing is assigned");
			return;
		}
		std::map<QString, SNameValue>::iterator current = m_Names.find(name);
		const bool known = current != m_Names.end() && current->second.Kind == SNameValue::List;
		if (append && !known)
		{
			// += to a list the file did not build: what it would add to is not known
			skip(statement, end, name,
			    current == m_Names.end() ? QString("an append to %1, which is unknown: %2").arg(name, notAssigned(begin->Line))
			                             : QString("an append to %1, which is not understood: %2").arg(name, current->second.Reason));
			return;
		}
		const QString alias = append ? QString() : aliasedList(begin, end);
		if (!append)
			unbind(name);
		SNameValue value;
		value.Kind = SNameValue::List;
		value.Nested = list == WorkspaceMapPanoply;
		value.Line = begin->Line;
		if (append)
		{
			value.Items = current->second.Items;
			value.NotUnderstood = current->second.NotUnderstood;
			value.FirstReason = current->second.FirstReason;
		}
		QString unused;
		listValue(name, list, begin, end, loopValue, value, unused);
		m_Names[name] = value;
		syncEntries(list, value);
		// NAME = OTHER: the list by two names, said above; a change through either is said for both
		if (!alias.isEmpty() && alias != name)
			m_Aliases[name] = alias;
		if (append)
			sharedChanged(name, statement, end);
	}

	/// NAME = value or NAME += value for another name: a string, or a list of strings; what the reader does not
	/// understand makes the name unknown, said where it is used.
	void assignName(const QString &name, bool append, TTokenIt begin, TTokenIt end, const SLoopValue *loopValue)
	{
		const TTokenIt statement = begin - 2;
		const int line = statement->Line;
		std::map<QString, SNameValue>::iterator current = m_Names.find(name);
		bool literal = false;
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
			literal = literal || isListLiteral(term.first, term.second);
		if (append)
		{
			if (current == m_Names.end() || current->second.Kind != SNameValue::List || !literal)
			{
				changed(name, statement, end,
				    current == m_Names.end() ? QString("an append to an unknown list: %1").arg(notAssigned(line))
				                             : QString("it is changed with +=, which the editor does not follow for it here"));
				return;
			}
			SNameValue value = current->second;
			QString reason;
			if (!listValue(name, WorkspaceListCount, begin, end, loopValue, value, reason))
			{
				changed(name, statement, end, reason);
				return;
			}
			m_Names[name] = value;
			sharedChanged(name, statement, end);
			return;
		}
		// another name of a list (X = LIST): the reader does not follow a list by two names; a change through either is
		// a change of both
		const QString alias = aliasedList(begin, end);
		if (!alias.isEmpty() && alias != name)
		{
			rebind(name, statement, end, QString("another name of the list %1, which the editor does not follow").arg(begin->Text));
			m_Aliases[name] = alias;
			return;
		}
		SNameValue value;
		value.Line = line;
		QString reason;
		if (literal)
		{
			value.Kind = SNameValue::List;
			if (!listValue(name, WorkspaceListCount, begin, end, loopValue, value, reason))
			{
				rebind(name, statement, end, reason);
				return;
			}
		}
		else if (evaluate(begin, end, loopValue, value.Text, reason))
		{
			value.Kind = SNameValue::String;
		}
		else
		{
			rebind(name, statement, end, reason);
			// None is no string: what it means is for the reader of the name to say (MapPanoplyFileList); nor is a
			// number, which a reader of the name may take as written (the shape options of process.py)
			if (end - begin == 1 && begin->Kind == TokenName && begin->Text == QLatin1String("None"))
				m_Names[name].None = true;
			if (end - begin == 1 && begin->Kind == TokenNumber)
				m_Names[name].Number = begin->Text;
			return;
		}
		unbind(name);
		m_Names[name] = value;
	}

public:
	/// The value of every name the file assigned, as far as the reader follows it.
	const std::map<QString, SNameValue> &names() const { return m_Names; }

private:
	const QString &m_Text;
	SWorkspaceProject &m_Project;
	std::vector<SWorkspaceSkip> &m_Skipped;
	/// The value of every name the file assigned so far, as far as the reader follows it.
	std::map<QString, SNameValue> m_Names;
	/// A list known by another name (X = LIST): that name, to the name it was first known by.
	std::map<QString, QString> m_Aliases;
	/// The `from module import *` of the file: names it may give.
	QStringList m_StarImports;
	/// In a pass of a loop the reader follows: the value of the pass, after the text of what is said.
	QString m_PassNote;
	/// The passes of the loops of the file so far.
	size_t m_Passes = 0;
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

bool isMaxFileList(TWorkspaceList list)
{
	return list == WorkspaceShape || list == WorkspaceVeget || list == WorkspaceIgOther || list == WorkspaceIgLand || list == WorkspaceClod;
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

namespace {

/// Follows the statements of a file of the workspace; names receives the value of every name it assigned.
bool readStatements(const QByteArray &bytes, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped, QString &error, std::map<QString, SNameValue> *names)
{
	if (bytes.size() > WorkspaceFileBytes)
	{
		error = QString("the file is larger than %1 bytes, more than a list of folders is: it is not read").arg(WorkspaceFileBytes);
		return false;
	}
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
	const auto isHeader = [&colonOf](const SLine &line) {
		if (line.Begin->Kind != TokenName)
			return false;
		if (isBlockKeyword(line.Begin->Text))
			return true;
		// match and case are keywords only in front of a block (`match = ...` is an assignment, `match(x)` a call)
		if (line.Begin->Text != QLatin1String("match") && line.Begin->Text != QLatin1String("case"))
			return false;
		const TTokenIt colon = colonOf(line);
		return colon != line.End && colon != line.Begin + 1 && !isAssignment(*(line.Begin + 1)) && !isOp(*(line.Begin + 1), ".");
	};

	// the statements in the order of the file, and the blocks (for, if...) they are in by their indentation
	std::vector<SBlock> blocks;
	for (size_t l = 0; l < lines.size(); ++l)
	{
		const SLine &line = lines[l];
		while (!blocks.empty() && blocks.back().Indent >= line.Indent)
			blocks.pop_back();
		// in a loop the reader does not follow, that loop is the reason, whatever block inside it the line is in
		const auto reasonBlock = [&blocks]() -> const SBlock * {
			for (const SBlock &block : blocks)
			{
				if (!block.Why.isEmpty())
					return &block;
			}
			return blocks.empty() ? nullptr : &blocks.back();
		};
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
			const SBlock *enclosing = reasonBlock();
			parser.blockHeader(line.Begin, colon, block, enclosing);
			blocks.push_back(block);
		}
		const SBlock *inside = reasonBlock();
		for (const std::pair<TTokenIt, TTokenIt> &statement : splitAt(first, line.End, ";"))
			parser.statement(statement.first, statement.second, inside);
	}
	if (names)
		*names = parser.names();
	return complete;
}

} // namespace

bool parseWorkspaceDirectories(const QByteArray &bytes, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped, QString &error)
{
	return readStatements(bytes, project, skipped, error, nullptr);
}

bool parseWorkspaceProcess(const QByteArray &bytes, SWorkspaceProcess &process, QString &error)
{
	SWorkspaceProject project;
	std::vector<SWorkspaceSkip> skipped;
	std::map<QString, SNameValue> names;
	const bool complete = readStatements(bytes, project, skipped, error, &names);
	std::map<QString, SNameValue>::const_iterator processes = names.find("ProcessToComplete");
	if (processes == names.end())
	{
		process.ProcessesReason = "the file does not set ProcessToComplete";
	}
	else if (processes->second.Kind != SNameValue::List || processes->second.NotUnderstood > 0)
	{
		process.ProcessesReason = processes->second.Kind == SNameValue::List
		    ? QString("ProcessToComplete holds what the editor does not follow: %1").arg(processes->second.FirstReason)
		    : QString("ProcessToComplete is not a list the editor follows: %1").arg(processes->second.Reason);
	}
	else
	{
		process.ProcessesKnown = true;
		for (const SListItem &item : processes->second.Items)
			process.Processes << item.Text;
	}
	std::map<QString, SNameValue>::const_iterator list = names.find("MapPanoplyFileList");
	if (list == names.end())
	{
		process.PanoplyList = SWorkspaceProcess::PanoplyListUnknown;
		process.PanoplyListReason = "the file does not set MapPanoplyFileList";
	}
	else if (list->second.Kind == SNameValue::String)
	{
		process.PanoplyList = SWorkspaceProcess::PanoplyListSet;
	}
	else if (list->second.None)
	{
		process.PanoplyList = SWorkspaceProcess::PanoplyListNone;
	}
	else
	{
		process.PanoplyList = SWorkspaceProcess::PanoplyListUnknown;
		process.PanoplyListReason = list->second.Kind == SNameValue::List ? QString("MapPanoplyFileList is a list, not the name of a file")
		                                                                  : QString("MapPanoplyFileList is not understood: %1").arg(list->second.Reason);
	}
	// every name the file sets, as far as the reader follows it
	for (std::map<QString, SNameValue>::const_iterator it = names.begin(); it != names.end(); ++it)
	{
		SWorkspaceValue value;
		value.Line = it->second.Line;
		if (it->second.Kind == SNameValue::String)
		{
			value.Kind = SWorkspaceValue::String;
			value.Text = it->second.Text;
		}
		else if (it->second.Kind == SNameValue::Unknown && !it->second.Number.isEmpty())
		{
			value.Kind = SWorkspaceValue::Number;
			value.Text = it->second.Number;
		}
		else if (it->second.Kind == SNameValue::Unknown && it->second.None)
		{
			value.Kind = SWorkspaceValue::None;
		}
		else
		{
			value.Reason = it->second.Kind == SNameValue::List ? QString("a list (line %1)").arg(it->second.Line) : it->second.Reason;
		}
		process.Values[it->first] = value;
	}
	return complete;
}

bool parseWorkspaceProjects(const QByteArray &bytes, SWorkspaceProjects &projects, QString &error)
{
	SWorkspaceProject project;
	std::vector<SWorkspaceSkip> skipped;
	std::map<QString, SNameValue> names;
	const bool complete = readStatements(bytes, project, skipped, error, &names);
	std::map<QString, SNameValue>::const_iterator list = names.find("ProjectsToProcess");
	if (list == names.end())
	{
		projects.Reason = "the file does not set ProjectsToProcess";
	}
	else if (list->second.Kind != SNameValue::List || list->second.NotUnderstood > 0)
	{
		projects.Reason = list->second.Kind == SNameValue::List
		    ? QString("ProjectsToProcess holds what the editor does not follow: %1").arg(list->second.FirstReason)
		    : QString("ProjectsToProcess is not a list the editor follows: %1").arg(list->second.Reason);
		// the projects it lists as far as the editor follows it
		const std::vector<SListItem> &items = list->second.Kind == SNameValue::List ? list->second.Items : list->second.Before;
		projects.Partial = list->second.Kind == SNameValue::List || list->second.WasList;
		for (const SListItem &item : items)
			projects.Projects << item.Text;
	}
	else
	{
		projects.Known = true;
		for (const SListItem &item : list->second.Items)
			projects.Projects << item.Text;
	}
	return complete;
}

QString workspaceFolderOfRoot(const QString &root)
{
	return root.isEmpty() ? QString() : QDir::cleanPath(QDir(root).filePath("leveldesign/workspace"));
}

bool isDirectoriesFile(const QString &path)
{
	return QFileInfo(path).fileName().compare("directories.py", Qt::CaseInsensitive) == 0;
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
		size_t entries = 0;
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
			SWorkspaceSkip unread;
			unread.File = file;
			unread.Project = project.Name;
			if (!f.open(QIODevice::ReadOnly))
			{
				workspace.Errors << QString("'%1' cannot be read: %2").arg(pathInText(file), f.errorString());
				unread.Reason = QString("it cannot be read: %1").arg(f.errorString());
				workspace.Unread.push_back(unread);
				continue;
			}
			// a file larger than a list of folders is: not read at all
			if (f.size() > WorkspaceFileBytes)
			{
				SWorkspaceSkip s;
				s.File = file;
				s.Project = project.Name;
				s.Reason = QString("the file is larger than %1 bytes, more than a list of folders is: it is not read").arg(WorkspaceFileBytes);
				workspace.Skipped.push_back(s);
				unread.Reason = s.Reason;
				workspace.Unread.push_back(unread);
				continue;
			}
			QString error;
			if (!parseWorkspaceDirectories(f.read(WorkspaceFileBytes), project, workspace.Skipped, error))
			{
				workspace.Errors << QString("'%1', %2: reading stops there; the folders above it are listed").arg(pathInText(file), error);
				project.Incomplete = error;
			}
			// the workspace keeps its first WorkspaceEntries entries in all
			const size_t room = entries < (size_t)WorkspaceEntries ? (size_t)WorkspaceEntries - entries : 0;
			if (project.Entries.size() > room)
			{
				SWorkspaceSkip s;
				s.File = file;
				s.Project = project.Name;
				s.Line = project.Entries[room].Line;
				s.Reason = QString("the workspace holds more than %1 entries in all: the rest is not taken").arg(WorkspaceEntries);
				workspace.Skipped.push_back(s);
				project.Entries.resize(room);
			}
			entries += project.Entries.size();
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

void CWorkspaceFolders::setProject(const QString &root, const QString &graphics)
{
	m_Root = root;
	m_Graphics = QDir::cleanPath(graphics);
	reload();
}

void CWorkspaceFolders::reload()
{
	m_Read = false;
	m_Workspace = SWorkspace();
	m_Paths.reset();
	m_PathsError.clear();
	m_Resolved.clear();
	m_LookupListed = false;
	m_LookupFolders.clear();
	m_Exporting.clear();
}

bool CWorkspaceFolders::takeAppearedFolders()
{
	bool appeared = false;
	for (std::map<QString, SResolved>::const_iterator it = m_Resolved.begin(); it != m_Resolved.end() && !appeared; ++it)
		appeared = !it->second.Ok && QFileInfo(QDir(m_Graphics).filePath(it->first)).isDir();
	if (!appeared)
		return false;
	for (std::map<QString, SResolved>::iterator it = m_Resolved.begin(); it != m_Resolved.end();)
	{
		if (it->second.Ok)
			++it;
		else
			it = m_Resolved.erase(it);
	}
	if (m_Paths)
		m_Paths->clearCache();
	m_LookupListed = false;
	m_LookupFolders.clear();
	m_Exporting.clear();
	return true;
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

bool CWorkspaceFolders::usable()
{
	ensureRead();
	return m_Workspace.Exists && !m_Workspace.Projects.empty();
}

bool CWorkspaceFolders::exportsFolder(const SWorkspaceProject &project, const QString &folder)
{
	const QString key = folderKey(folder);
	for (const SWorkspaceEntry &entry : project.Entries)
	{
		if (!isMaxFileList(entry.List))
			continue;
		const SResolved &r = resolve(entry.Folder);
		if (r.Ok && folderKey(r.Absolute) == key)
			return true;
	}
	return false;
}

const QStringList &CWorkspaceFolders::lookupFolders()
{
	ensureRead();
	if (m_LookupListed)
		return m_LookupFolders;
	m_LookupListed = true;
	std::set<QString> named;
	for (const SWorkspaceProject &project : m_Workspace.Projects)
	{
		for (const SWorkspaceEntry &entry : project.Entries)
		{
			if (!isTextureList(entry.List))
				continue;
			// (one that is not on disk has no textures: the dialog marks it missing)
			const SResolved &r = resolve(entry.Folder);
			if (r.Ok && named.insert(folderKey(r.Absolute)).second)
				m_LookupFolders << r.Absolute;
		}
	}
	return m_LookupFolders;
}

QString CWorkspaceFolders::lookupProblem()
{
	if (usable())
		return QString();
	const QString rule("Textures are looked for by their names in the texture folders the projects of the build workspace list "
	                   "(MapSourceDirectories and the like of each directories.py)");
	if (m_Root.isEmpty())
		return QString("%1, and there is no build workspace: the editor was started on a graphics folder alone (--graphics). Start it with "
		               "--root instead, or without either: the build workspace of a project is <root>/leveldesign/workspace.")
		    .arg(rule);
	if (!m_Workspace.Exists)
		return QString("%1, and there is no build workspace: '%2' does not exist. Check out the leveldesign folder of the project there.").arg(rule, pathInText(m_Workspace.Folder));
	return QString("%1, and the build workspace '%2' holds no directories.py. Check out the leveldesign folder of the project there.").arg(rule, pathInText(m_Workspace.Folder));
}

QStringList CWorkspaceFolders::lookupUnknown()
{
	ensureRead();
	QStringList unknown;
	const QDir base(m_Workspace.Folder);
	for (const SWorkspaceSkip &skip : m_Workspace.Skipped)
	{
		// (an entry without a list is one of the bounds of the reader, whichever list it cut)
		bool textures = skip.List.isEmpty();
		for (int i = 0; i < WorkspaceListCount; ++i)
			textures = textures || (isTextureList((TWorkspaceList)i) && skip.List == QLatin1String(workspaceListName((TWorkspaceList)i)));
		if (textures)
			unknown << QString("%1:%2: %3: %4").arg(base.relativeFilePath(skip.File), QString::number(skip.Line), skip.Text.isEmpty() ? skip.List : skip.Text, skip.Reason);
	}
	return unknown + m_Workspace.Errors;
}

QString CWorkspaceFolders::lookupText()
{
	const int count = (int)lookupFolders().size();
	return count == 1 ? QString("the texture folder of the build workspace") : QString("the %1 texture folders of the build workspace").arg(count);
}

const QStringList &CWorkspaceFolders::exportingProjects(const QString &modelPath)
{
	ensureRead();
	const QString folder = modelPath.isEmpty() ? QString() : cleanFolder(QFileInfo(modelPath).absolutePath());
	std::map<QString, QStringList>::const_iterator known = m_Exporting.find(folder);
	if (known != m_Exporting.end())
		return known->second;
	QStringList &projects = m_Exporting[folder];
	for (const SWorkspaceProject &project : m_Workspace.Projects)
		if (!folder.isEmpty() && exportsFolder(project, folder))
			projects << project.Name;
	return projects;
}

QString CWorkspaceFolders::lookupAdvice(const QString &modelPath)
{
	const QStringList &projects = exportingProjects(modelPath);
	const QString list = QString::fromLatin1(workspaceListName(WorkspaceMap));
	return projects.size() == 1 ? QString("%1 of %2/directories.py").arg(list, projects[0]) : QString("%1 of a project's directories.py in the build workspace").arg(list);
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
	if (m_Root.isEmpty())
		result.Messages << "No build workspace, whose texture folders this list shows: the editor was started on a graphics folder alone "
		                   "(--graphics). Start it with --root instead, or without either, to list the folders of the build workspace "
		                   "(<root>/leveldesign/workspace).";
	else if (!m_Workspace.Exists)
		result.Messages << QString("No build workspace, whose texture folders this list shows: '%1' does not exist.").arg(pathInText(m_Workspace.Folder));
	else if (m_Workspace.Projects.empty())
		result.Messages << QString("The build workspace, whose texture folders this list shows, holds no directories.py: '%1'.").arg(pathInText(m_Workspace.Folder));
	for (const QString &error : m_Workspace.Errors)
		result.Messages << error;
	if (!m_Workspace.Skipped.empty())
	{
		result.Messages << QString("%1 %2 of the build workspace %3 not understood and left out: the editor reads the folder names of each "
		                           "directories.py, but runs none of its code.")
		                       .arg((int)m_Workspace.Skipped.size())
		                       .arg(m_Workspace.Skipped.size() == 1 ? QString("entry") : QString("entries"))
		                       .arg(m_Workspace.Skipped.size() == 1 ? QString("was") : QString("were"));
		const QDir base(m_Workspace.Folder);
		for (const SWorkspaceSkip &skip : m_Workspace.Skipped)
			result.Details << QString("%1:%2: %3: %4: %5").arg(base.relativeFilePath(skip.File), QString::number(skip.Line), skip.List, skip.Text, skip.Reason);
	}
	if (!m_PathsError.isEmpty())
		result.Messages << QString("The letter case of the folders cannot be checked: %1").arg(m_PathsError);

	std::set<QString> named;
	if (usable())
	{
		// the projects that export the model: they list its folder among their .max files
		std::vector<const SWorkspaceProject *> ordered;
		std::vector<bool> ofModel;
		for (int pass = 0; pass < 2; ++pass)
		{
			for (const SWorkspaceProject &project : m_Workspace.Projects)
			{
				bool textures = false;
				for (const SWorkspaceEntry &entry : project.Entries)
					textures = textures || isTextureList(entry.List);
				const bool model = !modelFolder.isEmpty() && exportsFolder(project, modelFolder);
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
				const QString source = QString("%1:%2, %3").arg(base.relativeFilePath(project.File), QString::number(entry.Line), QString::fromLatin1(workspaceListName(entry.List)));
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
