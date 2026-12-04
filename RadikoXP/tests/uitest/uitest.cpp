// radiko XP クライアントの UI テスト ドライバー。
// 起動中の RadikoXP のウィンドウを外部から操作し、ガイドライン (docs/guideline-checklist.md) の
// 確認できる項目を検査して、結果を report.txt に、各段階の画面を shot_*.bmp に書き出す。
//   uitest.exe <RadikoXP.exe のパス> <出力ディレクトリ> [scenario...]
// scenario を省略するとすべて実行する。
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <set>
#include <map>
#include "../../src/resource.h"

static std::wstring g_out;
static FILE* g_report;
static int g_pass, g_fail;
static HWND g_main;
static HANDLE g_proc;
static HMODULE g_res;          // 文字列リソースを読むため exe をデータとして読み込む
static int g_baseX = 6, g_baseY = 12;
static std::wstring g_exe;

static std::string U8(const std::wstring& w)
{
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

static void Log(const wchar_t* fmt, ...)
{
    wchar_t buf[2048];
    va_list a;
    va_start(a, fmt);
    _vsnwprintf(buf, 2047, fmt, a);
    va_end(a);
    buf[2047] = 0;
    fprintf(g_report, "%s\n", U8(buf).c_str());
    fflush(g_report);
}

static void Check(bool ok, const wchar_t* id, const std::wstring& what)
{
    (ok ? g_pass : g_fail)++;
    Log(L"[%s] %s %s", ok ? L"PASS" : L"FAIL", id, what.c_str());
}

static std::wstring Str(UINT id)
{
    wchar_t buf[2048];
    int n = LoadStringW(g_res, id, buf, 2048);
    return n > 0 ? std::wstring(buf, n) : std::wstring();
}

static int DluX(int d) { return MulDiv(d, g_baseX, 4); }
static int DluY(int d) { return MulDiv(d, g_baseY, 8); }

static void Pump(int ms)
{
    DWORD end = GetTickCount() + ms;
    while ((int)(end - GetTickCount()) > 0) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(20);
    }
}

// ---------------------------------------------------------------- 他プロセスのメモリ

struct Remote {
    void* p;
    size_t size;
    explicit Remote(size_t n) : size(n) { p = VirtualAllocEx(g_proc, NULL, n, MEM_COMMIT, PAGE_READWRITE); }
    ~Remote() { if (p) VirtualFreeEx(g_proc, p, 0, MEM_RELEASE); }
    void Write(const void* d, size_t n, size_t off = 0) { WriteProcessMemory(g_proc, (char*)p + off, d, n, NULL); }
    void Read(void* d, size_t n, size_t off = 0) { ReadProcessMemory(g_proc, (char*)p + off, d, n, NULL); }
    char* At(size_t off) { return (char*)p + off; }
};

static std::wstring Text(HWND h)
{
    wchar_t buf[4096] = { 0 };
    SendMessageTimeoutW(h, WM_GETTEXT, 4096, (LPARAM)buf, SMTO_ABORTIFHUNG, 3000, NULL);
    return buf;
}

static std::wstring ListText(HWND list, int row, int col)
{
    Remote r(sizeof(LVITEMW) + 1024);
    LVITEMW it = { 0 };
    it.iSubItem = col;
    it.cchTextMax = 500;
    it.pszText = (LPWSTR)r.At(sizeof(LVITEMW));
    r.Write(&it, sizeof(it));
    int n = (int)SendMessageW(list, LVM_GETITEMTEXTW, row, (LPARAM)r.p);
    wchar_t buf[512] = { 0 };
    r.Read(buf, 1000, sizeof(LVITEMW));
    return std::wstring(buf, n > 0 ? n : 0);
}

static void ListSelect(HWND list, int row)
{
    Remote r(sizeof(LVITEMW));
    LVITEMW it = { 0 };
    it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    it.state = LVIS_SELECTED | LVIS_FOCUSED;
    r.Write(&it, sizeof(it));
    SendMessageW(list, LVM_SETITEMSTATE, row, (LPARAM)r.p);
    SendMessageW(list, LVM_ENSUREVISIBLE, row, FALSE);
}

static int ListCount(HWND list) { return (int)SendMessageW(list, LVM_GETITEMCOUNT, 0, 0); }
static int ListSelected(HWND list) { return (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED); }

static std::wstring TreeText(HWND tree, HTREEITEM h)
{
    Remote r(sizeof(TVITEMW) + 1024);
    TVITEMW it = { 0 };
    it.mask = TVIF_TEXT;
    it.hItem = h;
    it.cchTextMax = 500;
    it.pszText = (LPWSTR)r.At(sizeof(TVITEMW));
    r.Write(&it, sizeof(it));
    SendMessageW(tree, TVM_GETITEMW, 0, (LPARAM)r.p);
    wchar_t buf[512] = { 0 };
    r.Read(buf, 1000, sizeof(TVITEMW));
    return buf;
}

static HTREEITEM TreeNext(HWND tree, HTREEITEM h, UINT flag) { return (HTREEITEM)SendMessageW(tree, TVM_GETNEXTITEM, flag, (LPARAM)h); }

static std::wstring StatusText(HWND status, int part)
{
    // 単純モードの文字は 255 で読めない実装があるので 0 でも試す
    if (part == SB_SIMPLEID) {
        std::wstring t;
        {
            Remote r(2048);
            SendMessageW(status, SB_GETTEXTW, SB_SIMPLEID, (LPARAM)r.p);
            wchar_t buf[1024] = { 0 };
            r.Read(buf, 2046);
            t = buf;
        }
        if (!t.empty()) return t;
        part = 0;
    }
    Remote r(2048);
    SendMessageW(status, SB_GETTEXTW, part, (LPARAM)r.p);
    wchar_t buf[1024] = { 0 };
    r.Read(buf, 2046);
    return buf;
}

static HWND Ctl(int id) { return GetDlgItem(g_main, id); }

// 予期しないメッセージ ボックス (エラー表示) を検出して閉じる。閉じた数を返す
static int DismissMessageBoxes(const wchar_t* where)
{
    int n = 0;
    for (int tries = 0; tries < 5; tries++) {
        HWND box = NULL;
        DWORD pid = 0;
        GetWindowThreadProcessId(g_main, &pid);
        for (HWND h = FindWindowW(L"#32770", NULL); h; h = FindWindowExW(NULL, h, L"#32770", NULL)) {
            DWORD p2 = 0;
            GetWindowThreadProcessId(h, &p2);
            if (p2 == pid && IsWindowVisible(h) && GetDlgItem(h, 0xFFFF)) { box = h; break; }
        }
        if (!box) break;
        wchar_t msg[1024] = { 0 };
        GetDlgItemTextW(box, 0xFFFF, msg, 1024);
        fprintf(g_report, "  メッセージ ボックス (%s): %s\n", U8(where).c_str(), U8(msg).c_str());
        PostMessageW(box, WM_COMMAND, IDOK, 0);
        PostMessageW(box, WM_COMMAND, IDCANCEL, 0);
        Sleep(300);
        n++;
    }
    return n;
}

static HWND FocusOf(HWND w)
{
    GUITHREADINFO gi = { sizeof(gi) };
    GetGUIThreadInfo(GetWindowThreadProcessId(w, NULL), &gi);
    return gi.hwndFocus;
}

