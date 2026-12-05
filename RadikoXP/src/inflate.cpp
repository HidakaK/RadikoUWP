// deflate の展開。zlib の contrib/puff (Mark Adler) と同じ、正準ハフマン符号を 1 ビットずつ復号する方式。
#include "inflate.h"

namespace {

const size_t kMaxOutput = 64u * 1024 * 1024;   // 展開後の上限 (圧縮爆弾対策)

struct Huffman {
    short count[16];    // 符号長ごとの符号の数
    short symbol[288];  // 符号順に並べた記号
};

struct State {
    const unsigned char* in;
    size_t inLen;
    size_t pos;
    unsigned long bitBuf;
    int bitCnt;
    Bytes* out;
    bool bad;
};

int Bits(State& s, int need)
{
    unsigned long val = s.bitBuf;
    while (s.bitCnt < need) {
        if (s.pos >= s.inLen) { s.bad = true; return 0; }
        val |= (unsigned long)s.in[s.pos++] << s.bitCnt;
        s.bitCnt += 8;
    }
    s.bitBuf = val >> need;
    s.bitCnt -= need;
    return (int)(val & ((1UL << need) - 1));
}

int Decode(State& s, const Huffman& h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= Bits(s, 1);
        if (s.bad) return -1;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

// 戻り値: 0 = 完全な符号, 正 = 不完全, 負 = 符号が多すぎる
int Construct(Huffman& h, const short* length, int n)
{
    for (int len = 0; len <= 15; len++) h.count[len] = 0;
    for (int sym = 0; sym < n; sym++) h.count[length[sym]]++;
    if (h.count[0] == n) return 0;
    int left = 1;
    for (int len = 1; len <= 15; len++) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) return left;
    }
    short offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + h.count[len];
    for (int sym = 0; sym < n; sym++)
        if (length[sym] != 0) h.symbol[offs[length[sym]]++] = (short)sym;
    return left;
}

bool Stored(State& s)
{
    s.bitBuf = 0;
    s.bitCnt = 0;
    if (s.pos + 4 > s.inLen) return false;
    unsigned len = s.in[s.pos] | (s.in[s.pos + 1] << 8);
    unsigned nlen = s.in[s.pos + 2] | (s.in[s.pos + 3] << 8);
    s.pos += 4;
    if (len != (~nlen & 0xffff) || s.pos + len > s.inLen) return false;
    if (s.out->size() + len > kMaxOutput) return false;
    s.out->insert(s.out->end(), s.in + s.pos, s.in + s.pos + len);
    s.pos += len;
    return true;
}

bool Codes(State& s, const Huffman& lencode, const Huffman& distcode)
{
    static const short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                     35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                     257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                     8193, 12289, 16385, 24577 };
    static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    for (;;) {
        int sym = Decode(s, lencode);
        if (sym < 0) return false;
        if (sym < 256) {
            if (s.out->size() >= kMaxOutput) return false;
            s.out->push_back((unsigned char)sym);
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            size_t len = (size_t)(lbase[sym] + Bits(s, lext[sym]));
            int dsym = Decode(s, distcode);
            if (dsym < 0 || dsym >= 30) return false;
            size_t dist = (size_t)(dbase[dsym] + Bits(s, dext[dsym]));
            if (s.bad || dist > s.out->size() || s.out->size() + len > kMaxOutput) return false;
            size_t from = s.out->size() - dist;
            for (size_t i = 0; i < len; i++) s.out->push_back((*s.out)[from + i]);  // 重なる複写があるので 1 バイトずつ
        }
    }
}

bool Fixed(State& s)
{
    static bool built = false;
    static Huffman lencode, distcode;
    if (!built) {
        short lengths[288];
        int sym = 0;
        for (; sym < 144; sym++) lengths[sym] = 8;
        for (; sym < 256; sym++) lengths[sym] = 9;
        for (; sym < 280; sym++) lengths[sym] = 7;
        for (; sym < 288; sym++) lengths[sym] = 8;
        Construct(lencode, lengths, 288);
        for (sym = 0; sym < 30; sym++) lengths[sym] = 5;
        Construct(distcode, lengths, 30);
        built = true;   // 作業スレッドから同時に呼ばれても同じ内容を書くだけなので害は無い
    }
    return Codes(s, lencode, distcode);
}

