#include "mainwnd.h"
#include "resource.h"
#include "support.h"
#include "dialogs.h"
#include <windowsx.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>

const wchar_t* MainWindow::kClassName = L"RadikoXPMainWindow";

namespace {
enum { TIMER_POS = 1, TIMER_NOW = 2, TIMER_SEEK = 3 };
enum { LM_LIVE = 0, LM_STATIONS = 1, LM_DATES = 2, LM_PROGRAMS = 3 };
// 一覧のアイコン (res/smallicons.bmp の並び)
enum { ICON_LIVE, ICON_TIMEFREE, ICON_STATION, ICON_DATE, ICON_PROGRAM, ICON_PLAYING, ICON_UNAVAILABLE };
const UINT kTrayId = 1;

// 各モードの列: 文字列 ID、既定の幅 (DLU)、右揃え
struct Col { UINT text; int width; bool right; };
const Col kColsLive[] = { { IDS_COL_STATION, 80, false }, { IDS_COL_NOWPROGRAM, 120, false }, { IDS_COL_TIME, 60, false },
                          { IDS_COL_STATE, 40, false }, { IDS_COL_SUMMARY, 200, false } };
const Col kColsStations[] = { { IDS_COL_STATION, 100, false }, { IDS_COL_NOWPROGRAM, 160, false } };
const Col kColsDates[] = { { IDS_COL_DATE, 100, false }, { IDS_COL_COUNT, 50, true } };   // 数値は右揃え (10-13)
const Col kColsPrograms[] = { { IDS_COL_TIME, 60, false }, { IDS_COL_TITLE, 130, false }, { IDS_COL_PERFORMER, 90, false },
                              { IDS_COL_STATE, 60, false }, { IDS_COL_SUMMARY, 200, false } };

void ModeCols(int mode, const Col*& cols, int& n)
{
    switch (mode) {
    case LM_LIVE: cols = kColsLive; n = 5; break;
    case LM_STATIONS: cols = kColsStations; n = 2; break;
    case LM_DATES: cols = kColsDates; n = 2; break;
    default: cols = kColsPrograms; n = 5; break;
    }
}

std::wstring StripAccel(const std::wstring& s)
{
    std::wstring r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'&') continue;
        r += s[i];
    }
    size_t p = r.find(L'(');
    if (p != std::wstring::npos && r.size() > p + 2 && r[r.size() - 1] == L')' && r.size() - p == 3) r = r.substr(0, p);
    p = r.find(L':');
    if (p != std::wstring::npos && p == r.size() - 1) r = r.substr(0, p);
    return r;
}
} // namespace

std::wstring MainWindow::GetText(HWND h) const
{
    wchar_t buf[256] = { 0 };
    GetWindowTextW(h, buf, 256);
    return buf;
}

int MainWindow::TextWidth(HWND h, const std::wstring& text) const
{
    // DrawText と同じく "&" を除いた幅 (DT_CALCRECT)
    HDC dc = GetDC(h);
    HGDIOBJ old = SelectObject(dc, font_);
    RECT r = { 0, 0, 0, 0 };
    DrawTextW(dc, text.c_str(), (int)text.size(), &r, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(dc, old);
    ReleaseDC(h, dc);
    return r.right + 2;
}

bool MainWindow::Create(int nCmdShow)
{
    HINSTANCE hi = GetModuleHandleW(NULL);
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hi;
    wc.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    wc.hIconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return false;

    menu_ = LoadMenuW(hi, MAKEINTRESOURCEW(IDR_MAINMENU));
    popups_ = LoadMenuW(hi, MAKEINTRESOURCEW(IDR_POPUPS));
    accel_ = LoadAcceleratorsW(hi, MAKEINTRESOURCEW(IDR_ACCEL));

    showToolbar_ = Settings::GetDword(L"ShowToolbar", 1) != 0;
    showStatus_ = Settings::GetDword(L"ShowStatusBar", 1) != 0;
    tbLarge_ = Settings::GetDword(L"ToolbarLarge", 0) != 0;
    tbLabels_ = Settings::GetDword(L"ToolbarLabels", 0) != 0;
    trayIcon_ = Settings::GetDword(L"TrayIcon", 0) != 0;      // 既定はオフ (8-7)
    volume_ = (int)Settings::GetDword(L"Volume", 80);
    muted_ = Settings::GetDword(L"Muted", 0) != 0;
    pendingNode_ = Settings::GetString(L"LastNode", L"live");

    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT | WS_EX_APPWINDOW, kClassName, LoadStr(IDS_APPNAME).c_str(),
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                            NULL, menu_, hi, this);
    if (!hwnd_) return false;
    RestorePlacement(nCmdShow);
    UpdateWindow(hwnd_);
    Connect();
    return true;
}

LRESULT CALLBACK MainWindow::WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l)
{
    MainWindow* self = (MainWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCCREATE) {
        self = (MainWindow*)((CREATESTRUCTW*)l)->lpCreateParams;
        self->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    return self ? self->WndProc(m, w, l) : DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- 作成と配置

void MainWindow::UpdateFonts()
{
    NONCLIENTMETRICSW ncm;
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
#if WINVER >= 0x0600
    ncm.cbSize -= sizeof(ncm.iPaddedBorderWidth);
#endif
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
    font_ = CreateFontIndirectW(&ncm.lfMessageFont);       // システムのフォント (1-10, 10-7)
    LOGFONTW b = ncm.lfMessageFont;
    b.lfWeight = FW_BOLD;
    boldFont_ = CreateFontIndirectW(&b);
    // ダイアログ単位 (10-18): 横 = 平均文字幅/4、縦 = 文字の高さ/8
    HDC dc = GetDC(hwnd_);
    HGDIOBJ old = SelectObject(dc, font_);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SIZE sz;
    GetTextExtentPoint32W(dc, L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", 52, &sz);
    baseX_ = (sz.cx / 26 + 1) / 2;
    baseY_ = tm.tmHeight;
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    HWND kids[] = { tree_, list_, info_, treeLabel_, listLabel_, infoLabel_, btnPlay_, btnStop_, posLabel_, posText_, volLabel_ };
    for (size_t i = 0; i < sizeof(kids) / sizeof(kids[0]); i++)
        if (kids[i]) SendMessageW(kids[i], WM_SETFONT, (WPARAM)font_, TRUE);
}

void MainWindow::CreateChildren()
{
    HINSTANCE hi = GetModuleHandleW(NULL);
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    smallIcons_ = ImageList_Create(16, 16, ILC_COLOR32, 7, 1);
    HBITMAP bmp = (HBITMAP)LoadImageW(hi, MAKEINTRESOURCEW(IDB_SMALLICONS), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    ImageList_Add(smallIcons_, bmp, NULL);
    DeleteObject(bmp);

    // ラベル (11-3: すべてのコントロールにラベル。コロン付き、アクセス キー付き)
    treeLabel_ = CreateWindowExW(0, L"STATIC", LoadStr(IDS_LABEL_TREE).c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX * 0,
                                 0, 0, 0, 0, hwnd_, (HMENU)IDC_TREE_LABEL, hi, NULL);
    tree_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS |
                            TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS, 0, 0, 0, 0, hwnd_, (HMENU)IDC_TREE, hi, NULL);
    TreeView_SetImageList(tree_, smallIcons_, TVSIL_NORMAL);

    listLabel_ = CreateWindowExW(0, L"STATIC", LoadStr(IDS_LABEL_LIST).c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                 0, 0, 0, 0, hwnd_, (HMENU)IDC_LIST_LABEL, hi, NULL);
    list_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT |
                            LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS, 0, 0, 0, 0, hwnd_, (HMENU)IDC_LIST, hi, NULL);
    ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT | LVS_EX_INFOTIP | LVS_EX_LABELTIP);
    ListView_SetImageList(list_, smallIcons_, LVSIL_SMALL);

    infoLabel_ = CreateWindowExW(0, L"STATIC", LoadStr(IDS_LABEL_INFO).c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                 0, 0, 0, 0, hwnd_, (HMENU)IDC_INFO_LABEL, hi, NULL);
    logo_ = CreateWindowExW(WS_EX_STATICEDGE, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                            0, 0, 0, 0, hwnd_, (HMENU)IDC_LOGO, hi, NULL);
    // 詳細は読み取り専用テキスト ボックス (6-25: 選択してコピーできる)
    info_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                            ES_READONLY | ES_AUTOVSCROLL, 0, 0, 0, 0, hwnd_, (HMENU)IDC_INFO, hi, NULL);

    // プレーヤー バー (作成順 = TAB 順: 上段の再生位置 → 下段のボタン → 音量)
    posLabel_ = CreateWindowExW(0, L"STATIC", LoadStr(IDS_LABEL_POS).c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                0, 0, 0, 0, hwnd_, (HMENU)IDC_POS_LABEL, hi, NULL);
    pos_ = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS | TBS_BOTH,
                           0, 0, 0, 0, hwnd_, (HMENU)IDC_POS, hi, NULL);
    posText_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                               0, 0, 0, 0, hwnd_, (HMENU)IDC_POS_TEXT, hi, NULL);
    btnPlay_ = CreateWindowExW(0, L"BUTTON", LoadStr(IDS_BTN_PLAY).c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               0, 0, 0, 0, hwnd_, (HMENU)IDC_BTN_PLAY, hi, NULL);
    btnStop_ = CreateWindowExW(0, L"BUTTON", LoadStr(IDS_BTN_STOP).c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               0, 0, 0, 0, hwnd_, (HMENU)IDC_BTN_STOP, hi, NULL);
    volLabel_ = CreateWindowExW(0, L"STATIC", LoadStr(IDS_LABEL_VOL).c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                0, 0, 0, 0, hwnd_, (HMENU)IDC_VOL_LABEL, hi, NULL);
    vol_ = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_AUTOTICKS | TBS_BOTTOM,
                           0, 0, 0, 0, hwnd_, (HMENU)IDC_VOL, hi, NULL);
    SendMessageW(vol_, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    SendMessageW(vol_, TBM_SETTICFREQ, 10, 0);
    SendMessageW(vol_, TBM_SETLINESIZE, 0, 2);
    SendMessageW(vol_, TBM_SETPAGESIZE, 0, 10);
    SendMessageW(vol_, TBM_SETPOS, TRUE, volume_);
    SendMessageW(pos_, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    EnableWindow(pos_, FALSE);
    SetWindowTextW(posText_, LoadStr(IDS_POS_LIVE).c_str());

    // ステータス バー (2-6: 下端、5-10: サイズ グリップ)
    status_ = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | SBARS_SIZEGRIP | (showStatus_ ? WS_VISIBLE : 0),
                              0, 0, 0, 0, hwnd_, (HMENU)IDC_STATUS, hi, NULL);
    CreateToolbar();

    player_.reset(new Player(hwnd_));
    player_->SetVolume(muted_ ? 0 : volume_);
    UpdateFonts();
}

