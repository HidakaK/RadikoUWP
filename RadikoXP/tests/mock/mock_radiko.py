#!/usr/bin/env python3
"""radiko の API・HLS 配信を模したテスト用 HTTPS サーバー (127.0.0.1:443)。

/etc/hosts で radiko.jp などを 127.0.0.1 に向け、setup.sh で作った CA をクライアントの
cacert.pem に入れて使う。受け取った要求は <作業ディレクトリ>/requests.log に記録する。

  python3 mock_radiko.py <作業ディレクトリ> [--fail-auth] [--deny-stream]

実行中の切り替え: https://radiko.jp/mock/control?fail_auth=1&deny_stream=0
"""
import gzip
import datetime
import http.server
import os
import ssl
import sys
import threading
import time
import urllib.parse

WORK = sys.argv[1]
FAIL_AUTH = "--fail-auth" in sys.argv
DENY_STREAM = "--deny-stream" in sys.argv
JST = datetime.timezone(datetime.timedelta(hours=9))
TOKEN = "mocktoken0123456789"
STATIONS = [("TBS", "TBSラジオ", 440), ("QRR", "文化放送", 660), ("LFR", "ニッポン放送", 880)]
SEG = 5  # セグメントの長さ (秒)
LOG_LOCK = threading.Lock()


def log(line):
    with LOG_LOCK, open(os.path.join(WORK, "requests.log"), "a", encoding="utf-8") as f:
        f.write(line + "\n")


def jst(t):
    return t.astimezone(JST).strftime("%Y%m%d%H%M%S")


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def programs_for(sid, day):
    """day (JST 5:00 始まりの放送日) の番組: 2 時間ごと。"""
    base = datetime.datetime(day.year, day.month, day.day, 5, tzinfo=JST)
    out = []
    for i in range(12):
        ft = base + datetime.timedelta(hours=2 * i)
        to = ft + datetime.timedelta(hours=2)
        title = f"{sid} テスト番組 {ft.strftime('%H')}時台"
        if i == 3:
            title = "とても長い番組名のテスト：XP の一覧で省略表示とツールヒントが正しく働くかを確認するための番組"
        desc = (f"<p>{title} の説明です。&lt;br&gt; を含む <b>HTML</b> の説明文。</p>"
                f"<p>出演者や内容の紹介が続きます。{ft.strftime('%m/%d')} 放送。</p>")
        ng = "2" if i == 5 else "0"
        out.append((ft, to, title, f"出演者{i}", desc, ng))
    return out


def now_xml(area):
    now = datetime.datetime.now(JST)
    day = (now - datetime.timedelta(hours=5)).date()
    parts = ['<?xml version="1.0" encoding="UTF-8"?><radiko><stations>']
    for sid, name, _ in STATIONS:
        parts.append(f'<station id="{sid}"><name>{esc(name)}</name><progs>')
        for ft, to, title, pfm, desc, _ in programs_for(sid, day):
            parts.append(f'<prog ft="{jst(ft)}" to="{jst(to)}"><title>{esc(title)}</title><pfm>{esc(pfm)}</pfm>'
                         f'<desc>{esc(desc)}</desc><info></info><img></img></prog>')
        parts.append("</progs></station>")
    parts.append("</stations></radiko>")
    return "".join(parts)


