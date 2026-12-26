#include "MainWindow.h"

#include <algorithm>
#include <chrono>
using std::min;
using std::max;
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <richedit.h>
#include <gdiplus.h>

using namespace Gdiplus;

namespace {

enum ControlId {
    IDC_BTN_OPEN = 1001,
    IDC_BTN_SAVE,
    IDC_BTN_ENCODING,
    IDC_BTN_UNDO,
    IDC_BTN_STATS,
    IDC_BTN_TOOLS,
    IDC_BTN_PASTE,
    IDC_BTN_COPY_ALL,
    IDC_BTN_CLEAR,
    IDC_EDITOR,
    IDC_TAB_CONVERT,
    IDC_TAB_FIND,

    IDC_BTN_T2S,
    IDC_BTN_S2T,
    IDC_BTN_IMPORT_CSR,
    IDC_CHK_QUOTES,
    IDC_LBL_DICT,
    IDC_BTN_REFLOW,
    IDC_BTN_DEL_EMPTY,
    IDC_BTN_MERGE_EMPTY,
    IDC_BTN_TRIM_BOTH,
    IDC_BTN_TRIM_START,
    IDC_BTN_TRIM_END,
    IDC_BTN_STRIP_CTRL,
    IDC_BTN_STRIP_HTML,
    IDC_BTN_TO_LF,
    IDC_BTN_TO_CRLF,
    IDC_BTN_FULL_TO_HALF,
    IDC_BTN_HALF_TO_FULL,
    IDC_BTN_EN2CN,
    IDC_BTN_CN2EN,
    IDC_BTN_UPPER,
    IDC_BTN_LOWER,
    IDC_BTN_DEDUP,
    IDC_BTN_SORT_ASC,
    IDC_BTN_SORT_DESC,
    IDC_BTN_SORT_LEN,
    IDC_BTN_REVERSE,
    IDC_BTN_CLEAN_TABLE,

    IDC_TXT_FIND,
    IDC_TXT_REPLACE,
    IDC_CHK_REGEX,
    IDC_CHK_IGNORE_CASE,
    IDC_LBL_MATCH,
    IDC_BTN_FIND_NEXT,
    IDC_BTN_REPLACE_ALL,
    IDC_BTN_KEEP_LINES,
    IDC_BTN_DEL_LINES,

    IDM_MERGE_FILES = 2001,
    IDM_SPLIT_FILE = 2002,
    IDM_ENC_BASE = 2100
};

void addRoundRectPath(GraphicsPath &path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void drawRoundCard(Graphics &g, const RECT &rc, REAL radius, Color fill, Color border, REAL borderW = 1.0f) {
    if (rc.right <= rc.left + 2 || rc.bottom <= rc.top + 2) return;
    REAL inset = (borderW > 1.0f) ? 1.25f : 1.0f;
    REAL x = (REAL)rc.left + inset;
    REAL y = (REAL)rc.top + inset;
    REAL w = (REAL)(rc.right - rc.left) - inset * 2.0f;
    REAL h = (REAL)(rc.bottom - rc.top) - inset * 2.0f;
    GraphicsPath path;
    addRoundRectPath(path, x, y, w, h, radius);
    SolidBrush br(fill);
    Pen pen(border, borderW);
    g.FillPath(&br, &path);
    g.DrawPath(&pen, &path);
}

void copyTextToClipboard(HWND hwnd, const std::wstring &text) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void *dst = GlobalLock(hMem);
        if (dst) {
            memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        }
    }
    CloseClipboard();
}

std::wstring getClipboardText(HWND hwnd) {
    std::wstring res;
    if (!OpenClipboard(hwnd)) return res;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(hData));
        if (p) {
            res = p;
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return res;
}

} // namespace

MainWindow::~MainWindow() {
    destroyFonts();
    if (m_brWhite) DeleteObject(m_brWhite);
    if (m_brCanvas) DeleteObject(m_brCanvas);
    if (m_brMintCard) DeleteObject(m_brMintCard);
    if (m_brBlueBox) DeleteObject(m_brBlueBox);
    if (m_brIndigoCard) DeleteObject(m_brIndigoCard);
    if (m_hRichEdit) FreeLibrary(m_hRichEdit);
}

