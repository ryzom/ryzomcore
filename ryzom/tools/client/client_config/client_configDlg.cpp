// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

// client_configDlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "client_configDlg.h"
#include "layout.h"
#include "localize.h"

#include "client_config_common/localization.h"

#include <uxtheme.h>

// ***************************************************************************

namespace {

/// The dialog templates of the pages, indexed by TPage
const uint s_PageTemplates[CLIENT_CONFIG::PageCount] = {
	IDD_GENERAL,
	IDD_DISPLAY,
	IDD_DISPLAY_DETAILS,
	IDD_DISPLAY_ADVANCED,
	IDD_SOUND,
	IDD_SYSTEM_INFO,
	IDD_DRIVER_INFO,
	IDD_DRIVER_INFO,
	IDD_DRIVER_INFO,
	IDD_DRIVER_INFO
};

/// The pictures of TPageIcon
const uint s_IconBitmaps[CLIENT_CONFIG::IconCard + 1] = {
	IDB_GENERAL,
	IDB_DISPLAY,
	IDB_DISPLAY_DETAILS,
	IDB_DISPLAY_ADVANCED,
	IDB_SOUND,
	IDB_CARD
};

/// The buttons at the bottom, from the left
const int s_Buttons[] = { IDOK, IDCANCEL, ID_APPLY, ID_DEFAULT, ID_LAUNCH };
const int s_ButtonCount = sizeof(s_Buttons) / sizeof(s_Buttons[0]);

/// What the tree of the system has before the text of a row and the Qt tool does not, in pixels
const int s_TreeTextMargin = 2;

/// The icon of the About box, in the units of the form
const int s_AboutIconSize = 32;

/// Posted when the dialog is created, and so handled once it is shown
const UINT s_ShownMessage = WM_APP + 1;

/// The timer on which the dialog looks whether a probe of a 3D driver is back, and its time in milliseconds
const UINT_PTR s_ProbeTimer = 1;
const UINT s_ProbeInterval = 100;

CRect toPixels(int x, int y, int width, int height)
{
	return CRect(FormMetrics.toPixels(x), FormMetrics.toPixels(y), FormMetrics.toPixels(x + width), FormMetrics.toPixels(y + height));
}

/// Shows a window without activating it. Not with ShowWindow, whose first call in a program may take the way
/// the program was asked to show, and activate.
void showWithoutActivating(void *context)
{
	((CWnd *)context)->SetWindowPos(nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
}

/// Gives a dialog the size of a client area in the units of the form, and puts it in the middle
void setClientSize(CDialog *dialog, int width, int height)
{
	CRect rect(0, 0, FormMetrics.toPixels(width), FormMetrics.toPixels(height));
	::AdjustWindowRectEx(&rect, dialog->GetStyle(), FALSE, dialog->GetExStyle());
	dialog->SetWindowPos(nullptr, 0, 0, rect.Width(), rect.Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	dialog->CenterWindow();
}

} /* anonymous namespace */

// ***************************************************************************
// CAboutDlg dialog used for App About
// ***************************************************************************

CAboutDlg::CAboutDlg(CWnd *pParent)
    : CDialog(CAboutDlg::IDD, pParent)
    , m_Icon(nullptr)
{
	//{{AFX_DATA_INIT(CAboutDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)
	//{{AFX_MSG_MAP(CAboutDlg)
	ON_WM_DESTROY()
	ON_WM_PAINT()
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************

BOOL CAboutDlg::OnInitDialog()
{
	CDialog::OnInitDialog();

	FormMetrics.setFont(this);
	Localize::registerKeys(this);
	Localize::apply(this);
	::SetWindowTextW(m_hWnd, Localize::plainText("uiConfigAboutRyzomConfiguration").c_str());

	// the name of the tool with the version of the build, and its copyright
	::SetDlgItemTextW(m_hWnd, IDC_ABOUT_VERSION, nlUtf8ToWide(CLIENT_CONFIG::getAboutVersionText()));
	::SetDlgItemTextW(m_hWnd, IDC_ABOUT_COPYRIGHT, nlUtf8ToWide(CLIENT_CONFIG::getAboutCopyrightText()));

	// the icon at the size it has on this display
	CRect iconRect = getIconRect();
	m_Icon = (HICON)::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON, iconRect.Width(), iconRect.Height(), LR_DEFAULTCOLOR);

	// The layout of the Qt tool: the icon, the two texts and OK side by side at the top, as far apart as the two
	// texts are from each other. The dialog is as large as they need.
	const int iconSize = s_AboutIconSize;
	const int spacing = 16;
	CFormLayout form(this);
	CWnd *version = GetDlgItem(IDC_ABOUT_VERSION);
	CWnd *copyright = GetDlgItem(IDC_ABOUT_COPYRIGHT);
	CWnd *ok = GetDlgItem(IDOK);
	int textX = FORM::DialogMargin + iconSize + spacing;
	int textWidth = std::max(form.textWidth(version), form.textWidth(copyright));
	int line = form.textHeight(version, textX, textWidth);
	int buttonX = textX + textWidth + spacing;
	int buttonWidth = form.buttonWidth(ok);
	form.place(version, textX, FORM::DialogMargin, textWidth, line);
	form.place(copyright, textX, FORM::DialogMargin + line + spacing, textWidth, line);
	form.place(ok, buttonX, FORM::DialogMargin, buttonWidth, FORM::ButtonHeight);

	int height = std::max(iconSize, std::max(2 * line + spacing, FORM::ButtonHeight));
	setClientSize(this, buttonX + buttonWidth + FORM::DialogMargin, FORM::DialogMargin + height + FORM::DialogMargin);

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CAboutDlg::OnDestroy()
{
	Localize::unregisterKeys(this);
	CFormLayout::forget(this);
	if (m_Icon)
	{
		::DestroyIcon(m_Icon);
		m_Icon = nullptr;
	}
	CDialog::OnDestroy();
}

// ***************************************************************************

void CAboutDlg::OnPaint()
{
	CPaintDC dc(this); // device context for painting
	if (m_Icon)
	{
		CRect rect = getIconRect();
		::DrawIconEx(dc.GetSafeHdc(), rect.left, rect.top, m_Icon, rect.Width(), rect.Height(), 0, nullptr, DI_NORMAL);
	}
}

// ***************************************************************************

CRect CAboutDlg::getIconRect() const
{
	return toPixels(FORM::DialogMargin, FORM::DialogMargin, s_AboutIconSize, s_AboutIconSize);
}

// ***************************************************************************
// CClient_configDlg dialog
// ***************************************************************************

CClient_configDlg::CClient_configDlg(CWnd *pParent /*=nullptr*/)
    : CDialog(CClient_configDlg::IDD, pParent)
    , OpenGLInformationDlg(CLIENT_CONFIG::Driver3DOpenGL)
    , OpenGL3InformationDlg(CLIENT_CONFIG::Driver3DOpenGL3)
    , Direct3DInformationDlg(CLIENT_CONFIG::Driver3DDirect3D)
    , OpenGLES3InformationDlg(CLIENT_CONFIG::Driver3DOpenGLES3)
    , m_Modified(false)
    , m_CurrentPage(CLIENT_CONFIG::PageGeneral)
    , m_SplashScreen(nullptr)
{
	//{{AFX_DATA_INIT(CClient_configDlg)
	// NOTE: the ClassWizard will add member initialization here
	//}}AFX_DATA_INIT
	// Note that LoadIcon does not require a subsequent DestroyIcon in Win32
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
	// the small one of the title bar, which the system would make from the large one otherwise
	m_hSmallIcon = (HICON)::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON,
	    ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR | LR_SHARED);

	// Init dialog pointers
	Dialogs[CLIENT_CONFIG::PageGeneral] = &GeneralDlg;
	Dialogs[CLIENT_CONFIG::PageDisplay] = &DisplayDlg;
	Dialogs[CLIENT_CONFIG::PageDisplayDetails] = &DisplayDetailsDlg;
	Dialogs[CLIENT_CONFIG::PageDisplayAdvanced] = &DisplayAdvancedDlg;
	Dialogs[CLIENT_CONFIG::PageSound] = &SoundDlg;
	Dialogs[CLIENT_CONFIG::PageSystemInfo] = &SystemInformationDlg;
	Dialogs[CLIENT_CONFIG::PageOpenGLInfo] = &OpenGLInformationDlg;
	Dialogs[CLIENT_CONFIG::PageOpenGL3Info] = &OpenGL3InformationDlg;
	Dialogs[CLIENT_CONFIG::PageDirect3DInfo] = &Direct3DInformationDlg;
	Dialogs[CLIENT_CONFIG::PageOpenGLES3Info] = &OpenGLES3InformationDlg;

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		m_Items[i] = nullptr;
}

// ***************************************************************************

CClient_configDlg::~CClient_configDlg()
{
	if (m_Picture.Bitmap)
		::DeleteObject(m_Picture.Bitmap);
	if (m_TitleBar.Bitmap)
		::DeleteObject(m_TitleBar.Bitmap);
	for (int i = 0; i <= CLIENT_CONFIG::IconCard; ++i)
	{
		if (m_Icons[i].Bitmap)
			::DeleteObject(m_Icons[i].Bitmap);
	}
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CClient_configDlg, CDialog)
	//{{AFX_MSG_MAP(CClient_configDlg)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_MESSAGE(WM_PRINTCLIENT, OnPrintClient)
	ON_MESSAGE(s_ShownMessage, OnShown)
	ON_WM_TIMER()
	ON_WM_QUERYDRAGICON()
	ON_WM_DESTROY()
	ON_BN_CLICKED(ID_APPLY, OnApply)
	ON_BN_CLICKED(ID_DEFAULT, OnDefault)
	ON_BN_CLICKED(ID_LAUNCH, OnLaunch)
	ON_NOTIFY(TVN_SELCHANGED, IDC_TREE1, OnSelchangedTree)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CClient_configDlg message handlers
// ***************************************************************************

BOOL CClient_configDlg::OnInitDialog()
{
	CDialog::OnInitDialog();

	// Add "About..." menu item to system menu.

	// IDM_ABOUTBOX must be in the system command range.
	ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
	ASSERT(IDM_ABOUTBOX < 0xF000);

	CMenu *pSysMenu = GetSystemMenu(FALSE);
	if (pSysMenu != nullptr)
	{
		pSysMenu->AppendMenu(MF_SEPARATOR);
		pSysMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, L"");
	}

	// Set the icon for this dialog.  The framework does this automatically
	//  when the application's main window is not a dialog
	SetIcon(m_hIcon, TRUE); // Set big icon
	SetIcon(m_hSmallIcon ? m_hSmallIcon : m_hIcon, FALSE); // Set small icon

	// The dialog has the size of the form of the Qt tool in every language, and the user can't change it: the
	// texts wrap in their places
	FormMetrics.setFont(this);
	Localize::registerKeys(this);
	setClientSize(this, FORM::DialogWidth, FORM::DialogHeight);

	// Create bitmaps
	loadPicture(m_Picture, IDB_LEFT_0);
	loadPicture(m_TitleBar, IDB_TOP_RIGHT);
	for (int i = 0; i <= CLIENT_CONFIG::IconCard; ++i)
		loadPicture(m_Icons[i], s_IconBitmaps[i]);

	// The tree, in the look of the lists of the system
	nlverify(Tree.SubclassDlgItem(IDC_TREE1, this));
	::SetWindowTheme(Tree.GetSafeHwnd(), L"Explorer", nullptr);
	Tree.SendMessage(TVM_SETITEMHEIGHT, FormMetrics.toPixels(FORM::TreeRowHeight), 0);
	// the tree of the system has some pixels of its own before the text of a row
	Tree.SendMessage(TVM_SETINDENT, FormMetrics.toPixels(FORM::TreeIndent) - s_TreeTextMargin, 0);
	CFormLayout form(this);
	form.place(&Tree, FORM::TreeX, FORM::TreeY, FORM::TreeWidth, FORM::TreeHeight);

	// Create dialog. The pages come after the tree and before the buttons in the order of the Tab key.
	CRect pageRect = getPageRect();
	for (int i = CLIENT_CONFIG::PageCount - 1; i >= 0; --i)
	{
		nlverify(Dialogs[i]->Create(s_PageTemplates[i], this));
		Dialogs[i]->SetWindowPos(&Tree, pageRect.left, pageRect.top, pageRect.Width(), pageRect.Height(), SWP_NOACTIVATE);
	}

	// Build the tree: the pages at the top in bold, all of them open. A 3D driver that is not installed has no page.
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		const CLIENT_CONFIG::CPageDesc &page = CLIENT_CONFIG::Pages[i];
		if (!hasPage(page.Id))
			continue;
		HTREEITEM parent = page.Parent == CLIENT_CONFIG::PageNone ? TVI_ROOT : m_Items[page.Parent];
		m_Items[i] = Tree.InsertItem(L"", parent);
		Tree.SetItemData(m_Items[i], (DWORD_PTR)i);
		if (page.Parent == CLIENT_CONFIG::PageNone)
			Tree.SetItemState(m_Items[i], TVIS_BOLD, TVIS_BOLD);
	}
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		if (m_Items[i] != nullptr && Tree.ItemHasChildren(m_Items[i]))
			Tree.Expand(m_Items[i], TVE_EXPAND);
	}

	// the game is started by Steam in a build for Steam
	if (!CLIENT_CONFIG::canLaunchClient())
		GetDlgItem(ID_LAUNCH)->ShowWindow(SW_HIDE);

	// Get from the config file
	reloadPages();

	// Localize the windows
	retranslate();

	Tree.SelectItem(m_Items[CLIENT_CONFIG::PageGeneral]);
	setPage(CLIENT_CONFIG::PageGeneral);

	setModified(false);

	// the probes of the 3D drivers run in the background: the pages show what they find as it comes
	if (!theApp.getSystem().Probes.isIdle())
		SetTimer(s_ProbeTimer, s_ProbeInterval, nullptr);

	// The dialog is shown once it is made (OnShown), unless its pages are only rendered into pictures
	if (!Localize::isHeadless())
		PostMessage(s_ShownMessage);

	return FALSE; // return TRUE  unless you set the focus to a control
}

