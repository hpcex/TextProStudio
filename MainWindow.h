#pragma once

#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include "TextEngine.h"

class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();

    bool create(HINSTANCE hInst, int nCmdShow);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK BtnSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uid, DWORD_PTR ref);
    static LRESULT CALLBACK EditDblClickProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uid, DWORD_PTR ref);
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

    int s(int px) const { return MulDiv(px, m_dpi, 96); }
    void initFonts();
    void destroyFonts();
    void createControls();
    void layoutControls();
    void switchTab(int tabIndex);
    void onPaint(HDC hdc);
    void drawOwnerButton(const DRAWITEMSTRUCT *dis);

    HWND addButton(int id, const wchar_t *text, bool primary = false);
    std::wstring readEditorControlText() const;
    std::wstring getEditorText() const;
    const std::wstring &getFullTextRef(std::wstring &scratch) const;
    void setRichEditTextRaw(const std::wstring &text);
    std::wstring buildLargePreview(const std::wstring &fullText) const;
    void setEditorText(const std::wstring &text);
    void setEditorText(std::wstring &&text);
    std::wstring getControlText(HWND h) const;

    void openFilePath(const std::wstring &path);
    void pushUndoSnapshot();
    void pushUndoSnapshot(std::wstring &&snapshot);
    void applyTransform(const std::wstring &actionName, const std::function<std::wstring(const std::wstring &)> &fn);
    void updateStatusBar(const std::wstring *cachedText = nullptr, size_t *knownChars = nullptr, size_t *knownLines = nullptr);
    void updateDictInfo();
    void updateMatchCount(const std::wstring *cachedText = nullptr);
    tp::Encoding selectedEncoding() const;

    // Command handlers
    void onCommand(int id, int notifyCode, HWND ctrl);
    void onEditorPaste();
    void onOpenFile();
    void onSaveFile();
    void onShowEncodingMenu();
    void onSelectEncoding(tp::Encoding enc);
    void updateEncodingButtonText();
    void onUndo();
    void onShowStats();
    void onShowToolsMenu();
    void onMergeFiles();
    void onSplitFile();
    void onImportCsr();
    void onFindNext();
    void onReplaceAll();
    void onFilterLines(bool keepMatching);
    void onCleanBrokenTable();
    void onStripControlChars();

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    HMODULE m_hRichEdit = nullptr;
    int m_dpi = 96;
    int m_activeTab = 0; // 0 = Convert, 1 = Find & Replace

    // GDI resources
    HFONT m_fontUi = nullptr;
    HFONT m_fontUiBold = nullptr;
    HFONT m_fontSmall = nullptr;
    HFONT m_fontSmallBold = nullptr;
    HFONT m_fontEditor = nullptr;
    HBRUSH m_brWhite = nullptr;
    HBRUSH m_brCanvas = nullptr;
    HBRUSH m_brMintCard = nullptr;
    HBRUSH m_brBlueBox = nullptr;
    HBRUSH m_brIndigoCard = nullptr;

    // Button styling state
    std::unordered_map<int, bool> m_btnPrimary;
    HWND m_hoverBtn = nullptr;

    // Layout rects (drawn in WM_PAINT)
    RECT m_rcHeader{};
    RECT m_rcStatus{};
    RECT m_rcEditorCard{};
    RECT m_rcSidePane{};
    RECT m_rcCard1{};
    RECT m_rcCard2{};
    RECT m_rcReflowBox{};
    RECT m_rcCard3{};
    RECT m_rcCard4{};
    RECT m_rcFrCard1{};
    RECT m_rcFrCard2{};

    // Controls
    HWND m_btnOpen = nullptr, m_btnSave = nullptr, m_btnEncoding = nullptr;
    HWND m_btnUndo = nullptr, m_btnStats = nullptr, m_btnTools = nullptr;
    HWND m_btnPaste = nullptr, m_btnCopyAll = nullptr, m_btnClear = nullptr;
    HWND m_editor = nullptr;

    HWND m_btnTabConvert = nullptr, m_btnTabFind = nullptr;

    // Tab 0 controls
    std::vector<HWND> m_tab0Controls;
    HWND m_btnT2S = nullptr, m_btnS2T = nullptr, m_btnImportCsr = nullptr;
    HWND m_chkQuotes = nullptr, m_lblDict = nullptr;
    HWND m_btnReflow = nullptr;
    HWND m_btnDelEmpty = nullptr, m_btnMergeEmpty = nullptr, m_btnTrimBoth = nullptr;
    HWND m_btnTrimStart = nullptr, m_btnTrimEnd = nullptr, m_btnStripCtrl = nullptr;
    HWND m_btnStripHtml = nullptr, m_btnToLf = nullptr, m_btnToCrlf = nullptr;
    HWND m_btnFullToHalf = nullptr, m_btnHalfToFull = nullptr;
    HWND m_btnEn2Cn = nullptr, m_btnCn2En = nullptr;
    HWND m_btnUpper = nullptr, m_btnLower = nullptr;
    HWND m_btnDedup = nullptr, m_btnSortAsc = nullptr, m_btnSortDesc = nullptr;
    HWND m_btnSortLen = nullptr, m_btnReverse = nullptr, m_btnCleanTable = nullptr;

    // Tab 1 controls
    std::vector<HWND> m_tab1Controls;
    HWND m_txtFind = nullptr, m_txtReplace = nullptr;
    HWND m_chkRegex = nullptr, m_chkIgnoreCase = nullptr;
    HWND m_lblMatch = nullptr;
    HWND m_btnFindNext = nullptr, m_btnReplaceAll = nullptr;
    HWND m_btnKeepLines = nullptr, m_btnDelLines = nullptr;

    // App state
    std::wstring m_currentFilePath;
    std::wstring m_displayFileName = L"未命名.txt";
    std::string m_rawFileBytes;
    tp::Encoding m_currentEncoding = tp::Encoding::Utf8;
    tp::CsrDictionary m_dict;
    std::vector<std::wstring> m_undoStack;
    std::wstring m_statusLeft = L"就绪";
    std::wstring m_statusRight = L"0 字 | 0 行 | UTF-8";
    bool m_updatingEditor = false;

    // Large-file fast mode (full text stays in RAM; RichEdit shows fast preview)
    bool m_largeMode = false;
    std::wstring m_largeDoc;
    size_t m_largeChars = 0;
    size_t m_largeLines = 0;
    size_t m_largeFindCursor = 0;

    // Preserves exact unmangled small text when it contains NUL/VT/FF that RichEdit would alter
    std::wstring m_rawCtrlDoc;
};