void MainWindow::initFonts() {
    destroyFonts();
    auto mk = [&](int pt, int weight) {
        return CreateFontW(-MulDiv(pt, m_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    };
    m_fontUi = mk(10, FW_NORMAL);
    m_fontUiBold = mk(10, FW_SEMIBOLD);
    m_fontSmall = mk(9, FW_NORMAL);
    m_fontSmallBold = mk(9, FW_SEMIBOLD);
    m_fontEditor = mk(11, FW_NORMAL);
}

void MainWindow::destroyFonts() {
    auto del = [](HFONT &f) { if (f) { DeleteObject(f); f = nullptr; } };
    del(m_fontUi);
    del(m_fontUiBold);
    del(m_fontSmall);
    del(m_fontSmallBold);
    del(m_fontEditor);
}

bool MainWindow::create(HINSTANCE hInst, int nCmdShow) {
    m_hInst = hInst;
    m_dict = tp::createEmptyCustomDictionary();
    m_hRichEdit = LoadLibraryW(L"Msftedit.dll");

    m_brWhite = CreateSolidBrush(RGB(255, 255, 255));
    m_brCanvas = CreateSolidBrush(RGB(241, 245, 249));
    m_brMintCard = CreateSolidBrush(RGB(240, 253, 250));
    m_brBlueBox = CreateSolidBrush(RGB(239, 246, 255));
    m_brIndigoCard = CreateSolidBrush(RGB(238, 242, 255));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 16, 16, 0));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"TextProStudioMainWnd";
    RegisterClassExW(&wc);

    HDC hdc = GetDC(nullptr);
    m_dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int waW = wa.right - wa.left;
    int waH = wa.bottom - wa.top;
    int initW = std::min(s(1240), waW - s(40));
    int initH = std::min(s(790), waH - s(40));
    int posX = wa.left + (waW - initW) / 2;
    int posY = wa.top + (waH - initH) / 2;

    m_hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"TextPro Studio v1.07",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        posX, posY, initW, initH,
        nullptr, nullptr, hInst, this);
    if (!m_hwnd) return false;

    DragAcceptFiles(m_hwnd, TRUE);
    ShowWindow(m_hwnd, nCmdShow);
    UpdateWindow(m_hwnd);
    return true;
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow *self = nullptr;
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        self = static_cast<MainWindow *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<MainWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK MainWindow::BtnSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    auto *self = reinterpret_cast<MainWindow *>(ref);
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_MOUSEMOVE) {
        if (self->m_hoverBtn != hwnd) {
            HWND prev = self->m_hoverBtn;
            self->m_hoverBtn = hwnd;
            if (prev) InvalidateRect(prev, nullptr, FALSE);
            InvalidateRect(hwnd, nullptr, FALSE);
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (self->m_hoverBtn == hwnd) {
            self->m_hoverBtn = nullptr;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK MainWindow::EditDblClickProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    auto *self = reinterpret_cast<MainWindow *>(ref);
    if (hwnd == self->m_editor) {
        if (msg == WM_PASTE || msg == EM_PASTESPECIAL) {
            self->onEditorPaste();
            return 0;
        }
        if (msg == WM_KEYDOWN) {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if ((ctrl && !alt && wp == 'V') || (shift && !ctrl && !alt && wp == VK_INSERT)) {
                self->onEditorPaste();
                return 0;
            }
            if (ctrl && !alt && !shift && wp == 'Z') {
                self->onUndo();
                return 0;
            }
            if (self->m_largeMode && ctrl && !alt && wp == 'C') {
                DWORD s0 = 0, s1 = 0;
                SendMessageW(hwnd, EM_GETSEL, (WPARAM)&s0, (LPARAM)&s1);
                GETTEXTLENGTHEX gtl{ GTL_NUMCHARS, 1200 };
                LRESULT rlen = SendMessageW(hwnd, EM_GETTEXTLENGTHEX, (WPARAM)&gtl, 0);
                if (s0 == 0 && (LRESULT)s1 >= rlen && rlen > 0) {
                    copyTextToClipboard(self->m_hwnd, self->m_largeDoc);
                    self->m_statusLeft = L"已复制全部全量文本到剪贴板";
                    InvalidateRect(self->m_hwnd, &self->m_rcStatus, FALSE);
                    return 0;
                }
            }
        }
        if (msg == WM_CHAR) {
            // Swallow Ctrl+V (0x16) and Ctrl+Z (0x1A) so RichEdit never runs its internal O(N^2) paste/undo
            if (wp == 0x16 || wp == 0x1A) return 0;
        }
        if (msg == WM_COPY && self->m_largeMode) {
            DWORD s0 = 0, s1 = 0;
            SendMessageW(hwnd, EM_GETSEL, (WPARAM)&s0, (LPARAM)&s1);
            GETTEXTLENGTHEX gtl{ GTL_NUMCHARS, 1200 };
            LRESULT rlen = SendMessageW(hwnd, EM_GETTEXTLENGTHEX, (WPARAM)&gtl, 0);
            if (s0 == 0 && (LRESULT)s1 >= rlen && rlen > 0) {
                copyTextToClipboard(self->m_hwnd, self->m_largeDoc);
                self->m_statusLeft = L"已复制全部全量文本到剪贴板";
                InvalidateRect(self->m_hwnd, &self->m_rcStatus, FALSE);
                return 0;
            }
        }
    }
    if (msg == WM_LBUTTONDBLCLK) {
        std::wstring clip = getClipboardText(self->m_hwnd);
        if (!clip.empty()) {
            if (hwnd == self->m_editor) {
                if (self->m_largeMode) self->pushUndoSnapshot(std::move(self->m_largeDoc));
                else self->pushUndoSnapshot();
                self->setEditorText(std::move(clip));
                self->m_statusLeft = L"已双击读取剪贴板文本";
                InvalidateRect(self->m_hwnd, &self->m_rcStatus, FALSE);
            } else {
                SetWindowTextW(hwnd, clip.c_str());
                if (hwnd == self->m_txtFind) self->updateMatchCount();
            }
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

HWND MainWindow::addButton(int id, const wchar_t *text, bool primary) {
    HWND h = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                             0, 0, 80, 32, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)id), m_hInst, nullptr);
    m_btnPrimary[id] = primary;
    SetWindowSubclass(h, BtnSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
    return h;
}

void MainWindow::createControls() {
    initFonts();

    // Header buttons (uniform height & owner-drawn rounded style)
    m_btnOpen = addButton(IDC_BTN_OPEN, L"打开文件");
    m_btnSave = addButton(IDC_BTN_SAVE, L"另存导出", true);
    m_btnEncoding = addButton(IDC_BTN_ENCODING, L"编码: UTF-8 ▾");

    m_btnUndo = addButton(IDC_BTN_UNDO, L"↺ 撤销");
    EnableWindow(m_btnUndo, FALSE);
    m_btnStats = addButton(IDC_BTN_STATS, L"统计");
    m_btnTools = addButton(IDC_BTN_TOOLS, L"合并/拆分 ▾");

    // Left quick buttons
    m_btnPaste = addButton(IDC_BTN_PASTE, L"粘贴覆盖");
    m_btnCopyAll = addButton(IDC_BTN_COPY_ALL, L"复制全部");
    m_btnClear = addButton(IDC_BTN_CLEAR, L"清空文本");

    // Native RichEdit50W editor (fallback to EDIT if Msftedit unavailable)
    const wchar_t *editCls = m_hRichEdit ? MSFTEDIT_CLASS : L"EDIT";
    m_editor = CreateWindowExW(0, editCls, L"",
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                               0, 0, 400, 400, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_EDITOR), m_hInst, nullptr);
    if (m_hRichEdit) {
        RevokeDragDrop(m_editor);
        SendMessageW(m_editor, EM_SETTEXTMODE, TM_PLAINTEXT | TM_SINGLELEVELUNDO, 0);
        SendMessageW(m_editor, EM_SETUNDOLIMIT, 0, 0);
        SendMessageW(m_editor, EM_SETBKGNDCOLOR, 0, RGB(255, 255, 255));
    }
    SendMessageW(m_editor, WM_SETFONT, (WPARAM)m_fontEditor, TRUE);
    SendMessageW(m_editor, EM_EXLIMITTEXT, 0, 64 * 1024 * 1024);
    SendMessageW(m_editor, EM_SETEVENTMASK, 0, ENM_CHANGE);
    SetWindowSubclass(m_editor, EditDblClickProc, 2, reinterpret_cast<DWORD_PTR>(this));

    // Sidebar tab switcher buttons
    m_btnTabConvert = addButton(IDC_TAB_CONVERT, L"转换与排版");
    m_btnTabFind = addButton(IDC_TAB_FIND, L"查找与替换");

    // === Tab 0: Convert & Format ===
    auto reg0 = [&](HWND h) { m_tab0Controls.push_back(h); return h; };
    m_btnT2S = reg0(addButton(IDC_BTN_T2S, L"繁体 → 简体", true));
    m_btnS2T = reg0(addButton(IDC_BTN_S2T, L"简体 → 繁体"));
    m_btnImportCsr = reg0(addButton(IDC_BTN_IMPORT_CSR, L"导入 .csr"));

    m_chkQuotes = reg0(CreateWindowExW(0, L"BUTTON", L"同步转换直角引号 (「」『』 ↔ “”‘’)",
                                       WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                       0, 0, 260, 24, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_CHK_QUOTES), m_hInst, nullptr));
    SendMessageW(m_chkQuotes, WM_SETFONT, (WPARAM)m_fontSmall, TRUE);
    SendMessageW(m_chkQuotes, BM_SETCHECK, BST_CHECKED, 0);

    m_lblDict = reg0(CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                     0, 0, 300, 20, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_LBL_DICT), m_hInst, nullptr));
    SendMessageW(m_lblDict, WM_SETFONT, (WPARAM)m_fontSmall, TRUE);

    m_btnReflow = reg0(addButton(IDC_BTN_REFLOW, L"智能段落重排（段首缩进两格）", true));
    m_btnDelEmpty = reg0(addButton(IDC_BTN_DEL_EMPTY, L"删除空行"));
    m_btnMergeEmpty = reg0(addButton(IDC_BTN_MERGE_EMPTY, L"合并空行"));
    m_btnTrimBoth = reg0(addButton(IDC_BTN_TRIM_BOTH, L"去首尾空格"));
    m_btnTrimStart = reg0(addButton(IDC_BTN_TRIM_START, L"去行首空格"));
    m_btnTrimEnd = reg0(addButton(IDC_BTN_TRIM_END, L"去行尾空格"));
    m_btnStripCtrl = reg0(addButton(IDC_BTN_STRIP_CTRL, L"去控制字符"));
    m_btnStripHtml = reg0(addButton(IDC_BTN_STRIP_HTML, L"去HTML标签"));
    m_btnToLf = reg0(addButton(IDC_BTN_TO_LF, L"换行转 LF"));
    m_btnToCrlf = reg0(addButton(IDC_BTN_TO_CRLF, L"换行转 CRLF"));

    m_btnFullToHalf = reg0(addButton(IDC_BTN_FULL_TO_HALF, L"全角→半角"));
    m_btnHalfToFull = reg0(addButton(IDC_BTN_HALF_TO_FULL, L"半角→全角"));
    m_btnEn2Cn = reg0(addButton(IDC_BTN_EN2CN, L"英标→中标"));
    m_btnCn2En = reg0(addButton(IDC_BTN_CN2EN, L"中标→英标"));
    m_btnUpper = reg0(addButton(IDC_BTN_UPPER, L"全大写"));
    m_btnLower = reg0(addButton(IDC_BTN_LOWER, L"全小写"));

    m_btnDedup = reg0(addButton(IDC_BTN_DEDUP, L"滤除重复行"));
    m_btnSortAsc = reg0(addButton(IDC_BTN_SORT_ASC, L"升序排列"));
    m_btnSortDesc = reg0(addButton(IDC_BTN_SORT_DESC, L"降序排列"));
    m_btnSortLen = reg0(addButton(IDC_BTN_SORT_LEN, L"按行长排序"));
    m_btnReverse = reg0(addButton(IDC_BTN_REVERSE, L"行序倒置"));
    m_btnCleanTable = reg0(addButton(IDC_BTN_CLEAN_TABLE, L"断行清理"));

    // === Tab 1: Find & Replace ===
    auto reg1 = [&](HWND h) { m_tab1Controls.push_back(h); ShowWindow(h, SW_HIDE); return h; };
    m_txtFind = reg1(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                     0, 0, 200, 32, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_TXT_FIND), m_hInst, nullptr));
    SendMessageW(m_txtFind, WM_SETFONT, (WPARAM)m_fontUi, TRUE);
    SendMessageW(m_txtFind, EM_SETCUEBANNER, TRUE, (LPARAM)L"查找内容（支持正则表达式）...");
    SetWindowSubclass(m_txtFind, EditDblClickProc, 2, reinterpret_cast<DWORD_PTR>(this));

    m_txtReplace = reg1(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                        0, 0, 200, 32, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_TXT_REPLACE), m_hInst, nullptr));
    SendMessageW(m_txtReplace, WM_SETFONT, (WPARAM)m_fontUi, TRUE);
    SendMessageW(m_txtReplace, EM_SETCUEBANNER, TRUE, (LPARAM)L"替换为...");
    SetWindowSubclass(m_txtReplace, EditDblClickProc, 2, reinterpret_cast<DWORD_PTR>(this));

    m_chkRegex = reg1(CreateWindowExW(0, L"BUTTON", L"正则表达式", WS_CHILD | BS_AUTOCHECKBOX,
                                      0, 0, 110, 24, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_CHK_REGEX), m_hInst, nullptr));
    SendMessageW(m_chkRegex, WM_SETFONT, (WPARAM)m_fontSmall, TRUE);

    m_chkIgnoreCase = reg1(CreateWindowExW(0, L"BUTTON", L"忽略大小写", WS_CHILD | BS_AUTOCHECKBOX,
                                           0, 0, 110, 24, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_CHK_IGNORE_CASE), m_hInst, nullptr));
    SendMessageW(m_chkIgnoreCase, WM_SETFONT, (WPARAM)m_fontSmall, TRUE);

    m_lblMatch = reg1(CreateWindowExW(0, L"STATIC", L"匹配: 0 处", WS_CHILD,
                                      0, 0, 200, 22, m_hwnd, reinterpret_cast<HMENU>((INT_PTR)IDC_LBL_MATCH), m_hInst, nullptr));
    SendMessageW(m_lblMatch, WM_SETFONT, (WPARAM)m_fontSmallBold, TRUE);

    m_btnFindNext = reg1(addButton(IDC_BTN_FIND_NEXT, L"查找下一个"));
    m_btnReplaceAll = reg1(addButton(IDC_BTN_REPLACE_ALL, L"全部替换", true));
    m_btnKeepLines = reg1(addButton(IDC_BTN_KEEP_LINES, L"保留匹配行"));
    m_btnDelLines = reg1(addButton(IDC_BTN_DEL_LINES, L"删除匹配行"));

    updateDictInfo();
    switchTab(0);
}