// ***************************************************************************

void CClient_configDlg::OnDestroy()
{
	KillTimer(s_ProbeTimer);

	Localize::unregisterKeys(this);
	CFormLayout::forget(this);
	CDialog::OnDestroy();
}

// ***************************************************************************

LRESULT CClient_configDlg::OnShown(WPARAM /* wParam */, LPARAM /* lParam */)
{
	// The dialog is shown first; then the splash screen goes, and the tool tells what it has to, as the Qt tool does
	const CLIENT_CONFIG::CStartup &startup = theApp.getSystem().Startup;
	if (startup.HasDesktop)
	{
		// on the virtual desktop it was asked for, without being activated
		std::string error;
		if (!CLIENT_CONFIG::showWindowOnDesktop(startup, m_hWnd, showWithoutActivating, this, error))
		{
			Localize::error(nullptr, NLMISC::utf8ToWide(error), false);
			EndDialog(IDABORT);
			return 0;
		}
	}
	else
	{
		ShowWindow(SW_SHOW);
		Tree.SetFocus();
	}
	// the dialog and its controls are painted before the splash screen goes
	RedrawWindow(nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);

	if (m_SplashScreen != nullptr && m_SplashScreen->GetSafeHwnd() != nullptr)
		m_SplashScreen->DestroyWindow();
	m_SplashScreen = nullptr;

	reportConfigProblems();
	return 0;
}

