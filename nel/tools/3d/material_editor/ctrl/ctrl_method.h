/**
 * \file ctrl_method.h
 * \brief The methods of the control endpoint of the NeL Material Editor: their argument schemas with
 * the bounds that are checked before a method runs, the rules every method shares, and the helpers
 * the method groups use (paths, documents, materials, values, pictures).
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

#ifndef NL_MATERIAL_EDITOR_CTRL_METHOD_H
#define NL_MATERIAL_EDITOR_CTRL_METHOD_H

#include <QImage>
#include <QString>
#include <QStringList>

#include <nel/misc/ctrl_endpoint.h>
#include <nel/misc/json.h>

#include "ui/edit_interfaces.h"

#include <functional>
#include <string>
#include <vector>

class IEditorDocument;
class IMaterialEditTarget;

namespace NLMTLDOC {
class CDocument;
class CNotedPaths;
struct SProblem;
}

namespace NLMTLCTRL {

class CEditorCtrl;

/// The JSON schema of the arguments of a method, as CCtrlSchema writes it, with the bounds of every
/// number, the most items of a list and the longest text: the endpoint refuses a call outside them
/// before the method runs, so a method reads its arguments as the schema says.
class CSchema
{
public:
	CSchema();

	CSchema &str(const char *name, const char *description, bool required = false, uint maxLength = 4096);
	CSchema &integer(const char *name, const char *description, double minimum, double maximum, bool required = false);
	CSchema &number(const char *name, const char *description, double minimum, double maximum, bool required = false);
	CSchema &boolean(const char *name, const char *description, bool required = false);
	/// A string out of a list, given as "a|b|c"
	CSchema &choice(const char *name, const char *values, const char *description, bool required = false);
	CSchema &strings(const char *name, const char *description, uint maxItems, bool required = false);
	/// A list of numbers, each within the bounds
	CSchema &numbers(const char *name, const char *description, uint minItems, uint maxItems, double minimum, double maximum, bool required = false);
	/// A list whose items the method reads itself (objects, or values of several types)
	CSchema &list(const char *name, const char *description, uint maxItems, bool required = false);
	/// An object whose members the method reads itself
	CSchema &object(const char *name, const char *description, bool required = false);
	/// A value of the type the method reads (a parameter value: a boolean, a number, a colour as a list)
	CSchema &value(const char *name, const char *description, bool required = false);

	const NLMISC::CJsonValue &json() const { return m_Schema; }

private:
	CSchema &add(const char *name, const NLMISC::CJsonValue &property, bool required);
	NLMISC::CJsonValue m_Schema;
};

/// Whether arguments fit a schema: names it has, values of their type within their bounds (numbers
/// finite), required ones there. False with the error naming the argument and what it must be.
bool checkArgs(const NLMISC::CJsonValue &args, const NLMISC::CJsonValue &schema, const std::string &method, std::string &error);

/// How a method runs (a mask).
enum TMethodFlag
{
	/// Changes nothing: any connection may call it, without the lease.
	MethodReadOnly = 0x1,
	/// Writes model files, drops unsaved edits, or reaches every control of the window: only while the
	/// content of the endpoint is trusted (--ctrl-trusted), as untrusted content could steer a session to it.
	MethodPrivileged = 0x2,
	/// Runs while a modal dialog is open (it answers the dialog, or only reads). The others, as the
	/// controls of the window behind such a dialog, refuse then with its title.
	MethodWithDialog = 0x4
};

typedef std::function<void(NLMISC::CCtrlCall &call)> TStep;

/// A method of the editor: its arguments are checked against its schema, then the shared rules, then
/// the step runs. Every step runs on the GUI thread, from the endpoint's update.
class CMethod : public NLMISC::ICtrlMethod
{
public:
	CMethod(CEditorCtrl *ctrl, const std::string &name, const std::string &description, const CSchema &schema, uint flags, const TStep &call,
	    const TStep &poll = TStep(), const TStep &cancel = TStep());

	void call(NLMISC::CCtrlCall &call) override;
	void poll(NLMISC::CCtrlCall &call) override;
	void cancel(NLMISC::CCtrlCall &call) override;

private:
	CEditorCtrl *m_Ctrl;
	uint m_Flags;
	TStep m_Call;
	TStep m_Poll;
	TStep m_Cancel;
};

/// Adds a method to the endpoint of the editor.
void addMethod(CEditorCtrl &ctrl, const std::string &name, const std::string &description, const CSchema &schema, uint flags, const TStep &call,
    const TStep &poll = TStep(), const TStep &cancel = TStep());

/// What a polled call keeps between its steps.
template <class T>
class CCallState : public NLMISC::ICtrlCallData
{
public:
	T Value;
};

template <class T>
T &callState(NLMISC::CCtrlCall &call)
{
	CCallState<T> *state = static_cast<CCallState<T> *>(call.getData());
	if (!state)
	{
		state = new CCallState<T>();
		call.setData(state);
	}
	return state->Value;
}

// ---------------------------------------------------------------------------------------------
// Values

std::string toUtf8(const QString &text);
QString fromUtf8(const std::string &text);
NLMISC::CJsonValue toJson(const QString &text);
NLMISC::CJsonValue toJson(const QStringList &list);

/// The argument of a name, as the schema checked it
QString argText(const NLMISC::CCtrlCall &call, const char *name, const QString &defaultValue = QString());
sint64 argInt(const NLMISC::CCtrlCall &call, const char *name, sint64 defaultValue);
double argNumber(const NLMISC::CCtrlCall &call, const char *name, double defaultValue);
bool argBool(const NLMISC::CCtrlCall &call, const char *name, bool defaultValue);

/// A picture as a data frame of the answer: PNG, or JPEG with a quality; the reference to put in
/// the result carries the size. A null reference when it cannot be encoded, with the error (the
/// call is not failed here).
NLMISC::CJsonValue attachImage(NLMISC::CCtrlCall &call, const QImage &image, const QString &format, int quality, QString &error);
/// The picture scaled down so its longer side is at most maxSize (0 keeps it), smoothly.
QImage fitImage(const QImage &image, int maxSize);
/// The schema arguments of a picture: max_size, format, quality.
CSchema imageArgs(CSchema schema = CSchema());
/// Encodes a picture as the arguments of imageArgs say and answers with it in "image" of result;
/// fails the call with the reason otherwise.
void replyWithImage(NLMISC::CCtrlCall &call, const QImage &image, NLMISC::CJsonValue result);

// ---------------------------------------------------------------------------------------------
// The editor

/// A path given to a method: absolute, or relative to the graphics folder of the project in use. False with
/// the error (a relative path without a project).
bool filePath(CEditorCtrl &ctrl, const QString &given, QString &absolute, QString &error);
/// The same, and it must lie in the graphics folder of the project in use (a texture of a material). False
/// with the error.
bool graphicsPath(CEditorCtrl &ctrl, const QString &given, QString &absolute, QString &error);
/// The path of a file relative to the graphics folder, or the path itself outside it.
QString relativeToGraphics(CEditorCtrl &ctrl, const QString &path);

/// A place on disk that the texts of an endpoint with untrusted content name instead of giving: its path and its name ("<the export
/// folder>").
struct SNamedPlace
{
	QString Path;
	QString Name;
	/// The project: a form of a path in it that is relative to it (CProject::displayPath) is given as it is.
	bool Project = false;
};
/// text without the places on disk outside the graphics folder: every absolute path in it that lies in graphics stays as it is;
/// one in a named place becomes the name of the place and the rest of the path below it (the longest place first); any other
/// becomes "<a path outside the graphics folder>". Separators either way, the letter case as the system compares paths. The
/// text is first split into its whole paths, by the paths and forms noted (the window wrote them through NLMTLDOC::pathInText
/// and shownPathForm: found by their spelling where a path may start and a name ends, reaching on through the rest of a path
/// below them) and by a guess where a path starts (a drive, a share, a device path, a root, a file: URL) and ends (its closing
/// quote, or the end of its last part) together; each whole path is then judged once (a noted form by the path it stands
/// for). A rich text keeps its markup: its tags are no paths, the values of their attributes and the text between them are read
/// as above.
QString withoutOutsidePaths(const QString &text, const QString &graphics, const std::vector<SNamedPlace> &places,
    const NLMTLDOC::CNotedPaths *noted = nullptr);
/// The places the endpoint names: the folder of the window's last export, the folder of the editor (its tools), the
/// per-user folder (settings, log, caches), the temporary folder, the home folder, the project in use.
std::vector<SNamedPlace> namedPlaces(CEditorCtrl &ctrl);
/// A text of the window as the endpoint gives it: as it is while its content is trusted, withoutOutsidePaths otherwise (a
/// session that untrusted content steers would carry the machine's places elsewhere; README.md, Trusted content). Every
/// text of the window an answer or an event gives goes through it: the status line and its error, the
/// results, notes, messages and refusals of the commands, the texts of the view's calculations, the words of a dialog and
/// the texts and tooltips of the widgets.
QString windowText(CEditorCtrl &ctrl, const QString &text);
NLMISC::CJsonValue windowJson(CEditorCtrl &ctrl, const QString &text);
NLMISC::CJsonValue windowJson(CEditorCtrl &ctrl, const QStringList &texts);
/// Fails the call with a message, which goes through windowText (a refusal often says what a command of the window said),
/// and what is known about it.
void failCall(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call, const QString &message, const NLMISC::CJsonValue &details = NLMISC::CJsonValue());

/// The open scene: the call's "path" (relative to the graphics folder or absolute) must name it when given;
/// null after failing the call with the reason.
IEditorDocument *callDocument(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call);
/// The document model behind an open document; null for a document of another session (tests).
NLMTLDOC::CDocument *docOf(CEditorCtrl &ctrl, IEditorDocument *document);
/// The material of the call's "material" (an id) or "name" (the first material of that name, top
/// level first), else the one of the Material panel; 0 after failing the call with the reason.
TMaterialId callMaterial(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call, IEditorDocument *document);
/// The edit target of the call's material; null after failing the call (a Multi/Sub-Object has none).
IMaterialEditTarget *callTarget(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call, IEditorDocument *&document, TMaterialId &id);

/// A catalogue key by its name: a script parameter ("cDiffuse") or "<texture parameter>.<field>"
/// ("tTexture_1.uOffset"). False when there is none.
bool parseKey(const std::string &name, NLMTL::CParamKey &key);
std::string keyName(const NLMTL::CParamKey &key);
/// The value type of a key
NLMTL::CParamValue::TType keyType(const NLMTL::CParamKey &key);
/// A parameter value as JSON: a boolean, a number, [r, g, b] for a colour, a string.
NLMISC::CJsonValue valueToJson(const NLMTL::CParamValue &value);
/// A JSON value of the type of a key: true/false, a number (a whole number for an integer), a
/// colour as [r, g, b] in 0..1, a string; a drop-down also takes the text of its item. False with
/// the error saying what the key takes.
bool valueFromJson(const NLMTL::CParamKey &key, const NLMISC::CJsonValue &json, NLMTL::CParamValue &value, std::string &error);

/// The schema argument "path" of the methods on a document, and "material" and "name" of the ones on
/// a material.
CSchema documentArgs(CSchema schema = CSchema());
CSchema materialArgs(CSchema schema = CSchema());

/// The scene as app.state and doc.open give it: its path, state (loading with its stage, open, failed with
/// the reason), kind, unsaved edits, why it is read-only; null without one
NLMISC::CJsonValue sceneJson(CEditorCtrl &ctrl);
/// Messages of a document or a material: severity, text, remedy, the key and the file they are about (texts of the
/// window: windowText)
NLMISC::CJsonValue messagesJson(CEditorCtrl &ctrl, const std::vector<NLMTLDOC::SProblem> &messages);

// ---------------------------------------------------------------------------------------------
// The method groups

void registerAppMethods(CEditorCtrl &ctrl);
void registerProjectMethods(CEditorCtrl &ctrl);
void registerDocMethods(CEditorCtrl &ctrl);
void registerMaterialMethods(CEditorCtrl &ctrl);
void registerSceneMethods(CEditorCtrl &ctrl);
/// node.catalogue, node.get, node.set, node.reset (ctrl_node.cpp)
void registerNodeMethods(CEditorCtrl &ctrl);
void registerViewMethods(CEditorCtrl &ctrl);
void registerUiMethods(CEditorCtrl &ctrl);
/// doc.save_as, doc.save_nel_data, doc.export_plan, doc.export, doc.export_state, doc.export_cancel (ctrl_export.cpp)
void registerExportMethods(CEditorCtrl &ctrl);
/// The export or Save As glTF that runs or ran last, as doc.export_state and app.state give it
NLMISC::CJsonValue exportStateJson(CEditorCtrl &ctrl);
/// The Messages tab under the view, as app.messages, app.state and the event messages_changed give it: the scene they are of,
/// the counts, whether the tab is open, and at most max of its lines (none for 0) with what each is about (texts of the window:
/// windowText)
NLMISC::CJsonValue messagesTabJson(CEditorCtrl &ctrl, int max);

} // namespace NLMTLCTRL

#endif // NL_MATERIAL_EDITOR_CTRL_METHOD_H
