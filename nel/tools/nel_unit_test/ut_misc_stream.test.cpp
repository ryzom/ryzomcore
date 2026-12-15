// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include <nel/misc/stream.h>
#include <nel/misc/bit_mem_stream.h>

using std::string;

// The following line is known to crash in a Ryzom service
NLMISC::CBitMemStream globalBms(false, 2048); // global to avoid reallocation

// Test suite for stream based classes
// ! not complete at all at time of writing !
class CUTMiscStreamTest : public testing::Test
{
};

TEST_F(CUTMiscStreamTest, preallocatedBitStream)
{
	NLMISC::CBitMemStream localBms(false, 2048); // global to avoid reallocation
}

TEST_F(CUTMiscStreamTest, copyOnWrite)
{
	// test the copy on write strategy in the mem stream (and derived) class.
	// The point is to be able to copy a mem stream (e.g a NLNET::CMessage)
	// but to do not copy the stream buffer.
	// If more than one stream use the same buffer, any attempt to
	// modifye the buffer content while lead to a buffer duplication

	NLMISC::CMemStream s1;
	NLMISC::CMemStream s2;
	NLMISC::CMemStream s3;

	uint32 i = 1;
	s1.serial(i);

	s2 = s1;
	s3 = s2;

	EXPECT_EQ(s1.buffer(), s2.buffer());
	EXPECT_EQ(s1.buffer(), s3.buffer());

	// change s1
	s1.serial(i);
	EXPECT_NE(s1.buffer(), s2.buffer());
	EXPECT_EQ(s2.buffer(), s3.buffer());

	s2.invert();
	s3 = s2;

	EXPECT_EQ(s2.buffer(), s3.buffer());

	s2.serial(i);

	EXPECT_EQ(s2.buffer(), s3.buffer());
}

enum TEnum
{
	e_a,
	e_b,
	e_c,
	e_d
};

TEST_F(CUTMiscStreamTest, constAndStream)
{
	// check that we can serialize with const stream or const object

	NLMISC::CMemStream s1;
	NLMISC::IStream &is1 = s1;

	const string str("toto");
	const uint32 i(1234546);
	const TEnum e(e_a);
	string str2("titi");
	uint32 i2(123456);
	TEnum e2(e_b);

	// no need for const cast any more
	nlWriteSerial(s1, str);
	nlWriteSerial(s1, i);
	nlWrite(s1, serialEnum, e);
	nlWriteSerial(is1, str);
	nlWriteSerial(is1, i);
	nlWrite(is1, serialEnum, i);
	// this work as well
	s1.serial(str2);
	s1.serial(i2);
	s1.serialEnum(e2);

	is1.serial(str2);
	is1.serial(i2);
	is1.serialEnum(e2);

	const NLMISC::CMemStream &s2 = s1;
	const NLMISC::IStream &is2 = s2;

	string str3;
	uint32 i3;
	TEnum e3(e_c);
	// cant write in a const stream
	EXPECT_THROW(nlReadSerial(s2, str3), NLMISC::ENotInputStream);
	EXPECT_THROW(nlReadSerial(s2, i3), NLMISC::ENotInputStream);
	EXPECT_THROW(nlRead(s2, serialEnum, e3), NLMISC::ENotInputStream);
	EXPECT_THROW(nlReadSerial(is2, str3), NLMISC::ENotInputStream);
	EXPECT_THROW(nlReadSerial(is2, i3), NLMISC::ENotInputStream);
	EXPECT_THROW(nlRead(is2, serialEnum, e3), NLMISC::ENotInputStream);

	s1.invert();

	nlReadSerial(s2, str3);
	nlReadSerial(s2, i3);
	nlRead(s2, serialEnum, e3);
	nlReadSerial(is2, str3);
	nlReadSerial(is2, i3);
	nlRead(is2, serialEnum, e3);

	// cant read a const value
	EXPECT_THROW(nlWriteSerial(s1, str), NLMISC::ENotOutputStream);
	EXPECT_THROW(nlWriteSerial(s1, i), NLMISC::ENotOutputStream);
	EXPECT_THROW(nlWrite(s1, serialEnum, e), NLMISC::ENotOutputStream);
	EXPECT_THROW(nlWriteSerial(is1, str), NLMISC::ENotOutputStream);
	EXPECT_THROW(nlWriteSerial(is1, i), NLMISC::ENotOutputStream);
	EXPECT_THROW(nlWrite(is1, serialEnum, e), NLMISC::ENotOutputStream);
}

