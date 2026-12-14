/**
 * \file ut_3d_buffer_stream.test.cpp
 * \brief The stream versions of the vertex and index buffers: the switch of the export tools (SerialOldPreferredMemory)
 * chooses the version written, and a buffer of either version reads back whatever the switch.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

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

#include <nel/misc/mem_stream.h>
#include <nel/misc/vector.h>

#include <nel/3d/index_buffer.h>
#include <nel/3d/vertex_buffer.h>

namespace {

/// The switches of the old versions set for the life of the object, put back after
class CScopedOldVersions
{
public:
	explicit CScopedOldVersions(bool old)
	    : m_VertexBuffer(NL3D::CVertexBuffer::SerialOldPreferredMemory)
	    , m_IndexBuffer(NL3D::CIndexBuffer::SerialOldPreferredMemory)
	{
		NL3D::CVertexBuffer::SerialOldPreferredMemory = old;
		NL3D::CIndexBuffer::SerialOldPreferredMemory = old;
	}
	~CScopedOldVersions()
	{
		NL3D::CVertexBuffer::SerialOldPreferredMemory = m_VertexBuffer;
		NL3D::CIndexBuffer::SerialOldPreferredMemory = m_IndexBuffer;
	}

private:
	bool m_VertexBuffer;
	bool m_IndexBuffer;
};

/// A buffer of three positions, static
void makeVertexBuffer(NL3D::CVertexBuffer &vb)
{
	vb.setVertexFormat(NL3D::CVertexBuffer::PositionFlag);
	vb.setNumVertices(3);
	vb.setBufferUsage(NL3D::CVertexBuffer::Immutable, false);
	NL3D::CVertexBufferReadWrite write;
	vb.lock(write);
	for (uint v = 0; v < 3; ++v)
		write.setVertexCoord(v, NLMISC::CVector((float)v, 2.f * v, 3.f * v));
}

/// A buffer of the indices of one triangle, static
void makeIndexBuffer(NL3D::CIndexBuffer &ib)
{
	ib.setFormat(NL3D::CIndexBuffer::Indices32);
	ib.setNumIndexes(3);
	ib.setBufferUsage(NL3D::CIndexBuffer::Immutable, false);
	NL3D::CIndexBufferReadWrite write;
	ib.lock(write);
	for (uint i = 0; i < 3; ++i)
		((uint32 *)write.getPtr())[i] = 2 - i;
}

/// Writes a vertex and an index buffer with the switch as given, and reads them back with the other setting; checks
/// the version bytes written and the content read
void roundTrip(bool oldWhenWritten, bool oldWhenRead)
{
	NLMISC::CMemStream stream;
	{
		CScopedOldVersions versions(oldWhenWritten);
		NL3D::CVertexBuffer vb;
		makeVertexBuffer(vb);
		NL3D::CIndexBuffer ib;
		makeIndexBuffer(ib);
		stream.serial(vb);
		stream.serial(ib);
	}
	// the version of the vertex buffer header is the second byte of the stream, after the version of the buffer
	ASSERT_GT(stream.length(), 1u);
	EXPECT_EQ(2, (int)stream.buffer()[0]);
	EXPECT_EQ(oldWhenWritten ? 3 : 4, (int)stream.buffer()[1]);

	stream.invert();
	CScopedOldVersions versions(oldWhenRead);
	NL3D::CVertexBuffer vb;
	NL3D::CIndexBuffer ib;
	ASSERT_NO_THROW(stream.serial(vb));
	ASSERT_NO_THROW(stream.serial(ib));
	ASSERT_EQ(3u, vb.getNumVertices());
	EXPECT_EQ(NL3D::CVertexBuffer::Immutable, vb.getBufferUsage());
	NL3D::CVertexBufferRead readVertices;
	vb.lock(readVertices);
	for (uint v = 0; v < 3; ++v)
		EXPECT_EQ(NLMISC::CVector((float)v, 2.f * v, 3.f * v), *readVertices.getVertexCoordPointer(v));
	ASSERT_EQ(3u, ib.getNumIndexes());
	EXPECT_EQ(NL3D::CIndexBuffer::Immutable, ib.getBufferUsage());
	NL3D::CIndexBufferRead readIndices;
	ib.lock(readIndices);
	for (uint i = 0; i < 3; ++i)
		EXPECT_EQ(2 - i, ((const uint32 *)readIndices.getPtr())[i]);
}

} // namespace

// The buffers of the current versions read back with the switch of the old versions set: the switch chooses what is
// written, and a reader takes every version of the class (a tool that writes the old versions reads the files of the
// current ones)
TEST(CUT3DBufferStream, TheCurrentVersionsReadWithTheSwitchOfTheOldVersionsSet)
{
	roundTrip(false, true);
}

// The buffers of the old versions read back with the switch off
TEST(CUT3DBufferStream, TheOldVersionsReadWithTheSwitchOff)
{
	roundTrip(true, false);
}

// Each version read with the switch as it was written
TEST(CUT3DBufferStream, EachVersionReadsBackAsWritten)
{
	roundTrip(false, false);
	roundTrip(true, true);
}

/* end of file */
