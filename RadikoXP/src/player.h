// 再生エンジン: HLS (ID3 + AAC/ADTS) を取得し、FAAD2 でデコードして waveOut で再生する
#pragma once
#include "common.h"
#include "radiko.h"

enum PlayerState { PS_STOPPED, PS_CONNECTING, PS_BUFFERING, PS_PLAYING, PS_PAUSED };
enum PlayerEvent { PE_STATE = 1, PE_FAILED = 2, PE_ENDED = 3 };   // WM_APP_PLAYER の WPARAM

struct PlayerSession;

class Player {
public:
    explicit Player(HWND notify);
    ~Player();

    void SetAuth(const AuthInfo& auth);
    void PlayLive(const std::string& stationId);
    void PlayTimefree(const std::string& stationId, const ProgramInfo& program, int64_t offsetSec);
    void Stop();
    void Pause();
    void Resume();
    void Seek(int64_t offsetSec);
    void SetVolume(int volume0to100);

    PlayerState State() const;
    bool IsActive() const { return State() != PS_STOPPED; }
    bool IsTimefree() const;
    int64_t Position() const;          // タイムフリー: 番組先頭からの秒数
    int64_t Duration() const;          // タイムフリー: 番組の長さ (秒)
    std::string StationId() const;
    std::wstring LastError() const;    // PE_FAILED の理由 (利用者向けの文)

private:
    HWND notify_;
    AuthInfo auth_;
    PlayerSession* session_;
    mutable CRITICAL_SECTION cs_;
    volatile LONG volume_;
};
