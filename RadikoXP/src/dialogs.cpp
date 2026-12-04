#include "dialogs.h"
#include "resource.h"
#include "support.h"
#include <commctrl.h>
#include <prsht.h>

bool HandleContextHelp(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_HELP) {
        HELPINFO* hi = (HELPINFO*)lp;
        if (hi->iContextType != HELPINFO_WINDOW) return true;
        UINT sid = IDS_CTXHELP_BASE + hi->iCtrlId;
        if (LoadStr(sid).empty()) return true;   // ラベルや説明文には不要 (9-1)
        Help::ShowPopup(dlg, sid, hi->MousePos);
        return true;
    }
    if (msg == WM_CONTEXTMENU) {
        HWND ctl = (HWND)wp;
        if (ctl == dlg) return false;
        int id = GetDlgCtrlID(ctl);
        UINT sid = IDS_CTXHELP_BASE + id;
        if (LoadStr(sid).empty()) return false;
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        if (pt.x == -1 && pt.y == -1) {
            RECT r;
            GetWindowRect(ctl, &r);
            pt.x = r.left + 8;
            pt.y = r.top + 8;
        }
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"このヘルプは?(&W)");
        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, dlg, NULL);
        DestroyMenu(m);
        if (cmd == 1) Help::ShowPopup(dlg, sid, pt);
        return true;
    }
    return false;
}

// ---- バージョン情報 ----
static INT_PTR CALLBACK AboutProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        SetDlgItemTextW(dlg, IDC_A_VERSION, LoadStr(IDS_ABOUT_VERSION).c_str());
        SetDlgItemTextW(dlg, IDC_A_COPYRIGHT, LoadStr(IDS_ABOUT_COPYRIGHT).c_str());
        SetDlgItemTextW(dlg, IDC_A_LICENSE, LoadStr(IDS_ABOUT_LICENSE).c_str());
        // 既定のボタン (OK) にフォーカス。読み取り専用の文章を全選択の状態で見せない
        SetFocus(GetDlgItem(dlg, IDOK));
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) { EndDialog(dlg, IDOK); return TRUE; }
        break;
    case WM_HELP:
    case WM_CONTEXTMENU:
        if (HandleContextHelp(dlg, msg, wp, lp)) return TRUE;
        break;
    }
    return FALSE;
}

void ShowAboutDialog(HWND owner)
{
    DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_ABOUT), owner, AboutProc, 0);
}

// ---- プロパティ シート ----
static std::map<HWND, PropData*> g_sheets;

static INT_PTR CALLBACK GeneralProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG: {
        PropData* d = (PropData*)((PROPSHEETPAGEW*)lp)->lParam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)d);
        SetDlgItemTextW(dlg, IDC_P_TITLE, d->title.c_str());
        SetDlgItemTextW(dlg, IDC_P_STATION, d->station.c_str());
        SetDlgItemTextW(dlg, IDC_P_TIME, d->time.c_str());
        SetDlgItemTextW(dlg, IDC_P_PERFORMER, d->performer.c_str());
        SetDlgItemTextW(dlg, IDC_P_STATE, d->state.c_str());
        return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* di = (DRAWITEMSTRUCT*)lp;
        if (di->CtlID == IDC_P_IMAGE) {
            PropData* d = (PropData*)GetWindowLongPtrW(dlg, DWLP_USER);
            FillRect(di->hDC, &di->rcItem, GetSysColorBrush(COLOR_BTNFACE));
            if (d && d->image) Images::DrawFit(di->hDC, d->image, di->rcItem);
            return TRUE;
        }
        break;
    }
    case WM_HELP:
    case WM_CONTEXTMENU:
        if (HandleContextHelp(dlg, msg, wp, lp)) return TRUE;
        break;
    }
    return FALSE;
}

static INT_PTR CALLBACK DescProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG: {
        PropData* d = (PropData*)((PROPSHEETPAGEW*)lp)->lParam;
        SetDlgItemTextW(dlg, IDC_P_DESC, d->description.c_str());
        return TRUE;
    }
    case WM_HELP:
    case WM_CONTEXTMENU:
        if (HandleContextHelp(dlg, msg, wp, lp)) return TRUE;
        break;
    }
    return FALSE;
}

HWND ShowPropertySheet(HWND owner, const PropData& data)
{
    PropData* d = new PropData(data);
    PROPSHEETPAGEW pages[2];
    memset(pages, 0, sizeof(pages));
    for (int i = 0; i < 2; i++) {
        pages[i].dwSize = sizeof(PROPSHEETPAGEW);
        pages[i].dwFlags = PSP_DEFAULT;
        pages[i].hInstance = GetModuleHandleW(NULL);
        pages[i].lParam = (LPARAM)d;
    }
    pages[0].pszTemplate = MAKEINTRESOURCEW(IDD_PROP_GENERAL);
    pages[0].pfnDlgProc = GeneralProc;
    pages[1].pszTemplate = MAKEINTRESOURCEW(IDD_PROP_DESC);
    pages[1].pfnDlgProc = DescProc;

    PROPSHEETHEADERW h;
    memset(&h, 0, sizeof(h));
    h.dwSize = sizeof(h);
    // モードレス (7-11)、適用ボタンなし (編集できる項目がない)、タイトルは「○○ のプロパティ」
    h.dwFlags = PSH_PROPSHEETPAGE | PSH_MODELESS | PSH_NOAPPLYNOW | PSH_PROPTITLE;
    h.hwndParent = owner;
    h.hInstance = GetModuleHandleW(NULL);
    h.pszCaption = d->name.c_str();
    h.nPages = 2;
    h.ppsp = pages;
    HWND sheet = (HWND)PropertySheetW(&h);
    if (!sheet || sheet == (HWND)-1) { delete d; return NULL; }
    g_sheets[sheet] = d;
    return sheet;
}

void ReleasePropertySheet(HWND sheet)
{
    std::map<HWND, PropData*>::iterator it = g_sheets.find(sheet);
    if (it != g_sheets.end()) { delete it->second; g_sheets.erase(it); }
}
