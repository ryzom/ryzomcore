/**
 * \file panoply.cpp
 * \brief The panoply of the build workspace (the color variants of the character textures), as the map process
 * makes them with panoply_maker.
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

#include "doc/panoply.h"

#include "doc/workspace.h"
#include "nel_panoply/panoply_variant.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>
#include <nel/pipeline/asset_paths.h>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <climits>
#include <cstring>
#include <set>

namespace NLMTLDOC {

namespace {

// ---------------------------------------------------------------------------------------------
// The tokens of CConfigFile's lexer (cf_lexical.lpp)

enum TCfgToken
{
	TokPlus,
	TokMinus,
	TokMult,
	TokDivide,
	TokRParen,
	TokLParen,
	TokAssign,
	TokAddAssign,
	TokSemicolon,
	TokRBrace,
	TokLBrace,
	TokComma,
	TokFileline,
	TokString,
	TokVariable,
	TokInt,
	TokReal
};

struct SCfgToken
{
	TCfgToken Kind = TokSemicolon;
	QByteArray Text;
	/// The file it is in (index of the files) and its line there, from 1.
	int File = 0;
	int Line = 1;
	int Int = 0;
	double Real = 0.0;
	/// A literal the reader does not take (too long, too large): why.
	QString Problem;
};

bool isDigit(char c)
{
	return c >= '0' && c <= '9';
}

bool isHexDigit(char c)
{
	return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isNameStart(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

int digitsAt(const QByteArray &s, int i)
{
	int n = 0;
	while (i + n < s.size() && isDigit(s[i + n]))
		++n;
	return n;
}

const char *tokenName(TCfgToken kind)
{
	switch (kind)
	{
	case TokPlus: return "+";
	case TokMinus: return "-";
	case TokMult: return "*";
	case TokDivide: return "/";
	case TokRParen: return ")";
	case TokLParen: return "(";
	case TokAssign: return "=";
	case TokAddAssign: return "+=";
	case TokSemicolon: return ";";
	case TokRBrace: return "}";
	case TokLBrace: return "{";
	case TokComma: return ",";
	case TokFileline: return "#fileline";
	case TokString: return "a string";
	case TokVariable: return "a name";
	case TokInt: return "a number";
	case TokReal: return "a number";
	}
	return "";
}

/// The joined text of the files and where each of its bytes comes from.
struct SCfgText
{
	QByteArray Text;
	/// Per byte of Text, its offset in the joined files.
	std::vector<int> Source;
	/// The offset of each file in the joined files, and the line ends before each offset there.
	std::vector<int> Begins;
	std::vector<int> LineEnds;

	void append(const QByteArray &bytes, int source)
	{
		Text += bytes;
		Source.insert(Source.end(), (size_t)bytes.size(), source);
	}
	/// The file and line (from 1) of an offset in the joined files.
	void whereSource(int at, int &file, int &line) const
	{
		file = (int)(std::upper_bound(Begins.begin(), Begins.end(), at) - Begins.begin()) - 1;
		if (file < 0)
			file = 0;
		line = LineEnds[at] - LineEnds[Begins[file]] + 1;
	}
	/// The file and line of a byte of Text.
	void where(int i, int &file, int &line) const
	{
		whereSource(i < (int)Source.size() ? Source[i] : (Source.empty() ? 0 : Source.back()), file, line);
	}
};

/// Python's text mode, which the map process reads the files with: "\r\n" and a lone "\r" end a line (the joined
/// configuration is written with the line ends of the system, whose "\r" NeL's lexer skips).
QByteArray universalNewlines(const QByteArray &text)
{
	QByteArray result;
	result.reserve(text.size());
	for (int i = 0; i < text.size(); ++i)
	{
		if (text[i] != '\r')
			result += text[i];
		else if (i + 1 >= text.size() || text[i + 1] != '\n')
			result += '\n';
	}
	return result;
}

bool startsWith(const QByteArray &s, int i, const char *token)
{
	const int length = (int)strlen(token);
	return i >= 0 && i + length <= s.size() && memcmp(s.constData() + i, token, length) == 0;
}

/// A part of the text without a copy: the text outlives the tokens.
QByteArray slice(const QByteArray &s, int i, int length)
{
	return QByteArray::fromRawData(s.constData() + i, length);
}

/**
 * The preprocessor of NeL's text files (CI18N::readTextFile, which CConfigFile reads with preprocess on) over the
 * joined text: a "#fileline" line first; a line whose first character after spaces and tabs is # is a command, which
 * is taken out (with a "#fileline" line in its place, as CI18N writes it): #define and #ifdef, #ifndef, #endif as CI18N
 * follows them, the lines of a false branch left out; any other text after the # is no command and the line is taken
 * out all the same. #include and #optional read other files, which the editor does not: false with the reason.
 */
bool preprocess(const QByteArray &in, const std::vector<SPanoplyConfigFile> &files, SCfgText &out, QString &error)
{
	static const QByteArray s_FileLine = "#fileline \"\" 1\n";
	out.append(s_FileLine, 0);
	std::vector<bool> ifStack;
	std::set<QByteArray> defines;
	const auto blanks = [&in](int k) {
		while (k < in.size() && (in[k] == ' ' || in[k] == '\t'))
			++k;
		return k;
	};
	const auto label = [&in](int k, QByteArray &name) {
		name.clear();
		while (k < in.size() && (isNameStart(in[k]) || isDigit(in[k]) || in[k] == '@'))
			name += in[k++];
		return !name.isEmpty();
	};
	int i = 0;
	while (i < in.size())
	{
		const int start = i;
		int end = in.indexOf('\n', start);
		const int next = end < 0 ? (int)in.size() : end + 1;
		const int first = blanks(start);
		const bool active = ifStack.empty() || ifStack.back();
		if (first < in.size() && in[first] == '#')
		{
			const int command = blanks(first + 1);
			QByteArray name;
			if (startsWith(in, command, "include") || startsWith(in, command, "optional"))
			{
				if (active)
				{
					int file = 0, line = 0;
					out.whereSource(start, file, line);
					error = QString("%1 line %2: #%3 reads another file, which the editor does not follow")
					            .arg(file < (int)files.size() ? files[file].Name : QString())
					            .arg(line)
					            .arg(QString::fromLatin1(startsWith(in, command, "include") ? "include" : "optional"));
					return false;
				}
			}
			else if (startsWith(in, command, "define"))
			{
				if (active)
				{
					if (label(blanks(command + 6), name))
						defines.insert(name);
					out.append(s_FileLine, start);
				}
			}
			else if (startsWith(in, command, "ifdef") || startsWith(in, command, "ifndef"))
			{
				const bool negated = startsWith(in, command, "ifndef");
				if (active)
				{
					if (label(blanks(command + (negated ? 6 : 5)), name))
						ifStack.push_back((defines.count(name) > 0) != negated);
					out.append(s_FileLine, start);
				}
				else
					ifStack.push_back(false);
			}
			else if (startsWith(in, command, "endif"))
			{
				bool previous = false;
				if (!ifStack.empty())
				{
					previous = ifStack.back();
					ifStack.pop_back();
				}
				if (!previous && (ifStack.empty() || ifStack.back()))
					out.append(s_FileLine, start);
			}
			else
			{
				// no command: the line goes, a #fileline in its place (in a false branch too, as CI18N does)
				out.append(s_FileLine, start);
			}
		}
		else if (active)
		{
			const size_t from = out.Source.size();
			out.Text.append(in.constData() + start, next - start);
			out.Source.resize(from + (size_t)(next - start));
			for (int k = 0; k < next - start; ++k)
				out.Source[from + k] = start + k;
		}
		i = next;
	}
	return true;
}

/**
 * The tokens of the preprocessed text, as CConfigFile's flex lexer makes them: the longest match at each place, spaces,
 * tabs and line ends between them, a // comment to the end of its line, the text between / * and * / dropped (a
 * string or a // comment in it hides a * / in it, as for the lexer), and any other character skipped (the lexer
 * echoes it), carriage returns among them.
 */
