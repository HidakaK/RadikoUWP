#include "player.h"
#include "resource.h"
#include <neaacdec.h>
#include <mmsystem.h>
#include <deque>
#include <set>
#include <algorithm>

namespace {

const int kMaxConsecutiveErrors = 6;
const int kLiveStartSegmentsFromEdge = 3;
const int kMaxBufferedSecondsLive = 90;       // ライブ: 一時停止中に溜める上限 (超えたら古い順に捨てる)
const int kMaxReadAheadSecondsTimefree = 60;  // タイムフリー: 先読みの上限
const int kPrebufferMs = 1500;                // 再生開始前に溜める量
const int kWaveBuffers = 8;
const int kWaveBufferMs = 250;

const int kSampleRates[] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };

struct Frame {
    Bytes data;
    int sampleRate;
    int samples;      // 1 チャンネルあたりの (コア) サンプル数
    int gen;
};

// ADTS フレームに分解 (ID3 タグは読み飛ばす。MPEG-TS なら空)
void ParseAdts(const Bytes& d, std::vector<Frame>& out, int gen)
{
    size_t len = d.size(), p = 0;
    if (len >= 376 && d[0] == 0x47 && d[188] == 0x47) return;
    while (p + 7 <= len) {
        if (p + 10 <= len && d[p] == 'I' && d[p + 1] == 'D' && d[p + 2] == '3') {
            size_t sz = ((d[p + 6] & 0x7F) << 21) | ((d[p + 7] & 0x7F) << 14) | ((d[p + 8] & 0x7F) << 7) | (d[p + 9] & 0x7F);
            p += 10 + sz + ((d[p + 5] & 0x10) ? 10 : 0);
            continue;
        }
        if (d[p] == 0xFF && (d[p + 1] & 0xF6) == 0xF0) {
            int sf = (d[p + 2] >> 2) & 0x0F;
            size_t fl = ((d[p + 3] & 0x03) << 11) | (d[p + 4] << 3) | ((d[p + 5] >> 5) & 0x07);
            size_t hl = (d[p + 1] & 0x01) ? 7 : 9;
            int blocks = (d[p + 6] & 0x03) + 1;
            if (sf < 13 && fl >= hl && p + fl <= len) {
                Frame f;
                f.data.assign(d.begin() + p, d.begin() + p + fl);
                f.sampleRate = kSampleRates[sf];
                f.samples = 1024 * blocks;
                f.gen = gen;
                out.push_back(f);
                p += fl;
                continue;
            }
            if (sf < 13 && fl >= hl && p + fl > len) break;
        }
        p++;
    }
}

struct Segment {
    std::string url;
    long long seq;
    double duration;
};

struct MediaPlaylist {
    double targetDuration = 5;
    bool endList = false;
    std::vector<Segment> segs;
};

std::string ResolveUrl(const std::string& base, const std::string& ref)
{
    if (StartsWith(ref, "http://") || StartsWith(ref, "https://")) return ref;
    size_t scheme = base.find("://");
    size_t hostEnd = base.find('/', scheme + 3);
    std::string origin = base.substr(0, hostEnd);
    if (!ref.empty() && ref[0] == '/') return origin + ref;
    std::string path = base.substr(0, base.find('?'));
    return path.substr(0, path.rfind('/') + 1) + ref;
}

std::vector<std::string> Lines(const std::string& t)
{
    std::vector<std::string> v;
    size_t p = 0;
    while (p <= t.size()) {
        size_t e = t.find('\n', p);
        if (e == std::string::npos) e = t.size();
        v.push_back(Trim(t.substr(p, e - p)));
        p = e + 1;
    }
    return v;
}

std::string FindVariant(const std::string& text, const std::string& base)
{
    std::vector<std::string> l = Lines(text);
    for (size_t i = 0; i < l.size(); i++)
        if (StartsWith(l[i], "#EXT-X-STREAM-INF"))
            for (size_t j = i + 1; j < l.size(); j++)
                if (!l[j].empty() && l[j][0] != '#') return ResolveUrl(base, l[j]);
    return std::string();
}

