/**
 * \file ctrl_method.cpp
 * \brief See ctrl_method.h.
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QTextDocument>
#include <QUrl>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/path_text.h"
#include "doc/session.h"
#include "doc/user_folders.h"
#include "project.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/scene_file_commands.h"
#include "ui/session_controller.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cmath>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

// ---------------------------------------------------------------------------------------------
// CSchema

namespace {

CJsonValue typed(const char *type, const char *description)
{
	CJsonValue p = CJsonValue::object();
	p.set("type", type);
	p.set("description", description);
	return p;
}

} // namespace

CSchema::CSchema()
{
	m_Schema = CJsonValue::object();
	m_Schema.set("type", "object");
	m_Schema.set("properties", CJsonValue::object());
}

CSchema &CSchema::add(const char *name, const CJsonValue &property, bool required)
{
	m_Schema.member("properties").set(name, property);
	if (required)
		m_Schema.member("required").push(CJsonValue(name));
	return *this;
}

CSchema &CSchema::str(const char *name, const char *description, bool required, uint maxLength)
{
	CJsonValue p = typed("string", description);
	p.set("maxLength", maxLength);
	return add(name, p, required);
}

CSchema &CSchema::integer(const char *name, const char *description, double minimum, double maximum, bool required)
{
	CJsonValue p = typed("integer", description);
	p.set("minimum", minimum);
	p.set("maximum", maximum);
	return add(name, p, required);
}

CSchema &CSchema::number(const char *name, const char *description, double minimum, double maximum, bool required)
{
	CJsonValue p = typed("number", description);
	p.set("minimum", minimum);
	p.set("maximum", maximum);
	return add(name, p, required);
}

CSchema &CSchema::boolean(const char *name, const char *description, bool required)
{
	return add(name, typed("boolean", description), required);
}

CSchema &CSchema::choice(const char *name, const char *values, const char *description, bool required)
{
	CJsonValue p = typed("string", description);
	CJsonValue items = CJsonValue::array();
	const QStringList list = QString::fromUtf8(values).split('|', Qt::SkipEmptyParts);
	for (const QString &item : list)
		items.push(toJson(item));
	p.set("enum", items);
	return add(name, p, required);
}

CSchema &CSchema::strings(const char *name, const char *description, uint maxItems, bool required)
{
	CJsonValue p = typed("array", description);
	p.set("items", CJsonValue::object().set("type", "string").set("maxLength", 4096));
	p.set("maxItems", maxItems);
	return add(name, p, required);
}

CSchema &CSchema::numbers(const char *name, const char *description, uint minItems, uint maxItems, double minimum, double maximum, bool required)
{
	CJsonValue p = typed("array", description);
	p.set("items", CJsonValue::object().set("type", "number").set("minimum", minimum).set("maximum", maximum));
	p.set("minItems", minItems);
	p.set("maxItems", maxItems);
	return add(name, p, required);
}

CSchema &CSchema::list(const char *name, const char *description, uint maxItems, bool required)
{
	CJsonValue p = typed("array", description);
	p.set("maxItems", maxItems);
	return add(name, p, required);
}

CSchema &CSchema::object(const char *name, const char *description, bool required)
{
	return add(name, typed("object", description), required);
}

CSchema &CSchema::value(const char *name, const char *description, bool required)
{
	CJsonValue p = CJsonValue::object();
	p.set("description", description);
	return add(name, p, required);
}

// ---------------------------------------------------------------------------------------------
// Arguments

namespace {

std::string boundsText(const CJsonValue &property)
{
	return property.get("minimum").toString() + " to " + property.get("maximum").toString();
}

/// Whether a value fits a property of a schema; expected says what it must be otherwise
bool fitsProperty(const CJsonValue &value, const CJsonValue &property, std::string &expected)
{
	const std::string &type = property.get("type").getString();
	if (type.empty())
		return true;
	if (type == "string")
	{
		if (!value.isString())
		{
			expected = "a text";
			return false;
		}
		const CJsonValue &choices = property.get("enum");
		if (choices.isArray())
		{
			for (uint i = 0; i < choices.size(); ++i)
			{
				if (choices.at(i).getString() == value.getString())
					return true;
			}
			std::string list;
			for (uint i = 0; i < choices.size(); ++i)
				list += (i ? ", " : "") + choices.at(i).getString();
			expected = "one of " + list;
			return false;
		}
		const sint64 maxLength = property.get("maxLength").getInt(0);
		if (maxLength > 0 && (sint64)QString::fromUtf8(value.getString().c_str()).size() > maxLength)
		{
			expected = NLMISC::toString("a text of at most %u characters", (uint)maxLength);
			return false;
		}
		return true;
	}
	if (type == "integer" || type == "number")
	{
		if (!value.isNumber() || !std::isfinite(value.getNumber()))
		{
			expected = type == "integer" ? "a whole number" : "a number";
			return false;
		}
		const double v = value.getNumber();
		if (type == "integer" && v != std::floor(v))
		{
			expected = "a whole number";
			return false;
		}
		if ((property.has("minimum") && v < property.get("minimum").getNumber()) || (property.has("maximum") && v > property.get("maximum").getNumber()))
		{
			expected = (type == "integer" ? "a whole number from " : "a number from ") + boundsText(property);
			return false;
		}
		return true;
	}
	if (type == "boolean")
	{
		expected = "true or false";
		return value.isBool();
	}
	if (type == "object")
	{
		expected = "an object";
		return value.isObject();
	}
	if (type == "array")
	{
		if (!value.isArray())
		{
			expected = "a list";
			return false;
		}
		const sint64 maxItems = property.get("maxItems").getInt(-1);
		const sint64 minItems = property.get("minItems").getInt(0);
		if ((maxItems >= 0 && (sint64)value.size() > maxItems) || (sint64)value.size() < minItems)
		{
			expected = NLMISC::toString("a list of %u to %u items", (uint)minItems, (uint)(maxItems < 0 ? 0 : maxItems));
			return false;
		}
		const CJsonValue &items = property.get("items");
		if (items.isObject())
		{
			for (uint i = 0; i < value.size(); ++i)
			{
				std::string inner;
				if (!fitsProperty(value.at(i), items, inner))
				{
					expected = "a list whose items are each " + inner;
					return false;
				}
			}
		}
		return true;
	}
	return true;
}

} // namespace

bool checkArgs(const CJsonValue &args, const CJsonValue &schema, const std::string &method, std::string &error)
{
	if (!args.isNull() && !args.isObject())
	{
		error = "the arguments of " + method + " are a JSON object";
		return false;
	}
	const CJsonValue &properties = schema.get("properties");
	const CJsonValue::TMembers &given = args.members();
	for (uint i = 0; i < given.size(); ++i)
	{
		const std::string &name = given[i].first;
		const CJsonValue &property = properties.get(name);
		if (!property.isObject())
		{
			std::string known;
			for (uint k = 0; k < properties.members().size(); ++k)
				known += (k ? ", " : "") + properties.members()[k].first;
			error = method + " has no argument '" + name + "'; its arguments are: " + (known.empty() ? std::string("none") : known);
			return false;
		}
		// null stands for an argument that is not given
		if (given[i].second.isNull())
			continue;
		std::string expected;
		if (!fitsProperty(given[i].second, property, expected))
		{
			error = "the argument '" + name + "' of " + method + " must be " + expected;
			return false;
		}
	}
	const CJsonValue &required = schema.get("required");
	for (uint i = 0; i < required.size(); ++i)
	{
		if (args.get(required.at(i).getString()).isNull())
		{
			error = method + " needs the argument '" + required.at(i).getString() + "'";
			return false;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// CMethod

CMethod::CMethod(CEditorCtrl *ctrl, const std::string &name, const std::string &description, const CSchema &schema, uint flags, const TStep &call,
    const TStep &poll, const TStep &cancel)
    : ICtrlMethod(name, description, schema.json(), (flags & MethodReadOnly) != 0)
    , m_Ctrl(ctrl)
    , m_Flags(flags)
    , m_Call(call)
    , m_Poll(poll)
    , m_Cancel(cancel)
{
	setPrivileged((flags & MethodPrivileged) != 0);
}

void CMethod::call(CCtrlCall &call)
{
	std::string error;
	if (!checkArgs(call.getArgs(), getSchema(), getName(), error))
	{
		call.fail(error);
		return;
	}
	if ((m_Flags & MethodReadOnly) == 0)
	{
		if (m_Ctrl->isQuitting())
		{
			call.fail(getName() + ": the editor is closing (" + toUtf8(windowText(*m_Ctrl, m_Ctrl->exitReason())) + ")");
			return;
		}
		// a control of the window behind a modal dialog does not get the input either
		QWidget *modal = CEditorCtrl::modalDialog();
		if (modal && (m_Flags & MethodWithDialog) == 0)
		{
			const QString dialog = windowText(*m_Ctrl, CEditorCtrl::describe(modal));
			call.fail(getName() + " acts as the window would, and the dialog " + toUtf8(dialog)
			        + " takes the input: answer or close it first (ui.dialogs lists its buttons, ui.click presses one)",
			    CJsonValue::object().set("dialog", toJson(dialog)));
			return;
		}
	}
	m_Call(call);
}

void CMethod::poll(CCtrlCall &call)
{
	if (m_Poll)
		m_Poll(call);
}

void CMethod::cancel(CCtrlCall &call)
{
	if (m_Cancel)
		m_Cancel(call);
}

void addMethod(CEditorCtrl &ctrl, const std::string &name, const std::string &description, const CSchema &schema, uint flags, const TStep &call, const TStep &poll,
    const TStep &cancel)
{
	ctrl.endpoint()->addMethod(new CMethod(&ctrl, name, description, schema, flags, call, poll, cancel));
}

// ---------------------------------------------------------------------------------------------
// Values

std::string toUtf8(const QString &text)
{
	const QByteArray bytes = text.toUtf8();
	return std::string(bytes.constData(), (size_t)bytes.size());
}

QString fromUtf8(const std::string &text)
{
	return QString::fromUtf8(text.c_str(), (int)text.size());
}

CJsonValue toJson(const QString &text)
{
	return CJsonValue(toUtf8(text));
}

CJsonValue toJson(const QStringList &list)
{
	CJsonValue array = CJsonValue::array();
	for (const QString &item : list)
		array.push(toJson(item));
	return array;
}

QString argText(const CCtrlCall &call, const char *name, const QString &defaultValue)
{
	const CJsonValue &value = call.getArgs().get(name);
	return value.isString() ? fromUtf8(value.getString()) : defaultValue;
}

sint64 argInt(const CCtrlCall &call, const char *name, sint64 defaultValue)
{
	return call.getArgs().get(name).getInt(defaultValue);
}

double argNumber(const CCtrlCall &call, const char *name, double defaultValue)
{
	return call.getArgs().get(name).getNumber(defaultValue);
}

bool argBool(const CCtrlCall &call, const char *name, bool defaultValue)
{
	return call.getArgs().get(name).getBool(defaultValue);
}

QImage fitImage(const QImage &image, int maxSize)
{
	if (maxSize <= 0 || (image.width() <= maxSize && image.height() <= maxSize))
		return image;
	return image.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

CJsonValue attachImage(CCtrlCall &call, const QImage &image, const QString &format, int quality, QString &error)
{
	if (image.isNull())
	{
		error = "there is no picture";
		return CJsonValue();
	}
	const QByteArray writerFormat = format == "jpeg" ? QByteArray("jpeg") : QByteArray("png");
	if (!QImageWriter::supportedImageFormats().contains(writerFormat))
	{
		error = QString("this build of the editor cannot write %1 pictures (no Qt image plugin for it): ask for png").arg(QString::fromLatin1(writerFormat));
		return CJsonValue();
	}
	// the alpha of a frame is what the driver left in it, not transparency: the picture is opaque
	const QImage flat = image.convertToFormat(QImage::Format_RGB888);
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	QImageWriter writer(&buffer, writerFormat);
	if (writerFormat == "jpeg")
		writer.setQuality(quality);
	if (!writer.write(flat))
	{
		error = QString("the picture could not be encoded as %1: %2").arg(QString::fromLatin1(writerFormat), writer.errorString());
		return CJsonValue();
	}
	CJsonValue ref = call.attach(writerFormat == "jpeg" ? "image/jpeg" : "image/png", std::string(bytes.constData(), (size_t)bytes.size()));
	if (ref.isNull())
	{
		// attach() failed the call with the reason
		return CJsonValue();
	}
	ref.set("width", image.width());
	ref.set("height", image.height());
	return ref;
}

CSchema imageArgs(CSchema schema)
{
	return schema.integer("max_size", "The longer side of the picture at most, in pixels; a larger one is scaled down (0, the default: as it is).", 0, 4096)
	    .choice("format", "png|jpeg", "png (the default, exact pixels) or jpeg.")
	    .integer("quality", "The quality of a jpeg picture, 1 to 100 (90 by default).", 1, 100);
}

void replyWithImage(CCtrlCall &call, const QImage &image, CJsonValue result)
{
	const int maxSize = (int)argInt(call, "max_size", 0);
	const QImage picture = fitImage(image, maxSize);
	QString error;
	const CJsonValue ref = attachImage(call, picture, argText(call, "format", "png"), (int)argInt(call, "quality", 90), error);
	if (call.isDone())
		return;
	if (ref.isNull())
	{
		call.fail(toUtf8(error));
		return;
	}
	if (!result.isObject())
		result = CJsonValue::object();
	result.set("image", ref);
	result.set("source_width", image.width());
	result.set("source_height", image.height());
	// image pixels times this are pixels of the source (the view, the window)
	result.set("scale", picture.width() > 0 ? (double)image.width() / (double)picture.width() : 1.0);
	call.reply(result);
}

// ---------------------------------------------------------------------------------------------
// The editor

bool filePath(CEditorCtrl &ctrl, const QString &given, QString &absolute, QString &error)
{
	if (given.isEmpty())
	{
		error = "the path is empty: give an absolute path, or one relative to the graphics folder of the project in use";
		return false;
	}
	const CProject &project = ctrl.window()->project();
	if (!QDir::isAbsolutePath(given) && !project.isValid())
	{
		error = QString("'%1' is relative, and no project is in use yet: give an absolute path (the project is found from the file)").arg(given);
		return false;
	}
	const QString joined = QDir::isAbsolutePath(given) ? given : project.graphics() + "/" + given;
	absolute = CProject::normalisePath(QFileInfo(QDir::cleanPath(joined)).absoluteFilePath());
	return true;
}

bool graphicsPath(CEditorCtrl &ctrl, const QString &given, QString &absolute, QString &error)
{
	const CProject &project = ctrl.window()->project();
	if (!project.isValid())
	{
		error = "no project is in use: open a model first (doc.open), its project is found from it";
		return false;
	}
	if (!filePath(ctrl, given, absolute, error))
		return false;
	if (!project.containsPath(absolute))
	{
		error = QString("'%1' is outside the graphics folder '%2' of the project in use")
		            .arg(QDir::toNativeSeparators(absolute), QDir::toNativeSeparators(project.graphics()));
		return false;
	}
	return true;
}

QString relativeToGraphics(CEditorCtrl &ctrl, const QString &path)
{
	const QString relative = ctrl.window()->project().relativePath(path);
	if (relative.isEmpty() && !ctrl.window()->project().containsPath(path))
		return path;
	return relative;
}

// ---------------------------------------------------------------------------------------------
// The texts of the window while the content is untrusted

namespace {

#ifdef Q_OS_WIN
const Qt::CaseSensitivity PathCase = Qt::CaseInsensitive;
#else
const Qt::CaseSensitivity PathCase = Qt::CaseSensitive;
#endif

bool isSeparator(QChar c)
{
	return c == '/' || c == '\\';
}

/// A character a path written inside a word follows: such a path is no absolute path ("and/or", "shape/a.shape",
/// "https://"); "<" is the start of a closing tag of rich text ("</a>")
bool continuesWord(QChar c)
{
	return c.isLetterOrNumber() || c == '_' || c == '-' || c == '.' || c == ':' || c == '<' || isSeparator(c);
}

/// The length of the prefix of a device path ("\\?\", "\\.\"); 0 when there is none
int devicePrefix(const QString &text, int pos)
{
	if (pos + 3 < text.size() && text[pos] == '\\' && text[pos + 1] == '\\' && (text[pos + 2] == '?' || text[pos + 2] == '.') && text[pos + 3] == '\\')
		return 4;
	return 0;
}

/// The length of the root of an absolute path at pos ("C:\", "\\server", "\\?\C:\", "/folder", "\folder\"), 0 when none starts
/// there
int rootAt(const QString &text, int pos)
{
	const int n = text.size();
	if (pos > 0 && continuesWord(text[pos - 1]))
		return 0;
	if (const int device = devicePrefix(text, pos))
		return device;
	if (pos + 2 < n && text[pos].unicode() < 128 && text[pos].isLetter() && text[pos + 1] == ':' && isSeparator(text[pos + 2]))
		return 3;
	if (pos + 2 < n && isSeparator(text[pos]) && isSeparator(text[pos + 1]) && text[pos + 2].isLetterOrNumber())
		return 2;
	if (pos + 1 < n && text[pos] == '/' && (text[pos + 1].isLetterOrNumber() || text[pos + 1] == '_' || text[pos + 1] == '.'))
		return 1;
	// a path rooted at the drive of the current folder ("\Users\Jan"): a backslash, a name, another backslash in the same word
	if (pos + 1 < n && text[pos] == '\\' && text[pos + 1].isLetterOrNumber())
	{
		for (int i = pos + 1; i < n && !text[i].isSpace(); ++i)
		{
			if (text[i] == '\\')
				return 1;
		}
	}
	return 0;
}

/// A character that ends a path written without quotes: a quote, a character no file name holds, a line's end, or a
/// colon past the drive's
bool endsUnquotedPath(QChar c, int offset)
{
	return c == '\'' || c == '"' || c == '`' || c == '<' || c == '>' || c == '|' || c == '*' || c == '?' || c == '\n' || c == '\r' || c == '\t' || c == ';'
	    || c == ',' || (c == ':' && offset > 1);
}

/// A character after the closing quote of a quoted path: the end of the text, a space, a sentence's punctuation
bool endsQuotedPath(const QString &text, int pos)
{
	return pos >= text.size() || text[pos].isSpace() || QString(".,:;)]}!?").contains(text[pos]);
}

/// Whether a stop of an unquoted path at stop is part of a name: an apostrophe between letters ("Jan's projects"), a comma or
/// a semicolon followed by a word that goes on with a separator ("Client A, Inc\maps")
bool stopInsideName(const QString &text, int stop)
{
	const int n = text.size();
	const QChar c = text[stop];
	if (c == '\'')
		return stop > 0 && text[stop - 1].isLetter() && stop + 1 < n && text[stop + 1].isLetter();
	if (c != ',' && c != ';')
		return false;
	int i = stop + 1;
	while (i < n && text[i] == ' ')
		++i;
	for (; i < n && text[i] != ' ' && text[i] != '\n' && text[i] != '\t' && text[i] != '"' && text[i] != '<' && text[i] != '>'; ++i)
	{
		if (isSeparator(text[i]))
			return true;
	}
	return false;
}

/// Whether a word looks like the name of a file: a name, a dot and an extension of letters or digits ("door.max")
bool looksLikeFileName(const QString &word)
{
	QString w = word;
	while (!w.isEmpty() && QString(".,:;)]}!?").contains(w[w.size() - 1]))
		w.chop(1);
	const int dot = w.lastIndexOf('.');
	if (dot <= 0 || w.size() - dot - 1 < 1 || w.size() - dot - 1 > 8)
		return false;
	for (int i = dot + 1; i < w.size(); ++i)
	{
		if (!w[i].isLetterOrNumber())
			return false;
	}
	return true;
}

/// Where the path that starts at pos ends: at its closing quote when it is quoted; otherwise at the end of the last word
/// before the next stop that holds a separator or looks like a file's name (the words between are the parts of a name with
/// spaces: "secret door.max"), before another path's root, without a sentence's closing character
int pathEnd(const QString &text, int pos)
{
	const int n = text.size();
	const QChar before = pos > 0 ? text[pos - 1] : QChar();
	if (before == '\'' || before == '"' || before == '`')
	{
		// the quote that closes it: one that a space, a punctuation or the end follows ("'E:\Jan's files\a.png' is")
		for (int close = text.indexOf(before, pos); close > pos; close = text.indexOf(before, close + 1))
		{
			if (endsQuotedPath(text, close + 1))
				return close;
		}
	}
	// a device path's prefix ("\\?\") holds characters that end other paths
	const int start = pos + devicePrefix(text, pos);
	int stop = start;
	while (stop < n && (!endsUnquotedPath(text[stop], stop - start) || stopInsideName(text, stop)))
		++stop;
	int end = pos;
	int i = pos;
	while (i < stop)
	{
		int w = i;
		bool separator = false;
		while (w < stop && text[w] != ' ')
		{
			separator = separator || isSeparator(text[w]);
			++w;
		}
		if (i == pos || separator || looksLikeFileName(text.mid(i, w - i)))
			end = w;
		i = w;
		while (i < stop && text[i] == ' ')
			++i;
		if (i < stop && rootAt(text, i) > 0)
			break;
	}
	while (end > pos && QString(".,:;)]}!?").contains(text[end - 1]))
		--end;
	return end;
}

/// The length of place at pos of text (its separators either way, its letter case as the system's paths), when the
/// text there is the place or a path inside it; 0 otherwise
int placeAt(const QString &text, int pos, const QString &place)
{
	if (place.isEmpty() || pos + place.size() > text.size())
		return 0;
	for (int i = 0; i < place.size(); ++i)
	{
		const QChar a = text[pos + i];
		const QChar b = place[i];
		if (isSeparator(b) ? !isSeparator(a) : (PathCase == Qt::CaseInsensitive ? a.toLower() != b.toLower() : a != b))
			return 0;
	}
	// a folder whose name starts with the place's name is another one
	const int end = pos + place.size();
	if (end < text.size() && !isSeparator(text[end]) && !isSeparator(place[place.size() - 1]))
	{
		const QChar next = text[end];
		const bool closes = next == '.' && (end + 1 >= text.size() || text[end + 1].isSpace());
		if (!closes && (next.isLetterOrNumber() || next == '_' || next == '-' || next == '.'))
			return 0;
	}
	return place.size();
}

/// What the rule makes of the places and the graphics folder, cleaned once
struct SRule
{
	QString Inside;
	std::vector<SNamedPlace> Named;
	const NLMTLDOC::CNotedPaths *Noted = nullptr;
};

/// The length of place in path when path is the place or a path below it (its separators either way, its letter case as the
/// system's paths); 0 otherwise: a folder whose name starts with the place's name ("D:\proj" and "D:\project2", "D:\proj old")
/// is another one
int insidePlace(const QString &path, const QString &place)
{
	const int length = placeAt(path, 0, place);
	if (length == 0)
		return 0;
	if (length < path.size() && !isSeparator(path[length]) && !isSeparator(place[place.size() - 1]))
		return 0;
	return length;
}

/// A whole path as the rule gives it: as it is in the graphics folder, a place's name and the rest below it, else the words that
/// say a path outside the graphics folder was there
QString replacePath(const SRule &rule, const QString &path)
{
	// a device path is the path after its prefix ("\\?\C:\...", "\\?\UNC\server\...")
	QString body = path.mid(devicePrefix(path, 0));
	if (body.size() != path.size() && body.startsWith("UNC\\", Qt::CaseInsensitive))
		body = "\\\\" + body.mid(4);
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(body));
	if (!rule.Inside.isEmpty() && (clean.compare(rule.Inside, PathCase) == 0 || clean.startsWith(rule.Inside + "/", PathCase)))
		return path;
	for (const SNamedPlace &p : rule.Named)
	{
		const int length = insidePlace(body, p.Path);
		if (length == 0)
			continue;
		const QString rest = body.mid(length);
		// a way back up out of the place ('..') is no path inside it
		if (rest.contains(".."))
			break;
		return p.Name + rest;
	}
	return QString::fromLatin1("<a path outside the graphics folder>");
}

/// A form of a noted path as the rule gives it (the form and what follows it below the path): as it is when its path is in
/// the graphics folder, or when it is relative to the project and its path in the project (a relative form names no place
/// above the project); else what replacePath makes of the path it stands for (a form of a path elsewhere shows names of folders
/// outside the project)
QString replaceForm(const SRule &rule, const QString &span, const NLMTLDOC::SNotedMatch &match)
{
	const QString path = match.Path + span.mid(match.Length);
	const QString replaced = replacePath(rule, path);
	if (replaced == path)
		return span;
	if (match.Relative && !path.contains(".."))
	{
		for (const SNamedPlace &p : rule.Named)
		{
			if (p.Project && insidePlace(path, p.Path) > 0)
				return span;
		}
	}
	return replaced;
}

/// A text without markup, split into its paths by the paths the window noted (NLMTLDOC::pathInText, shownPathForm) and by the
/// guess together, each whole path then given once as the rule gives it. A noted path is found by its spelling where a path may
/// start and where a name ends, and reaches through the rest of a path that follows it (a path below a noted folder is one
/// path). The guess finds the rest: where a path starts (a drive, a share, a device path, a root, a file: URL) and where it ends
/// (its closing quote, the end of its last part).
QString plainPaths(const SRule &rule, const QString &text)
{
	if (!text.contains(':') && !text.contains('/') && !text.contains('\\'))
		return text;
	QString r;
	r.reserve(text.size());
	int pos = 0;
	while (pos < text.size())
	{
		if (pos > 0 && continuesWord(text[pos - 1]))
		{
			r += text[pos++];
			continue;
		}
		// a file: URL ("file:///C:/Users/Jan%20Boon/a.max"): the path it names, percent encoding and all
		if (text.mid(pos, 5).compare("file:", Qt::CaseInsensitive) == 0)
		{
			// it ends at a space or markup, or at the quote it opened with (an apostrophe inside it is part of a name)
			const QChar quote = pos > 0 && (text[pos - 1] == '\'' || text[pos - 1] == '`') ? text[pos - 1] : QChar('"');
			int end = pos + 5;
			while (end < text.size() && !text[end].isSpace() && text[end] != '"' && text[end] != quote && text[end] != '<' && text[end] != '>')
				++end;
			const QString url = text.mid(pos, end - pos);
			const QString local = QDir::toNativeSeparators(QUrl(url).toLocalFile());
			if (!local.isEmpty())
			{
				const QString replaced = replacePath(rule, local);
				r += replaced == local ? url : replaced;
				pos = end;
				continue;
			}
		}
		const bool rooted = rootAt(text, pos) > 0;
		NLMTLDOC::SNotedMatch match;
		const bool noted = rule.Noted && rule.Noted->match(text, pos, match);
		if (!noted && !rooted)
		{
			r += text[pos++];
			continue;
		}
		// where the path ends: the noted path's end, and as far as the guess reads a path on from there (a sibling folder with a
		// longer name, a file below a noted folder); a form reaches on only through a separator (it is all a label shows)
		int end = noted ? pos + match.Length : pos;
		const bool below = noted && end < text.size() && isSeparator(text[end]);
		if (rooted && (!noted || !match.Form || below))
			end = std::max(end, pathEnd(text, pos));
		else if (below)
			end = std::max(end, pathEnd(text, pos));
		if (rooted && !noted)
		{
			// a path in the graphics folder or a named place reaches at least to the end of the place
			const int graphicsLength = placeAt(text, pos, rule.Inside);
			if (graphicsLength > 0)
				end = std::max(end, pos + graphicsLength);
			for (const SNamedPlace &p : rule.Named)
			{
				const int length = placeAt(text, pos, p.Path);
				if (length > 0)
				{
					end = std::max(end, pos + length);
					break;
				}
			}
		}
		const QString span = text.mid(pos, end - pos);
		r += noted && match.Form ? replaceForm(rule, span, match) : replacePath(rule, span);
		pos = end;
	}
	return r;
}

/// A rich text: its tags as they are but for the values of their attributes (a link's target), the text between the tags as a
/// plain text; the markup is never taken for a path
QString richPaths(const SRule &rule, const QString &text)
{
	QString r;
	int pos = 0;
	while (pos < text.size())
	{
		const int open = text.indexOf('<', pos);
		if (open < 0)
		{
			r += plainPaths(rule, text.mid(pos));
			break;
		}
		r += plainPaths(rule, text.mid(pos, open - pos));
		// the tag, to its '>' outside its quoted values
		int i = open + 1;
		QChar quote;
		int valueStart = -1;
		QString tag = "<";
		for (; i < text.size(); ++i)
		{
			const QChar c = text[i];
			if (!quote.isNull())
			{
				if (c == quote)
				{
					tag += plainPaths(rule, text.mid(valueStart, i - valueStart)) + c;
					quote = QChar();
				}
				continue;
			}
			if (c == '"' || c == '\'')
			{
				quote = c;
				valueStart = i + 1;
				tag += c;
				continue;
			}
			tag += c;
			if (c == '>')
				break;
		}
		if (!quote.isNull())
			tag += plainPaths(rule, text.mid(valueStart));
		r += tag;
		pos = i + 1;
	}
	return r;
}

} // namespace

QString withoutOutsidePaths(const QString &text, const QString &graphics, const std::vector<SNamedPlace> &places, const NLMTLDOC::CNotedPaths *noted)
{
	if (!text.contains(':') && !text.contains('/') && !text.contains('\\'))
		return text;
	SRule rule;
	rule.Inside = graphics.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(graphics));
	// the places, cleaned, the longest first (a place inside another one is named by itself)
	for (const SNamedPlace &p : places)
	{
		if (!p.Path.isEmpty())
			rule.Named.push_back(SNamedPlace { QDir::cleanPath(QDir::fromNativeSeparators(p.Path)), p.Name, p.Project });
	}
	std::stable_sort(rule.Named.begin(), rule.Named.end(), [](const SNamedPlace &a, const SNamedPlace &b) { return a.Path.size() > b.Path.size(); });
	rule.Noted = noted;
	return Qt::mightBeRichText(text) ? richPaths(rule, text) : plainPaths(rule, text);
}

std::vector<SNamedPlace> namedPlaces(CEditorCtrl &ctrl)
{
	std::vector<SNamedPlace> places;
	const auto add = [&places](const QString &path, const char *name) {
		if (!path.isEmpty())
			places.push_back(SNamedPlace { path, QString::fromLatin1(name) });
	};
	CMainWindow *window = ctrl.window();
	CSceneFileCommands *commands = window ? window->fileCommands() : nullptr;
	if (commands)
		add(commands->lastFolder(), "<the export folder>");
	add(NLMTLDOC::exportToolFolder(), "<the folder of the editor>");
	add(QCoreApplication::applicationDirPath(), "<the folder of the editor>");
	add(NLMTLDOC::userFolder(), "<the per-user folder of the editor>");
	add(QDir::tempPath(), "<the temporary folder>");
	add(QDir::homePath(), "<the home folder>");
	if (window && window->project().isValid() && !window->project().root().isEmpty())
		places.push_back(SNamedPlace { window->project().root(), QString::fromLatin1("<the project>"), true });
	return places;
}

QString windowText(CEditorCtrl &ctrl, const QString &text)
{
	// most texts of the window hold no path: those are given without looking for the places
	if (ctrl.isContentTrusted() || text.isEmpty() || (!text.contains(':') && !text.contains('/') && !text.contains('\\')))
		return text;
	CMainWindow *window = ctrl.window();
	const QString graphics = window && window->project().isValid() ? window->project().graphics() : QString();
	return withoutOutsidePaths(text, graphics, namedPlaces(ctrl), &NLMTLDOC::notedPaths());
}

CJsonValue windowJson(CEditorCtrl &ctrl, const QString &text)
{
	return toJson(windowText(ctrl, text));
}

CJsonValue windowJson(CEditorCtrl &ctrl, const QStringList &texts)
{
	CJsonValue a = CJsonValue::array();
	for (const QString &text : texts)
		a.push(windowJson(ctrl, text));
	return a;
}

void failCall(CEditorCtrl &ctrl, CCtrlCall &call, const QString &message, const CJsonValue &details)
{
	call.fail(toUtf8(windowText(ctrl, message)), details);
}

IEditorDocument *callDocument(CEditorCtrl &ctrl, CCtrlCall &call)
{
	// the scene: one is open at a time; a path given names it
	const QString given = argText(call, "path");
	CSessionController *controller = ctrl.controller();
	IEditorDocument *active = controller ? controller->activeDocument() : nullptr;
	if (given.isEmpty())
	{
		if (active)
			return active;
		if (controller && controller->sceneState() == CSessionController::SceneLoading)
			failCall(ctrl, call, QString("'%1' is still loading: wait for its document_opened event, or call doc.open with a timeout").arg(relativeToGraphics(ctrl, controller->scenePath())));
		else
			call.fail("no scene is open: doc.open opens one");
		return nullptr;
	}
	QString absolute;
	QString error;
	if (!filePath(ctrl, given, absolute, error))
	{
		failCall(ctrl, call, error);
		return nullptr;
	}
	if (active && CProject::samePath(active->path(), absolute))
		return active;
	if (ctrl.session()->isLoading(absolute))
		failCall(ctrl, call, QString("'%1' is still loading: wait for its document_opened event, or call doc.open with a timeout").arg(given));
	else if (controller && controller->sceneState() == CSessionController::SceneFailed && CProject::samePath(controller->scenePath(), absolute))
		failCall(ctrl, call, QString("'%1' failed to open: %2").arg(given, controller->sceneDetail()));
	else if (active)
		failCall(ctrl, call, QString("'%1' is not the open scene (%2 is): doc.open opens it in its place").arg(given, relativeToGraphics(ctrl, active->path())));
	else
		failCall(ctrl, call, QString("'%1' is not open: doc.open opens it").arg(given));
	return nullptr;
}

NLMTLDOC::CDocument *docOf(CEditorCtrl &ctrl, IEditorDocument *document)
{
	CDocumentBindingDocument *binding = qobject_cast<CDocumentBindingDocument *>(document);
	Q_UNUSED(ctrl);
	return binding ? binding->document() : nullptr;
}

TMaterialId callMaterial(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *document)
{
	IMaterialList *list = document->materials();
	const CJsonValue &idValue = call.getArgs().get("material");
	if (!idValue.isNull())
	{
		const TMaterialId id = (TMaterialId)idValue.getInt(0);
		SMaterialEntry entry;
		if (!list->entry(id, entry))
		{
			call.fail(NLMISC::toString("the model has no material %u: material.tree lists them", (uint)id));
			return 0;
		}
		return id;
	}
	const QString name = argText(call, "name");
	if (!name.isEmpty())
	{
		// top level first, then the sub-materials, as the window's search
		const QVector<TMaterialId> top = list->topLevel();
		for (TMaterialId id : top)
		{
			SMaterialEntry entry;
			if (list->entry(id, entry) && entry.Name == name)
				return id;
		}
		for (TMaterialId id : top)
		{
			for (const SSubMaterialSlot &slot : list->subMaterials(id))
			{
				SMaterialEntry entry;
				if (slot.Material != 0 && list->entry(slot.Material, entry) && entry.Name == name)
					return slot.Material;
			}
		}
		// then the materials no node uses
		for (TMaterialId id : list->allMaterials())
		{
			SMaterialEntry entry;
			if (list->entry(id, entry) && entry.Name == name)
				return id;
		}
		failCall(ctrl, call, QString("the model has no material named '%1': material.tree lists them").arg(name));
		return 0;
	}
	CSessionController *controller = ctrl.controller();
	if (controller && controller->activeDocument() == document && controller->editedMaterial() != 0)
		return controller->editedMaterial();
	call.fail("no material is selected in the Material panel: give material (an id) or name (material.tree lists them), or select one (material.select)");
	return 0;
}

IMaterialEditTarget *callTarget(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *&document, TMaterialId &id)
{
	document = callDocument(ctrl, call);
	if (!document)
		return nullptr;
	id = callMaterial(ctrl, call, document);
	if (id == 0)
		return nullptr;
	IMaterialEditTarget *target = document->materials()->editTarget(id);
	if (!target)
	{
		SMaterialEntry entry;
		document->materials()->entry(id, entry);
		failCall(ctrl, call, QString("'%1' is a %2: its slots are materials of their own (material.tree gives their ids)").arg(entry.Name, SMaterialEntry::kindName(entry.Kind)));
	}
	return target;
}

bool parseKey(const std::string &name, NLMTL::CParamKey &key)
{
	const std::string::size_type dot = name.find('.');
	NLMTL::TParamId param;
	if (!NLMTL::findParam(name.substr(0, dot), param))
		return false;
	if (dot == std::string::npos)
	{
		key = NLMTL::CParamKey(param);
		return true;
	}
	if (NLMTL::paramInfo(param).Type != NLMTL::ParamTexMap)
		return false;
	NLMTL::TTexField field;
	if (!NLMTL::findTexField(name.substr(dot + 1), field))
		return false;
	key = NLMTL::CParamKey(param, field);
	return true;
}

std::string keyName(const NLMTL::CParamKey &key)
{
	std::string name = NLMTL::paramInfo(key.Param).Name;
	if (key.isTexField())
		name += "." + NLMTL::texFieldInfo(key.Field).Name;
	return name;
}

NLMTL::CParamValue::TType keyType(const NLMTL::CParamKey &key)
{
	return key.isTexField() ? NLMTL::texFieldInfo(key.Field).Type : NLMTL::valueTypeOf(NLMTL::paramInfo(key.Param).Type);
}

CJsonValue valueToJson(const NLMTL::CParamValue &value)
{
	switch (value.type())
	{
	case NLMTL::CParamValue::TypeBool:
		return CJsonValue(value.asBool());
	case NLMTL::CParamValue::TypeInt:
		return CJsonValue((sint32)value.asInt());
	case NLMTL::CParamValue::TypeFloat:
		// as many digits as a float has, not those of its double
		return CJsonValue(QString::number(value.asFloat(), 'g', 7).toDouble());
	case NLMTL::CParamValue::TypeColor: {
		CJsonValue rgb = CJsonValue::array();
		rgb.push(CJsonValue(QString::number(value.asColor().R, 'g', 7).toDouble()));
		rgb.push(CJsonValue(QString::number(value.asColor().G, 'g', 7).toDouble()));
		rgb.push(CJsonValue(QString::number(value.asColor().B, 'g', 7).toDouble()));
		return rgb;
	}
	case NLMTL::CParamValue::TypeString:
		return CJsonValue(value.asString());
	default:
		return CJsonValue();
	}
}

bool valueFromJson(const NLMTL::CParamKey &key, const CJsonValue &json, NLMTL::CParamValue &value, std::string &error)
{
	const std::string name = keyName(key);
	switch (keyType(key))
	{
	case NLMTL::CParamValue::TypeBool:
		if (!json.isBool())
		{
			error = name + " takes true or false";
			return false;
		}
		value = NLMTL::CParamValue::fromBool(json.getBool());
		return true;
	case NLMTL::CParamValue::TypeInt: {
		// a drop-down also takes the text of its item, a texmap kind its keyword
		const std::vector<std::string> &items = key.isTexField() ? NLMTL::texFieldInfo(key.Field).Keywords : NLMTL::paramInfo(key.Param).Items;
		const bool dropDown = key.isTexField() ? !items.empty() : NLMTL::paramInfo(key.Param).isDropDown();
		if (json.isString() && dropDown)
		{
			for (size_t i = 0; i < items.size(); ++i)
			{
				if (items[i] == json.getString())
				{
					// a drop-down stores the item from 1, a texmap kind its index from 0
					value = NLMTL::CParamValue::fromInt(key.isTexField() ? (sint32)i : (sint32)(i + 1));
					return true;
				}
			}
			std::string list;
			for (size_t i = 0; i < items.size(); ++i)
				list += (i ? "\", \"" : "") + items[i];
			error = name + " has no item \"" + json.getString() + "\"; its items are \"" + list + "\"";
			return false;
		}
		const double v = json.getNumber(0.5);
		if (!json.isNumber() || v != std::floor(v) || v < -2147483648.0 || v > 2147483647.0)
		{
			error = name + (dropDown ? " takes a whole number (the item from 1) or the text of an item" : " takes a whole number");
			return false;
		}
		value = NLMTL::CParamValue::fromInt((sint32)v);
		return true;
	}
	case NLMTL::CParamValue::TypeFloat:
		if (!json.isNumber() || std::fabs(json.getNumber()) > 3.0e38)
		{
			error = name + " takes a number";
			return false;
		}
		value = NLMTL::CParamValue::fromFloat((float)json.getNumber());
		return true;
	case NLMTL::CParamValue::TypeColor: {
		bool ok = json.isArray() && json.size() == 3;
		for (uint i = 0; ok && i < 3; ++i)
			ok = json.at(i).isNumber() && std::fabs(json.at(i).getNumber()) <= 1.0e6;
		if (!ok)
		{
			error = name + " takes a color as [red, green, blue], 0 to 1 each";
			return false;
		}
		value = NLMTL::CParamValue::fromColor(NLMTL::CColorF((float)json.at(0).getNumber(), (float)json.at(1).getNumber(), (float)json.at(2).getNumber()));
		return true;
	}
	case NLMTL::CParamValue::TypeString:
		if (!json.isString() || json.getString().size() > 4096)
		{
			error = name + " takes a text of at most 4096 bytes";
			return false;
		}
		value = NLMTL::CParamValue::fromString(json.getString());
		return true;
	default:
		error = name + " is a texture slot, which holds no value of its own: set its fields (" + name + ".uOffset...) or use material.texture";
		return false;
	}
}

CSchema documentArgs(CSchema schema)
{
	return schema.str("path", "The model: relative to the graphics folder, or absolute inside it (the shown one by default).", false, 1024);
}

CSchema materialArgs(CSchema schema)
{
	return documentArgs(schema)
	    .integer("material", "The id of the material (material.tree gives them; the one of the Material panel by default).", 1, 4294967295.0)
	    .str("name", "The material by its name instead of its id: the first of that name, top level first.", false, 256);
}

} // namespace NLMTLCTRL
