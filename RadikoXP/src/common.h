// 共通ヘッダー。Windows XP (NT 5.1) を対象にする。
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0600
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>

typedef std::vector<unsigned char> Bytes;

// ---- 文字列 ----
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring LoadStr(UINT id);                       // リソースの文字列 (11-12)
std::wstring FormatStr(UINT id, ...);                // リソースの書式文字列 + 可変引数 (%s は wchar_t*)
std::string Trim(const std::string& s);
std::wstring TrimW(const std::wstring& s);
bool StartsWith(const std::string& s, const char* prefix);
std::string ToLower(const std::string& s);
std::string HexRandom(int bytes);                    // lsid などのランダム 16 進

// ---- 時刻 (UNIX 秒、UTC) ----
int64_t NowUtc();
// "yyyyMMddHHmmss" (日本時間) → UTC 秒。失敗時は 0
int64_t ParseJst(const std::string& s);
std::string FormatJst(int64_t utc);                  // UTC 秒 → "yyyyMMddHHmmss" (日本時間)
std::string BroadcastDateOf(int64_t utc);            // radiko の放送日 (5:00 区切り、yyyyMMdd)
// 地域の形式で表示 (11-17)
std::wstring LocalTimeText(int64_t utc);             // 例: 18:00
std::wstring LocalDateText(int64_t utc, bool withDay); // 例: 2025/11/26 (水)
std::wstring TimeRangeText(int64_t start, int64_t end); // 例: 18:00 - 19:00
std::wstring DurationText(int64_t seconds);          // 例: 1:02:03 / 12:34

// ---- その他 ----
std::wstring ExeDir();
void DebugLog(const char* fmt, ...);

// アプリ内で使うウィンドウ メッセージ
enum {
    WM_APP_TASKDONE = WM_APP + 1,   // LPARAM: Task* (ui 側で実行して delete)
    WM_APP_PLAYER   = WM_APP + 2,   // WPARAM: PlayerEvent
    WM_APP_TRAY     = WM_APP + 3,   // 通知領域アイコン
};
