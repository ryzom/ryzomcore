/**
 * \file json_value.h
 * \brief Minimal ordered JSON document model for the NeL glTF toolchain: build, write, parse.
 * Object keys keep insertion order (stable emission), numbers distinguish integer from float
 * (floats emit as %.9g with a forced decimal marker so a float32 value round-trips exactly and
 * downstream typed readers see a floating-point token — see wiki drafts/nel_gltf_extras.md).
 * This is deliberately not a general-purpose JSON library: it supports exactly what the glTF
 * writer (pipeline_max_export_gltf) and the nel-extras glTF reader (mesh_utils) need, with no
 * external dependencies.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_GLTF_JSON_VALUE_H
#define NL_GLTF_JSON_VALUE_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>
#include <utility>

namespace NLGLTF {

class CJsonValue
{
public:
	enum TType { Null, Bool, Int, Double, String, Array, Object };

	CJsonValue() : m_Type(Null), m_Bool(false), m_Int(0), m_Double(0.0) { }
	explicit CJsonValue(TType t) : m_Type(t), m_Bool(false), m_Int(0), m_Double(0.0) { }
	~CJsonValue();

	TType type() const { return m_Type; }
	bool isNull() const { return m_Type == Null; }
	bool isBool() const { return m_Type == Bool; }
	bool isInt() const { return m_Type == Int; }
	bool isNumber() const { return m_Type == Int || m_Type == Double; }
	bool isString() const { return m_Type == String; }
	bool isArray() const { return m_Type == Array; }
	bool isObject() const { return m_Type == Object; }

	// Scalar access (asDouble accepts Int too; asInt accepts an integral Double)
	bool asBool() const { return m_Bool; }
	sint64 asInt() const;
	double asDouble() const;
	float asFloat() const { return (float)asDouble(); }
	const std::string &asString() const { return m_String; }

	// Scalar setup
	void setNull() { clear(); m_Type = Null; }
	void setBool(bool b) { clear(); m_Type = Bool; m_Bool = b; }
	void setInt(sint64 i) { clear(); m_Type = Int; m_Int = i; }
	void setDouble(double d) { clear(); m_Type = Double; m_Double = d; }
	void setString(const std::string &s) { clear(); m_Type = String; m_String = s; }

	// Array access/build. Elements are owned by this value.
	size_t size() const { return m_Type == Array ? m_Array.size() : (m_Type == Object ? m_Object.size() : 0); }
	const CJsonValue *at(size_t i) const { return i < m_Array.size() ? m_Array[i] : nullptr; }
	CJsonValue *push(); // append a new null element, return it
	void pushInt(sint64 i) { push()->setInt(i); }
	void pushDouble(double d) { push()->setDouble(d); }
	void pushString(const std::string &s) { push()->setString(s); }

	// Object access/build. Members are owned by this value; keys keep insertion order.
	// get returns NULL when the key is absent (or this is not an object).
	const CJsonValue *get(const char *key) const;
	CJsonValue *set(const char *key); // add or replace, returns the (new empty) member
	void setBool(const char *key, bool b) { set(key)->setBool(b); }
	void setInt(const char *key, sint64 i) { set(key)->setInt(i); }
	void setDouble(const char *key, double d) { set(key)->setDouble(d); }
	void setString(const char *key, const std::string &s) { set(key)->setString(s); }
	CJsonValue *setArray(const char *key) { CJsonValue *v = set(key); v->clear(); v->m_Type = Array; return v; }
	CJsonValue *setObject(const char *key) { CJsonValue *v = set(key); v->clear(); v->m_Type = Object; return v; }
	CJsonValue *getMutable(const char *key); // NULL when absent
	// Existing object member, or a fresh object member — never clears existing content.
	CJsonValue *ensureObject(const char *key);
	const std::vector<std::pair<std::string, CJsonValue *> > &members() const { return m_Object; }

	// Typed convenience getters with defaults (object only)
	bool getBool(const char *key, bool def) const;
	sint64 getInt(const char *key, sint64 def) const;
	double getDouble(const char *key, double def) const;
	std::string getString(const char *key, const std::string &def) const;

	// Serialization. Floats (Double) are written %.9g with a forced decimal marker; strings are
	// escaped minimally (", \, control chars).
	void write(std::string &out) const;
	// The same values over several lines, for files people read and keep in version control: one
	// object member or array element per line, indented by indent per level, "key": value; an array
	// that holds only numbers, strings, booleans and nulls stays on one line ([1.0, 0.5]); an empty
	// object or array is {} or []. Lines end with '\n'; there is none after the last one.
	void writePretty(std::string &out, const std::string &indent = "  ") const;

	/// The deepest nesting of arrays and objects parse takes (the root value is at depth 0).
	enum
	{
		MaxDepth = 128
	};

	/** Parser strict to RFC 8259, so that a text it accepts is one the glTF patcher
	 *	(gltf_json_patch.h) reads and saves alike: no unescaped control character in a string, a
	 *	string valid UTF-8 (no overlong form, no encoded surrogate, nothing past U+10FFFF), a \u
	 *	escape of a surrogate only as the pair of one character, numbers that fit a finite double,
	 *	a key once in an object (of two of one name, which one counts would be left to the reader:
	 *	refused), no nesting deeper than MaxDepth, no UTF-8 byte order mark before the value (refused, as the
	 *	patcher and the importer refuse it), nothing but white space after it. Returns false on
	 *	anything else, with the reason and the place (line, column and byte) in err, and *this
	 *	empty; *this becomes the root value on success.
	 */
	bool parse(const std::string &in, std::string *err = nullptr);

	void clear();

