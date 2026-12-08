/**
 * \file json_checks.cpp
 * \brief See json_checks.h.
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

#include <nel/misc/types_nl.h>

#include "json_checks.h"

#include <nel/misc/common.h>

namespace NLGLTF {

std::string printableText(const std::string &text)
{
	const bool utf8 = isValidUtf8(text);
	std::string res;
	for (size_t i = 0; i < text.size(); ++i)
	{
		const unsigned char c = (unsigned char)text[i];
		if (c < 0x20 || c == 0x7F || (!utf8 && c >= 0x80))
		{
			res += NLMISC::toString("\\x%02X", (uint)c);
		}
		else if (utf8 && c == 0xC2 && i + 1 < text.size() && (unsigned char)text[i + 1] == 0x85)
		{
			res += "\\u0085";
			++i;
		}
		else if (utf8 && c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0x80
		    && ((unsigned char)text[i + 2] == 0xA8 || (unsigned char)text[i + 2] == 0xA9))
		{
			res += (unsigned char)text[i + 2] == 0xA8 ? "\\u2028" : "\\u2029";
			i += 2;
		}
		else
		{
			res += (char)c;
		}
	}
	return res;
}

std::string jsonValueText(const CJsonValue &value)
{
	switch (value.type())
	{
	case CJsonValue::Null:
		return "null";
	case CJsonValue::Bool:
		return value.asBool() ? "true" : "false";
	case CJsonValue::Int:
		return NLMISC::toString("%" NL_I64 "d", value.asInt());
	case CJsonValue::Double:
		return formatJsonDouble(value.asDouble());
	case CJsonValue::String: {
		// at most 64 bytes, cut before a byte that continues a character
		const std::string &s = value.asString();
		size_t end = s.size() > 64 ? 64 : s.size();
		while (end < s.size() && end > 0 && ((unsigned char)s[end] & 0xC0) == 0x80)
			--end;
		return "'" + printableText(s.substr(0, end)) + (end < s.size() ? "...'" : "'");
	}
	case CJsonValue::Array:
		return NLMISC::toString("an array of %u", (uint)value.size());
	case CJsonValue::Object:
		return "an object";
	}
	return "a value";
}

std::string jsonPlace(const std::string &place, const char *key)
{
	return place.empty() ? std::string(key) : place + "." + key;
}

std::string jsonPlace(const std::string &place, size_t index)
{
	return place + NLMISC::toString("[%u]", (uint)index);
}

bool CJsonChecks::fail(const std::string &problem)
{
	if (m_Problem.empty())
		m_Problem = problem;
	return false;
}

bool CJsonChecks::fail(const std::string &place, const CJsonValue &value, const std::string &limit)
{
	return fail(place + " is " + jsonValueText(value) + ", and " + limit);
}

bool CJsonChecks::failAbsent(const std::string &place, const std::string &limit)
{
	return fail(place + " is not there, and " + limit);
}

bool CJsonChecks::member(const CJsonValue *object, const std::string &place, const char *key, bool required, const CJsonValue *&value)
{
	value = object ? object->get(key) : NULL;
	if (!ok())
		return false;
	if (!value && required)
		return failAbsent(jsonPlace(place, key), "a glTF of the converter has it");
	return true;
}

const CJsonValue *CJsonChecks::object(const CJsonValue *object, const std::string &place, const char *key, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v) || !v)
		return NULL;
	if (!v->isObject())
	{
		fail(jsonPlace(place, key), *v, "it is an object in a glTF of the converter");
		return NULL;
	}
	return v;
}

const CJsonValue *CJsonChecks::array(const CJsonValue *object, const std::string &place, const char *key, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v) || !v)
		return NULL;
	if (!v->isArray())
	{
		fail(jsonPlace(place, key), *v, "it is an array in a glTF of the converter");
		return NULL;
	}
	return v;
}

const CJsonValue *CJsonChecks::arrayOfObjects(const CJsonValue *object, const std::string &place, const char *key, bool required)
{
	const CJsonValue *v = array(object, place, key, required);
	for (size_t i = 0; v && i < v->size(); ++i)
	{
		if (!v->at(i)->isObject())
		{
			fail(jsonPlace(jsonPlace(place, key), i), *v->at(i), "each element is an object in a glTF of the converter");
			return NULL;
		}
	}
	return v;
}

bool CJsonChecks::checkBoolean(const CJsonValue &v, const std::string &place, bool &value)
{
	if (!v.isBool())
		return fail(place, v, "it is true or false in a glTF of the converter");
	value = v.asBool();
	return true;
}

bool CJsonChecks::checkNumber(const CJsonValue &v, const std::string &place, double &value)
{
	if (!v.isNumber())
		return fail(place, v, "it is a number in a glTF of the converter");
	value = v.asDouble();
	return true;
}

bool CJsonChecks::checkText(const CJsonValue &v, const std::string &place, std::string &value)
{
	if (!v.isString())
		return fail(place, v, "it is a text in a glTF of the converter");
	value = v.asString();
	return true;
}

bool CJsonChecks::wholeNumber(const CJsonValue &value, sint64 min, sint64 max, sint64 &out)
{
	if (value.isInt())
	{
		if (value.asInt() < min || value.asInt() > max)
			return false;
		out = value.asInt();
		return true;
	}
	if (!value.isNumber())
		return false;
	// (the range first: the conversion of a number outside it is undefined)
	const double d = value.asDouble();
	if (!(d >= (double)min && d <= (double)max) || d != (double)(sint64)d)
		return false;
	out = (sint64)d;
	return out >= min && out <= max;
}

bool CJsonChecks::checkInteger(const CJsonValue &v, const std::string &place, sint64 min, sint64 max, sint64 &value, const std::string &limit)
{
	if (!wholeNumber(v, min, max, value))
		return fail(place, v, limit.empty() ? NLMISC::toString("it is a whole number from %" NL_I64 "d to %" NL_I64 "d", min, max) : limit);
	return true;
}

bool CJsonChecks::checkIndex(const CJsonValue &v, const std::string &place, size_t count, const char *what, size_t &value)
{
	sint64 i = 0;
	if (count == 0)
		return fail(place, v, std::string(what) + " are none");
	if (!wholeNumber(v, 0, (sint64)count - 1, i))
		return fail(place, v, NLMISC::toString("%s are %u: it is a whole number from 0 to %u", what, (uint)count, (uint)(count - 1)));
	value = (size_t)i;
	return true;
}

bool CJsonChecks::boolean(const CJsonValue *object, const std::string &place, const char *key, bool &value, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v))
		return false;
	return !v || checkBoolean(*v, jsonPlace(place, key), value);
}

bool CJsonChecks::number(const CJsonValue *object, const std::string &place, const char *key, double &value, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v))
		return false;
	return !v || checkNumber(*v, jsonPlace(place, key), value);
}

bool CJsonChecks::text(const CJsonValue *object, const std::string &place, const char *key, std::string &value, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v))
		return false;
	return !v || checkText(*v, jsonPlace(place, key), value);
}

bool CJsonChecks::integer(const CJsonValue *object, const std::string &place, const char *key, sint64 min, sint64 max, sint64 &value, bool required,
    const std::string &limit)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v))
		return false;
	return !v || checkInteger(*v, jsonPlace(place, key), min, max, value, limit);
}

bool CJsonChecks::index(const CJsonValue *object, const std::string &place, const char *key, size_t count, const char *what, size_t &value, bool required)
{
	const CJsonValue *v;
	if (!member(object, place, key, required, v))
		return false;
	return !v || checkIndex(*v, jsonPlace(place, key), count, what, value);
}

bool CJsonChecks::booleanAt(const CJsonValue &array, const std::string &place, size_t i, bool &value)
{
	return ok() && checkBoolean(*array.at(i), jsonPlace(place, i), value);
}

bool CJsonChecks::numberAt(const CJsonValue &array, const std::string &place, size_t i, double &value)
{
	return ok() && checkNumber(*array.at(i), jsonPlace(place, i), value);
}

bool CJsonChecks::textAt(const CJsonValue &array, const std::string &place, size_t i, std::string &value)
{
	return ok() && checkText(*array.at(i), jsonPlace(place, i), value);
}

bool CJsonChecks::integerAt(const CJsonValue &array, const std::string &place, size_t i, sint64 min, sint64 max, sint64 &value, const std::string &limit)
{
	return ok() && checkInteger(*array.at(i), jsonPlace(place, i), min, max, value, limit);
}

bool CJsonChecks::indexAt(const CJsonValue &array, const std::string &place, size_t i, size_t count, const char *what, size_t &value)
{
	return ok() && checkIndex(*array.at(i), jsonPlace(place, i), count, what, value);
}

} /* namespace NLGLTF */

/* end of file */