static std::wstring Name(HWND h)
{
    if (!h) return L"(なし)";
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    int id = GetDlgCtrlID(h);
    std::wstring t = Text(h);
    if (t.size() > 20) t = t.substr(0, 20);
    wchar_t buf[200];
    swprintf(buf, 200, L"%s#%d\"%s\"", cls, id, t.c_str());
    return buf;
}

// 条件が満たされるまで待つ
template <typename F> static bool WaitFor(F f, int ms)
{
    DWORD end = GetTickCount() + ms;
    do {
        if (f()) return true;
        Pump(100);
    } while ((int)(end - GetTickCount()) > 0);
    return f();
}

// ---------------------------------------------------------------- 入力と画面

static void Key(WORD vk, bool down)
{
    INPUT in = { 0 };
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(in));
}

static void Press(WORD vk, WORD mod1 = 0, WORD mod2 = 0)
{
    if (mod1) Key(mod1, true);
    if (mod2) Key(mod2, true);
    Key(vk, true);
    Key(vk, false);
    if (mod2) Key(mod2, false);
    if (mod1) Key(mod1, false);
    Pump(250);
}

static void Activate(HWND w)
{
    SetForegroundWindow(w);
    Pump(200);
}

static void Shot(const wchar_t* name, HWND w = NULL)
{
    RECT r;
    if (w) GetWindowRect(w, &r);
    else { r.left = r.top = 0; r.right = GetSystemMetrics(SM_CXSCREEN); r.bottom = GetSystemMetrics(SM_CYSCREEN); }
    int cx = r.right - r.left, cy = r.bottom - r.top;
    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = cx;
    bi.bmiHeader.biHeight = cy;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, cx, cy, screen, r.left, r.top, SRCCOPY);
    SelectObject(mem, old);
    int stride = ((cx * 3) + 3) & ~3;
    BITMAPFILEHEADER fh = { 0 };
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader);
    fh.bfSize = fh.bfOffBits + stride * cy;
    std::wstring path = g_out + L"\\shot_" + name + L".bmp";
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (f) {
        fwrite(&fh, sizeof(fh), 1, f);
        fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, f);
        fwrite(bits, stride * cy, 1, f);
        fclose(f);
    }
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
    Log(L"  (画面: shot_%s.bmp)", name);
}

// ---------------------------------------------------------------- 共通の検査

static RECT ClientRectOf(HWND parent, HWND child)
{
    RECT r;
    GetWindowRect(child, &r);
    MapWindowPoints(NULL, parent, (POINT*)&r, 2);
    return r;
}