MediaPlaylist ParsePlaylist(const std::string& text, const std::string& base)
{
    MediaPlaylist m;
    long long seq = -1;
    bool hasSeq = false, expect = false;
    double dur = 0;
    std::vector<std::string> l = Lines(text);
    for (size_t i = 0; i < l.size(); i++) {
        const std::string& s = l[i];
        if (s.empty()) continue;
        if (StartsWith(s, "#EXT-X-TARGETDURATION:")) { double d = atof(s.c_str() + 22); if (d > 0) m.targetDuration = d; }
        else if (StartsWith(s, "#EXT-X-MEDIA-SEQUENCE:")) { seq = atoll(s.c_str() + 22); hasSeq = true; }
        else if (StartsWith(s, "#EXT-X-ENDLIST")) m.endList = true;
        else if (StartsWith(s, "#EXTINF:")) { dur = atof(s.c_str() + 8); expect = true; }
        else if (s[0] != '#') {
            if (expect) {
                Segment sg;
                sg.url = ResolveUrl(base, s);
                sg.seq = hasSeq ? seq : -1;
                sg.duration = dur > 0 ? dur : m.targetDuration;
                m.segs.push_back(sg);
                if (hasSeq) seq++;
            }
            expect = false;
        }
    }
    return m;
}

} // namespace

// 1 回の再生 (局・番組) の状態。スレッド間で共有する
struct PlayerSession {
    HWND notify;
    AuthInfo auth;
    std::string stationId;
    bool timefree = false;
    ProgramInfo program;
    volatile LONG* volume;

    volatile LONG cancel = 0;
    volatile LONG gen = 0;             // シークのたびに増える
    volatile LONG endOfStream = 0;
    volatile LONG failed = 0;
    volatile LONG paused = 0;
    volatile LONG state = PS_CONNECTING;

    CRITICAL_SECTION cs;
    std::deque<Frame> frames;
    HANDLE frameEvent;                 // フレーム追加・状態変化で通知
    int sampleRate = 0;                // ADTS のサンプル レート
    int64_t baseOffset = 0;            // タイムフリー: 取得を始める位置 (番組先頭からの秒)
    int64_t seekPositionBase = 0;      // タイムフリー: 出力の 0 サンプル目が番組の何秒目か
    int64_t pendingSeek = -1;
    std::wstring error;
    std::vector<std::string> baseUrls;
    std::string lsid;

    HWAVEOUT wave = NULL;
    int outRate = 0;                   // 出力のサンプル レート (HE-AAC では ADTS の 2 倍)
    HANDLE threads[2] = { NULL, NULL };

    PlayerSession() { InitializeCriticalSection(&cs); frameEvent = CreateEventW(NULL, FALSE, FALSE, NULL); }
    ~PlayerSession() { DeleteCriticalSection(&cs); CloseHandle(frameEvent); }

    void SetState(PlayerState s)
    {
        if (InterlockedExchange(&state, s) != s) PostMessageW(notify, WM_APP_PLAYER, PE_STATE, 0);
    }
    void Fail(UINT msgId, const std::string& detail)
    {
        DebugLog("player fail: %s", detail.c_str());
        EnterCriticalSection(&cs);
        if (error.empty()) error = LoadStr(msgId);
        LeaveCriticalSection(&cs);
        if (InterlockedExchange(&failed, 1) == 0) PostMessageW(notify, WM_APP_PLAYER, PE_FAILED, 0);
        SetEvent(frameEvent);
    }
    size_t QueuedFrames() { EnterCriticalSection(&cs); size_t n = frames.size(); LeaveCriticalSection(&cs); return n; }

