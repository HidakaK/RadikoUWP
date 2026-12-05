#include "support.h"
#include <objidl.h>
#include <algorithm>
// Windows SDK の gdiplus.h は min/max マクロを前提にしている。NOMINMAX でマクロを消しているので
// Gdiplus 名前空間に std::min / std::max を入れて補う (mingw の gdiplus.h では不要だが無害)
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <htmlhelp.h>

// ---- 設定 ----
static const wchar_t* kRegKey = L"Software\\RadikoXP";

static HKEY OpenKey(bool write)
{
    HKEY k = NULL;
    if (write) {
        // 既に存在していても失敗しない関数を使う (8-3)
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return NULL;
    } else if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return NULL;
    return k;
}

DWORD Settings::GetDword(const wchar_t* name, DWORD def)
{
    HKEY k = OpenKey(false);
    if (!k) return def;
    DWORD v = def, type = 0, size = sizeof(v);
    if (RegQueryValueExW(k, name, NULL, &type, (BYTE*)&v, &size) != ERROR_SUCCESS || type != REG_DWORD) v = def;
    RegCloseKey(k);
    return v;
}

void Settings::SetDword(const wchar_t* name, DWORD value)
{
    HKEY k = OpenKey(true);
    if (!k) return;
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&value, sizeof(value));
    RegCloseKey(k);
}

std::wstring Settings::GetString(const wchar_t* name, const std::wstring& def)
{
    HKEY k = OpenKey(false);
    if (!k) return def;
    wchar_t buf[1024];
    DWORD type = 0, size = sizeof(buf) - sizeof(wchar_t);
    std::wstring r = def;
    if (RegQueryValueExW(k, name, NULL, &type, (BYTE*)buf, &size) == ERROR_SUCCESS && type == REG_SZ) {
        buf[size / sizeof(wchar_t)] = 0;
        r = buf;
    }
    RegCloseKey(k);
    return r;
}

void Settings::SetString(const wchar_t* name, const std::wstring& value)
{
    HKEY k = OpenKey(true);
    if (!k) return;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

bool Settings::GetBinary(const wchar_t* name, void* data, DWORD size)
{
    HKEY k = OpenKey(false);
    if (!k) return false;
    DWORD type = 0, got = size;
    bool ok = RegQueryValueExW(k, name, NULL, &type, (BYTE*)data, &got) == ERROR_SUCCESS && type == REG_BINARY && got == size;
    RegCloseKey(k);
    return ok;
}

void Settings::SetBinary(const wchar_t* name, const void* data, DWORD size)
{
    HKEY k = OpenKey(true);
    if (!k) return;
    RegSetValueExW(k, name, 0, REG_BINARY, (const BYTE*)data, size);
    RegCloseKey(k);
}

// ---- 画像 ----
static ULONG_PTR g_gdiplusToken = 0;

bool Images::Startup()
{
    Gdiplus::GdiplusStartupInput in;
    return Gdiplus::GdiplusStartup(&g_gdiplusToken, &in, NULL) == Gdiplus::Ok;
}

void Images::Shutdown()
{
    if (g_gdiplusToken) Gdiplus::GdiplusShutdown(g_gdiplusToken);
    g_gdiplusToken = 0;
}

HBITMAP Images::Decode(const Bytes& data)
{
    if (data.empty() || !g_gdiplusToken) return NULL;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!mem) return NULL;
    memcpy(GlobalLock(mem), &data[0], data.size());
    GlobalUnlock(mem);
    IStream* stream = NULL;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) != S_OK) { GlobalFree(mem); return NULL; }
    HBITMAP result = NULL;
    {
        Gdiplus::Bitmap bmp(stream, FALSE);
        if (bmp.GetLastStatus() == Gdiplus::Ok) {
            // 透明部分はウィンドウの背景色で塗る (配色の変更に追従させるため描画時の色を使う)
            COLORREF bg = GetSysColor(COLOR_WINDOW);
            bmp.GetHBITMAP(Gdiplus::Color(GetRValue(bg), GetGValue(bg), GetBValue(bg)), &result);
        }
    }
    stream->Release();
    return result;
}

void Images::DrawFit(HDC dc, HBITMAP bmp, const RECT& dst)
{
    if (!bmp) return;
    BITMAP bm;
    GetObject(bmp, sizeof(bm), &bm);
    int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (bm.bmWidth <= 0 || bm.bmHeight <= 0 || dw <= 0 || dh <= 0) return;
    int w = dw, h = MulDiv(bm.bmHeight, dw, bm.bmWidth);
    if (h > dh) { h = dh; w = MulDiv(bm.bmWidth, dh, bm.bmHeight); }
    int x = dst.left + (dw - w) / 2, y = dst.top + (dh - h) / 2;
    HDC mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, bmp);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    StretchBlt(dc, x, y, w, h, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

// ---- ヘルプ ----
typedef HWND (WINAPI* HtmlHelpWFn)(HWND, LPCWSTR, UINT, DWORD_PTR);
static HtmlHelpWFn g_htmlHelp = NULL;
static bool g_htmlHelpTried = false;

static HtmlHelpWFn HH()
{
    if (!g_htmlHelpTried) {
        g_htmlHelpTried = true;
        HMODULE m = LoadLibraryW(L"hhctrl.ocx");
        if (m) g_htmlHelp = (HtmlHelpWFn)GetProcAddress(m, "HtmlHelpW");
    }
    return g_htmlHelp;
}

static std::wstring ChmPath()
{
    return ExeDir() + L"\\radiko.chm";
}

bool Help::ShowTopic(HWND owner, const wchar_t* topic)
{
    std::wstring path = ChmPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES || !HH()) return false;
    if (topic) path += std::wstring(L"::/") + topic;
    return HH()(owner, path.c_str(), topic ? HH_DISPLAY_TOPIC : HH_DISPLAY_TOC, 0) != NULL;
}

void Help::ShowPopup(HWND owner, UINT stringId, POINT pt)
{
    if (!HH() || LoadStr(stringId).empty()) return;
    HH_POPUP pop = { 0 };
    pop.cbStruct = sizeof(pop);
    pop.hinst = GetModuleHandleW(NULL);
    pop.idString = stringId;
    pop.pt = pt;
    pop.clrForeground = (COLORREF)-1;    // システムの色
    pop.clrBackground = (COLORREF)-1;
    pop.rcMargins.left = pop.rcMargins.top = pop.rcMargins.right = pop.rcMargins.bottom = -1;
    HH()(owner, NULL, HH_DISPLAY_TEXT_POPUP, (DWORD_PTR)&pop);
}

void Help::Close()
{
    if (g_htmlHelp) g_htmlHelp(NULL, NULL, HH_CLOSE_ALL, 0);
}

// ---- バックグラウンド処理 ----
static DWORD WINAPI TaskThread(LPVOID p)
{
    std::pair<HWND, Task*>* a = (std::pair<HWND, Task*>*)p;
    if (a->second->work) a->second->work();
    if (!PostMessageW(a->first, WM_APP_TASKDONE, 0, (LPARAM)a->second)) delete a->second;
    delete a;
    return 0;
}

void RunTask(HWND notify, std::function<void()> work, std::function<void()> done)
{
    Task* t = new Task();
    t->work = work;
    t->done = done;
    std::pair<HWND, Task*>* a = new std::pair<HWND, Task*>(notify, t);
    HANDLE h = CreateThread(NULL, 0, TaskThread, a, 0, NULL);
    if (h) CloseHandle(h);
    else { delete t; delete a; }
}

void CompleteTask(LPARAM lp)
{
    Task* t = (Task*)lp;
    if (t->done) t->done();
    delete t;
}
