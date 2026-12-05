#include "http.h"
#include "inflate.h"
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/error.h>
#include <cstdio>
#include <cstdlib>

static mbedtls_x509_crt g_ca;
static bool g_caLoaded = false;

std::string HttpResponse::Header(const char* lowerName) const
{
    std::map<std::string, std::string>::const_iterator it = headers.find(lowerName);
    return it == headers.end() ? std::string() : it->second;
}

bool HttpInit(const std::wstring& caPemPath)
{
    mbedtls_x509_crt_init(&g_ca);
    FILE* f = _wfopen(caPemPath.c_str(), L"rb");
    if (!f) return false;
    std::string pem;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) pem.append(buf, n);
    fclose(f);
    // mbedtls は終端の NUL を含めた長さを要求する
    int r = mbedtls_x509_crt_parse(&g_ca, (const unsigned char*)pem.c_str(), pem.size() + 1);
    g_caLoaded = (r >= 0) && g_ca.version != 0;   // r > 0 は一部の証明書が読めなかった件数
    DebugLog("HttpInit: parse=%d loaded=%d", r, (int)g_caLoaded);
    return g_caLoaded;
}

namespace {

struct Url {
    bool https = true;
    std::string host, port, path;
};

bool ParseUrl(const std::string& url, Url& u)
{
    std::string rest;
    if (StartsWith(url, "https://")) { u.https = true; rest = url.substr(8); }
    else if (StartsWith(url, "http://")) { u.https = false; rest = url.substr(7); }
    else return false;
    size_t slash = rest.find('/');
    std::string hostport = slash == std::string::npos ? rest : rest.substr(0, slash);
    u.path = slash == std::string::npos ? "/" : rest.substr(slash);
    size_t colon = hostport.rfind(':');
    if (colon != std::string::npos) { u.host = hostport.substr(0, colon); u.port = hostport.substr(colon + 1); }
    else { u.host = hostport; u.port = u.https ? "443" : "80"; }
    return !u.host.empty();
}

// 相対 URL を絶対 URL に解決 (リダイレクトの Location 用)
std::string Resolve(const std::string& base, const std::string& ref)
{
    if (StartsWith(ref, "http://") || StartsWith(ref, "https://")) return ref;
    Url b;
    if (!ParseUrl(base, b)) return ref;
    std::string origin = (b.https ? "https://" : "http://") + b.host +
        ((b.https && b.port == "443") || (!b.https && b.port == "80") ? "" : ":" + b.port);
    if (!ref.empty() && ref[0] == '/') return origin + ref;
    std::string dir = b.path.substr(0, b.path.find('?'));
    dir = dir.substr(0, dir.rfind('/') + 1);
    return origin + dir + ref;
}

// 1 回の接続 (TLS または平文)
class Conn {
public:
    Conn() : tls_(false), sslReady_(false)
    {
        mbedtls_net_init(&net_);
        mbedtls_ssl_init(&ssl_);
        mbedtls_ssl_config_init(&conf_);
        mbedtls_ctr_drbg_init(&drbg_);
        mbedtls_entropy_init(&entropy_);
    }
    ~Conn()
    {
        if (sslReady_) mbedtls_ssl_close_notify(&ssl_);
        mbedtls_net_free(&net_);
        mbedtls_ssl_free(&ssl_);
        mbedtls_ssl_config_free(&conf_);
        mbedtls_ctr_drbg_free(&drbg_);
        mbedtls_entropy_free(&entropy_);
    }