    void Enqueue(std::vector<Frame>& fs, int g)
    {
        EnterCriticalSection(&cs);
        if (g == gen) {
            for (size_t i = 0; i < fs.size(); i++) {
                if (sampleRate == 0) sampleRate = fs[i].sampleRate;
                if (fs[i].sampleRate != sampleRate) continue;
                frames.push_back(fs[i]);
            }
            if (!timefree && sampleRate > 0) {
                size_t maxFrames = (size_t)kMaxBufferedSecondsLive * sampleRate / 1024;
                while (frames.size() > maxFrames) frames.pop_front();
            }
        }
        LeaveCriticalSection(&cs);
        SetEvent(frameEvent);
    }

    bool Fetch(const std::string& url, Bytes& body, bool& fatal)
    {
        int status = 0;
        std::string err;
        fatal = false;
        if (!Radiko::Get(url, body, status, err, &cancel, Radiko::StreamHeaders(auth))) return false;
        if (status == 401 || status == 403) { fatal = true; return false; }
        return status == 200;
    }

    bool LoadPlaylist(const std::string& url, std::string& mediaUrl, MediaPlaylist& m, bool& fatal)
    {
        Bytes b;
        if (!Fetch(url, b, fatal)) return false;
        std::string text(b.begin(), b.end());
        mediaUrl = url;
        std::string v = FindVariant(text, url);
        if (!v.empty()) {
            mediaUrl = v;
            if (!Fetch(v, b, fatal)) return false;
            text.assign(b.begin(), b.end());
        }
        m = ParsePlaylist(text, mediaUrl);
        return true;
    }

    std::string TimefreeUrlFor(const std::string& base, int64_t seekAbs)
    {
        return Radiko::TimefreeUrl(base, stationId, program.start, program.end, seekAbs, lsid);
    }

    void Delay(int ms) { for (int t = 0; t < ms && !cancel; t += 100) Sleep(100); }
    bool HandleError(int& errors, bool fatal, int g)
    {
        if (fatal) { if (g == gen) Fail(IDS_ERR_STREAM_DENIED, "HTTP 401/403"); return false; }
        if (++errors >= kMaxConsecutiveErrors) { if (g == gen) Fail(IDS_ERR_STREAM_LOST, "too many errors"); return false; }
        Delay(2000);
        return !cancel;
    }

    void LiveProducer();
    void TimefreeProducer();
    void Output();
};

void PlayerSession::LiveProducer()
{
    // 候補の URL を順に試す
    std::string mediaUrl;
    MediaPlaylist m;
    bool opened = false, fatal = false;
    for (size_t i = 0; i < baseUrls.size() && !cancel && !opened; i++) {
        std::string url = Radiko::LiveUrl(baseUrls[i], stationId, lsid);
        if (LoadPlaylist(url, mediaUrl, m, fatal) && !m.segs.empty()) opened = true;
        else if (fatal) break;
    }
    if (cancel) return;
    if (!opened) { Fail(fatal ? IDS_ERR_STREAM_DENIED : IDS_ERR_STREAM_OPEN, "live open failed"); return; }

    std::set<std::string> seen;
    long long lastSeq = -1;
    size_t start = m.segs.size() > (size_t)kLiveStartSegmentsFromEdge ? m.segs.size() - kLiveStartSegmentsFromEdge : 0;
    for (size_t i = 0; i < start; i++) { seen.insert(m.segs[i].url); lastSeq = std::max(lastSeq, m.segs[i].seq); }
    std::deque<Segment> queue(m.segs.begin() + start, m.segs.end());
    double target = m.targetDuration;
    int errors = 0;
    bool first = true;
    while (!cancel) {
        while (!queue.empty() && !cancel) {
            Segment sg = queue.front();
            Bytes b;
            if (!Fetch(sg.url, b, fatal)) { if (!HandleError(errors, fatal, 0)) return; continue; }
            queue.pop_front();
            seen.insert(sg.url);
            lastSeq = std::max(lastSeq, sg.seq);
            std::vector<Frame> fs;
            ParseAdts(b, fs, 0);
            if (first && fs.empty()) { Fail(IDS_ERR_STREAM_FORMAT, "not ADTS"); return; }
            first = false;
            Enqueue(fs, 0);
            errors = 0;
        }
        Delay((int)(std::max(1.0, target / 2) * 1000));
        if (cancel) break;
        Bytes b;
        if (!Fetch(mediaUrl, b, fatal)) { if (!HandleError(errors, fatal, 0)) return; continue; }
        MediaPlaylist nm = ParsePlaylist(std::string(b.begin(), b.end()), mediaUrl);
        if (nm.targetDuration > 0) target = nm.targetDuration;
        for (size_t i = 0; i < nm.segs.size(); i++) {
            const Segment& sg = nm.segs[i];
            bool isSeen = (sg.seq >= 0 && lastSeq >= 0) ? sg.seq <= lastSeq : seen.count(sg.url) > 0;
            if (!isSeen) { queue.push_back(sg); if (sg.seq > lastSeq) lastSeq = sg.seq; }
        }
        errors = 0;
    }
}