void tokenize(const SCfgText &text, std::vector<SCfgToken> &tokens)
{
	const QByteArray &s = text.Text;
	bool ignore = false;
	int i = 0;
	while (i < s.size())
	{
		const char c = s[i];
		const char next = i + 1 < s.size() ? s[i + 1] : '\0';
		SCfgToken token;
		text.where(i, token.File, token.Line);
		int length = 0;
		if (c == '\n')
		{
			++i;
			continue;
		}
		if (c == ' ' || c == '\t')
		{
			++i;
			continue;
		}
		if (c == '/' && next == '/')
		{
			// comment(): to the end of the line, the line end with it
			i += 2;
			while (i < s.size() && s[i] != '\n')
				++i;
			if (i < s.size())
				++i;
			continue;
		}
		if (c == '/' && next == '*')
		{
			ignore = true;
			i += 2;
			continue;
		}
		if (c == '*' && next == '/')
		{
			ignore = false;
			i += 2;
			continue;
		}
		if (c == '+' && next == '=')
		{
			token.Kind = TokAddAssign;
			length = 2;
		}
		else if (c == '#' && startsWith(s, i, "#fileline"))
		{
			token.Kind = TokFileline;
			length = 9;
		}
		else if (c == '+' || c == '-' || c == '*' || c == '/' || c == ')' || c == '(' || c == '=' || c == ';' || c == '}' || c == '{' || c == ',')
		{
			static const char *s_Chars = "+-*/)(=;}{,";
			static const TCfgToken s_Kinds[] = { TokPlus, TokMinus, TokMult, TokDivide, TokRParen, TokLParen, TokAssign, TokSemicolon, TokRBrace, TokLBrace, TokComma };
			token.Kind = s_Kinds[strchr(s_Chars, c) - s_Chars];
			length = 1;
		}
		else if (c == '"')
		{
			int end = i + 1;
			while (end < s.size() && s[end] != '"' && s[end] != '\n')
				++end;
			if (end >= s.size() || s[end] != '"')
			{
				// no closing quote on the line: the quote is no token
				++i;
				continue;
			}
			token.Kind = TokString;
			token.Text = slice(s, i + 1, end - i - 1);
			if (token.Text.size() > PanoplyStringChars)
				token.Problem = QString("a string longer than %1 characters").arg(PanoplyStringChars);
			length = end - i + 1;
		}
		else if (isNameStart(c))
		{
			int end = i + 1;
			while (end < s.size() && (isNameStart(s[end]) || isDigit(s[end])))
				++end;
			token.Kind = TokVariable;
			token.Text = slice(s, i, end - i);
			if (token.Text.size() > PanoplyStringChars)
				token.Problem = QString("a name longer than %1 characters").arg(PanoplyStringChars);
			length = end - i;
		}
		else if (isDigit(c) || (c == '.' && isDigit(next)))
		{
			// real: digits '.' [exponent] or digits* '.' digits+ [exponent]; int: digits; hex: 0x hexdigits
			const int intDigits = digitsAt(s, i);
			int hexLength = 0;
			if (c == '0' && next == 'x')
			{
				int h = i + 2;
				while (h < s.size() && isHexDigit(s[h]))
					++h;
				if (h > i + 2)
					hexLength = h - i;
			}
			int realLength = 0;
			int fraction = 0;
			int exponentStart = 0, exponentLength = 0;
			if (i + intDigits < s.size() && s[i + intDigits] == '.')
			{
				fraction = digitsAt(s, i + intDigits + 1);
				if (intDigits > 0 || fraction > 0)
				{
					realLength = intDigits + 1 + fraction;
					const int e = i + realLength;
					if (e < s.size() && (s[e] == 'e' || s[e] == 'E'))
					{
						int k = e + 1;
						if (k < s.size() && (s[k] == '+' || s[k] == '-'))
							++k;
						const int digits = digitsAt(s, k);
						if (digits > 0)
						{
							exponentStart = e + 1;
							exponentLength = k + digits - exponentStart;
							realLength = k + digits - i;
						}
					}
				}
			}
			if (realLength > 0 && realLength >= intDigits && realLength >= hexLength)
			{
				token.Kind = TokReal;
				token.Text = slice(s, i, realLength);
				// the same value as atof, whatever the locale of the process
				QByteArray normal = (intDigits > 0 ? s.mid(i, intDigits) : QByteArray("0")) + "." + (fraction > 0 ? s.mid(i + intDigits + 1, fraction) : QByteArray("0"));
				if (exponentLength > 0)
					normal += "e" + s.mid(exponentStart, exponentLength);
				bool ok = false;
				token.Real = normal.toDouble(&ok);
				if (!ok)
					token.Problem = QString("the number %1, which the editor does not read").arg(QString::fromLatin1(token.Text));
				length = realLength;
			}
			else if (hexLength > intDigits)
			{
				token.Kind = TokInt;
				token.Text = slice(s, i, hexLength);
				if (hexLength - 2 > 8)
					token.Problem = QString("the number %1, larger than the configuration files hold").arg(QString::fromLatin1(token.Text));
				else
					token.Int = (int)token.Text.mid(2).toUInt(nullptr, 16);
				length = hexLength;
			}
			else
			{
				token.Kind = TokInt;
				token.Text = slice(s, i, intDigits);
				// atoi of the digits, refused past what an int holds
				bool ok = intDigits <= 10;
				qlonglong value = 0;
				for (int k = 0; k < intDigits && ok; ++k)
					value = value * 10 + (s[i + k] - '0');
				if (!ok || value > INT_MAX)
					token.Problem = QString("the number %1, larger than the configuration files hold").arg(QString::fromLatin1(token.Text));
				else
					token.Int = (int)value;
				length = intDigits;
			}
		}
		else
		{
			// no rule of the lexer: it echoes the character and goes on
			++i;
			continue;
		}
		i += length;
		if (!ignore)
			tokens.push_back(token);
	}
}

// ---------------------------------------------------------------------------------------------
// The values, as CConfigFile::CVar holds them

struct SCfgValue
{
	enum TType
	{
		TypeUnknown,
		TypeInt,
		TypeReal,
		TypeString
	};
	TType Type = TypeUnknown;
	std::vector<int> Ints;
	std::vector<double> Reals;
	std::vector<std::string> Strings;
	/// false: an expression the reader does not calculate, or a value it does not take (Reason).
	bool Followed = true;
	QString Reason;

	int size() const
	{
		switch (Type)
		{
		case TypeInt: return (int)Ints.size();
		case TypeReal: return (int)Reals.size();
		case TypeString: return (int)Strings.size();
		default: return 0;
		}
	}
	void notFollowed(const QString &why)
	{
		if (Followed)
		{
			Followed = false;
			Reason = why;
		}
	}
};

/// A scalar of an expression.
struct SCfgScalar
{
	SCfgValue::TType Type = SCfgValue::TypeUnknown;
	int Int = 0;
	double Real = 0.0;
	std::string String;
	bool Followed = true;
	QString Reason;

	void notFollowed(const QString &why)
	{
		if (Followed)
		{
			Followed = false;
			Reason = why;
		}
	}
};

/// cf_setVar: the first element gives a list its type; a number of the other kind is converted as CConfigFile
/// converts it, a string among numbers or a number with a fraction among strings is not taken.
void addElement(SCfgValue &value, const SCfgScalar &element, const QString &where)
{
	if (!element.Followed)
	{
		value.notFollowed(element.Reason);
		return;
	}
	if (value.Type == SCfgValue::TypeUnknown)
		value.Type = element.Type;
	switch (value.Type)
	{
	case SCfgValue::TypeInt:
		if (element.Type == SCfgValue::TypeInt)
			value.Ints.push_back(element.Int);
		else if (element.Type == SCfgValue::TypeReal && element.Real > (double)INT_MIN - 1.0 && element.Real < (double)INT_MAX + 1.0)
			value.Ints.push_back((int)element.Real);
		else
			value.notFollowed(QString("%1: a list of whole numbers holds %2").arg(where, element.Type == SCfgValue::TypeString ? QString("a string") : QString("a number too large for it")));
		break;
	case SCfgValue::TypeReal:
		if (element.Type == SCfgValue::TypeReal)
			value.Reals.push_back(element.Real);
		else if (element.Type == SCfgValue::TypeInt)
			value.Reals.push_back((double)element.Int);
		else
			value.notFollowed(QString("%1: a list of numbers holds a string").arg(where));
		break;
	case SCfgValue::TypeString:
		if (element.Type == SCfgValue::TypeString)
			value.Strings.push_back(element.String);
		else if (element.Type == SCfgValue::TypeInt)
			value.Strings.push_back(NLMISC::toString(element.Int));
		else
			value.notFollowed(QString("%1: a list of strings holds a number with a fraction").arg(where));
		break;
	default:
		break;
	}
}

class CCfgParser
{
public:
	CCfgParser(const std::vector<SCfgToken> &tokens, const std::vector<SPanoplyConfigFile> &files)
	    : m_Tokens(tokens)
	    , m_Files(files)
	{
	}