// ***************************************************************************

void CClient_configDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent != s_ProbeTimer)
	{
		CDialog::OnTimer(nIDEvent);
		return;
	}

	CLIENT_CONFIG::CDriverProbes &probes = theApp.getSystem().Probes;
	if (probes.update())
	{
		// the video modes of the driver that is selected, and the sound drivers whose library does not load
		DisplayDlg.updateVideoModes();
		Dialogs[CLIENT_CONFIG::PageSound]->retranslate();

		// the information pages show what they have each time their texts are set, and are laid out for it
		for (int i = CLIENT_CONFIG::PageSystemInfo; i < CLIENT_CONFIG::PageCount; ++i)
			Dialogs[i]->retranslate();
	}
	if (probes.isIdle())
		KillTimer(s_ProbeTimer);
}

void CClient_configDlg::reportConfigProblems()
{
	CLIENT_CONFIG::CCfgFile &config = theApp.getSystem().Config;
	std::vector<std::string> missing = config.takeMissingVariables();
	if (!missing.empty())
		Localize::error(this, NLMISC::utf8ToWide(CLIENT_CONFIG::getMissingVariablesText(config, missing)));
}

// ***************************************************************************

bool CClient_configDlg::hasPage(CLIENT_CONFIG::TPage page) const
{
	CLIENT_CONFIG::TDriver3D driver = CLIENT_CONFIG::Pages[page].Driver;
	return driver == CLIENT_CONFIG::Driver3DOther || theApp.getSystem().Hardware.isDriver3DInstalled(driver);
}