static std::vector<HWND> VisibleChildren(HWND parent)
{
    std::vector<HWND> v;
    for (HWND c = GetWindow(parent, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        if (IsWindowVisible(c)) v.push_back(c);
    return v;
}

// アクセス キー: "(&X)" または "&X" の X
static wchar_t AccessKey(const std::wstring& s)
{
    for (size_t i = 0; i + 1 < s.size(); i++) {
        if (s[i] == L'&') {
            if (s[i + 1] == L'&') { i++; continue; }
            return (wchar_t)towupper(s[i + 1]);
        }
    }
    return 0;
}

static void CheckNoOverlap(HWND parent, const wchar_t* id)
{
    std::vector<HWND> v = VisibleChildren(parent);
    RECT client;
    GetClientRect(parent, &client);
    int bad = 0;
    for (size_t i = 0; i < v.size(); i++) {
        RECT a = ClientRectOf(parent, v[i]);
        if (a.right - a.left <= 0 || a.bottom - a.top <= 0) { Log(L"  大きさが 0: %s", Name(v[i]).c_str()); bad++; continue; }
        if (a.left < 0 || a.top < 0 || a.right > client.right || a.bottom > client.bottom) {
            Log(L"  クライアント領域の外: %s (%d,%d)-(%d,%d)", Name(v[i]).c_str(), a.left, a.top, a.right, a.bottom);
            bad++;
        }
        for (size_t j = i + 1; j < v.size(); j++) {
            RECT b = ClientRectOf(parent, v[j]), x;
            if (IntersectRect(&x, &a, &b)) { Log(L"  重なり: %s と %s", Name(v[i]).c_str(), Name(v[j]).c_str()); bad++; }
        }
    }
    Check(bad == 0, id, L"コントロールが重ならず、クライアント領域に収まる (10-23)");
}

// ---------------------------------------------------------------- シナリオ

static void TestLayout()
{
    Log(L"== レイアウト ==");
    CheckNoOverlap(g_main, L"L-1");
    // 外側の余白 7 DLU (10-23)
    RECT tree = ClientRectOf(g_main, Ctl(IDC_TREE)), client, list = ClientRectOf(g_main, Ctl(IDC_LIST));
    GetClientRect(g_main, &client);
    Check(abs(tree.left - DluX(7)) <= 1, L"L-2", L"左の余白が 7 DLU (" + std::to_wstring(tree.left) + L"px)");
    Check(abs(client.right - list.right - DluX(7)) <= 1, L"L-3", L"右の余白が 7 DLU");
    // ラベルとコントロールの間 3 DLU (10-23)
    RECT tl = ClientRectOf(g_main, Ctl(IDC_TREE_LABEL));
    Check(abs(tree.top - tl.bottom - DluY(3)) <= 1, L"L-4", L"ラベルとコントロールの間が 3 DLU");
    // ボタンの大きさ 50x14 DLU (10-21)
    RECT bp = ClientRectOf(g_main, Ctl(IDC_BTN_PLAY)), bs = ClientRectOf(g_main, Ctl(IDC_BTN_STOP));
    Check(abs(bp.right - bp.left - DluX(50)) <= 1 && abs(bp.bottom - bp.top - DluY(14)) <= 1, L"L-5", L"ボタンが 50x14 DLU");
    // 関連するボタンの間 4 DLU (10-23)
    Check(abs(bs.left - bp.right - DluX(4)) <= 1, L"L-6", L"並んだボタンの間が 4 DLU");
    // ボタンの横のラベルは上端から 3 DLU 下 (文字の基準をそろえる)
    RECT pl = ClientRectOf(g_main, Ctl(IDC_POS_LABEL)), pos = ClientRectOf(g_main, Ctl(IDC_POS));
    RECT vl = ClientRectOf(g_main, Ctl(IDC_VOL_LABEL));
    Check(abs(pl.top - pos.top - DluY(3)) <= 1 && abs(vl.top - bp.top - DluY(3)) <= 1, L"L-7",
          L"コントロール横のラベルが上端から 3 DLU 下でそろう (10-23)");
    Check(pos.bottom <= bp.top - DluY(4) + 1, L"L-7b", L"再生位置の段とボタンの段の間が 4 DLU");
    // すべてのコントロールにラベル (11-3)
    struct LC { int label, ctl; } lcs[] = { { IDC_TREE_LABEL, IDC_TREE }, { IDC_LIST_LABEL, IDC_LIST }, { IDC_INFO_LABEL, IDC_INFO },
                                            { IDC_POS_LABEL, IDC_POS }, { IDC_VOL_LABEL, IDC_VOL } };
    bool labels = true;
    for (size_t i = 0; i < sizeof(lcs) / sizeof(lcs[0]); i++) {
        std::wstring t = Text(Ctl(lcs[i].label));
        if (t.empty() || t[t.size() - 1] != L':' || !AccessKey(t)) { labels = false; Log(L"  ラベル不備: %s", t.c_str()); }
    }
    Check(labels, L"L-8", L"入力コントロールにアクセス キー付き・コロン付きのラベル (11-3, 11-18)");
    // ウィンドウの最小サイズで崩れない
    RECT saved;
    GetWindowRect(g_main, &saved);
    SetWindowPos(g_main, NULL, 0, 0, 100, 100, SWP_NOMOVE | SWP_NOZORDER);
    Pump(500);
    RECT w;
    GetWindowRect(g_main, &w);
    Check(w.right - w.left >= DluX(320) - 2, L"L-9", L"最小の大きさが制限される (" + std::to_wstring(w.right - w.left) + L"px)");
    CheckNoOverlap(g_main, L"L-10");
    Shot(L"layout_min", g_main);
    // 640x480 の画面に収まる初期サイズ (10-21)
    SetWindowPos(g_main, NULL, saved.left, saved.top, saved.right - saved.left, saved.bottom - saved.top, SWP_NOZORDER);
    Pump(500);
    CheckNoOverlap(g_main, L"L-11");
    GetWindowRect(g_main, &w);
    Log(L"  ウィンドウ: %dx%d px", w.right - w.left, w.bottom - w.top);
}

static void CheckMenu(HMENU m, const std::wstring& path, int& bad, int& noHelp, bool top)
{
    int n = GetMenuItemCount(m);
    std::map<wchar_t, std::wstring> keys;
    for (int i = 0; i < n; i++) {
        wchar_t buf[256] = { 0 };
        MENUITEMINFOW mi = { sizeof(mi) };
        mi.fMask = MIIM_STRING | MIIM_FTYPE | MIIM_ID | MIIM_SUBMENU;
        mi.dwTypeData = buf;
        mi.cch = 255;
        GetMenuItemInfoW(m, i, TRUE, &mi);
        if (mi.fType & MFT_SEPARATOR) {
            if (i == 0 || i == n - 1) { Log(L"  区切りが端にある: %s", path.c_str()); bad++; }
            continue;
        }
        std::wstring t = buf;
        std::wstring label = t.substr(0, t.find(L'\t'));
        wchar_t k = AccessKey(label);
        if (!k) { Log(L"  アクセス キーが無い: %s > %s", path.c_str(), t.c_str()); bad++; }
        else if (keys.count(k)) { Log(L"  アクセス キー %c が重複: %s > %s / %s", k, path.c_str(), keys[k].c_str(), t.c_str()); bad++; }
        else keys[k] = t;
        // 日本語は末尾の "(&X)" 形式 (11-18)
        size_t amp = label.find(L"(&");
        bool ascii = true;
        for (size_t c = 0; c < label.size(); c++) if (label[c] > 0x7F) ascii = false;
        if (!ascii && (amp == std::wstring::npos || label.find(L')', amp) == std::wstring::npos)) {
            Log(L"  日本語の項目のアクセス キーが括弧形式でない: %s", t.c_str());
            bad++;
        }
        // 省略記号は追加の入力が必要な項目だけ (6-13)。この製品には該当しない
        if (label.find(L"...") != std::wstring::npos) { Log(L"  不要な省略記号: %s", t.c_str()); bad++; }
        if (mi.hSubMenu) CheckMenu(mi.hSubMenu, path + L" > " + label, bad, noHelp, false);
        else if (!top && Str(IDS_MENUHELP_BASE + mi.wID).empty()) { Log(L"  ステータス バーの説明が無い: %s", t.c_str()); noHelp++; }
    }
}

static void TestMenus()
{
    Log(L"== メニュー ==");
    int bad = 0, noHelp = 0;
    CheckMenu(GetMenu(g_main), L"メニュー バー", bad, noHelp, true);
    Check(bad == 0, L"M-1", L"メニューのアクセス キーが一意で日本語形式、省略記号の誤用なし (6-13, 11-18, 12-3)");
    Check(noHelp == 0, L"M-2", L"すべてのコマンドにステータス バーの説明がある (9-4)");
    HMENU pops = LoadMenuW(g_res, MAKEINTRESOURCEW(IDR_POPUPS));
    bad = noHelp = 0;
    for (int i = 0; i < GetMenuItemCount(pops); i++) CheckMenu(GetSubMenu(pops, i), L"ショートカット メニュー " + std::to_wstring(i), bad, noHelp, false);
    Check(bad == 0, L"M-3", L"ショートカット メニューのアクセス キーが一意");
    // ショートカット メニューにはショートカット キーを表示しない (6-7)
    bool tabs = false;
    for (int i = 0; i < GetMenuItemCount(pops); i++) {
        HMENU s = GetSubMenu(pops, i);
        for (int j = 0; j < GetMenuItemCount(s); j++) {
            wchar_t buf[256] = { 0 };
            GetMenuStringW(s, j, buf, 256, MF_BYPOSITION);
            if (wcschr(buf, L'\t')) tabs = true;
        }
    }
    Check(!tabs, L"M-4", L"ショートカット メニューにショートカット キーを表示しない (6-7)");
    DestroyMenu(pops);

    // コントロールのアクセス キーがメニュー バーと重ならない
    std::set<wchar_t> menuKeys;
    HMENU bar = GetMenu(g_main);
    for (int i = 0; i < GetMenuItemCount(bar); i++) {
        wchar_t buf[128] = { 0 };
        GetMenuStringW(bar, i, buf, 128, MF_BYPOSITION);
        menuKeys.insert(AccessKey(buf));
    }
    int ids[] = { IDC_TREE_LABEL, IDC_LIST_LABEL, IDC_INFO_LABEL, IDC_POS_LABEL, IDC_VOL_LABEL, IDC_BTN_PLAY, IDC_BTN_STOP };
    std::map<wchar_t, int> ctlKeys;
    bool ok = true;
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        wchar_t k = AccessKey(Text(Ctl(ids[i])));
        if (menuKeys.count(k) || ctlKeys.count(k)) { ok = false; Log(L"  重複したアクセス キー %c: %s", k, Text(Ctl(ids[i])).c_str()); }
        ctlKeys[k] = ids[i];
    }
    Check(ok, L"M-5", L"コントロールのアクセス キーが一意でメニュー バーと重ならない");

    // メニュー項目を選ぶとステータス バーに説明 (9-4)
    SendMessageW(g_main, WM_MENUSELECT, MAKEWPARAM(ID_VIEW_REFRESH, MF_HILITE), (LPARAM)bar);
    Pump(200);
    std::wstring st = StatusText(Ctl(IDC_STATUS), SB_SIMPLEID);
    Check(st == Str(IDS_MENUHELP_BASE + ID_VIEW_REFRESH), L"M-6", L"メニュー項目の説明がステータス バーに出る: " + st);
    SendMessageW(g_main, WM_MENUSELECT, MAKEWPARAM(ID_PLAY_STOP, MF_HILITE | MF_GRAYED), (LPARAM)bar);
    Pump(200);
    st = StatusText(Ctl(IDC_STATUS), SB_SIMPLEID);
    Check(st == Str(IDS_MENUWHY_BASE + ID_PLAY_STOP), L"M-7", L"使えない項目は理由を表示: " + st);
    SendMessageW(g_main, WM_MENUSELECT, MAKEWPARAM(0, 0xFFFF), 0);
    Pump(100);

    // メニューを実際に開いた画面
    Activate(g_main);
    Press(VK_MENU);
    Press(L'P');
    Pump(300);
    Shot(L"menu_play");
    Press(VK_ESCAPE);
    Press(VK_ESCAPE);
    Press(VK_MENU);
    Press(L'V');
    Pump(300);
    Shot(L"menu_view");
    Press(VK_ESCAPE);
    Press(VK_ESCAPE);
}

static void TestKeyboard()
{
    Log(L"== キーボード ==");
    Activate(g_main);
    // TAB 順 (1-3): ツリー → 一覧 → 詳細 → 再生 → 音量
    SetFocus(NULL);
    Press(L'T', VK_MENU);   // Alt+T: ツリー
    Check(FocusOf(g_main) == Ctl(IDC_TREE), L"K-1", L"Alt+T でツリーへ移動 (11-3)");
    std::vector<HWND> order;
    for (int i = 0; i < 7; i++) {
        order.push_back(FocusOf(g_main));
        Press(VK_TAB);
    }
    std::wstring seq;
    for (size_t i = 0; i < order.size(); i++) seq += Name(order[i]) + L" → ";
    Log(L"  TAB 順: %s", seq.c_str());
    bool ok = order.size() >= 5 && order[0] == Ctl(IDC_TREE) && order[1] == Ctl(IDC_LIST) && order[2] == Ctl(IDC_INFO);
    bool cycles = false;
    for (size_t i = 1; i < order.size(); i++) if (order[i] == Ctl(IDC_TREE)) cycles = true;
    Check(ok && cycles, L"K-2", L"TAB で左から右・上から下の順に移動し、一周する (1-3)");
    // SHIFT+TAB で逆順
    SendMessageW(Ctl(IDC_LIST), WM_SETFOCUS, 0, 0);
    Press(L'I', VK_MENU);
    Press(VK_TAB, VK_SHIFT);
    Check(FocusOf(g_main) == Ctl(IDC_TREE), L"K-3", L"SHIFT+TAB で逆順に移動");
    // F6 でペイン移動 (8-1)
    Press(VK_F6);
    Check(FocusOf(g_main) == Ctl(IDC_LIST), L"K-4", L"F6 で次のペインへ移動");
    Press(VK_F6, VK_SHIFT);
    Check(FocusOf(g_main) == Ctl(IDC_TREE), L"K-5", L"SHIFT+F6 で前のペインへ移動");
    // アクセス キー
    Press(L'D', VK_MENU);
    Check(FocusOf(g_main) == Ctl(IDC_INFO), L"K-6", L"Alt+D で詳細へ移動");
    Press(L'U', VK_MENU);
    Check(FocusOf(g_main) == Ctl(IDC_VOL), L"K-7", L"Alt+U で音量へ移動");
    int v0 = (int)SendMessageW(Ctl(IDC_VOL), TBM_GETPOS, 0, 0);
    Press(VK_LEFT);
    Press(VK_LEFT);
    int v1 = (int)SendMessageW(Ctl(IDC_VOL), TBM_GETPOS, 0, 0);
    Check(v1 < v0, L"K-8", L"矢印キーで音量を変えられる (" + std::to_wstring(v0) + L" → " + std::to_wstring(v1) + L")");
    Press(VK_RIGHT);
    Press(VK_RIGHT);
    // フォーカスを表示 (キーボード操作後はフォーカスの枠が見える)
    Press(L'I', VK_MENU);
    Shot(L"keyboard_focus", g_main);
    // 分割 (5-13): 表示 > 分割 → 矢印 → Enter
    RECT t0 = ClientRectOf(g_main, Ctl(IDC_TREE));
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_SPLIT, 0);
    Pump(300);
    for (int i = 0; i < 5; i++) Press(VK_RIGHT);
    Press(VK_RETURN);
    RECT t1 = ClientRectOf(g_main, Ctl(IDC_TREE));
    Check(t1.right - t0.right > DluX(10), L"K-9", L"キーボードで分割位置を変えられる (" + std::to_wstring(t0.right) + L" → " + std::to_wstring(t1.right) + L")");
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_SPLIT, 0);
    Pump(300);
    for (int i = 0; i < 3; i++) Press(VK_LEFT);
    Press(VK_ESCAPE);
    RECT t2 = ClientRectOf(g_main, Ctl(IDC_TREE));
    Check(t2.right == t1.right, L"K-10", L"Esc で分割の変更を取り消せる");
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_SPLIT, 0);
    Pump(300);
    for (int i = 0; i < 5; i++) Press(VK_LEFT);
    Press(VK_RETURN);
    // Shift+F10 でショートカット メニュー (6-8)
    Press(L'I', VK_MENU);
    ListSelect(Ctl(IDC_LIST), 0);
    Press(VK_F10, VK_SHIFT);
    Pump(300);
    HWND pop = FindWindowW(L"#32768", NULL);
    Check(pop && IsWindowVisible(pop), L"K-11", L"SHIFT+F10 でショートカット メニューを開ける (6-8)");
    Shot(L"context_menu");
    Press(VK_ESCAPE);
}

