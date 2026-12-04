#include "radiko.h"
#include "http.h"
#include "xml.h"
#include <algorithm>
#include <cstring>

namespace {
const char* AUTH_KEY = "bcd151073c03b352e1ef2fd66c32209da9ca0afa";   // pc_html5 の認証キー
const char* AUTH1_URL = "https://radiko.jp/v2/api/auth1";
const char* AUTH2_URL = "https://radiko.jp/v2/api/auth2";
const char* STATION_LIST_URL = "https://radiko.jp/v3/station/list/%s.xml";
const char* NOW_PROGRAM_URL = "https://radiko.jp/v3/program/now/%s.xml";
const char* WEEKLY_PROGRAM_URL = "https://radiko.jp/v3/program/station/weekly/%s.xml";
const char* STREAM_INFO_URL = "https://radiko.jp/v3/station/stream/pc_html5/%s.xml";
const char* FALLBACK_LIVE_URL = "https://si-f-radiko.smartstream.ne.jp/so/playlist.m3u8";
const char* FALLBACK_TIMEFREE_URL = "https://tf-f-rpaa-radiko.smartstream.ne.jp/tf/playlist.m3u8";

std::string Fmt(const char* f, const std::string& a)
{
    char buf[512];
    _snprintf(buf, sizeof(buf) - 1, f, a.c_str());
    buf[sizeof(buf) - 1] = 0;
    return buf;
}

std::string Base64(const unsigned char* p, size_t n)
{
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        s += t[v >> 18 & 63];
        s += t[v >> 12 & 63];
        s += i + 1 < n ? t[v >> 6 & 63] : '=';
        s += i + 2 < n ? t[v & 63] : '=';
    }
    return s;
}

std::string EncodeComponent(const std::string& s)
{
    std::string r;
    char b[4];
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') r += (char)c;
        else { sprintf(b, "%%%02X", c); r += b; }
    }
    return r;
}

std::unique_ptr<XmlNode> GetXml(const std::string& url, std::string& err)
{
    Bytes body;
    int status = 0;
    if (!Radiko::Get(url, body, status, err)) return nullptr;
    if (status != 200) { err = "HTTP " + std::to_string(status) + " " + url; return nullptr; }
    std::unique_ptr<XmlNode> x = ParseXml(std::string(body.begin(), body.end()));
    if (!x) err = "XML parse error " + url;
    return x;
}

std::string SelectLogo(const XmlNode* st)
{
    std::string best;
    int bestScore = 1 << 30;
    for (size_t i = 0; i < st->children.size(); i++) {
        const XmlNode* c = st->children[i].get();
        if (c->name != "logo") continue;
        std::string url = Trim(c->text);
        if (!StartsWith(url, "http")) continue;
        int w = atoi(c->Attr("width").c_str());
        int score = abs(w - 224);
        if (score < bestScore) { bestScore = score; best = url; }
    }
    return best;
}

ProgramInfo ParseProg(const XmlNode* prog)
{
    ProgramInfo p;
    p.start = ParseJst(prog->Attr("ft"));
    p.end = ParseJst(prog->Attr("to"));
    p.title = TrimW(Utf8ToWide(prog->ChildText("title")));
    p.performer = TrimW(Utf8ToWide(prog->ChildText("pfm")));
    std::wstring desc = Radiko::HtmlToText(prog->ChildText("desc"));
    std::wstring info = Radiko::HtmlToText(prog->ChildText("info"));
    if (desc.empty()) p.description = info;
    else if (info.empty() || info.find(desc) != std::wstring::npos) p.description = info.empty() ? desc : info;
    else p.description = desc + L"\r\n\r\n" + info;
    std::string img = Trim(prog->ChildText("img"));
    if (StartsWith(img, "http")) p.imageUrl = img;
    return p;
}
} // namespace

