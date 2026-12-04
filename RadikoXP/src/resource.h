// リソース ID
#pragma once

// アイコン・画像
#define IDI_APP                 1
#define IDB_SMALLICONS          300   // ツリー・一覧用 16x16 (32bpp)
#define IDB_TOOLBAR16           301
#define IDB_TOOLBAR16_HOT       302
#define IDB_TOOLBAR24           303
#define IDB_TOOLBAR24_HOT       304

// メニュー・アクセラレーター
#define IDR_MAINMENU            100
#define IDR_POPUPS              101
#define IDR_ACCEL               102

// ポップアップ メニュー (IDR_POPUPS のサブメニュー番号)
#define POPUP_STATION           0
#define POPUP_PROGRAM           1
#define POPUP_LISTBG            2
#define POPUP_TRAY              3
#define POPUP_FOLDER            4

// コマンド
#define ID_FILE_PROPERTIES      40001
#define ID_FILE_EXIT            40002
#define ID_EDIT_COPY            40010
#define ID_VIEW_TOOLBAR         40020
#define ID_VIEW_STATUSBAR       40021
#define ID_VIEW_LIVE            40022
#define ID_VIEW_TIMEFREE        40023
#define ID_VIEW_SPLIT           40024
#define ID_VIEW_REFRESH         40025
#define ID_VIEW_TRAYICON        40026
#define ID_VIEW_TB_LARGE        40027
#define ID_VIEW_TB_LABELS       40028
#define ID_PLAY_PLAYPAUSE       40030
#define ID_PLAY_STOP            40031
#define ID_PLAY_BACK            40032
#define ID_PLAY_FORWARD         40033
#define ID_PLAY_VOLUP           40034
#define ID_PLAY_VOLDOWN         40035
#define ID_PLAY_MUTE            40036
#define ID_PLAY_PLAY            40037   // ツール バー: 再生
#define ID_PLAY_PAUSE           40038   // ツール バー: 一時停止
#define ID_HELP_TOPICS          40040
#define ID_HELP_ABOUT           40041
#define ID_NEXTPANE             40050
#define ID_PREVPANE             40051
#define ID_ITEM_OPEN            40052   // 一覧の項目を開く (局・日付)
#define ID_TRAY_OPEN            40060

// メイン ウィンドウのコントロール
#define IDC_TREE                1001
#define IDC_LIST                1002
#define IDC_INFO                1003
#define IDC_INFO_LABEL          1004
#define IDC_LOGO                1005
#define IDC_BTN_PLAY            1006
#define IDC_BTN_STOP            1007
#define IDC_POS_LABEL           1008
#define IDC_POS                 1009
#define IDC_POS_TEXT            1010
#define IDC_VOL_LABEL           1011
#define IDC_VOL                 1012
#define IDC_TOOLBAR             1013
#define IDC_STATUS              1014
#define IDC_TREE_LABEL          1015
#define IDC_LIST_LABEL          1016

// ダイアログ
#define IDD_ABOUT               200
#define IDD_PROP_GENERAL        201
#define IDD_PROP_DESC           202

#define IDC_A_ICON              1201
#define IDC_A_NAME              1202
#define IDC_A_VERSION           1203
#define IDC_A_COPYRIGHT         1204
#define IDC_A_LICENSE_LABEL     1205
#define IDC_A_LICENSE           1206

#define IDC_P_IMAGE             1301
#define IDC_P_TITLE_L           1302
#define IDC_P_TITLE             1303
#define IDC_P_STATION_L         1304
#define IDC_P_STATION           1305
#define IDC_P_TIME_L            1306
#define IDC_P_TIME              1307
#define IDC_P_PERFORMER_L       1308
#define IDC_P_PERFORMER         1309
#define IDC_P_STATE_L           1310
#define IDC_P_STATE             1311
#define IDC_P_DESC_L            1312
#define IDC_P_DESC              1313
#define IDC_P_SEP               1314

