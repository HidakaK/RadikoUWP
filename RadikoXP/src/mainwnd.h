// メイン ウィンドウ (プライマリ ウィンドウ 1 つの SDI: 8-1)
#pragma once
#include "common.h"
#include "radiko.h"
#include "player.h"
#include <commctrl.h>
#include <set>
#include <memory>

class MainWindow {
public:
    static const wchar_t* kClassName;
    bool Create(int nCmdShow);
    HWND Hwnd() const { return hwnd_; }
    HACCEL Accel() const { return accel_; }
    // メッセージ ループから呼ぶ: モードレスのプロパティ シートと、メイン ウィンドウの TAB 移動
    bool PreTranslate(MSG* msg);

private:
    // ツリーの項目の種類
    enum NodeKind { NK_LIVE, NK_TF_ROOT, NK_TF_STATION, NK_TF_DATE };
    struct Node { NodeKind kind; int station; std::string date; HTREEITEM item; };
    // 一覧の項目の種類
    enum ItemKind { IK_STATION, IK_STATION_FOLDER, IK_DATE_FOLDER, IK_PROGRAM };
    struct ListItem { ItemKind kind; int station; std::string date; int program; };

    static LRESULT CALLBACK WndProcStatic(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    // 作成・配置
    void CreateChildren();
    void CreateToolbar();
    void UpdateFonts();
    int DluX(int dlu) const { return MulDiv(dlu, baseX_, 4); }
    int DluY(int dlu) const { return MulDiv(dlu, baseY_, 8); }
    void Layout();
    std::wstring GetText(HWND h) const;
    int TextWidth(HWND h, const std::wstring& text) const;
    void SetupListColumns(int mode);

    // データの読み込み
    void Connect();
    void LoadNowPrograms();
    void ScheduleNowRefresh(int64_t delaySec);
    void LoadWeekly(int station);
    void RequestImage(const std::string& url);

    // ツリー・一覧・詳細
    void BuildTree();
    void SelectNode(const Node& n);
    int CurrentNodeIndex() const;
    void ShowList();
    void FillListLive();
    void FillListStations();
    void FillListDates(int station);
    void FillListPrograms(int station, const std::string& date);
    void RefreshListTexts();
    int SelectedListIndex() const;
    const ListItem* SelectedItem() const;
    void UpdateInfo();
    std::wstring ItemText(const ListItem& it) const;   // コピー・詳細用の文字
    const TimefreeProgram* ProgramOf(const ListItem& it) const;
    std::wstring DateLabel(const std::string& date) const;
    std::wstring AvailabilityText(TimefreeAvailability a) const;

    // コマンド
    void OnCommand(int id, int code, HWND ctl);
    void OnNotify(NMHDR* nm, LRESULT& result);
    void OnContextMenu(HWND src, int x, int y);
    void UpdateCommandStates();
    bool CanPlaySelection() const;
    void PlaySelection();
    void PlayPause();
    void StopPlayback();
    void ShowProperties();
    void CopySelection();
    void OpenSelection();
    void MovePane(bool forward);
    void Seek(int deltaSec);
    void SetVolume(int v, bool updateSlider);
    void UpdatePlayerUi();
    void UpdateTitle();
    void UpdatePosition();
    void SetStatus(const std::wstring& text);
    void ShowPlayError();

    // 分割 (5-13)
    void BeginKeyboardSplit();
    void EndKeyboardSplit(bool commit);
    void SetSplit(int x);

    // 通知領域 (8-7)
    void UpdateTrayIcon();
    void RemoveTrayIcon();

    void SaveState();
    void RestorePlacement(int nCmdShow);

    HWND hwnd_ = NULL;
    HACCEL accel_ = NULL;
    HMENU menu_ = NULL, popups_ = NULL;
    HFONT font_ = NULL, boldFont_ = NULL;
    int baseX_ = 6, baseY_ = 12;
    HWND toolbar_ = NULL, status_ = NULL, tree_ = NULL, list_ = NULL, info_ = NULL, logo_ = NULL;
    HWND treeLabel_ = NULL, listLabel_ = NULL, infoLabel_ = NULL;
    HWND btnPlay_ = NULL, btnStop_ = NULL, posLabel_ = NULL, pos_ = NULL, posText_ = NULL, volLabel_ = NULL, vol_ = NULL;
    HIMAGELIST smallIcons_ = NULL, tbImages_ = NULL, tbHot_ = NULL;

    bool showToolbar_ = true, showStatus_ = true, tbLarge_ = false, tbLabels_ = false, trayIcon_ = false, trayAdded_ = false;
    int splitX_ = 0;              // 左ペインの幅 (px)
    bool splitDrag_ = false, splitKeyboard_ = false;
    int splitOrig_ = 0;
    int listMode_ = -1;           // 一覧の列の種類
    int volume_ = 80;
    bool muted_ = false;
    bool seekDragging_ = false;

    // データ
    bool connecting_ = false, connectFailed_ = false;
    AuthInfo auth_;
    std::vector<Station> stations_;
    std::map<std::string, std::map<std::string, std::vector<TimefreeProgram> > > weekly_;
    std::set<std::string> weeklyLoading_, weeklyFailed_;
    std::map<std::string, HBITMAP> images_;
    std::set<std::string> imagesLoading_;
    std::vector<Node> nodes_;
    std::vector<ListItem> items_;
    std::wstring pendingNode_;     // 復元するツリーの選択
    int connectGen_ = 0;

    // 再生中の項目
    std::unique_ptr<Player> player_;
    int playingStation_ = -1;
    bool playingTimefree_ = false;
    TimefreeProgram playingProgram_;
    std::map<std::wstring, HWND> propSheets_;   // 開いているプロパティ シート (4-10)
};