void PlayerSession::TimefreeProducer()
{
    int errors = 0;
    bool firstOpen = true;
    while (!cancel) {
        int g = gen;
        int64_t seekAbs;
        EnterCriticalSection(&cs);
        seekAbs = program.start + baseOffset;
        LeaveCriticalSection(&cs);

        // seekAbs から番組終了まで取得する
        std::string mediaUrl;
        MediaPlaylist m;
        bool opened = false, fatal = false;
        for (size_t i = 0; i < baseUrls.size() && !cancel && !opened && g == gen; i++) {
            if (LoadPlaylist(TimefreeUrlFor(baseUrls[i], seekAbs), mediaUrl, m, fatal) && !m.segs.empty()) {
                opened = true;
                if (i > 0) { std::string b = baseUrls[i]; baseUrls.erase(baseUrls.begin() + i); baseUrls.insert(baseUrls.begin(), b); }
            } else if (fatal) break;
        }
        if (cancel) return;
        if (g != gen) continue;
        if (!opened) {
            if (firstOpen || fatal) { Fail(fatal ? IDS_ERR_TIMEFREE_DENIED : IDS_ERR_STREAM_OPEN, "timefree open failed"); return; }
            if (!HandleError(errors, false, g)) return;
            continue;
        }
        firstOpen = false;

        std::set<std::string> seen;
        double covered = 0;
        int noProgress = 0;
        while (!cancel && g == gen) {
            bool progressed = false;
            for (size_t i = 0; i < m.segs.size() && !cancel && g == gen; i++) {
                if (seen.count(m.segs[i].url)) continue;
                // 先読みの上限まで待つ
                while (!cancel && g == gen && sampleRate > 0 &&
                       QueuedFrames() > (size_t)kMaxReadAheadSecondsTimefree * sampleRate / 1024)
                    Sleep(200);
                if (cancel || g != gen) break;
                Bytes b;
                if (!Fetch(m.segs[i].url, b, fatal)) { if (!HandleError(errors, fatal, g)) return; i--; continue; }
                seen.insert(m.segs[i].url);
                std::vector<Frame> fs;
                ParseAdts(b, fs, g);
                if (fs.empty() && covered == 0 && sampleRate == 0) { Fail(IDS_ERR_STREAM_FORMAT, "not ADTS"); return; }
                Enqueue(fs, g);
                covered += m.segs[i].duration;
                progressed = true;
                errors = 0;
            }
            if (cancel || g != gen) break;
            int64_t coveredUntil = seekAbs + (int64_t)covered;
            if (coveredUntil >= program.end - 1) {
                InterlockedExchange(&endOfStream, 1);
                SetEvent(frameEvent);
                // シークされるまで待つ
                while (!cancel && g == gen) Sleep(200);
                break;
            }
            if (!progressed) noProgress++;
            if (m.endList || noProgress >= 3) {
                if (covered <= 0) { InterlockedExchange(&endOfStream, 1); SetEvent(frameEvent); while (!cancel && g == gen) Sleep(200); break; }
                // 続きを取得
                seekAbs = coveredUntil;
                std::string nu;
                MediaPlaylist nm;
                bool ok = false;
                for (size_t i = 0; i < baseUrls.size() && !ok; i++)
                    if (LoadPlaylist(TimefreeUrlFor(baseUrls[i], seekAbs), nu, nm, fatal) && !nm.segs.empty()) ok = true;
                if (!ok) { if (!HandleError(errors, fatal, g)) return; continue; }
                mediaUrl = nu; m = nm; seen.clear(); covered = 0; noProgress = 0;
                continue;
            }
            Delay((int)(std::max(1.0, m.targetDuration / 2) * 1000));
            Bytes b;
            if (!Fetch(mediaUrl, b, fatal)) { if (!HandleError(errors, fatal, g)) return; continue; }
            m = ParsePlaylist(std::string(b.begin(), b.end()), mediaUrl);
        }
        // シーク: 新しい位置から取り直す (gen が変わっている)
        while (!cancel && g == gen) Sleep(50);
    }
}