// 文字列 (11-12: UI の文字列はすべてリソースに置く)
#define IDS_APPNAME             1
#define IDS_TITLE_PLAYING       2   // "radiko - %s"
#define IDS_TREE_LIVE           10
#define IDS_TREE_TIMEFREE       11
#define IDS_TODAY               12  // "今日 %s"
#define IDS_YESTERDAY           13
#define IDS_COL_STATION         20
#define IDS_COL_NOWPROGRAM      21
#define IDS_COL_TIME            22
#define IDS_COL_SUMMARY         23
#define IDS_COL_TITLE           24
#define IDS_COL_PERFORMER       25
#define IDS_COL_STATE           26
#define IDS_COL_DATE            27
#define IDS_COL_COUNT           28
#define IDS_TF_NOTYET           30
#define IDS_TF_ONAIR            31
#define IDS_TF_EXPIRED          32
#define IDS_TF_NOTALLOWED       33
#define IDS_TF_AVAILABLE        34
#define IDS_ST_CONNECTING       40
#define IDS_ST_READY            41
#define IDS_ST_PLAYING          42  // "再生中: %s"
#define IDS_ST_BUFFERING        43
#define IDS_ST_PAUSED           44
#define IDS_ST_STOPPED          45
#define IDS_ST_AREA             46  // "%s (%s)"
#define IDS_ST_LOADING_PROGRAMS 47
#define IDS_ST_CONNECT_FAILED   48
#define IDS_ST_PROGRAMS_FAILED  49
#define IDS_ST_TF_PLAYING       50  // "再生中: %s - %s (タイムフリー)"
#define IDS_ST_PLAYING_PROGRAM  51  // "再生中: %s - %s"
#define IDS_ST_CONNECTING_TO    52  // "%s に接続しています..."
#define IDS_INFO_CONNECT_FAILED 60
#define IDS_INFO_SELECT         61
#define IDS_INFO_NOPROGRAM      62
#define IDS_INFO_FMT            63  // 詳細ペインの書式
#define IDS_INFO_LOADING        64
#define IDS_INFO_NOPROGRAMS_DAY 65
#define IDS_INFO_STATION_FOLDER 66
#define IDS_INFO_TF_FOLDER      67
#define IDS_INFO_DATE_FOLDER    68
#define IDS_PROGRAMS_COUNT      69  // "%d 件"
#define IDS_LABEL_TREE          70
#define IDS_LABEL_LIST          71
#define IDS_LABEL_INFO          72
#define IDS_LABEL_POS           73
#define IDS_LABEL_VOL           74
#define IDS_BTN_PLAY            75
#define IDS_BTN_PAUSE           76
#define IDS_BTN_STOP            77
#define IDS_MENU_PLAY           78  // "再生(&P)"
#define IDS_MENU_PAUSE          79  // "一時停止(&P)"
#define IDS_PROP_TITLE          80  // "%s のプロパティ"
#define IDS_PROP_TAB_GENERAL    81
#define IDS_PROP_TAB_DESC       82
#define IDS_PROP_LIVE           83  // "ライブ (放送中)"
#define IDS_MSG_PLAY_FAILED     90  // "%s を再生できません。\n\n%s"
#define IDS_MSG_NOT_AVAILABLE   91  // "この番組は聴けません (%s)。"
#define IDS_MSG_ALREADY         92
#define IDS_ERR_STREAM_DENIED   100
#define IDS_ERR_TIMEFREE_DENIED 101
#define IDS_ERR_STREAM_OPEN     102
#define IDS_ERR_STREAM_LOST     103
#define IDS_ERR_AUDIO_DEVICE    104
#define IDS_ERR_STREAM_FORMAT   105
#define IDS_ERR_NOT_CONNECTED   106
#define IDS_ERR_STARTUP         107
#define IDS_TRAY_TIP_IDLE       110
#define IDS_TRAY_BALLOON_TITLE  111
#define IDS_ABOUT_VERSION       120
#define IDS_ABOUT_COPYRIGHT     121
#define IDS_ABOUT_LICENSE       122
#define IDS_TIP_PLAY            130
#define IDS_TIP_PAUSE           131
#define IDS_TIP_STOP            132
#define IDS_TIP_REFRESH         133
#define IDS_TIP_PROPERTIES      134
#define IDS_POS_TEXT            135  // "%s / %s"
#define IDS_POS_LIVE            136  // "ライブ"
#define IDS_HELP_MISSING        137
#define IDS_STATE_PLAYING       138  // 一覧の状態列

// メニュー項目の説明 (ステータス バー、9-4): コマンド ID + 20000 を文字列 ID にする
#define IDS_MENUHELP_BASE       20000
// 使えない理由 (9-4): コマンド ID + 25000
#define IDS_MENUWHY_BASE        25000
// コントロールの「このヘルプは?」(9-1): コントロール ID + 30000
#define IDS_CTXHELP_BASE        30000
