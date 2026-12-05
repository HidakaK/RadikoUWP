# radiko XP クライアント

UWP 版 (`../RadikoUWP`) を Windows XP (32 ビット。mingw-w64 版は SP2 以降、Visual Studio 2017 版は SP3 以降) 向けに移植した Win32 ネイティブ アプリです。
UI は次の資料に準拠して設計しました。項目ごとの根拠は `docs/guideline-checklist.md`、画面設計は `docs/design.md` にあります。

- GUI_Xp.pdf (Windows XP Visual Guidelines)
- Microsoft_WindowsGuidelines.pdf (The Windows Interface Guidelines for Software Design)
- MS-Windows-User-Experience-2001.pdf (Microsoft Windows User Experience)
- https://learn.microsoft.com/ja-jp/previous-versions/ms997636(v=msdn.10)

## 機能

- ライブ: エリア内の放送局と放送中の番組の一覧、再生・停止、音量・消音
- タイムフリー: 局 → 日付 (今日と過去 7 日) → 番組表、再生・一時停止・シーク (スライダー、10 秒戻る / 30 秒進む)
- 詳細ペイン (局ロゴと番組の説明、選択してコピー可)、モードレスのプロパティ シート (番組画像と全文)
- メニューのステータス バー説明・使えない理由の表示、ツールチップ、ショートカット メニュー、このヘルプは?、HTML ヘルプ
- キーボードだけで全操作 (TAB / F6 / アクセス キー / 表示 > 分割)、メディア キー
- ウィンドウ位置・分割位置・列幅・表示設定・音量をレジストリ (HKCU\Software\RadikoXP) に保存
- 通知領域アイコン (オプション、既定はオフ)、二重起動の防止

## ビルド (Visual Studio 2017)

1. Visual Studio インストーラーで次を入れておきます。
   - 「C++ によるデスクトップ開発」
   - 個別のコンポーネント「C++ に関する Windows XP サポート」(v141_xp ツールセット)
2. `RadikoXP.sln` を開き、構成を `Release` / `x86` にしてビルドします。
3. `bin\Release\` に `RadikoXP.exe` と `cacert.pem` ができます (cacert.pem はビルド後イベントでコピー)。

ソリューションには 3 つのプロジェクトがあります: `RadikoXP` (アプリ)、`faad2` と `mbedtls` (静的ライブラリ)。
ランタイムは静的リンク (/MT) なので、XP 側に Visual C++ 再頒布可能パッケージは要りません。
v141_xp ツールセットのランタイムは Windows XP SP3 以降に対応しています。
ヘルプ (radiko.chm) は HTML Help Workshop の hhc.exe でコンパイルするか、Linux の `make` で作ったものを同じフォルダーに置きます。

ソース ファイルを追加・削除したときは `python3 tools/gen_vs2017.py` でプロジェクトを作り直せます (IDE で追加してもかまいません)。

## ビルド (Linux の mingw-w64)

```
sudo apt install mingw-w64 fp-utils                                 # Ubuntu / Debian
sudo dnf install mingw32-gcc-c++ mingw32-winpthreads-static fpc     # Fedora
# fp-utils / fpc は chmcmd (ヘルプのコンパイル) 用。無ければヘルプを省略
make            # build/RadikoXP.exe と build/radiko.chm
make dist       # dist/ に RadikoXP.exe・cacert.pem・radiko.chm (make checkxp も実行)
make checkxp    # exe が XP に無い関数をインポートしていないか確認
```

Fedora のツールチェーンは、この開発環境では試せていません (Ubuntu の GCC 13 で確認)。

配布するときは `RadikoXP.exe`、`cacert.pem`、`radiko.chm` を同じフォルダーに置きます。
`cacert.pem` (Mozilla の CA 一覧) は HTTPS の証明書確認に使います (XP のルート証明書は古いため)。

### XP で動かすための対処

| 問題 | 対処 |
|---|---|
| XP の SChannel は TLS 1.0 までで radiko に接続できない | Mbed TLS 2.28 (TLS 1.2) を静的リンク |
| XP には AAC デコーダーが無い | FAAD2 2.11 (HE-AAC 対応) を静的リンク |
| radiko の番組表 XML は Accept-Encoding: identity でも gzip で返ることがある (CDN のキャッシュ次第) | `src/inflate.cpp` で gzip / deflate を展開 (外部ライブラリなし) |
| GCC 13 の libgcc が Vista 以降の API (条件変数・GetThreadId) を、Mbed TLS が XP の msvcrt に無い vsnprintf_s をインポートする | `src/xpcompat.cpp` でインポートを置き換え、実行時に API が無ければ XP で動く代替を使う |

`make checkxp` (`make dist` でも実行) が `objdump -p` でインポートを調べ、XP の DLL に無い関数があれば名前を表示して失敗します。

## テスト

実際の radiko はこの開発環境 (日本国外のクラウド) から利用できないため、radiko の API と HLS 配信を模した
HTTPS サーバー (`tests/mock`) を用意し、Wine (32 ビット、Windows XP 設定) で動作を確認しました。

```
tests/mock/setup.sh <作業ディレクトリ>                 # テスト用 CA・証明書・音声・ロゴを作る
python3 tests/mock/mock_radiko.py <作業ディレクトリ>     # 127.0.0.1:443 (要 /etc/hosts で radiko.jp などを 127.0.0.1 へ)
cp <作業ディレクトリ>/ca.pem build/cacert.pem
i686-w64-mingw32-g++ -O1 -std=gnu++11 -municode -o tests/uitest/uitest.exe tests/uitest/uitest.cpp -static -lcomctl32 -lgdi32 -luser32
tests/run-uitest.sh <出力ディレクトリ> [scenario...]    # report.txt と画面 (shot_*.png)
```

`tests/uitest` は外部からアプリを操作する UI テストです。レイアウト (DLU の余白・間隔、重なり、最小サイズ)、
メニュー (アクセス キーの一意性と日本語形式、省略記号、ステータス バーの説明)、キーボード操作 (TAB 順、F6、
アクセス キー、分割)、ライブ・タイムフリーの再生、プロパティ (モードレス・二重に開かない)、バージョン情報 (モーダル)、
表示設定、ハイ コントラスト配色、大きいフォント、単一インスタンス、エラー時の表示を検査します。
音声は ALSA の file プラグインで出力を記録し、モックの試験信号 (正弦波) がデコードされて出力されることを確認しました。

ヘルプ (radiko.chm) は、F1 でヘルプ ウィンドウが開くことと、chm の内容 (目次・索引・各ページ) を確認しました。
Wine に HTML 表示エンジン (Gecko) が無いため、ページの表示そのものは確認していません。

**未確認の点:** 実際の radiko サーバーとの通信、実機の Windows XP での動作は、この環境では確認できていません。

## ライセンス

FAAD2 (GPL v2 以降) を静的リンクしているため、このプログラムは **GNU GPL v2 以降** で配布します。
同梱ライブラリ: FAAD2 2.11.1 (GPL v2+、`third_party/faad2/COPYING`)、Mbed TLS 2.28.8 (Apache 2.0、`third_party/mbedtls/LICENSE`)。
