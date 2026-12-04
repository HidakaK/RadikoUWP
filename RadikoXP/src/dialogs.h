// セカンダリ ウィンドウ: バージョン情報 (モーダル) とプロパティ シート (モードレス: 7-11)
#pragma once
#include "common.h"

struct PropData {
    std::wstring name;          // タイトル バー用 ("○○ のプロパティ")
    std::wstring title, station, time, performer, state, description;
    HBITMAP image = NULL;       // 所有しない (メイン ウィンドウの画像キャッシュ)
};

void ShowAboutDialog(HWND owner);
// 作成したシートのハンドル (失敗時 NULL)。閉じたら ReleasePropertySheet を呼ぶ
HWND ShowPropertySheet(HWND owner, const PropData& data);
void ReleasePropertySheet(HWND sheet);
// 「このヘルプは?」に共通の処理 (WM_HELP / WM_CONTEXTMENU)
bool HandleContextHelp(HWND dlg, UINT msg, WPARAM wp, LPARAM lp);