void MainWindow::CreateToolbar()
{
    if (toolbar_) DestroyWindow(toolbar_);
    if (tbImages_) ImageList_Destroy(tbImages_);
    if (tbHot_) ImageList_Destroy(tbHot_);
    HINSTANCE hi = GetModuleHandleW(NULL);
    // 6-35: 既定は 16x16 で文字ラベルなし。大きいアイコンと文字ラベルは表示メニューで選べる
    int size = tbLarge_ ? 24 : 16;
    toolbar_ = CreateWindowExW(0, TOOLBARCLASSNAMEW, L"", WS_CHILD | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_TOP |
                               (showToolbar_ ? WS_VISIBLE : 0), 0, 0, 0, 0, hwnd_, (HMENU)IDC_TOOLBAR, hi, NULL);
    SendMessageW(toolbar_, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    tbImages_ = ImageList_Create(size, size, ILC_COLOR32, 5, 1);
    tbHot_ = ImageList_Create(size, size, ILC_COLOR32, 5, 1);
    HBITMAP b1 = (HBITMAP)LoadImageW(hi, MAKEINTRESOURCEW(tbLarge_ ? IDB_TOOLBAR24 : IDB_TOOLBAR16), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    HBITMAP b2 = (HBITMAP)LoadImageW(hi, MAKEINTRESOURCEW(tbLarge_ ? IDB_TOOLBAR24_HOT : IDB_TOOLBAR16_HOT), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    ImageList_Add(tbImages_, b1, NULL);
    ImageList_Add(tbHot_, b2, NULL);
    DeleteObject(b1);
    DeleteObject(b2);
    SendMessageW(toolbar_, TB_SETIMAGELIST, 0, (LPARAM)tbImages_);
    SendMessageW(toolbar_, TB_SETHOTIMAGELIST, 0, (LPARAM)tbHot_);

    struct B { int img, cmd; UINT tip; };
    const B bs[] = { { 0, ID_PLAY_PLAY, IDS_TIP_PLAY }, { 1, ID_PLAY_PAUSE, IDS_TIP_PAUSE }, { 2, ID_PLAY_STOP, IDS_TIP_STOP },
                     { -1, 0, 0 }, { 3, ID_VIEW_REFRESH, IDS_TIP_REFRESH }, { -1, 0, 0 }, { 4, ID_FILE_PROPERTIES, IDS_TIP_PROPERTIES } };
    TBBUTTON tb[7];
    memset(tb, 0, sizeof(tb));
    static std::wstring labels[7];
    for (int i = 0; i < 7; i++) {
        if (bs[i].img < 0) { tb[i].fsStyle = BTNS_SEP; continue; }
        tb[i].iBitmap = bs[i].img;
        tb[i].idCommand = bs[i].cmd;
        tb[i].fsState = TBSTATE_ENABLED;
        tb[i].fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE;
        if (tbLabels_) {
            labels[i] = StripAccel(LoadStr(bs[i].tip));
            size_t paren = labels[i].find(L" (");
            if (paren != std::wstring::npos) labels[i] = labels[i].substr(0, paren);
            tb[i].iString = (INT_PTR)labels[i].c_str();
        } else tb[i].iString = -1;
    }
    SendMessageW(toolbar_, TB_ADDBUTTONSW, 7, (LPARAM)tb);
    SendMessageW(toolbar_, TB_AUTOSIZE, 0, 0);
    if (font_) SendMessageW(toolbar_, WM_SETFONT, (WPARAM)font_, TRUE);
}

void MainWindow::Layout()
{
    if (!tree_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int top = 0, bottom = rc.bottom;
    if (showToolbar_ && toolbar_) {
        SendMessageW(toolbar_, TB_AUTOSIZE, 0, 0);
        RECT t;
        GetWindowRect(toolbar_, &t);
        top = t.bottom - t.top;
    }
    if (showStatus_ && status_) {
        SendMessageW(status_, WM_SIZE, 0, 0);
        RECT s;
        GetWindowRect(status_, &s);
        bottom -= s.bottom - s.top;
        // 区画: 状態 | エリア (11-13: 狭い区画の文字は短く)
        int parts[2] = { std::max(0, (int)rc.right - DluX(110)), -1 };
        SendMessageW(status_, SB_SETPARTS, 2, (LPARAM)parts);
    }

    // 余白 7 DLU (10-23)、関連要素の間 4 DLU、ラベルとコントロールの間 3 DLU
    int mx = DluX(7), my = DluY(7), gap = DluY(4), lab = DluY(8), labGap = DluY(3);
    int ctlH = DluY(14);

    // プレーヤー バー (下、2 段): 上段 = 再生位置、下段 = 再生・停止ボタンと音量
    // 文字の幅は実際のフォントで測る (11-15: 翻訳や大きいフォントで切れないように)
    int rowGap = DluY(4);
    int row2 = bottom - my / 2 - ctlH;
    int row1 = row2 - rowGap - ctlH;
    int barH = bottom - row1;
    int bw = std::max(DluX(50), TextWidth(btnPlay_, LoadStr(IDS_BTN_PAUSE)) + DluX(10));
    int right = rc.right - mx;
    // 移動したコントロールは古い画面をコピーせず描き直す (サイズ変更後に古い絵が残らないように)
    const UINT kMove = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
    HDWP dwp = BeginDeferWindowPos(16);
    // ボタンの横のラベルはボタンの上端から 3 DLU 下 (10-23: 文字の基準線をそろえる)
    int posLabelW = TextWidth(posLabel_, GetText(posLabel_));
    int posTextW = TextWidth(posText_, L"00:00:00 / 00:00:00");
    dwp = DeferWindowPos(dwp, posLabel_, NULL, mx, row1 + DluY(3), posLabelW, lab, kMove);
    int posX = mx + posLabelW + DluX(3);
    int posTextX = right - posTextW;
    dwp = DeferWindowPos(dwp, pos_, NULL, posX, row1, std::max(DluX(20), posTextX - DluX(4) - posX), ctlH, kMove);
    dwp = DeferWindowPos(dwp, posText_, NULL, posTextX, row1 + DluY(3), posTextW, lab, kMove);
    dwp = DeferWindowPos(dwp, btnPlay_, NULL, mx, row2, bw, ctlH, kMove);
    dwp = DeferWindowPos(dwp, btnStop_, NULL, mx + bw + DluX(4), row2, bw, ctlH, kMove);
    int volLabelW = TextWidth(volLabel_, GetText(volLabel_));
    int volW = std::min(DluX(80), std::max(DluX(30), right - (mx + 2 * bw + DluX(4) + DluX(7) + volLabelW + DluX(3))));
    int volX = right - volW;
    dwp = DeferWindowPos(dwp, volLabel_, NULL, volX - DluX(3) - volLabelW, row2 + DluY(3), volLabelW, lab, kMove);
    dwp = DeferWindowPos(dwp, vol_, NULL, volX, row2, volW, ctlH, kMove);

    // 本体
    int bodyTop = top + my / 2;
    int bodyBottom = bottom - barH - DluY(7);   // 関連の無いグループの間は 7 DLU
    int splitW = DluX(4);
    int totalW = rc.right - 2 * mx;
    if (splitX_ <= 0) splitX_ = DluX(110);
    splitX_ = std::max(DluX(60), std::min(splitX_, totalW - DluX(120)));
    int leftW = splitX_;
    int rightX = mx + leftW + splitW;
    int rightW = std::max(10, (int)rc.right - mx - rightX);

    dwp = DeferWindowPos(dwp, treeLabel_, NULL, mx, bodyTop, leftW, lab, kMove);
    dwp = DeferWindowPos(dwp, tree_, NULL, mx, bodyTop + lab + labGap, leftW, std::max(10, bodyBottom - bodyTop - lab - labGap), kMove);

    int bodyH = bodyBottom - bodyTop;
    int listH = std::max(DluY(30), (bodyH - 2 * (lab + labGap) - gap) * 58 / 100);
    dwp = DeferWindowPos(dwp, listLabel_, NULL, rightX, bodyTop, rightW, lab, kMove);
    dwp = DeferWindowPos(dwp, list_, NULL, rightX, bodyTop + lab + labGap, rightW, listH, kMove);
    int infoTop = bodyTop + lab + labGap + listH + gap;
    dwp = DeferWindowPos(dwp, infoLabel_, NULL, rightX, infoTop, rightW, lab, kMove);
    int infoY = infoTop + lab + labGap;
    int infoH = std::max(DluY(20), bodyBottom - infoY);
    // 局ロゴ (224x100 の比率)
    int logoW = std::min(DluX(80), rightW / 3), logoH = std::min(infoH, MulDiv(logoW, 100, 224) + 4);
    dwp = DeferWindowPos(dwp, logo_, NULL, rightX, infoY, logoW, logoH, kMove);
    dwp = DeferWindowPos(dwp, info_, NULL, rightX + logoW + DluX(4), infoY, std::max(10, rightW - logoW - DluX(4)), infoH, kMove);
    EndDeferWindowPos(dwp);
    InvalidateRect(hwnd_, NULL, TRUE);
}

void MainWindow::SetupListColumns(int mode)
{
    if (mode == listMode_) return;
    // 現在の列幅を保存 (5-6)
    if (listMode_ >= 0) {
        const Col* cols; int n;
        ModeCols(listMode_, cols, n);
        int w[8];
        for (int i = 0; i < n; i++) w[i] = ListView_GetColumnWidth(list_, i);
        wchar_t name[32];
        swprintf(name, 32, L"Columns%d", listMode_);
        Settings::SetBinary(name, w, sizeof(int) * n);
    }
    while (ListView_DeleteColumn(list_, 0)) {}
    listMode_ = mode;
    const Col* cols; int n;
    ModeCols(mode, cols, n);
    int saved[8];
    wchar_t name[32];
    swprintf(name, 32, L"Columns%d", mode);
    bool have = Settings::GetBinary(name, saved, sizeof(int) * n);
    for (int i = 0; i < n; i++) {
        std::wstring t = LoadStr(cols[i].text);
        LVCOLUMNW c = { 0 };
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        c.fmt = cols[i].right ? LVCFMT_RIGHT : LVCFMT_LEFT;
        c.cx = have && saved[i] > 0 && saved[i] < 2000 ? saved[i] : DluX(cols[i].width);
        c.pszText = (LPWSTR)t.c_str();
        ListView_InsertColumn(list_, i, &c);
    }
}

// ---------------------------------------------------------------- データの読み込み (3-3: UI スレッドで通信しない)

void MainWindow::Connect()
{
    if (connecting_) return;
    connecting_ = true;
    connectFailed_ = false;
    int gen = ++connectGen_;
    SetStatus(LoadStr(IDS_ST_CONNECTING));
    SetCursor(LoadCursorW(NULL, IDC_APPSTARTING));
    if (!stations_.empty()) SetWindowTextW(info_, LoadStr(IDS_INFO_LOADING).c_str());
    struct R { AuthInfo auth; std::vector<Station> st; std::map<std::string, ProgramInfo> now; bool ok; std::string err; };
    std::shared_ptr<R> r(new R());
    RunTask(hwnd_, [r]() {
        r->ok = Radiko::Authenticate(r->auth, r->err) && Radiko::GetStations(r->auth.areaId, r->st, r->err);
        if (r->ok) { std::string e; Radiko::GetNowPrograms(r->auth.areaId, r->now, e); }
    }, [this, r, gen]() {
        if (gen != connectGen_) return;
        connecting_ = false;
        if (!r->ok) {
            DebugLog("connect failed: %s", r->err.c_str());
            connectFailed_ = true;
            SetStatus(LoadStr(IDS_ST_CONNECT_FAILED));
            if (showStatus_) SendMessageW(status_, SB_SETTEXTW, 1, (LPARAM)L"");
            if (stations_.empty()) BuildTree();
            UpdateInfo();
            UpdateCommandStates();
            return;
        }
        // 再接続のときは再生を止めて (古い認証での再生を残さない) 作り直す
        auth_ = r->auth;
        player_->SetAuth(auth_);
        std::string playingId = playingStation_ >= 0 && playingStation_ < (int)stations_.size() ? stations_[playingStation_].id : "";
        stations_ = r->st;
        for (size_t i = 0; i < stations_.size(); i++) {
            std::map<std::string, ProgramInfo>::iterator it = r->now.find(stations_[i].id);
            if (it != r->now.end()) stations_[i].now = it->second;
        }
        playingStation_ = -1;
        for (size_t i = 0; i < stations_.size(); i++) if (stations_[i].id == playingId) playingStation_ = (int)i;
        if (playingStation_ < 0 && player_->IsActive()) player_->Stop();
        weekly_.clear();
        weeklyFailed_.clear();
        if (showStatus_) SendMessageW(status_, SB_SETTEXTW, 1, (LPARAM)FormatStr(IDS_ST_AREA, auth_.areaName.c_str(), Utf8ToWide(auth_.areaId).c_str()).c_str());
        SetStatus(LoadStr(IDS_ST_READY));
        BuildTree();
        for (size_t i = 0; i < stations_.size(); i++) RequestImage(stations_[i].logoUrl);
        int64_t next = 600;
        int64_t now = NowUtc();
        for (size_t i = 0; i < stations_.size(); i++)
            if (stations_[i].now.Valid() && stations_[i].now.end > now) next = std::min(next, stations_[i].now.end - now + 5);
        ScheduleNowRefresh(next);
        UpdatePlayerUi();
    });
}

void MainWindow::ScheduleNowRefresh(int64_t delaySec)
{
    delaySec = std::max<int64_t>(5, std::min<int64_t>(delaySec, 600));
    SetTimer(hwnd_, TIMER_NOW, (UINT)(delaySec * 1000), NULL);
}

void MainWindow::LoadNowPrograms()
{
    if (!auth_.Ok()) return;
    std::string area = auth_.areaId;
    struct R { std::map<std::string, ProgramInfo> now; bool ok; };
    std::shared_ptr<R> r(new R());
    RunTask(hwnd_, [r, area]() { std::string e; r->ok = Radiko::GetNowPrograms(area, r->now, e); },
            [this, r]() {
        if (!r->ok) { ScheduleNowRefresh(60); return; }   // 失敗時は前の情報を残して 1 分後に再試行
        int64_t now = NowUtc(), next = 600;
        for (size_t i = 0; i < stations_.size(); i++) {
            std::map<std::string, ProgramInfo>::iterator it = r->now.find(stations_[i].id);
            stations_[i].now = it != r->now.end() ? it->second : ProgramInfo();
            if (stations_[i].now.Valid()) {
                if (stations_[i].now.end <= now) next = std::min<int64_t>(next, 30);
                else next = std::min(next, stations_[i].now.end - now + 5);
            }
        }
        ScheduleNowRefresh(next);
        RefreshListTexts();
        UpdateInfo();
        UpdateTitle();
        UpdateTrayIcon();
    });
}

void MainWindow::LoadWeekly(int station)
{
    if (station < 0 || station >= (int)stations_.size()) return;
    std::string id = stations_[station].id;
    if (weekly_.count(id) || weeklyLoading_.count(id)) return;
    weeklyLoading_.insert(id);
    weeklyFailed_.erase(id);
    SetStatus(LoadStr(IDS_ST_LOADING_PROGRAMS));
    struct R { std::map<std::string, std::vector<TimefreeProgram> > w; bool ok; };
    std::shared_ptr<R> r(new R());
    int gen = connectGen_;
    RunTask(hwnd_, [r, id]() { std::string e; r->ok = Radiko::GetWeeklyPrograms(id, r->w, e); },
            [this, r, id, gen]() {
        weeklyLoading_.erase(id);
        if (gen != connectGen_) return;
        if (!r->ok) { weeklyFailed_.insert(id); SetStatus(LoadStr(IDS_ST_PROGRAMS_FAILED)); }
        else { weekly_[id] = r->w; SetStatus(LoadStr(IDS_ST_READY)); }
        ShowList();
        UpdatePlayerUi();
    });
}

void MainWindow::RequestImage(const std::string& url)
{
    if (url.empty() || images_.count(url) || imagesLoading_.count(url)) return;
    imagesLoading_.insert(url);
    std::shared_ptr<HBITMAP> out(new HBITMAP(NULL));
    RunTask(hwnd_, [url, out]() {
        Bytes b; int st = 0; std::string e;
        if (Radiko::Get(url, b, st, e) && st == 200) *out = Images::Decode(b);
    }, [this, url, out]() {
        imagesLoading_.erase(url);
        images_[url] = *out;
        InvalidateRect(logo_, NULL, TRUE);
    });
}

// ---------------------------------------------------------------- ツリー・一覧

std::wstring MainWindow::DateLabel(const std::string& date) const
{
    int64_t t = ParseJst(date + "120000");
    std::wstring d = LocalDateText(t, true);
    std::vector<std::string> days = Radiko::TimefreeDays();
    if (!days.empty() && date == days[0]) return FormatStr(IDS_TODAY, d.c_str());
    if (days.size() > 1 && date == days[1]) return FormatStr(IDS_YESTERDAY, d.c_str());
    return d;
}

std::wstring MainWindow::AvailabilityText(TimefreeAvailability a) const
{
    switch (a) {
    case TF_NOT_YET: return LoadStr(IDS_TF_NOTYET);
    case TF_ON_AIR: return LoadStr(IDS_TF_ONAIR);
    case TF_EXPIRED: return LoadStr(IDS_TF_EXPIRED);
    case TF_NOT_ALLOWED: return LoadStr(IDS_TF_NOTALLOWED);
    default: return LoadStr(IDS_TF_AVAILABLE);
    }
}

void MainWindow::BuildTree()
{
    // 選択の復元用に現在の選択を文字にする
    int cur = CurrentNodeIndex();
    if (cur >= 0) {
        const Node& n = nodes_[cur];
        if (n.kind == NK_LIVE) pendingNode_ = L"live";
        else if (n.kind == NK_TF_ROOT) pendingNode_ = L"tf";
        else if (n.kind == NK_TF_STATION) pendingNode_ = L"tf:" + Utf8ToWide(stations_.size() > (size_t)n.station ? stations_[n.station].id : "");
        else pendingNode_ = L"tf:" + Utf8ToWide(stations_.size() > (size_t)n.station ? stations_[n.station].id : "") + L":" + Utf8ToWide(n.date);
    }
    SendMessageW(tree_, WM_SETREDRAW, FALSE, 0);
    nodes_.clear();
    TreeView_DeleteAllItems(tree_);
    std::vector<Node> pending;
    auto add = [&](HTREEITEM parent, const std::wstring& text, int image, NodeKind kind, int station, const std::string& date) {
        TVINSERTSTRUCTW is = { 0 };
        is.hParent = parent;
        is.hInsertAfter = TVI_LAST;
        is.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM;
        is.item.pszText = (LPWSTR)text.c_str();
        is.item.iImage = is.item.iSelectedImage = image;
        is.item.lParam = (LPARAM)nodes_.size();
        Node n = { kind, station, date, NULL };
        nodes_.push_back(n);
        HTREEITEM h = TreeView_InsertItem(tree_, &is);
        nodes_.back().item = h;
        return h;
    };
    add(TVI_ROOT, LoadStr(IDS_TREE_LIVE), ICON_LIVE, NK_LIVE, -1, "");
    HTREEITEM tf = add(TVI_ROOT, LoadStr(IDS_TREE_TIMEFREE), ICON_TIMEFREE, NK_TF_ROOT, -1, "");
    std::vector<std::string> days = Radiko::TimefreeDays();
    for (size_t i = 0; i < stations_.size(); i++) {
        HTREEITEM st = add(tf, stations_[i].name, ICON_STATION, NK_TF_STATION, (int)i, "");
        for (size_t d = 0; d < days.size(); d++) add(st, DateLabel(days[d]), ICON_DATE, NK_TF_DATE, (int)i, days[d]);
    }
    SendMessageW(tree_, WM_SETREDRAW, TRUE, 0);

    // 前回の選択を復元 (5-6)
    HTREEITEM sel = nodes_.empty() ? NULL : nodes_[0].item;
    std::wstring p = pendingNode_;
    if (p == L"tf") sel = tf;
    else if (p.compare(0, 3, L"tf:") == 0) {
        std::wstring rest = p.substr(3);
        size_t c = rest.find(L':');
        std::string sid = WideToUtf8(rest.substr(0, c));
        std::string date = c == std::wstring::npos ? "" : WideToUtf8(rest.substr(c + 1));
        for (size_t i = 0; i < nodes_.size(); i++) {
            if (nodes_[i].station < 0 || stations_[nodes_[i].station].id != sid) continue;
            if (nodes_[i].kind == NK_TF_STATION) sel = nodes_[i].item;
            if (nodes_[i].kind == NK_TF_DATE && nodes_[i].date == date) { sel = nodes_[i].item; break; }
        }
    }
    if (sel) {
        TreeView_SelectItem(tree_, sel);
        TreeView_EnsureVisible(tree_, sel);
    }
    InvalidateRect(tree_, NULL, TRUE);
    ShowList();
}

int MainWindow::CurrentNodeIndex() const
{
    if (!tree_) return -1;
    HTREEITEM h = TreeView_GetSelection(tree_);
    if (!h) return -1;
    TVITEMW it = { 0 };
    it.mask = TVIF_PARAM;
    it.hItem = h;
    if (!TreeView_GetItem(tree_, &it)) return -1;
    int i = (int)it.lParam;
    return i >= 0 && i < (int)nodes_.size() ? i : -1;
}

void MainWindow::ShowList()
{
    int cur = CurrentNodeIndex();
    // 選択中の項目を覚えておく
    const ListItem* old = SelectedItem();
    ListItem keep = old ? *old : ListItem{ IK_STATION, -1, "", -1 };
    bool hadSel = old != NULL;

    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list_);
    items_.clear();
    if (cur >= 0) {
        const Node n = nodes_[cur];
        switch (n.kind) {
        case NK_LIVE: SetupListColumns(LM_LIVE); FillListLive(); break;
        case NK_TF_ROOT: SetupListColumns(LM_STATIONS); FillListStations(); break;
        case NK_TF_STATION: SetupListColumns(LM_DATES); FillListDates(n.station); break;
        case NK_TF_DATE: SetupListColumns(LM_PROGRAMS); FillListPrograms(n.station, n.date); break;
        }
    }
    // 選択を復元。無ければ先頭を選ぶ (タイムフリーは聴ける最後の番組)
    int sel = -1;
    for (size_t i = 0; i < items_.size(); i++) {
        if (hadSel && items_[i].kind == keep.kind && items_[i].station == keep.station && items_[i].date == keep.date &&
            items_[i].program == keep.program) { sel = (int)i; break; }
    }
    if (sel < 0 && !items_.empty()) sel = 0;
    if (sel >= 0) {
        ListView_SetItemState(list_, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list_, sel, FALSE);
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_, NULL, TRUE);
    UpdateInfo();
    UpdateCommandStates();
}

static void SetSubItem(HWND list, int row, int col, const std::wstring& text)
{
    LVITEMW it = { 0 };
    it.iSubItem = col;
    it.pszText = (LPWSTR)text.c_str();
    SendMessageW(list, LVM_SETITEMTEXTW, row, (LPARAM)&it);
}

static int AddRow(HWND list, int image, const std::wstring& text, int index)
{
    LVITEMW it = { 0 };
    it.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
    it.iItem = index;
    it.iImage = image;
    it.pszText = (LPWSTR)text.c_str();
    it.lParam = index;
    return (int)SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&it);
}

void MainWindow::FillListLive()
{
    for (size_t i = 0; i < stations_.size(); i++) {
        ListItem li = { IK_STATION, (int)i, "", -1 };
        items_.push_back(li);
        AddRow(list_, ICON_STATION, stations_[i].name, (int)i);
    }
    RefreshListTexts();
}

void MainWindow::FillListStations()
{
    for (size_t i = 0; i < stations_.size(); i++) {
        ListItem li = { IK_STATION_FOLDER, (int)i, "", -1 };
        items_.push_back(li);
        AddRow(list_, ICON_STATION, stations_[i].name, (int)i);
    }
    RefreshListTexts();
}

void MainWindow::FillListDates(int station)
{
    std::vector<std::string> days = Radiko::TimefreeDays();
    for (size_t i = 0; i < days.size(); i++) {
        ListItem li = { IK_DATE_FOLDER, station, days[i], -1 };
        items_.push_back(li);
        AddRow(list_, ICON_DATE, DateLabel(days[i]), (int)i);
    }
    LoadWeekly(station);
    RefreshListTexts();
}

void MainWindow::FillListPrograms(int station, const std::string& date)
{
    if (station < 0 || station >= (int)stations_.size()) return;
    const std::string& id = stations_[station].id;
    std::map<std::string, std::map<std::string, std::vector<TimefreeProgram> > >::iterator w = weekly_.find(id);
    if (w == weekly_.end()) { LoadWeekly(station); return; }
    std::map<std::string, std::vector<TimefreeProgram> >::iterator d = w->second.find(date);
    if (d == w->second.end()) return;
    for (size_t i = 0; i < d->second.size(); i++) {
        ListItem li = { IK_PROGRAM, station, date, (int)i };
        items_.push_back(li);
        AddRow(list_, ICON_PROGRAM, TimeRangeText(d->second[i].info.start, d->second[i].info.end), (int)i);
    }
    RefreshListTexts();
}

const TimefreeProgram* MainWindow::ProgramOf(const ListItem& it) const
{
    if (it.kind != IK_PROGRAM || it.station < 0 || it.station >= (int)stations_.size()) return NULL;
    std::map<std::string, std::map<std::string, std::vector<TimefreeProgram> > >::const_iterator w = weekly_.find(stations_[it.station].id);
    if (w == weekly_.end()) return NULL;
    std::map<std::string, std::vector<TimefreeProgram> >::const_iterator d = w->second.find(it.date);
    if (d == w->second.end() || it.program < 0 || it.program >= (int)d->second.size()) return NULL;
    return &d->second[it.program];
}

void MainWindow::RefreshListTexts()
{
    for (size_t i = 0; i < items_.size(); i++) {
        const ListItem& it = items_[i];
        int row = (int)i;
        if (it.kind == IK_STATION) {
            const Station& s = stations_[it.station];
            bool playing = player_->IsActive() && !playingTimefree_ && playingStation_ == it.station;
            LVITEMW li = { 0 };
            li.mask = LVIF_IMAGE;
            li.iItem = row;
            li.iImage = playing ? ICON_PLAYING : ICON_STATION;
            ListView_SetItem(list_, &li);
            SetSubItem(list_, row, 1, s.now.Valid() ? s.now.title : L"");
            SetSubItem(list_, row, 2, s.now.Valid() ? TimeRangeText(s.now.start, s.now.end) : L"");
            // 再生中は色やアイコンだけでなく文字でも示す (10-1)
            SetSubItem(list_, row, 3, playing ? LoadStr(IDS_STATE_PLAYING) : L"");
            SetSubItem(list_, row, 4, s.now.Valid() ? s.now.Summary() : L"");
        } else if (it.kind == IK_STATION_FOLDER) {
            const Station& s = stations_[it.station];
            SetSubItem(list_, row, 1, s.now.Valid() ? s.now.title : L"");
        } else if (it.kind == IK_DATE_FOLDER) {
            std::wstring count;
            std::map<std::string, std::map<std::string, std::vector<TimefreeProgram> > >::iterator w = weekly_.find(stations_[it.station].id);
            if (w != weekly_.end()) {
                std::map<std::string, std::vector<TimefreeProgram> >::iterator d = w->second.find(it.date);
                count = FormatStr(IDS_PROGRAMS_COUNT, d == w->second.end() ? 0 : (int)d->second.size());
            }
            SetSubItem(list_, row, 1, count);
        } else if (it.kind == IK_PROGRAM) {
            const TimefreeProgram* p = ProgramOf(it);
            if (!p) continue;
            bool playing = player_->IsActive() && playingTimefree_ && playingProgram_.stationId == p->stationId &&
                           playingProgram_.info.start == p->info.start;
            LVITEMW li = { 0 };
            li.mask = LVIF_IMAGE;
            li.iItem = row;
            li.iImage = playing ? ICON_PLAYING : (p->availability == TF_AVAILABLE ? ICON_PROGRAM : ICON_UNAVAILABLE);
            ListView_SetItem(list_, &li);
            SetSubItem(list_, row, 1, p->info.title);
            SetSubItem(list_, row, 2, p->info.performer);
            SetSubItem(list_, row, 3, playing ? LoadStr(IDS_STATE_PLAYING) : AvailabilityText(p->availability));
            SetSubItem(list_, row, 4, p->info.Summary());
        }
    }
}

int MainWindow::SelectedListIndex() const
{
    if (!list_) return -1;
    int i = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
    return i >= 0 && i < (int)items_.size() ? i : -1;
}

const MainWindow::ListItem* MainWindow::SelectedItem() const
{
    int i = SelectedListIndex();
    return i >= 0 ? &items_[i] : NULL;
}

std::wstring MainWindow::ItemText(const ListItem& it) const
{
    if (it.kind == IK_STATION) {
        const Station& s = stations_[it.station];
        if (!s.now.Valid()) return FormatStr(IDS_INFO_NOPROGRAM, s.name.c_str());
        return FormatStr(IDS_INFO_FMT, s.now.title.c_str(), (LoadStr(IDS_PROP_LIVE) + L"  " + TimeRangeText(s.now.start, s.now.end)).c_str(),
                         s.name.c_str(), s.now.performer.c_str(), s.now.description.c_str());
    }
    if (it.kind == IK_PROGRAM) {
        const TimefreeProgram* p = ProgramOf(it);
        if (!p) return L"";
        std::wstring when = LocalDateText(p->info.start, true) + L"  " + TimeRangeText(p->info.start, p->info.end) +
                            L"  (" + AvailabilityText(p->availability) + L")";
        return FormatStr(IDS_INFO_FMT, p->info.title.c_str(), when.c_str(), stations_[it.station].name.c_str(),
                         p->info.performer.c_str(), p->info.description.c_str());
    }
    if (it.kind == IK_STATION_FOLDER) return FormatStr(IDS_INFO_STATION_FOLDER, stations_[it.station].name.c_str());
    if (it.kind == IK_DATE_FOLDER) return FormatStr(IDS_INFO_DATE_FOLDER, DateLabel(it.date).c_str());
    return L"";
}

void MainWindow::UpdateInfo()
{
    if (!info_) return;
    std::wstring text;
    const ListItem* it = SelectedItem();
    int cur = CurrentNodeIndex();
    if (connectFailed_ && stations_.empty()) text = LoadStr(IDS_INFO_CONNECT_FAILED);
    else if (connecting_ && stations_.empty()) text = LoadStr(IDS_INFO_LOADING);
    else if (it) text = ItemText(*it);
    else if (cur >= 0 && nodes_[cur].kind == NK_TF_DATE) {
        const std::string& id = stations_[nodes_[cur].station].id;
        if (weeklyLoading_.count(id) || !weekly_.count(id)) text = weeklyFailed_.count(id) ? LoadStr(IDS_ST_PROGRAMS_FAILED) : LoadStr(IDS_INFO_LOADING);
        else text = LoadStr(IDS_INFO_NOPROGRAMS_DAY);
    } else if (cur >= 0 && nodes_[cur].kind == NK_TF_ROOT) text = LoadStr(IDS_INFO_TF_FOLDER);
    else text = LoadStr(IDS_INFO_SELECT);
    // 改行を \r\n にそろえる
    std::wstring t;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) t += L'\r';
        t += text[i];
    }
    wchar_t cur2[4096];
    GetWindowTextW(info_, cur2, 4096);
    if (t != cur2) SetWindowTextW(info_, t.c_str());
    InvalidateRect(logo_, NULL, TRUE);
}