static void TestLive()
{
    Log(L"== ライブ再生 ==");
    HWND list = Ctl(IDC_LIST), status = Ctl(IDC_STATUS);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_LIVE, 0);
    Pump(300);
    Check(WaitFor([&] { return ListCount(list) >= 3; }, 15000), L"P-1", L"放送局の一覧が表示される (" + std::to_wstring(ListCount(list)) + L" 局)");
    std::wstring col1 = ListText(list, 0, 1);
    Check(!col1.empty(), L"P-2", L"放送中の番組名が表示される: " + col1);
    ListSelect(list, 1);
    Pump(200);
    std::wstring info = Text(Ctl(IDC_INFO));
    Check(info.find(ListText(list, 1, 1)) != std::wstring::npos, L"P-3", L"選んだ局の詳細が表示される");
    Check(!IsWindowEnabled(Ctl(IDC_BTN_STOP)), L"P-4", L"停止中は [停止] が無効 (6-10)");
    std::wstring station = ListText(list, 1, 0);
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);
    bool titled = WaitFor([&] { return Text(g_main) == L"radiko - " + station; }, 5000);
    Check(titled, L"P-5", L"タイトル バーが「radiko - 局名」になる (5-3): " + Text(g_main));
    bool playing = WaitFor([&] { return StatusText(status, 0).find(L"再生中") == 0; }, 20000);
    Check(playing, L"P-6", L"ステータス バーに再生状態が出る: " + StatusText(status, 0));
    Check(ListText(list, 1, 3) == Str(IDS_STATE_PLAYING), L"P-7", L"再生中の局を文字でも示す (10-1): " + ListText(list, 1, 3));
    Check(IsWindowEnabled(Ctl(IDC_BTN_STOP)), L"P-8", L"再生中は [停止] が有効");
    Check(!IsWindowEnabled(Ctl(IDC_POS)), L"P-9", L"ライブでは再生位置を変えられない");
    Shot(L"live_playing", g_main);
    // 別の局へ切り替え
    ListSelect(list, 0);
    std::wstring st0 = ListText(list, 0, 0);
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);
    Check(WaitFor([&] { return Text(g_main) == L"radiko - " + st0; }, 5000), L"P-10", L"別の局に切り替えられる");
    WaitFor([&] { return StatusText(status, 0).find(L"再生中") == 0; }, 20000);
    Pump(3000);
    Check(StatusText(status, 0).find(L"再生中") == 0, L"P-11", L"数秒後も再生が続く: " + StatusText(status, 0));
    SendMessageW(Ctl(IDC_BTN_STOP), BM_CLICK, 0, 0);
    Check(WaitFor([&] { return Text(g_main) == L"radiko"; }, 5000), L"P-12", L"停止するとタイトルが戻る");
    Check(GetFocus() != Ctl(IDC_BTN_STOP), L"P-13", L"無効になったボタンにフォーカスが残らない");
}

