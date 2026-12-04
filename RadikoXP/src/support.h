// 設定 (レジストリ)・画像 (GDI+)・ヘルプ (HTML Help)・バックグラウンド処理
#pragma once
#include "common.h"
#include <functional>

// ---- 設定: HKCU\Software\RadikoXP (8-3) ----
namespace Settings {
    DWORD GetDword(const wchar_t* name, DWORD def);
    void SetDword(const wchar_t* name, DWORD value);
    std::wstring GetString(const wchar_t* name, const std::wstring& def);
    void SetString(const wchar_t* name, const std::wstring& value);
    bool GetBinary(const wchar_t* name, void* data, DWORD size);
    void SetBinary(const wchar_t* name, const void* data, DWORD size);
}

// ---- 画像: PNG/JPEG を GDI+ でデコードして 32bpp DIB にする ----
namespace Images {
    bool Startup();
    void Shutdown();
    // バックグラウンド スレッドから呼べる。失敗時は NULL
    HBITMAP Decode(const Bytes& data);
    // dst に縦横比を保って描画 (中央寄せ)
    void DrawFit(HDC dc, HBITMAP bmp, const RECT& dst);
}

// ---- ヘルプ: HTML Help (hhctrl.ocx を動的に読み込む) ----
namespace Help {
    bool ShowTopic(HWND owner, const wchar_t* topic);       // topic: "intro.htm" など。NULL で目次
    void ShowPopup(HWND owner, UINT stringId, POINT pt);    // このヘルプは? (9-1)
    void Close();
}

// ---- バックグラウンド処理: work() を別スレッドで実行し、done() を UI スレッドで実行 ----
struct Task {
    std::function<void()> work;
    std::function<void()> done;
};
void RunTask(HWND notify, std::function<void()> work, std::function<void()> done);
// WM_APP_TASKDONE の LPARAM を受け取って done() を実行する
void CompleteTask(LPARAM lp);