	/// The variables of the files; false with the reason (the reader cannot go on).
	bool parse(std::map<std::string, SCfgValue> &vars, QString &error)
	{
		while (m_Pos < m_Tokens.size())
		{
			const SCfgToken &first = m_Tokens[m_Pos];
			if (first.Kind == TokFileline)
			{
				// #fileline "file" line: what the messages of CConfigFile name; nothing is assigned
				if (m_Pos + 2 >= m_Tokens.size() || m_Tokens[m_Pos + 1].Kind != TokString || m_Tokens[m_Pos + 2].Kind != TokInt)
					return fail(first, "the word #fileline, which the build takes for a line mark of its own", error);
				m_Pos += 3;
				continue;
			}
			if (first.Kind != TokVariable)
				return fail(first, QString("%1 where an assignment starts").arg(describe(first)), error);
			if (m_Pos + 1 >= m_Tokens.size() || (m_Tokens[m_Pos + 1].Kind != TokAssign && m_Tokens[m_Pos + 1].Kind != TokAddAssign))
				return fail(m_Pos + 1 < m_Tokens.size() ? m_Tokens[m_Pos + 1] : first, QString("the name %1 is not followed by = or +=").arg(QString::fromLatin1(first.Text)), error);
			const bool append = m_Tokens[m_Pos + 1].Kind == TokAddAssign;
			m_Pos += 2;
			SCfgValue value;
			if (!expression(value, 1, error))
				return false;
			if (m_Pos >= m_Tokens.size() || m_Tokens[m_Pos].Kind != TokSemicolon)
				return fail(m_Pos < m_Tokens.size() ? m_Tokens[m_Pos] : first, QString("the value of %1 does not end with ;").arg(QString::fromLatin1(first.Text)), error);
			++m_Pos;
			const std::string name(first.Text.constData(), first.Text.size());
			std::map<std::string, SCfgValue>::iterator existing = vars.find(name);
			if (existing == vars.end())
			{
				if ((int)vars.size() >= PanoplyVariables)
					return fail(first, QString("more than %1 variables: the editor stops reading the file here").arg(PanoplyVariables), error);
				vars[name] = value;
			}
			else if (!append)
			{
				// the last assignment of a name is its value
				existing->second = value;
			}
			else if (!existing->second.Followed)
			{
			}
			else if (!value.Followed)
			{
				existing->second.notFollowed(value.Reason);
			}
			else if (existing->second.Type == value.Type)
			{
				// CVar::add: the values after those of the file
				SCfgValue &into = existing->second;
				into.Ints.insert(into.Ints.end(), value.Ints.begin(), value.Ints.end());
				into.Reals.insert(into.Reals.end(), value.Reals.begin(), value.Reals.end());
				into.Strings.insert(into.Strings.end(), value.Strings.begin(), value.Strings.end());
				if (into.size() > PanoplyListEntries)
					return fail(first, QString("%1 holds more than %2 entries: the editor stops reading the file here").arg(QString::fromLatin1(first.Text)).arg(PanoplyListEntries), error);
			}
			// += of a value of another type changes nothing (CVar::add)
		}
		return true;
	}

private:
	QString where(const SCfgToken &token) const
	{
		const QString file = token.File < (int)m_Files.size() ? m_Files[token.File].Name : QString();
		return QString("%1 line %2").arg(file).arg(token.Line);
	}

	QString describe(const SCfgToken &token) const
	{
		// what NeL's preprocessor leaves of a line that starts with #
		if (token.Kind == TokFileline)
			return "a line that starts with #";
		if (token.Kind == TokVariable || token.Kind == TokInt || token.Kind == TokReal)
			return QString("'%1'").arg(QString::fromUtf8(token.Text.left(40)));
		if (token.Kind == TokString)
			return QString("the string \"%1\"").arg(QString::fromUtf8(token.Text.left(40)));
		return QString("'%1'").arg(QString::fromLatin1(tokenName(token.Kind)));
	}

	bool fail(const SCfgToken &token, const QString &what, QString &error)
	{
		error = QString("%1: %2").arg(where(token), what);
		return false;
	}

	bool atEnd(const SCfgToken &last, QString &error)
	{
		if (m_Pos < m_Tokens.size())
			return false;
		fail(last, "the file ends inside a value", error);
		return true;
	}

	/// expression: a list { ... } or a scalar expression.
	bool expression(SCfgValue &value, int depth, QString &error)
	{
		const SCfgToken &start = m_Tokens[m_Pos - 1];
		if (atEnd(start, error))
			return false;
		if (m_Tokens[m_Pos].Kind != TokLBrace)
		{
			SCfgScalar scalar;
			if (!expr2(scalar, depth, error))
				return false;
			addElement(value, scalar, where(start));
			return true;
		}
		const SCfgToken &brace = m_Tokens[m_Pos];
		++m_Pos;
		if (atEnd(brace, error))
			return false;
		if (m_Tokens[m_Pos].Kind == TokRBrace)
		{
			++m_Pos;
			return true;
		}
		int count = 0;
		for (;;)
		{
			if (atEnd(brace, error))
				return false;
			if (m_Tokens[m_Pos].Kind == TokLBrace)
				return fail(m_Tokens[m_Pos], "a list inside a list", error);
			SCfgScalar element;
			const SCfgToken &at = m_Tokens[m_Pos];
			if (!expr2(element, depth, error))
				return false;
			if (++count > PanoplyListEntries)
				return fail(at, QString("a list of more than %1 entries: the editor stops reading the file here").arg(PanoplyListEntries), error);
			addElement(value, element, where(at));
			if (atEnd(at, error))
				return false;
			const TCfgToken kind = m_Tokens[m_Pos].Kind;
			if (kind == TokRBrace)
			{
				++m_Pos;
				return true;
			}
			if (kind != TokComma)
				return fail(m_Tokens[m_Pos], QString("%1 in a list, where a , or } goes").arg(describe(m_Tokens[m_Pos])), error);
			++m_Pos;
			if (m_Pos < m_Tokens.size() && m_Tokens[m_Pos].Kind == TokRBrace)
			{
				++m_Pos;
				return true;
			}
		}
	}

	bool expr2(SCfgScalar &scalar, int depth, QString &error)
	{
		if (!expr3(scalar, depth, error))
			return false;
		while (m_Pos < m_Tokens.size() && (m_Tokens[m_Pos].Kind == TokPlus || m_Tokens[m_Pos].Kind == TokMinus))
		{
			scalar.notFollowed(QString("%1: an expression with %2, which the editor does not calculate").arg(where(m_Tokens[m_Pos]), QString::fromLatin1(tokenName(m_Tokens[m_Pos].Kind))));
			++m_Pos;
			SCfgScalar right;
			if (!expr3(right, depth, error))
				return false;
		}
		return true;
	}

	bool expr3(SCfgScalar &scalar, int depth, QString &error)
	{
		if (!expr4(scalar, depth, error))
			return false;
		while (m_Pos < m_Tokens.size() && (m_Tokens[m_Pos].Kind == TokMult || m_Tokens[m_Pos].Kind == TokDivide))
		{
			scalar.notFollowed(QString("%1: an expression with %2, which the editor does not calculate").arg(where(m_Tokens[m_Pos]), QString::fromLatin1(tokenName(m_Tokens[m_Pos].Kind))));
			++m_Pos;
			SCfgScalar right;
			if (!expr4(right, depth, error))
				return false;
		}
		return true;
	}

	bool expr4(SCfgScalar &scalar, int depth, QString &error)
	{
		const SCfgToken &before = m_Tokens[m_Pos - 1];
		if (atEnd(before, error))
			return false;
		const SCfgToken &token = m_Tokens[m_Pos];
		if (depth > PanoplyNesting)
			return fail(token, QString("a value nested more than %1 deep: the editor stops reading the file here").arg(PanoplyNesting), error);
		switch (token.Kind)
		{
		case TokPlus:
			++m_Pos;
			return expr4(scalar, depth + 1, error);
		case TokMinus:
			++m_Pos;
			if (!expr4(scalar, depth + 1, error))
				return false;
			if (scalar.Type == SCfgValue::TypeInt && scalar.Int != INT_MIN)
				scalar.Int = -scalar.Int;
			else if (scalar.Type == SCfgValue::TypeReal)
				scalar.Real = -scalar.Real;
			else
				scalar.notFollowed(QString("%1: a minus sign before %2").arg(where(token), scalar.Type == SCfgValue::TypeString ? QString("a string") : QString("this number")));
			return true;
		case TokLParen: {
			++m_Pos;
			SCfgValue inner;
			if (!expression(inner, depth + 1, error))
				return false;
			if (m_Pos >= m_Tokens.size() || m_Tokens[m_Pos].Kind != TokRParen)
				return fail(m_Pos < m_Tokens.size() ? m_Tokens[m_Pos] : token, "a parenthesis that does not close", error);
			++m_Pos;
			scalar.notFollowed(QString("%1: an expression in parentheses, which the editor does not calculate").arg(where(token)));
			return true;
		}
		case TokInt:
		case TokReal:
		case TokString:
			++m_Pos;
			if (!token.Problem.isEmpty())
			{
				scalar.notFollowed(QString("%1: %2").arg(where(token), token.Problem));
				return true;
			}
			scalar.Type = token.Kind == TokInt ? SCfgValue::TypeInt : token.Kind == TokReal ? SCfgValue::TypeReal
			                                                                                : SCfgValue::TypeString;
			scalar.Int = token.Int;
			scalar.Real = token.Real;
			scalar.String = std::string(token.Text.constData(), token.Text.size());
			return true;
		case TokVariable:
			++m_Pos;
			scalar.notFollowed(QString("%1: the value of the variable %2, which the editor does not follow").arg(where(token), QString::fromLatin1(token.Text.left(60))));
			return true;
		default:
			return fail(token, QString("%1 where a value goes").arg(describe(token)), error);
		}
	}