    bool Open(const Url& u, std::string& err, volatile LONG* cancel)
    {
        tls_ = u.https;
        int r = mbedtls_net_connect(&net_, u.host.c_str(), u.port.c_str(), MBEDTLS_NET_PROTO_TCP);
        if (r != 0) { err = "connect " + u.host + ": " + Err(r); return false; }
        if (!tls_) return true;

        const char* pers = "radikoxp";
        r = mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_, (const unsigned char*)pers, strlen(pers));
        if (r != 0) { err = "drbg: " + Err(r); return false; }
        r = mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        if (r != 0) { err = "config: " + Err(r); return false; }
        mbedtls_ssl_conf_min_version(&conf_, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3); // TLS 1.2
        mbedtls_ssl_conf_authmode(&conf_, g_caLoaded ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_NONE);
        if (g_caLoaded) mbedtls_ssl_conf_ca_chain(&conf_, &g_ca, NULL);
        mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
        mbedtls_ssl_conf_read_timeout(&conf_, 1000);
        r = mbedtls_ssl_setup(&ssl_, &conf_);
        if (r != 0) { err = "ssl setup: " + Err(r); return false; }
        mbedtls_ssl_set_hostname(&ssl_, u.host.c_str());
        mbedtls_ssl_set_bio(&ssl_, &net_, mbedtls_net_send, NULL, mbedtls_net_recv_timeout);
        int waited = 0;
        while ((r = mbedtls_ssl_handshake(&ssl_)) != 0) {
            if (cancel && *cancel) { err = "cancelled"; return false; }
            if (r == MBEDTLS_ERR_SSL_TIMEOUT) { if (++waited > 20) { err = "handshake timeout"; return false; } continue; }
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
                err = "handshake " + u.host + ": " + Err(r);
                uint32_t flags = mbedtls_ssl_get_verify_result(&ssl_);
                if (flags) { char vb[256]; mbedtls_x509_crt_verify_info(vb, sizeof(vb), "", flags); err += " / "; err += vb; }
                return false;
            }
        }
        sslReady_ = true;
        return true;
    }

    bool Write(const std::string& data, std::string& err)
    {
        size_t off = 0;
        while (off < data.size()) {
            int r = tls_ ? mbedtls_ssl_write(&ssl_, (const unsigned char*)data.data() + off, data.size() - off)
                         : mbedtls_net_send(&net_, (const unsigned char*)data.data() + off, data.size() - off);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r <= 0) { err = "write: " + Err(r); return false; }
            off += (size_t)r;
        }
        return true;
    }

    // 戻り値: >0 読んだバイト数、0 接続終了、-1 タイムアウト (1 秒)、-2 エラー
    int Read(unsigned char* buf, size_t len)
    {
        int r = tls_ ? mbedtls_ssl_read(&ssl_, buf, len) : mbedtls_net_recv_timeout(&net_, buf, len, 1000);
        if (r > 0) return r;
        if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_NET_CONN_RESET) return 0;
        if (r == MBEDTLS_ERR_SSL_TIMEOUT) return -1;
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return -1;
        return -2;
    }

    static std::string Err(int r)
    {
        char b[200];
        mbedtls_strerror(r, b, sizeof(b));
        char c[240];
        sprintf(c, "%s (-0x%04x)", b, (unsigned)-r);
        return c;
    }

private:
    bool tls_, sslReady_;
    mbedtls_net_context net_;
    mbedtls_ssl_context ssl_;
    mbedtls_ssl_config conf_;
    mbedtls_ctr_drbg_context drbg_;
    mbedtls_entropy_context entropy_;
};

// chunked 転送の本文を復号
bool DecodeChunked(const Bytes& in, Bytes& out)
{
    size_t p = 0;
    out.clear();
    while (p < in.size()) {
        size_t lineEnd = p;
        while (lineEnd + 1 < in.size() && !(in[lineEnd] == '\r' && in[lineEnd + 1] == '\n')) lineEnd++;
        if (lineEnd + 1 >= in.size()) return false;
        std::string sizeLine(in.begin() + p, in.begin() + lineEnd);
        unsigned long n = strtoul(sizeLine.c_str(), NULL, 16);
        p = lineEnd + 2;
        if (n == 0) return true;
        if (p + n > in.size()) return false;
        out.insert(out.end(), in.begin() + p, in.begin() + p + n);
        p += n + 2;
    }
    return true;
}