TEST_F(CUTMiscStreamTest, memStreamSwap)
{
	NLMISC::CMemStream ms2;

	string s;
	{
		NLMISC::CMemStream ms1;

		s = "foo1";
		ms1.serial(s);
		s = "foo2";
		ms1.serial(s);
		s = "";

		ms2.swap(ms1);

		// check that ms1 is empty now
		EXPECT_EQ(ms1.length(), 0);
	}

	EXPECT_FALSE(ms2.isReading());
	ms2.invert();
	ms2.serial(s);
	EXPECT_EQ(s, "foo1");
	ms2.serial(s);
	EXPECT_EQ(s, "foo2");
}

namespace {

// A fruit and an apple, which is one, and a stone, which is not: polymorphic classes of the registry
class CUTStreamFruit : public NLMISC::IStreamable
{
public:
	NLMISC_DECLARE_CLASS(CUTStreamFruit);
	sint32 Value;
	CUTStreamFruit()
	    : Value(0)
	{
	}
	void serial(NLMISC::IStream &f) override { f.serial(Value); }
};

class CUTStreamApple : public CUTStreamFruit
{
public:
	NLMISC_DECLARE_CLASS(CUTStreamApple);
};

class CUTStreamStone : public NLMISC::IStreamable
{
public:
	NLMISC_DECLARE_CLASS(CUTStreamStone);
	float Weight;
	CUTStreamStone()
	    : Weight(0.f)
	{
	}
	void serial(NLMISC::IStream &f) override { f.serial(Weight); }
};

// Two classes that are not polymorphic
struct CUTStreamCount
{
	uint32 Value;
	CUTStreamCount()
	    : Value(0)
	{
	}
	void serial(NLMISC::IStream &f) { f.serial(Value); }
};

struct CUTStreamName
{
	std::string Value;
	void serial(NLMISC::IStream &f) { f.serial(Value); }
};

void registerStreamClasses()
{
	static bool registered = false;
	if (registered)
		return;
	registered = true;
	NLMISC_REGISTER_CLASS(CUTStreamFruit);
	NLMISC_REGISTER_CLASS(CUTStreamApple);
	NLMISC_REGISTER_CLASS(CUTStreamStone);
}

/// The stream of what a write wrote, for reading
void toReading(NLMISC::CMemStream &s)
{
	std::vector<uint8> bytes(s.buffer(), s.buffer() + s.length());
	s.clear();
	s.resetPtrTable();
	s.invert();
	s.fill(&bytes[0], (uint32)bytes.size());
}

} // namespace

// An object a reader takes by its class name or by the id of an object read before is of the class it takes it for; another
// is a stream error (a damaged stream), whether the objects are polymorphic or not
TEST_F(CUTMiscStreamTest, aPointerReadIsOfTheClassItsReaderTakes)
{
	registerStreamClasses();
	CUTStreamFruit *fruit = new CUTStreamFruit;
	CUTStreamStone *stone = new CUTStreamStone;
	NLMISC::IStreamable *anything = stone;
	CUTStreamCount *count = new CUTStreamCount;
	CUTStreamName *name = new CUTStreamName;

	// a reference to the stone where a fruit is read
	{
		NLMISC::CMemStream s(false);
		s.serialPolyPtr(fruit);
		s.serialPolyPtr(stone);
		s.serialPolyPtr(stone);
		toReading(s);
		CUTStreamFruit *readFruit = nullptr, *readOther = nullptr;
		CUTStreamStone *readStone = nullptr;
		s.serialPolyPtr(readFruit);
		s.serialPolyPtr(readStone);
		std::string error;
		try
		{
			s.serialPolyPtr(readOther);
		}
		catch (const NLMISC::EStream &e)
		{
			error = e.what();
		}
		EXPECT_NE(std::string::npos, error.find("is of the class CUTStreamStone, which is not the class its reader takes")) << error;
		EXPECT_EQ(nullptr, readOther);
		delete readFruit;
		delete readStone;
	}
	// a stone where a fruit is read
	{
		NLMISC::CMemStream s(false);
		s.serialPolyPtr(anything);
		toReading(s);
		CUTStreamFruit *read = nullptr;
		std::string error;
		try
		{
			s.serialPolyPtr(read);
		}
		catch (const NLMISC::EStream &e)
		{
			error = e.what();
		}
		EXPECT_NE(std::string::npos, error.find("an object of the class CUTStreamStone, which is not the class its reader takes")) << error;
		EXPECT_EQ(nullptr, read);
	}
	// a reference to the name where a count is read, and to the stone where a count is read
	{
		NLMISC::CMemStream s(false);
		s.serialPtr(count);
		s.serialPtr(name);
		s.serialPolyPtr(stone);
		s.serialPtr(name);
		s.serialPolyPtr(stone);
		toReading(s);
		CUTStreamCount *readCount = nullptr, *other = nullptr, *third = nullptr;
		CUTStreamName *readName = nullptr;
		CUTStreamStone *readStone = nullptr;
		s.serialPtr(readCount);
		s.serialPtr(readName);
		s.serialPolyPtr(readStone);
		EXPECT_THROW(s.serialPtr(other), NLMISC::EStream);
		EXPECT_EQ(nullptr, other);
		EXPECT_THROW(s.serialPtr(third), NLMISC::EStream);
		EXPECT_EQ(nullptr, third);
		delete readCount;
		delete readName;
		delete readStone;
	}
	delete fruit;
	delete stone;
	delete count;
	delete name;
}