// ***************************************************************************

void CClient_configDlg::showPage(CLIENT_CONFIG::TPage page)
{
	if (m_Items[page] != nullptr)
		Tree.SelectItem(m_Items[page]);
}

// ***************************************************************************

bool CClient_configDlg::showLanguage(const std::string &languageCode)
{
	if (!loadLanguage(languageCode))
		return false;

	// the language list of the general page shows it
	CLIENT_CONFIG::CSettings settings;
	GeneralDlg.save(settings);
	settings.LanguageCode = languageCode;
	GeneralDlg.load(settings);
	return true;
}

// ***************************************************************************

void CClient_configDlg::onLanguageSelected(const std::string &languageCode)
{
	// The tool is in the language of the game at once
	loadLanguage(languageCode);
}

// ***************************************************************************

bool CClient_configDlg::loadLanguage(const std::string &languageCode)
{
	std::string error;
	if (!CLIENT_CONFIG::loadLanguage(theApp.getSystem().Config, languageCode, error))
	{
		Localize::error(this, NLMISC::utf8ToWide(error));
		return false;
	}
	retranslate();
	return true;
}

// ***************************************************************************

void CClient_configDlg::retranslate()
{
	// the texts of the dialog templates, of the dialog and of its pages
	Localize::apply(this);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
	{
		if (m_Items[i] != nullptr)
			Tree.SetItemText(m_Items[i], Localize::plainText(CLIENT_CONFIG::Pages[i].TextKey).c_str());
	}

	// the texts the pages set themselves, and the places of their controls
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		Dialogs[i]->retranslate();
	layoutButtons();

	setModified(m_Modified);

	// The menu
	CMenu *pSysMenu = GetSystemMenu(FALSE);
	if (pSysMenu)
		::ModifyMenuW(pSysMenu->GetSafeHmenu(), IDM_ABOUTBOX, MF_BYCOMMAND | MF_STRING, IDM_ABOUTBOX, Localize::text("uiConfigMenuAbout").c_str());

	// the name of the page in the title bar
	CRect titleRect = getTitleRect();
	InvalidateRect(&titleRect);
}