// ---------------------------------------------------------------- 再生

bool MainWindow::CanPlaySelection() const
{
    const ListItem* it = SelectedItem();
    if (!it || !auth_.Ok()) return false;
    if (it->kind == IK_STATION) return true;
    if (it->kind == IK_PROGRAM) { const TimefreeProgram* p = ProgramOf(*it); return p && p->availability == TF_AVAILABLE; }
    return false;
}

void MainWindow::PlaySelection()
{
    const ListItem* it = SelectedItem();
    if (!it) return;
    if (!auth_.Ok()) { MessageBoxW(hwnd_, LoadStr(IDS_ERR_NOT_CONNECTED).c_str(), LoadStr(IDS_APPNAME).c_str(), MB_ICONWARNING); return; }
    if (it->kind == IK_STATION) {
        if (player_->IsActive() && !playingTimefree_ && playingStation_ == it->station) return;   // 再生中
        playingStation_ = it->station;
        playingTimefree_ = false;
        player_->PlayLive(stations_[it->station].id);
    } else if (it->kind == IK_PROGRAM) {
        const TimefreeProgram* p = ProgramOf(*it);
        if (!p) return;
        if (p->availability != TF_AVAILABLE) {
            // 使えない理由を示す (1-2: 問題と理由)
            MessageBoxW(hwnd_, FormatStr(IDS_MSG_NOT_AVAILABLE, p->info.title.c_str(), AvailabilityText(p->availability).c_str()).c_str(),
                        LoadStr(IDS_APPNAME).c_str(), MB_ICONINFORMATION);
            return;
        }
        bool same = player_->IsActive() && playingTimefree_ && playingProgram_.stationId == p->stationId && playingProgram_.info.start == p->info.start;
        if (same) { if (player_->State() == PS_PAUSED) player_->Resume(); return; }
        playingStation_ = it->station;
        playingTimefree_ = true;
        playingProgram_ = *p;
        player_->PlayTimefree(p->stationId, p->info, 0);
    } else {
        OpenSelection();
        return;
    }
    UpdatePlayerUi();
}