static HTREEITEM FindChild(HWND tree, HTREEITEM parent, const std::wstring& prefix)
{
    SendMessageW(tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)parent);
    for (HTREEITEM h = TreeNext(tree, parent, TVGN_CHILD); h; h = TreeNext(tree, h, TVGN_NEXT))
        if (TreeText(tree, h).compare(0, prefix.size(), prefix) == 0) return h;
    return NULL;
}

static void TestTimefree()
{
    Log(L"== タイムフリー ==");
    HWND tree = Ctl(IDC_TREE), list = Ctl(IDC_LIST), status = Ctl(IDC_STATUS);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TIMEFREE, 0);
    Pump(300);
    Check(ListCount(list) >= 3 && ListText(list, 0, 0) == ListText(list, 0, 0), L"T-1", L"タイムフリーで局の一覧が表示される");
    // 局を開く (既定の操作 = Enter, 4-9)
    ListSelect(list, 0);
    std::wstring station = ListText(list, 0, 0);
    Activate(g_main);
    Press(L'I', VK_MENU);
    Press(VK_RETURN);
    Pump(300);
    HTREEITEM sel = (HTREEITEM)SendMessageW(tree, TVM_GETNEXTITEM, TVGN_CARET, 0);
    Check(TreeText(tree, sel) == station, L"T-2", L"Enter で局のフォルダーを開ける: " + TreeText(tree, sel));
    Check(WaitFor([&] { return ListCount(list) == 8; }, 5000), L"T-3", L"過去 7 日間と今日の日付が表示される (" + std::to_wstring(ListCount(list)) + L")");
    Check(WaitFor([&] { return !ListText(list, 1, 1).empty(); }, 15000), L"T-4", L"日付ごとの番組数が表示される: " + ListText(list, 1, 1));
    Check(ListText(list, 0, 0).find(L"今日") == 0 && ListText(list, 1, 0).find(L"昨日") == 0, L"T-5",
          L"今日・昨日が分かる: " + ListText(list, 0, 0) + L" / " + ListText(list, 1, 0));
    Shot(L"timefree_dates", g_main);
    // 昨日を開く
    ListSelect(list, 1);
    Press(VK_RETURN);
    Check(WaitFor([&] { return ListCount(list) >= 10; }, 5000), L"T-6", L"番組表が表示される (" + std::to_wstring(ListCount(list)) + L" 件)");
    int avail = -1, ng = -1, longTitle = -1;
    for (int i = 0; i < ListCount(list); i++) {
        std::wstring s = ListText(list, i, 3);
        if (avail < 0 && s == Str(IDS_TF_AVAILABLE)) avail = i;
        if (s == Str(IDS_TF_NOTALLOWED)) ng = i;
        if (ListText(list, i, 1).size() > 40) longTitle = i;
    }
    Check(avail >= 0, L"T-7", L"聴ける番組が「聴けます」と表示される");
    Check(ng >= 0, L"T-8", L"対象外の番組は理由を表示 (1-2)");
    // 聴けない番組を再生しようとすると理由を表示
    if (ng >= 0) {
        ListSelect(list, ng);
        Pump(200);
        Check(!IsWindowEnabled(Ctl(IDC_BTN_PLAY)), L"T-9", L"聴けない番組では [再生] が無効");
    }
    if (longTitle >= 0) {
        ListSelect(list, longTitle);
        Pump(300);
        Shot(L"timefree_long_title", g_main);
    }
    if (avail < 0) return;
    ListSelect(list, avail);
    Pump(200);
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);
    bool playing = WaitFor([&] { return StatusText(status, 0).find(L"再生中") == 0; }, 20000);
    Check(playing, L"T-10", L"タイムフリーを再生できる: " + StatusText(status, 0));
    Check(Text(Ctl(IDC_BTN_PLAY)) == Str(IDS_BTN_PAUSE), L"T-11", L"再生中はボタンが [一時停止] になる (6-12)");
    Check(IsWindowEnabled(Ctl(IDC_POS)), L"T-12", L"再生位置のスライダーが有効");
    Pump(2500);
    std::wstring p1 = Text(Ctl(IDC_POS_TEXT));
    Check(p1.find(L"/ 2:00:00") != std::wstring::npos, L"T-13", L"再生位置と長さが表示される: " + p1);
    PostMessageW(g_main, WM_COMMAND, ID_PLAY_FORWARD, 0);
    Pump(1500);
    std::wstring p2 = Text(Ctl(IDC_POS_TEXT));
    Check(p2 > p1, L"T-14", L"30 秒進める: " + p1 + L" → " + p2);
    // スライダーで移動 (キーボード: PageUp/Down)
    Activate(g_main);
    Press(L'O', VK_MENU);
    Check(FocusOf(g_main) == Ctl(IDC_POS), L"T-15", L"Alt+O で再生位置へ移動");
    for (int i = 0; i < 5; i++) Press(VK_NEXT);
    Pump(1500);
    std::wstring p3 = Text(Ctl(IDC_POS_TEXT));
    Check(p3.compare(0, 4, L"0:05") >= 0, L"T-16", L"PageDown で数分先へ移動できる: " + p3);
    WaitFor([&] { return StatusText(status, 0).find(L"再生中") == 0; }, 15000);
    Shot(L"timefree_playing", g_main);
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);   // 一時停止
    Check(WaitFor([&] { return StatusText(status, 0).find(L"一時停止") == 0; }, 3000), L"T-17", L"一時停止できる: " + StatusText(status, 0));
    std::wstring q1 = Text(Ctl(IDC_POS_TEXT));
    Pump(1500);
    Check(Text(Ctl(IDC_POS_TEXT)) == q1, L"T-18", L"一時停止中は位置が進まない");
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);   // 再開
    Check(WaitFor([&] { return StatusText(status, 0).find(L"再生中") == 0; }, 5000), L"T-19", L"再開できる");
    SendMessageW(Ctl(IDC_BTN_STOP), BM_CLICK, 0, 0);
    Check(WaitFor([&] { return Text(Ctl(IDC_POS_TEXT)) == Str(IDS_POS_LIVE); }, 3000), L"T-20", L"停止すると位置の表示が戻る");
}

static HWND FindOwned(const std::wstring& title);