// ***************************************************************************

void CClient_configDlg::layoutButtons()
{
	// From the right: each as wide as its text, and no narrower than the others
	CFormLayout form(this);
	int x = FORM::DialogWidth - FORM::DialogMargin;
	for (int i = s_ButtonCount - 1; i >= 0; --i)
	{
		CWnd *button = GetDlgItem(s_Buttons[i]);
		if (!(button->GetStyle() & WS_VISIBLE))
			continue;
		int width = form.buttonWidth(button);
		x -= width;
		form.place(button, x, FORM::ButtonY, width, FORM::ButtonHeight);
		x -= FORM::Spacing;
	}
}

// ***************************************************************************

void CClient_configDlg::setModified(bool modified)
{
	m_Modified = modified;

	// a button that is disabled does not keep the keyboard
	CWnd *apply = GetDlgItem(ID_APPLY);
	if (!modified && GetFocus() == apply)
		GotoDlgCtrl(GetDlgItem(IDOK));
	apply->EnableWindow(modified);

	// Set the title
	std::wstring title = Localize::plainText("uiConfigTitle") + (modified ? L" *" : L"");
	CString current;
	GetWindowText(current);
	if (title != (LPCWSTR)current)
		::SetWindowTextW(m_hWnd, title.c_str());
}

// ***************************************************************************

void CClient_configDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == IDM_ABOUTBOX)
	{
		CAboutDlg dlgAbout(this);
		dlgAbout.DoModal();
	}
	else
	{
		CDialog::OnSysCommand(nID, lParam);
	}
}

// ***************************************************************************

CRect CClient_configDlg::getPictureRect() const
{
	return toPixels(FORM::PictureX, FORM::PictureY, FORM::PictureWidth, FORM::PictureHeight);
}

