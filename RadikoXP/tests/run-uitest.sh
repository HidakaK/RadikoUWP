#!/bin/bash
# Wine の仮想デスクトップで UI テストを実行する。
#   tests/run-uitest.sh <出力ディレクトリ> [scenario...]
# 前提: Xvfb (DISPLAY)、32 ビットの Wine プレフィックス、モック サーバー (tests/mock) が動いていること。
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
OUT=$(mkdir -p "$1" && cd "$1" && pwd); shift
WINE=${WINE:-/usr/lib/wine/wine}
WINESERVER=${WINESERVER:-/usr/lib/wine/wineserver}
winpath() { echo "Z:$(echo "$1" | sed 's|/|\\|g')"; }

$WINESERVER -k 2>/dev/null; sleep 1
$WINE reg delete 'HKCU\Software\RadikoXP' /f >/dev/null 2>&1
rm -f "$OUT"/shot_*.bmp "$OUT"/shot_*.png "$OUT"/report.txt
( cd /tmp; timeout 600 $WINE explorer /desktop=uitest,1024x768 "$(winpath "$HERE/uitest/uitest.exe")" \
    "$(winpath "$ROOT/build/RadikoXP.exe")" "$(winpath "$OUT")" "$@" >"$OUT/wine.log" 2>&1 )
$WINESERVER -k 2>/dev/null
for f in "$OUT"/shot_*.bmp; do [ -f "$f" ] && convert "$f" "${f%.bmp}.png" && rm "$f"; done
cat "$OUT/report.txt"
