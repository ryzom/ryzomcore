/**
 * \file json_checks.h
 * \brief The checks of the values a reader takes from the JSON of a file: a member is taken only when it has the
 * type and the range the reader asks for, and the first that has not is told with its place in the file, its value
 * and its limit.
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

#ifndef NL_GLTF_JSON_CHECKS_H
#define NL_GLTF_JSON_CHECKS_H

#include <nel/misc/types_nl.h>

#include <string>

#include "json_value.h"

namespace NLGLTF {

/// Text of a file for a message of one line: a control character, a byte that is no part of valid UTF-8 and the
/// characters that end a line in Unicode (U+0085, U+2028, U+2029) are written as escapes (\x0A,  ).
std::string printableText(const std::string &text);

/// A value of a file in a message: a number as the file writes it, a text quoted, made printable (printableText) and
/// cut after 64 bytes, true, false, null, "an array of N", "an object".
std::string jsonValueText(const CJsonValue &value);

/// The place of a member in a document, for messages: "<place>.<key>" ("<key>" for the root, an empty place).
std::string jsonPlace(const std::string &place, const char *key);
/// The place of an element of an array: "<place>[<index>]".
std::string jsonPlace(const std::string &place, size_t index);

/**
 * The checks of the values a reader takes from the JSON of a file. Each read takes a member (or an element) only when
 * it has the type and the range asked for; a member that is not there leaves the value as it is, and the reader
 * decides whether it may be absent (required: absent fails). The first value that fails is kept as the problem, in
 * the words "<place> is <value>, and <limit>"; every read after it fails as well, so that a reader stops there and
 * uses nothing of what it read.
 */
class CJsonChecks
{
public:
	CJsonChecks() { }

	bool ok() const { return m_Problem.empty(); }
	/// The first problem; empty while there is none.
	const std::string &problem() const { return m_Problem; }

	/// Keeps the problem when it is the first. Returns false.
	bool fail(const std::string &problem);
	/// "<place> is <value>, and <limit>". Returns false.
	bool fail(const std::string &place, const CJsonValue &value, const std::string &limit);
	/// "<place> is not there, and <limit>". Returns false.
	bool failAbsent(const std::string &place, const std::string &limit);

	/// The member \a key of an object (\a object NULL, or not an object: no member) when it is an object, an array:
	/// NULL when it is not there (and required is false), NULL with the problem when it is of another type.
	const CJsonValue *object(const CJsonValue *object, const std::string &place, const char *key, bool required);
	const CJsonValue *array(const CJsonValue *object, const std::string &place, const char *key, bool required);
	/// An array whose elements are all objects (the "nodes", "meshes" and "materials" of a glTF).
	const CJsonValue *arrayOfObjects(const CJsonValue *object, const std::string &place, const char *key, bool required);

	/// A member that is true or false, a number, a text: the value when it is one, unchanged when absent.
	bool boolean(const CJsonValue *object, const std::string &place, const char *key, bool &value, bool required = false);
	bool number(const CJsonValue *object, const std::string &place, const char *key, double &value, bool required = false);
	bool text(const CJsonValue *object, const std::string &place, const char *key, std::string &value, bool required = false);
	/// A member that is a whole number from \a min to \a max (a number with a fraction, or outside the range, fails).
	/// \a limit: the words of the limit in a message ("a stage of a mesh is from 0 to 7"); empty: "it is a whole number
	/// from <min> to <max>".
	bool integer(const CJsonValue *object, const std::string &place, const char *key, sint64 min, sint64 max, sint64 &value, bool required = false,
	    const std::string &limit = std::string());
	/// An index of an array of \a count entries, named \a what in a message ("the accessors of the file"): a whole
	/// number from 0 to count - 1.
	bool index(const CJsonValue *object, const std::string &place, const char *key, size_t count, const char *what, size_t &value, bool required);

	/// The same of the element \a i of an array (which the caller holds to be one, and i below its size).
	bool booleanAt(const CJsonValue &array, const std::string &place, size_t i, bool &value);
	bool numberAt(const CJsonValue &array, const std::string &place, size_t i, double &value);
	bool textAt(const CJsonValue &array, const std::string &place, size_t i, std::string &value);
	bool integerAt(const CJsonValue &array, const std::string &place, size_t i, sint64 min, sint64 max, sint64 &value, const std::string &limit = std::string());
	bool indexAt(const CJsonValue &array, const std::string &place, size_t i, size_t count, const char *what, size_t &value);

	/// Whether a value is a whole number from min to max, and that number.
	static bool wholeNumber(const CJsonValue &value, sint64 min, sint64 max, sint64 &out);

private:
	bool checkBoolean(const CJsonValue &v, const std::string &place, bool &value);
	bool checkNumber(const CJsonValue &v, const std::string &place, double &value);
	bool checkText(const CJsonValue &v, const std::string &place, std::string &value);
	bool checkInteger(const CJsonValue &v, const std::string &place, sint64 min, sint64 max, sint64 &value, const std::string &limit);
	bool checkIndex(const CJsonValue &v, const std::string &place, size_t count, const char *what, size_t &value);
	/// The member, NULL when absent; false with the problem when absent and required, or after a problem
	bool member(const CJsonValue *object, const std::string &place, const char *key, bool required, const CJsonValue *&value);

	std::string m_Problem;
};

} /* namespace NLGLTF */

#endif /* NL_GLTF_JSON_CHECKS_H */

/* end of file */
