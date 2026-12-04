// HTTPS クライアント (Winsock + mbedTLS)。XP 標準の SChannel は TLS 1.2 に対応しないため自前で実装する。
#pragma once
#include "common.h"

struct HttpResponse {
    int status = 0;
    std::map<std::string, std::string> headers;   // キーは小文字
    Bytes body;
    std::string error;                            // 通信エラーの説明 (status == 0 のとき)

    std::string Header(const char* lowerName) const;
    std::string BodyText() const { return std::string(body.begin(), body.end()); }
};

// CA 証明書 (PEM) を読み込む。アプリ起動時に一度だけ呼ぶ。
bool HttpInit(const std::wstring& caPemPath);

// GET。extraHeaders は "Name: value" の形式。cancel が非 0 になると中断する。
// 通信に失敗したら false (resp.error に理由)。HTTP のステータス コードは resp.status で判定する。
bool HttpGet(const std::string& url, const std::vector<std::string>& extraHeaders,
             HttpResponse& resp, volatile LONG* cancel = nullptr);