void PlayerSession::Output()
{
    NeAACDecHandle dec = NULL;
    std::vector<short> pcm;           // デコード済みで、まだ出力していない PCM
    WAVEHDR hdrs[kWaveBuffers];
    std::vector<std::vector<short> > bufs(kWaveBuffers);
    memset(hdrs, 0, sizeof(hdrs));
    HANDLE waveEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    int channels = 0;
    int curGen = gen;
    bool started = false;
    int64_t playedBase = 0;

    auto closeWave = [&]() {
        if (wave) {
            waveOutReset(wave);
            for (int i = 0; i < kWaveBuffers; i++)
                if (hdrs[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(wave, &hdrs[i], sizeof(WAVEHDR));
            waveOutClose(wave);
            wave = NULL;
        }
        memset(hdrs, 0, sizeof(hdrs));
    };

    while (!cancel && !failed) {
        // シーク: 出力を捨てて新しい位置から
        if (curGen != gen) {
            curGen = gen;
            if (wave) {
                waveOutReset(wave);
                for (int i = 0; i < kWaveBuffers; i++)
                    if (hdrs[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(wave, &hdrs[i], sizeof(WAVEHDR));
                memset(hdrs, 0, sizeof(hdrs));
                if (paused) waveOutPause(wave);
            }
            pcm.clear();
            started = false;
            playedBase = 0;
            if (dec) { NeAACDecClose(dec); dec = NULL; }
            SetState(paused ? PS_PAUSED : PS_BUFFERING);
        }

        // 再生開始前は一定量溜まるまで待つ
        if (!started) {
            size_t need = sampleRate > 0 ? (size_t)((int64_t)kPrebufferMs * sampleRate / 1000 / 1024) : 1;
            if (QueuedFrames() < std::max<size_t>(need, 1) && !endOfStream) {
                WaitForSingleObject(frameEvent, 200);
                continue;
            }
        }

        // 空いているバッファを探す
        int freeIdx = -1, busy = 0;
        for (int i = 0; i < kWaveBuffers; i++) {
            if (!(hdrs[i].dwFlags & WHDR_PREPARED) || (hdrs[i].dwFlags & WHDR_DONE)) { if (freeIdx < 0) freeIdx = i; }
            else busy++;
        }

        // バッファを埋めるのに必要な PCM をデコード
        size_t want = outRate > 0 && channels > 0 ? (size_t)outRate * channels * kWaveBufferMs / 1000 : 4096;
        while (pcm.size() < want && !cancel && curGen == gen) {
            Frame f;
            bool have = false;
            EnterCriticalSection(&cs);
            while (!frames.empty()) {
                Frame& fr = frames.front();
                if (fr.gen != gen) { frames.pop_front(); continue; }
                f.data.swap(fr.data); f.sampleRate = fr.sampleRate; f.samples = fr.samples; f.gen = fr.gen;
                frames.pop_front();
                have = true;
                break;
            }
            LeaveCriticalSection(&cs);
            if (!have) break;
            if (!dec) {
                dec = NeAACDecOpen();
                NeAACDecConfigurationPtr cfg = NeAACDecGetCurrentConfiguration(dec);
                cfg->outputFormat = FAAD_FMT_16BIT;
                cfg->downMatrix = 1;
                NeAACDecSetConfiguration(dec, cfg);
                unsigned long sr = 0;
                unsigned char ch = 0;
                if (NeAACDecInit(dec, &f.data[0], (unsigned long)f.data.size(), &sr, &ch) < 0) {
                    NeAACDecClose(dec); dec = NULL;
                    continue;
                }
            }
            NeAACDecFrameInfo info;
            void* out = NeAACDecDecode(dec, &info, &f.data[0], (unsigned long)f.data.size());
            if (info.error != 0 || !out || info.samples == 0) continue;
            if (!wave || (int)info.samplerate != outRate || info.channels != channels) {
                // 出力形式が決まった (または変わった) ら waveOut を開き直す
                closeWave();
                outRate = (int)info.samplerate;
                channels = info.channels > 2 ? 2 : info.channels;
                WAVEFORMATEX wf = { 0 };
                wf.wFormatTag = WAVE_FORMAT_PCM;
                wf.nChannels = (WORD)channels;
                wf.nSamplesPerSec = outRate;
                wf.wBitsPerSample = 16;
                wf.nBlockAlign = (WORD)(channels * 2);
                wf.nAvgBytesPerSec = outRate * wf.nBlockAlign;
                if (waveOutOpen(&wave, WAVE_MAPPER, &wf, (DWORD_PTR)waveEvent, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
                    wave = NULL;
                    if (dec) NeAACDecClose(dec);
                    CloseHandle(waveEvent);
                    Fail(IDS_ERR_AUDIO_DEVICE, "waveOutOpen failed");
                    return;
                }
                if (paused) waveOutPause(wave);
                want = (size_t)outRate * channels * kWaveBufferMs / 1000;
                freeIdx = 0;
                busy = 0;
            }
            short* s = (short*)out;
            if (info.channels > 2) {      // 念のため 2ch に
                for (unsigned long i = 0; i + info.channels <= info.samples; i += info.channels) { pcm.push_back(s[i]); pcm.push_back(s[i + 1]); }
            } else pcm.insert(pcm.end(), s, s + info.samples);
        }
        if (curGen != gen) continue;

        if (wave && freeIdx >= 0 && (pcm.size() >= want || (endOfStream && !pcm.empty()))) {
            WAVEHDR& h = hdrs[freeIdx];
            if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(wave, &h, sizeof(WAVEHDR));
            size_t n = std::min(pcm.size(), want);
            std::vector<short>& b = bufs[freeIdx];
            b.assign(pcm.begin(), pcm.begin() + n);
            pcm.erase(pcm.begin(), pcm.begin() + n);
            int vol = *volume;   // 0..100 (ソフトウェア音量。システムの音量は変えない)
            if (vol < 100) {
                int gain = vol * vol;   // 聴感に合わせた 2 乗カーブ (0..10000)
                for (size_t i = 0; i < b.size(); i++) b[i] = (short)((int)b[i] * gain / 10000);
            }
            memset(&h, 0, sizeof(h));
            h.lpData = (LPSTR)&b[0];
            h.dwBufferLength = (DWORD)(b.size() * sizeof(short));
            waveOutPrepareHeader(wave, &h, sizeof(WAVEHDR));
            waveOutWrite(wave, &h, sizeof(WAVEHDR));
            if (!started) { started = true; playedBase = 0; }
            if (!paused) SetState(PS_PLAYING);
            continue;
        }

        // 終端: すべて再生し終えたら終了を通知
        if (endOfStream && pcm.empty() && QueuedFrames() == 0) {
            bool allDone = true;
            for (int i = 0; i < kWaveBuffers; i++)
                if ((hdrs[i].dwFlags & WHDR_PREPARED) && !(hdrs[i].dwFlags & WHDR_DONE)) allDone = false;
            if (allDone) {
                PostMessageW(notify, WM_APP_PLAYER, PE_ENDED, 0);
                while (!cancel && curGen == gen) Sleep(100);
                continue;
            }
        }

        // データ不足: 再生中のバッファが無くなったらバッファリング表示
        if (busy == 0 && started && !paused && !endOfStream) SetState(PS_BUFFERING);
        HANDLE hs[2] = { frameEvent, waveEvent };
        WaitForMultipleObjects(2, hs, FALSE, 200);
    }
    (void)playedBase;
    closeWave();
    if (dec) NeAACDecClose(dec);
    CloseHandle(waveEvent);
}

static DWORD WINAPI ProducerThread(LPVOID p)
{
    PlayerSession* s = (PlayerSession*)p;
    s->baseUrls = Radiko::GetPlaylistBaseUrls(s->stationId, s->timefree);
    if (s->timefree) s->TimefreeProducer(); else s->LiveProducer();
    return 0;
}

static DWORD WINAPI OutputThread(LPVOID p)
{
    ((PlayerSession*)p)->Output();
    return 0;
}

// ---- Player ----

Player::Player(HWND notify) : notify_(notify), session_(NULL), volume_(80)
{
    InitializeCriticalSection(&cs_);
}

Player::~Player()
{
    Stop();
    DeleteCriticalSection(&cs_);
}

void Player::SetAuth(const AuthInfo& auth) { auth_ = auth; }

static PlayerSession* NewSession(HWND notify, const AuthInfo& auth, volatile LONG* vol)
{
    PlayerSession* s = new PlayerSession();
    s->notify = notify;
    s->auth = auth;
    s->volume = vol;
    s->lsid = HexRandom(16);
    return s;
}

static void StartSession(PlayerSession* s)
{
    s->threads[0] = CreateThread(NULL, 0, ProducerThread, s, 0, NULL);
    s->threads[1] = CreateThread(NULL, 0, OutputThread, s, 0, NULL);
    PostMessageW(s->notify, WM_APP_PLAYER, PE_STATE, 0);
}

void Player::PlayLive(const std::string& stationId)
{
    Stop();
    PlayerSession* s = NewSession(notify_, auth_, &volume_);
    s->stationId = stationId;
    EnterCriticalSection(&cs_);
    session_ = s;
    LeaveCriticalSection(&cs_);
    StartSession(s);
}

void Player::PlayTimefree(const std::string& stationId, const ProgramInfo& program, int64_t offsetSec)
{
    Stop();
    PlayerSession* s = NewSession(notify_, auth_, &volume_);
    s->stationId = stationId;
    s->timefree = true;
    s->program = program;
    int64_t dur = program.end - program.start;
    s->baseOffset = std::max<int64_t>(0, std::min<int64_t>(offsetSec, dur - 1));
    s->seekPositionBase = s->baseOffset;
    EnterCriticalSection(&cs_);
    session_ = s;
    LeaveCriticalSection(&cs_);
    StartSession(s);
}

void Player::Stop()
{
    EnterCriticalSection(&cs_);
    PlayerSession* s = session_;
    session_ = NULL;
    LeaveCriticalSection(&cs_);
    if (!s) return;
    InterlockedExchange(&s->cancel, 1);
    SetEvent(s->frameEvent);
    HANDLE hs[2];
    int n = 0;
    for (int i = 0; i < 2; i++) if (s->threads[i]) hs[n++] = s->threads[i];
    // 通信中のスレッドは最大 1 秒ごとに中止を確認する
    if (n > 0 && WaitForMultipleObjects(n, hs, TRUE, 8000) == WAIT_TIMEOUT) {
        DebugLog("player: threads did not stop in time");
        // 終わらないスレッドがセッションを参照するので解放しない (プロセス終了時に回収)
        for (int i = 0; i < n; i++) CloseHandle(hs[i]);
        PostMessageW(notify_, WM_APP_PLAYER, PE_STATE, 0);
        return;
    }
    for (int i = 0; i < n; i++) CloseHandle(hs[i]);
    delete s;
    PostMessageW(notify_, WM_APP_PLAYER, PE_STATE, 0);
}

void Player::Pause()
{
    EnterCriticalSection(&cs_);
    if (session_ && session_->timefree && !session_->paused) {
        InterlockedExchange(&session_->paused, 1);
        if (session_->wave) waveOutPause(session_->wave);
        session_->SetState(PS_PAUSED);
    }
    LeaveCriticalSection(&cs_);
}

void Player::Resume()
{
    EnterCriticalSection(&cs_);
    if (session_ && session_->paused) {
        InterlockedExchange(&session_->paused, 0);
        if (session_->wave) waveOutRestart(session_->wave);
        session_->SetState(PS_PLAYING);
        SetEvent(session_->frameEvent);
    }
    LeaveCriticalSection(&cs_);
}

void Player::Seek(int64_t offsetSec)
{
    EnterCriticalSection(&cs_);
    PlayerSession* s = session_;
    if (s && s->timefree) {
        int64_t dur = s->program.end - s->program.start;
        EnterCriticalSection(&s->cs);
        s->baseOffset = std::max<int64_t>(0, std::min<int64_t>(offsetSec, dur - 1));
        s->frames.clear();
        InterlockedExchange(&s->endOfStream, 0);
        InterlockedIncrement(&s->gen);
        s->seekPositionBase = s->baseOffset;
        LeaveCriticalSection(&s->cs);
        SetEvent(s->frameEvent);
    }
    LeaveCriticalSection(&cs_);
}

void Player::SetVolume(int v) { InterlockedExchange(&volume_, std::max(0, std::min(100, v))); }

PlayerState Player::State() const
{
    EnterCriticalSection(&cs_);
    PlayerState st = session_ ? (session_->failed ? PS_STOPPED : (PlayerState)session_->state) : PS_STOPPED;
    LeaveCriticalSection(&cs_);
    return st;
}

bool Player::IsTimefree() const
{
    EnterCriticalSection(&cs_);
    bool t = session_ && session_->timefree;
    LeaveCriticalSection(&cs_);
    return t;
}

int64_t Player::Position() const
{
    EnterCriticalSection(&cs_);
    int64_t pos = 0;
    PlayerSession* s = session_;
    if (s && s->timefree) {
        pos = s->seekPositionBase;
        if (s->wave && s->outRate > 0) {
            MMTIME t;
            t.wType = TIME_SAMPLES;
            if (waveOutGetPosition(s->wave, &t, sizeof(t)) == MMSYSERR_NOERROR && t.wType == TIME_SAMPLES)
                pos += (int64_t)t.u.sample / s->outRate;
        }
    }
    LeaveCriticalSection(&cs_);
    return pos;
}

int64_t Player::Duration() const
{
    EnterCriticalSection(&cs_);
    int64_t d = session_ && session_->timefree ? session_->program.end - session_->program.start : 0;
    LeaveCriticalSection(&cs_);
    return d;
}

std::string Player::StationId() const
{
    EnterCriticalSection(&cs_);
    std::string id = session_ ? session_->stationId : std::string();
    LeaveCriticalSection(&cs_);
    return id;
}

std::wstring Player::LastError() const
{
    EnterCriticalSection(&cs_);
    std::wstring e;
    if (session_) { EnterCriticalSection(&session_->cs); e = session_->error; LeaveCriticalSection(&session_->cs); }
    LeaveCriticalSection(&cs_);
    return e;
}