std::wstring ProgramInfo::Summary() const
{
    std::wstring s;
    bool space = false;
    for (size_t i = 0; i < description.size(); i++) {
        wchar_t c = description[i];
        if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ' || c == 0x3000) { space = !s.empty(); continue; }
        if (space) { s += L' '; space = false; }
        s += c;
    }
    return s;
}

bool Radiko::Get(const std::string& url, Bytes& body, int& status, std::string& err, volatile LONG* cancel,
                 const std::vector<std::string>& headers)
{
    HttpResponse r;
    if (!HttpGet(url, headers, r, cancel)) { err = r.error; status = 0; return false; }
    status = r.status;
    body.swap(r.body);
    return true;
}

bool Radiko::Authenticate(AuthInfo& out, std::string& err, volatile LONG* cancel)
{
    out = AuthInfo();
    std::string user = HexRandom(16);
    std::vector<std::string> h1;
    h1.push_back("X-Radiko-App: pc_html5");
    h1.push_back("X-Radiko-App-Version: 0.0.1");
    h1.push_back("X-Radiko-Device: pc");
    h1.push_back("X-Radiko-User: " + user);
    HttpResponse r1;
    if (!HttpGet(AUTH1_URL, h1, r1, cancel)) { err = "auth1: " + r1.error; return false; }
    if (r1.status != 200) { err = "auth1: HTTP " + std::to_string(r1.status); return false; }
    std::string token = r1.Header("x-radiko-authtoken");
    int len = atoi(r1.Header("x-radiko-keylength").c_str());
    int off = atoi(r1.Header("x-radiko-keyoffset").c_str());
    if (token.empty() || len <= 0 || off < 0 || off + len > (int)strlen(AUTH_KEY)) {
        err = "auth1: missing token or key info";
        return false;
    }
    std::string partial = Base64((const unsigned char*)AUTH_KEY + off, (size_t)len);

    std::vector<std::string> h2;
    h2.push_back("X-Radiko-App: pc_html5");
    h2.push_back("X-Radiko-App-Version: 0.0.1");
    h2.push_back("X-Radiko-AuthToken: " + token);
    h2.push_back("X-Radiko-PartialKey: " + partial);
    h2.push_back("X-Radiko-User: " + user);
    h2.push_back("X-Radiko-Device: pc");
    HttpResponse r2;
    if (!HttpGet(AUTH2_URL, h2, r2, cancel)) { err = "auth2: " + r2.error; return false; }
    if (r2.status != 200) { err = "auth2: HTTP " + std::to_string(r2.status); return false; }
    // 例: "JP13,東京都,tokyo Japan"
    std::string body = Trim(r2.BodyText());
    size_t c1 = body.find(',');
    std::string area = Trim(body.substr(0, c1));
    if (!StartsWith(area, "JP")) { err = "auth2: outside Japan (" + body + ")"; return false; }
    std::string name;
    if (c1 != std::string::npos) {
        size_t c2 = body.find(',', c1 + 1);
        name = Trim(body.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1));
    }
    out.token = token;
    out.areaId = area;
    out.areaName = Utf8ToWide(name);
    return true;
}

bool Radiko::GetStations(const std::string& areaId, std::vector<Station>& out, std::string& err)
{
    out.clear();
    std::unique_ptr<XmlNode> x = GetXml(Fmt(STATION_LIST_URL, areaId), err);
    if (!x) return false;
    std::vector<const XmlNode*> sts;
    x->FindAll("station", sts);
    for (size_t i = 0; i < sts.size(); i++) {
        Station s;
        s.id = Trim(sts[i]->ChildText("id"));
        s.name = TrimW(Utf8ToWide(sts[i]->ChildText("name")));
        s.logoUrl = SelectLogo(sts[i]);
        if (!s.id.empty() && !s.name.empty()) out.push_back(s);
    }
    return true;
}