	const std::vector<SCfgToken> &m_Tokens;
	const std::vector<SPanoplyConfigFile> &m_Files;
	size_t m_Pos = 0;
};

/// A character that cannot be in a file name made of it.
bool hasPathCharacter(const std::string &text)
{
	return text.find_first_of("/\\:*?\"<>|") != std::string::npos;
}

typedef std::map<std::string, SCfgValue> TCfgVars;

/// The strings of a variable, as CVar::asString gives them; false with the reason.
bool stringsOf(const TCfgVars &vars, const std::string &name, std::vector<std::string> &out, QString &error)
{
	TCfgVars::const_iterator it = vars.find(name);
	if (it == vars.end())
	{
		error = QString("the configuration does not set %1, which the build's panoply needs").arg(QString::fromStdString(name));
		return false;
	}
	if (!it->second.Followed)
	{
		error = QString("%1 is not understood: %2").arg(QString::fromStdString(name), it->second.Reason);
		return false;
	}
	if (it->second.Type == SCfgValue::TypeReal)
	{
		error = QString("%1 holds numbers with a fraction where the build takes names").arg(QString::fromStdString(name));
		return false;
	}
	out.clear();
	if (it->second.Type == SCfgValue::TypeString)
		out = it->second.Strings;
	else
		for (int v : it->second.Ints)
			out.push_back(NLMISC::toString(v));
	return true;
}

/// The numbers of a variable, as CVar::asFloat gives them; false with the reason.
bool numbersOf(const TCfgVars &vars, const std::string &name, std::vector<float> &out, QString &error)
{
	TCfgVars::const_iterator it = vars.find(name);
	if (it == vars.end())
	{
		error = QString("the configuration does not set %1, which the build's panoply needs").arg(QString::fromStdString(name));
		return false;
	}
	if (!it->second.Followed)
	{
		error = QString("%1 is not understood: %2").arg(QString::fromStdString(name), it->second.Reason);
		return false;
	}
	if (it->second.Type == SCfgValue::TypeString)
	{
		error = QString("%1 holds strings where the build takes numbers").arg(QString::fromStdString(name));
		return false;
	}
	out.clear();
	for (int v : it->second.Ints)
		out.push_back((float)(double)v);
	for (double v : it->second.Reals)
		out.push_back((float)v);
	return true;
}

/// A folder as directories.py writes it, '/' separators, no final '/'.
QString cleanWritten(const QString &folder)
{
	QString clean = QDir::cleanPath(QDir::fromNativeSeparators(folder.trimmed()));
	while (clean.endsWith('/'))
		clean.chop(1);
	return clean;
}

QString cleanAbsolute(const QString &path)
{
	QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
	while (clean.size() > 1 && clean.endsWith('/') && !clean.endsWith(":/"))
		clean.chop(1);
	return clean;
}

void findMasks(const std::shared_ptr<const SPanoplyEntry> &taken, const std::string &fileName, CPanoplyListings &listings, STexturePanoply &result);

Qt::CaseSensitivity fileCase()
{
#ifdef Q_OS_WIN
	return Qt::CaseInsensitive;
#else
	return Qt::CaseSensitive;
#endif
}

bool readBounded(const QString &path, qint64 limit, QByteArray &bytes, QString &error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		error = QString("'%1' cannot be read: %2").arg(path, file.errorString());
		return false;
	}
	if (file.size() > limit)
	{
		error = QString("'%1' is larger than %2 bytes: it is not read").arg(path).arg(limit);
		return false;
	}
	bytes = file.read(limit + 1);
	if (bytes.size() > limit)
	{
		error = QString("'%1' is larger than %2 bytes: it is not read").arg(path).arg(limit);
		return false;
	}
	return true;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The configuration

int SPanoplyConfig::maskIndex(const std::string &extension) const
{
	for (size_t i = 0; i < Masks.size(); ++i)
	{
		if (Masks[i].MaskExt == extension)
			return (int)i;
	}
	return -1;
}

bool parsePanoplyConfig(const std::vector<SPanoplyConfigFile> &files, SPanoplyConfig &config, QString &error)
{
	config = SPanoplyConfig();
	// the text of the files one after the other, as the map process writes them into one configuration
	QByteArray joined;
	SCfgText text;
	for (const SPanoplyConfigFile &file : files)
	{
		if (file.Text.size() > PanoplyFileBytes)
		{
			error = QString("%1 is larger than %2 bytes, more than a panoply configuration is: it is not read").arg(file.Name).arg(PanoplyFileBytes);
			return false;
		}
		text.Begins.push_back(joined.size());
		joined += universalNewlines(file.Text);
	}
	if (text.Begins.empty())
		text.Begins.push_back(0);
	text.LineEnds.assign(joined.size() + 1, 0);
	for (int k = 0; k < joined.size(); ++k)
		text.LineEnds[k + 1] = text.LineEnds[k] + (joined[k] == '\n' ? 1 : 0);
	// CConfigFile reads it through the preprocessor of NeL's text files
	if (!preprocess(joined, files, text, error))
		return false;
	std::vector<SCfgToken> tokens;
	tokenize(text, tokens);
	TCfgVars vars;
	CCfgParser parser(tokens, files);
	if (!parser.parse(vars, error))
		return false;

	// what the map process writes before the files: a file that sets it takes another folder, or reads another file
	static const char *s_Header[] = { "input_path", "additionnal_paths", "RootConfigFilename" };
	for (const char *name : s_Header)
	{
		if (vars.find(name) != vars.end())
		{
			error = QString("the configuration sets %1, which takes the panoply to %2: the editor follows the folders of directories.py only")
			            .arg(QString::fromLatin1(name), QString::fromLatin1(strcmp(name, "RootConfigFilename") == 0 ? "another configuration file" : "another folder"));
			return false;
		}
	}

	// BuildMasksFromConfigFile
	std::vector<std::string> extensions;
	if (!stringsOf(vars, "mask_extensions", extensions, error))
		return false;
	if ((int)extensions.size() > PanoplyMasks)
	{
		error = QString("mask_extensions names more than %1 masks, more than the editor reads").arg(PanoplyMasks);
		return false;
	}
	SPanoplyConfig result;
	for (const std::string &extension : extensions)
	{
		if (extension.empty() || hasPathCharacter(extension))
		{
			error = QString("mask_extensions holds '%1', which is no part of a file name").arg(QString::fromStdString(extension));
			return false;
		}
		if (result.maskIndex(extension) >= 0)
		{
			error = QString("mask_extensions names %1 twice: each mask is named once").arg(QString::fromStdString(extension));
			return false;
		}
		std::vector<float> luminosities, contrasts, hues, lightness, saturations;
		std::vector<std::string> ids;
		if (!numbersOf(vars, extension + "_luminosities", luminosities, error) || !numbersOf(vars, extension + "_constrasts", contrasts, error)
		    || !numbersOf(vars, extension + "_hues", hues, error) || !numbersOf(vars, extension + "_lightness", lightness, error)
		    || !numbersOf(vars, extension + "_saturations", saturations, error) || !stringsOf(vars, extension + "_color_id", ids, error))
			return false;
		if (luminosities.size() != contrasts.size() || luminosities.size() != hues.size() || luminosities.size() != lightness.size()
		    || luminosities.size() != saturations.size() || luminosities.size() != ids.size())
		{
			error = QString("the colors of the mask %1 do not have the same number of entries in _luminosities, _constrasts, _hues, _lightness, _saturations and "
			                "_color_id (the build stops on it)")
			            .arg(QString::fromStdString(extension));
			return false;
		}
		NLPANOPLY::CColorMask mask;
		mask.MaskExt = extension;
		mask.CMs.resize(luminosities.size());
		for (size_t l = 0; l < luminosities.size(); ++l)
		{
			if (ids[l].empty() || hasPathCharacter(ids[l]))
			{
				error = QString("%1_color_id holds '%2', which is no part of a file name").arg(QString::fromStdString(extension), QString::fromStdString(ids[l]));
				return false;
			}
			NLPANOPLY::CColorModifier &cm = mask.CMs[l];
			cm.Contrast = contrasts[l];
			cm.Luminosity = luminosities[l];
			cm.Hue = hues[l];
			cm.Lightness = lightness[l];
			cm.Saturation = saturations[l];
			cm.ColID = ids[l];
		}
		result.Masks.push_back(mask);
	}

	std::vector<std::string> bitmapExtensions;
	if (!stringsOf(vars, "bitmap_extensions", bitmapExtensions, error))
		return false;
	for (const std::string &extension : bitmapExtensions)
	{
		const std::string dotted = "." + NLMISC::toLowerAscii(extension);
		if (std::find(result.BitmapExtensions.begin(), result.BitmapExtensions.end(), dotted) == result.BitmapExtensions.end())
			result.BitmapExtensions.push_back(dotted);
	}
	if (vars.find("default_separator") != vars.end())
	{
		std::vector<std::string> separator;
		if (!stringsOf(vars, "default_separator", separator, error))
			return false;
		if (separator.empty())
		{
			error = "default_separator is an empty list (the build stops on it)";
			return false;
		}
		if (hasPathCharacter(separator[0]))
		{
			error = QString("default_separator is '%1', which is no part of a file name").arg(QString::fromStdString(separator[0]));
			return false;
		}
		result.Separator = separator[0];
	}
	if (vars.find("output_format") != vars.end())
	{
		std::vector<std::string> format;
		if (!stringsOf(vars, "output_format", format, error))
			return false;
		if (format.empty() || hasPathCharacter(format[0]))
		{
			error = "output_format is no file extension";
			return false;
		}
		result.OutputFormat = format[0];
	}
	config = result;
	return true;
}

