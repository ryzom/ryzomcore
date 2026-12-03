// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include "StdAfx.h"
#include "render_pages.h"

// not in a final build (see client_config.cpp)
#if !FINAL_VERSION

#include "client_config.h"
#include "client_configDlg.h"
#include "layout.h"
#include "localize.h"

#include "nel/misc/bitmap.h"
#include "nel/misc/file.h"
#include "nel/misc/i18n.h"
#include "nel/misc/path.h"

#include <cstdio>

// ***************************************************************************

namespace {

/// The names of the pages in the file names, indexed by TPage
const char *s_PageNames[CLIENT_CONFIG::PageCount] = {
	"general",
	"display",
	"display_details",
	"display_advanced",
	"sound",
	"system_info",
	"opengl_info",
	"opengl3_info",
	"direct3d_info",
	"opengles3_info"
};

/// The page of the controls of the dialog itself
const sint s_NoPage = -1;

/// A control under the name its widget has in the forms of the Qt tool, so that the places of the two tools
/// compare line by line. A check box or radio button of the Qt tool is a container with the button and its text.
struct CControlName
{
	sint Page;
	int Id;
	const char *Name;
};

// clang-format off
const CControlName s_ControlNames[] = {
	{ s_NoPage, IDC_TREE1, "treeWidget" },
	{ s_NoPage, IDOK, "okButton" },
	{ s_NoPage, IDCANCEL, "cancelButton" },
	{ s_NoPage, ID_APPLY, "applyButton" },
	{ s_NoPage, ID_DEFAULT, "defaultButton" },
	{ s_NoPage, ID_LAUNCH, "playButton" },

	{ CLIENT_CONFIG::PageGeneral, IDC_LANGUAGE_TEXT, "languageLabel" },
	{ CLIENT_CONFIG::PageGeneral, IDC_LANGUAGE, "languageComboBox" },
	{ CLIENT_CONFIG::PageGeneral, IDC_SAVE_CONFIG, "saveConfigOnQuitCheckBoxContainer" },
	{ CLIENT_CONFIG::PageGeneral, IDC_ADVANCED_GROUP, "advancedGroupBox" },
	{ CLIENT_CONFIG::PageGeneral, IDC_SLEEP, "lowPriorityProcessCheckBoxContainer" },

	{ CLIENT_CONFIG::PageDisplay, IDC_DRIVER_GROUP, "driverGroupBox" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DRIVER_TEXT, "videoDriverLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DRV3D_AUTO, "autoRadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_OPENGL, "openglRadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_OPENGL3, "opengl3RadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DIRECT3D, "direct3dRadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_OPENGLES3, "opengles3RadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_PARAMETERS_GROUP, "parametersGroupBox" },
	{ CLIENT_CONFIG::PageDisplay, IDC_WINDOWED_TEXT, "windowedLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_FULLSCREEN, "fullscreenRadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DISPLAY_FS_TEXT0, "videoModeLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_MODE, "videomodeComboBox" },
	{ CLIENT_CONFIG::PageDisplay, IDC_WINDOW, "windowedRadioButtonContainer" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DISPLAY_WND_TEXT0, "widthLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_WIDTH, "widthLineEdit" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DISPLAY_WND_TEXT1, "heightLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_HEIGHT, "heightLineEdit" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DISPLAY_WND_TEXT2, "xLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_POSITION_X, "xpositionLineEdit" },
	{ CLIENT_CONFIG::PageDisplay, IDC_DISPLAY_WND_TEXT3, "yLabel" },
	{ CLIENT_CONFIG::PageDisplay, IDC_POSITION_Y, "ypositionLineEdit" },

	{ CLIENT_CONFIG::PageDisplayDetails, IDC_LANDSCAPE_GROUP, "landscapeGroupBox" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_LANDSCAPE_TEXT, "landscapeLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_LANDSCAPE_QUALITY, "landscapeSlider" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_LANDSCAPE_QUALITY_VALUE, "landscapeValLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_CHARACTER_GROUP, "charactersGroupBox" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_CHARACTER_TEXT, "charactersLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_CHARACTER_QUALITY, "charactersSlider" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_CHARACTER_QUALITY_VALUE, "characterValLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_FX_GROUP, "fxGroupBox" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_FX_TEXT, "fxLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_FX_QUALITY, "fxSlider" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_FX_QUALITY_VALUE, "fxValLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_TEXTURE_GROUP, "texturesGroupBox" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_TEXTURE_TEXT, "texturesLabel" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_TEXTURE_QUALITY, "texturesSlider" },
	{ CLIENT_CONFIG::PageDisplayDetails, IDC_TEXTURE_QUALITY_VALUE, "texturesValLabel" },

	{ CLIENT_CONFIG::PageDisplayAdvanced, IDC_ADVANCED_TEXT, "label" },
	{ CLIENT_CONFIG::PageDisplayAdvanced, IDC_FORCE_DXTC, "texcompressionCheckBoxContainer" },
	{ CLIENT_CONFIG::PageDisplayAdvanced, IDC_DISABLE_VERTEX_PROGRAM, "vertexshaderCheckBoxContainer" },
	{ CLIENT_CONFIG::PageDisplayAdvanced, IDC_DISABLE_AGP_VERTICES, "verticesagpCheckBoxContainer" },
	{ CLIENT_CONFIG::PageDisplayAdvanced, IDC_DISABLE_TEXTURE_SHADERS, "pixelshadersCheckBoxContainer" },

	{ CLIENT_CONFIG::PageSound, IDC_SOUND_DRIVER_GROUP, "driverGroupBox" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_AUTO, "autoRadioButtonContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_OPENAL, "openalRadioButtonContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_XAUDIO2, "xaudio2RadioButtonContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_DSOUND, "directsoundRadioButtonContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_FMOD, "fmodRadioButtonContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_PARAMETERS_GROUP, "parametersGroupBox" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_ON, "soundCheckBoxContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_EAX, "eaxCheckBoxContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_FORCESOUNDSOFT, "softwareCheckBoxContainer" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_TEXT_SB, "soundTracksLabel" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_QUALITY, "tracksSlider" },
	{ CLIENT_CONFIG::PageSound, IDC_SOUND_QUALITY_VALUE, "tracksLabel" },

	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_GROUP, "groupBox" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OS_TEXT, "label" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OS, "osLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_CPU_TEXT, "label_3" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_CPU, "cpuLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_PHY_MEM_TEXT, "label_5" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_PHY_MEM, "ramLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_VIDEO_TEXT, "label_7" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_VIDEO, "gfxcardLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_VIDEO_DRIVER_TEXT, "label_9" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_VIDEO_DRIVER, "gfxdriverLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_PRIMARY_TEXT, "primaryAdapterTextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_PRIMARY, "primaryAdapterLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_AUTO_TEXT, "autoDriverTextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_AUTO, "autoDriverLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGL_TEXT, "openglTextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGL, "openglStateLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGL3_TEXT, "opengl3TextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGL3, "opengl3StateLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_DIRECT3D_TEXT, "direct3dTextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_DIRECT3D, "direct3dStateLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGLES3_TEXT, "opengles3TextLabel" },
	{ CLIENT_CONFIG::PageSystemInfo, IDC_SYS_INFO_OPENGLES3, "opengles3StateLabel" },
};
// clang-format on

const size_t s_ControlNameCount = sizeof(s_ControlNames) / sizeof(s_ControlNames[0]);

/// The controls of the page of a 3D driver, which every such page has (s_DriverPage stands for all of them)
const sint s_DriverPage = -2;

// clang-format off
const CControlName s_DriverControlNames[] = {
	{ s_DriverPage, IDC_DRV_GROUP, "groupBox" },
	{ s_DriverPage, IDC_DRV_STATE_TEXT, "stateTextLabel" },
	{ s_DriverPage, IDC_DRV_STATE, "stateLabel" },
	{ s_DriverPage, IDC_DRV_ROW1_TEXT, "row1TextLabel" },
	{ s_DriverPage, IDC_DRV_ROW1, "row1Label" },
	{ s_DriverPage, IDC_DRV_ROW2_TEXT, "row2TextLabel" },
	{ s_DriverPage, IDC_DRV_ROW2, "row2Label" },
	{ s_DriverPage, IDC_DRV_ROW3_TEXT, "row3TextLabel" },
	{ s_DriverPage, IDC_DRV_ROW3, "row3Label" },
	{ s_DriverPage, IDC_DRV_GPU_NOTE, "gpuNoteLabel" },
	{ s_DriverPage, IDC_DRV_REPORT_TEXT, "reportTextLabel" },
	{ s_DriverPage, IDC_DRV_REPORT, "reportBox" },
};
// clang-format on

const size_t s_DriverControlNameCount = sizeof(s_DriverControlNames) / sizeof(s_DriverControlNames[0]);

/// Pixels in the units of the form, to the nearest
int toUnits(int pixels)
{
	return MulDiv(pixels, 96, FormMetrics.getDpi());
}

/// Has the client area of a window draw itself into a picture, with the windows in it. The window is shown, on
/// a desktop that is not: the system has it paint as it does on the screen, the borders of its controls included.
bool grab(CWnd *window, const std::string &fileName, FILE *report)
{
	CRect client;
	window->GetClientRect(&client);

	// The marks of the keyboard (the underlined letters of the shortcuts, the focus rectangle) are shown or not by
	// what the user last did, with the keyboard or with the mouse: the pictures are without them, as those of the
	// Qt tool are
	window->SendMessage(WM_UPDATEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEACCEL | UISF_HIDEFOCUS), 0);

	BITMAPINFO info;
	memset(&info, 0, sizeof(info));
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = client.Width();
	info.bmiHeader.biHeight = -client.Height();
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP section = ::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	bool saved = false;
	if (section && bits)
	{
		HDC dc = ::CreateCompatibleDC(nullptr);
		HGDIOBJ old = ::SelectObject(dc, section);
		BOOL printed = ::PrintWindow(window->GetSafeHwnd(), dc, PW_CLIENTONLY);
		::GdiFlush();
		::SelectObject(dc, old);
		::DeleteDC(dc);

		NLMISC::CBitmap bitmap;
		bitmap.resize(client.Width(), client.Height(), NLMISC::CBitmap::RGBA);
		uint8 *dst = &bitmap.getPixels(0)[0];
		for (int y = 0; y < client.Height(); ++y)
		{
			const uint8 *src = (const uint8 *)bits + (size_t)y * client.Width() * 4;
			for (int x = 0; x < client.Width(); ++x, src += 4, dst += 4)
			{
				dst[0] = src[2];
				dst[1] = src[1];
				dst[2] = src[0];
				dst[3] = 255;
			}
		}

		NLMISC::COFile file;
		if (printed && file.open(fileName))
			saved = bitmap.writePNG(file, 24);
	}
	if (section)
		::DeleteObject(section);

	fprintf(report, "%s\t%dx%d", NLMISC::CFile::getFilename(fileName).c_str(), toUnits(client.Width()), toUnits(client.Height()));
	if (!saved)
		fprintf(report, "\tNOT WRITTEN");
	fprintf(report, "\n");
	return saved;
}

/// One line of the places, as the Qt tool writes it: the place in the units of the form
void reportPlace(FILE *geometry, const std::string &language, const char *page, const char *name, const CRect &cell, bool enabled)
{
	fprintf(geometry, "%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\n", language.c_str(), page, name,
	    (int)cell.left, (int)cell.top, (int)cell.Width(), (int)cell.Height(), enabled ? 1 : 0);
}

/// The place of a control: the cell it was given, or where it is
void reportControl(FILE *geometry, const std::string &language, const char *page, const char *name, CWnd *window, CWnd *dialog, bool enabled)
{
	CRect pixels;
	window->GetWindowRect(&pixels);
	dialog->ScreenToClient(&pixels);
	CRect cell;
	if (!CFormLayout::getCell(window->GetSafeHwnd(), cell))
		cell = CRect(toUnits(pixels.left), toUnits(pixels.top), toUnits(pixels.right), toUnits(pixels.bottom));
	reportPlace(geometry, language, page, name, cell, enabled);
}

CRect unitsOf(const CRect &pixels)
{
	return CRect(toUnits(pixels.left), toUnits(pixels.top), toUnits(pixels.right), toUnits(pixels.bottom));
}

/// The places of the controls of the page that is shown, and of what the dialog has around it
void reportGeometry(CClient_configDlg &dialog, const std::string &language, CLIENT_CONFIG::TPage page, FILE *geometry)
{
	const char *pageName = s_PageNames[page];

	// what the dialog paints, and the place of the page
	reportPlace(geometry, language, pageName, "leftBitmapLabel", unitsOf(dialog.getPictureRect()), true);
	reportPlace(geometry, language, pageName, "topleftIcon", unitsOf(dialog.getIconRect()), true);
	reportPlace(geometry, language, pageName, "categoryLabel", unitsOf(dialog.getTitleRect()), true);
	reportPlace(geometry, language, pageName, "CategoryStackedWidget", unitsOf(dialog.getPageRect()), true);

	const bool driverPage = CLIENT_CONFIG::Pages[page].Driver != CLIENT_CONFIG::Driver3DOther;
	for (size_t i = 0; i < s_ControlNameCount + s_DriverControlNameCount; ++i)
	{
		const CControlName &control = i < s_ControlNameCount ? s_ControlNames[i] : s_DriverControlNames[i - s_ControlNameCount];
		if (control.Page == s_DriverPage ? !driverPage : (control.Page != s_NoPage && control.Page != page))
			continue;
		CWnd *parent = control.Page == s_NoPage ? (CWnd *)&dialog : (CWnd *)dialog.Dialogs[page];
		CWnd *window = parent->GetDlgItem(control.Id);
		if (window == nullptr || !(window->GetStyle() & WS_VISIBLE))
			continue;

		bool enabled = window->IsWindowEnabled() != FALSE;
		if (control.Page != s_NoPage)
			enabled = enabled && dialog.Dialogs[page]->isLabelEnabled(control.Id);
		reportControl(geometry, language, pageName, control.Name, window, &dialog, enabled);
	}

	// the rows of the tree, each under the text key of its page: from its text to the right of the tree
	CRect treeClient;
	dialog.Tree.GetClientRect(&treeClient);
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		HTREEITEM item = dialog.getPageItem((CLIENT_CONFIG::TPage)i);
		if (item == nullptr)
			continue;
		CRect row;
		dialog.Tree.GetItemRect(item, &row, TRUE);
		row.right = treeClient.right;
		dialog.Tree.ClientToScreen(&row);
		dialog.ScreenToClient(&row);
		reportPlace(geometry, language, pageName, CLIENT_CONFIG::Pages[i].TextKey, unitsOf(row), true);
	}
}

BOOL CALLBACK collectFontProc(HWND window, LPARAM lParam)
{
	std::map<std::string, std::vector<std::string> > &fonts = *(std::map<std::string, std::vector<std::string> > *)lParam;
	wchar_t className[64];
	if (!::GetClassNameW(window, className, 64))
		return TRUE;
	std::string kind = NLMISC::wideToUtf8(className);
	// a control without a font has no text (a slider, the icon of the About box)
	HFONT font = (HFONT)::SendMessageW(window, WM_GETFONT, 0, 0);
	if (font == nullptr)
		return TRUE;
	std::vector<std::string> &kinds = fonts[FormMetrics.describeFont(font)];
	if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
		kinds.push_back(kind);
	return TRUE;
}

/// The fonts of the dialog, one line for each font with the kinds of controls that have it: all the texts are meant
/// to be in the message font of the system, the page name in the title bar and the pages at the top of the tree
/// apart
void reportFonts(CClient_configDlg &dialog, FILE *report)
{
	std::map<std::string, std::vector<std::string> > fonts;
	::EnumChildWindows(dialog.GetSafeHwnd(), collectFontProc, (LPARAM)&fonts);
	fonts[FormMetrics.describeFont((HFONT)FormMetrics.getTitleFont().GetSafeHandle())].push_back("page name in the title bar");

	// the tree draws the pages at its top in the bold of its font
	std::string treeFont = FormMetrics.describeFont((HFONT)dialog.Tree.SendMessage(WM_GETFONT));
	fonts[treeFont].push_back("page under another in the tree");
	fonts[treeFont + " bold"].push_back("page at the top of the tree");

	CAboutDlg about;
	if (about.Create(CAboutDlg::IDD, &dialog))
	{
		std::map<std::string, std::vector<std::string> > aboutFonts;
		::EnumChildWindows(about.GetSafeHwnd(), collectFontProc, (LPARAM)&aboutFonts);
		for (std::map<std::string, std::vector<std::string> >::const_iterator it = aboutFonts.begin(); it != aboutFonts.end(); ++it)
		{
			for (size_t i = 0; i < it->second.size(); ++i)
				fonts[it->first].push_back("About box " + it->second[i]);
		}
		about.DestroyWindow();
	}

	fprintf(report, "\nFonts\n");
	for (std::map<std::string, std::vector<std::string> >::const_iterator it = fonts.begin(); it != fonts.end(); ++it)
	{
		std::string kinds;
		for (size_t i = 0; i < it->second.size(); ++i)
			kinds += (i ? ", " : "") + it->second[i];
		fprintf(report, "%s\t%s\n", it->first.c_str(), kinds.c_str());
	}
}

} /* anonymous namespace */

// ***************************************************************************

int renderPages(CClient_configDlg &dialog, const std::string &directory, const std::vector<std::string> &languages)
{
	std::string path = NLMISC::CPath::standardizePath(directory);
	if (!NLMISC::CFile::isDirectory(path) && !NLMISC::CFile::createDirectoryTree(path))
	{
		Localize::error(nullptr, NLMISC::utf8ToWide("Can't make the directory '" + directory + "' for the pictures of the pages"), false);
		return 1;
	}

	FILE *report = NLMISC::nlfopen(path + "render_pages.txt", "w");
	FILE *geometry = NLMISC::nlfopen(path + "render_geometry.txt", "w");
	if (report == nullptr || geometry == nullptr)
	{
		if (report)
			fclose(report);
		if (geometry)
			fclose(geometry);
		Localize::error(nullptr, NLMISC::utf8ToWide("Can't write render_pages.txt and render_geometry.txt in '" + directory + "'"), false);
		return 1;
	}

	// The pictures are those of windows that are not the active one, as the ones of the Qt tool are: another
	// window of the desktop of the rendering is, each time a picture is taken
	CWnd active;
	if (active.CreateEx(0, AfxRegisterWndClass(0), L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr))
		active.ShowWindow(SW_SHOW);
	else
		nlwarning("Can't create a window to be the active one, the pictures are those of the active dialog");

	fprintf(report, "MFC, scale %g\n", (double)FormMetrics.getDpi() / 96.0);
	reportFonts(dialog, report);
	fprintf(report, "\nPictures (the size of the dialog in the units of its form)\n");
	fprintf(geometry, "language\tpage\twidget\tx\ty\twidth\theight\tenabled\n");

	std::vector<std::string> codes = languages;
	if (codes.empty())
		codes.push_back(NLMISC::CI18N::getCurrentLanguageCode());

	bool ok = true;
	std::vector<std::string> reportLines;
	std::vector<std::string> brokenTexts;
	std::vector<std::string> overlaps;
	for (size_t language = 0; language < codes.size(); ++language)
	{
		const std::string &code = codes[language];
		if (!dialog.showLanguage(code))
		{
			fprintf(report, "%s\tNO TEXTS\n", code.c_str());
			ok = false;
			continue;
		}

		for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		{
			CLIENT_CONFIG::TPage page = (CLIENT_CONFIG::TPage)i;
			if (!dialog.hasPage(page))
				continue;
			dialog.showPage(page);
			std::string fileName = NLMISC::toString("%s_%d_%s.png", code.c_str(), i, s_PageNames[i]);
			if (active.GetSafeHwnd() != nullptr)
				active.SetActiveWindow();
			ok = grab(&dialog, path + fileName, report) && ok;
			reportGeometry(dialog, code, page, geometry);

			// The texts are broken into lines by the tool, between words (CFormLayout): one that the system breaks
			// again when it draws it may be broken inside a word
			for (CWnd *control = dialog.Dialogs[page]->GetWindow(GW_CHILD); control != nullptr; control = control->GetWindow(GW_HWNDNEXT))
			{
				if ((control->GetStyle() & WS_VISIBLE) && control->GetDlgCtrlID() != IDC_DRV_REPORT && CFormLayout::isBrokenAgain(control))
					brokenTexts.push_back(NLMISC::toString("%s\t%s\t%d\t%s", code.c_str(), s_PageNames[i], control->GetDlgCtrlID(), NLMISC::wideToUtf8((LPCWSTR)CFormLayout::getText(control)).c_str()));
			}

			// A label that is wider than its cell (a word that does not fit) must not lie over the control beside
			// it: the controls of the page that overlap, but the frames of the groups, which hold the others, and
			// the sliders, which are wider than their cells for their grooves to be where the Qt tool has them
			std::vector<CWnd *> controls;
			for (CWnd *control = dialog.Dialogs[page]->GetWindow(GW_CHILD); control != nullptr; control = control->GetWindow(GW_HWNDNEXT))
			{
				wchar_t className[64];
				className[0] = 0;
				::GetClassNameW(control->GetSafeHwnd(), className, 64);
				const bool group = _wcsicmp(className, L"Button") == 0 && (control->GetStyle() & BS_TYPEMASK) == BS_GROUPBOX;
				const bool slider = _wcsicmp(className, TRACKBAR_CLASSW) == 0;
				if ((control->GetStyle() & WS_VISIBLE) && !group && !slider)
					controls.push_back(control);
			}
			for (size_t a = 0; a < controls.size(); ++a)
			{
				for (size_t b = a + 1; b < controls.size(); ++b)
				{
					CRect first, second, both;
					controls[a]->GetWindowRect(&first);
					controls[b]->GetWindowRect(&second);
					if (both.IntersectRect(&first, &second))
						overlaps.push_back(NLMISC::toString("%s\t%s\t%d\t%d\t%dx%d", code.c_str(), s_PageNames[i], controls[a]->GetDlgCtrlID(), controls[b]->GetDlgCtrlID(), both.Width(), both.Height()));
				}
			}

			// The report of a driver comes broken into lines that fit its box (getDriverReportText): a line the
			// box breaks again is one that does not
			CWnd *reportBox = dialog.Dialogs[page]->GetDlgItem(IDC_DRV_REPORT);
			if (reportBox != nullptr)
			{
				CString text;
				reportBox->GetWindowText(text);
				int textLines = 1;
				for (int c = 0; c < text.GetLength(); ++c)
				{
					if (text[c] == L'\n')
						++textLines;
				}
				int shownLines = (int)reportBox->SendMessage(EM_GETLINECOUNT, 0, 0);
				reportLines.push_back(NLMISC::toString("%s\t%s\t%d\t%d%s", code.c_str(), s_PageNames[i], textLines, shownLines, shownLines != textLines ? "\tBROKEN AGAIN" : ""));
			}
		}

		CAboutDlg about;
		if (about.Create(CAboutDlg::IDD, &dialog))
		{
			about.ShowWindow(SW_SHOWNA);
			if (active.GetSafeHwnd() != nullptr)
				active.SetActiveWindow();
			ok = grab(&about, path + code + "_about.png", report) && ok;
			reportPlace(geometry, code, "about", "aboutIcon", unitsOf(about.getIconRect()), true);
			reportControl(geometry, code, "about", "aboutVersionLabel", about.GetDlgItem(IDC_ABOUT_VERSION), &about, true);
			reportControl(geometry, code, "about", "aboutCopyrightLabel", about.GetDlgItem(IDC_ABOUT_COPYRIGHT), &about, true);
			reportControl(geometry, code, "about", "aboutOkButton", about.GetDlgItem(IDOK), &about, true);
			about.DestroyWindow();
		}
		else
		{
			fprintf(report, "%s_about.png\tNOT WRITTEN\n", code.c_str());
			ok = false;
		}
	}

	fprintf(report, "\nTexts the system breaks again, maybe inside a word (language, page, control, text): %u\n", (uint)brokenTexts.size());
	for (size_t i = 0; i < brokenTexts.size(); ++i)
		fprintf(report, "%s\n", brokenTexts[i].c_str());

	fprintf(report, "\nControls that overlap (language, page, control, control, size of what they share in pixels): %u\n", (uint)overlaps.size());
	for (size_t i = 0; i < overlaps.size(); ++i)
		fprintf(report, "%s\n", overlaps[i].c_str());

	fprintf(report, "\nReports of the drivers (language, page, lines of the text, lines the box shows them on)\n");
	for (size_t i = 0; i < reportLines.size(); ++i)
		fprintf(report, "%s\n", reportLines[i].c_str());

	fclose(report);
	fclose(geometry);
	return ok ? 0 : 1;
}

// ***************************************************************************

#endif // !FINAL_VERSION