// 認証に失敗したとき (日本国外など): 起動時はメッセージ ボックスで中断せず、状態を表示する (1-1)
static void TestAuthFail()
{
    Log(L"== 接続できないとき ==");
    HWND status = Ctl(IDC_STATUS);
    Check(WaitFor([&] { return StatusText(status, 0) == Str(IDS_ST_CONNECT_FAILED); }, 15000), L"F-1",
          L"ステータス バーに接続できないことを表示: " + StatusText(status, 0));
    Check(Text(Ctl(IDC_INFO)).find(L"最新の情報に更新") != std::wstring::npos, L"F-2", L"詳細に原因と対処を表示 (1-2)");
    Check(ListCount(Ctl(IDC_LIST)) == 0 && !IsWindowEnabled(Ctl(IDC_BTN_PLAY)), L"F-3", L"一覧は空で [再生] は無効");
    // 他プロセスのメニューの状態は読めない環境があるので、同じコマンドのツール バー ボタンで確かめる
    Check(SendMessageW(Ctl(IDC_TOOLBAR), TB_ISBUTTONENABLED, ID_VIEW_REFRESH, 0) != 0, L"F-4", L"[最新の情報に更新] で再試行できる");
    Activate(g_main);
    Press(VK_F5);
    Check(WaitFor([&] { return StatusText(status, 0) == Str(IDS_ST_CONNECT_FAILED); }, 15000), L"F-4b", L"F5 で再接続し、結果を表示する");
    Shot(L"auth_failed", g_main);
}

// 配信が拒否されたとき: 操作の結果なので理由と対処をメッセージ ボックスで知らせる (7-13〜7-16)
static void TestDenied()
{
    Log(L"== 配信を拒否されたとき ==");
    HWND list = Ctl(IDC_LIST);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_LIVE, 0);
    WaitFor([&] { return ListCount(list) > 0; }, 15000);
    ListSelect(list, 0);
    Activate(g_main);
    SendMessageW(Ctl(IDC_BTN_PLAY), BM_CLICK, 0, 0);
    HWND box = NULL;
    DWORD pid = 0;
    GetWindowThreadProcessId(g_main, &pid);
    WaitFor([&] {
        for (HWND h = FindWindowW(L"#32770", NULL); h; h = FindWindowExW(NULL, h, L"#32770", NULL)) {
            DWORD p2 = 0;
            GetWindowThreadProcessId(h, &p2);
            if (p2 == pid && IsWindowVisible(h)) { box = h; return true; }
        }
        return false;
    }, 20000);
    Check(box != NULL, L"F-5", L"再生できないとメッセージ ボックスで知らせる");
    if (!box) return;
    wchar_t msg[1024] = { 0 };
    GetDlgItemTextW(box, 0xFFFF, msg, 1024);
    std::wstring m = msg;
    Check(Text(box) == Str(IDS_APPNAME), L"F-6", L"メッセージ ボックスのタイトルはアプリ名 (7-14): " + Text(box));
    Check(m.find(Str(IDS_ERR_STREAM_DENIED)) != std::wstring::npos, L"F-7", L"問題と対処を書く (7-15): " + m);
    Check(GetDlgItem(box, IDOK) && !GetDlgItem(box, IDCANCEL), L"F-8", L"知らせるだけなので [OK] のみ (7-16)");
    Shot(L"stream_denied", box);
    PostMessageW(box, WM_COMMAND, IDOK, 0);
    Pump(500);
    Check(Text(g_main) == Str(IDS_APPNAME) && !IsWindowEnabled(Ctl(IDC_BTN_STOP)), L"F-9", L"停止した状態に戻る");
}

// title が "○○ のプロパティ" の形なら、○○ で始まり「プロパティ」で終わるものも一致とみなす
// (PSH_PROPTITLE の書式は comctl32 の言語リソースが決める: "○○のプロパティ" など)
static bool TitleMatches(const std::wstring& actual, const std::wstring& want)
{
    if (actual == want) return true;
    const std::wstring suffix = L"のプロパティ";
    size_t sp = want.rfind(L" " + suffix);
    if (sp == std::wstring::npos) return false;
    std::wstring name = want.substr(0, sp);
    return actual.size() > name.size() && actual.compare(0, name.size(), name) == 0 &&
           actual.size() >= suffix.size() - 1 && actual.find(L"プロパティ") != std::wstring::npos;
}

static HWND FindOwned(const std::wstring& title)
{
    struct P { std::wstring t; HWND found; } p = { title, NULL };
    EnumWindows([](HWND h, LPARAM lp) __attribute__((stdcall)) -> BOOL {
        P* p = (P*)lp;
        if (IsWindowVisible(h) && TitleMatches(Text(h), p->t)) { p->found = h; return FALSE; }
        return TRUE;
    }, (LPARAM)&p);
    return p.found;
}

// ダイアログ テンプレート (DIALOGEX) の大きさ (DLU)
static bool TemplateSize(int id, int& cx, int& cy)
{
    HRSRC r = FindResourceW(g_res, MAKEINTRESOURCEW(id), (LPCWSTR)RT_DIALOG);
    if (!r) return false;
    const BYTE* p = (const BYTE*)LockResource(LoadResource(g_res, r));
    if (!p || ((const WORD*)p)[1] != 0xFFFF) return false;
    // dlgVer, signature, helpID, exStyle, style, cDlgItems, x, y, cx, cy
    const short* xy = (const short*)(p + 2 + 2 + 4 + 4 + 4 + 2);
    cx = xy[2];
    cy = xy[3];
    return true;
}

static void CheckTemplate(int id, const wchar_t* tid, const wchar_t* name, int maxCx)
{
    int cx = 0, cy = 0;
    bool ok = TemplateSize(id, cx, cy);
    Check(ok && cx <= maxCx, tid, std::wstring(name) + L" の幅が " + std::to_wstring(maxCx) + L" DLU 以内 (" +
          std::to_wstring(cx) + L"x" + std::to_wstring(cy) + L" DLU, 7-2, 13-1)");
}