bool GetOnce(const std::string& url, const std::vector<std::string>& extra, HttpResponse& resp, volatile LONG* cancel)
{
    Url u;
    if (!ParseUrl(url, u)) { resp.error = "bad url: " + url; return false; }
    Conn c;
    if (!c.Open(u, resp.error, cancel)) return false;

    std::string req = "GET " + u.path + " HTTP/1.1\r\nHost: " + u.host;
    if (!((u.https && u.port == "443") || (!u.https && u.port == "80"))) req += ":" + u.port;
    req += "\r\nUser-Agent: Mozilla/5.0 (Windows NT 5.1) RadikoXP/1.0\r\nAccept: */*\r\nAccept-Encoding: identity\r\n"
           "Cache-Control: no-cache\r\nPragma: no-cache\r\nConnection: close\r\n";
    for (size_t i = 0; i < extra.size(); i++) req += extra[i] + "\r\n";
    req += "\r\n";
    if (!c.Write(req, resp.error)) return false;

    Bytes raw;
    size_t headerEnd = std::string::npos;
    long long contentLength = -1;
    bool chunked = false;
    int idle = 0;
    unsigned char buf[16384];
    for (;;) {
        if (cancel && *cancel) { resp.error = "cancelled"; return false; }
        int r = c.Read(buf, sizeof(buf));
        if (r == -1) { if (++idle > 20) { resp.error = "timeout"; return false; } continue; }
        if (r == -2) { resp.error = "read error"; return false; }
        if (r == 0) break;
        idle = 0;
        raw.insert(raw.end(), buf, buf + r);
        if (raw.size() > 64u * 1024 * 1024) { resp.error = "response too large"; return false; }
        if (headerEnd == std::string::npos) {
            for (size_t i = 3; i < raw.size(); i++)
                if (raw[i - 3] == '\r' && raw[i - 2] == '\n' && raw[i - 1] == '\r' && raw[i] == '\n') { headerEnd = i + 1; break; }
            if (headerEnd != std::string::npos) {
                std::string head(raw.begin(), raw.begin() + headerEnd);
                size_t lineEnd = head.find("\r\n");
                std::string status = head.substr(0, lineEnd);
                size_t sp = status.find(' ');
                resp.status = sp == std::string::npos ? 0 : atoi(status.c_str() + sp + 1);
                size_t pos = lineEnd + 2;
                while (pos < head.size()) {
                    size_t e = head.find("\r\n", pos);
                    if (e == std::string::npos || e == pos) break;
                    std::string line = head.substr(pos, e - pos);
                    size_t colon = line.find(':');
                    if (colon != std::string::npos)
                        resp.headers[ToLower(Trim(line.substr(0, colon)))] = Trim(line.substr(colon + 1));
                    pos = e + 2;
                }
                std::string cl = resp.Header("content-length");
                if (!cl.empty()) contentLength = atoll(cl.c_str());
                chunked = ToLower(resp.Header("transfer-encoding")).find("chunked") != std::string::npos;
            }
        }
        if (headerEnd != std::string::npos && !chunked && contentLength >= 0 &&
            (long long)(raw.size() - headerEnd) >= contentLength) break;
        if (headerEnd != std::string::npos && chunked && raw.size() >= 5 &&
            memcmp(&raw[raw.size() - 5], "0\r\n\r\n", 5) == 0) break;
    }
    if (headerEnd == std::string::npos) { resp.error = "no response"; return false; }
    Bytes body(raw.begin() + headerEnd, raw.end());
    if (chunked) {
        if (!DecodeChunked(body, resp.body)) { resp.error = "bad chunked body"; return false; }
    } else {
        if (contentLength >= 0 && (long long)body.size() > contentLength) body.resize((size_t)contentLength);
        resp.body.swap(body);
    }
    // radiko の番組表は Accept-Encoding: identity でも gzip で返る。Content-Encoding に従って展開する
    // (ヘッダーが無くても本文が gzip ならば展開する)
    std::string enc = ToLower(resp.Header("content-encoding"));
    if (enc.find("gzip") != std::string::npos || (enc.empty() && IsGzip(resp.body))) {
        Bytes plain;
        if (!Gunzip(resp.body, plain, resp.error)) return false;
        resp.body.swap(plain);
    } else if (enc.find("deflate") != std::string::npos) {
        Bytes plain;
        if (!InflateZlib(resp.body, plain, resp.error)) return false;
        resp.body.swap(plain);
    }
    return true;
}

} // namespace

bool HttpGet(const std::string& url, const std::vector<std::string>& extraHeaders, HttpResponse& resp, volatile LONG* cancel)
{
    std::string cur = url;
    for (int i = 0; i < 4; i++) {
        resp = HttpResponse();
        if (!GetOnce(cur, extraHeaders, resp, cancel)) {
            DebugLog("HTTP GET %s failed: %s", cur.c_str(), resp.error.c_str());
            return false;
        }
        if (resp.status >= 300 && resp.status < 400 && !resp.Header("location").empty()) {
            cur = Resolve(cur, resp.Header("location"));
            continue;
        }
        DebugLog("HTTP GET %s -> %d (%u bytes)", cur.c_str(), resp.status, (unsigned)resp.body.size());
        return true;
    }
    resp.error = "too many redirects";
    return false;
}
