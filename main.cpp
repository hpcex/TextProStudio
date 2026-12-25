#define NOMINMAX
#include <algorithm>
using std::min;
using std::max;
#include <windows.h>
#include <commctrl.h>
#include <gdiplus.h>
#include "MainWindow.h"

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);

    int exitCode = 0;
    {
        MainWindow wnd;
        if (wnd.create(hInst, nCmdShow)) {
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            exitCode = (int)msg.wParam;
        }
    }

    Gdiplus::GdiplusShutdown(gdiToken);
    CoUninitialize();
    return exitCode;
}
