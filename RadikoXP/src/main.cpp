// エントリ ポイント: 単一インスタンス (8-1)、共通コントロール、GDI+、HTTPS の初期化とメッセージ ループ
#include "mainwnd.h"
#include "support.h"
#include "http.h"
#include "resource.h"
#include <objbase.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int nCmdShow)
{
    // 既に起動していれば、そのウィンドウを前面に出して終了する
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"RadikoXP.SingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(MainWindow::kClassName, NULL);
        if (other) {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(GetLastActivePopup(other));
        }
        CloseHandle(mutex);
        return 0;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES | ICC_BAR_CLASSES | ICC_TAB_CLASSES };
    InitCommonControlsEx(&icc);
    Images::Startup();
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    HttpInit(ExeDir() + L"\\cacert.pem");

    int ret = 0;
    {
        MainWindow wnd;
        if (!wnd.Create(nCmdShow)) {
            MessageBoxW(NULL, LoadStr(IDS_ERR_STARTUP).c_str(), LoadStr(IDS_APPNAME).c_str(), MB_ICONERROR);
            ret = 1;
        } else {
            MSG msg;
            while (GetMessageW(&msg, NULL, 0, 0) > 0) {
                if (wnd.PreTranslate(&msg)) continue;
                if (wnd.Hwnd() && TranslateAcceleratorW(wnd.Hwnd(), wnd.Accel(), &msg)) continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            ret = (int)msg.wParam;
        }
    }
    WSACleanup();
    Images::Shutdown();
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return ret;
}