static void TestDialogs()
{
    Log(L"== セカンダリ ウィンドウ ==");
    HWND list = Ctl(IDC_LIST);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_LIVE, 0);
    Pump(300);
    ListSelect(list, 0);
    Pump(200);
    // プロパティ (Alt+Enter) はモードレス (7-11)
    Activate(g_main);
    Press(VK_RETURN, VK_MENU);
    Pump(800);
    std::wstring title = ListText(list, 0, 1) + L" のプロパティ";
    HWND sheet = NULL;
    WaitFor([&] { return (sheet = FindOwned(title)) != NULL; }, 3000);
    if (!sheet) {
        DWORD pid = 0;
        GetWindowThreadProcessId(g_main, &pid);
        for (HWND h = GetTopWindow(NULL); h; h = GetWindow(h, GW_HWNDNEXT)) {
            DWORD p2 = 0;
            GetWindowThreadProcessId(h, &p2);
            if (p2 == pid && IsWindowVisible(h)) Log(L"  表示中のウィンドウ: %s", Name(h).c_str());
        }
    }
    Check(sheet != NULL, L"D-1", L"Alt+Enter でプロパティが開き、タイトルが「○○ のプロパティ」(7-11): " + (sheet ? Text(sheet) : title));
    if (sheet) {
        Check(IsWindowEnabled(g_main), L"D-2", L"プロパティはモードレス (メイン ウィンドウを操作できる)");
        CheckTemplate(IDD_PROP_GENERAL, L"D-3", L"プロパティのページ (全般)", 212);
        CheckTemplate(IDD_PROP_DESC, L"D-3b", L"プロパティのページ (概要)", 212);
        HWND page = (HWND)SendMessageW(sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
        if (page) CheckNoOverlap(page, L"D-4");
        Shot(L"properties_general", sheet);
        // 同じ項目のプロパティをもう一度開くと既存のものを前面に (4-10)
        Activate(g_main);
        Press(VK_RETURN, VK_MENU);
        Pump(500);
        std::pair<std::wstring, int> cnt(title, 0);
        EnumWindows([](HWND h, LPARAM lp) __attribute__((stdcall)) -> BOOL {
            std::pair<std::wstring, int>* p = (std::pair<std::wstring, int>*)lp;
            if (IsWindowVisible(h) && TitleMatches(Text(h), p->first)) p->second++;
            return TRUE;
        }, (LPARAM)&cnt);
        Check(cnt.second == 1, L"D-5", L"同じ項目のプロパティを二重に開かない (4-10)");
        Check(GetForegroundWindow() == sheet, L"D-6", L"既存のプロパティ ウィンドウが前面に出る");
        // 概要タブ (Ctrl+Tab)
        Activate(sheet);
        Press(VK_TAB, VK_CONTROL);
        Pump(300);
        Shot(L"properties_desc", sheet);
        Press(VK_ESCAPE);
        Pump(500);
        Check(!IsWindow(sheet) || !IsWindowVisible(sheet), L"D-7", L"Esc でプロパティを閉じられる");
    }
    // バージョン情報はモーダル
    PostMessageW(g_main, WM_COMMAND, ID_HELP_ABOUT, 0);
    HWND about = NULL;
    WaitFor([&] { return (about = FindOwned(L"バージョン情報")) != NULL; }, 3000);
    Check(about != NULL, L"D-8", L"バージョン情報を表示できる");
    if (about) {
        Check(!IsWindowEnabled(g_main), L"D-9", L"バージョン情報はモーダル");
        Check(FocusOf(about) == GetDlgItem(about, IDOK), L"D-9b", L"既定のボタン (OK) にフォーカスがある");
        CheckTemplate(IDD_ABOUT, L"D-10", L"バージョン情報", 234);
        CheckNoOverlap(about, L"D-11");
        // OK ボタンは右下、余白 7 DLU (10-23)
        HWND ok = GetDlgItem(about, IDOK);
        RECT c, b, u = { 0, 0, 7, 7 };
        GetClientRect(about, &c);
        b = ClientRectOf(about, ok);
        int tcx = 230, tcy = 170;
        TemplateSize(IDD_ABOUT, tcx, tcy);
        u.right = MulDiv(7, c.right, tcx);   // テンプレートの大きさから 1 DLU の画素数を求める
        u.bottom = MulDiv(7, c.bottom, tcy);
        Check(abs(c.right - b.right - u.right) <= 1 && abs(c.bottom - b.bottom - u.bottom) <= 1, L"D-12", L"OK ボタンが右下で余白 7 DLU");
        Shot(L"about", about);
        // このヘルプは? (9-1): Shift+F1 ではなく、右クリック メニューの項目
        Activate(about);
        Press(VK_ESCAPE);
        Pump(400);
        Check(!IsWindow(about) || !IsWindowVisible(about), L"D-13", L"Esc でバージョン情報を閉じられる");
        Check(IsWindowEnabled(g_main), L"D-14", L"閉じるとメイン ウィンドウに戻る");
    }
}

static void TestHelp()
{
    Log(L"== ヘルプ ==");
    Activate(g_main);
    Press(VK_F1);
    HWND help = NULL;
    WaitFor([&] { return (help = FindOwned(L"radiko XP クライアント ヘルプ")) != NULL; }, 10000);
    Check(help != NULL, L"H-1", L"F1 で HTML ヘルプが開く (9-7)");
    if (help) {
        Pump(1500);
        Shot(L"help", help);
        PostMessageW(help, WM_CLOSE, 0, 0);
        Pump(500);
    }
}

static void TestToolbarAndView()
{
    Log(L"== 表示の設定 ==");
    HWND tb = Ctl(IDC_TOOLBAR);
    RECT r0;
    GetWindowRect(tb, &r0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TB_LARGE, 0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TB_LABELS, 0);
    Pump(800);
    tb = Ctl(IDC_TOOLBAR);
    RECT r1;
    GetWindowRect(tb, &r1);
    Check(r1.bottom - r1.top > r0.bottom - r0.top, L"V-1", L"大きいアイコン・ボタン名の表示に切り替えられる (6-35)");
    CheckNoOverlap(g_main, L"V-2");
    Shot(L"toolbar_large", g_main);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TB_LARGE, 0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TB_LABELS, 0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TOOLBAR, 0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_STATUSBAR, 0);
    Pump(800);
    Check(!IsWindowVisible(Ctl(IDC_TOOLBAR)) && !IsWindowVisible(Ctl(IDC_STATUS)), L"V-3", L"ツール バーとステータス バーを隠せる");
    CheckNoOverlap(g_main, L"V-4");
    Shot(L"no_bars", g_main);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_TOOLBAR, 0);
    PostMessageW(g_main, WM_COMMAND, ID_VIEW_STATUSBAR, 0);
    Pump(500);
}

static bool StartApp()
{
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    std::wstring cmd = L"\"" + g_exe + L"\"";
    if (!CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return false;
    WaitForInputIdle(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    g_main = NULL;
    WaitFor([] { return (g_main = FindWindowW(L"RadikoXPMainWindow", NULL)) != NULL; }, 15000);
    if (!g_main) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(g_main, &pid);
    if (g_proc) CloseHandle(g_proc);
    g_proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, pid);
    WaitFor([] { return ListCount(Ctl(IDC_LIST)) > 0; }, 20000);
    Pump(1000);
    return true;
}

static bool RestartApp()
{
    HANDLE old = g_proc;
    PostMessageW(g_main, WM_CLOSE, 0, 0);
    WaitForSingleObject(old, 15000);
    return StartApp();
}

static void TestSystemSettings()
{
    Log(L"== システムの設定への追従 ==");
    // ハイ コントラスト相当の配色 (11-7)
    int idx[] = { COLOR_WINDOW, COLOR_WINDOWTEXT, COLOR_BTNFACE, COLOR_BTNTEXT, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT,
                  COLOR_3DSHADOW, COLOR_3DHILIGHT, COLOR_GRAYTEXT, COLOR_MENU, COLOR_MENUTEXT };
    const int n = sizeof(idx) / sizeof(idx[0]);
    COLORREF old[n], hc[] = { RGB(0, 0, 0), RGB(255, 255, 255), RGB(0, 0, 0), RGB(255, 255, 255), RGB(128, 0, 128), RGB(255, 255, 255),
                              RGB(128, 128, 128), RGB(255, 255, 255), RGB(0, 255, 0), RGB(0, 0, 0), RGB(255, 255, 255) };
    for (int i = 0; i < n; i++) old[i] = GetSysColor(idx[i]);
    SetSysColors(n, idx, hc);
    Pump(1500);
    Shot(L"high_contrast", g_main);
    SetSysColors(n, idx, old);
    Pump(800);
    // 大きいフォント (1-10): メッセージ フォントを大きくするとレイアウトが追従する
    NONCLIENTMETRICSW ncm = { 0 };
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    NONCLIENTMETRICSW big = ncm;
    big.lfMessageFont.lfHeight = big.lfMessageFont.lfHeight * 3 / 2;
    big.lfMenuFont.lfHeight = big.lfMenuFont.lfHeight * 3 / 2;
    big.lfStatusFont.lfHeight = big.lfStatusFont.lfHeight * 3 / 2;
    RECT b0 = ClientRectOf(g_main, Ctl(IDC_BTN_PLAY));
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(big), &big, SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    Pump(1500);
    NONCLIENTMETRICSW now = { 0 };
    now.cbSize = sizeof(now);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(now), &now, 0);
    if (now.lfMessageFont.lfHeight == ncm.lfMessageFont.lfHeight) {
        Log(L"[SKIP] S-1 この環境ではシステムのフォントを変更できない");
        return;
    }
    RECT b1 = ClientRectOf(g_main, Ctl(IDC_BTN_PLAY));
    bool restarted = false;
    if (b1.bottom - b1.top <= b0.bottom - b0.top) {
        // Wine では他のプロセスに変更が伝わらないことがあるので、起動し直して確かめる
        Log(L"  実行中には反映されなかったため、起動し直して確認する");
        restarted = RestartApp();
        b1 = ClientRectOf(g_main, Ctl(IDC_BTN_PLAY));
    }
    Check(b1.bottom - b1.top > b0.bottom - b0.top, L"S-1", L"システムのフォントを大きくするとコントロールも大きくなる (1-10): " +
          std::to_wstring(b0.bottom - b0.top) + L" → " + std::to_wstring(b1.bottom - b1.top) + L"px");
    CheckNoOverlap(g_main, L"S-2");
    Shot(L"large_font", g_main);
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(ncm), &ncm, SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    Pump(1000);
    if (restarted) RestartApp();
}