void MainWindow::switchTab(int tabIndex) {
    m_activeTab = tabIndex;
    for (HWND h : m_tab0Controls) ShowWindow(h, tabIndex == 0 ? SW_SHOW : SW_HIDE);
    for (HWND h : m_tab1Controls) ShowWindow(h, tabIndex == 1 ? SW_SHOW : SW_HIDE);
    if (tabIndex == 1) updateMatchCount();
    InvalidateRect(m_btnTabConvert, nullptr, FALSE);
    InvalidateRect(m_btnTabFind, nullptr, FALSE);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void MainWindow::layoutControls() {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    int W = rc.right;
    int H = rc.bottom;
    if (W < 200 || H < 200) return;

    int hdrH = s(54);
    int stH = s(32);
    int pad = s(14);
    int gap = s(12);
    int sideW = s(422);

    m_rcHeader = { 0, 0, W, hdrH };
    m_rcStatus = { 0, H - stH, W, H };

    // Header controls (right-aligned, vertically centered below 3px accent strip)
    int accentH = s(3);
    int btnH = s(34);
    int hy = accentH + (hdrH - accentH - btnH) / 2;
    int rx = W - pad;

    auto placeRight = [&](HWND h, int w) {
        rx -= w;
        MoveWindow(h, rx, hy, w, btnH, TRUE);
        rx -= s(8);
    };
    placeRight(m_btnTools, s(106));
    placeRight(m_btnStats, s(64));
    placeRight(m_btnUndo, s(78));
    placeRight(m_btnEncoding, s(148));
    placeRight(m_btnSave, s(92));
    placeRight(m_btnOpen, s(86));

    // Left editor pane
    int bodyTop = hdrH + s(12);
    int bodyBot = H - stH - s(12);
    int leftW = W - pad * 2 - gap - sideW;
    if (leftW < s(240)) leftW = s(240);

    int topRowH = s(34);
    int lx = pad;
    MoveWindow(m_btnPaste, lx, bodyTop, s(86), topRowH, TRUE); lx += s(94);
    MoveWindow(m_btnCopyAll, lx, bodyTop, s(86), topRowH, TRUE); lx += s(94);
    MoveWindow(m_btnClear, lx, bodyTop, s(86), topRowH, TRUE);

    int edCardTop = bodyTop + topRowH + s(10);
    m_rcEditorCard = { pad, edCardTop, pad + leftW, bodyBot };
    int edPad = s(10);
    MoveWindow(m_editor, m_rcEditorCard.left + edPad, m_rcEditorCard.top + edPad,
               (m_rcEditorCard.right - m_rcEditorCard.left) - edPad * 2,
               (m_rcEditorCard.bottom - m_rcEditorCard.top) - edPad * 2, TRUE);

    // Right sidebar
    int sideX = pad + leftW + gap;
    MoveWindow(m_btnTabConvert, sideX, bodyTop, s(112), topRowH, TRUE);
    MoveWindow(m_btnTabFind, sideX + s(118), bodyTop, s(112), topRowH, TRUE);

    m_rcSidePane = { sideX, edCardTop, sideX + sideW, bodyBot };

    int cx = m_rcSidePane.left + s(10);
    int cw = (m_rcSidePane.right - m_rcSidePane.left) - s(20);
    int cy = m_rcSidePane.top + s(10);
    int bh = s(32);
    int bgap = s(6);
    int cpad = s(10);

    // Helper for 3-column grid row inside a card
    auto placeRow3 = [&](int x, int y, int totalW, HWND b0, HWND b1, HWND b2) {
        int bw = (totalW - bgap * 2) / 3;
        if (b0) MoveWindow(b0, x, y, bw, bh, TRUE);
        if (b1) MoveWindow(b1, x + bw + bgap, y, bw, bh, TRUE);
        if (b2) MoveWindow(b2, x + (bw + bgap) * 2, y, totalW - (bw + bgap) * 2, bh, TRUE);
    };

    // === Card 1: Unified T2S/S2T ===
    {
        int ix = cx + cpad, iw = cw - cpad * 2;
        int iy = cy + cpad;
        int w1 = (iw - bgap * 2) * 3 / 8;
        int w2 = w1;
        int w3 = iw - w1 - w2 - bgap * 2;
        MoveWindow(m_btnT2S, ix, iy, w1, bh, TRUE);
        MoveWindow(m_btnS2T, ix + w1 + bgap, iy, w2, bh, TRUE);
        MoveWindow(m_btnImportCsr, ix + w1 + w2 + bgap * 2, iy, w3, bh, TRUE);
        iy += bh + s(7);
        MoveWindow(m_chkQuotes, ix, iy, iw, s(22), TRUE);
        iy += s(24);
        MoveWindow(m_lblDict, ix, iy, iw, s(18), TRUE);
        iy += s(20) + cpad;
        m_rcCard1 = { cx, cy, cx + cw, iy };
        cy = iy + s(8);
    }

    // === Card 2: Smart Reflow + Blue Box + Other Cleanup ===
    {
        int ix = cx + cpad, iw = cw - cpad * 2;
        int iy = cy + cpad;
        MoveWindow(m_btnReflow, ix, iy, iw, s(34), TRUE);
        iy += s(34) + s(8);

        // Blue box around reflow-included tools
        int bx = ix, bw = iw;
        int by = iy;
        int bix = bx + s(8), biw = bw - s(16);
        int biy = by + s(26); // space for blue hint label
        placeRow3(bix, biy, biw, m_btnDelEmpty, m_btnMergeEmpty, m_btnTrimBoth);
        biy += bh + bgap;
        placeRow3(bix, biy, biw, m_btnTrimStart, m_btnTrimEnd, m_btnStripCtrl);
        biy += bh + s(8);
        m_rcReflowBox = { bx, by, bx + bw, biy };

        iy = biy + s(8);
        placeRow3(ix, iy, iw, m_btnStripHtml, m_btnToLf, m_btnToCrlf);
        iy += bh + cpad;
        m_rcCard2 = { cx, cy, cx + cw, iy };
        cy = iy + s(8);
    }

    // === Card 3: Width, Punct, Case ===
    {
        int ix = cx + cpad, iw = cw - cpad * 2;
        int iy = cy + cpad;
        placeRow3(ix, iy, iw, m_btnFullToHalf, m_btnHalfToFull, m_btnEn2Cn);
        iy += bh + bgap;
        placeRow3(ix, iy, iw, m_btnCn2En, m_btnUpper, m_btnLower);
        iy += bh + cpad;
        m_rcCard3 = { cx, cy, cx + cw, iy };
        cy = iy + s(8);
    }

    // === Card 4: Dedup, Sort & Table Cleanup ===
    {
        int ix = cx + cpad, iw = cw - cpad * 2;
        int iy = cy + cpad;
        placeRow3(ix, iy, iw, m_btnDedup, m_btnSortAsc, m_btnSortDesc);
        iy += bh + bgap;
        placeRow3(ix, iy, iw, m_btnSortLen, m_btnReverse, m_btnCleanTable);
        iy += bh + cpad;
        m_rcCard4 = { cx, cy, cx + cw, iy };
    }

    // === Tab 1: Find & Replace ===
    {
        int fy = m_rcSidePane.top + s(12);
        int ix = cx + s(12), iw = cw - s(24);
        int iy = fy + s(14);
        MoveWindow(m_txtFind, ix, iy, iw, s(32), TRUE); iy += s(40);
        MoveWindow(m_txtReplace, ix, iy, iw, s(32), TRUE); iy += s(40);
        MoveWindow(m_chkRegex, ix, iy, s(115), s(24), TRUE);
        MoveWindow(m_chkIgnoreCase, ix + s(125), iy, s(115), s(24), TRUE);
        iy += s(30);
        MoveWindow(m_lblMatch, ix, iy, iw, s(22), TRUE); iy += s(28);
        int halfW = (iw - s(8)) / 2;
        MoveWindow(m_btnFindNext, ix, iy, halfW, s(34), TRUE);
        MoveWindow(m_btnReplaceAll, ix + halfW + s(8), iy, iw - halfW - s(8), s(34), TRUE);
        iy += s(34) + s(14);
        m_rcFrCard1 = { cx, fy, cx + cw, iy };

        fy = iy + s(12);
        iy = fy + s(34);
        MoveWindow(m_btnKeepLines, ix, iy, halfW, s(34), TRUE);
        MoveWindow(m_btnDelLines, ix + halfW + s(8), iy, iw - halfW - s(8), s(34), TRUE);
        iy += s(34) + s(14);
        m_rcFrCard2 = { cx, fy, cx + cw, iy };
    }

    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void MainWindow::onPaint(HDC hdc) {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    Graphics g(memDc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

    // Canvas background (soft neutral cool gray)
    SolidBrush brCanvas(Color(255, 241, 245, 249));
    g.FillRectangle(&brCanvas, 0, 0, W, H);

    // Header bar with subtle 3px gradient accent strip
    SolidBrush brWhite(Color(255, 255, 255, 255));
    Pen penBorder(Color(255, 203, 213, 225), 1.0f);
    g.FillRectangle(&brWhite, m_rcHeader.left, m_rcHeader.top, m_rcHeader.right, m_rcHeader.bottom);
    LinearGradientBrush topGrad(Point(0, 0), Point(W, 0), Color(255, 20, 184, 166), Color(255, 99, 102, 241));
    g.FillRectangle(&topGrad, 0, 0, W, s(3));
    g.DrawLine(&penBorder, 0, m_rcHeader.bottom - 1, W, m_rcHeader.bottom - 1);

    // Status bar
    g.FillRectangle(&brWhite, m_rcStatus.left, m_rcStatus.top, m_rcStatus.right, m_rcStatus.bottom - m_rcStatus.top);
    g.DrawLine(&penBorder, 0, m_rcStatus.top, W, m_rcStatus.top);

    // Editor rounded card
    drawRoundCard(g, m_rcEditorCard, (REAL)s(10), Color(255, 255, 255, 255), Color(255, 203, 213, 225), 1.0f);

    // Right sidebar rounded container
    drawRoundCard(g, m_rcSidePane, (REAL)s(10), Color(255, 255, 255, 255), Color(255, 203, 213, 225), 1.0f);

    if (m_activeTab == 0) {
        // Soft pastel cards
        drawRoundCard(g, m_rcCard1, (REAL)s(9), Color(255, 240, 253, 250), Color(255, 153, 246, 228), 1.0f);
        drawRoundCard(g, m_rcCard2, (REAL)s(9), Color(255, 248, 250, 252), Color(255, 191, 219, 254), 1.0f);
        drawRoundCard(g, m_rcReflowBox, (REAL)s(8), Color(255, 239, 246, 255), Color(255, 59, 130, 246), 1.5f);
        drawRoundCard(g, m_rcCard3, (REAL)s(9), Color(255, 255, 251, 235), Color(255, 253, 230, 138), 1.0f);
        drawRoundCard(g, m_rcCard4, (REAL)s(9), Color(255, 245, 243, 255), Color(255, 221, 214, 254), 1.0f);
    } else {
        drawRoundCard(g, m_rcFrCard1, (REAL)s(9), Color(255, 238, 242, 255), Color(255, 199, 210, 254), 1.0f);
        drawRoundCard(g, m_rcFrCard2, (REAL)s(9), Color(255, 240, 253, 244), Color(255, 187, 247, 208), 1.0f);
    }

    // Draw crisp ClearType text labels via GDI
    SetBkMode(memDc, TRANSPARENT);

    // Header filename (left, aligned with editor card left edge and vertically centered with header buttons)
    HGDIOBJ oldF = SelectObject(memDc, m_fontUiBold);
    SetTextColor(memDc, RGB(15, 23, 42));
    RECT rcOpen{};
    GetWindowRect(m_btnOpen, &rcOpen);
    MapWindowPoints(nullptr, m_hwnd, reinterpret_cast<LPPOINT>(&rcOpen), 2);
    int fnRight = std::max(s(160), (int)rcOpen.left - s(12));
    RECT rcFn = { s(14), s(3), fnRight, m_rcHeader.bottom };
    DrawTextW(memDc, m_displayFileName.c_str(), -1, &rcFn, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Hint above editor (right aligned, vertically centered with top row buttons)
    SelectObject(memDc, m_largeMode ? m_fontSmallBold : m_fontSmall);
    SetTextColor(memDc, m_largeMode ? RGB(15, 118, 110) : RGB(100, 116, 139));
    RECT rcHint = { m_rcEditorCard.left + s(285), m_rcHeader.bottom + s(12), m_rcEditorCard.right - s(2), m_rcHeader.bottom + s(12) + s(34) };
    const wchar_t *hintText = m_largeMode
        ? L"大文件极速模式：预览前 2000 行，所有处理与导出均作用于全量文本"
        : L"支持直接拖入 TXT / HTML / CSV / MD 文件";
    DrawTextW(memDc, hintText, -1, &rcHint, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Blue box hint label
    if (m_activeTab == 0) {
        SelectObject(memDc, m_fontSmallBold);
        SetTextColor(memDc, RGB(29, 78, 216));
        RECT rcBlueLbl = { m_rcReflowBox.left + s(10), m_rcReflowBox.top + s(5), m_rcReflowBox.right - s(8), m_rcReflowBox.top + s(24) };
        DrawTextW(memDc, L"智能重排已包含以下清理项（也可单独执行）", -1, &rcBlueLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else {
        SelectObject(memDc, m_fontSmallBold);
        SetTextColor(memDc, RGB(15, 23, 42));
        RECT rcFilterLbl = { m_rcFrCard2.left + s(12), m_rcFrCard2.top + s(10), m_rcFrCard2.right - s(12), m_rcFrCard2.top + s(30) };
        DrawTextW(memDc, L"按上方查找条件筛选行", -1, &rcFilterLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    // Status bar text (aligned with left/right card edges)
    SelectObject(memDc, m_fontSmall);
    SetTextColor(memDc, RGB(71, 85, 105));
    RECT rcStL = { s(14), m_rcStatus.top, W / 2, m_rcStatus.bottom };
    DrawTextW(memDc, m_statusLeft.c_str(), -1, &rcStL, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(memDc, m_fontSmallBold);
    SetTextColor(memDc, RGB(15, 23, 42));
    RECT rcStR = { W / 2, m_rcStatus.top, W - s(14), m_rcStatus.bottom };
    DrawTextW(memDc, m_statusRight.c_str(), -1, &rcStR, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDc, oldF);

    BitBlt(hdc, 0, 0, W, H, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
}

void MainWindow::drawOwnerButton(const DRAWITEMSTRUCT *dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int id = (int)dis->CtlID;
    bool primary = m_btnPrimary[id];
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool hovered = (dis->hwndItem == m_hoverBtn);

    bool isTab = (id == IDC_TAB_CONVERT || id == IDC_TAB_FIND);
    bool tabSelected = (id == IDC_TAB_CONVERT && m_activeTab == 0) || (id == IDC_TAB_FIND && m_activeTab == 1);

    // Fill behind rounded corners with exact parent card background color
    COLORREF parentBg = RGB(255, 255, 255);
    if (id == IDC_BTN_PASTE || id == IDC_BTN_COPY_ALL || id == IDC_BTN_CLEAR || isTab) {
        parentBg = RGB(241, 245, 249);
    } else if (id == IDC_BTN_T2S || id == IDC_BTN_S2T || id == IDC_BTN_IMPORT_CSR) {
        parentBg = RGB(240, 253, 250);
    } else if (id == IDC_BTN_REFLOW || id == IDC_BTN_STRIP_HTML || id == IDC_BTN_TO_LF || id == IDC_BTN_TO_CRLF) {
        parentBg = RGB(248, 250, 252);
    } else if (id == IDC_BTN_DEL_EMPTY || id == IDC_BTN_MERGE_EMPTY || id == IDC_BTN_TRIM_BOTH ||
               id == IDC_BTN_TRIM_START || id == IDC_BTN_TRIM_END || id == IDC_BTN_STRIP_CTRL) {
        parentBg = RGB(239, 246, 255);
    } else if (id == IDC_BTN_FULL_TO_HALF || id == IDC_BTN_HALF_TO_FULL ||
               id == IDC_BTN_EN2CN || id == IDC_BTN_CN2EN ||
               id == IDC_BTN_UPPER || id == IDC_BTN_LOWER) {
        parentBg = RGB(255, 251, 235);
    } else if (id == IDC_BTN_DEDUP || id == IDC_BTN_SORT_ASC || id == IDC_BTN_SORT_DESC ||
               id == IDC_BTN_SORT_LEN || id == IDC_BTN_REVERSE || id == IDC_BTN_CLEAN_TABLE) {
        parentBg = RGB(245, 243, 255);
    } else if (id == IDC_BTN_FIND_NEXT || id == IDC_BTN_REPLACE_ALL) {
        parentBg = RGB(238, 242, 255);
    } else if (id == IDC_BTN_KEEP_LINES || id == IDC_BTN_DEL_LINES) {
        parentBg = RGB(240, 253, 244);
    }

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    Graphics g(memDc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    SolidBrush brParent(Color(255, GetRValue(parentBg), GetGValue(parentBg), GetBValue(parentBg)));
    g.FillRectangle(&brParent, 0, 0, w, h);

    Color fill, border;
    COLORREF txtColor;

    auto setWhiteKey = [&](Color fHov, Color fPrs, Color bNorm) {
        fill = pressed ? fPrs : (hovered ? fHov : Color(255, 255, 255, 255));
        border = bNorm;
        txtColor = RGB(15, 23, 42);
    };

    if (isTab) {
        if (tabSelected) {
            fill = Color(255, 79, 70, 229);
            border = fill;
            txtColor = RGB(255, 255, 255);
        } else {
            setWhiteKey(Color(255, 238, 242, 255), Color(255, 224, 231, 255), Color(255, 165, 180, 252));
        }
    } else if (disabled) {
        fill = Color(255, 248, 250, 252);
        border = Color(255, 203, 213, 225);
        txtColor = RGB(148, 163, 184);
    } else if (id == IDC_BTN_REFLOW) {
        fill = pressed ? Color(255, 29, 78, 216) : (hovered ? Color(255, 37, 99, 235) : Color(255, 59, 130, 246));
        border = fill;
        txtColor = RGB(255, 255, 255);
    } else if (id == IDC_BTN_REPLACE_ALL) {
        fill = pressed ? Color(255, 67, 56, 202) : (hovered ? Color(255, 79, 70, 229) : Color(255, 99, 102, 241));
        border = fill;
        txtColor = RGB(255, 255, 255);
    } else if (primary) {
        fill = pressed ? Color(255, 15, 118, 110) : (hovered ? Color(255, 13, 148, 136) : Color(255, 20, 158, 145));
        border = fill;
        txtColor = RGB(255, 255, 255);
    } else if (id == IDC_BTN_CLEAR || id == IDC_BTN_DEL_LINES) {
        setWhiteKey(Color(255, 255, 241, 242), Color(255, 255, 228, 230), Color(255, 251, 113, 133));
    } else if (id == IDC_BTN_PASTE || id == IDC_BTN_KEEP_LINES) {
        setWhiteKey(Color(255, 236, 253, 245), Color(255, 209, 250, 229), Color(255, 52, 211, 153));
    } else if (id == IDC_BTN_OPEN || id == IDC_BTN_COPY_ALL) {
        setWhiteKey(Color(255, 239, 246, 255), Color(255, 219, 234, 254), Color(255, 96, 165, 250));
    } else if (id == IDC_BTN_ENCODING) {
        setWhiteKey(Color(255, 241, 245, 249), Color(255, 226, 232, 240), Color(255, 148, 163, 184));
    } else if (id == IDC_BTN_UNDO) {
        setWhiteKey(Color(255, 255, 251, 235), Color(255, 254, 243, 199), Color(255, 251, 191, 36));
    } else if (id == IDC_BTN_STATS || id == IDC_BTN_TOOLS) {
        setWhiteKey(Color(255, 245, 243, 255), Color(255, 237, 233, 254), Color(255, 167, 139, 250));
    } else if (id == IDC_BTN_S2T || id == IDC_BTN_IMPORT_CSR) {
        setWhiteKey(Color(255, 240, 253, 250), Color(255, 204, 251, 241), Color(255, 45, 212, 191));
    } else if (id == IDC_BTN_DEL_EMPTY || id == IDC_BTN_MERGE_EMPTY || id == IDC_BTN_TRIM_BOTH ||
               id == IDC_BTN_TRIM_START || id == IDC_BTN_TRIM_END || id == IDC_BTN_STRIP_CTRL) {
        setWhiteKey(Color(255, 239, 246, 255), Color(255, 219, 234, 254), Color(255, 96, 165, 250));
    } else if (id == IDC_BTN_STRIP_HTML || id == IDC_BTN_TO_LF || id == IDC_BTN_TO_CRLF) {
        setWhiteKey(Color(255, 240, 249, 255), Color(255, 224, 242, 254), Color(255, 56, 189, 248));
    } else if (id == IDC_BTN_FULL_TO_HALF || id == IDC_BTN_HALF_TO_FULL ||
               id == IDC_BTN_EN2CN || id == IDC_BTN_CN2EN ||
               id == IDC_BTN_UPPER || id == IDC_BTN_LOWER) {
        setWhiteKey(Color(255, 255, 251, 235), Color(255, 254, 243, 199), Color(255, 245, 158, 11));
    } else if (id == IDC_BTN_DEDUP || id == IDC_BTN_SORT_ASC || id == IDC_BTN_SORT_DESC ||
               id == IDC_BTN_SORT_LEN || id == IDC_BTN_REVERSE || id == IDC_BTN_CLEAN_TABLE) {
        setWhiteKey(Color(255, 245, 243, 255), Color(255, 237, 233, 254), Color(255, 167, 139, 250));
    } else {
        setWhiteKey(Color(255, 241, 245, 249), Color(255, 226, 232, 240), Color(255, 148, 163, 184));
    }

    RECT localRc = { 0, 0, w, h };
    drawRoundCard(g, localRc, (REAL)s(7), fill, border, 1.2f);

    wchar_t text[128] = {};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, txtColor);
    HGDIOBJ oldF = SelectObject(memDc, m_fontSmallBold);
    DrawTextW(memDc, text, -1, &localRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(memDc, oldF);

    BitBlt(hdc, rc.left, rc.top, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
}

LRESULT MainWindow::handleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        createControls();
        return 0;

    case WM_SIZE:
        layoutControls();
        return 0;

    case WM_GETMINMAXINFO: {
        auto *mmi = reinterpret_cast<MINMAXINFO *>(lp);
        mmi->ptMinTrackSize.x = s(980);
        mmi->ptMinTrackSize.y = s(680);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(m_hwnd, &ps);
        onPaint(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }

    case WM_DRAWITEM:
        drawOwnerButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lp));
        return TRUE;

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        HWND ctrl = reinterpret_cast<HWND>(lp);
        SetBkMode(hdc, TRANSPARENT);
        if (ctrl == m_lblDict) {
            SetTextColor(hdc, RGB(15, 118, 110));
            return reinterpret_cast<LRESULT>(m_brMintCard);
        }
        if (ctrl == m_chkQuotes) {
            SetTextColor(hdc, RGB(19, 78, 74));
            return reinterpret_cast<LRESULT>(m_brMintCard);
        }
        if (ctrl == m_lblMatch) {
            SetTextColor(hdc, RGB(79, 70, 229));
            return reinterpret_cast<LRESULT>(m_brIndigoCard);
        }
        if (ctrl == m_chkRegex || ctrl == m_chkIgnoreCase) {
            SetTextColor(hdc, RGB(49, 46, 129));
            return reinterpret_cast<LRESULT>(m_brIndigoCard);
        }
        SetTextColor(hdc, RGB(30, 41, 59));
        return reinterpret_cast<LRESULT>(m_brWhite);
    }

    case WM_CTLCOLORBTN: {
        HWND ctrl = reinterpret_cast<HWND>(lp);
        if (ctrl == m_chkQuotes) return reinterpret_cast<LRESULT>(m_brMintCard);
        if (ctrl == m_chkRegex || ctrl == m_chkIgnoreCase) return reinterpret_cast<LRESULT>(m_brIndigoCard);
        return reinterpret_cast<LRESULT>(m_brWhite);
    }

    case WM_DROPFILES: {
        HDROP hDrop = reinterpret_cast<HDROP>(wp);
        wchar_t path[MAX_PATH * 4] = {};
        if (DragQueryFileW(hDrop, 0, path, _countof(path))) {
            openFilePath(path);
        }
        DragFinish(hDrop);
        return 0;
    }

    case WM_COMMAND:
        onCommand(LOWORD(wp), HIWORD(wp), reinterpret_cast<HWND>(lp));
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

namespace {
constexpr size_t kLargeDocCharThreshold = 400000;
constexpr size_t kLargeDocLineThreshold = 8000;
constexpr size_t kPreviewLines = 2000;
constexpr size_t kPreviewMaxChars = 200000;

void countCharsAndLines(const std::wstring &t, size_t &outChars, size_t &outLines) {
    size_t chars = 0;
    size_t lines = t.empty() ? 0 : 1;
    const wchar_t *p = t.data();
    const size_t n = t.size();
    for (size_t i = 0; i < n; ++i) {
        wchar_t c = p[i];
        if (c == L'\r') continue;
        if (c == L'\n') lines++;
        else chars++;
    }
    outChars = chars;
    outLines = lines;
}
} // namespace

std::wstring MainWindow::readEditorControlText() const {
    int len = GetWindowTextLengthW(m_editor);
    if (len <= 0) return {};
    std::wstring text((size_t)len + 1, L'\0');
    int got = GetWindowTextW(m_editor, &text[0], len + 1);
    text.resize((size_t)std::max(0, got));
    return text;
}

std::wstring MainWindow::getEditorText() const {
    if (m_largeMode) return m_largeDoc;
    if (!m_rawCtrlDoc.empty()) return m_rawCtrlDoc;
    return readEditorControlText();
}

const std::wstring &MainWindow::getFullTextRef(std::wstring &scratch) const {
    if (m_largeMode) return m_largeDoc;
    if (!m_rawCtrlDoc.empty()) return m_rawCtrlDoc;
    scratch = readEditorControlText();
    return scratch;
}

void MainWindow::setRichEditTextRaw(const std::wstring &text) {
    m_updatingEditor = true;
    SendMessageW(m_editor, WM_SETREDRAW, FALSE, 0);
    bool wasReadOnly = (GetWindowLongPtrW(m_editor, GWL_STYLE) & ES_READONLY) != 0;
    if (wasReadOnly) SendMessageW(m_editor, EM_SETREADONLY, FALSE, 0);
    if (m_hRichEdit) {
        SETTEXTEX stx{ ST_DEFAULT, 1200 }; // UTF-16LE fast path
        SendMessageW(m_editor, EM_SETTEXTEX, (WPARAM)&stx, (LPARAM)text.c_str());
    } else {
        SetWindowTextW(m_editor, text.c_str());
    }
    if (wasReadOnly) SendMessageW(m_editor, EM_SETREADONLY, TRUE, 0);
    SendMessageW(m_editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_editor, nullptr, TRUE);
    m_updatingEditor = false;
}

std::wstring MainWindow::buildLargePreview(const std::wstring &fullText) const {
    const size_t n = fullText.size();
    size_t headEnd = 0;
    size_t headLines = 0;
    while (headEnd < n && headLines < kPreviewLines && headEnd < kPreviewMaxChars) {
        if (fullText[headEnd] == L'\n') headLines++;
        headEnd++;
    }
    while (headEnd > 0 && (fullText[headEnd - 1] == L'\r' || fullText[headEnd - 1] == L'\n')) headEnd--;
    return fullText.substr(0, headEnd);
}

void MainWindow::setEditorText(const std::wstring &text) {
    std::wstring copy = text;
    setEditorText(std::move(copy));
}

void MainWindow::setEditorText(std::wstring &&text) {
    size_t chars = 0, lines = 0;
    countCharsAndLines(text, chars, lines);
    bool prevLarge = m_largeMode;
    bool wantLarge = (text.size() > kLargeDocCharThreshold || lines > kLargeDocLineThreshold);

    if (wantLarge) {
        m_largeMode = true;
        m_largeDoc = std::move(text);
        m_rawCtrlDoc.clear();
        m_rawCtrlDoc.shrink_to_fit();
        m_largeChars = chars;
        m_largeLines = lines;
        m_largeFindCursor = 0;
        std::wstring preview = buildLargePreview(m_largeDoc);
        for (wchar_t &c : preview) if (c == L'\0') c = 0x2400;
        setRichEditTextRaw(preview);
        SendMessageW(m_editor, EM_SETREADONLY, TRUE, 0);
        updateStatusBar(&m_largeDoc, &chars, &lines);
        if (m_activeTab == 1) updateMatchCount(&m_largeDoc);
    } else {
        m_largeMode = false;
        m_largeDoc.clear();
        m_largeDoc.shrink_to_fit();
        m_largeChars = 0;
        m_largeLines = 0;
        m_largeFindCursor = 0;
        SendMessageW(m_editor, EM_SETREADONLY, FALSE, 0);

        bool hasRichEditMangledCtrl = false;
        for (wchar_t c : text) {
            if (c == L'\0' || c == 0x0B || c == 0x0C) {
                hasRichEditMangledCtrl = true;
                break;
            }
        }
        if (hasRichEditMangledCtrl) {
            m_rawCtrlDoc = std::move(text);
            std::wstring display = m_rawCtrlDoc;
            for (wchar_t &c : display) if (c == L'\0') c = 0x2400;
            setRichEditTextRaw(display);
            updateStatusBar(&m_rawCtrlDoc, &chars, &lines);
            if (m_activeTab == 1) updateMatchCount(&m_rawCtrlDoc);
        } else {
            m_rawCtrlDoc.clear();
            m_rawCtrlDoc.shrink_to_fit();
            setRichEditTextRaw(text);
            updateStatusBar(&text, &chars, &lines);
            if (m_activeTab == 1) updateMatchCount(&text);
        }
    }
    if (prevLarge != m_largeMode) {
        RECT rcHintRow = { m_rcEditorCard.left, m_rcHeader.bottom, m_rcEditorCard.right, m_rcEditorCard.top };
        InvalidateRect(m_hwnd, &rcHintRow, FALSE);
    }
}

std::wstring MainWindow::getControlText(HWND h) const {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return {};
    std::wstring t((size_t)len + 1, L'\0');
    int got = GetWindowTextW(h, &t[0], len + 1);
    t.resize((size_t)std::max(0, got));
    return t;
}

tp::Encoding MainWindow::selectedEncoding() const {
    return m_currentEncoding;
}

void MainWindow::updateEncodingButtonText() {
    if (!m_btnEncoding) return;
    std::wstring label = L"编码: " + tp::encodingName(m_currentEncoding) + L" ▾";
    SetWindowTextW(m_btnEncoding, label.c_str());
    InvalidateRect(m_btnEncoding, nullptr, FALSE);
}

void MainWindow::pushUndoSnapshot() {
    pushUndoSnapshot(getEditorText());
}

void MainWindow::pushUndoSnapshot(std::wstring &&snapshot) {
    constexpr size_t kMaxUndoWchars = 100ULL * 1024 * 1024; // ~200 MB cap
    size_t totalWchars = snapshot.size();
    for (const auto &u : m_undoStack) totalWchars += u.size();
    while (!m_undoStack.empty() && (m_undoStack.size() >= 30 || totalWchars > kMaxUndoWchars)) {
        totalWchars -= m_undoStack.front().size();
        m_undoStack.erase(m_undoStack.begin());
    }
    m_undoStack.push_back(std::move(snapshot));
    EnableWindow(m_btnUndo, TRUE);
    InvalidateRect(m_btnUndo, nullptr, FALSE);
}

void MainWindow::applyTransform(const std::wstring &actionName, const std::function<std::wstring(const std::wstring &)> &fn) {
    auto t0 = std::chrono::steady_clock::now();
    std::wstring scratch;
    const std::wstring &beforeRef = getFullTextRef(scratch);
    if (beforeRef.empty()) {
        m_statusLeft = L"当前编辑器为空";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    std::wstring after = fn(beforeRef);
    if (after == beforeRef) {
        m_statusLeft = actionName + L"：内容无变化";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    size_t beforeSz = beforeRef.size();
    size_t afterSz = after.size();
    if (m_largeMode) {
        pushUndoSnapshot(std::move(m_largeDoc));
    } else {
        pushUndoSnapshot(std::move(scratch));
    }
    setEditorText(std::move(after));
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    wchar_t buf[160];
    if (beforeSz == afterSz) {
        wsprintfW(buf, L"%s完成（%Iu 字 · %I64d ms）", actionName.c_str(), afterSz, ms);
    } else {
        wsprintfW(buf, L"%s完成（%Iu -> %Iu 字 · %I64d ms）", actionName.c_str(), beforeSz, afterSz, ms);
    }
    m_statusLeft = buf;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::updateStatusBar(const std::wstring *cachedText, size_t *knownChars, size_t *knownLines) {
    size_t chars = 0, lines = 0;
    if (knownChars && knownLines) {
        chars = *knownChars;
        lines = *knownLines;
    } else if (m_largeMode && !cachedText) {
        chars = m_largeChars;
        lines = m_largeLines;
    } else {
        std::wstring owned;
        const std::wstring &t = cachedText ? *cachedText : getFullTextRef(owned);
        countCharsAndLines(t, chars, lines);
    }
    wchar_t buf[160];
    if (m_largeMode) {
        wsprintfW(buf, L"%Iu 字 | %Iu 行 | %s · 极速模式", chars, lines, tp::encodingName(m_currentEncoding).c_str());
    } else {
        wsprintfW(buf, L"%Iu 字 | %Iu 行 | %s", chars, lines, tp::encodingName(m_currentEncoding).c_str());
    }
    m_statusRight = buf;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::updateDictInfo() {
    auto st = tp::getBuiltinDictStats();
    int totalChars = st.t2sChars + st.s2tChars;
    int totalPhrases = st.t2sPhrases + st.s2tPhrases;
    wchar_t buf[200];
    if (m_dict.t2sRules.empty()) {
        wsprintfW(buf, L"内置全量词库：单字 %d 条 · 词组 %d 条", totalChars, totalPhrases);
    } else {
        wsprintfW(buf, L"内置全量 + %s（扩展 %Iu 条）", m_dict.name.c_str(), m_dict.t2sRules.size());
    }
    SetWindowTextW(m_lblDict, buf);
}

void MainWindow::updateMatchCount(const std::wstring *cachedText) {
    if (!m_txtFind || !m_lblMatch) return;
    std::wstring needle = getControlText(m_txtFind);
    if (needle.empty()) {
        SetWindowTextW(m_lblMatch, L"匹配: 0 处");
        return;
    }
    bool isRegex = (SendMessageW(m_chkRegex, BM_GETCHECK, 0, 0) == BST_CHECKED);
    bool ignoreCase = (SendMessageW(m_chkIgnoreCase, BM_GETCHECK, 0, 0) == BST_CHECKED);
    std::wstring owned;
    const std::wstring &t = cachedText ? *cachedText : getFullTextRef(owned);
    if (isRegex && t.size() > 2000000) {
        SetWindowTextW(m_lblMatch, L"大文件正则：请点击下方按钮执行");
        return;
    }
    std::wstring err;
    int cnt = tp::countMatches(t, needle, isRegex, ignoreCase, err);
    if (!err.empty()) {
        SetWindowTextW(m_lblMatch, err.c_str());
    } else {
        wchar_t buf[64];
        wsprintfW(buf, L"匹配: %d 处", cnt);
        SetWindowTextW(m_lblMatch, buf);
    }
}

void MainWindow::openFilePath(const std::wstring &path) {
    auto t0 = std::chrono::steady_clock::now();
    std::string raw;
    if (!tp::readFileBytes(path, raw)) {
        MessageBoxW(m_hwnd, (L"打开文件失败：" + path).c_str(), L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    m_rawFileBytes = std::move(raw);
    tp::Encoding detected = tp::Encoding::Utf8;
    std::wstring text = tp::decodeBytes(m_rawFileBytes, tp::Encoding::Auto, &detected);

    m_currentFilePath = path;
    m_currentEncoding = detected;
    size_t slash = path.find_last_of(L"\\/");
    m_displayFileName = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    updateEncodingButtonText();

    m_undoStack.clear();
    EnableWindow(m_btnUndo, FALSE);
    setEditorText(std::move(text));
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    wchar_t buf[256];
    wsprintfW(buf, L"已打开 %s（%s · %Iu 字节 · %I64d ms）",
              m_displayFileName.c_str(), tp::encodingName(detected).c_str(), m_rawFileBytes.size(), ms);
    m_statusLeft = buf;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void MainWindow::onCommand(int id, int notifyCode, HWND) {
    if (id == IDC_EDITOR && notifyCode == EN_CHANGE && !m_updatingEditor && !m_largeMode) {
        m_rawCtrlDoc.clear();
        updateStatusBar();
        if (m_activeTab == 1) updateMatchCount();
        return;
    }
    if ((id == IDC_TXT_FIND && notifyCode == EN_CHANGE) || id == IDC_CHK_REGEX || id == IDC_CHK_IGNORE_CASE) {
        m_largeFindCursor = 0;
        updateMatchCount();
        return;
    }
    if (id >= IDM_ENC_BASE && id < IDM_ENC_BASE + 7) {
        static const tp::Encoding map[] = {
            tp::Encoding::Utf8, tp::Encoding::Utf8Bom, tp::Encoding::Gbk,
            tp::Encoding::Gb18030, tp::Encoding::Big5, tp::Encoding::Utf16Le, tp::Encoding::Utf16Be
        };
        onSelectEncoding(map[id - IDM_ENC_BASE]);
        return;
    }

    bool convQuotes = (SendMessageW(m_chkQuotes, BM_GETCHECK, 0, 0) == BST_CHECKED);

    switch (id) {
    case IDC_BTN_OPEN: onOpenFile(); break;
    case IDC_BTN_SAVE: onSaveFile(); break;
    case IDC_BTN_ENCODING: onShowEncodingMenu(); break;
    case IDC_BTN_UNDO: onUndo(); break;
    case IDC_BTN_STATS: onShowStats(); break;
    case IDC_BTN_TOOLS: onShowToolsMenu(); break;
    case IDM_MERGE_FILES: onMergeFiles(); break;
    case IDM_SPLIT_FILE: onSplitFile(); break;
    case IDC_TAB_CONVERT: switchTab(0); break;
    case IDC_TAB_FIND: switchTab(1); break;

    case IDC_BTN_PASTE: {
        auto t0 = std::chrono::steady_clock::now();
        std::wstring clip = getClipboardText(m_hwnd);
        if (!clip.empty()) {
            if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
            else pushUndoSnapshot();
            setEditorText(std::move(clip));
            long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            wchar_t buf[128];
            wsprintfW(buf, L"已从剪贴板粘贴覆盖（%I64d ms）", ms);
            m_statusLeft = buf;
            InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        }
        break;
    }
    case IDC_BTN_COPY_ALL: {
        std::wstring scratch;
        copyTextToClipboard(m_hwnd, getFullTextRef(scratch));
        m_statusLeft = L"已复制全部文本到剪贴板";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        break;
    }
    case IDC_BTN_CLEAR: {
        std::wstring scratch;
        if (!getFullTextRef(scratch).empty()) {
            if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
            else pushUndoSnapshot(std::move(scratch));
            setEditorText(std::wstring());
            m_statusLeft = L"已清空编辑器";
            InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        }
        break;
    }

    case IDC_BTN_T2S:
        applyTransform(L"繁体 → 简体", [&](const std::wstring &s) { return tp::convertTradToSimp(s, convQuotes, m_dict); });
        break;
    case IDC_BTN_S2T:
        applyTransform(L"简体 → 繁体", [&](const std::wstring &s) { return tp::convertSimpToTrad(s, convQuotes, m_dict); });
        break;
    case IDC_BTN_IMPORT_CSR: onImportCsr(); break;

    case IDC_BTN_REFLOW: applyTransform(L"智能段落重排", tp::smartParagraphReflow); break;
    case IDC_BTN_DEL_EMPTY: applyTransform(L"删除空行", tp::removeEmptyLines); break;
    case IDC_BTN_MERGE_EMPTY: applyTransform(L"合并空行", tp::mergeEmptyLines); break;
    case IDC_BTN_TRIM_BOTH: applyTransform(L"去首尾空格", [](const std::wstring &s) { return tp::trimLines(s, true, true); }); break;
    case IDC_BTN_TRIM_START: applyTransform(L"去行首空格", [](const std::wstring &s) { return tp::trimLines(s, true, false); }); break;
    case IDC_BTN_TRIM_END: applyTransform(L"去行尾空格", [](const std::wstring &s) { return tp::trimLines(s, false, true); }); break;
    case IDC_BTN_STRIP_CTRL: onStripControlChars(); break;
    case IDC_BTN_STRIP_HTML: applyTransform(L"去 HTML 标签", tp::stripHtmlTags); break;
    case IDC_BTN_TO_LF: applyTransform(L"换行转 LF", [](const std::wstring &s) { return tp::convertLineEndings(s, false); }); break;
    case IDC_BTN_TO_CRLF: applyTransform(L"换行转 CRLF", [](const std::wstring &s) { return tp::convertLineEndings(s, true); }); break;

    case IDC_BTN_FULL_TO_HALF: applyTransform(L"全角→半角", tp::fullWidthToHalfWidth); break;
    case IDC_BTN_HALF_TO_FULL: applyTransform(L"半角→全角", tp::halfWidthToFullWidth); break;
    case IDC_BTN_EN2CN: applyTransform(L"英标→中标", tp::punctEnToCn); break;
    case IDC_BTN_CN2EN: applyTransform(L"中标→英标", tp::punctCnToEn); break;
    case IDC_BTN_UPPER: applyTransform(L"英文全大写", tp::englishToUpper); break;
    case IDC_BTN_LOWER: applyTransform(L"英文全小写", tp::englishToLower); break;

    case IDC_BTN_DEDUP: applyTransform(L"滤除重复行", tp::deduplicateLines); break;
    case IDC_BTN_SORT_ASC: applyTransform(L"升序排列", tp::sortLinesAsc); break;
    case IDC_BTN_SORT_DESC: applyTransform(L"降序排列", tp::sortLinesDesc); break;
    case IDC_BTN_SORT_LEN: applyTransform(L"按行长排序", tp::sortLinesByLength); break;
    case IDC_BTN_REVERSE: applyTransform(L"行序倒置", tp::reverseLines); break;
    case IDC_BTN_CLEAN_TABLE: onCleanBrokenTable(); break;

    case IDC_BTN_FIND_NEXT: onFindNext(); break;
    case IDC_BTN_REPLACE_ALL: onReplaceAll(); break;
    case IDC_BTN_KEEP_LINES: onFilterLines(true); break;
    case IDC_BTN_DEL_LINES: onFilterLines(false); break;
    }
}

void MainWindow::onEditorPaste() {
    auto t0 = std::chrono::steady_clock::now();
    std::wstring clip = getClipboardText(m_hwnd);
    if (clip.empty()) return;

    size_t clipChars = 0, clipLines = 0;
    countCharsAndLines(clip, clipChars, clipLines);
    bool clipIsLarge = (clip.size() > kLargeDocCharThreshold || clipLines > kLargeDocLineThreshold);

    if (m_largeMode) {
        pushUndoSnapshot(std::move(m_largeDoc));
        setEditorText(std::move(clip));
        long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        wchar_t buf[160];
        wsprintfW(buf, L"已粘贴 %Iu 行 · %Iu 字（%I64d ms）", clipLines, clipChars, ms);
        m_statusLeft = buf;
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    DWORD selStart = 0, selEnd = 0;
    SendMessageW(m_editor, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    std::wstring cur = readEditorControlText();
    size_t curRichLen = 0;
    for (wchar_t c : cur) if (c != L'\r') curRichLen++;

    if (cur.empty() || (selStart == 0 && selEnd >= curRichLen)) {
        if (!cur.empty()) pushUndoSnapshot(std::move(cur));
        setEditorText(std::move(clip));
        long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        wchar_t buf[160];
        wsprintfW(buf, L"已粘贴 %Iu 行 · %Iu 字（%I64d ms）", clipLines, clipChars, ms);
        m_statusLeft = buf;
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    size_t curChars = 0, curLines = 0;
    countCharsAndLines(cur, curChars, curLines);
    if (clipIsLarge || (cur.size() + clip.size() > kLargeDocCharThreshold) || (curLines + clipLines > kLargeDocLineThreshold)) {
        auto richToRaw = [&](DWORD rIdx) {
            size_t raw = 0, seen = 0;
            while (raw < cur.size() && seen < rIdx) {
                if (cur[raw] != L'\r') seen++;
                raw++;
            }
            return raw;
        };
        size_t rawA = richToRaw(selStart);
        size_t rawB = richToRaw(selEnd);
        std::wstring merged;
        merged.reserve(rawA + clip.size() + (cur.size() - rawB));
        merged.append(cur.data(), rawA);
        merged.append(clip);
        merged.append(cur.data() + rawB, cur.size() - rawB);
        pushUndoSnapshot(std::move(cur));
        setEditorText(std::move(merged));
        long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        wchar_t buf[160];
        wsprintfW(buf, L"已粘贴并切换大文件极速模式（%I64d ms）", ms);
        m_statusLeft = buf;
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    pushUndoSnapshot(std::move(cur));
    SendMessageW(m_editor, EM_REPLACESEL, FALSE, (LPARAM)clip.c_str());
}

void MainWindow::onOpenFile() {
    wchar_t buf[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"文本文件 (*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json)\0*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = _countof(buf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) openFilePath(buf);
}

void MainWindow::onSaveFile() {
    wchar_t buf[MAX_PATH * 4] = {};
    wcsncpy_s(buf, m_currentFilePath.empty() ? L"未命名.txt" : m_currentFilePath.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrDefExt = L"txt";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = _countof(buf);
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&ofn)) return;

    tp::Encoding enc = selectedEncoding();
    std::wstring scratch;
    std::string bytes = tp::encodeText(getFullTextRef(scratch), enc);
    if (!tp::writeFileBytes(buf, bytes)) {
        MessageBoxW(m_hwnd, L"保存文件失败！", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    m_currentFilePath = buf;
    m_currentEncoding = enc;
    size_t slash = m_currentFilePath.find_last_of(L"\\/");
    m_displayFileName = (slash == std::wstring::npos) ? m_currentFilePath : m_currentFilePath.substr(slash + 1);
    wchar_t msg[256];
    wsprintfW(msg, L"已导出 %s（%s · %Iu 字节）",
              m_displayFileName.c_str(), tp::encodingName(enc).c_str(), bytes.size());
    m_statusLeft = msg;
    updateStatusBar();
    InvalidateRect(m_hwnd, &m_rcHeader, FALSE);
}

void MainWindow::onShowEncodingMenu() {
    static const tp::Encoding encs[] = {
        tp::Encoding::Utf8, tp::Encoding::Utf8Bom, tp::Encoding::Gbk,
        tp::Encoding::Gb18030, tp::Encoding::Big5, tp::Encoding::Utf16Le, tp::Encoding::Utf16Be
    };
    HMENU hMenu = CreatePopupMenu();
    for (int i = 0; i < (int)_countof(encs); ++i) {
        UINT flags = MF_STRING | (encs[i] == m_currentEncoding ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(hMenu, flags, (UINT_PTR)(IDM_ENC_BASE + i), tp::encodingName(encs[i]).c_str());
    }
    RECT rc{};
    GetWindowRect(m_btnEncoding, &rc);
    TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom + 2, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);
}

void MainWindow::onSelectEncoding(tp::Encoding enc) {
    m_currentEncoding = enc;
    updateEncodingButtonText();
    if (!m_rawFileBytes.empty()) {
        if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
        else pushUndoSnapshot();
        setEditorText(tp::decodeBytes(m_rawFileBytes, enc));
        m_statusLeft = L"已按 " + tp::encodingName(enc) + L" 重新解码";
    } else {
        m_statusLeft = L"目标输出编码已设为 " + tp::encodingName(enc);
        updateStatusBar();
    }
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onUndo() {
    if (m_undoStack.empty()) return;
    std::wstring prev = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    setEditorText(std::move(prev));
    EnableWindow(m_btnUndo, m_undoStack.empty() ? FALSE : TRUE);
    InvalidateRect(m_btnUndo, nullptr, FALSE);
    m_statusLeft = L"已撤销上一步操作";
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onShowStats() {
    std::wstring scratch;
    const std::wstring &text = getFullTextRef(scratch);
    if (text.empty()) {
        MessageBoxW(m_hwnd, L"当前编辑器为空。", L"内容统计分析", MB_OK | MB_ICONINFORMATION);
        return;
    }
    tp::TextStats st = tp::computeStats(text);
    wchar_t buf[1024];
    wsprintfW(buf,
              L"总字符数（不含换行）：%Iu\r\n"
              L"非空白字符：%Iu\r\n"
              L"中文字符数：%Iu\r\n"
              L"英文单词数：%Iu\r\n"
              L"数字字符数：%Iu\r\n"
              L"标点符号数：%Iu\r\n"
              L"总行数 / 非空行：%Iu / %Iu\r\n"
              L"UTF-8 字节数：%Iu B\r\n"
              L"GBK 字节数：%Iu B\r\n",
              st.totalChars, st.nonWsChars, st.cnChars, st.enWords,
              st.digitChars, st.punctChars, st.totalLines, st.nonEmptyLines,
              st.utf8Bytes, st.gbkBytes);
    std::wstring report = buf;
    if (!st.topHanzi.empty()) {
        report += L"\r\n高频汉字 Top 10：\r\n";
        for (size_t i = 0; i < st.topHanzi.size(); ++i) {
            wchar_t item[32];
            wsprintfW(item, L"%c(%Iu)  ", st.topHanzi[i].first, st.topHanzi[i].second);
            report += item;
            if ((i + 1) % 5 == 0) report += L"\r\n";
        }
    }
    if (MessageBoxW(m_hwnd, (report + L"\r\n是否复制统计结果到剪贴板？").c_str(),
                    L"内容统计分析", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        copyTextToClipboard(m_hwnd, report);
    }
}

void MainWindow::onShowToolsMenu() {
    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, IDM_MERGE_FILES, L"多文件合并...");
    AppendMenuW(hMenu, MF_STRING, IDM_SPLIT_FILE, L"大文件拆分（按章节 / 按行数）...");
    RECT rc{};
    GetWindowRect(m_btnTools, &rc);
    TrackPopupMenu(hMenu, TPM_RIGHTALIGN | TPM_TOPALIGN, rc.right, rc.bottom + 2, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);
}

void MainWindow::onMergeFiles() {
    std::vector<wchar_t> buf(65536, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"文本文件 (*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json)\0*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = L"选择要合并的多个文件";
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;

    std::vector<std::wstring> files;
    const wchar_t *p = buf.data();
    std::wstring dir = p;
    p += dir.size() + 1;
    if (*p == L'\0') {
        files.push_back(dir);
    } else {
        while (*p) {
            std::wstring name = p;
            files.push_back(dir + L"\\" + name);
            p += name.size() + 1;
        }
    }
    std::sort(files.begin(), files.end());

    bool addHeader = (MessageBoxW(m_hwnd, L"是否在每个文件内容前插入文件名标题头（=== 文件名 ===）？",
                                  L"多文件合并", MB_YESNO | MB_ICONQUESTION) == IDYES);

    wchar_t outPath[MAX_PATH * 4] = L"merged.txt";
    OPENFILENAMEW sfn{};
    sfn.lStructSize = sizeof(sfn);
    sfn.hwndOwner = m_hwnd;
    sfn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
    sfn.lpstrDefExt = L"txt";
    sfn.lpstrFile = outPath;
    sfn.nMaxFile = _countof(outPath);
    sfn.lpstrTitle = L"保存合并后的文件 (UTF-8)";
    sfn.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&sfn)) return;

    size_t okCount = 0, totalChars = 0;
    std::wstring err;
    if (!tp::mergeFilesToUtf8(files, outPath, addHeader, okCount, totalChars, err)) {
        MessageBoxW(m_hwnd, err.c_str(), L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    wchar_t msg[512];
    wsprintfW(msg, L"已合并 %Iu 个文件（共 %Iu 字）\r\n输出：%s", okCount, totalChars, outPath);
    MessageBoxW(m_hwnd, msg, L"多文件合并完成", MB_OK | MB_ICONINFORMATION);
}

void MainWindow::onSplitFile() {
    wchar_t srcPath[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"文本文件 (*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json)\0*.txt;*.md;*.csv;*.html;*.htm;*.log;*.xml;*.json\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = srcPath;
    ofn.nMaxFile = _countof(srcPath);
    ofn.lpstrTitle = L"选择要拆分的大文件";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;

    int mode = MessageBoxW(m_hwnd,
        L"请选择拆分模式：\r\n\r\n"
        L"【是(Y)】按小说/古籍章节标题自动拆分（第X章/节/回/卷...）\r\n"
        L"【否(N)】按固定行数拆分（每 1000 行一个文件）\r\n"
        L"【取消】退出",
        L"大文件拆分", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (mode == IDCANCEL) return;

    BROWSEINFOW bi{};
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = L"选择拆分输出目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t outDir[MAX_PATH] = {};
    BOOL gotDir = SHGetPathFromIDListW(pidl, outDir);
    CoTaskMemFree(pidl);
    if (!gotDir) return;

    int partCount = 0;
    std::wstring err;
    if (!tp::splitFileToDir(srcPath, outDir, mode == IDYES, 1000, partCount, err)) {
        MessageBoxW(m_hwnd, err.c_str(), L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    wchar_t msg[512];
    wsprintfW(msg, L"拆分完成！共生成 %d 个 UTF-8 文本文件。\r\n输出目录：%s", partCount, outDir);
    MessageBoxW(m_hwnd, msg, L"大文件拆分完成", MB_OK | MB_ICONINFORMATION);
}

void MainWindow::onImportCsr() {
    wchar_t buf[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"规则词库 (*.csr;*.txt;*.tsv)\0*.csr;*.txt;*.tsv\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = _countof(buf);
    ofn.lpstrTitle = L"导入 Calibre .csr 增强词库";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;

    tp::CsrDictionary loaded;
    std::wstring err;
    if (!tp::loadCsrFile(buf, loaded, err)) {
        MessageBoxW(m_hwnd, err.c_str(), L"导入失败", MB_OK | MB_ICONWARNING);
        return;
    }
    m_dict = std::move(loaded);
    updateDictInfo();
    wchar_t msg[256];
    wsprintfW(msg, L"已载入扩展词库：%s（%Iu 条规则，已叠加至内置词库）", m_dict.name.c_str(), m_dict.t2sRules.size());
    m_statusLeft = msg;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onFindNext() {
    std::wstring needle = getControlText(m_txtFind);
    if (needle.empty()) return;

    bool isRegex = (SendMessageW(m_chkRegex, BM_GETCHECK, 0, 0) == BST_CHECKED);
    bool ignoreCase = (SendMessageW(m_chkIgnoreCase, BM_GETCHECK, 0, 0) == BST_CHECKED);
    size_t matchPos = 0, matchLen = 0;
    std::wstring err;

    if (m_largeMode) {
        bool found = tp::findNextMatch(m_largeDoc, needle, m_largeFindCursor, isRegex, ignoreCase, matchPos, matchLen, err);
        if (!err.empty()) {
            MessageBoxW(m_hwnd, err.c_str(), L"正则语法错误", MB_OK | MB_ICONWARNING);
            return;
        }
        if (!found) {
            m_statusLeft = L"未找到匹配内容";
            InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
            return;
        }
        m_largeFindCursor = matchPos + std::max((size_t)1, matchLen);

        // Compute 1-based line number & show a fast context slice around the match
        size_t lineNo = 1;
        for (size_t i = 0; i < matchPos; ++i) {
            if (m_largeDoc[i] == L'\n') lineNo++;
        }
        size_t sliceStart = matchPos;
        size_t backLines = 0;
        size_t backMin = (matchPos > 16000) ? (matchPos - 16000) : 0;
        while (sliceStart > backMin && backLines < 40) {
            sliceStart--;
            if (m_largeDoc[sliceStart] == L'\n') {
                backLines++;
                if (backLines >= 40) { sliceStart++; break; }
            }
        }
        size_t sliceEnd = matchPos + matchLen;
        size_t fwdLines = 0;
        size_t fwdMax = std::min(m_largeDoc.size(), sliceEnd + 40000);
        while (sliceEnd < fwdMax && fwdLines < 120) {
            if (m_largeDoc[sliceEnd] == L'\n') fwdLines++;
            sliceEnd++;
        }

        std::wstring preview(m_largeDoc.data() + sliceStart, sliceEnd - sliceStart);
        setRichEditTextRaw(preview);

        // RichEdit counts CRLF as 1 character for EM_SETSEL
        auto richOffset = [&](size_t rawIdx) {
            size_t cnt = 0;
            for (size_t i = 0; i < rawIdx && i < preview.size(); ++i) {
                if (preview[i] != L'\r') cnt++;
            }
            return cnt;
        };
        size_t selA = richOffset(matchPos - sliceStart);
        size_t selB = richOffset((matchPos - sliceStart) + matchLen);
        SendMessageW(m_editor, EM_SETSEL, (WPARAM)selA, (LPARAM)selB);
        SendMessageW(m_editor, EM_SCROLLCARET, 0, 0);
        SetFocus(m_editor);

        wchar_t st[128];
        wsprintfW(st, L"已定位至第 %Iu 行（按“查找下一个”继续）", lineNo);
        m_statusLeft = st;
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    DWORD selStart = 0, selEnd = 0;
    SendMessageW(m_editor, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    std::wstring edText = readEditorControlText();
    // Convert RichEdit selEnd (CRLF=1) back to raw wstring offset
    size_t rawStart = 0;
    size_t richIdx = 0;
    while (rawStart < edText.size() && richIdx < selEnd) {
        if (edText[rawStart] != L'\r') richIdx++;
        rawStart++;
    }
    bool found = tp::findNextMatch(edText, needle, rawStart, isRegex, ignoreCase, matchPos, matchLen, err);
    if (!err.empty()) {
        MessageBoxW(m_hwnd, err.c_str(), L"正则语法错误", MB_OK | MB_ICONWARNING);
        return;
    }
    if (found) {
        auto toRich = [&](size_t rawIdx) {
            size_t cnt = 0;
            for (size_t i = 0; i < rawIdx && i < edText.size(); ++i) {
                if (edText[i] != L'\r') cnt++;
            }
            return cnt;
        };
        SendMessageW(m_editor, EM_SETSEL, (WPARAM)toRich(matchPos), (LPARAM)toRich(matchPos + matchLen));
        SendMessageW(m_editor, EM_SCROLLCARET, 0, 0);
        SetFocus(m_editor);
    } else {
        m_statusLeft = L"未找到匹配内容";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
    }
}

void MainWindow::onReplaceAll() {
    std::wstring needle = getControlText(m_txtFind);
    if (needle.empty()) {
        m_statusLeft = L"请输入要查找的内容";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    int repCount = 0;
    std::wstring err;
    std::wstring scratch;
    const std::wstring &beforeRef = getFullTextRef(scratch);
    std::wstring after = tp::replaceAllText(beforeRef, needle, getControlText(m_txtReplace),
                                            SendMessageW(m_chkRegex, BM_GETCHECK, 0, 0) == BST_CHECKED,
                                            SendMessageW(m_chkIgnoreCase, BM_GETCHECK, 0, 0) == BST_CHECKED,
                                            repCount, err);
    if (!err.empty()) {
        MessageBoxW(m_hwnd, err.c_str(), L"正则语法错误", MB_OK | MB_ICONWARNING);
        return;
    }
    if (repCount <= 0) {
        m_statusLeft = L"未找到可替换的内容";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
    else pushUndoSnapshot(std::move(scratch));
    setEditorText(std::move(after));
    wchar_t msg[128];
    wsprintfW(msg, L"替换完成，共替换 %d 处", repCount);
    m_statusLeft = msg;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onFilterLines(bool keepMatching) {
    std::wstring pat = getControlText(m_txtFind);
    if (pat.empty()) {
        m_statusLeft = L"请先输入筛选条件";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    std::wstring err;
    std::wstring scratch;
    const std::wstring &beforeRef = getFullTextRef(scratch);
    std::wstring after = tp::filterLines(beforeRef, pat,
                                         SendMessageW(m_chkRegex, BM_GETCHECK, 0, 0) == BST_CHECKED,
                                         SendMessageW(m_chkIgnoreCase, BM_GETCHECK, 0, 0) == BST_CHECKED,
                                         keepMatching, err);
    if (!err.empty()) {
        MessageBoxW(m_hwnd, err.c_str(), L"正则语法错误", MB_OK | MB_ICONWARNING);
        return;
    }
    if (after == beforeRef) {
        m_statusLeft = L"筛选行：内容无变化";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
    else pushUndoSnapshot(std::move(scratch));
    setEditorText(std::move(after));
    m_statusLeft = keepMatching ? L"已保留匹配行" : L"已删除匹配行";
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onCleanBrokenTable() {
    auto t0 = std::chrono::steady_clock::now();
    std::wstring scratch;
    const std::wstring &beforeRef = getFullTextRef(scratch);
    if (beforeRef.empty()) {
        m_statusLeft = L"当前编辑器为空";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }
    size_t beforeChars = 0, beforeLines = 0;
    if (m_largeMode) {
        beforeLines = m_largeLines;
    } else {
        countCharsAndLines(beforeRef, beforeChars, beforeLines);
    }

    tp::CleanTableStats stats{};
    std::wstring after = tp::cleanBrokenTableLines(beforeRef, &stats);
    if (after == beforeRef) {
        m_statusLeft = L"断行清理：未发现断行垃圾";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    size_t afterChars = 0, afterLines = 0;
    countCharsAndLines(after, afterChars, afterLines);
    if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
    else pushUndoSnapshot(std::move(scratch));
    setEditorText(std::move(after));

    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    wchar_t buf[200];
    size_t fixed = stats.totalFixed();
    if (fixed > 0) {
        wsprintfW(buf, L"断行清理完成：共清理 %Iu 个断行（%Iu -> %Iu 行 · %I64d ms）",
                  fixed, beforeLines, afterLines, ms);
    } else {
        wsprintfW(buf, L"断行清理完成：共清理 0 个断行，已规范表格引号/制表符（%I64d ms）", ms);
    }
    m_statusLeft = buf;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}

void MainWindow::onStripControlChars() {
    auto t0 = std::chrono::steady_clock::now();
    std::wstring scratch;
    const std::wstring &beforeRef = getFullTextRef(scratch);
    if (beforeRef.empty()) {
        m_statusLeft = L"当前编辑器为空";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    size_t removed = 0;
    std::wstring after = tp::stripControlChars(beforeRef, &removed);
    if (removed == 0) {
        m_statusLeft = L"去控制字符：未发现非法控制字符";
        InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
        return;
    }

    if (m_largeMode) pushUndoSnapshot(std::move(m_largeDoc));
    else if (!m_rawCtrlDoc.empty()) pushUndoSnapshot(std::move(m_rawCtrlDoc));
    else pushUndoSnapshot(std::move(scratch));
    setEditorText(std::move(after));

    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    wchar_t buf[160];
    wsprintfW(buf, L"去控制字符完成：共清理 %Iu 个非法控制字符（%I64d ms）", removed, ms);
    m_statusLeft = buf;
    InvalidateRect(m_hwnd, &m_rcStatus, FALSE);
}