// ---------------------------------------------------------------------------------------------
// The workspace

int SPanoplySettings::usableCount() const
{
	int count = 0;
	for (const std::shared_ptr<const SPanoplyEntry> &entry : Entries)
		count += entry->Usable ? 1 : 0;
	return count;
}

SPanoplySettings readPanoplySettings(const SWorkspace &workspace, const NLPIPELINE::CAssetPaths &paths)
{
	QElapsedTimer timer;
	timer.start();
	SPanoplySettings settings;
	settings.Workspace = workspace.Folder;
	settings.WorkspaceExists = workspace.Exists;
	settings.Graphics = cleanAbsolute(QString::fromUtf8(paths.graphicsFolder().c_str()));
	const QString workspaceFolder = cleanAbsolute(workspace.Folder);
	const QString panoplyList = QString::fromLatin1(workspaceListName(WorkspaceMapPanoply));
	// each configuration file is read once and each pair of files parsed once, whatever the number of entries that name
	// them, within the bounds of the whole workspace
	struct SRead
	{
		bool Ok = false;
		QByteArray Text;
		QString Error;
	};
	std::map<QString, SRead> files;
	struct SParsed
	{
		bool Ok = false;
		SPanoplyConfig Config;
		QString Error;
	};
	std::map<QString, SParsed> parsed;
	qint64 bytesRead = 0, bytesParsed = 0;
	int entriesRead = 0;
	const auto fileKey = [](const QString &path) {
#ifdef Q_OS_WIN
		return path.toLower();
#else
		return path;
#endif
	};
	// a directories.py not read at all: whether its build colors textures is not known
	// the build runs the projects that projects.py lists in ProjectsToProcess, in that order: a later project installs its
	// files over those of an earlier one
	QString projectsMissing, projectsUnknown;
	SWorkspaceProjects toProcess;
	{
		const QString projectsFile = workspaceFolder + "/projects.py";
		QByteArray bytes;
		QString error;
		if (!QFileInfo(projectsFile).isFile())
			projectsMissing = "the build workspace has no projects.py, which lists the projects the build runs (ProjectsToProcess)";
		else if (!readBounded(projectsFile, WorkspaceFileBytes, bytes, error))
			projectsUnknown = QString("the projects.py of the build workspace cannot be read (%1)").arg(error);
		else if (!parseWorkspaceProjects(bytes, toProcess, error) && !error.isEmpty())
			projectsUnknown = QString("the projects.py of the build workspace cannot be read to its end (%1), which lists the projects the build runs").arg(error);
		else if (!toProcess.Known && !toProcess.Partial)
			projectsUnknown = QString("the projects.py of the build workspace does not say which projects the build runs: %1").arg(toProcess.Reason);
	}
	const auto projectRank = [&toProcess](const QString &name) {
		for (int i = 0; i < toProcess.Projects.size(); ++i)
		{
			if (QDir::cleanPath(toProcess.Projects[i]).compare(name, fileCase()) == 0)
				return i;
		}
		return -1;
	};
	// a project the list does not have as far as the editor follows it: run when the list is known to its end, else
	// not told
	const auto listed = [&](const QString &name) { return !(toProcess.Known || toProcess.Partial) || projectRank(name) >= 0; };
	std::vector<const SWorkspaceProject *> ordered;
	for (const SWorkspaceProject &project : workspace.Projects)
		ordered.push_back(&project);
	if (toProcess.Known || toProcess.Partial)
	{
		// the projects the build does not run after the others, in the order of their names
		std::stable_sort(ordered.begin(), ordered.end(), [&projectRank](const SWorkspaceProject *a, const SWorkspaceProject *b) {
			const int ra = projectRank(a->Name), rb = projectRank(b->Name);
			return (ra < 0 ? INT_MAX : ra) < (rb < 0 ? INT_MAX : rb);
		});
	}

	for (const SWorkspaceSkip &unread : workspace.Unread)
	{
		if (projectsMissing.isEmpty() && (!toProcess.Known || listed(unread.Project)))
			settings.Unknown << QString("The directories.py of %1 is not read (%2): the editor cannot tell whether its build colors character textures.").arg(unread.Project, unread.Reason);
	}
	for (const SWorkspaceProject *listedProject : ordered)
	{
		const SWorkspaceProject &project = *listedProject;
		// the panoply entries in the order of their lines: those the reader took and those it could not take
		struct SItem
		{
			int Line = 0;
			const SWorkspaceEntry *Taken = nullptr;
			const SWorkspaceSkip *Skipped = nullptr;
			const QStringList &parts() const { return Taken ? Taken->Parts : Skipped->Parts; }
		};
		std::vector<SItem> items;
		for (const SWorkspaceEntry &entry : project.Entries)
		{
			if (entry.List != WorkspaceMapPanoply)
				continue;
			SItem item;
			item.Line = entry.Line;
			item.Taken = &entry;
			items.push_back(item);
		}
		// the list as the map process has it cannot be told when the file is not read to its end, or when an entry or a
		// change of the list is not understood
		QString unknown;
		if (!project.Incomplete.isEmpty())
			unknown = QString("its directories.py cannot be read to its end: %1").arg(project.Incomplete);
		else if (!projectsUnknown.isEmpty())
			unknown = projectsUnknown;
		else if (toProcess.Partial && !listed(project.Name))
			unknown = QString("the projects.py of the build workspace does not list %1 in ProjectsToProcess as far as the editor follows it (%2)").arg(project.Name, toProcess.Reason);
		for (const SWorkspaceSkip &skip : workspace.Skipped)
		{
			if (skip.Project != project.Name || skip.List != panoplyList)
				continue;
			bool complete = skip.PanoplyEntry;
			for (const QString &part : skip.Parts)
				complete = complete && !part.isNull();
			if (skip.PanoplyEntry)
			{
				SItem item;
				item.Line = skip.Line;
				item.Skipped = &skip;
				items.push_back(item);
			}
			// an entry whose strings are all known but too few is no unknown: it stops the map process (below)
			if (!complete && unknown.isEmpty())
				unknown = QString("directories.py:%1: %2").arg(skip.Line).arg(skip.Reason);
		}
		if (items.empty())
		{
			if (!unknown.isEmpty())
				settings.Unknown << QString("The panoply settings of %1 cannot be read (%2): the editor cannot tell which textures its build colors.").arg(project.Name, unknown);
			continue;
		}
		std::stable_sort(items.begin(), items.end(), [](const SItem &a, const SItem &b) { return a.Line < b.Line; });
		const QString projectFolder = cleanAbsolute(QFileInfo(project.File).absolutePath());

		// the map process of the project builds the panoply when projects.py lists the project and its process.py says so
		QString processReason;
		if (!projectsMissing.isEmpty())
			processReason = projectsMissing;
		else if (toProcess.Known && !listed(project.Name))
			processReason = QString("the projects.py of the build workspace does not list %1 in ProjectsToProcess, so the build does not run it").arg(project.Name);
		else
		{
			const QString processFile = projectFolder + "/process.py";
			QByteArray bytes;
			QString error;
			SWorkspaceProcess process;
			if (!readBounded(processFile, WorkspaceFileBytes, bytes, error))
				processReason = QString("its process.py cannot be read (%1), which says whether the build makes the panoply").arg(error);
			else if (!parseWorkspaceProcess(bytes, process, error) && !error.isEmpty())
				processReason = QString("its process.py cannot be read to its end (%1)").arg(error);
			else if (!process.ProcessesKnown)
				processReason = QString("its process.py does not say whether it runs the map process: %1").arg(process.ProcessesReason);
			else if (!process.Processes.contains("map"))
				processReason = "its process.py does not run the map process (ProcessToComplete has no \"map\")";
			else if (process.PanoplyList == SWorkspaceProcess::PanoplyListNone)
				processReason = "its process.py sets MapPanoplyFileList to None: the build makes no panoply";
			else if (process.PanoplyList == SWorkspaceProcess::PanoplyListUnknown)
				processReason = QString("its process.py does not say whether the build makes the panoply: %1").arg(process.PanoplyListReason);
		}

		// the map process lists the folders of every entry first: an entry of fewer than four strings stops it before it
		// builds any panoply of the project
		if (processReason.isEmpty() && unknown.isEmpty())
		{
			for (const SItem &item : items)
			{
				if (item.parts().size() < 4)
				{
					processReason = QString("its panoply at %1/directories.py:%2 has fewer than four entries (the two configuration files, the folder of the "
					                        "textures and the folder of the masks), which stops the build before it makes any")
					                    .arg(project.Name)
					                    .arg(item.Line);
					break;
				}
			}
		}

		// a configuration file the map process cannot open stops it there: the panoplies after it are not built
		QString stoppedAt;
		for (const SItem &item : items)
		{
			std::shared_ptr<SPanoplyEntry> entry(new SPanoplyEntry());
			entry->Project = project.Name;
			entry->Source = QString("%1/directories.py:%2").arg(project.Name).arg(item.Line);
			entry->Parts = item.parts();
			if (item.Taken)
				entry->TextureFolderWritten = item.Taken->Folder;
			else if (item.Skipped->Parts.size() > 2 && !item.Skipped->Parts[2].isNull())
				entry->TextureFolderWritten = cleanWritten(item.Skipped->Parts[2]);
			settings.Entries.push_back(entry);
			if (!processReason.isEmpty())
			{
				entry->Built = false;
				entry->Reason = QString("The panoply of %1 is not built: %2.").arg(entry->Source, processReason);
				continue;
			}
			if (!unknown.isEmpty())
			{
				// the build may make colors of its folder, or of the folders of the others: they are not shown, and an earlier
				// panoply of the same folder does not stand in
				entry->Known = false;
				entry->Reason = QString("The panoply settings of %1 cannot all be read (%2): the editor cannot tell what the build makes of %3.")
				                    .arg(project.Name, unknown, entry->Source);
				std::string resolved, why;
				if (!entry->TextureFolderWritten.isEmpty() && paths.resolveFolder(entry->TextureFolderWritten.toUtf8().constData(), resolved, why))
					entry->TextureFolder = cleanAbsolute(QString::fromUtf8(resolved.c_str()));
				if (entry->TextureFolderWritten.isEmpty())
					settings.Unknown << entry->Reason;
				continue;
			}
			// an entry the reader could not take is either unknown or too short, both said above
			const SWorkspaceEntry *written = item.Taken;
			nlassert(written);
			if (!stoppedAt.isEmpty())
			{
				entry->Built = false;
				entry->Reason = QString("The panoply of %1 is not built: the build stops before it, %2.").arg(entry->Source, stoppedAt);
				continue;
			}
			if (++entriesRead > PanoplyEntries)
			{
				// it takes its folder all the same: an earlier panoply does not stand in
				entry->Known = false;
				entry->Reason = QString("The panoply of %1 is not read: the build workspace has more than %2 panoply entries, and the editor reads the "
				                        "first %2.")
				                    .arg(entry->Source)
				                    .arg(PanoplyEntries);
				std::string resolved, why;
				if (paths.resolveFolder(entry->TextureFolderWritten.toUtf8().constData(), resolved, why))
					entry->TextureFolder = cleanAbsolute(QString::fromUtf8(resolved.c_str()));
				continue;
			}
			std::vector<SPanoplyConfigFile> configFiles;
			QString pairKey;
			for (int i = 0; i < 2; ++i)
			{
				const QString written2 = written->Parts[i];
#ifdef NL_OS_WINDOWS
				// a backslash separates folders on Windows, where the map process opens the file
				const QString relative = QString(written2).replace('\\', '/');
#else
				const QString relative = written2;
#endif
				const QString path = cleanAbsolute(projectFolder + "/" + relative);
				if (QDir::isAbsolutePath(relative) || !path.startsWith(workspaceFolder + "/", fileCase()))
				{
					entry->Reason = QString("The panoply of %1 names the configuration file '%2', which is not in the workspace folder: the editor does not read it.").arg(entry->Source, written2);
					break;
				}
				entry->ConfigFiles << path;
				SPanoplyConfigFile file;
				file.Name = QString("%1/%2").arg(project.Name, written2);
				if (!QFileInfo(path).isFile())
				{
					// the map process stops here
					entry->Built = false;
					entry->Reason = QString("The panoply of %1 is not built: its configuration file '%2' does not exist, which stops the build there.").arg(entry->Source, written2);
					stoppedAt = QString("at %1, whose configuration file '%2' does not exist").arg(entry->Source, written2);
					break;
				}
				const QString key = fileKey(path);
				std::map<QString, SRead>::iterator read = files.find(key);
				if (read == files.end())
				{
					SRead fresh;
					const qint64 size = QFileInfo(path).size();
					if (bytesRead + size > PanoplyWorkspaceBytes)
						fresh.Error = QString("the configuration files of the build workspace hold more than %1 bytes in all, and the editor reads no more").arg(PanoplyWorkspaceBytes);
					else if (readBounded(path, PanoplyFileBytes, fresh.Text, fresh.Error))
					{
						fresh.Ok = true;
						bytesRead += fresh.Text.size();
					}
					read = files.insert(std::make_pair(key, fresh)).first;
				}
				if (!read->second.Ok)
				{
					entry->Reason = QString("The panoply of %1 is not used: %2.").arg(entry->Source, read->second.Error);
					break;
				}
				file.Text = read->second.Text;
				configFiles.push_back(file);
				pairKey += key + "|";
			}
			if (!entry->Reason.isEmpty())
				continue;
			std::map<QString, SParsed>::iterator done = parsed.find(pairKey);
			if (done == parsed.end())
			{
				SParsed fresh;
				const qint64 size = (qint64)configFiles[0].Text.size() + configFiles[1].Text.size();
				if (bytesParsed + size > PanoplyParsedBytes)
					fresh.Error = QString("the configurations of the build workspace hold more than %1 bytes in all, and the editor reads no more").arg(PanoplyParsedBytes);
				else
				{
					bytesParsed += size;
					fresh.Ok = parsePanoplyConfig(configFiles, fresh.Config, fresh.Error);
				}
				done = parsed.insert(std::make_pair(pairKey, fresh)).first;
			}
			if (!done->second.Ok)
			{
				entry->Reason = QString("The panoply of %1 (%2) is not used: %3.").arg(entry->Source, written->Parts.mid(0, 2).join(" + "), done->second.Error);
				continue;
			}
			entry->Config = done->second.Config;
			for (int i = 2; i < 4; ++i)
			{
				std::string resolved, why;
				if (!paths.resolveFolder(written->Parts[i].toUtf8().constData(), resolved, why))
				{
					entry->Reason = QString("The panoply of %1 is not used: the folder '%2' cannot be used: %3").arg(entry->Source, written->Parts[i], QString::fromUtf8(why.c_str()));
					break;
				}
				const QString folder = cleanAbsolute(QString::fromUtf8(resolved.c_str()));
				(i == 2 ? entry->TextureFolder : entry->MaskFolder) = folder;
#ifndef Q_OS_WIN
				// the map process takes the folder as written: on a system with letter case, another case is another folder
				if (folder != cleanAbsolute(settings.Graphics + "/" + written->Parts[i]))
				{
					entry->Reason = QString("The panoply of %1 is not used: its folder '%2' is '%3' on disk, and on this system the build takes the "
					                        "folder as written, which holds none of these files.")
					                    .arg(entry->Source, written->Parts[i], folder);
					break;
				}
#endif
			}
			if (!entry->Reason.isEmpty())
				continue;
			entry->Usable = true;
		}
	}
	settings.ReadMs = timer.elapsed();
	return settings;
}

