/**
 * \file gltf_files.cpp
 * \brief The files a glTF names besides itself.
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

#include "gltf_files.h"

#include <QDir>
#include <QFileInfo>

#include <memory>

#include "sidecar.h"

#include "../../nel_gltf/gltf_json_patch.h"
#include "../../nel_gltf/json_value.h"

namespace NLMTLDOC {

namespace {

size_t skipSpace(const std::string &text, size_t pos, size_t end)
{
	while (pos < end && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
		++pos;
	return pos;
}

/// The position after the JSON value at pos (the text is JSON the patcher read); end when it does not end before.
size_t skipValue(const std::string &text, size_t pos, size_t end)
{
	if (pos >= end)
		return end;
	if (text[pos] == '"')
	{
		for (++pos; pos < end; ++pos)
		{
			if (text[pos] == '\\')
				++pos;
			else if (text[pos] == '"')
				return pos + 1;
		}
		return end;
	}
	if (text[pos] == '{' || text[pos] == '[')
	{
		int depth = 0;
		for (; pos < end; ++pos)
		{
			const char c = text[pos];
			if (c == '"')
			{
				pos = skipValue(text, pos, end) - 1;
				continue;
			}
			if (c == '{' || c == '[')
				++depth;
			else if ((c == '}' || c == ']') && --depth == 0)
				return pos + 1;
		}
		return end;
	}
	while (pos < end && text[pos] != ',' && text[pos] != '}' && text[pos] != ']' && text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\r'
	    && text[pos] != '\n')
		++pos;
	return pos;
}

/// Per element of the JSON array at [begin, end), the span of the string of its member "uri"; (0, 0) without one.
void arrayUriSpans(const std::string &text, size_t begin, size_t end, std::vector<std::pair<size_t, size_t>> &spans)
{
	spans.clear();
	size_t pos = skipSpace(text, begin, end);
	if (pos >= end || text[pos] != '[')
		return;
	pos = skipSpace(text, pos + 1, end);
	while (pos < end && text[pos] != ']')
	{
		std::pair<size_t, size_t> span(0, 0);
		const size_t element = pos;
		const size_t after = skipValue(text, element, end);
		if (text[element] == '{')
		{
			size_t p = skipSpace(text, element + 1, after);
			while (p < after && text[p] == '"')
			{
				const size_t keyEnd = skipValue(text, p, after);
				const std::string key = text.substr(p + 1, keyEnd - p - 2);
				p = skipSpace(text, keyEnd, after);
				if (p < after && text[p] == ':')
					p = skipSpace(text, p + 1, after);
				const size_t valueEnd = skipValue(text, p, after);
				if (key == "uri" && p < after && text[p] == '"')
					span = std::make_pair(p, valueEnd);
				p = skipSpace(text, valueEnd, after);
				if (p < after && text[p] == ',')
					p = skipSpace(text, p + 1, after);
			}
		}
		spans.push_back(span);
		pos = skipSpace(text, after, end);
		if (pos < end && text[pos] == ',')
			pos = skipSpace(text, pos + 1, end);
	}
}

/// A "uri" as a relative path, as the readers of the models take it (assimp, the exact route of mesh_export: the text
/// as written, no percent decoding, as the .max converter writes it); false for a data URI or an absolute one.
bool relativePath(const std::string &uri, QString &path)
{
	const QString text = QString::fromUtf8(uri.c_str());
	if (text.startsWith("data:", Qt::CaseInsensitive) || text.contains("://") || text.startsWith('/') || text.startsWith('\\') || text.contains(':'))
		return false;
	path = text;
	return !path.isEmpty();
}

/// A JSON string of a text.
std::string jsonString(const QString &text)
{
	std::string out = "\"";
	const QByteArray utf8 = text.toUtf8();
	for (char c : utf8)
	{
		if (c == '"' || c == '\\')
			out += '\\';
		out += c;
	}
	return out + "\"";
}

/// The relative files of the elements of a root array of a glTF.
bool arrayFiles(const std::string &bytes, const char *member, std::vector<SGltfBufferFile> &files, std::string &error)
{
	files.clear();
	NLGLTF::CGltfExtrasPatch patch;
	std::string json;
	if (!patch.init(bytes, error) || !NLGLTF::gltfJsonText(bytes, json, error))
		return false;
	NLGLTF::CJsonValue root;
	if (!root.parse(json, &error))
		return false;
	const NLGLTF::CJsonValue *array = root.get(member);
	const sint index = patch.root().find(member);
	if (!array || !array->isArray() || index < 0)
		return true;
	std::vector<std::pair<size_t, size_t>> spans;
	arrayUriSpans(patch.json(), patch.root().Members[index].ValueBegin, patch.root().Members[index].ValueEnd, spans);
	for (uint i = 0; i < array->size() && i < spans.size(); ++i)
	{
		const NLGLTF::CJsonValue *uri = array->at(i)->get("uri");
		SGltfBufferFile f;
		if (!uri || !uri->isString() || spans[i].second == 0 || !relativePath(uri->asString(), f.Path))
			continue;
		f.Index = i;
		f.Begin = spans[i].first;
		f.End = spans[i].second;
		files.push_back(f);
	}
	return true;
}

} // namespace

bool gltfBufferFiles(const std::string &bytes, std::vector<SGltfBufferFile> &buffers, std::string &error)
{
	return arrayFiles(bytes, "buffers", buffers, error);
}

QStringList gltfImageFiles(const std::string &bytes)
{
	std::vector<SGltfBufferFile> images;
	std::string error;
	QStringList paths;
	if (arrayFiles(bytes, "images", images, error))
	{
		for (const SGltfBufferFile &i : images)
			paths << i.Path;
	}
	return paths;
}

bool renameGltfBufferFiles(const std::string &bytes, const std::vector<SGltfBufferFile> &buffers, const QStringList &names, std::string &out,
    std::string &error)
{
	NLGLTF::CGltfExtrasPatch patch;
	if (!patch.init(bytes, error))
		return false;
	std::string text = patch.json();
	for (size_t i = buffers.size(); i-- > 0;)
	{
		if ((int)i >= names.size())
			continue;
		// the bare file name, as the .max converter writes it and the readers take it
		text.replace(buffers[i].Begin, buffers[i].End - buffers[i].Begin, jsonString(names[(int)i]));
	}
	return NLGLTF::joinGltfBytes(bytes, patch.container(), text, out, error);
}

QStringList copyBufferNames(const std::vector<SGltfBufferFile> &buffers, const QString &stem)
{
	QStringList names;
	for (size_t i = 0; i < buffers.size(); ++i)
	{
		const QString suffix = QFileInfo(buffers[i].Path).suffix().isEmpty() ? QString("bin") : QFileInfo(buffers[i].Path).suffix();
		names << (buffers.size() == 1 ? QString("%1.%2").arg(stem, suffix) : stem + "_" + QString::number(i) + "." + suffix);
	}
	return names;
}

namespace {

bool samePath(const QString &a, const QString &b)
{
	const QString x = QDir::cleanPath(QDir::fromNativeSeparators(a));
	const QString y = QDir::cleanPath(QDir::fromNativeSeparators(b));
#ifdef Q_OS_WIN
	return x.compare(y, Qt::CaseInsensitive) == 0;
#else
	return x == y;
#endif
}

QString readOnlyText(const QString &file)
{
	return QString("'%1' is read-only: make it writable (or check it out), then save again.").arg(QDir::toNativeSeparators(file));
}

/// Another glTF of the folder (besides except) that names file as one of its buffers or images; empty when none does.
QString otherModelUsing(const QString &folder, const QString &file, const QString &except)
{
	const QStringList models = QDir(folder).entryList(QStringList() << "*.gltf" << "*.glb", QDir::Files);
	for (const QString &model : models)
	{
		const QString path = QDir(folder).filePath(model);
		if (samePath(path, except))
			continue;
		std::string bytes, error;
		std::vector<SGltfBufferFile> buffers;
		if (!readFileBytes(path.toUtf8().constData(), bytes) || !gltfBufferFiles(bytes, buffers, error))
			continue;
		QStringList used = gltfImageFiles(bytes);
		for (const SGltfBufferFile &b : buffers)
			used << b.Path;
		for (const QString &u : used)
		{
			if (samePath(QDir(folder).filePath(u), file))
				return model;
		}
	}
	return QString();
}

} // namespace

bool writeGltfCopyFiles(const std::string &bytes, const QString &sourceFolder, const QString &target,
    const std::function<bool(const QString &file, QString &why)> &allow, QStringList &written, QString &error)
{
	written.clear();
	const QFileInfo targetInfo(target);
	const QString targetFolder = targetInfo.absolutePath();
	if (isSidecarFileName(target.toUtf8().constData()))
	{
		error = QString("'%1' is the name of a sidecar ('<model>.nel.gltf'), which belongs to a model and is never one: choose another name.").arg(targetInfo.fileName());
		return false;
	}
	if (targetInfo.exists() && !targetInfo.isWritable())
	{
		error = readOnlyText(target);
		return false;
	}
	// a sidecar beside the target would override the data written into it
	const QString sidecar = QString::fromUtf8(sidecarPathOf(target.toUtf8().constData()).c_str());
	if (QFileInfo::exists(sidecar))
	{
		error = QString("A sidecar '%1' lies beside '%2': its entries would override the NeL data written into the glTF. Choose another name, or move "
		                "the sidecar away first.")
		            .arg(QFileInfo(sidecar).fileName(), targetInfo.fileName());
		return false;
	}
	std::vector<SGltfBufferFile> buffers;
	std::string err;
	if (!gltfBufferFiles(bytes, buffers, err))
	{
		error = QString("The glTF does not read back (%1).").arg(QString::fromUtf8(err.c_str()));
		return false;
	}
	const QStringList names = copyBufferNames(buffers, targetInfo.completeBaseName());
	std::vector<std::string> content(buffers.size());
	QStringList froms;
	for (size_t i = 0; i < buffers.size(); ++i)
		froms << QDir::cleanPath(QDir(sourceFolder).filePath(buffers[i].Path));
	// the buffers of the glTF the target replaces (asked for): their files may be replaced with it, no other file
	QStringList replaceable;
	if (targetInfo.exists())
	{
		std::string old;
		std::vector<SGltfBufferFile> oldBuffers;
		std::string oldError;
		if (readFileBytes(target.toUtf8().constData(), old) && gltfBufferFiles(old, oldBuffers, oldError))
		{
			for (const SGltfBufferFile &b : oldBuffers)
				replaceable << QDir::cleanPath(QDir(targetFolder).filePath(b.Path));
		}
	}
	QStringList places;
	for (size_t i = 0; i < buffers.size(); ++i)
	{
		const QString &from = froms[(int)i];
		const QString to = QDir(targetFolder).filePath(names[(int)i]);
		for (const QString &source : froms)
		{
			if (samePath(to, source))
			{
				error = QString("The buffer '%1' of the copy would replace a buffer it is copied from: choose another name.").arg(names[(int)i]);
				return false;
			}
		}
		if (QFileInfo::exists(to))
		{
			bool own = false;
			for (const QString &r : replaceable)
				own = own || samePath(r, to);
			if (!own)
			{
				error = QString("'%1' lies beside the target and is no buffer of the file it replaces: choose another name, or move it away first.").arg(names[(int)i]);
				return false;
			}
			// a buffer the replaced glTF shares with another model of the folder stays that model's
			const QString other = otherModelUsing(targetFolder, to, target);
			if (!other.isEmpty())
			{
				error = QString("'%1' is also a file of the model '%2' beside the target: replacing it would change that model. Choose another name.")
				            .arg(names[(int)i], other);
				return false;
			}
		}
		QString why;
		if (allow && !allow(from, why))
		{
			error = QString("The buffer '%1' of the glTF is not copied: %2.").arg(buffers[i].Path, why);
			return false;
		}
		if (!readFileBytes(from.toUtf8().constData(), content[i]))
		{
			error = QString("The buffer '%1' of the glTF cannot be read: check that it is there and not locked, then save again.").arg(QDir::toNativeSeparators(from));
			return false;
		}
		if (samePath(to, target))
		{
			error = QString("The buffer '%1' of the copy would replace the copy itself: choose another name.").arg(names[(int)i]);
			return false;
		}
		const QFileInfo place(to);
		if (place.exists() && !place.isWritable())
		{
			error = readOnlyText(to);
			return false;
		}
		places << to;
	}
	std::string out;
	if (!renameGltfBufferFiles(bytes, buffers, names, out, err))
	{
		error = QString("The glTF cannot be written: %1.").arg(QString::fromUtf8(err.c_str()));
		return false;
	}
	// written beside, then in place: the buffers, then the glTF
	std::vector<std::unique_ptr<CTempBeside>> temps;
	for (size_t i = 0; i < buffers.size(); ++i)
	{
		temps.push_back(std::unique_ptr<CTempBeside>(new CTempBeside()));
		if (!temps.back()->write(places[(int)i].toUtf8().constData(), content[i], err))
		{
			error = QString::fromUtf8(err.c_str());
			return false;
		}
	}
	CTempBeside model;
	if (!model.write(target.toUtf8().constData(), out, err))
	{
		error = QString::fromUtf8(err.c_str());
		return false;
	}
	for (size_t i = 0; i < temps.size(); ++i)
	{
		if (!temps[i]->replace(err))
		{
			error = QString::fromUtf8(err.c_str()) + (written.isEmpty() ? QString() : QString(" Written before it: %1.").arg(written.join(", ")));
			return false;
		}
		written << places[(int)i];
	}
	if (!model.replace(err))
	{
		error = QString::fromUtf8(err.c_str()) + (written.isEmpty() ? QString() : QString(" Its buffers were written beside it: %1.").arg(written.join(", ")));
		return false;
	}
	written.prepend(target);
	// what is on disk is what was written
	std::string back;
	if (!readFileBytes(target.toUtf8().constData(), back) || back != out)
	{
		error = QString("'%1' does not hold what was written after the save: check the disk and save again.").arg(QDir::toNativeSeparators(target));
		return false;
	}
	for (size_t i = 0; i < buffers.size(); ++i)
	{
		if (!readFileBytes(places[(int)i].toUtf8().constData(), back) || back != content[i])
		{
			error = QString("'%1' does not hold what was written after the save: check the disk and save again.").arg(QDir::toNativeSeparators(places[(int)i]));
			return false;
		}
	}
	return true;
}

} /* namespace NLMTLDOC */

/* end of file */