bool Dynamic(State& s)
{
    static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    short lengths[320];
    Huffman lencode, distcode;
    int nlen = Bits(s, 5) + 257;
    int ndist = Bits(s, 5) + 1;
    int ncode = Bits(s, 4) + 4;
    if (s.bad || nlen > 286 || ndist > 30) return false;
    int index = 0;
    for (; index < ncode; index++) lengths[order[index]] = (short)Bits(s, 3);
    for (; index < 19; index++) lengths[order[index]] = 0;
    if (s.bad || Construct(lencode, lengths, 19) != 0) return false;
    index = 0;
    while (index < nlen + ndist) {
        int sym = Decode(s, lencode);
        if (sym < 0) return false;
        if (sym < 16) { lengths[index++] = (short)sym; continue; }
        short len = 0;
        int rep;
        if (sym == 16) {
            if (index == 0) return false;
            len = lengths[index - 1];
            rep = 3 + Bits(s, 2);
        } else if (sym == 17) {
            rep = 3 + Bits(s, 3);
        } else {
            rep = 11 + Bits(s, 7);
        }
        if (s.bad || index + rep > nlen + ndist) return false;
        while (rep--) lengths[index++] = len;
    }
    if (lengths[256] == 0) return false;
    int err = Construct(lencode, lengths, nlen);
    if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1)) return false;
    err = Construct(distcode, lengths + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1)) return false;
    return Codes(s, lencode, distcode);
}

// 生の deflate を展開する。成功すると *used に消費したバイト数
bool InflateRaw(const unsigned char* in, size_t inLen, Bytes& out, size_t* used)
{
    State s;
    s.in = in;
    s.inLen = inLen;
    s.pos = 0;
    s.bitBuf = 0;
    s.bitCnt = 0;
    s.out = &out;
    s.bad = false;
    int last;
    do {
        last = Bits(s, 1);
        int type = Bits(s, 2);
        if (s.bad) return false;
        bool ok = type == 0 ? Stored(s) : type == 1 ? Fixed(s) : type == 2 ? Dynamic(s) : false;
        if (!ok || s.bad) return false;
    } while (!last);
    if (used) *used = s.pos;
    return true;
}

unsigned long Crc32(const unsigned char* p, size_t n)
{
    unsigned long c = 0xffffffffUL;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320UL & (0UL - (c & 1)));
    }
    return c ^ 0xffffffffUL;
}

unsigned long Le32(const unsigned char* p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

} // namespace

bool Gunzip(const Bytes& in, Bytes& out, std::string& err)
{
    out.clear();
    if (!IsGzip(in) || in.size() < 18) { err = "gzip: bad header"; return false; }
    // 複数メンバーの gzip はつなげて展開する
    size_t p = 0;
    while (p + 18 <= in.size() && in[p] == 0x1f && in[p + 1] == 0x8b && in[p + 2] == 8) {
        unsigned char flg = in[p + 3];
        size_t q = p + 10;
        if (flg & 4) {                       // FEXTRA
            if (q + 2 > in.size()) { err = "gzip: truncated"; return false; }
            q += 2 + (in[q] | (in[q + 1] << 8));
        }
        if (flg & 8) { while (q < in.size() && in[q]) q++; q++; }    // FNAME
        if (flg & 16) { while (q < in.size() && in[q]) q++; q++; }   // FCOMMENT
        if (flg & 2) q += 2;                                          // FHCRC
        if (q >= in.size()) { err = "gzip: truncated"; return false; }
        size_t start = out.size(), used = 0;
        if (!InflateRaw(&in[q], in.size() - q, out, &used)) { err = "gzip: bad deflate data"; return false; }
        q += used;
        if (q + 8 > in.size()) { err = "gzip: truncated trailer"; return false; }
        size_t n = out.size() - start;
        if (Le32(&in[q]) != Crc32(n ? &out[start] : nullptr, n) || Le32(&in[q + 4]) != (unsigned long)(n & 0xffffffffUL)) {
            err = "gzip: checksum mismatch";
            return false;
        }
        p = q + 8;
    }
    return true;
}

bool InflateZlib(const Bytes& in, Bytes& out, std::string& err)
{
    out.clear();
    if (in.empty()) return true;
    // zlib ヘッダー (CM = 8、FCHECK) があれば飛ばす。無ければ生の deflate とみなす
    size_t skip = 0;
    if (in.size() >= 2 && (in[0] & 0x0f) == 8 && ((in[0] << 8) | in[1]) % 31 == 0 && !(in[1] & 0x20)) skip = 2;
    if (!InflateRaw(&in[skip], in.size() - skip, out, nullptr)) {
        out.clear();
        if (skip == 0 || !InflateRaw(&in[0], in.size(), out, nullptr)) { err = "deflate: bad data"; return false; }
    }
    return true;
}