const QStringList &CPanoplyListings::find(const QString &folder, const QString &fileName)
{
	std::map<QString, std::map<QString, QStringList>>::iterator listing = m_Folders.find(folder);
	if (listing == m_Folders.end())
	{
		std::map<QString, QStringList> names;
		const QStringList entries = QDir(folder).entryList(QDir::Files | QDir::Hidden | QDir::System);
		for (const QString &entry : entries)
			names[entry.toLower()] << entry;
		listing = m_Folders.insert(std::make_pair(folder, names)).first;
	}
	static const QStringList s_None;
	std::map<QString, QStringList>::const_iterator found = listing->second.find(fileName.toLower());
	return found == listing->second.end() ? s_None : found->second;
}

STexturePanoply texturePanoply(const SPanoplySettings &settings, const QString &texturePath, CPanoplyListings &listings)
{
	STexturePanoply result;
	result.Texture = texturePath;
	const QFileInfo info(texturePath);
	const QString folder = cleanAbsolute(info.absolutePath());
	const std::string fileName = info.fileName().toUtf8().constData();
	const std::string extension = "." + NLMISC::toLowerAscii(NLMISC::CFile::getExtension(fileName));
	std::shared_ptr<const SPanoplyEntry> taken, notBuilt;
	bool dividedBy2 = false;
	int count = 0;
	for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
	{
		// the folder of an entry that cannot be used: as written, relative to the graphics folder
		const QString entryFolder = entry->TextureFolder;
		bool inFolder = false, inD4 = false;
		if (!entryFolder.isEmpty())
		{
			inFolder = folder.compare(entryFolder, fileCase()) == 0;
			inD4 = folder.compare(entryFolder + "/" + QString::fromLatin1(NLPANOPLY::DivideBy2Folder), fileCase()) == 0;
		}
		else if (!entry->TextureFolderWritten.isEmpty() && !settings.Graphics.isEmpty())
		{
			// a panoply that cannot be used: its folder as written, in any letter case
			const QString written = cleanAbsolute(settings.Graphics + "/" + entry->TextureFolderWritten);
			inFolder = folder.compare(written, Qt::CaseInsensitive) == 0;
			inD4 = folder.compare(written + "/" + QString::fromLatin1(NLPANOPLY::DivideBy2Folder), Qt::CaseInsensitive) == 0;
		}
		if (!inFolder && !inD4)
			continue;
		// a panoply the map process does not build writes nothing over the files of another
		if (!entry->Built)
		{
			notBuilt = entry;
			continue;
		}
		if (entry->Usable && std::find(entry->Config.BitmapExtensions.begin(), entry->Config.BitmapExtensions.end(), extension) == entry->Config.BitmapExtensions.end())
			continue;
		taken = entry;
		dividedBy2 = inD4;
		++count;
	}
	if (!taken)
	{
		// no panoply of the game takes it; one that is not built says why
		if (notBuilt)
			result.Problem = notBuilt->Reason;
		return result;
	}
	if (!taken->Usable)
	{
		result.Problem = taken->Reason;
		return result;
	}
	if (count > 1)
		result.Note = QString("Several panoplies take its folder: the game gets the colors of the last one, %1.").arg(taken->Source);
	result.Entry = taken;
	result.DividedBy2 = dividedBy2;
	findMasks(taken, fileName, listings, result);
	return result;
}