void MainWindow::PlayPause()
{
    if (player_->IsActive() && playingTimefree_) {
        if (player_->State() == PS_PAUSED) player_->Resume(); else player_->Pause();
        UpdatePlayerUi();
        return;
    }
    PlaySelection();
}

void MainWindow::StopPlayback()
{
    player_->Stop();
    playingStation_ = -1;
    playingTimefree_ = false;
    SetStatus(LoadStr(IDS_ST_STOPPED));
    UpdatePlayerUi();
}

void MainWindow::Seek(int delta)
{
    if (!player_->IsActive() || !playingTimefree_) return;
    int64_t p = player_->Position() + delta;
    player_->Seek(std::max<int64_t>(0, std::min<int64_t>(p, player_->Duration() - 1)));
    UpdatePosition();
}

void MainWindow::SetVolume(int v, bool updateSlider)
{
    volume_ = std::max(0, std::min(100, v));
    player_->SetVolume(muted_ ? 0 : volume_);
    if (updateSlider) SendMessageW(vol_, TBM_SETPOS, TRUE, volume_);
}

void MainWindow::UpdatePlayerUi()
{
    PlayerState st = player_->State();
    bool active = st != PS_STOPPED;
    if (!active) { playingStation_ = active ? playingStation_ : -1; }
    std::wstring name = playingStation_ >= 0 && playingStation_ < (int)stations_.size() ? stations_[playingStation_].name : L"";
    std::wstring prog = playingTimefree_ ? playingProgram_.info.title :
                        (playingStation_ >= 0 && playingStation_ < (int)stations_.size() ? stations_[playingStation_].now.title : L"");
    if (active) {
        if (st == PS_CONNECTING || st == PS_BUFFERING) SetStatus(FormatStr(IDS_ST_CONNECTING_TO, name.c_str()));
        else if (st == PS_PAUSED) SetStatus(FormatStr(IDS_ST_PAUSED, name.c_str()));
        else if (playingTimefree_) SetStatus(FormatStr(IDS_ST_TF_PLAYING, name.c_str(), prog.c_str()));
        else if (!prog.empty()) SetStatus(FormatStr(IDS_ST_PLAYING_PROGRAM, name.c_str(), prog.c_str()));
        else SetStatus(FormatStr(IDS_ST_PLAYING, name.c_str()));
        // 処理中は矢印＋砂時計 (4-1)
    }
    // ボタンの文字: タイムフリー再生中は一時停止
    bool pauseLabel = active && playingTimefree_ && st != PS_PAUSED;
    SetWindowTextW(btnPlay_, LoadStr(pauseLabel ? IDS_BTN_PAUSE : IDS_BTN_PLAY).c_str());
    EnableWindow(pos_, active && playingTimefree_);
    if (active && playingTimefree_) {
        SetTimer(hwnd_, TIMER_POS, 500, NULL);
        SendMessageW(pos_, TBM_SETRANGE, TRUE, MAKELPARAM(0, std::min<int64_t>(30000, std::max<int64_t>(1, player_->Duration()))));
        SendMessageW(pos_, TBM_SETPAGESIZE, 0, 60);
        SendMessageW(pos_, TBM_SETLINESIZE, 0, 10);
        UpdatePosition();
    } else {
        KillTimer(hwnd_, TIMER_POS);
        SendMessageW(pos_, TBM_SETPOS, TRUE, 0);
        SetWindowTextW(posText_, LoadStr(IDS_POS_LIVE).c_str());
    }
    RefreshListTexts();
    UpdateTitle();
    UpdateTrayIcon();
    UpdateCommandStates();
}