// An object read by serialPtr is named again by serialPolyPtr as an object of a class it is, and the other way round, as the
// readers of the particle systems name the located they read
TEST_F(CUTMiscStreamTest, aPointerReadOnceIsNamedAgainAsAnObjectOfAClassItIs)
{
	registerStreamClasses();
	CUTStreamApple *apple = new CUTStreamApple;
	apple->Value = 7;
	CUTStreamFruit *asFruit = apple;
	CUTStreamApple *second = new CUTStreamApple;
	second->Value = 9;
	NLMISC::CMemStream s(false);
	s.serialPtr(apple);
	s.serialPolyPtr(asFruit);
	s.serialPolyPtr(second);
	s.serialPtr(second);
	const uint32 written = s.length();
	toReading(s);
	CUTStreamApple *readApple = nullptr, *readSecondAgain = nullptr;
	CUTStreamFruit *readFruit = nullptr, *readSecond = nullptr;
	s.serialPtr(readApple);
	s.serialPolyPtr(readFruit);
	s.serialPolyPtr(readSecond);
	s.serialPtr(readSecondAgain);
	ASSERT_TRUE(readApple);
	EXPECT_EQ(7, readApple->Value);
	EXPECT_EQ(static_cast<CUTStreamFruit *>(readApple), readFruit);
	ASSERT_TRUE(readSecond);
	EXPECT_EQ(9, readSecond->Value);
	EXPECT_EQ(readSecond, static_cast<CUTStreamFruit *>(readSecondAgain));
	EXPECT_EQ(written, (uint32)s.getPos());
	delete readApple;
	delete readSecond;
	delete apple;
	delete second;
}

// An object its reader alone holds is written as serialPolyPtr writes it, and read once: an id that names it again, where
// another reader would hold it, is a stream error
TEST_F(CUTMiscStreamTest, anObjectItsReaderAloneHoldsIsReadOnce)
{
	registerStreamClasses();
	CUTStreamFruit *fruit = new CUTStreamFruit;
	fruit->Value = 5;
	NLMISC::CMemStream held(false), plain(false);
	held.serialHeldPolyPtr(fruit);
	held.serialHeldPolyPtr(fruit);
	plain.serialPolyPtr(fruit);
	plain.serialPolyPtr(fruit);
	ASSERT_EQ(plain.length(), held.length());
	EXPECT_EQ(0, memcmp(plain.buffer(), held.buffer(), plain.length()));
	toReading(held);
	CUTStreamFruit *first = nullptr, *second = nullptr;
	held.serialHeldPolyPtr(first);
	ASSERT_TRUE(first);
	EXPECT_EQ(5, first->Value);
	std::string error;
	try
	{
		held.serialHeldPolyPtr(second);
	}
	catch (const NLMISC::EStream &e)
	{
		error = e.what();
	}
	EXPECT_NE(std::string::npos, error.find("names again is held by the reader of its first place")) << error;
	EXPECT_EQ(nullptr, second);
	delete first;
	delete fruit;
}