bool Radiko::GetNowPrograms(const std::string& areaId, std::map<std::string, ProgramInfo>& out, std::string& err)
{
    out.clear();
    std::unique_ptr<XmlNode> x = GetXml(Fmt(NOW_PROGRAM_URL, areaId), err);
    if (!x) return false;
    int64_t now = NowUtc();
    std::vector<const XmlNode*> sts;
    x->FindAll("station", sts);
    for (size_t i = 0; i < sts.size(); i++) {
        std::string id = sts[i]->Attr("id");
        if (id.empty()) continue;
        std::vector<const XmlNode*> progs;
        sts[i]->FindAll("prog", progs);
        ProgramInfo current;
        for (size_t j = 0; j < progs.size(); j++) {
            ProgramInfo p = ParseProg(progs[j]);
            if (!p.Valid()) continue;
            if (!current.Valid()) current = p;
            if (p.start <= now && now < p.end) { current = p; break; }
        }
        if (current.Valid()) out[id] = current;
    }
    return true;
}

bool Radiko::GetWeeklyPrograms(const std::string& stationId, std::map<std::string, std::vector<TimefreeProgram> >& out, std::string& err)
{
    out.clear();
    std::unique_ptr<XmlNode> x = GetXml(Fmt(WEEKLY_PROGRAM_URL, EncodeComponent(stationId)), err);
    if (!x) return false;
    int64_t now = NowUtc();
    int64_t oldest = now - 7 * 86400;
    std::vector<const XmlNode*> progsNodes;
    x->FindAll("progs", progsNodes);
    for (size_t i = 0; i < progsNodes.size(); i++) {
        std::string date = Trim(progsNodes[i]->ChildText("date"));
        for (size_t j = 0; j < progsNodes[i]->children.size(); j++) {
            const XmlNode* prog = progsNodes[i]->children[j].get();
            if (prog->name != "prog") continue;
            TimefreeProgram tp;
            tp.stationId = stationId;
            tp.info = ParseProg(prog);
            if (!tp.info.Valid()) continue;
            tp.date = date.empty() ? BroadcastDateOf(tp.info.start) : date;
            if (tp.info.start > now) tp.availability = TF_NOT_YET;
            else if (tp.info.end > now) tp.availability = TF_ON_AIR;
            else if (tp.info.start < oldest) tp.availability = TF_EXPIRED;
            else if (Trim(prog->ChildText("ts_in_ng")) == "2") tp.availability = TF_NOT_ALLOWED;
            out[tp.date].push_back(tp);
        }
    }
    for (std::map<std::string, std::vector<TimefreeProgram> >::iterator it = out.begin(); it != out.end(); ++it)
        std::sort(it->second.begin(), it->second.end(),
                  [](const TimefreeProgram& a, const TimefreeProgram& b) { return a.info.start < b.info.start; });
    return true;
}

std::vector<std::string> Radiko::GetPlaylistBaseUrls(const std::string& stationId, bool timefree)
{
    std::vector<std::string> urls;
    std::string err;
    std::unique_ptr<XmlNode> x = GetXml(Fmt(STREAM_INFO_URL, EncodeComponent(stationId)), err);
    if (x) {
        std::vector<const XmlNode*> nodes;
        x->FindAll("url", nodes);
        // エリア内 (areafree="0") を優先
        for (int pass = 0; pass < 2; pass++) {
            for (size_t i = 0; i < nodes.size(); i++) {
                if (nodes[i]->Attr("timefree") != (timefree ? "1" : "0")) continue;
                bool inArea = nodes[i]->Attr("areafree") == "0";
                if ((pass == 0) != inArea) continue;
                std::string u = Trim(nodes[i]->ChildText("playlist_create_url"));
                if (!u.empty() && std::find(urls.begin(), urls.end(), u) == urls.end()) urls.push_back(u);
            }
        }
    } else {
        DebugLog("stream XML failed: %s", err.c_str());
    }
    std::string fb = timefree ? FALLBACK_TIMEFREE_URL : FALLBACK_LIVE_URL;
    if (std::find(urls.begin(), urls.end(), fb) == urls.end()) urls.push_back(fb);
    return urls;
}

