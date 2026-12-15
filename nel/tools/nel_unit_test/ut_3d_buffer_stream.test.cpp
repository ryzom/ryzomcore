/**
 * \file ut_3d_buffer_stream.test.cpp
 * \brief The stream versions of the vertex and index buffers: the current versions are written and read back, and a
 * vertex and an index buffer of the older versions (stored bytes, as the export plugin of 2004 wrote them) are read.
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

/// The buffers of makeVertexBuffer and makeIndexBuffer as the export plugin of 2004 wrote them: the vertex buffer of
/// version 2 with its header of version 3 (the use of the buffer as the older enum of preferred memory: 2,
/// StaticPreferred), then the index buffer of version 2 (the same enum). The engine writes only the current versions.
const uint8 s_OlderBuffers[] = {
	0x02, 0x03, 0x01, 0x00, 0x07, 0x07, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0c, 0x0c,
	0x0a, 0x0c, 0x01, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x80, 0x3f, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00,
	0x80, 0x40, 0x00, 0x00, 0xc0, 0x40, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x02, 0x03,
	0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00
};

/// Reads a vertex and an index buffer from a stream and checks what makeVertexBuffer and makeIndexBuffer put in them
void expectBuffersRead(NLMISC::CMemStream &stream)
{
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

// The buffers are written of the current versions (the header of the vertex buffer of version 4, the index buffer of
// version 3) and read back
TEST(CUT3DBufferStream, TheCurrentVersionsAreWrittenAndReadBack)
{
	NLMISC::CMemStream stream;
	{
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
	EXPECT_EQ(4, (int)stream.buffer()[1]);
	stream.invert();
	expectBuffersRead(stream);
}

// The buffers of the older versions, as the export plugin of 2004 wrote them, are read: the same vertices, indices and
// use (the older enum of preferred memory taken to the use of a buffer)
TEST(CUT3DBufferStream, TheOlderVersionsAreRead)
{
	NLMISC::CMemStream stream(true);
	stream.fill(s_OlderBuffers, (uint32)sizeof(s_OlderBuffers));
	expectBuffersRead(stream);
}

/* end of file */