void MainWindow::UpdatePosition()
{
    if (!player_->IsActive() || !playingTimefree_) return;
    int64_t dur = player_->Duration();
    int64_t pos = seekDragging_ ? SendMessageW(pos_, TBM_GETPOS, 0, 0) : player_->Position();
    if (!seekDragging_) SendMessageW(pos_, TBM_SETPOS, TRUE, (LPARAM)std::min<int64_t>(pos, dur));
    SetWindowTextW(posText_, FormatStr(IDS_POS_TEXT, DurationText(pos).c_str(), DurationText(dur).c_str()).c_str());
}

void MainWindow::UpdateTitle()
{
    // 5-3: ツールなので「アプリ名 - 再生中の局」
    std::wstring t = LoadStr(IDS_APPNAME);
    if (player_ && player_->IsActive() && playingStation_ >= 0 && playingStation_ < (int)stations_.size())
        t = FormatStr(IDS_TITLE_PLAYING, stations_[playingStation_].name.c_str());
    wchar_t cur[512];
    GetWindowTextW(hwnd_, cur, 512);
    if (t != cur) SetWindowTextW(hwnd_, t.c_str());
}

void MainWindow::SetStatus(const std::wstring& text)
{
    if (status_) SendMessageW(status_, SB_SETTEXTW, 0, (LPARAM)text.c_str());
}

void MainWindow::ShowPlayError()
{
    std::wstring err = player_->LastError();
    std::wstring name = playingStation_ >= 0 && playingStation_ < (int)stations_.size() ? stations_[playingStation_].name : L"radiko";
    StopPlayback();
    if (err.empty()) err = LoadStr(IDS_ERR_STREAM_LOST);
    SetStatus(err);
    std::wstring msg = FormatStr(IDS_MSG_PLAY_FAILED, name.c_str(), err.c_str());
    if (GetForegroundWindow() != hwnd_) {
        // 非アクティブ時はメッセージを前面に出さず、タスク バー ボタンを点滅させる (8-8)
        FLASHWINFO fi = { sizeof(fi), hwnd_, FLASHW_ALL, 3, 0 };
        FlashWindowEx(&fi);
        return;
    }
    MessageBoxW(hwnd_, msg.c_str(), LoadStr(IDS_APPNAME).c_str(), MB_ICONWARNING);
}

// ---------------------------------------------------------------- コマンド

void MainWindow::UpdateCommandStates()
{
    if (!toolbar_) return;
    PlayerState st = player_->State();
    bool active = st != PS_STOPPED;
    bool can = CanPlaySelection();
    const ListItem* it = SelectedItem();
    bool sel = it != NULL;
    bool tfPlaying = active && playingTimefree_;
    SendMessageW(toolbar_, TB_ENABLEBUTTON, ID_PLAY_PLAY, MAKELONG(can || (tfPlaying && st == PS_PAUSED), 0));
    SendMessageW(toolbar_, TB_ENABLEBUTTON, ID_PLAY_PAUSE, MAKELONG(tfPlaying && st != PS_PAUSED, 0));
    SendMessageW(toolbar_, TB_ENABLEBUTTON, ID_PLAY_STOP, MAKELONG(active, 0));
    SendMessageW(toolbar_, TB_ENABLEBUTTON, ID_FILE_PROPERTIES, MAKELONG(sel && (it->kind == IK_STATION || it->kind == IK_PROGRAM), 0));
    SendMessageW(toolbar_, TB_ENABLEBUTTON, ID_VIEW_REFRESH, MAKELONG(!connecting_, 0));
    // 一時停止中は再生ボタンを押下状態の逆として扱わない (状態は文字で示す)
    EnableWindow(btnPlay_, can || tfPlaying);
    EnableWindow(btnStop_, active);
}

void MainWindow::OpenSelection()
{
    const ListItem* it = SelectedItem();
    if (!it) return;
    for (size_t i = 0; i < nodes_.size(); i++) {
        bool match = (it->kind == IK_STATION_FOLDER && nodes_[i].kind == NK_TF_STATION && nodes_[i].station == it->station) ||
                     (it->kind == IK_DATE_FOLDER && nodes_[i].kind == NK_TF_DATE && nodes_[i].station == it->station && nodes_[i].date == it->date);
        if (match) {
            TreeView_SelectItem(tree_, nodes_[i].item);
            TreeView_EnsureVisible(tree_, nodes_[i].item);
            SetFocus(list_);
            return;
        }
    }
}

