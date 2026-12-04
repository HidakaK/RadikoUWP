#!/bin/bash
# モック radiko サーバーの準備: テスト用 CA とサーバー証明書、音声セグメント、局ロゴを作る。
#   使い方: tests/mock/setup.sh <作業ディレクトリ>
# 作業ディレクトリに ca.pem / server.pem / server.key / seg.aac / logo_*.png ができる。
set -e
OUT="${1:?作業ディレクトリを指定してください}"
mkdir -p "$OUT"
cd "$OUT"
HOSTS="radiko.jp si-f-radiko.smartstream.ne.jp tf-f-rpaa-radiko.smartstream.ne.jp"
if [ ! -f ca.pem ]; then
  openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -days 30 -subj "/CN=RadikoXP Test CA" 2>/dev/null
  SAN=$(for h in $HOSTS; do printf "DNS:%s," "$h"; done); SAN=${SAN%,}
  openssl req -newkey rsa:2048 -nodes -keyout server.key -out server.csr -subj "/CN=radiko.jp" 2>/dev/null
  printf "subjectAltName=%s\nextendedKeyUsage=serverAuth\n" "$SAN" > ext.cnf
  openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out server.pem -days 30 -extfile ext.cnf 2>/dev/null
fi
# 5 秒の AAC (ADTS) セグメント。局ごとに音の高さを変える
for f in 440 660 880; do
  [ -f seg_$f.aac ] || ffmpeg -loglevel error -f lavfi -i "sine=frequency=$f:sample_rate=48000:duration=5" -ac 2 -c:a aac -b:a 64k -f adts seg_$f.aac
done
# 局ロゴ (224x100)
i=0
for s in TBS QRR LFR; do
  c=$(echo "#c03030 #3060c0 #30a050" | cut -d' ' -f$((i+1)))
  [ -f logo_$s.png ] || convert -size 224x100 xc:white -fill "$c" -draw "roundrectangle 8,8 216,92 16,16" \
      -fill white -pointsize 40 -gravity center -annotate 0 "$s" logo_$s.png
  i=$((i+1))
done
echo "ready: $OUT"