static std::string AppendQuery(const std::string& base, const std::string& q)
{
    return base + (base.find('?') == std::string::npos ? "?" : "&") + q;
}

std::string Radiko::LiveUrl(const std::string& base, const std::string& stationId, const std::string& lsid)
{
    return AppendQuery(base, "station_id=" + EncodeComponent(stationId) + "&l=15&lsid=" + lsid + "&type=b");
}

std::string Radiko::TimefreeUrl(const std::string& base, const std::string& stationId,
                                int64_t ft, int64_t to, int64_t seek, const std::string& lsid)
{
    std::string f = FormatJst(ft), t = FormatJst(to);
    return AppendQuery(base, "station_id=" + EncodeComponent(stationId) + "&start_at=" + f + "&ft=" + f +
                       "&end_at=" + t + "&to=" + t + "&seek=" + FormatJst(seek) + "&l=15&lsid=" + lsid + "&type=b");
}

std::vector<std::string> Radiko::StreamHeaders(const AuthInfo& auth)
{
    std::vector<std::string> h;
    h.push_back("X-Radiko-AuthToken: " + auth.token);
    h.push_back("X-Radiko-AreaId: " + auth.areaId);
    return h;
}

std::wstring Radiko::HtmlToText(const std::string& html)
{
    // タグを除去し、改行タグは改行に、エンティティを展開する
    std::string s;
    for (size_t i = 0; i < html.size(); i++) {
        if (html[i] == '<') {
            size_t e = html.find('>', i);
            if (e == std::string::npos) break;
            std::string tag = ToLower(html.substr(i + 1, e - i - 1));
            if (StartsWith(tag, "br") || StartsWith(tag, "/p") || StartsWith(tag, "/div") || StartsWith(tag, "/li") ||
                (tag.size() >= 2 && tag[0] == '/' && tag[1] == 'h'))
                s += '\n';
            i = e;
        } else s += html[i];
    }
    std::unique_ptr<XmlNode> dummy;  // エンティティ展開は XML パーサーの実装を使う
    std::string wrapped = "<x>" ;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i);
            bool ent = semi != std::string::npos && semi - i <= 10;
            wrapped += ent ? "&" : "&amp;";
        } else if (s[i] == '<') wrapped += "&lt;";
        else wrapped += s[i];
    }
    wrapped += "</x>";
    std::string text = s;
    std::unique_ptr<XmlNode> x = ParseXml(wrapped);
    if (x) text = x->text;
    std::wstring w = Utf8ToWide(text);
    // 空白の整理: 行内の連続空白を 1 つに、行頭・行末の空白を除去、3 行以上の空行を 2 行に
    std::wstring out, line;
    int blank = 0;
    std::vector<std::wstring> lines;
    size_t p = 0;
    while (p <= w.size()) {
        size_t e = w.find(L'\n', p);
        if (e == std::wstring::npos) e = w.size();
        std::wstring l = w.substr(p, e - p), c;
        bool sp = false;
        for (size_t i = 0; i < l.size(); i++) {
            wchar_t ch = l[i];
            if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == 0x3000 || ch == 0xA0) { sp = !c.empty(); continue; }
            if (sp) { c += L' '; sp = false; }
            c += ch;
        }
        lines.push_back(c);
        p = e + 1;
    }
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i].empty()) { if (!out.empty()) blank++; continue; }
        if (!out.empty()) out += blank > 0 ? L"\r\n\r\n" : L"\r\n";
        blank = 0;
        out += lines[i];
    }
    return out;
}

std::vector<std::string> Radiko::TimefreeDays()
{
    std::vector<std::string> days;
    int64_t now = NowUtc();
    for (int i = 0; i <= 7; i++) days.push_back(BroadcastDateOf(now - (int64_t)i * 86400));
    return days;
}