void MainWindow::ShowProperties()
{
    const ListItem* it = SelectedItem();
    if (!it || (it->kind != IK_STATION && it->kind != IK_PROGRAM)) return;
    PropData d;
    std::string img;
    std::wstring key;
    if (it->kind == IK_STATION) {
        const Station& s = stations_[it->station];
        d.title = s.now.Valid() ? s.now.title : s.name;
        d.station = s.name;
        d.time = s.now.Valid() ? LoadStr(IDS_PROP_LIVE) + L"  " + TimeRangeText(s.now.start, s.now.end) : LoadStr(IDS_PROP_LIVE);
        d.performer = s.now.performer;
        d.state = LoadStr(IDS_PROP_LIVE);
        d.description = s.now.description;
        img = !s.now.imageUrl.empty() ? s.now.imageUrl : s.logoUrl;
        key = L"live:" + Utf8ToWide(s.id) + L":" + std::to_wstring((long long)s.now.start);
    } else {
        const TimefreeProgram* p = ProgramOf(*it);
        if (!p) return;
        d.title = p->info.title;
        d.station = stations_[it->station].name;
        d.time = LocalDateText(p->info.start, true) + L"  " + TimeRangeText(p->info.start, p->info.end);
        d.performer = p->info.performer;
        d.state = AvailabilityText(p->availability);
        d.description = p->info.description;
        img = !p->info.imageUrl.empty() ? p->info.imageUrl : stations_[it->station].logoUrl;
        key = L"tf:" + Utf8ToWide(p->stationId) + L":" + std::to_wstring((long long)p->info.start);
    }
    d.name = d.title;
    // 同じ対象のシートが開いていればアクティブにする (4-10)
    std::map<std::wstring, HWND>::iterator open = propSheets_.find(key);
    if (open != propSheets_.end() && IsWindow(open->second)) {
        SetForegroundWindow(open->second);
        return;
    }
    std::map<std::string, HBITMAP>::iterator im = images_.find(img);
    d.image = im != images_.end() ? im->second : NULL;
    if (!d.image) RequestImage(img);
    HWND sheet = ShowPropertySheet(hwnd_, d);
    if (sheet) propSheets_[key] = sheet;
}

