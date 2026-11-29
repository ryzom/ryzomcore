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

class CParser
{
public:
	CParser(const QString &text, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped)
	    : m_Text(text)
	    , m_Project(project)
	    , m_Skipped(skipped)
	{
	}

	void statement(TTokenIt begin, TTokenIt end, const QString &inside)
	{
		if (begin == end)
			return;
		int list = begin->Kind == TokenName ? listOf(begin->Text) : -1;
		if (list < 0)
		{
			// one of the lists as another target of the statement (a chained assignment, a tuple), deleted from, or
			// passed to a function, which may change it; a list only read (the value of another name) is not changed
			const bool deletion = begin->Kind == TokenName && begin->Text == QLatin1String("del");
			std::vector<bool> calls;
			for (TTokenIt it = begin; it != end; ++it)
			{
				if (isOp(*it, "(") || isOp(*it, "[") || isOp(*it, "{"))
				{
					const bool call = isOp(*it, "(") && it != begin && ((it - 1)->Kind == TokenName || isOp(*(it - 1), ")") || isOp(*(it - 1), "]"));
					calls.push_back(call);
					continue;
				}
				if (depthChange(*it) < 0 && !calls.empty())
				{
					calls.pop_back();
					continue;
				}
				if (it->Kind != TokenName || listOf(it->Text) < 0)
					continue;
				if (it + 1 != end && isAssignment(*(it + 1)))
				{
					skip(begin, end, it->Text, "not of the form NAME = [...] or NAME += [...]");
					return;
				}
				if (deletion)
				{
					skip(begin, end, it->Text, "a deletion from the list, which the reader does not follow");
					return;
				}
				if (std::find(calls.begin(), calls.end(), true) != calls.end())
				{
					skip(begin, end, it->Text, "the list is passed to a function, which may change it: the reader does not run it");
					return;
				}
			}
			return;
		}
		const QString name = begin->Text;
		if (!inside.isEmpty())
		{
			skip(begin, end, name, QString("inside a '%1' block: the reader does not run the code that decides it").arg(inside));
			return;
		}
		if (begin + 1 == end || !(isOp(*(begin + 1), "=") || isOp(*(begin + 1), "+=")))
		{
			skip(begin, end, name, "not an assignment with = or += (a method call, a subscript or another operator)");
			return;
		}
		// the list assigned anew drops what it held, unless the new value is made of it (NAME = NAME + [...])
		bool ofItself = false;
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin + 2, end, "+"))
			ofItself = ofItself || (term.second - term.first == 1 && term.first->Kind == TokenName && term.first->Text == name);
		if (isOp(*(begin + 1), "=") && !ofItself)
		{
			std::vector<SWorkspaceEntry> &entries = m_Project.Entries;
			entries.erase(std::remove_if(entries.begin(), entries.end(), [list](const SWorkspaceEntry &e) { return e.List == (TWorkspaceList)list; }), entries.end());
		}
		value((TWorkspaceList)list, name, begin + 2, end);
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
		SWorkspaceSkip s;
		s.File = m_Project.File;
		s.Project = m_Project.Name;
		s.Line = begin != end ? begin->Line : 0;
		s.List = list;
		s.Text = source(begin, end);
		s.Reason = reason;
		m_Skipped.push_back(s);
	}

	/// The names an expression uses.
	static QStringList namesIn(TTokenIt begin, TTokenIt end)
	{
		QStringList names;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (it->Kind == TokenName && !names.contains(it->Text))
				names << it->Text;
		}
		return names;
	}

	/// A string of literals only ("a", "a" "b", "a" + "b"); false with the reason otherwise.
	static bool literal(TTokenIt begin, TTokenIt end, QString &out, QString &reason)
	{
		out.clear();
		if (begin == end)
		{
			reason = "an empty entry";
			return false;
		}
		bool expectString = true;
		for (TTokenIt it = begin; it != end; ++it)
		{
			if (it->Kind == TokenString && it->Plain)
			{
				out += it->Text;
				expectString = false;
				continue;
			}
			if (isOp(*it, "+") && !expectString)
			{
				expectString = true;
				continue;
			}
			const QStringList names = namesIn(begin, end);
			if (!names.isEmpty())
				reason = QString("not a plain string literal: it uses %1, which the reader does not evaluate").arg(names.join(", "));
			else if (it->Kind == TokenString)
				reason = "a formatted or bytes string, not a plain string literal";
			else
				reason = "not a plain string literal";
			return false;
		}
		if (expectString)
		{
			reason = "not a plain string literal";
			return false;
		}
		return true;
	}

	void addFolder(TWorkspaceList list, const QString &name, TTokenIt begin, TTokenIt end, const QString &folder)
	{
		const QString cleaned = cleanFolder(folder);
		if (cleaned.isEmpty())
		{
			skip(begin, end, name, "an empty folder name");
			return;
		}
		SWorkspaceEntry entry;
		entry.Folder = cleaned;
		entry.List = list;
		entry.Line = begin->Line;
		m_Project.Entries.push_back(entry);
	}

	void element(TWorkspaceList list, const QString &name, TTokenIt begin, TTokenIt end)
	{
		if (list != WorkspaceMapPanoply)
		{
			QString folder, reason;
			if (literal(begin, end, folder, reason))
				addFolder(list, name, begin, end, folder);
			else
				skip(begin, end, name, reason);
			return;
		}
		// a panoply: a list of the two configuration files, the folder of the textures and the folder of the
		// masks, written as one list or as lists joined with +
		QStringList strings;
		for (const std::pair<TTokenIt, TTokenIt> &part : splitAt(begin, end, "+"))
		{
			if (!isListLiteral(part.first, part.second))
			{
				skip(begin, end, name, "a panoply entry is a list of string literals: the two configuration files, the folder of the textures and the folder of the masks");
				return;
			}
			for (const std::pair<TTokenIt, TTokenIt> &item : splitAt(part.first + 1, part.second - 1, ","))
			{
				if (item.first == item.second)
					continue;
				QString text, reason;
				if (!literal(item.first, item.second, text, reason))
				{
					skip(begin, end, name, reason);
					return;
				}
				strings << text;
			}
		}
		if (strings.size() < 3)
		{
			skip(begin, end, name, "a panoply entry has its folder of textures third, after the two configuration files: this one has fewer entries");
			return;
		}
		addFolder(list, name, begin, end, strings[2]);
	}

	void value(TWorkspaceList list, const QString &name, TTokenIt begin, TTokenIt end)
	{
		if (begin == end)
		{
			skip(begin - 1, end, name, "nothing is assigned");
			return;
		}
		for (const std::pair<TTokenIt, TTokenIt> &term : splitAt(begin, end, "+"))
		{
			if (term.first == term.second)
			{
				skip(begin, end, name, "not a list of string literals");
				continue;
			}
			if (!isListLiteral(term.first, term.second))
			{
				// the list itself (NAME = NAME + [...]): what it holds stays, the rest is added after it
				if (term.second - term.first == 1 && term.first->Kind == TokenName && term.first->Text == name)
					continue;
				if (term.second - term.first == 1 && term.first->Kind == TokenName)
					skip(term.first, term.second, name, QString("the list %1, which the reader does not follow").arg(term.first->Text));
				else if (term.second - term.first == 1 && term.first->Kind == TokenString)
					skip(term.first, term.second, name, "a string, not a list of them");
				else
					skip(term.first, term.second, name, "not a list of string literals");
				continue;
			}
			const std::vector<std::pair<TTokenIt, TTokenIt>> items = splitAt(term.first + 1, term.second - 1, ",");
			for (size_t i = 0; i < items.size(); ++i)
			{
				// a final comma leaves an empty last item
				if (items[i].first == items[i].second && (i + 1 == items.size()))
					continue;
				if (items[i].first == items[i].second)
				{
					skip(term.first, term.second, name, "an empty entry");
					continue;
				}
				element(list, name, items[i].first, items[i].second);
			}
		}
	}

	const QString &m_Text;
	SWorkspaceProject &m_Project;
	std::vector<SWorkspaceSkip> &m_Skipped;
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

	// the logical lines, and the blocks (for, if...) they are in by their indentation
	std::vector<std::pair<int, QString>> blocks;
	TTokenIt lineBegin = tokens.begin();
	for (TTokenIt it = tokens.begin(); it != tokens.end(); ++it)
	{
		if (it->Kind != TokenNewline)
			continue;
		const TTokenIt lineEnd = it;
		if (lineBegin != lineEnd)
		{
			const int indent = lineBegin->Indent < 0 ? 0 : lineBegin->Indent;
			while (!blocks.empty() && blocks.back().first >= indent)
				blocks.pop_back();
			QString inside = blocks.empty() ? QString() : blocks.back().second;
			TTokenIt first = lineBegin;
			if (lineBegin->Kind == TokenName && isBlockKeyword(lineBegin->Text))
			{
				// the header of a block: what follows its colon on the line is in the block, as the lines under it
				const QString keyword = lineBegin->Text;
				blocks.push_back(std::make_pair(indent, keyword));
				int depth = 0;
				first = lineEnd;
				for (TTokenIt t = lineBegin; t != lineEnd; ++t)
				{
					if (depth == 0 && isOp(*t, ":"))
					{
						first = t + 1;
						break;
					}
					depth += depthChange(*t);
				}
				inside = keyword;
			}
			for (const std::pair<TTokenIt, TTokenIt> &statement : splitAt(first, lineEnd, ";"))
				parser.statement(statement.first, statement.second, inside);
		}
		lineBegin = it + 1;
	}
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
		result.Messages << QString("%1 %2 of the build workspace %3 not understood and left out: the reader takes plain string literals only.")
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