STexturePanoply texturePanoplyOfEntry(const std::shared_ptr<const SPanoplyEntry> &entry, const QString &texturePath, bool dividedBy2, CPanoplyListings &listings)
{
	STexturePanoply result;
	result.Texture = texturePath;
	result.Entry = entry;
	result.DividedBy2 = dividedBy2;
	findMasks(entry, QFileInfo(texturePath).fileName().toUtf8().constData(), listings, result);
	return result;
}

namespace {

void findMasks(const std::shared_ptr<const SPanoplyEntry> &taken, const std::string &fileName, CPanoplyListings &listings, STexturePanoply &result)
{
	for (size_t k = 0; k < taken->Config.Masks.size(); ++k)
	{
		const QString mask = QString::fromUtf8(NLPANOPLY::maskFileName(fileName, taken->Config.Masks[k].MaskExt).c_str());
		const QStringList &found = listings.find(taken->MaskFolder, mask);
		if (found.isEmpty())
			continue;
		QString file;
#ifdef Q_OS_WIN
		// the file system finds the name in any letter case
		if (found.contains(mask))
			file = mask;
		else if (found.size() == 1)
			file = found.front();
		else
		{
			result.Problem = QString("The mask %1 is in %2 in several letter cases (%3): which one the panoply takes depends on the system.").arg(mask, taken->MaskFolder, found.join(", "));
			result.Entry.reset();
			result.Masks.clear();
			return;
		}
#else
		// CPath looks the name up in lower case, then as given
		if (found.contains(mask.toLower()))
			file = mask.toLower();
		else if (found.contains(mask))
			file = mask;
		else
			continue;
#endif
		STexturePanoply::SMask entryMask;
		entryMask.Index = (int)k;
		entryMask.File = taken->MaskFolder + "/" + file;
		result.Masks.push_back(entryMask);
	}
}

} // namespace

std::vector<SPanoplyBuildFile> panoplyBuildOrder(const SPanoplyEntry &entry, bool &more)
{
	more = false;
	std::vector<SPanoplyBuildFile> order;
	if (entry.TextureFolder.isEmpty())
		return order;
	for (int d4 = 0; d4 < 2; ++d4)
	{
		const QString folder = d4 ? entry.TextureFolder + "/" + QString::fromLatin1(NLPANOPLY::DivideBy2Folder) : entry.TextureFolder;
		// panoply_maker takes the folder's files sorted by their paths (CPath::getPathContent): by the bytes of the names
		std::vector<std::pair<QByteArray, QString>> files;
		for (const QString &name : QDir(folder).entryList(QDir::Files | QDir::Hidden | QDir::System))
		{
			const QByteArray bytes = name.toUtf8();
			const std::string extension = "." + NLMISC::toLowerAscii(NLMISC::CFile::getExtension(std::string(bytes.constData())));
			if (std::find(entry.Config.BitmapExtensions.begin(), entry.Config.BitmapExtensions.end(), extension) != entry.Config.BitmapExtensions.end())
				files.push_back(std::make_pair(bytes, folder + "/" + name));
		}
		std::sort(files.begin(), files.end());
		for (const std::pair<QByteArray, QString> &file : files)
		{
			if ((int)order.size() >= PanoplyBuildFiles)
			{
				more = true;
				return order;
			}
			SPanoplyBuildFile buildFile;
			buildFile.File = file.second;
			buildFile.DividedBy2 = d4 != 0;
			order.push_back(buildFile);
		}
	}
	return order;
}

// ---------------------------------------------------------------------------------------------
// One variant

bool makePanoplyVariantJob(const STexturePanoply &texture, const TPanoplyChoice &choice, SPanoplyVariantJob &job, QString &error)
{
	if (!texture.Entry)
	{
		error = texture.Problem.isEmpty() ? QString("No panoply takes this texture.") : texture.Problem;
		return false;
	}
	const SPanoplyConfig &config = texture.Entry->Config;
	job = SPanoplyVariantJob();
	job.Texture = texture.Texture;
	job.DividedBy2 = texture.DividedBy2;
	std::vector<std::string> ids;
	for (const STexturePanoply::SMask &mask : texture.Masks)
	{
		const NLPANOPLY::CColorMask &colors = config.Masks[mask.Index];
		if (colors.CMs.empty())
		{
			error = QString("The panoply of %1 defines no color of the mask %2: the build stops at this texture, and the textures of its folder after it "
			                "get no colors from the build either.")
			            .arg(texture.Entry->Source, QString::fromStdString(colors.MaskExt));
			return false;
		}
		TPanoplyChoice::const_iterator chosen = choice.find(colors.MaskExt);
		const std::string id = chosen == choice.end() ? colors.CMs.front().ColID : chosen->second;
		// the last color of the id: panoply_maker writes the files of the colors in their order, the same name over
		int found = -1;
		for (size_t c = 0; c < colors.CMs.size(); ++c)
		{
			if (colors.CMs[c].ColID == id)
				found = (int)c;
		}
		if (found < 0)
		{
			error = QString("The panoply of %1 defines no color %2 of the mask %3, so the game has no such file for this texture.")
			            .arg(texture.Entry->Source, QString::fromStdString(id), QString::fromStdString(colors.MaskExt));
			return false;
		}
		job.MaskFiles.push_back(mask.File);
		job.Modifiers.push_back(colors.CMs[found]);
		ids.push_back(id);
	}
	const std::string name = NLMISC::CFile::getFilenameWithoutExtension(std::string(QFileInfo(texture.Texture).fileName().toUtf8().constData()));
	job.FileName = QString::fromUtf8((NLPANOPLY::variantName(name, config.Separator, ids) + "." + config.OutputFormat).c_str());
	// panoply_maker writes a PNG when output_format is exactly png, else a TGA
	job.OutputPng = config.OutputFormat == "png";
	return true;
}

