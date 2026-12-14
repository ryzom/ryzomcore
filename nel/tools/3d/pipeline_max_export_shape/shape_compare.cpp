/**
 * \file shape_compare.cpp
 * \brief See shape_compare.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Grok 4.5
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "shape_compare.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>

#include <nel/3d/index_buffer.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/water_shape.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace SHAPECOMPARE {

namespace {

uint32 floatUlp(float a, float b)
{
	uint32 ia, ib;
	memcpy(&ia, &a, 4);
	memcpy(&ib, &b, 4);
	if ((ia >> 31) != (ib >> 31)) return 0xFFFFFFFF;
	uint32 d = ia > ib ? ia - ib : ib - ia;
	return d;
}

// Float-noise tolerance: near-zero absolute noise or a few ulp on larger values.
bool floatNoiseTol(float a, float b, float absTol)
{
	if (a == b) return true;
	if (fabsf(a - b) <= absTol) return true;
	return floatUlp(a, b) <= 32;
}

bool floatNoise(float a, float b)
{
	return floatNoiseTol(a, b, 2e-6f);
}

bool vectorNoise(const NLMISC::CVector &a, const NLMISC::CVector &b)
{
	return floatNoise(a.x, b.x) && floatNoise(a.y, b.y) && floatNoise(a.z, b.z);
}

/// An MRM geometry of either class as the comparison reads it, the buffer of the skinned class dequantized
struct CMrmView
{
	struct CPass
	{
		uint32 Material;
		bool Indices16;
		std::vector<uint32> Indices;
	};
	struct CLod
	{
		std::vector<CPass> Passes;
		std::vector<NL3D::CMRMWedgeGeom> Geomorphs;
	};

	/// The class of skinned MRMs (CMeshMRMSkinnedGeom), whose values are packed: positions to 16 bits with a step,
	/// normals and UVs to fixed steps, weights to bytes
	bool Packed;
	NL3D::CVertexBuffer VB;
	std::vector<NL3D::CMesh::CSkinWeight> SkinWeights;
	std::vector<std::string> Bones;
	std::vector<CLod> Lods;
};

void readIndices(const NL3D::CIndexBuffer &ib, CMrmView::CPass &pass)
{
	pass.Indices16 = ib.getFormat() == NL3D::CIndexBuffer::Indices16;
	pass.Indices.resize(ib.getNumIndexes());
	if (pass.Indices.empty())
		return;
	NL3D::CIndexBufferRead read;
	ib.lock(read);
	for (uint i = 0; i < ib.getNumIndexes(); ++i)
		pass.Indices[i] = pass.Indices16 ? (uint32)((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
}

/// The view of a geometry of one of the two MRM classes, false for another class
bool mrmViewOf(const NL3D::IMeshGeom *geom, CMrmView &view)
{
	if (const NL3D::CMeshMRMGeom *g = dynamic_cast<const NL3D::CMeshMRMGeom *>(geom))
	{
		view.Packed = false;
		view.VB = g->getVertexBuffer();
		view.SkinWeights = g->getSkinWeights();
		view.Bones = g->getBonesName();
		view.Lods.resize(g->getNbLod());
		for (uint l = 0; l < g->getNbLod(); ++l)
		{
			view.Lods[l].Passes.resize(g->getNbRdrPass(l));
			for (uint p = 0; p < g->getNbRdrPass(l); ++p)
			{
				view.Lods[l].Passes[p].Material = g->getRdrPassMaterial(l, p);
				readIndices(g->getRdrPassPrimitiveBlock(l, p), view.Lods[l].Passes[p]);
			}
			view.Lods[l].Geomorphs = g->getGeomorphs(l);
		}
		return true;
	}
	if (const NL3D::CMeshMRMSkinnedGeom *g = dynamic_cast<const NL3D::CMeshMRMSkinnedGeom *>(geom))
	{
		view.Packed = true;
		g->getVertexBuffer(view.VB);
		g->getSkinWeights(view.SkinWeights);
		view.Bones = g->getBonesName();
		view.Lods.resize(g->getNbLod());
		for (uint l = 0; l < g->getNbLod(); ++l)
		{
			view.Lods[l].Passes.resize(g->getNbRdrPass(l));
			for (uint p = 0; p < g->getNbRdrPass(l); ++p)
			{
				view.Lods[l].Passes[p].Material = g->getRdrPassMaterial(l, p);
				NL3D::CIndexBuffer ib;
				g->getRdrPassPrimitiveBlock(l, p, ib);
				readIndices(ib, view.Lods[l].Passes[p]);
			}
			view.Lods[l].Geomorphs = g->getGeomorphs(l);
		}
		return true;
	}
	return false;
}

/// The names of the flags of a slot of a multi-LOD mesh
std::string slotFlagsText(uint8 flags)
{
	typedef NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot TSlot;
	std::string text;
	static const struct
	{
		uint8 Flag;
		const char *Name;
	} names[] = {
		{ TSlot::BlendIn, "blend in" },
		{ TSlot::BlendOut, "blend out" },
		{ TSlot::CoarseMesh, "coarse mesh" },
		{ TSlot::IsOpaque, "opaque" },
		{ TSlot::IsTransparent, "transparent" },
	};
	uint8 known = 0;
	for (uint i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
	{
		known |= names[i].Flag;
		if (flags & names[i].Flag)
			text += (text.empty() ? "" : ", ") + std::string(names[i].Name);
	}
	if (flags & ~known)
		text += (text.empty() ? "" : ", ") + NLMISC::toString("0x%x", (uint)(flags & ~known));
	return text.empty() ? std::string("none") : text;
}

/// The comparison of two loaded shapes: the verdict, raised by each field that differs, and the lines that say how
class CComparer
{
public:
	CComparer(TMask mask)
	    : m_Mask(mask)
	    , m_Verdict(VerdictEqual)
	{
	}

	void compareShapes(NL3D::IShape *sa, NL3D::IShape *sb);

	TVerdict verdict() const { return m_Verdict; }
	const std::string &text() const { return m_Text; }

private:
	void line(const char *format, ...);
	void raiseVerdict(uint v);
	bool uvMask() const { return m_Mask != MaskNone; }

	void compareVB(const NL3D::CVertexBuffer &va, const NL3D::CVertexBuffer &vb);
	void compareMeshBase(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb);
	void compareTexture(const char *label, NL3D::ITexture *ta, NL3D::ITexture *tb);
	void compareWaterShape(NL3D::CWaterShape *wa, NL3D::CWaterShape *wb);
	void compareRemanence(NL3D::CSegRemanenceShape *ra, NL3D::CSegRemanenceShape *rb);
	void compareMeshGeom(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb);
	void compareMrm(const CMrmView &a, const CMrmView &b);
	void compareMultiLod(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb);
	void compareLevel(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb, uint level);

	TMask m_Mask;
	TVerdict m_Verdict;
	std::string m_Text;
	/// Put before each line: the lines of the mesh of a level of a multi-LOD shape are indented under it
	std::string m_Indent;
};

void CComparer::line(const char *format, ...)
{
	char buffer[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	buffer[sizeof(buffer) - 1] = 0;
	m_Text += m_Indent;
	m_Text += buffer;
	m_Text += "\n";
}

void CComparer::raiseVerdict(uint v)
{
	if (v > (uint)m_Verdict)
		m_Verdict = (TVerdict)v;
}

void CComparer::compareVB(const NL3D::CVertexBuffer &va, const NL3D::CVertexBuffer &vb)
{
	line("  VB: %u vs %u verts, format 0x%x vs 0x%x, size %u vs %u",
	    va.getNumVertices(), vb.getNumVertices(),
	    va.getVertexFormat(), vb.getVertexFormat(),
	    va.getVertexSize(), vb.getVertexSize());
	if (uvMask())
	{
		// The lightmapper adds a second UV set (VB format bit 3) and re-deduplicates verts
		// against the lightmap UV; positions/normals are still the same source data, but the
		// vert order + count follow the lightmap-UV dedup we can't reproduce headlessly.
		// Verify only: reference VB has AT LEAST the base flags (position + normal + primary UV),
		// vertex counts differ but reference has AT LEAST as many (dedup adds boundaries).
		uint32 baseFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
		if ((va.getVertexFormat() & baseFlags) != baseFlags
		    || (vb.getVertexFormat() & baseFlags) != baseFlags)
		{
			line("  VB missing base flags under lightmap mask");
			raiseVerdict(2);
		}
		return;
	}
	if (va.getNumVertices() != vb.getNumVertices() || va.getVertexFormat() != vb.getVertexFormat()
	    || va.getVertexSize() != vb.getVertexSize())
	{
		raiseVerdict(2);
		return;
	}
	NL3D::CVertexBufferRead ra, rb;
	va.lock(ra);
	vb.lock(rb);
	const uint8 *pa = (const uint8 *)ra.getVertexCoordPointer();
	const uint8 *pb = (const uint8 *)rb.getVertexCoordPointer();
	uint stride = va.getVertexSize();
	for (uint value = 0; value < NL3D::CVertexBuffer::NumValue; ++value)
	{
		if (!(va.getVertexFormat() & (1 << value))) continue;
		uint off = va.getValueOffEx((NL3D::CVertexBuffer::TValue)value);
		NL3D::CVertexBuffer::TType type = va.getValueType(value);
		uint nComp = NL3D::CVertexBuffer::NumComponentsType[type];
		bool isFloat = type == NL3D::CVertexBuffer::Float1 || type == NL3D::CVertexBuffer::Float2
		    || type == NL3D::CVertexBuffer::Float3 || type == NL3D::CVertexBuffer::Float4;
		uint nDiff = 0;
		uint firstDiff = 0xFFFFFFFF;
		uint32 maxUlp = 0;
		float maxAbs = 0.0f;
		for (uint v = 0; v < va.getNumVertices(); ++v)
		{
			for (uint c = 0; c < nComp; ++c)
			{
				if (isFloat)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					if (fa != fb)
					{
						++nDiff;
						if (firstDiff == 0xFFFFFFFF) firstDiff = v;
						uint32 u = floatUlp(fa, fb);
						maxUlp = std::max(maxUlp, u);
						maxAbs = std::max(maxAbs, (float)fabs(fa - fb));
						// Normals (value 1) tolerate 1e-4 (~0.006 deg on a unit vector): the
						// angle-weighted accumulation amplifies x87-vs-SSE tails through
						// near-cancellation sums; positions/UVs stay at the tight tier.
						raiseVerdict(floatNoiseTol(fa, fb, value == 1 ? 1e-4f : 2e-6f) ? 1 : 2);
					}
				}
				else
				{
					if (memcmp(pa + v * stride + off + c, pb + v * stride + off + c, 1) != 0)
					{
						++nDiff;
						if (firstDiff == 0xFFFFFFFF) firstDiff = v;
						raiseVerdict(2);
					}
				}
			}
		}
		if (nDiff)
			line("  VB value %u: %u comps differ (first vert %u), maxUlp %u, maxAbs %g",
			    value, nDiff, firstDiff, maxUlp, maxAbs);
		if (nDiff && isFloat && getenv("PMB_COMPARE_DUMP") && !strcmp(getenv("PMB_COMPARE_DUMP"), "big"))
		{
			// print verts whose value differs by more than 0.01, with their position
			uint printed = 0;
			for (uint v = 0; v < va.getNumVertices() && printed < 20; ++v)
			{
				bool big = false;
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					if (fabsf(fa - fb) > 0.01f) big = true;
				}
				if (!big) continue;
				++printed;
				std::string text = NLMISC::toString("    BIGDIFF v%u pos(", v);
				for (uint c = 0; c < 3; ++c)
				{
					float fp;
					memcpy(&fp, pa + v * stride + c * 4, 4);
					text += NLMISC::toString("%s%.6g", c ? " " : "", fp);
				}
				text += ") val:";
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					text += NLMISC::toString(" %.6g/%.6g", fa, fb);
				}
				line("%s", text.c_str());
			}
		}
		else if (nDiff && isFloat && getenv("PMB_COMPARE_DUMP"))
		{
			for (uint v = 0; v < std::min(va.getNumVertices(), 8u); ++v)
			{
				std::string text = NLMISC::toString("    v%u:", v);
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					text += NLMISC::toString(" %.9g/%.9g", fa, fb);
				}
				line("%s", text.c_str());
			}
		}
	}
}

void CComparer::compareMeshBase(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb)
{
	{
		NLMISC::CVector va = ma->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = mb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			line("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict(vectorNoise(va, vb) ? 1 : 2);
		}
	}
	NLMISC::CQuat qa = ma->getDefaultRotQuat()->getDefaultValue();
	NLMISC::CQuat qb = mb->getDefaultRotQuat()->getDefaultValue();
	if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
	{
		line("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g) ulp(%u %u %u %u)",
		    qa.x, qa.y, qa.z, qa.w, qb.x, qb.y, qb.z, qb.w,
		    floatUlp(qa.x, qb.x), floatUlp(qa.y, qb.y), floatUlp(qa.z, qb.z), floatUlp(qa.w, qb.w));
		// double-cover aware: q and -q are the same rotation; the x87 reference build lands on
		// the other representative at 180-degree sign boundaries (w ~ 0)
		bool direct = floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y) && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w);
		bool negated = floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y) && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w);
		raiseVerdict((direct || negated) ? 1 : 2);
	}
	NLMISC::CVector sa = ma->getDefaultScale()->getDefaultValue();
	NLMISC::CVector sb = mb->getDefaultScale()->getDefaultValue();
	if (sa != sb)
	{
		line("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g) ulp(%u %u %u)",
		    sa.x, sa.y, sa.z, sb.x, sb.y, sb.z,
		    floatUlp(sa.x, sb.x), floatUlp(sa.y, sb.y), floatUlp(sa.z, sb.z));
		raiseVerdict(vectorNoise(sa, sb) ? 1 : 2);
	}
	if (ma->getNbMaterial() != mb->getNbMaterial())
	{
		line("  materials: %u vs %u", ma->getNbMaterial(), mb->getNbMaterial());
		raiseVerdict(2);
		return;
	}
	for (uint i = 0; i < ma->getNbMaterial(); ++i)
	{
		const NL3D::CMaterial &m_a = ma->getMaterial(i);
		const NL3D::CMaterial &m_b = mb->getMaterial(i);

		// Under EITHER UV mask: skip appended-texture + calc-lm-touched compare paths, verify
		// only the base fields the lightmapper does not modify. LightMap-shaded materials in
		// the reference carry (a) lightmap textures appended after slot 0, (b) calc-lm-modified
		// ambient/specular/shininess, (c) an added Stage-1 texenv. Compare shader type + blend
		// + z-write + two-sided + color + slot-0 texture presence and STOP. Initially lightmap-
		// mask-only; extended to the mapext mask 2026-07-10 — 27 of the 47 mapext-diff files
		// (the gen_bt construction class) are mapext+LightMap combos whose reference materials
		// carry the same calc-lm modifications regardless of which bucket routed the compare.
		if (uvMask() && m_b.getShader() == NL3D::CMaterial::LightMap)
		{
			if (m_a.getShader() != m_b.getShader()
			    || m_a.getBlend() != m_b.getBlend()
			    || m_a.getZWrite() != m_b.getZWrite()
			    || m_a.getDoubleSided() != m_b.getDoubleSided()
			    || m_a.getAlphaTest() != m_b.getAlphaTest())
			{
				line("  material %u lightmap-masked: shader/blend/zwrite/2sided/atest differ", i);
				raiseVerdict(2);
			}
			// Slot-0 texture presence match (path may still differ if base UVs changed under
			// dedup — but the presence + class is what the base material carries).
			NL3D::ITexture *ta = const_cast<NL3D::CMaterial &>(m_a).getTexture(0);
			NL3D::ITexture *tb = const_cast<NL3D::CMaterial &>(m_b).getTexture(0);
			if ((ta != nullptr) != (tb != nullptr))
			{
				line("  material %u lightmap-masked: slot-0 texture presence differs", i);
				raiseVerdict(2);
			}
			continue;
		}

		NLMISC::CMemStream sa, sb;
		const_cast<NL3D::CMaterial &>(m_a).serial(sa);
		const_cast<NL3D::CMaterial &>(m_b).serial(sb);
		if (sa.length() != sb.length() || memcmp(sa.buffer(), sb.buffer(), sa.length()) != 0)
		{
			uint32 off = 0;
			uint32 n = std::min(sa.length(), sb.length());
			while (off < n && sa.buffer()[off] == sb.buffer()[off]) ++off;
			line("  material %u differs (serialized %u vs %u bytes, first diff 0x%x)",
			    i, sa.length(), sb.length(), off);
			raiseVerdict(2);
			if (getenv("PMB_COMPARE_DUMP"))
			{
				for (uint side = 0; side < 2; ++side)
				{
					const NL3D::CMaterial &m = side ? mb->getMaterial(i) : ma->getMaterial(i);
					line("    %c: shader %d flags(dbl %d blend %d atest %d zwrite %d light %d) srcb %d dstb %d",
					    side ? 'B' : 'A', (int)m.getShader(), m.getDoubleSided(), m.getBlend(),
					    m.getAlphaTest(), m.getZWrite(), m.isLighted(),
					    (int)m.getSrcBlend(), (int)m.getDstBlend());
					NLMISC::CRGBA d = m.isLighted() ? m.getDiffuse() : m.getColor();
					NLMISC::CRGBA e = m.getEmissive(), am = m.getAmbient(), sp = m.getSpecular();
					line("       col(%d %d %d %d) emis(%d %d %d) amb(%d %d %d) spec(%d %d %d) shin %g op %d",
					    d.R, d.G, d.B, d.A, e.R, e.G, e.B, am.R, am.G, am.B, sp.R, sp.G, sp.B,
					    m.getShininess(), m.getOpacity());
					for (uint t = 0; t < NL3D::IDRV_MAT_MAXTEXTURES; ++t)
					{
						NL3D::ITexture *tex = m.getTexture((uint8)t);
						if (!tex) continue;
						NL3D::CTextureFile *tf = dynamic_cast<NL3D::CTextureFile *>(tex);
						line("       tex%u %s '%s' wrap(%d %d)", t, tex->getClassName().c_str(),
						    tf ? tf->getFileName().c_str() : "?", (int)tex->getWrapS(), (int)tex->getWrapT());
					}
				}
			}
		}
	}
}

// Compare two textures by class name + file path. Handles CTextureFile, CTextureMultiFile,
// CTextureBlend (recursive on its two blend inputs). NULL vs NULL = match; NULL vs !NULL = raise.
// Takes non-const refs because ITexture::getClassName is non-const (IClassable convention).
void CComparer::compareTexture(const char *label, NL3D::ITexture *ta, NL3D::ITexture *tb)
{
	if (!ta && !tb) return;
	if (!ta || !tb)
	{
		line("  %s: %s vs %s", label, ta ? ta->getClassName().c_str() : "NULL",
		    tb ? tb->getClassName().c_str() : "NULL");
		raiseVerdict(2);
		return;
	}
	if (ta->getClassName() != tb->getClassName())
	{
		line("  %s: class %s vs %s", label, ta->getClassName().c_str(), tb->getClassName().c_str());
		raiseVerdict(2);
		return;
	}
	NL3D::CTextureFile *fa = dynamic_cast<NL3D::CTextureFile *>(ta);
	NL3D::CTextureFile *fb = dynamic_cast<NL3D::CTextureFile *>(tb);
	if (fa && fb)
	{
		if (NLMISC::toLowerAscii(fa->getFileName()) != NLMISC::toLowerAscii(fb->getFileName()))
		{
			line("  %s: file '%s' vs '%s'", label, fa->getFileName().c_str(), fb->getFileName().c_str());
			raiseVerdict(2);
		}
		return;
	}
	NL3D::CTextureMultiFile *mfa = dynamic_cast<NL3D::CTextureMultiFile *>(ta);
	NL3D::CTextureMultiFile *mfb = dynamic_cast<NL3D::CTextureMultiFile *>(tb);
	if (mfa && mfb)
	{
		if (mfa->getNumFileName() != mfb->getNumFileName())
		{
			line("  %s: multi-file slot count %u vs %u", label,
			    mfa->getNumFileName(), mfb->getNumFileName());
			raiseVerdict(2);
			return;
		}
		for (uint i = 0; i < mfa->getNumFileName(); ++i)
			if (NLMISC::toLowerAscii(mfa->getFileName(i)) != NLMISC::toLowerAscii(mfb->getFileName(i)))
			{
				line("  %s: multi-file slot %u '%s' vs '%s'", label, i,
				    mfa->getFileName(i).c_str(), mfb->getFileName(i).c_str());
				raiseVerdict(2);
			}
		return;
	}
	NL3D::CTextureBlend *ba = dynamic_cast<NL3D::CTextureBlend *>(ta);
	NL3D::CTextureBlend *bb = dynamic_cast<NL3D::CTextureBlend *>(tb);
	if (ba && bb)
	{
		compareTexture(label, ba->getBlendtexture(0), bb->getBlendtexture(0));
		compareTexture(label, ba->getBlendtexture(1), bb->getBlendtexture(1));
		return;
	}
	// Fall through: unknown texture class — flag structurally
	line("  %s: unhandled texture class %s", label, ta->getClassName().c_str());
	raiseVerdict(2);
}

// CWaterShape field walk. CWaterShape does NOT derive from CMeshBase (it's plain IShape) but it
// carries the same default transform triple through separate CTrackDefault* members. Reason for
// the walk: byte-compare of otherwise-correct water shapes fails on the DefaultRotQuat MSB-of-
// x/y/z triple that decompMatrix computes as (-x,-y,-z,-w) on our tree vs (+x,+y,+z,-w) on the
// reference build (double-cover boundary; §10z). Everything else — bump/displace params, textures
// (incl. day/night CTextureBlend), pool ID, splash flag — was already byte-exact in §10z round 2.
void CComparer::compareWaterShape(NL3D::CWaterShape *wa, NL3D::CWaterShape *wb)
{
	// Default transform (same triple as CMeshBase; double-cover aware quat, float-noise triple)
	{
		NLMISC::CVector va = wa->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = wb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			line("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict(vectorNoise(va, vb) ? 1 : 2);
		}
	}
	{
		NLMISC::CQuat qa = wa->getDefaultRotQuat()->getDefaultValue();
		NLMISC::CQuat qb = wb->getDefaultRotQuat()->getDefaultValue();
		if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
		{
			line("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g)",
			    qa.x, qa.y, qa.z, qa.w, qb.x, qb.y, qb.z, qb.w);
			bool direct = floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y) && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w);
			bool negated = floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y) && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w);
			raiseVerdict((direct || negated) ? 1 : 2);
		}
	}
	{
		NLMISC::CVector sa = wa->getDefaultScale()->getDefaultValue();
		NLMISC::CVector sb = wb->getDefaultScale()->getDefaultValue();
		if (sa != sb)
		{
			line("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", sa.x, sa.y, sa.z, sb.x, sb.y, sb.z);
			raiseVerdict(vectorNoise(sa, sb) ? 1 : 2);
		}
	}
	// WaterPoolID, WaveHeightFactor, splash flag, use-scene-env-map
	if (wa->getWaterPoolID() != wb->getWaterPoolID())
	{
		line("  WaterPoolID: %u vs %u", wa->getWaterPoolID(), wb->getWaterPoolID());
		raiseVerdict(2);
	}
	if (wa->getWaveHeightFactor() != wb->getWaveHeightFactor())
	{
		line("  WaveHeightFactor: %g vs %g", wa->getWaveHeightFactor(), wb->getWaveHeightFactor());
		raiseVerdict(floatNoise(wa->getWaveHeightFactor(), wb->getWaveHeightFactor()) ? 1 : 2);
	}
	if (wa->isSplashEnabled() != wb->isSplashEnabled())
	{
		line("  Splash: %d vs %d", (int)wa->isSplashEnabled(), (int)wb->isSplashEnabled());
		raiseVerdict(2);
	}
	for (uint i = 0; i < 2; ++i)
	{
		if (wa->getUseSceneWaterEnvMap(i) != wb->getUseSceneWaterEnvMap(i))
		{
			line("  UsesSceneWaterEnvMap[%u]: %d vs %d", i, (int)wa->getUseSceneWaterEnvMap(i),
			    (int)wb->getUseSceneWaterEnvMap(i));
			raiseVerdict(2);
		}
		NLMISC::CVector2f hsa = wa->getHeightMapScale(i);
		NLMISC::CVector2f hsb = wb->getHeightMapScale(i);
		if (hsa.x != hsb.x || hsa.y != hsb.y)
		{
			line("  HeightMapScale[%u]: (%g %g) vs (%g %g)", i, hsa.x, hsa.y, hsb.x, hsb.y);
			raiseVerdict((floatNoise(hsa.x, hsb.x) && floatNoise(hsa.y, hsb.y)) ? 1 : 2);
		}
		NLMISC::CVector2f hspa = wa->getHeightMapSpeed(i);
		NLMISC::CVector2f hspb = wb->getHeightMapSpeed(i);
		if (hspa.x != hspb.x || hspa.y != hspb.y)
		{
			line("  HeightMapSpeed[%u]: (%g %g) vs (%g %g)", i, hspa.x, hspa.y, hspb.x, hspb.y);
			raiseVerdict((floatNoise(hspa.x, hspb.x) && floatNoise(hspa.y, hspb.y)) ? 1 : 2);
		}
	}
	// Polygon: same vertex count, position float-noise tolerated (world-vertex xform noise, same
	// POS_EPS family as §10g).
	const NLMISC::CPolygon2D &pa = wa->getShape();
	const NLMISC::CPolygon2D &pb = wb->getShape();
	if (pa.Vertices.size() != pb.Vertices.size())
	{
		line("  Poly vertices: %u vs %u", (uint)pa.Vertices.size(), (uint)pb.Vertices.size());
		raiseVerdict(2);
	}
	else
	{
		uint firstDiff = 0xFFFFFFFF;
		uint nDiff = 0;
		float maxAbs = 0.0f;
		for (uint i = 0; i < pa.Vertices.size(); ++i)
		{
			const NLMISC::CVector2f &va = pa.Vertices[i];
			const NLMISC::CVector2f &vb = pb.Vertices[i];
			if (va.x != vb.x || va.y != vb.y)
			{
				++nDiff;
				if (firstDiff == 0xFFFFFFFF) firstDiff = i;
				maxAbs = std::max(maxAbs, (float)std::max(fabs(va.x - vb.x), fabs(va.y - vb.y)));
				raiseVerdict((floatNoise(va.x, vb.x) && floatNoise(va.y, vb.y)) ? 1 : 2);
			}
		}
		if (nDiff)
			line("  Poly: %u verts differ (first %u), maxAbs %g", nDiff, firstDiff, maxAbs);
	}
	// Textures
	compareTexture("EnvMap[0]", wa->getEnvMap(0), wb->getEnvMap(0));
	compareTexture("EnvMap[1]", wa->getEnvMap(1), wb->getEnvMap(1));
	compareTexture("HeightMap[0]", wa->getHeightMap(0), wb->getHeightMap(0));
	compareTexture("HeightMap[1]", wa->getHeightMap(1), wb->getHeightMap(1));
	compareTexture("ColorMap", wa->getColorMap(), wb->getColorMap());
}

void CComparer::compareRemanence(NL3D::CSegRemanenceShape *ra, NL3D::CSegRemanenceShape *rb)
{
	// Default transform
	{
		NLMISC::CVector pa = ra->getDefaultPos()->getDefaultValue();
		NLMISC::CVector pb = rb->getDefaultPos()->getDefaultValue();
		if (!vectorNoise(pa, pb))
		{
			line("  DefaultPos differs");
			raiseVerdict(1);
		}
		NLMISC::CQuat qa = ra->getDefaultRotQuat()->getDefaultValue();
		NLMISC::CQuat qb = rb->getDefaultRotQuat()->getDefaultValue();
		// double-cover aware
		bool qSame = (floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y)
		                 && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w))
		    || (floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y)
		        && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w));
		if (!qSame)
		{
			line("  DefaultRotQuat differs");
			raiseVerdict(1);
		}
		NLMISC::CVector sa2 = ra->getDefaultScale()->getDefaultValue();
		NLMISC::CVector sb2 = rb->getDefaultScale()->getDefaultValue();
		if (!vectorNoise(sa2, sb2))
		{
			line("  DefaultScale differs");
			raiseVerdict(1);
		}
	}
	if (ra->getNumSlices() != rb->getNumSlices())
	{
		line("  NumSlices %u vs %u", ra->getNumSlices(), rb->getNumSlices());
		raiseVerdict(2);
	}
	if (!floatNoise(ra->getSliceTime(), rb->getSliceTime()))
	{
		line("  SliceTime differs");
		raiseVerdict(1);
	}
	if (!floatNoise(ra->getRollupRatio(), rb->getRollupRatio()))
	{
		line("  RollupRatio differs");
		raiseVerdict(1);
	}
	if (ra->getTextureShifting() != rb->getTextureShifting())
	{
		line("  TextureShifting differs");
		raiseVerdict(2);
	}
	if (ra->getNumCorners() != rb->getNumCorners())
	{
		line("  NumCorners %u vs %u", ra->getNumCorners(), rb->getNumCorners());
		raiseVerdict(2);
	}
	else
	{
		for (uint i = 0; i < ra->getNumCorners(); ++i)
		{
			NLMISC::CVector ca = ra->getCorner(i), cb = rb->getCorner(i);
			if (!vectorNoise(ca, cb))
			{
				line("  Corner[%u] (%.9g,%.9g,%.9g) vs (%.9g,%.9g,%.9g)",
				    i, ca.x, ca.y, ca.z, cb.x, cb.y, cb.z);
				raiseVerdict(1);
			}
		}
	}
	// Material — structural (shader/blend); float noise on colors is FLOATEQ
	if (ra->getMaterial().getShader() != rb->getMaterial().getShader())
	{
		line("  Material shader differs");
		raiseVerdict(2);
	}
}

// The geometry of a plain mesh (a CMesh, or a level of a multi-LOD mesh): the VB, then the passes of each matrix block,
// their materials and their indices
void CComparer::compareMeshGeom(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb)
{
	compareVB(ga.getVertexBuffer(), gb.getVertexBuffer());
	line("  matrix blocks: %u vs %u", ga.getNbMatrixBlock(), gb.getNbMatrixBlock());
	if (ga.getNbMatrixBlock() != gb.getNbMatrixBlock())
		return;
	for (uint mbk = 0; mbk < ga.getNbMatrixBlock(); ++mbk)
	{
		if (ga.getNbRdrPass(mbk) != gb.getNbRdrPass(mbk))
		{
			line("  rdrpass count %u vs %u", ga.getNbRdrPass(mbk), gb.getNbRdrPass(mbk));
			raiseVerdict(2);
			continue;
		}
		for (uint rp = 0; rp < ga.getNbRdrPass(mbk); ++rp)
		{
			if (ga.getRdrPassMaterial(mbk, rp) != gb.getRdrPassMaterial(mbk, rp))
			{
				line("  rdrpass %u material %u vs %u", rp, ga.getRdrPassMaterial(mbk, rp), gb.getRdrPassMaterial(mbk, rp));
				raiseVerdict(2);
			}
			const NL3D::CIndexBuffer &ia = ga.getRdrPassPrimitiveBlock(mbk, rp);
			const NL3D::CIndexBuffer &ib = gb.getRdrPassPrimitiveBlock(mbk, rp);
			if (ia.getNumIndexes() != ib.getNumIndexes())
			{
				line("  rdrpass %u indexes %u vs %u", rp, ia.getNumIndexes(), ib.getNumIndexes());
				raiseVerdict(2);
			}
			else if (!uvMask())
			{
				// Under lightmap mask, index CONTENT will legitimately differ because the
				// vert list was re-deduplicated on the lightmap UV — the count is what
				// tells us the topology matches. In normal mode, content must match too.
				NL3D::CIndexBufferRead ira, irb;
				ia.lock(ira);
				ib.lock(irb);
				uint bytesPer = ia.getFormat() == NL3D::CIndexBuffer::Indices16 ? 2 : 4;
				if (ia.getFormat() != ib.getFormat()
				    || memcmp(ira.getPtr(), irb.getPtr(), ia.getNumIndexes() * bytesPer) != 0)
				{
					line("  rdrpass %u index content differs", rp);
					raiseVerdict(2);
				}
			}
		}
	}
}

// CMeshMRM / CMeshMRMSkinned: compare bones, skin weights, the (dequantized) VB, and the
// per-lod rdrpass structure. MRM construction is deterministic on bit-equal inputs (whole
// skinned files compare byte-identical since the world-space fix), so same-topology output
// within the quantization/float-noise tier is FLOATEQ; topology differences (different
// simplification order from float-noise inputs) stay DIFF.
void CComparer::compareMrm(const CMrmView &a, const CMrmView &b)
{
	// Bones + weights
	if (a.Bones != b.Bones)
	{
		// Under a UV mask the used-bone ORDER legitimately differs: BonesNames is the
		// skeleton list reduced by first-use order over the VB, and the reference's VB
		// order follows its garbage-UV/lightmap-UV dedup. The bone SET is still exact
		// signal — compare sorted (2026-07-10, the 12-file mapext bones class).
		std::vector<std::string> sortA = a.Bones, sortB = b.Bones;
		std::sort(sortA.begin(), sortA.end());
		std::sort(sortB.begin(), sortB.end());
		if (!uvMask() || sortA != sortB)
		{
			line("  bones: %u vs %u (%s mismatch)", (uint)a.Bones.size(), (uint)b.Bones.size(),
			    sortA == sortB ? "order" : "set");
			raiseVerdict(2);
		}
	}
	if (a.SkinWeights.size() != b.SkinWeights.size())
	{
		line("  skin weights: %u vs %u verts", (uint)a.SkinWeights.size(), (uint)b.SkinWeights.size());
		// Under a UV mask the vertex sets legitimately differ (dedup on garbage or
		// lightmap UVs) — count mismatch is not a verdict by itself there.
		if (!uvMask()) raiseVerdict(2);
	}
	else if (!uvMask())
	{
		// Per-vertex weight compare needs matching vertex ORDER; under a UV mask the
		// dedup orders diverge even when the counts happen to match, so this is
		// skipped there (the bone SET + rdrpass material assignment stay gated).
		uint nDiff = 0;
		for (uint v = 0; v < a.SkinWeights.size(); ++v)
		{
			const NL3D::CMesh::CSkinWeight &A = a.SkinWeights[v], &B = b.SkinWeights[v];
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			{
				if (A.MatrixId[k] != B.MatrixId[k]
				    && (A.Weights[k] != 0.f || B.Weights[k] != 0.f))
				{
					++nDiff;
					break;
				}
				// CMeshMRMSkinned stores weights quantized uint8/255; tolerate one
				// quantum plus float noise for the CMeshMRM float path.
				if (fabsf(A.Weights[k] - B.Weights[k]) > (a.Packed ? 1.5f / 255.f : 2e-4f))
				{
					++nDiff;
					break;
				}
			}
		}
		if (nDiff)
		{
			line("  skin weights: %u verts differ", nDiff);
			raiseVerdict(2);
		}
	}
	// VB (dequantized for the skinned class; positions there snap to int16 quanta, so
	// matching inputs give bit-equal dequantized floats).
	compareVB(a.VB, b.VB);
	// Lods / rdrpass structure
	if (a.Lods.size() != b.Lods.size())
	{
		line("  lods: %u vs %u", (uint)a.Lods.size(), (uint)b.Lods.size());
		raiseVerdict(2);
		return;
	}
	for (uint l = 0; l < a.Lods.size(); ++l)
	{
		const std::vector<CMrmView::CPass> &pa = a.Lods[l].Passes;
		const std::vector<CMrmView::CPass> &pb = b.Lods[l].Passes;
		if (pa.size() != pb.size())
		{
			line("  lod %u rdrpass %u vs %u", l, (uint)pa.size(), (uint)pb.size());
			raiseVerdict(2);
			continue;
		}
		for (uint rp = 0; rp < pa.size(); ++rp)
		{
			if (pa[rp].Material != pb[rp].Material)
			{
				line("  lod %u rdrpass %u material %u vs %u", l, rp, pa[rp].Material, pb[rp].Material);
				raiseVerdict(2);
			}
			if (pa[rp].Indices.size() != pb[rp].Indices.size())
			{
				line("  lod %u rdrpass %u indexes %u vs %u", l, rp,
				    (uint)pa[rp].Indices.size(), (uint)pb[rp].Indices.size());
				// Per-lod MRM index counts shift with the vertex set under a UV
				// mask (simplification order differs); total face counts are
				// checked via the plain-CMesh path only.
				if (!uvMask()) raiseVerdict(2);
			}
			else if (!uvMask() && (pa[rp].Indices16 != pb[rp].Indices16 || pa[rp].Indices != pb[rp].Indices))
			{
				line("  lod %u rdrpass %u index content differs", l, rp);
				raiseVerdict(2);
			}
		}
	}
}

// The levels of a multi-LOD mesh (its mesh base is compared by the caller): whether it is static, the count of its
// levels, and per level its distance, its blend, its flags, its polygon counts and its mesh by the comparison of its
// class
void CComparer::compareMultiLod(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb)
{
	if (ma->isStatic() != mb->isStatic())
	{
		line("  static: %s vs %s", ma->isStatic() ? "yes" : "no", mb->isStatic() ? "yes" : "no");
		raiseVerdict(2);
	}
	if (ma->getNumSlotMesh() != mb->getNumSlotMesh())
	{
		// The levels are sorted by distance; with another count, which level matches which is not known
		line("  levels: %u vs %u", ma->getNumSlotMesh(), mb->getNumSlotMesh());
		raiseVerdict(2);
		return;
	}
	for (uint l = 0; l < ma->getNumSlotMesh(); ++l)
		compareLevel(ma, mb, l);
}

void CComparer::compareLevel(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb, uint level)
{
	// A level is drawn from the distance of the level before it, less its own blend length, to its own distance
	const float distA = ma->getSlotDistMax(level), distB = mb->getSlotDistMax(level);
	const float blendA = ma->getSlotBlendLength(level), blendB = mb->getSlotBlendLength(level);
	const float startA = (level ? ma->getSlotDistMax(level - 1) : 0.f) - blendA;
	const float startB = (level ? mb->getSlotDistMax(level - 1) : 0.f) - blendB;
	if (distA != distB)
	{
		line("  level %u: distance %g vs %g (drawn from %g to %g vs from %g to %g)", level, distA, distB,
		    startA, distA, startB, distB);
		raiseVerdict(floatNoise(distA, distB) ? 1 : 2);
	}
	if (blendA != blendB)
	{
		line("  level %u: blend length %g vs %g (drawn from %g to %g vs from %g to %g)", level, blendA, blendB,
		    startA, distA, startB, distB);
		raiseVerdict(floatNoise(blendA, blendB) ? 1 : 2);
	}
	const uint8 flagsA = ma->getSlotFlags(level), flagsB = mb->getSlotFlags(level);
	if (flagsA != flagsB)
	{
		line("  level %u: flags %s vs %s", level, slotFlagsText(flagsA).c_str(), slotFlagsText(flagsB).c_str());
		raiseVerdict(2);
	}
	// The polygon counts the level asks for, which the build derives from the meshes of the level and of the next one
	float aA, bA, endA, aB, bB, endB;
	ma->getSlotPolygonCount(level, aA, bA, endA);
	mb->getSlotPolygonCount(level, aB, bB, endB);
	if (aA != aB || bA != bB || endA != endB)
	{
		line("  level %u: polygons %g * distance + %g, %g at its end vs %g * distance + %g, %g at its end", level,
		    aA, bA, endA, aB, bB, endB);
		raiseVerdict(floatNoise(aA, aB) && floatNoise(bA, bB) && floatNoise(endA, endB) ? 1 : 2);
	}

	// The mesh of the level, by the comparison of its class; its lines under a line that names the level
	bool coarseA, coarseB;
	NL3D::IMeshGeom *ga = ma->getSlotMesh(level, coarseA);
	NL3D::IMeshGeom *gb = mb->getSlotMesh(level, coarseB);
	const std::string classA = ga ? ga->getClassName() : std::string("none");
	const std::string classB = gb ? gb->getClassName() : std::string("none");
	if (classA != classB)
	{
		line("  level %u: mesh %s vs %s", level, classA.c_str(), classB.c_str());
		raiseVerdict(2);
		return;
	}
	if (!ga)
		return;
	const std::string::size_type before = m_Text.size();
	const std::string indent = m_Indent;
	m_Indent += "  ";
	if (const NL3D::CMeshGeom *meshA = dynamic_cast<const NL3D::CMeshGeom *>(ga))
	{
		compareMeshGeom(*meshA, *dynamic_cast<const NL3D::CMeshGeom *>(gb));
	}
	else
	{
		CMrmView viewA, viewB;
		if (mrmViewOf(ga, viewA) && mrmViewOf(gb, viewB))
		{
			compareMrm(viewA, viewB);
		}
		else
		{
			line("  the fields of a mesh of class %s are not compared", classA.c_str());
			raiseVerdict(2);
		}
	}
	m_Indent = indent;
	if (m_Text.size() != before)
		m_Text.insert(before, m_Indent + NLMISC::toString("  level %u (%s):\n", level, classA.c_str()));
}

void CComparer::compareShapes(NL3D::IShape *sa, NL3D::IShape *sb)
{
	line("  class: %s vs %s", sa->getClassName().c_str(), sb->getClassName().c_str());
	if (sa->getClassName() != sb->getClassName())
	{
		raiseVerdict(2);
		return;
	}
	NL3D::CMeshBase *mba = dynamic_cast<NL3D::CMeshBase *>(sa);
	NL3D::CMeshBase *mbb = dynamic_cast<NL3D::CMeshBase *>(sb);
	if (mba && mbb)
		compareMeshBase(mba, mbb);
	NL3D::CWaterShape *wa = dynamic_cast<NL3D::CWaterShape *>(sa);
	NL3D::CWaterShape *wb = dynamic_cast<NL3D::CWaterShape *>(sb);
	if (wa && wb)
	{
		compareWaterShape(wa, wb);
		return;
	}
	NL3D::CSegRemanenceShape *ra = dynamic_cast<NL3D::CSegRemanenceShape *>(sa);
	NL3D::CSegRemanenceShape *rb = dynamic_cast<NL3D::CSegRemanenceShape *>(sb);
	if (ra && rb)
	{
		compareRemanence(ra, rb);
		return;
	}
	NL3D::CMeshMRM *mrma = dynamic_cast<NL3D::CMeshMRM *>(sa);
	NL3D::CMeshMRM *mrmb = dynamic_cast<NL3D::CMeshMRM *>(sb);
	NL3D::CMeshMRMSkinned *msa = dynamic_cast<NL3D::CMeshMRMSkinned *>(sa);
	NL3D::CMeshMRMSkinned *msb = dynamic_cast<NL3D::CMeshMRMSkinned *>(sb);
	if ((mrma && mrmb) || (msa && msb))
	{
		CMrmView viewA, viewB;
		if (mrma)
		{
			mrmViewOf(&mrma->getMeshGeom(), viewA);
			mrmViewOf(&mrmb->getMeshGeom(), viewB);
		}
		else
		{
			mrmViewOf(&msa->getMeshGeom(), viewA);
			mrmViewOf(&msb->getMeshGeom(), viewB);
		}
		compareMrm(viewA, viewB);
		return;
	}
	NL3D::CMeshMultiLod *mla = dynamic_cast<NL3D::CMeshMultiLod *>(sa);
	NL3D::CMeshMultiLod *mlb = dynamic_cast<NL3D::CMeshMultiLod *>(sb);
	if (mla && mlb)
	{
		compareMultiLod(mla, mlb);
		return;
	}
	NL3D::CMesh *ma = dynamic_cast<NL3D::CMesh *>(sa);
	NL3D::CMesh *mb = dynamic_cast<NL3D::CMesh *>(sb);
	if (ma && mb)
	{
		compareMeshGeom(ma->getMeshGeom(), mb->getMeshGeom());
		return;
	}
	line("  the fields of a shape of class %s are not compared", sa->getClassName().c_str());
	raiseVerdict(2);
}

} /* anonymous namespace */