static void TestSingleInstance(const std::wstring& exe)
{
    Log(L"== 単一インスタンス ==");
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    std::wstring cmd = L"\"" + exe + L"\"";
    if (CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        DWORD r = WaitForSingleObject(pi.hProcess, 10000);
        Check(r == WAIT_OBJECT_0, L"I-1", L"2 つ目の起動はすぐ終了し、既存のウィンドウを前面に出す (8-1)");
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    int count = 0;
    EnumWindows([](HWND h, LPARAM lp) __attribute__((stdcall)) -> BOOL {
        wchar_t c[64];
        GetClassNameW(h, c, 64);
        if (!wcscmp(c, L"RadikoXPMainWindow")) (*(int*)lp)++;
        return TRUE;
    }, (LPARAM)&count);
    Check(count == 1, L"I-2", L"メイン ウィンドウは 1 つだけ");
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 3) { fwprintf(stderr, L"usage: uitest <RadikoXP.exe> <outdir> [scenario...]\n"); return 2; }
    std::wstring exe = argv[1];
    g_out = argv[2];
    g_exe = exe;
    CreateDirectoryW(g_out.c_str(), NULL);
    std::set<std::wstring> only;
    for (int i = 3; i < argc; i++) only.insert(argv[i]);
    // authfail / denied はモック サーバーの設定を変えて別に実行する
    auto want = [&](const wchar_t* s) {
        if (only.empty()) return wcscmp(s, L"authfail") != 0 && wcscmp(s, L"denied") != 0;
        return only.count(s) > 0;
    };
    g_report = _wfopen((g_out + L"\\report.txt").c_str(), L"w");
    if (!g_report) return 2;
    g_res = LoadLibraryExW(exe.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE);

    // アプリを起動 (既に起動していればそれを使う)
    g_main = FindWindowW(L"RadikoXPMainWindow", NULL);
    if (!g_main) {
        STARTUPINFOW si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        std::wstring cmd = L"\"" + exe + L"\"";
        if (!CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { Log(L"起動できません"); return 2; }
        WaitForInputIdle(pi.hProcess, 10000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        WaitFor([] { return (g_main = FindWindowW(L"RadikoXPMainWindow", NULL)) != NULL; }, 15000);
    }
    if (!g_main) { Log(L"ウィンドウが見つかりません"); return 2; }
    DWORD pid = 0;
    GetWindowThreadProcessId(g_main, &pid);
    g_proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, pid);
    // メイン ウィンドウと同じ計算で DLU を求める
    {
        HDC dc = GetDC(g_main);
        HFONT f = (HFONT)SendMessageW(Ctl(IDC_TREE), WM_GETFONT, 0, 0);
        NONCLIENTMETRICSW ncm = { 0 };
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        HFONT mine = CreateFontIndirectW(&ncm.lfMessageFont);
        HGDIOBJ old = SelectObject(dc, mine);
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        SIZE sz;
        GetTextExtentPoint32W(dc, L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", 52, &sz);
        g_baseX = (sz.cx / 26 + 1) / 2;
        g_baseY = tm.tmHeight;
        SelectObject(dc, old);
        DeleteObject(mine);
        ReleaseDC(g_main, dc);
        (void)f;
    }
    Log(L"radiko XP UI テスト  DLU 基準 %d x %d px", g_baseX, g_baseY);
    WaitFor([] { return ListCount(Ctl(IDC_LIST)) > 0 || StatusText(Ctl(IDC_STATUS), 0).find(L"できません") != std::wstring::npos; }, 20000);
    Pump(1500);
    Shot(L"initial", g_main);

    struct { const wchar_t* name; void (*fn)(); } scen[] = {
        { L"layout", TestLayout }, { L"menus", TestMenus }, { L"keyboard", TestKeyboard }, { L"live", TestLive },
        { L"timefree", TestTimefree }, { L"dialogs", TestDialogs }, { L"help", TestHelp }, { L"view", TestToolbarAndView }, { L"system", TestSystemSettings },
        { L"authfail", TestAuthFail }, { L"denied", TestDenied } };
    for (size_t i = 0; i < sizeof(scen) / sizeof(scen[0]); i++) {
        if (!want(scen[i].name)) continue;
        scen[i].fn();
        {
            // メイン ウィンドウ以外に表示されたままのウィンドウ (ツールヒントの残りなど) を記録
            DWORD pid = 0;
            GetWindowThreadProcessId(g_main, &pid);
            for (HWND h = GetTopWindow(NULL); h; h = GetWindow(h, GW_HWNDNEXT)) {
                DWORD p2 = 0;
                GetWindowThreadProcessId(h, &p2);
                if (p2 != pid || h == g_main || !IsWindowVisible(h)) continue;
                RECT r;
                GetWindowRect(h, &r);
                Log(L"  表示中のウィンドウ (%s の後): %s (%d,%d)-(%d,%d)", scen[i].name, Name(h).c_str(), r.left, r.top, r.right, r.bottom);
            }
        }
        int boxes = DismissMessageBoxes(scen[i].name);
        Check(boxes == 0, L"E-1", std::wstring(scen[i].name) + L": 予期しないエラー メッセージが出ない");
    }
    if (want(L"single")) TestSingleInstance(exe);

    // 終了 (設定の保存を含む) まで確認する
    PostMessageW(g_main, WM_CLOSE, 0, 0);
    Check(WaitForSingleObject(g_proc, 15000) == WAIT_OBJECT_0, L"X-1", L"[終了] でプロセスが終了する");
    Log(L"== 結果: %d 件成功、%d 件失敗 ==", g_pass, g_fail);
    fclose(g_report);
    return g_fail ? 1 : 0;
}
