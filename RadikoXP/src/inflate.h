// gzip / zlib / deflate の展開 (RFC 1950・1951・1952)。
// radiko の番組表 XML は Accept-Encoding: identity を送っても gzip で返るため、HTTP 層で展開する。
#pragma once
#include "common.h"

// gzip (先頭 1f 8b) を展開する。壊れていたら false (err に理由)。
bool Gunzip(const Bytes& in, Bytes& out, std::string& err);

// Content-Encoding: deflate の本文 (zlib 形式。生の deflate にも対応) を展開する。
bool InflateZlib(const Bytes& in, Bytes& out, std::string& err);

inline bool IsGzip(const Bytes& b) { return b.size() >= 3 && b[0] == 0x1f && b[1] == 0x8b && b[2] == 8; }