private:
	CJsonValue(const CJsonValue &);            // non-copyable (owned children)
	CJsonValue &operator=(const CJsonValue &); // non-copyable

	TType m_Type;
	bool m_Bool;
	sint64 m_Int;
	double m_Double;
	std::string m_String;
	std::vector<CJsonValue *> m_Array;
	std::vector<std::pair<std::string, CJsonValue *> > m_Object;

	bool parseValue(const char *&p, const char *end, std::string *err, int depth);
	void writePrettyAt(std::string &out, const std::string &indent, uint depth) const;
};

// %.9g with forced decimal marker — the canonical float-for-JSON formatting of the NeL glTF
// convention (round-trips float32 exactly; the token reads back as a floating-point type). The
// marker is '.' whatever the numeric locale of the process.
std::string formatJsonFloat(float v);

// The same for a double, with the 17 digits that give it back exactly (for messages that quote a
// value of a file; the writer writes floats).
std::string formatJsonDouble(double v);

// Reads one JSON number at p (the strict JSON grammar, no leading '+' or zeros, digits after a '.'
// and in an exponent) and moves p past it. A number without fraction or exponent that fits in 64
// bits is an integer (isInt, intValue), any other a double (doubleValue). The result does not
// depend on the numeric locale of the process. False with the reason in err on a malformed number,
// and on one that does not fit a finite double (1e999).
bool parseJsonNumber(const char *&p, const char *end, bool &isInt, sint64 &intValue, double &doubleValue, std::string *err);

// Reads one JSON string at p (its '"'), the rules of CJsonValue::parse, and moves p past it; the
// decoded text in out when given. False with the reason in err, p at the place of the fault.
bool parseJsonString(const char *&p, const char *end, std::string *out, std::string *err);

// Reads one UTF-8 character at p (as parseJsonString takes it) and moves p past it. False on bytes
// that are not one, p unmoved.
bool decodeUtf8(const char *&p, const char *end, uint32 &cp);

// Whether a text is valid UTF-8 (decodeUtf8 over all of it).
bool isValidUtf8(const std::string &text);

// "line L, column C (byte B)" of a place of a text, from 1 (bytes from 0), for messages.
std::string jsonPlaceOf(const char *begin, const char *pos);

// The deepest nesting of a JSON text: the number of arrays and objects open at once at its deepest place
// ("[[1]]" is 2), counted without parsing it (the brackets in strings are skipped, with their escapes), and
// in deepestAt when given the byte where that depth is first reached. For a reader that bounds the depth
// of a text before another reader parses it (mesh_utils.h, MeshUtilsMaxGltfNesting).
uint jsonNestingDepth(const std::string &text, size_t *deepestAt = nullptr);

} /* namespace NLGLTF */

#endif /* NL_GLTF_JSON_VALUE_H */

/* end of file */
