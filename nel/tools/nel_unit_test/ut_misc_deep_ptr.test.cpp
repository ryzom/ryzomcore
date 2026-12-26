// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include <string>

#include <nel/misc/deep_ptr.h>

using NLMISC::CDeepPtr;
using std::string;

// Two null pointers are equal: a holder that compares a member it rarely sets compares equal to another that
// never set it either
TEST(CUTMiscDeepPtr, nullPointersAreEqual)
{
	CDeepPtr<string> a;
	CDeepPtr<string> b;
	EXPECT_TRUE(a == b);
	EXPECT_FALSE(a != b);
	EXPECT_TRUE(a == a);
}

// A null pointer is not equal to a value, not even to an empty one
TEST(CUTMiscDeepPtr, nullIsNotAValue)
{
	CDeepPtr<string> null;
	CDeepPtr<string> empty(new string());
	CDeepPtr<string> text(new string("text"));
	EXPECT_FALSE(null == empty);
	EXPECT_FALSE(empty == null);
	EXPECT_TRUE(null != text);
	EXPECT_TRUE(text != null);
}

// Two pointers are equal when their values are, whatever the addresses
TEST(CUTMiscDeepPtr, comparesValues)
{
	CDeepPtr<string> a(new string("text"));
	CDeepPtr<string> b(new string("text"));
	CDeepPtr<string> c(new string("other"));
	EXPECT_NE(a.ptr(), b.ptr());
	EXPECT_TRUE(a == b);
	EXPECT_FALSE(a != b);
	EXPECT_FALSE(a == c);
	EXPECT_TRUE(a != c);
	EXPECT_TRUE(a == a);
}

// A copy owns its own value, equal to the original, and a null pointer copies to a null pointer
TEST(CUTMiscDeepPtr, copiesAreDeepAndEqual)
{
	CDeepPtr<string> a(new string("text"));
	CDeepPtr<string> copy(a);
	EXPECT_NE(a.ptr(), copy.ptr());
	EXPECT_TRUE(a == copy);

	*copy = "changed";
	EXPECT_TRUE(a != copy);
	EXPECT_EQ("text", *a);

	CDeepPtr<string> null;
	CDeepPtr<string> nullCopy(null);
	EXPECT_TRUE(nullCopy.ptr() == NULL);
	EXPECT_TRUE(null == nullCopy);

	copy = null;
	EXPECT_TRUE(copy.ptr() == NULL);
	EXPECT_TRUE(copy == null);
}

// The comparisons with a plain pointer and with a value follow the same rule
TEST(CUTMiscDeepPtr, comparesWithPlainPointerAndValue)
{
	CDeepPtr<string> null;
	CDeepPtr<string> a(new string("text"));
	const string text("text");
	const string other("other");
	EXPECT_TRUE(null == (const string *)NULL);
	EXPECT_FALSE(a == (const string *)NULL);
	EXPECT_TRUE(a == &text);
	EXPECT_TRUE(a != &other);
	EXPECT_TRUE(a == text);
	EXPECT_TRUE(a != other);
	EXPECT_TRUE(null != text);
}