// ***************************************************************************

CRect CClient_configDlg::getIconRect() const
{
	return toPixels(FORM::IconX, FORM::IconY, FORM::IconSize, FORM::IconSize);
}

// ***************************************************************************

CRect CClient_configDlg::getTitleRect() const
{
	return toPixels(FORM::TitleX, FORM::TitleY, FORM::TitleWidth, FORM::TitleHeight);
}

// ***************************************************************************

CRect CClient_configDlg::getPageRect() const
{
	return toPixels(FORM::PageX, FORM::PageY, FORM::PageWidth, FORM::PageHeight);
}

// ***************************************************************************

void CClient_configDlg::loadPicture(CPicture &picture, uint resourceId)
{
	// as a section, whose pixels can be reached: a picture of 32 bits has an alpha channel
	picture.Bitmap = (HBITMAP)::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(resourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
	DIBSECTION section;
	if (picture.Bitmap == nullptr || ::GetObjectW(picture.Bitmap, sizeof(section), &section) != sizeof(section))
	{
		nlwarning("Can't load the picture %u of the resources (%s)", resourceId, NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return;
	}
	picture.Width = section.dsBm.bmWidth;
	picture.Height = section.dsBm.bmHeight;
	picture.Alpha = section.dsBm.bmBitsPixel == 32;
	if (picture.Alpha)
	{
		// the colours times the alpha, as the system blends them
		uint8 *pixel = (uint8 *)section.dsBm.bmBits;
		for (int i = 0; i < picture.Width * picture.Height; ++i, pixel += 4)
		{
			pixel[0] = (uint8)((pixel[0] * pixel[3] + 127) / 255);
			pixel[1] = (uint8)((pixel[1] * pixel[3] + 127) / 255);
			pixel[2] = (uint8)((pixel[2] * pixel[3] + 127) / 255);
		}
	}
}

// ***************************************************************************

void CClient_configDlg::drawPicture(CDC &dc, const CPicture &picture, const CRect &rect)
{
	if (picture.Bitmap == nullptr)
		return;

	CDC memory;
	memory.CreateCompatibleDC(&dc);
	HGDIOBJ old = ::SelectObject(memory.GetSafeHdc(), picture.Bitmap);
	int oldMode = dc.SetStretchBltMode(COLORONCOLOR);
	if (picture.Alpha)
	{
		BLENDFUNCTION blend;
		blend.BlendOp = AC_SRC_OVER;
		blend.BlendFlags = 0;
		blend.SourceConstantAlpha = 255;
		blend.AlphaFormat = AC_SRC_ALPHA;
		::AlphaBlend(dc.GetSafeHdc(), rect.left, rect.top, rect.Width(), rect.Height(), memory.GetSafeHdc(), 0, 0, picture.Width, picture.Height, blend);
	}
	else
	{
		dc.StretchBlt(rect.left, rect.top, rect.Width(), rect.Height(), &memory, 0, 0, picture.Width, picture.Height, SRCCOPY);
	}
	dc.SetStretchBltMode(oldMode);
	::SelectObject(memory.GetSafeHdc(), old);
}

// ***************************************************************************

void CClient_configDlg::paintForm(CDC &dc)
{
	drawPicture(dc, m_Picture, getPictureRect());
	drawPicture(dc, m_Icons[CLIENT_CONFIG::Pages[m_CurrentPage].Icon], getIconRect());

	// The bar with the name of the page: in the font of the dialog at 12 points, upright
	CRect titleRect = getTitleRect();
	drawPicture(dc, m_TitleBar, titleRect);
	std::wstring title = Localize::plainText(CLIENT_CONFIG::Pages[m_CurrentPage].TextKey);
	int oldMode = dc.SetBkMode(TRANSPARENT);
	COLORREF oldColor = dc.SetTextColor(::GetSysColor(COLOR_WINDOWTEXT));
	HGDIOBJ oldFont = ::SelectObject(dc.GetSafeHdc(), FormMetrics.getTitleFont().GetSafeHandle());
	::DrawTextW(dc.GetSafeHdc(), title.c_str(), (int)title.size(), &titleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	::SelectObject(dc.GetSafeHdc(), oldFont);
	dc.SetTextColor(oldColor);
	dc.SetBkMode(oldMode);
}

// ***************************************************************************

void CClient_configDlg::OnPaint()
{
	CPaintDC dc(this); // device context for painting
	paintForm(dc);
}

// ***************************************************************************

LRESULT CClient_configDlg::OnPrintClient(WPARAM wParam, LPARAM /* lParam */)
{
	CDC *dc = CDC::FromHandle((HDC)wParam);
	if (dc != nullptr)
		paintForm(*dc);
	return 0;
}

// ***************************************************************************

HCURSOR CClient_configDlg::OnQueryDragIcon()
{
	return (HCURSOR)m_hIcon;
}

// ***************************************************************************

void CClient_configDlg::setPage(CLIENT_CONFIG::TPage page)
{
	m_CurrentPage = page;

	// Show the dialog, hide all the others
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		Dialogs[i]->ShowWindow(i == page ? SW_SHOWNA : SW_HIDE);

	// the picture and the name of the page
	CRect iconRect = getIconRect();
	InvalidateRect(&iconRect);
	CRect titleRect = getTitleRect();
	InvalidateRect(&titleRect);
}

// ***************************************************************************

void CClient_configDlg::OnSelchangedTree(NMHDR * /* pNMHDR */, LRESULT *pResult)
{
	// Get the selection
	HTREEITEM item = Tree.GetSelectedItem();
	if (item)
	{
		// Get the page
		sint page = (sint)Tree.GetItemData(item);
		if (page >= 0 && page < CLIENT_CONFIG::PageCount)
			setPage((CLIENT_CONFIG::TPage)page);
	}
	*pResult = 0;
}

// ***************************************************************************

bool CClient_configDlg::saveChanges()
{
	CSystem &system = theApp.getSystem();

	// First the pages put their changes into the settings, which go into the cached config file
	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		Dialogs[i]->save(m_Settings);
	CLIENT_CONFIG::writeSettings(m_Settings, system.Config);

	// Then the cache is written to the disk
	std::string error;
	if (!system.Config.save(error))
	{
		Localize::error(this, Localize::text("uiConfigErrorWritingTheFile") + L" " + NLMISC::utf8ToWide(error));
		return false;
	}

	setModified(false);
	reportConfigProblems();
	return true;
}

// ***************************************************************************

void CClient_configDlg::reloadPages()
{
	CSystem &system = theApp.getSystem();
	CLIENT_CONFIG::readSettings(system.Config, system.Hardware, m_Settings);

	for (int i = 0; i < CLIENT_CONFIG::PageCount; ++i)
		Dialogs[i]->load(m_Settings);
}

// ***************************************************************************

bool CClient_configDlg::isOKToQuit()
{
	if (!m_Modified)
		return true;

	// Quit without saving ?
	return Localize::question(this, Localize::text("uiConfigQuitWithoutSaving"));
}

// ***************************************************************************

void CClient_configDlg::OnApply()
{
	saveChanges();
}

// ***************************************************************************

void CClient_configDlg::OnCancel()
{
	// Cancel, Escape and the close button: asks before unsaved changes are lost
	if (isOKToQuit())
		CDialog::OnCancel();
}

// ***************************************************************************

void CClient_configDlg::OnOK()
{
	if (m_Modified && !saveChanges())
		return;

	CDialog::OnOK();
}

// ***************************************************************************

void CClient_configDlg::OnDefault()
{
	if (!Localize::question(this, Localize::text("uiConfigRestaureDefault")))
		return;

	// The configuration goes back to the default one, and is not saved yet
	theApp.getSystem().Config.revertToDefault();
	reloadPages();
	showLanguage(m_Settings.LanguageCode);
	setModified(true);
	reportConfigProblems();
}

// ***************************************************************************

void CClient_configDlg::OnLaunch()
{
	if (m_Modified && !saveChanges())
		return;

	// launch ryzom
	const CLIENT_CONFIG::CStartup &startup = theApp.getSystem().Startup;
	if (!CLIENT_CONFIG::launchClient(startup))
	{
		Localize::error(this, Localize::text("uiConfigCantLaunch") + L"\n" + NLMISC::utf8ToWide(CLIENT_CONFIG::getClientFileName(startup)));
		return;
	}

	CDialog::OnOK();
}

// ***************************************************************************