def weekly_xml(sid):
    now = datetime.datetime.now(JST)
    today = (now - datetime.timedelta(hours=5)).date()
    parts = ['<?xml version="1.0" encoding="UTF-8"?><radiko><stations>', f'<station id="{sid}"><name>x</name>']
    for d in range(-8, 2):
        day = today + datetime.timedelta(days=d)
        parts.append(f"<progs><date>{day.strftime('%Y%m%d')}</date>")
        for ft, to, title, pfm, desc, ng in programs_for(sid, day):
            parts.append(f'<prog ft="{jst(ft)}" to="{jst(to)}"><title>{esc(title)}</title><pfm>{esc(pfm)}</pfm>'
                         f'<desc>{esc(desc)}</desc><info></info><ts_in_ng>{ng}</ts_in_ng></prog>')
        parts.append("</progs>")
    parts.append("</station></stations></radiko>")
    return "".join(parts)


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def send(self, code, body, ctype="text/xml; charset=utf-8", headers=None):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def send_gzip_chunked(self, body):
        # 実際の radiko と同じく、番組表は Accept-Encoding に関係なく gzip + chunked で返す
        data = gzip.compress(body.encode("utf-8"))
        self.send_response(200)
        self.send_header("Content-Type", "application/xml; charset=UTF-8")
        self.send_header("Transfer-Encoding", "chunked")
        self.send_header("Content-Encoding", "gzip")
        self.end_headers()
        for i in range(0, len(data), 4096):
            part = data[i:i + 4096]
            self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
        self.wfile.write(b"0\r\n\r\n")

    def do_GET(self):
        global FAIL_AUTH, DENY_STREAM
        host = self.headers.get("Host", "")
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        log(f"{time.strftime('%H:%M:%S')} {host}{self.path} token={self.headers.get('X-Radiko-AuthToken', '-')} "
            f"area={self.headers.get('X-Radiko-AreaId', '-')} ua={self.headers.get('User-Agent', '-')}")
        p = u.path
        if p == "/v2/api/auth1":
            return self.send(200, "OK", "text/plain", {"X-Radiko-AuthToken": TOKEN, "X-Radiko-KeyLength": "16",
                                                       "X-Radiko-KeyOffset": "0"})
        if p == "/v2/api/auth2":
            if FAIL_AUTH:
                return self.send(200, "OUT", "text/plain")
            if self.headers.get("X-Radiko-AuthToken") != TOKEN or not self.headers.get("X-Radiko-PartialKey"):
                return self.send(401, "bad token", "text/plain")
            return self.send(200, "JP13,東京都,tokyo Japan", "text/plain")
        if p.startswith("/v3/station/list/"):
            body = ['<?xml version="1.0" encoding="UTF-8"?><stations area_id="JP13" area_name="TOKYO JAPAN">']
            for sid, name, _ in STATIONS:
                body.append(f"<station><id>{sid}</id><name>{esc(name)}</name>"
                            f'<logo width="224" height="100">https://radiko.jp/mock/logo/{sid}.png</logo></station>')
            body.append("</stations>")
            return self.send(200, "".join(body))
        if p.startswith("/v3/program/now/"):
            return self.send_gzip_chunked(now_xml(p.rsplit("/", 1)[1]))
        if p.startswith("/v3/program/station/weekly/"):
            return self.send_gzip_chunked(weekly_xml(p.rsplit("/", 1)[1][:-4]))
        if p.startswith("/v3/station/stream/pc_html5/"):
            return self.send(200, '<?xml version="1.0" encoding="UTF-8"?><urls>'
                             '<url timefree="0" areafree="0"><playlist_create_url>https://si-f-radiko.smartstream.ne.jp/so/playlist.m3u8</playlist_create_url></url>'
                             '<url timefree="1" areafree="0"><playlist_create_url>https://tf-f-rpaa-radiko.smartstream.ne.jp/tf/playlist.m3u8</playlist_create_url></url>'
                             "</urls>")
        if p == "/mock/control":
            if "fail_auth" in q:
                FAIL_AUTH = q["fail_auth"] == "1"
            if "deny_stream" in q:
                DENY_STREAM = q["deny_stream"] == "1"
            return self.send(200, f"fail_auth={int(FAIL_AUTH)} deny_stream={int(DENY_STREAM)}", "text/plain")
        if p.startswith("/mock/logo/"):
            with open(os.path.join(WORK, "logo_" + p.rsplit("/", 1)[1]), "rb") as f:
                return self.send(200, f.read(), "image/png")
        if p in ("/so/playlist.m3u8", "/tf/playlist.m3u8"):
            if self.headers.get("X-Radiko-AuthToken") != TOKEN:
                return self.send(403, "forbidden", "text/plain")
            if DENY_STREAM:
                return self.send(403, "forbidden", "text/plain")
            kind = "live" if p.startswith("/so/") else "tf"
            sub = urllib.parse.urlencode({"station_id": q.get("station_id", ""), "seek": q.get("seek", ""),
                                          "ft": q.get("ft", ""), "to": q.get("to", "")})
            return self.send(200, "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-STREAM-INF:BANDWIDTH=52973,CODECS=\"mp4a.40.5\"\n"
                             f"https://{host}/{kind}/chunklist.m3u8?{sub}\n", "application/x-mpegURL")
        if p == "/live/chunklist.m3u8":
            seq = int(time.time()) // SEG
            lines = ["#EXTM3U", "#EXT-X-VERSION:3", f"#EXT-X-TARGETDURATION:{SEG}", f"#EXT-X-MEDIA-SEQUENCE:{seq - 5}"]
            for s in range(seq - 5, seq + 1):
                lines += [f"#EXTINF:{SEG}.0,", f"/seg/{q.get('station_id', 'TBS')}/{s}.aac"]
            return self.send(200, "\n".join(lines) + "\n", "application/x-mpegURL")
        if p == "/tf/chunklist.m3u8":
            # 実際の radiko と同じく seek から最大 300 秒ずつ返す
            ft = datetime.datetime.strptime(q["ft"], "%Y%m%d%H%M%S").replace(tzinfo=JST)
            to = datetime.datetime.strptime(q["to"], "%Y%m%d%H%M%S").replace(tzinfo=JST)
            seek = datetime.datetime.strptime(q.get("seek") or q["ft"], "%Y%m%d%H%M%S").replace(tzinfo=JST)
            start = int((seek - ft).total_seconds()) // SEG
            total = int((to - ft).total_seconds()) // SEG
            n = min(300 // SEG, total - start)
            lines = ["#EXTM3U", "#EXT-X-VERSION:3", f"#EXT-X-TARGETDURATION:{SEG}", "#EXT-X-MEDIA-SEQUENCE:0"]
            for s in range(start, start + max(n, 0)):
                lines += [f"#EXTINF:{SEG}.0,", f"/seg/{q.get('station_id', 'TBS')}/{s}.aac"]
            lines.append("#EXT-X-ENDLIST")
            return self.send(200, "\n".join(lines) + "\n", "application/x-mpegURL")
        if p.startswith("/seg/"):
            sid = p.split("/")[2]
            freq = {s: f for s, _, f in STATIONS}.get(sid, 440)
            with open(os.path.join(WORK, f"seg_{freq}.aac"), "rb") as f:
                return self.send(200, f.read(), "audio/aac")
        self.send(404, "not found", "text/plain")


def main():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 443), Handler)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(os.path.join(WORK, "server.pem"), os.path.join(WORK, "server.key"))
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    print("mock radiko listening on 127.0.0.1:443", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
