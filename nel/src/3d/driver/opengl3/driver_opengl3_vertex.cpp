// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2014-2015  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl3.h"

#include "driver_opengl3.h"
#include "nel/3d/index_buffer.h"
#include "driver_opengl3_vertex_buffer.h"




using namespace std;
using namespace NLMISC;




// ***************************************************************************
// Flags for software vertex skinning.
#define	NL3D_DRV_SOFTSKIN_VNEEDCOMPUTE	3
#define	NL3D_DRV_SOFTSKIN_VMUSTCOMPUTE	1
#define	NL3D_DRV_SOFTSKIN_VCOMPUTED		0
// 3 means "vertex may need compute".
// 1 means "Primitive say vertex must be computed".
// 0 means "vertex is computed".


// 500K min.
#define	NL3D_DRV_VERTEXARRAY_MINIMUM_SIZE		(512*1024)





namespace NL3D {
namespace NLDRIVERGL3 {

// ***************************************************************************

CVBDrvInfosGL3::CVBDrvInfosGL3(CDriverGL3 *drv, ItVBDrvInfoPtrList it, CVertexBuffer *vb) : IVBDrvInfos(drv, it, vb)
{
	H_AUTO_OGL(CVBDrvInfosGL_CVBDrvInfosGL)
	_DriverGL = drv;
	_VBHard = nullptr;
	_ReadOnlyLock = false;
}

// ***************************************************************************

CVBDrvInfosGL3::~CVBDrvInfosGL3()
{
	H_AUTO_OGL(CVBDrvInfosGL_CVBDrvInfosGLDtor)
	CDriverGL3::CContextScope scope(*_DriverGL);
	// Restaure non resident memory
	if (VertexBufferPtr)
	{
		VertexBufferPtr->setLocation(CVertexBuffer::NotResident);
		VertexBufferPtr = nullptr;
	}

	if (_VBHard)
	{
		_VBHard->disable();
		_DriverGL->_VertexBufferGLSet.erase(_VBHard);
	}

	_VBHard = nullptr;
}

// ***************************************************************************
uint8 *CVBDrvInfosGL3::lock(uint /* first */, uint /* last */, bool readOnly)
{
	H_AUTO_OGL(CVBDrvInfosGL_lock)
	// (a buffer is locked whenever its owner writes it, also when another driver is the current one)
	CDriverGL3::CContextScope scope(*_DriverGL);
	// A lock for reading is told apart: a vertex buffer with a shadow copy then has nothing
	// to upload after it. For the other classes it is a lock as any other.
	_ReadOnlyLock = readOnly;
	return (uint8 *)(readOnly ? _VBHard->lockRead() : _VBHard->lock());
}

// ***************************************************************************
void CVBDrvInfosGL3::unlock (uint first, uint last)
{
	H_AUTO_OGL(CVBDrvInfosGL_unlock)
	CDriverGL3::CContextScope scope(*_DriverGL);
	if (_ReadOnlyLock)
	{
		_ReadOnlyLock = false;
		_VBHard->unlockRead();
	}
	else
	{
		_VBHard->unlock(first, last);
	}
}

// ***************************************************************************
bool CDriverGL3::setupVertexBuffer(CVertexBuffer& VB)
{
	H_AUTO_OGL(CDriverGL3_setupVertexBuffer)
	// 2. If necessary, do modifications.
	//==================================
	const bool touched = (VB.getTouchFlags() & (CVertexBuffer::TouchedReserve|CVertexBuffer::TouchedVertexFormat)) != 0;
	if (touched || (VB.DrvInfos == nullptr))
	{
		// delete first
		if (VB.DrvInfos)
			delete VB.DrvInfos;
		VB.DrvInfos = nullptr;

		// create only if some vertices
		if (VB.getNumVertices())
		{
			// 1. Retrieve/Create driver shader.
			//==================================
			// insert into driver list. (so it is deleted when driver is deleted).
			ItVBDrvInfoPtrList	it= _VBDrvInfos.insert(_VBDrvInfos.end(), (NL3D::IVBDrvInfos*)nullptr);
			// create and set iterator, for future deletion.
			CVBDrvInfosGL3 *info = new CVBDrvInfosGL3(this, it, &VB);
			*it= VB.DrvInfos = info;

			// Buffer usage, reduce choices
			CVertexBuffer::TBufferUsage preferred = VB.getBufferUsage();

			const uint size = VB.capacity()*VB.getVertexSize();
			
			// Vertex buffer hard
			info->_VBHard = createVertexBufferGL(size, VB.capacity(), preferred, &VB);

			// Enable dirty tracking for shadow-buffered modes
			if (preferred == CVertexBuffer::PartialWrite || preferred == CVertexBuffer::CpuReadWrite)
				VB.setDirtyTracking(true);

			// Upload the data
			CVertexBuffer::TLocation location;
			if (info->_VBHard->VBType == IVertexBufferGL3::AMDPinned)
			{
				// FIXME: May actually be considered CVertexBuffer::AGPResident, however only RAMResident allows reading
				// TODO: Verify how the vegetation vb allocator handles RAMResident/AGPResident
				location = CVertexBuffer::RAMResident;
			}
			else
			{
				switch (preferred)
				{
				case CVertexBuffer::Immutable:
					if (getStaticMemoryToVRAM())
						location = CVertexBuffer::VRAMResident;
					else
						location = CVertexBuffer::AGPResident;
					break;
				case CVertexBuffer::SmallStream:
				case CVertexBuffer::CpuReadWrite:
					location = CVertexBuffer::RAMResident;
					break;
				case CVertexBuffer::FullRewrite:
				case CVertexBuffer::PartialWrite:
				case CVertexBuffer::FullStream:
				case CVertexBuffer::UnsynchronizedWrite:
				default:
					location = CVertexBuffer::AGPResident;
				}
			}
			VB.setLocation(location);
		}
	}

	return true;
}


// ***************************************************************************
bool		CDriverGL3::activeVertexBuffer(CVertexBuffer& VB)
{
	H_AUTO_OGL(CDriverGL3_activeVertexBuffer)
	// NB: must duplicate changes in activeVertexBufferHard()
	uint32	flags;

	// The draws that follow read this vertex buffer: the vertex stream no longer has
	// to keep the vertices of the one that was active before
	_VertexStream.nextDraw();

	// setup
	if (!setupVertexBuffer(VB))
		return false;

	if (VB.getNumVertices()==0)
		return true;

	// Fill the buffer if in local memory
	VB.fillBuffer ();

	// Get VB flags, to setup matrixes and arrays.
	flags=VB.getVertexFormat();


	// 2. Setup Arrays.
	//===================
	// For MultiPass Material.
	CVBDrvInfosGL3		*info= safe_cast<CVBDrvInfosGL3*>((IVBDrvInfos*)VB.DrvInfos);
	if (!info->_VBHard ||  (info->_VBHard && !info->_VBHard->isInvalid()))
		_LastVB.setupVertexBuffer(VB);

	if (info->_VBHard == nullptr)
	{
		// Disable the current vertexBufferHard if setuped.
		if (_CurrentVertexBufferGL)
			_CurrentVertexBufferGL->disable();
	}
	else
	{
		// 2. Setup Arrays.
		//===================

		// Enable the vertexArrayRange of this array.
		info->_VBHard->enable();
	}
	if (!info->_VBHard ||  (info->_VBHard && !info->_VBHard->isInvalid()))
	{
		// Upload shadow buffer to GL if dirty (CpuReadWrite optimization)
		if (info->_VBHard)
			info->_VBHard->flush();
		setupGlArrays(_LastVB);
	}
	return true;
}

// ***************************************************************************
bool CDriverGL3::activeIndexBuffer(CIndexBuffer& IB)
{
	H_AUTO_OGL(CDriverGL3_activeIndexBuffer)

#if NL3D_GL3_INDEX_BUFFER_OBJECTS
	// An index buffer that is not written for every draw has a driver side with a GL
	// buffer (see CIBDrvInfosGL3 for which, and why not the others). One that is locked
	// by its user at this moment is left as it is found, and drawn from the memory of
	// the lock.
	const CIndexBuffer::TBufferUsage usage = IB.getBufferUsage();
	if (usage != CIndexBuffer::SmallStream && usage != CIndexBuffer::FullStream
	    && !IB.getKeepLocalMemory() && IB.capacity() != 0 && !IB.isLocked())
	{
		const bool touched = (IB.getTouchFlags() & (CIndexBuffer::TouchedReserve | CIndexBuffer::TouchedIndexFormat)) != 0;
		CIBDrvInfosGL3 *info = static_cast<CIBDrvInfosGL3 *>(static_cast<IIBDrvInfos *>(IB.DrvInfos));
		if (touched || !info)
		{
			// Another capacity or format: the driver side is made again
			if (IB.DrvInfos)
				delete IB.DrvInfos;

			// In the list of the driver, so that it is deleted when the driver is released
			ItIBDrvInfoPtrList it = _IBDrvInfos.insert(_IBDrvInfos.end(), (NL3D::IIBDrvInfos *)nullptr);
			info = new CIBDrvInfosGL3(this, it, &IB);
			*it = info;
			IB.DrvInfos = info;

			// The engine copies its indices to the driver side through a lock, and frees
			// its own copy unless the usage is Immutable. RAM resident: the engine may then
			// read the indices through a lock, and takes them back when the driver side goes.
			IB.setLocation(CIndexBuffer::RAMResident);
		}

		info->activate(IB.getNumIndexes());
		_LastIB.setupIndexBuffer(info, IB.getFormat());
		return true;
	}
#endif

	_LastIB.setupIndexBuffer(IB);
	return true;
}

// ***************************************************************************
// ***************************************************************************
// CIBDrvInfosGL3
// ***************************************************************************
// ***************************************************************************

// ***************************************************************************
CIBDrvInfosGL3::CIBDrvInfosGL3(CDriverGL3 *drv, ItIBDrvInfoPtrList it, CIndexBuffer *ib)
    : IIBDrvInfos(drv, it, ib)
    , m_Driver(drv)
    , m_Buffer(0)
    , m_UploadedBytes(0)
    , m_Uploads(0)
    , m_WriteFrame(0)
    , m_Dirty(true)
    , m_WriteLock(false)
{
	H_AUTO_OGL(CIBDrvInfosGL3_CIBDrvInfosGL3);

	m_Shadow.resize(ib->capacity() * ib->getIndexNumBytes());
}

// ***************************************************************************
CIBDrvInfosGL3::~CIBDrvInfosGL3()
{
	H_AUTO_OGL(CIBDrvInfosGL3_CIBDrvInfosGL3Dtor);
	CDriverGL3::CContextScope scope(*m_Driver);

	// The engine takes its indices back, through a lock of this object
	if (IndexBufferPtr)
	{
		IndexBufferPtr->setLocation(CIndexBuffer::NotResident);
		IndexBufferPtr = nullptr;
	}

	// The driver draws no more from the indices of this object. It has the copy of them
	// also without this object, when the index buffer was locked while it was made active.
	if (m_Driver->_LastIB._Info == this || (m_Driver->_LastIB._Values && m_Driver->_LastIB._Values == getIndices()))
	{
		m_Driver->_LastIB._Info = nullptr;
		m_Driver->_LastIB._Values = nullptr;
	}

	if (m_Buffer)
	{
		// GL takes a deleted buffer out of the bound vertex array object, the state cache follows
		m_Driver->_DriverGLStates.elementArrayBufferDeleted(m_Buffer);
		nglDeleteBuffers(1, &m_Buffer);
		m_Buffer = 0;
	}
}

// ***************************************************************************
void *CIBDrvInfosGL3::lock(uint /* first */, uint /* last */, bool readOnly)
{
	H_AUTO_OGL(CIBDrvInfosGL3_lock);

	// From a lock for writing on, the GL buffer does not have the indices as they are: a
	// render call that is issued while the lock is held draws the indices from the copy
	m_WriteLock = !readOnly;
	if (m_WriteLock)
		m_Dirty = true;
	return m_Shadow.empty() ? nullptr : &m_Shadow[0];
}

// ***************************************************************************
void CIBDrvInfosGL3::unlock(uint /* first */, uint /* last */)
{
	H_AUTO_OGL(CIBDrvInfosGL3_unlock);

	if (m_WriteLock)
	{
		// The GL buffer no longer has the indices as they are
		m_WriteLock = false;
		m_Dirty = true;
		m_WriteFrame = m_Driver->_SwapBufferCounter;
	}
}

// ***************************************************************************
void CIBDrvInfosGL3::activate(uint numIndexes)
{
	H_AUTO_OGL(CIBDrvInfosGL3_activate);

	const uint32 needed = std::min((uint32)(numIndexes * getIndexNumBytes()), (uint32)m_Shadow.size());

	// More indices are in use than the GL buffer was given
	if (needed > m_UploadedBytes)
		m_Dirty = true;

	if (!m_Dirty || !needed)
		return;

	// Stream mode: indices that were written in this frame are likely to be written in
	// the next one too. They are drawn through the index stream, and the GL buffer waits
	// for indices that stay.
	if (m_Driver->_StreamMode && m_WriteFrame == m_Driver->_SwapBufferCounter)
		return;

	// By the usage the first time. An index buffer that gives its indices again changes them now and then.
	GLenum hint = GL_DYNAMIC_DRAW;
	if (!m_Uploads)
	{
		const CIndexBuffer::TBufferUsage usage = IndexBufferPtr->getBufferUsage();
		if (usage == CIndexBuffer::Immutable || usage == CIndexBuffer::CpuReadWrite)
			hint = GL_STATIC_DRAW;
	}

	// New storage with the indices: nothing waits for the draws that read the old one
	if (!m_Buffer)
		nglGenBuffers(1, &m_Buffer);
	m_Driver->_DriverGLStates.bindElementArrayBuffer(m_Buffer);
	nglBufferData(GL_ELEMENT_ARRAY_BUFFER, needed, &m_Shadow[0], hint);
	m_UploadedBytes = needed;
	m_Dirty = false;
	++m_Uploads;
#if NL3D_GL3_STREAM_STATS
	++m_Driver->_StreamStats.IndexObjectUploads;
	m_Driver->_StreamStats.IndexObjectUploadBytes += needed;
#endif
}

// ***************************************************************************
// ***************************************************************************
// VertexBufferHard
// ***************************************************************************
// ***************************************************************************

// ***************************************************************************
bool			CDriverGL3::supportVolatileVertexBuffer() const
{
	H_AUTO_OGL(CDriverGL3_supportVolatileVertexBuffer)
	return true; // In stream mode by the vertex stream, in per-buffer mode by GL_MAP_INVALIDATE_BUFFER_BIT
}



// ***************************************************************************
bool			CDriverGL3::slowUnlockVertexBufferHard() const
{
	H_AUTO_OGL(CDriverGL3_slowUnlockVertexBufferHard)
	return false; // Always false gives slightly better performance on AMD. Might make difference with _Extensions.AMDPinnedMemory
}


// ***************************************************************************
uint			CDriverGL3::getMaxVerticesByVertexBufferHard() const
{
	H_AUTO_OGL(CDriverGL3_getMaxVerticesByVertexBufferHard)
	return std::numeric_limits<uint32>::max();
}

// TODO: Move this to CVertexBufferGL3
GLenum CDriverGL3::vertexBufferUsageGL3(CVertexBuffer::TBufferUsage usage)
{
	// According to an NVIDIA developer guide, the preferred choice should be STATIC_DRAW,
	// unless the other options give better performance.

	// While there is no official meaning, in relative terms, it seems that STATIC is equivalent
	// to single buffered, dynamic means triple buffered, and stream means ring buffered.
	// These are not exact behaviors, and dependent on the GPU driver, but from a usage 
	// point of view, this should be a more useful mental model of the behavior than whatever
	// vague non-explanations the GL wiki offers.

	switch (usage)
	{
	case CVertexBuffer::CpuReadWrite: // Shadow buffer and orphaning
		return GL_DYNAMIC_DRAW; // Shadow buffer: orphan + full upload, drawn from many times
	case CVertexBuffer::FullRewrite: // Triple buffered
		return GL_STATIC_DRAW;
	case CVertexBuffer::UnsynchronizedWrite:
		return GL_STATIC_DRAW; // Caller manages sync via deferred freeing
	case CVertexBuffer::PartialWrite: // Single buffer with intermediate orphaned staging buffers for partial writes
		return GL_STATIC_DRAW; // Only written by GPU-side CopyBufferSubData from staging
	case CVertexBuffer::Immutable:
		return GL_STATIC_DRAW;
	case CVertexBuffer::SmallStream:
	case CVertexBuffer::FullStream:
		return GL_STATIC_DRAW; // Per-buffer mode: a ring of buffers, as FullRewrite. In stream mode these usages have no GL buffer of their own.
	default:
		nlerror("Invalid buffer usage");
		return GL_DYNAMIC_DRAW;
	}
}

// ***************************************************************************
IVertexBufferGL3	*CDriverGL3::createVertexBufferGL(uint size, uint numVertices, CVertexBuffer::TBufferUsage preferred, CVertexBuffer *vb)
{
	H_AUTO_OGL(CDriverGL3_createVertexBufferGL)

	IVertexBufferGL3 *result;

	if (_Extensions.AMDPinnedMemory && (
		preferred == CVertexBuffer::CpuReadWrite
		|| preferred == CVertexBuffer::FullRewrite
		|| preferred == CVertexBuffer::PartialWrite
		))
	{
		result = new CVertexBufferAMDPinned(this, size, numVertices, preferred, vb);
	}
	else if (_StreamMode && (preferred == CVertexBuffer::SmallStream || preferred == CVertexBuffer::FullStream))
	{
		// The vertices are filled for every draw: they go into the vertex stream
		result = new CVertexBufferStreamGL3(this, vb);
	}
	else
	{
		result = new CVertexBufferGL3(this, size, numVertices, preferred, vb);
	}

	return _VertexBufferGLSet.insert(result);
}

// ********************************************************************

void CDriverGL3::updateLostBuffers()
{
	H_AUTO_OGL(CDriverGL3_updateLostBuffers)
	// Put all vb that have been lost in the NotResident state so that they will be recomputed
	// We do this only if the app is active, because if vb were lost, it is likely that there are no resources available.
	if (isWndActive())
	{
		for (std::list<CVertexBufferGL3 *>::iterator it = _LostVBList.begin(); it != _LostVBList.end(); ++it)
		{
			// (one that could not get its buffers is in the list without any)
			(*it)->deleteBuffers();
			// The list is emptied below, and the object is told now: making the vertex
			// buffer not resident does not destroy it, the next setup of it does
			(*it)->m_InLostVBList = false;
			(*it)->VB->setLocation(CVertexBuffer::NotResident);
		}
		_LostVBList.clear();
	}
}

// ********************************************************************

const uint		CDriverGL3::NumCoordinatesType[CVertexBuffer::NumType]=
{
	1,	// Double1
	1,	// Float1
	1,	// Short1
	2,	// Double2
	2,	// Float2
	2,	// Short2
	3,	// Double3
	3,	// Float3
	3,	// Short3
	4,	// Double4
	4,	// Float4
	4,	// Short4
	4	// UChar4
};


// ***************************************************************************
const uint		CDriverGL3::GLType[CVertexBuffer::NumType]=
{
	GL_DOUBLE,	// Double1
	GL_FLOAT,	// Float1
	GL_SHORT,	// Short1
	GL_DOUBLE,	// Double2
	GL_FLOAT,	// Float2
	GL_SHORT,	// Short2
	GL_DOUBLE,	// Double3
	GL_FLOAT,	// Float3
	GL_SHORT,	// Short3
	GL_DOUBLE,	// Double4
	GL_FLOAT,	// Float4
	GL_SHORT,	// Short4
	GL_UNSIGNED_BYTE	// UChar4
};

// ***************************************************************************
const bool CDriverGL3::GLTypeIsIntegral[CVertexBuffer::NumType] =
{
	false,	// Double1
	false,	// Float1
	true,	// Short1
	false,	// Double2
	false,	// Float2
	true,	// Short2
	false,	// Double3
	false,	// Float3
	true,	// Short3
	false,	// Double4
	false,	// Float4
	true,	// Short4
	true	// UChar4
};



// ***************************************************************************
const uint		CDriverGL3::GLVertexAttribIndex[CVertexBuffer::NumValue]=
{
	0,	// Position
	2,	// Normal
	8,	// TexCoord0
	9,	// TexCoord1
	10,	// TexCoord2
	11,	// TexCoord3
	12,	// TexCoord4
	13,	// TexCoord5
	14,	// TexCoord6
	15,	// TexCoord7
	3,	// PrimaryColor
	4,	// SecondaryColor
	1,	// Weight
	6,	// Empty (PaletteSkin)
	5,	// Fog
	7,	// Tangent
};

// tells for each vertex argument if it must be normalized when it is an integral type
static const GLboolean ARBVertexProgramMustNormalizeAttrib[] =
{
	GL_FALSE, // Position
	GL_TRUE,  // Normal
	GL_FALSE, // TexCoord0
	GL_FALSE, // TexCoord1
	GL_FALSE, // TexCoord2
	GL_FALSE, // TexCoord3
	GL_FALSE, // TexCoord4
	GL_FALSE, // TexCoord5
	GL_FALSE, // TexCoord6
	GL_FALSE, // TexCoord7
	GL_TRUE,  // PrimaryColor
	GL_TRUE,  // SecondaryColor
	GL_TRUE,  // Weight
	GL_FALSE, // PaletteSkin
	GL_FALSE, // Fog
	GL_FALSE, // Tangent
};

// ***************************************************************************
void		CDriverGL3::setupGlArrays(CVertexBufferInfo &vb)
{
	H_AUTO_OGL(CDriverGL3_setupGlArrays)

	uint32	flags= vb.VertexFormat;

	nlctassert(CVertexBuffer::NumValue == sizeof(ARBVertexProgramMustNormalizeAttrib) / sizeof(ARBVertexProgramMustNormalizeAttrib[0]));

	// A vertex buffer that is made active again while the attributes still read it as
	// it is (the instances of one mesh, one after the other) costs no GL call here:
	// the state cache issues, per attribute, what differs from what the attribute has.
	{
		// For each value
		for (uint value=0; value<CVertexBuffer::NumValue; value++)
		{
			// Flag
			uint16 flag=1<<value;

			// Type
			CVertexBuffer::TType type=vb.Type[value];
			{
				// Index
				uint glIndex=GLVertexAttribIndex[value];
				// Not setuped value and used
				if (flags & flag)
				{
					_DriverGLStates.enableVertexAttribArray(glIndex, true);
					GLboolean mustNormalize = GL_FALSE;
					if (GLTypeIsIntegral[type])
					{
						mustNormalize = ARBVertexProgramMustNormalizeAttrib[value];
					}
					_DriverGLStates.vertexAttribPointer(glIndex, vb.VertexObjectId, NumCoordinatesType[type], GLType[type], mustNormalize, vb.VertexSize, vb.ValuePtr[value]);
				}
				else
				{
					_DriverGLStates.enableVertexAttribArray(glIndex, false);
				}
			}
		}
	}
}

// ***************************************************************************
void		CDriverGL3::mapTextureStageToUV(uint stage, uint uvId)
{
	H_AUTO_OGL(CDriverGL3_mapTextureStageToUV)

	// The attribute is set for the active vertex buffer, when it has its vertices: what
	// is left of an earlier one may name a buffer that is deleted
	if (!_CurrentVertexBufferGL || _CurrentVertexBufferGL->isInvalid())
		return;

	// Just call it for last VertexBuffer setuped... (hack)
	CVertexBufferInfo &VB = _LastVB;	
	if (VB.VertexFormat & (CVertexBuffer::TexCoord0Flag<<uvId))
	{
		CVertexBuffer::TType uvType = VB.Type[CVertexBuffer::TexCoord0 + uvId];
		// Through the state cache, which then knows what the attribute reads when the
		// vertex buffer is set up again. The data is in the buffer of the vertex buffer,
		// whatever is bound to GL_ARRAY_BUFFER by now.
		_DriverGLStates.vertexAttribPointer(GLVertexAttribIndex[CVertexBuffer::TexCoord0 + stage], VB.VertexObjectId,
		    NumCoordinatesType[uvType], GLType[uvType], GL_FALSE, VB.VertexSize, VB.ValuePtr[CVertexBuffer::TexCoord0 + uvId]);
	}
}


// ***************************************************************************
void		CVertexBufferInfo::setupVertexBuffer(CVertexBuffer &vb)
{
	H_AUTO_OGL(CDriverGL3_setupVertexBuffer)
	sint	i;
	VertexFormat= vb.getVertexFormat();
	VertexSize= vb.getVertexSize();
	NumVertices= vb.getNumVertices();

	// Lock the buffer
	CVertexBufferReadWrite access;
	uint8 *ptr;
	CVBDrvInfosGL3 *info= safe_cast<CVBDrvInfosGL3*>((IVBDrvInfos*)vb.DrvInfos);
	nlassert(info);
	nlassert(info->_VBHard);

	// The pointers of the values are offsets into the buffer
	ptr = (uint8 *)info->_VBHard->getArrayPointer();
	VertexObjectId = info->_VBHard->getGLuint();

	// Get value pointer
	for (i=0; i<CVertexBuffer::NumValue; i++)
	{
		// Value used ?
		if (VertexFormat&(1<<i))
		{
			// Get the pointer
			ValuePtr[i]= ptr+vb.getValueOffEx((CVertexBuffer::TValue)i);

			// Type of the value
			Type[i]=vb.getValueType (i);
		}
	}

	// Copy the UVRouting table
	const uint8 *uvRouting = vb.getUVRouting();
	for (i=0; i<CVertexBuffer::MaxStage; i++)
	{
		UVRouting[i] = uvRouting[i];
	}
}

// ***************************************************************************
bool			CDriverGL3::initVertexBufferHard(uint agpMem, uint vramMem)
{
	H_AUTO_OGL(CDriverGL3_initVertexBufferHard)

	return true;
}


// ***************************************************************************

CIndexBufferInfo::CIndexBufferInfo()
{
	H_AUTO_OGL(CIndexBufferInfo_CIndexBufferInfo)
	_Values = nullptr;
	_Format = CIndexBuffer::Indices16;
	_Info = nullptr;
}

// ***************************************************************************

void CIndexBufferInfo::setupIndexBuffer(CIndexBuffer &ib)
{
	H_AUTO_OGL(CIndexBufferInfo_setupIndexBuffer)
	CIndexBufferReadWrite access;
	ib.lock (access);
	_Values = access.getPtr();
	_Format = access.getFormat();
	_Info = nullptr;
}

// ***************************************************************************

void CIndexBufferInfo::setupIndexBuffer(CIBDrvInfosGL3 *info, CIndexBuffer::TFormat format)
{
	H_AUTO_OGL(CIndexBufferInfo_setupIndexBuffer);
	_Values = info->getIndices();
	_Format = format;
	_Info = info;
}

// ***************************************************************************

} // NLDRIVERGL3
} // NL3D