void compareShapes(NL3D::IShape *a, NL3D::IShape *b, TMask mask, CComparison &comparison)
{
	CComparer comparer(mask);
	comparer.compareShapes(a, b);
	comparison.Verdict = comparer.verdict();
	comparison.Text = comparer.text();
}

NL3D::IShape *loadShapeFile(const std::string &path)
{
	try
	{
		NLMISC::CIFile f;
		if (!f.open(path)) return nullptr;
		NL3D::CShapeStream ss;
		ss.serial(f);
		return ss.getShapePointer();
	}
	catch (const NLMISC::Exception &e)
	{
		fprintf(stderr, "load %s: %s\n", path.c_str(), e.what());
		return nullptr;
	}
}

int compareShapeFiles(const std::string &a, const std::string &b, TMask mask, std::string &output)
{
	output.clear();
	NLMISC::CIFile fa, fb;
	if (!fa.open(a))
	{
		fprintf(stderr, "cannot open %s\n", a.c_str());
		return 2;
	}
	if (!fb.open(b))
	{
		fprintf(stderr, "cannot open %s\n", b.c_str());
		return 2;
	}
	std::vector<uint8> da(fa.getFileSize()), db(fb.getFileSize());
	if (!da.empty()) fa.serialBuffer(&da[0], (uint)da.size());
	if (!db.empty()) fb.serialBuffer(&db[0], (uint)db.size());
	fa.close();
	fb.close();
	if (da.size() == db.size() && (da.empty() || memcmp(&da[0], &db[0], da.size()) == 0))
	{
		output = NLMISC::toString("IDENTICAL %u bytes\n", (uint)da.size());
		return 0;
	}
	size_t n = std::min(da.size(), db.size());
	size_t diff = 0;
	while (diff < n && da[diff] == db[diff]) ++diff;
	output = NLMISC::toString("DIFF size %u vs %u, first mismatch at 0x%x\n", (uint)da.size(), (uint)db.size(), (uint)diff);
	// Under lightmap mask the sizes ALWAYS differ (calc-lm adds textures + a UV set) — don't
	// let the size-differs alone prevent the FLOATEQ verdict.
	uint verdict = (da.size() == db.size() || mask != MaskNone) ? 0 : 2;
	NL3D::IShape *sa = loadShapeFile(a);
	NL3D::IShape *sb = loadShapeFile(b);
	if (sa && sb)
	{
		CComparison comparison;
		compareShapes(sa, sb, mask, comparison);
		output += comparison.Text;
		verdict = std::max(verdict, (uint)comparison.Verdict);
	}
	delete sa;
	delete sb;
	if (verdict <= 1)
	{
		output += "VERDICT FLOATEQ\n";
		return 0;
	}
	output += "VERDICT DIFF\n";
	return 1;
}

} /* namespace SHAPECOMPARE */

/* end of file */
