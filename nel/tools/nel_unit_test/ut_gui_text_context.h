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

#ifndef UT_GUI_TEXT_CONTEXT_H
#define UT_GUI_TEXT_CONTEXT_H

#include <nel/misc/types_nl.h>
#include <nel/misc/rgba.h>
#include <nel/3d/u_text_context.h>
#include <nel/gui/view_renderer.h>

class CUTGuiLetterColors : public NL3D::ULetterColors
{
public:
	bool isSameLetterColors(NL3D::ULetterColors *letterColors) NL_OVERRIDE { return letterColors == this; }
	void pushLetterColor(uint /* index */, const NLMISC::CRGBA & /* color */) NL_OVERRIDE { }
};

/** A text context without a driver and without a font, for the tests of the views that hold a text: every string has no
 *  size and nothing is drawn. A text view asks its text context for the size of its font when it is made, so a test that
 *  makes one calls useTestTextContext() first.
 */
class CUTGuiTextContext : public NL3D::UTextContext
{
public:
	CUTGuiTextContext()
	    : m_FontSize(12)
	    , m_Embolden(false)
	    , m_Oblique(false)
	    , m_HotSpot(BottomLeft)
	    , m_Shaded(false)
	    , m_ShadeOutline(false)
	{
	}

	void setColor(NLMISC::CRGBA /* color */) NL_OVERRIDE { }
	void setFontSize(uint32 fontSize) NL_OVERRIDE { m_FontSize = fontSize; }
	uint32 getFontSize() const NL_OVERRIDE { return m_FontSize; }
	void setEmbolden(bool b) NL_OVERRIDE { m_Embolden = b; }
	bool getEmbolden() const NL_OVERRIDE { return m_Embolden; }
	void setOblique(bool b) NL_OVERRIDE { m_Oblique = b; }
	bool getOblique() const NL_OVERRIDE { return m_Oblique; }
	void setHotSpot(THotSpot hotSpot) NL_OVERRIDE { m_HotSpot = hotSpot; }
	THotSpot getHotSpot() const NL_OVERRIDE { return m_HotSpot; }
	void setScaleX(float /* scaleX */) NL_OVERRIDE { }
	void setScaleY(float /* scaleY */) NL_OVERRIDE { }
	float getScaleX() const NL_OVERRIDE { return 1.f; }
	float getScaleY() const NL_OVERRIDE { return 1.f; }
	void setShaded(bool b) NL_OVERRIDE { m_Shaded = b; }
	bool getShaded() const NL_OVERRIDE { return m_Shaded; }
	void setShadeOutline(bool b) NL_OVERRIDE { m_ShadeOutline = b; }
	bool getShadeOutline() const NL_OVERRIDE { return m_ShadeOutline; }
	void setShadeExtent(float /* x */, float /* y */) NL_OVERRIDE { }
	void setShadeColor(NLMISC::CRGBA /* sc */) NL_OVERRIDE { }
	NLMISC::CRGBA getShadeColor() const NL_OVERRIDE { return NLMISC::CRGBA::Black; }
	void setKeep800x600Ratio(bool /* keep */) NL_OVERRIDE { }
	bool getKeep800x600Ratio() const NL_OVERRIDE { return false; }
	uint32 textPush(const char * /* format */, ...) NL_OVERRIDE { return 0; }
	uint32 textPush(NLMISC::CUtfStringView /* sv */) NL_OVERRIDE { return 0; }
	void setStringColor(uint32 /* i */, NLMISC::CRGBA /* newCol */) NL_OVERRIDE { }
	void setStringSelection(uint32 /* i */, uint32 /* selectStart */, uint32 /* selectSize */) NL_OVERRIDE { }
	void resetStringSelection(uint32 /* i */) NL_OVERRIDE { }
	void erase(uint32 /* i */) NL_OVERRIDE { }
	CStringInfo getStringInfo(uint32 /* i */) NL_OVERRIDE { return CStringInfo(); }
	CStringInfo getStringInfo(NLMISC::CUtfStringView /* sv */) NL_OVERRIDE { return CStringInfo(); }
	CStringInfo getStringInfo(NLMISC::CUtfStringView /* sv */, size_t /* len */) NL_OVERRIDE { return CStringInfo(); }
	void clear() NL_OVERRIDE { }
	void printAt(float /* x */, float /* y */, uint32 /* i */) NL_OVERRIDE { }
	void printClipAt(NL3D::URenderStringBuffer & /* renderBuffer */, float /* x */, float /* y */, uint32 /* i */, float /* xmin */, float /* ymin */, float /* xmax */, float /* ymax */) NL_OVERRIDE { }
	void printClipAtUnProjected(NL3D::URenderStringBuffer & /* renderBuffer */, class NL3D::CFrustum & /* frustum */, const NLMISC::CMatrix & /* worldSpaceMatrix */, float /* x */, float /* y */, float /* depth */, uint32 /* i */, float /* xmin */, float /* ymin */, float /* xmax */, float /* ymax */) NL_OVERRIDE { }
	void printClipAtOld(float /* x */, float /* y */, uint32 /* i */, float /* xmin */, float /* ymin */, float /* xmax */, float /* ymax */) NL_OVERRIDE { }
	void printAt(float /* x */, float /* y */, NLMISC::CUtfStringView /* sv */) NL_OVERRIDE { }
	void printfAt(float /* x */, float /* y */, const char * /* format */, ...) NL_OVERRIDE { }
	void render3D(const NLMISC::CMatrix & /* mat */, NLMISC::CUtfStringView /* sv */) NL_OVERRIDE { }
	void render3D(const NLMISC::CMatrix & /* mat */, const char * /* format */, ...) NL_OVERRIDE { }
	float getLastXBound() const NL_OVERRIDE { return 0.f; }
	void dumpCacheTexture(const char * /* filename */) NL_OVERRIDE { }
	NL3D::URenderStringBuffer *createRenderBuffer() NL_OVERRIDE { return NULL; }
	void deleteRenderBuffer(NL3D::URenderStringBuffer * /* buffer */) NL_OVERRIDE { }
	void flushRenderBuffer(NL3D::URenderStringBuffer * /* buffer */) NL_OVERRIDE { }
	void flushRenderBufferUnProjected(NL3D::URenderStringBuffer * /* buffer */, bool /* zwrite */) NL_OVERRIDE { }
	void setLetterColors(NL3D::ULetterColors * /* letterColors */, uint /* index */) NL_OVERRIDE { }
	bool isSameLetterColors(NL3D::ULetterColors * /* letterColors */, uint /* index */) NL_OVERRIDE { return false; }
	NL3D::ULetterColors *createLetterColors() NL_OVERRIDE { return new CUTGuiLetterColors(); }

private:
	uint32 m_FontSize;
	bool m_Embolden;
	bool m_Oblique;
	THotSpot m_HotSpot;
	bool m_Shaded;
	bool m_ShadeOutline;
};

/// The text views made from here on use the test text context, which is never released: a view asks for it when it is deleted
inline void useTestTextContext()
{
	static CUTGuiTextContext *s_TextContext = new CUTGuiTextContext();
	NLGUI::CViewRenderer::setTextContext(s_TextContext);
}

#endif // UT_GUI_TEXT_CONTEXT_H
