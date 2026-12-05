// Windows XP 互換のための置き換え (i686 ビルド専用)。
// mingw-w64 (GCC 13, win32 スレッド モデル) の libgcc は Vista 以降の API
// (条件変数・GetThreadId) を、Mbed TLS は XP の msvcrt.dll に無い vsnprintf_s を
// インポートする。インポートが 1 つでも解決できないと XP では起動できないので、
// インポート アドレス (__imp_ シンボル) をここで先に定義してリンカーにこちらを使わせる。
// 実行時に本物の API があればそれを呼び、無ければ XP で動く代替を使う。
// Visual Studio (v141_xp) のランタイムは XP に対応しているので、mingw-w64 の 32 ビット ビルドだけで使う
#if defined(__MINGW32__) && defined(__i386__)
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>

// 関数内 static はスレッド セーフな初期化ガード (内部で条件変数を使う) を経由し、
// ここから自分自身を呼び直すおそれがあるので、ガード無しのグローバルに解決結果を置く。
// 同時に解決しても同じ値を書くだけなので競合は無害。
static FARPROC Resolve(FARPROC* slot, const char* name)
{
    FARPROC p = *slot;
    if (p == (FARPROC)1) return NULL;
    if (!p) {
        p = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name);
        *slot = p ? p : (FARPROC)1;
    }
    return p;
}
static FARPROC g_init, g_sleep, g_wake, g_wakeAll, g_threadId;

extern "C" {
// 条件変数: このアプリは std::condition_variable を使わないが、libgcc のスレッド層が参照する。
// XP では待機を短い Sleep で代用する (偽の起床は条件変数の仕様で許されている)。
VOID WINAPI XpInitializeConditionVariable(PVOID cv)
{
    VOID (WINAPI* real)(PVOID) = (VOID (WINAPI*)(PVOID))Resolve(&g_init, "InitializeConditionVariable");
    if (real) real(cv); else *(PVOID*)cv = NULL;
}
BOOL WINAPI XpSleepConditionVariableCS(PVOID cv, LPCRITICAL_SECTION cs, DWORD ms)
{
    BOOL (WINAPI* real)(PVOID, LPCRITICAL_SECTION, DWORD) = (BOOL (WINAPI*)(PVOID, LPCRITICAL_SECTION, DWORD))Resolve(&g_sleep, "SleepConditionVariableCS");
    if (real) return real(cv, cs, ms);
    LeaveCriticalSection(cs);
    Sleep(ms == 0 ? 0 : 1);
    EnterCriticalSection(cs);
    return TRUE;
}
VOID WINAPI XpWakeConditionVariable(PVOID cv)
{
    VOID (WINAPI* real)(PVOID) = (VOID (WINAPI*)(PVOID))Resolve(&g_wake, "WakeConditionVariable");
    if (real) real(cv);
}
VOID WINAPI XpWakeAllConditionVariable(PVOID cv)
{
    VOID (WINAPI* real)(PVOID) = (VOID (WINAPI*)(PVOID))Resolve(&g_wakeAll, "WakeAllConditionVariable");
    if (real) real(cv);
}
// GetThreadId (Server 2003 / Vista 以降): XP では現在のスレッドの場合だけ答えられる
DWORD WINAPI XpGetThreadId(HANDLE h)
{
    DWORD (WINAPI* real)(HANDLE) = (DWORD (WINAPI*)(HANDLE))Resolve(&g_threadId, "GetThreadId");
    if (real) return real(h);
    return h == GetCurrentThread() ? GetCurrentThreadId() : 0;
}
// vsnprintf_s(buf, size, _TRUNCATE, ...) と同じ結果: 切り詰めたら -1、必ず終端する
int __cdecl vsnprintf_s(char* buf, size_t size, size_t count, const char* fmt, va_list args)
{
    if (!buf || size == 0 || !fmt) return -1;
    size_t limit = count < size ? count : size - 1;
    int r = _vsnprintf(buf, limit, fmt, args);
    if (r < 0 || (size_t)r >= limit) {
        buf[limit] = 0;
        return -1;
    }
    return r;
}
}

// インポート アドレスの定義 (i686 では C の名前の前に "_" が付き、stdcall は @引数バイト数)
asm(".section .data\n"
    ".p2align 2\n"
    ".globl __imp__InitializeConditionVariable@4\n__imp__InitializeConditionVariable@4: .long _XpInitializeConditionVariable@4\n"
    ".globl __imp__SleepConditionVariableCS@12\n__imp__SleepConditionVariableCS@12: .long _XpSleepConditionVariableCS@12\n"
    ".globl __imp__WakeConditionVariable@4\n__imp__WakeConditionVariable@4: .long _XpWakeConditionVariable@4\n"
    ".globl __imp__WakeAllConditionVariable@4\n__imp__WakeAllConditionVariable@4: .long _XpWakeAllConditionVariable@4\n"
    ".globl __imp__GetThreadId@4\n__imp__GetThreadId@4: .long _XpGetThreadId@4\n"
    ".globl __imp__vsnprintf_s\n__imp__vsnprintf_s: .long _vsnprintf_s\n"
    ".text\n");
#endif // __MINGW32__ && __i386__