namespace {

/// What becomes of the build when panoply_maker cannot make the colors of a texture: it ends there.
const char *s_MakerEnds = " The build stops at this texture: the textures of its folder after it get no colors either.";

/// tooLarge: the picture is larger than the editor reads, which the build may read.
bool readPicture(const QString &path, bool mask, NLMISC::CBitmap &bitmap, QString &error, uint8 *depth = nullptr, bool *tooLarge = nullptr)
{
	QByteArray bytes;
	if (tooLarge)
		*tooLarge = QFileInfo(path).size() > PanoplyPictureBytes;
	if (!readBounded(path, PanoplyPictureBytes, bytes, error))
		return false;
	NLMISC::CMemStream stream(true);
	stream.fill((const uint8 *)bytes.constData(), (uint32)bytes.size());
	// panoply_maker: 8 bit pictures are grayscale
	bitmap.loadGrayscaleAsAlpha(false);
	if (!bitmap.loadUntrusted(stream, PanoplyPictureSide))
	{
		error = QString("'%1' cannot be read as a picture, or it is larger than %2 pixels a side, more than the editor reads.").arg(path).arg(PanoplyPictureSide);
		if (tooLarge)
		{
			NLMISC::CMemStream header(true);
			header.fill((const uint8 *)bytes.constData(), (uint32)bytes.size());
			uint32 width = 0, height = 0;
			try
			{
				NLMISC::CBitmap::loadSize(header, width, height);
			}
			catch (const std::exception &)
			{
				width = height = 0;
			}
			*tooLarge = width > (uint32)PanoplyPictureSide || height > (uint32)PanoplyPictureSide;
		}
		return false;
	}
	if (depth)
	{
		// the depth panoply_maker writes its variants at, as CBitmap::load gives it (the picture is known to read now)
		NLMISC::CMemStream again(true);
		again.fill((const uint8 *)bytes.constData(), (uint32)bytes.size());
		NLMISC::CBitmap probe;
		probe.loadGrayscaleAsAlpha(false);
		try
		{
			*depth = probe.load(again);
		}
		catch (const std::exception &)
		{
			*depth = 0;
		}
	}
	if (mask)
	{
		NLPANOPLY::prepareMask(bitmap);
		// a compressed picture does not become grey: the build stops at it
		if (bitmap.getPixelFormat() != NLMISC::CBitmap::Luminance)
		{
			error = QString("The mask '%1' is a compressed picture, which cannot be read as a mask.").arg(path);
			return false;
		}
	}
	return true;
}

/// The variant as the file panoply_maker writes of it (TGA or PNG at the depth of its source), read back as the map
/// process reads it to compress it (tga2dds reads a grey picture as alpha): what the game's texture is made from.
bool asWritten(NLMISC::CBitmap &variant, uint8 depth, bool png, const QString &texture, QString &error)
{
	NLMISC::CMemStream file(false);
	NLMISC::CBitmap written;
	bool ok = false;
	try
	{
		// panoply_maker does not look at what the write returns
		if (png)
			variant.writePNG(file, depth);
		else
			variant.writeTGA(file, depth);
		file.invert();
		ok = written.loadUntrusted(file, PanoplyPictureSide);
	}
	catch (const std::exception &)
	{
		ok = false;
	}
	if (!ok)
	{
		error = QString("The build writes the colors of '%1' (%2 bits a pixel) into a file that cannot be read, so the game gets no colors of it.")
		            .arg(texture)
		            .arg(depth);
		return false;
	}
	variant.swap(written);
	return true;
}

/// The texture and the masks of a variant read as panoply_maker reads them; false with the reason where it stops
/// (tooLarge: at a picture larger than the editor reads, which the build may read). Without depth the texture is read
/// once (a picture that CBitmap::loadUntrusted reads has a depth).
bool readInputs(const QString &texture, const std::vector<QString> &maskFiles, NLMISC::CBitmap &source, std::vector<NLMISC::CBitmap> &masks, uint8 *depth,
    QString &error, bool *tooLarge)
{
	uint8 read = 0;
	const bool ok = readPicture(texture, false, source, error, depth ? &read : nullptr, tooLarge);
	if (depth)
		*depth = read;
	if (!ok || (depth && read == 0))
	{
		if (ok)
			error = QString("'%1' cannot be read as a picture.").arg(texture);
		return false;
	}
	NLPANOPLY::prepareSource(source);
	masks.assign(maskFiles.size(), NLMISC::CBitmap());
	for (size_t i = 0; i < maskFiles.size(); ++i)
	{
		if (!readPicture(maskFiles[i], true, masks[i], error, nullptr, tooLarge))
			return false;
		if (masks[i].getWidth() != source.getWidth() || masks[i].getHeight() != source.getHeight())
		{
			error = QString("The mask '%1' is %2 x %3 pixels and its texture %4 x %5: make the mask the size of the texture.")
			            .arg(maskFiles[i])
			            .arg(masks[i].getWidth())
			            .arg(masks[i].getHeight())
			            .arg(source.getWidth())
			            .arg(source.getHeight());
			return false;
		}
	}
	return true;
}

} // namespace

SPanoplyStop findPanoplyStop(const std::shared_ptr<const SPanoplyEntry> &entry, const std::vector<SPanoplyBuildFile> &order, int until)
{
	QElapsedTimer timer;
	timer.start();
	SPanoplyStop stop;
	CPanoplyListings listings;
	qint64 bytes = 0;
	const int end = std::min(until, (int)order.size());
	for (int i = 0; i < end; ++i)
	{
		const SPanoplyBuildFile &file = order[i];
		const auto unknownAt = [&stop, i](const QString &reason) {
			if (stop.UnknownFrom < 0)
			{
				stop.UnknownFrom = i;
				stop.UnknownReason = reason;
			}
		};
		const STexturePanoply texture = texturePanoplyOfEntry(entry, file.File, file.DividedBy2, listings);
		if (!texture.covered())
		{
			// a mask in several letter cases: which one the build takes depends on the system
			unknownAt(texture.Problem);
			continue;
		}
		QString reason;
		for (const STexturePanoply::SMask &mask : texture.Masks)
		{
			const NLPANOPLY::CColorMask &colors = entry->Config.Masks[mask.Index];
			if (colors.CMs.empty())
			{
				reason = QString("The panoply of %1 defines no color of the mask %2.").arg(entry->Source, QString::fromStdString(colors.MaskExt));
				break;
			}
		}
		if (reason.isEmpty())
		{
			std::vector<QString> maskFiles;
			qint64 size = QFileInfo(file.File).size();
			for (const STexturePanoply::SMask &mask : texture.Masks)
			{
				maskFiles.push_back(mask.File);
				size += QFileInfo(mask.File).size();
			}
			if (bytes + size > PanoplyScanBytes)
			{
				unknownAt(QString("the textures and masks before it hold more than %1 MiB, more than the editor reads to tell where the build stops.").arg(PanoplyScanBytes / (1024 * 1024)));
				break;
			}
			bytes += size;
			NLMISC::CBitmap source;
			std::vector<NLMISC::CBitmap> masks;
			bool tooLarge = false;
			bool ok = false;
			try
			{
				ok = readInputs(file.File, maskFiles, source, masks, nullptr, reason, &tooLarge);
			}
			catch (const std::bad_alloc &)
			{
				tooLarge = true;
				reason = QString("there is not enough memory to read '%1'.").arg(file.File);
			}
			if (ok)
				continue;
			if (tooLarge)
			{
				unknownAt(reason);
				continue;
			}
		}
		stop.StopAt = i;
		stop.Reason = reason;
		break;
	}
	stop.Ms = timer.elapsed();
	return stop;
}

bool computePanoplyVariant(const SPanoplyVariantJob &job, NLMISC::CBitmap &result, QString &error)
{
	NLMISC::CBitmap source;
	std::vector<NLMISC::CBitmap> masks;
	uint8 depth = 0;
	if (!readInputs(job.Texture, job.MaskFiles, source, masks, &depth, error, nullptr))
	{
		error += QString::fromLatin1(s_MakerEnds);
		return false;
	}
	std::vector<const NLMISC::CBitmap *> maskPointers;
	std::vector<const NLPANOPLY::CColorModifier *> modifiers;
	for (size_t i = 0; i < job.MaskFiles.size(); ++i)
	{
		maskPointers.push_back(&masks[i]);
		modifiers.push_back(&job.Modifiers[i]);
	}
	NLPANOPLY::buildVariant(result, source, maskPointers, modifiers, nullptr);
	if (job.DividedBy2)
		NLPANOPLY::divideBy2(result);
	return asWritten(result, depth, job.OutputPng, job.Texture, error);
}

} /* namespace NLMTLDOC */

/* end of file */