void MainWindow::CopySelection()
{
    // フォーカスが詳細テキストにあり選択範囲があれば、その文字をコピー
    if (GetFocus() == info_) {
        DWORD s = 0, e = 0;
        SendMessageW(info_, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
        if (e > s) { SendMessageW(info_, WM_COPY, 0, 0); return; }
    }
    const ListItem* it = SelectedItem();
    if (!it) return;
    std::wstring text = ItemText(*it);
    if (text.empty() || !OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (g) {
        memcpy(GlobalLock(g), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
}

void MainWindow::MovePane(bool forward)
{
    // ペイン間の移動 (8-1): ツリー → 一覧 → 詳細 → プレーヤー バー
    // プレーヤー バーでは最初に使えるコントロール (再生位置 → 再生 → 音量) へ
    HWND bar = IsWindowEnabled(pos_) ? pos_ : IsWindowEnabled(btnPlay_) ? btnPlay_ : vol_;
    HWND order[] = { tree_, list_, info_, bar };
    int n = 4, cur = -1;
    HWND f = GetFocus();
    for (int i = 0; i < n; i++) if (f == order[i] || IsChild(order[i], f)) cur = i;
    if (cur < 0 && (f == btnPlay_ || f == btnStop_ || f == pos_ || f == vol_)) cur = 3;
    for (int k = 1; k <= n; k++) {
        int i = ((cur < 0 ? (forward ? -1 : 0) : cur) + (forward ? k : -k) + n * 2) % n;
        if (IsWindowEnabled(order[i]) && IsWindowVisible(order[i])) { SetFocus(order[i]); break; }
    }
    SendMessageW(hwnd_, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
}

void MainWindow::OnCommand(int id, int code, HWND ctl)
{
    switch (id) {
    case ID_FILE_PROPERTIES: ShowProperties(); break;
    case ID_FILE_EXIT: DestroyWindow(hwnd_); break;
    case ID_EDIT_COPY: CopySelection(); break;
    case ID_VIEW_TOOLBAR:
        showToolbar_ = !showToolbar_;
        ShowWindow(toolbar_, showToolbar_ ? SW_SHOW : SW_HIDE);
        Layout();
        break;
    case ID_VIEW_TB_LARGE:
    case ID_VIEW_TB_LABELS:
        if (id == ID_VIEW_TB_LARGE) tbLarge_ = !tbLarge_; else tbLabels_ = !tbLabels_;
        CreateToolbar();
        UpdateCommandStates();
        Layout();
        break;
    case ID_VIEW_STATUSBAR:
        showStatus_ = !showStatus_;
        ShowWindow(status_, showStatus_ ? SW_SHOW : SW_HIDE);
        Layout();
        break;
    case ID_VIEW_LIVE:
    case ID_VIEW_TIMEFREE:
        for (size_t i = 0; i < nodes_.size(); i++)
            if (nodes_[i].kind == (id == ID_VIEW_LIVE ? NK_LIVE : NK_TF_ROOT)) { TreeView_SelectItem(tree_, nodes_[i].item); break; }
        break;
    case ID_VIEW_SPLIT: BeginKeyboardSplit(); break;
    case ID_VIEW_REFRESH: Connect(); break;
    case ID_VIEW_TRAYICON:
        trayIcon_ = !trayIcon_;
        if (trayIcon_) UpdateTrayIcon(); else RemoveTrayIcon();
        break;
    case ID_PLAY_PLAYPAUSE: PlayPause(); break;
    case ID_PLAY_PLAY:
        if (player_->IsActive() && playingTimefree_ && player_->State() == PS_PAUSED && !CanPlaySelection()) player_->Resume();
        else PlaySelection();
        UpdatePlayerUi();
        break;
    case ID_PLAY_PAUSE: player_->Pause(); UpdatePlayerUi(); break;
    case ID_PLAY_STOP: StopPlayback(); break;
    case ID_PLAY_BACK: Seek(-10); break;
    case ID_PLAY_FORWARD: Seek(30); break;
    case ID_PLAY_VOLUP: SetVolume(volume_ + 10, true); break;
    case ID_PLAY_VOLDOWN: SetVolume(volume_ - 10, true); break;
    case ID_PLAY_MUTE: muted_ = !muted_; SetVolume(volume_, false); break;
    case ID_HELP_TOPICS:
        if (!Help::ShowTopic(hwnd_, L"index.htm"))
            MessageBoxW(hwnd_, LoadStr(IDS_HELP_MISSING).c_str(), LoadStr(IDS_APPNAME).c_str(), MB_ICONWARNING);
        break;
    case ID_HELP_ABOUT: ShowAboutDialog(hwnd_); break;
    case ID_NEXTPANE: MovePane(true); break;
    case ID_PREVPANE: MovePane(false); break;
    case ID_ITEM_OPEN: OpenSelection(); break;
    case ID_TRAY_OPEN:
        ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd_);
        break;
    case IDC_BTN_PLAY: if (code == BN_CLICKED) PlayPause(); break;
    case IDC_BTN_STOP: if (code == BN_CLICKED) StopPlayback(); break;
    }
    (void)ctl;
}

void MainWindow::OnNotify(NMHDR* nm, LRESULT& result)
{
    if (nm->hwndFrom == tree_) {
        if (nm->code == TVN_SELCHANGEDW) {
            ShowList();
            int cur = CurrentNodeIndex();
            if (cur >= 0 && (nodes_[cur].kind == NK_TF_STATION || nodes_[cur].kind == NK_TF_DATE)) LoadWeekly(nodes_[cur].station);
        } else if (nm->code == NM_RETURN) {
            SetFocus(list_);
            result = TRUE;
        }
    } else if (nm->hwndFrom == list_) {
        if (nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW* lv = (NMLISTVIEW*)nm;
            if (lv->uChanged & LVIF_STATE) { UpdateInfo(); UpdateCommandStates(); }
        } else if (nm->code == NM_DBLCLK || nm->code == NM_RETURN) {
            // 既定のコマンド (4-9): 局・番組は再生、フォルダーは開く
            const ListItem* it = SelectedItem();
            if (it && (it->kind == IK_STATION_FOLDER || it->kind == IK_DATE_FOLDER)) OpenSelection();
            else if (it) PlaySelection();
        } else if (nm->code == LVN_GETINFOTIPW) {
            NMLVGETINFOTIPW* tip = (NMLVGETINFOTIPW*)nm;
            if (tip->iItem >= 0 && tip->iItem < (int)items_.size()) {
                std::wstring t = ItemText(items_[tip->iItem]);
                if (t.size() > 300) t = t.substr(0, 300) + L"...";
                lstrcpynW(tip->pszText, t.c_str(), tip->cchTextMax);
            }
        }
    } else if (nm->code == TTN_GETDISPINFOW) {
        NMTTDISPINFOW* di = (NMTTDISPINFOW*)nm;
        UINT sid = 0;
        switch (nm->idFrom) {
        case ID_PLAY_PLAY: sid = IDS_TIP_PLAY; break;
        case ID_PLAY_PAUSE: sid = IDS_TIP_PAUSE; break;
        case ID_PLAY_STOP: sid = IDS_TIP_STOP; break;
        case ID_VIEW_REFRESH: sid = IDS_TIP_REFRESH; break;
        case ID_FILE_PROPERTIES: sid = IDS_TIP_PROPERTIES; break;
        }
        if (sid) {
            static std::wstring tipText;
            tipText = LoadStr(sid);
            di->lpszText = (LPWSTR)tipText.c_str();
        }
    } else if (nm->hwndFrom == toolbar_ && nm->code == TBN_HOTITEMCHANGE) {
        // ツール ボタンの説明をステータス バーに (9-4)
        NMTBHOTITEM* h = (NMTBHOTITEM*)nm;
        if (!(h->dwFlags & HICF_LEAVING) && h->idNew) {
            bool enabled = SendMessageW(toolbar_, TB_ISBUTTONENABLED, h->idNew, 0) != 0;
            std::wstring t = LoadStr((enabled ? IDS_MENUHELP_BASE : IDS_MENUWHY_BASE) + h->idNew);
            if (t.empty()) t = LoadStr(IDS_MENUHELP_BASE + h->idNew);
            SendMessageW(status_, SB_SIMPLE, TRUE, 0);
            SendMessageW(status_, SB_SETTEXTW, SB_SIMPLEID, (LPARAM)t.c_str());
        } else {
            SendMessageW(status_, SB_SIMPLE, FALSE, 0);
        }
    }
}

void MainWindow::OnContextMenu(HWND src, int x, int y)
{
    HMENU menu = NULL;
    bool keyboard = x == -1 && y == -1;
    POINT pt = { x, y };
    if (src == list_) {
        int idx = -1;
        if (!keyboard) {
            // 右クリックした項目を選択してからメニュー (6-8)
            LVHITTESTINFO ht = { 0 };
            ht.pt = pt;
            ScreenToClient(list_, &ht.pt);
            idx = ListView_HitTest(list_, &ht);
            if (idx >= 0) ListView_SetItemState(list_, idx, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        } else {
            idx = SelectedListIndex();
            RECT r = { 0 };
            if (idx >= 0) { ListView_GetItemRect(list_, idx, &r, LVIR_LABEL); }
            else GetClientRect(list_, &r);
            pt.x = r.left + 8; pt.y = r.top + (idx >= 0 ? (r.bottom - r.top) / 2 : 8);
            ClientToScreen(list_, &pt);
        }
        const ListItem* it = idx >= 0 ? SelectedItem() : NULL;
        int which = POPUP_LISTBG;
        if (it) which = it->kind == IK_STATION ? POPUP_STATION : it->kind == IK_PROGRAM ? POPUP_PROGRAM : POPUP_FOLDER;
        menu = GetSubMenu(popups_, which);
        if (which == POPUP_STATION || which == POPUP_PROGRAM) {
            SetMenuDefaultItem(menu, ID_PLAY_PLAY, FALSE);   // 既定のコマンドは太字 (6-14)
            EnableMenuItem(menu, ID_PLAY_PLAY, CanPlaySelection() ? MF_ENABLED : MF_GRAYED);
        } else if (which == POPUP_FOLDER) SetMenuDefaultItem(menu, ID_ITEM_OPEN, FALSE);
        EnableMenuItem(menu, ID_VIEW_REFRESH, connecting_ ? MF_GRAYED : MF_ENABLED);
    } else if (src == tree_) {
        HTREEITEM h = NULL;
        if (!keyboard) {
            TVHITTESTINFO ht = { 0 };
            ht.pt = pt;
            ScreenToClient(tree_, &ht.pt);
            h = TreeView_HitTest(tree_, &ht);
            if (h) TreeView_SelectItem(tree_, h);
        } else {
            h = TreeView_GetSelection(tree_);
            RECT r = { 0 };
            if (h) TreeView_GetItemRect(tree_, h, &r, TRUE);
            pt.x = r.left + 8; pt.y = (r.top + r.bottom) / 2;
            ClientToScreen(tree_, &pt);
        }
        menu = GetSubMenu(popups_, POPUP_LISTBG);
        EnableMenuItem(menu, ID_VIEW_REFRESH, connecting_ ? MF_GRAYED : MF_ENABLED);
    }
    if (!menu) return;
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd_, NULL);
}

// ---------------------------------------------------------------- 分割 (5-13)

void MainWindow::SetSplit(int x)
{
    RECT rc;
    GetClientRect(hwnd_, &rc);
    splitX_ = std::max(DluX(60), std::min(x, (int)rc.right - 2 * DluX(7) - DluX(120)));
    Layout();
}

void MainWindow::BeginKeyboardSplit()
{
    splitKeyboard_ = true;
    splitOrig_ = splitX_;
    SetFocus(hwnd_);
    // ポインターを分割バーに置いて形を変える
    RECT rc;
    GetWindowRect(tree_, &rc);
    POINT p = { rc.right + DluX(2), (rc.top + rc.bottom) / 2 };
    SetCursorPos(p.x, p.y);
    SetCursor(LoadCursorW(NULL, IDC_SIZEWE));
}

void MainWindow::EndKeyboardSplit(bool commit)
{
    if (!splitKeyboard_) return;
    splitKeyboard_ = false;
    if (!commit) SetSplit(splitOrig_);
    SetFocus(tree_);
}

// ---------------------------------------------------------------- 通知領域 (8-7)

void MainWindow::UpdateTrayIcon()
{
    if (!trayIcon_) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = NOTIFYICONDATAW_V2_SIZE;   // XP でも使える構造体サイズ
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 16, 16, 0);
    std::wstring tip = LoadStr(IDS_TRAY_TIP_IDLE);
    if (player_->IsActive() && playingStation_ >= 0 && playingStation_ < (int)stations_.size()) {
        tip = FormatStr(IDS_TITLE_PLAYING, stations_[playingStation_].name.c_str());
        std::wstring prog = playingTimefree_ ? playingProgram_.info.title : stations_[playingStation_].now.title;
        if (!prog.empty()) tip += L"\n" + prog;
    }
    lstrcpynW(nid.szTip, tip.c_str(), 128);
    Shell_NotifyIconW(trayAdded_ ? NIM_MODIFY : NIM_ADD, &nid);
    trayAdded_ = true;
    if (nid.hIcon) DestroyIcon(nid.hIcon);
}

void MainWindow::RemoveTrayIcon()
{
    if (!trayAdded_) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = NOTIFYICONDATAW_V2_SIZE;
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded_ = false;
}

// ---------------------------------------------------------------- 状態の保存・復元 (3-7, 5-6)

void MainWindow::SaveState()
{
    WINDOWPLACEMENT wp = { sizeof(wp) };
    if (GetWindowPlacement(hwnd_, &wp)) Settings::SetBinary(L"WindowPlacement", &wp, sizeof(wp));
    Settings::SetDword(L"SplitPos", (DWORD)MulDiv(splitX_, 4, baseX_));   // DLU で保存 (フォント変更に追従)
    Settings::SetDword(L"ShowToolbar", showToolbar_);
    Settings::SetDword(L"ShowStatusBar", showStatus_);
    Settings::SetDword(L"ToolbarLarge", tbLarge_);
    Settings::SetDword(L"ToolbarLabels", tbLabels_);
    Settings::SetDword(L"TrayIcon", trayIcon_);
    Settings::SetDword(L"Volume", volume_);
    Settings::SetDword(L"Muted", muted_);
    int cur = CurrentNodeIndex();
    if (cur >= 0) {
        const Node& n = nodes_[cur];
        std::wstring s = n.kind == NK_LIVE ? L"live" : n.kind == NK_TF_ROOT ? L"tf" :
                         L"tf:" + Utf8ToWide(stations_[n.station].id) + (n.kind == NK_TF_DATE ? L":" + Utf8ToWide(n.date) : L"");
        Settings::SetString(L"LastNode", s);
    }
    int m = listMode_;
    listMode_ = -1;
    SetupListColumns(m == LM_LIVE ? LM_PROGRAMS : LM_LIVE);   // 現在の列幅を保存させる
    (void)m;
}

void MainWindow::RestorePlacement(int nCmdShow)
{
    DWORD split = Settings::GetDword(L"SplitPos", 0);
    if (split) splitX_ = DluX((int)split);
    WINDOWPLACEMENT wp;
    if (Settings::GetBinary(L"WindowPlacement", &wp, sizeof(wp)) && wp.length == sizeof(wp)) {
        // タイトル バーが画面内に見えることを確認 (5-6)
        RECT r = wp.rcNormalPosition;
        RECT title = { r.left, r.top, r.right, r.top + GetSystemMetrics(SM_CYCAPTION) };
        HMONITOR mon = MonitorFromRect(&title, MONITOR_DEFAULTTONULL);
        if (mon) {
            if (wp.showCmd == SW_SHOWMINIMIZED || wp.showCmd == SW_MINIMIZE) wp.showCmd = SW_SHOWNORMAL;
            if (nCmdShow != SW_SHOWDEFAULT && nCmdShow != SW_SHOWNORMAL && nCmdShow != SW_SHOW) wp.showCmd = nCmdShow;
            SetWindowPlacement(hwnd_, &wp);
            return;
        }
    }
    // 初回: 作業領域に収まる妥当な大きさ (10-21: 640x480 でも収まる)
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = std::min(DluX(460), (int)(work.right - work.left)), h = std::min(DluY(300), (int)(work.bottom - work.top));
    SetWindowPos(hwnd_, NULL, work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h, SWP_NOZORDER);
    ShowWindow(hwnd_, nCmdShow);
}

// ---------------------------------------------------------------- メッセージ

bool MainWindow::PreTranslate(MSG* msg)
{
    // モードレスのプロパティ シート
    for (std::map<std::wstring, HWND>::iterator it = propSheets_.begin(); it != propSheets_.end();) {
        HWND s = it->second;
        if (!IsWindow(s) || !PropSheet_GetCurrentPageHwnd(s)) {
            if (IsWindow(s)) DestroyWindow(s);
            ReleasePropertySheet(s);
            it = propSheets_.erase(it);
            continue;
        }
        if (PropSheet_IsDialogMessage(s, msg)) return true;
        ++it;
    }
    if (msg->hwnd != hwnd_ && !IsChild(hwnd_, msg->hwnd)) return false;
    if (splitKeyboard_ && msg->message == WM_KEYDOWN) {
        int step = DluX(4);
        switch (msg->wParam) {
        case VK_LEFT: SetSplit(splitX_ - step); return true;
        case VK_RIGHT: SetSplit(splitX_ + step); return true;
        case VK_RETURN: EndKeyboardSplit(true); return true;
        case VK_ESCAPE: EndKeyboardSplit(false); return true;
        default: return true;
        }
    }
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_TAB && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0) {
        // TAB / SHIFT+TAB でコントロール間を移動 (1-3)
        bool back = GetKeyState(VK_SHIFT) < 0;
        HWND next = GetNextDlgTabItem(hwnd_, GetFocus(), back);
        if (next) SetFocus(next);
        SendMessageW(hwnd_, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
        return true;
    }
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_RETURN) {
        HWND f = GetFocus();
        if (f == btnPlay_ || f == btnStop_) { SendMessageW(f, BM_CLICK, 0, 0); return true; }
    }
    if (msg->message == WM_SYSCHAR) {
        // コントロールのアクセス キー (メニューのアクセス キー F/E/V/P/H と重ならない)
        wchar_t c = (wchar_t)towupper((wint_t)msg->wParam);
        HWND target = NULL;
        bool click = false;
        switch (c) {
        case L'T': target = tree_; break;
        case L'I': target = list_; break;
        case L'D': target = info_; break;
        case L'O': target = pos_; break;
        case L'U': target = vol_; break;
        case L'L': case L'A': target = btnPlay_; click = true; break;
        case L'S': target = btnStop_; click = true; break;
        }
        if (target) {
            SendMessageW(hwnd_, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEACCEL | UISF_HIDEFOCUS), 0);
            if (IsWindowEnabled(target)) { SetFocus(target); if (click) SendMessageW(target, BM_CLICK, 0, 0); }
            else MessageBeep(0);
            return true;
        }
    }
    return false;
}

LRESULT MainWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        CreateChildren();
        UpdatePlayerUi();
        BuildTree();
        UpdateInfo();
        return 0;
    case WM_SIZE:
        if (toolbar_) SendMessageW(toolbar_, TB_AUTOSIZE, 0, 0);
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        mm->ptMinTrackSize.x = std::max<LONG>(mm->ptMinTrackSize.x, DluX(320));
        mm->ptMinTrackSize.y = std::max<LONG>(mm->ptMinTrackSize.y, DluY(200));
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        // システムのフォント・色の変更に追従 (1-10, 8-6)
        if (msg == WM_SYSCOLORCHANGE) {
            HWND kids[] = { tree_, list_, toolbar_, status_ };
            for (size_t i = 0; i < 4; i++) if (kids[i]) SendMessageW(kids[i], WM_SYSCOLORCHANGE, 0, 0);
        }
        UpdateFonts();
        CreateToolbar();
        UpdateCommandStates();
        Layout();
        return 0;
    case WM_COMMAND:
        OnCommand(LOWORD(wp), HIWORD(wp), (HWND)lp);
        return 0;
    case WM_NOTIFY: {
        LRESULT r = 0;
        OnNotify((NMHDR*)lp, r);
        return r;
    }
    case WM_CONTEXTMENU:
        OnContextMenu((HWND)wp, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_INITMENUPOPUP: {
        HMENU m = (HMENU)wp;
        PlayerState st = player_->State();
        bool active = st != PS_STOPPED, tf = active && playingTimefree_;
        const ListItem* it = SelectedItem();
        bool props = it && (it->kind == IK_STATION || it->kind == IK_PROGRAM);
        // 使えない項目は無効化 (6-10)、状態は チェック/オプション マーク (6-12)
        EnableMenuItem(m, ID_FILE_PROPERTIES, props ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_EDIT_COPY, it || GetFocus() == info_ ? MF_ENABLED : MF_GRAYED);
        CheckMenuItem(m, ID_VIEW_TOOLBAR, showToolbar_ ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(m, ID_VIEW_TB_LARGE, tbLarge_ ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(m, ID_VIEW_TB_LABELS, tbLabels_ ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(m, ID_VIEW_STATUSBAR, showStatus_ ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(m, ID_VIEW_TRAYICON, trayIcon_ ? MF_CHECKED : MF_UNCHECKED);
        int cur = CurrentNodeIndex();
        bool live = cur >= 0 && nodes_[cur].kind == NK_LIVE;
        CheckMenuRadioItem(m, ID_VIEW_LIVE, ID_VIEW_TIMEFREE, live ? ID_VIEW_LIVE : ID_VIEW_TIMEFREE, MF_BYCOMMAND);
        EnableMenuItem(m, ID_VIEW_REFRESH, connecting_ ? MF_GRAYED : MF_ENABLED);
        // 再生/一時停止: 選んだ後の動作を名前にする (6-12)
        bool pause = tf && st != PS_PAUSED;
        MENUITEMINFOW mi = { sizeof(mi) };
        mi.fMask = MIIM_STRING;
        std::wstring label = LoadStr(pause ? IDS_MENU_PAUSE : IDS_MENU_PLAY);
        mi.dwTypeData = (LPWSTR)label.c_str();
        SetMenuItemInfoW(m, ID_PLAY_PLAYPAUSE, FALSE, &mi);
        EnableMenuItem(m, ID_PLAY_PLAYPAUSE, (CanPlaySelection() || tf) ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_PLAY_STOP, active ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_PLAY_BACK, tf ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_PLAY_FORWARD, tf ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_PLAY_VOLUP, volume_ < 100 ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(m, ID_PLAY_VOLDOWN, volume_ > 0 ? MF_ENABLED : MF_GRAYED);
        CheckMenuItem(m, ID_PLAY_MUTE, muted_ ? MF_CHECKED : MF_UNCHECKED);
        return 0;
    }
    case WM_MENUSELECT: {
        // メニュー項目の説明・使えない理由をステータス バーに (9-4)
        UINT id = LOWORD(wp), flags = HIWORD(wp);
        if (flags == 0xFFFF && !lp) { SendMessageW(status_, SB_SIMPLE, FALSE, 0); return 0; }
        std::wstring t;
        if (!(flags & MF_POPUP) && !(flags & MF_SEPARATOR) && id) {
            if (flags & (MF_GRAYED | MF_DISABLED)) t = LoadStr(IDS_MENUWHY_BASE + id);
            if (t.empty()) t = LoadStr(IDS_MENUHELP_BASE + id);
        }
        SendMessageW(status_, SB_SIMPLE, TRUE, 0);
        SendMessageW(status_, SB_SETTEXTW, SB_SIMPLEID, (LPARAM)t.c_str());
        return 0;
    }
    case WM_EXITMENULOOP:
        SendMessageW(status_, SB_SIMPLE, FALSE, 0);
        return 0;
    case WM_HSCROLL:
        if ((HWND)lp == vol_) { SetVolume((int)SendMessageW(vol_, TBM_GETPOS, 0, 0), false); return 0; }
        if ((HWND)lp == pos_) {
            int code = LOWORD(wp);
            if (code == TB_THUMBTRACK) { seekDragging_ = true; UpdatePosition(); }
            else if (code == TB_ENDTRACK) {
                // ドラッグや矢印キーが止まってから位置を確定 (連続でシークしない)
                seekDragging_ = true;
                UpdatePosition();
                SetTimer(hwnd_, TIMER_SEEK, 300, NULL);
            }
            return 0;
        }
        break;
    case WM_TIMER:
        if (wp == TIMER_POS) UpdatePosition();
        else if (wp == TIMER_NOW) { KillTimer(hwnd_, TIMER_NOW); LoadNowPrograms(); }
        else if (wp == TIMER_SEEK) {
            KillTimer(hwnd_, TIMER_SEEK);
            if (player_->IsActive() && playingTimefree_) player_->Seek(SendMessageW(pos_, TBM_GETPOS, 0, 0));
            seekDragging_ = false;
            UpdatePosition();
        }
        return 0;
    case WM_APP_TASKDONE:
        CompleteTask(lp);
        if (!connecting_) SetCursor(LoadCursorW(NULL, IDC_ARROW));
        return 0;
    case WM_APP_PLAYER:
        if (wp == PE_FAILED) ShowPlayError();
        else if (wp == PE_ENDED) StopPlayback();
        else UpdatePlayerUi();
        return 0;
    case WM_APP_TRAY:
        switch (lp) {
        case WM_LBUTTONUP: {
            // 左クリック: 現在の状態をバルーンで表示 (8-7: クリックで閉じられるポップアップ)
            NOTIFYICONDATAW nid;
            memset(&nid, 0, sizeof(nid));
            nid.cbSize = NOTIFYICONDATAW_V2_SIZE;
            nid.hWnd = hwnd_;
            nid.uID = kTrayId;
            nid.uFlags = NIF_INFO;
            wchar_t st[256];
            SendMessageW(status_, SB_GETTEXTW, 0, (LPARAM)st);
            lstrcpynW(nid.szInfo, st, 256);
            lstrcpynW(nid.szInfoTitle, LoadStr(IDS_TRAY_BALLOON_TITLE).c_str(), 64);
            nid.dwInfoFlags = NIIF_INFO;
            Shell_NotifyIconW(NIM_MODIFY, &nid);
            break;
        }
        case WM_LBUTTONDBLCLK: OnCommand(ID_TRAY_OPEN, 0, NULL); break;
        case WM_RBUTTONUP: {
            HMENU m = GetSubMenu(popups_, POPUP_TRAY);
            SetMenuDefaultItem(m, ID_TRAY_OPEN, FALSE);
            SendMessageW(hwnd_, WM_INITMENUPOPUP, (WPARAM)m, 0);
            POINT p;
            GetCursorPos(&p);
            SetForegroundWindow(hwnd_);
            TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd_, NULL);
            PostMessageW(hwnd_, WM_NULL, 0, 0);
            break;
        }
        }
        return 0;
    case WM_APPCOMMAND:
        // キーボードのメディア キー
        switch (GET_APPCOMMAND_LPARAM(lp)) {
        case APPCOMMAND_MEDIA_PLAY_PAUSE: PlayPause(); return TRUE;
        case APPCOMMAND_MEDIA_STOP: StopPlayback(); return TRUE;
        }
        break;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* di = (DRAWITEMSTRUCT*)lp;
        if (di->CtlID == IDC_LOGO) {
            FillRect(di->hDC, &di->rcItem, GetSysColorBrush(COLOR_WINDOW));
            const ListItem* it = SelectedItem();
            int st = it ? it->station : -1;
            int cur = CurrentNodeIndex();
            if (st < 0 && cur >= 0) st = nodes_[cur].station;
            if (st >= 0 && st < (int)stations_.size()) {
                std::map<std::string, HBITMAP>::iterator im = images_.find(stations_[st].logoUrl);
                // ハイ コントラストでも局ロゴは文字の背後ではないので表示する (11-7)
                if (im != images_.end() && im->second) {
                    RECT r = di->rcItem;
                    InflateRect(&r, -2, -2);
                    Images::DrawFit(di->hDC, im->second, r);
                }
            }
            return TRUE;
        }
        break;
    }
    case WM_SETCURSOR:
        if ((HWND)wp == hwnd_ && LOWORD(lp) == HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            RECT t;
            GetWindowRect(tree_, &t);
            MapWindowPoints(NULL, hwnd_, (POINT*)&t, 2);
            if (splitKeyboard_ || (p.x >= t.right && p.x < t.right + DluX(4) && p.y >= t.top && p.y < t.bottom)) {
                SetCursor(LoadCursorW(NULL, IDC_SIZEWE));
                return TRUE;
            }
            if (connecting_) { SetCursor(LoadCursorW(NULL, IDC_APPSTARTING)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN: {
        RECT t;
        GetWindowRect(tree_, &t);
        MapWindowPoints(NULL, hwnd_, (POINT*)&t, 2);
        int x = GET_X_LPARAM(lp);
        if (x >= t.right && x < t.right + DluX(4)) { splitDrag_ = true; SetCapture(hwnd_); }
        if (splitKeyboard_) EndKeyboardSplit(true);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (splitDrag_) SetSplit(GET_X_LPARAM(lp) - DluX(7) - DluX(2));
        return 0;
    case WM_LBUTTONUP:
        if (splitDrag_) { splitDrag_ = false; ReleaseCapture(); }
        return 0;
    case WM_CAPTURECHANGED:
        splitDrag_ = false;
        return 0;
    case WM_KEYDOWN:
        if (splitKeyboard_ && wp == VK_ESCAPE) { EndKeyboardSplit(false); return 0; }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && tree_ && !GetFocus()) SetFocus(tree_);
        break;
    case WM_SETFOCUS:
        if (!splitKeyboard_ && tree_) SetFocus(tree_);
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        SaveState();
        RemoveTrayIcon();
        player_->Stop();
        for (std::map<std::wstring, HWND>::iterator it = propSheets_.begin(); it != propSheets_.end(); ++it) {
            if (IsWindow(it->second)) DestroyWindow(it->second);
            ReleasePropertySheet(it->second);
        }
        propSheets_.clear();
        Help::Close();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
