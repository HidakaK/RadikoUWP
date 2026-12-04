// radiko の API (UWP 版 RadikoAuthService / RadikoStationService の移植)
#pragma once
#include "common.h"

struct ProgramInfo {
    std::wstring title, performer, description;
    std::string imageUrl;
    int64_t start = 0, end = 0;        // UTC 秒
    bool Valid() const { return end > start; }
    std::wstring Summary() const;      // 概要を 1 行に詰めたもの
};

enum TimefreeAvailability {
    TF_AVAILABLE, TF_NOT_YET, TF_ON_AIR, TF_EXPIRED, TF_NOT_ALLOWED
};

struct TimefreeProgram {
    std::string stationId;
    std::string date;                   // 放送日 yyyyMMdd
    ProgramInfo info;
    TimefreeAvailability availability = TF_AVAILABLE;
};

struct Station {
    std::string id;
    std::wstring name;
    std::string logoUrl;
    ProgramInfo now;                    // 放送中の番組 (無ければ Valid() が false)
};

struct AuthInfo {
    std::string token, areaId;
    std::wstring areaName;
    bool Ok() const { return !token.empty() && !areaId.empty(); }
};

namespace Radiko {
    // 失敗時は false。err に利用者向けでない詳細 (ログ用) を入れる
    bool Authenticate(AuthInfo& out, std::string& err, volatile LONG* cancel = nullptr);
    bool GetStations(const std::string& areaId, std::vector<Station>& out, std::string& err);
    bool GetNowPrograms(const std::string& areaId, std::map<std::string, ProgramInfo>& out, std::string& err);
    // 週間番組表 (キー: 放送日)
    bool GetWeeklyPrograms(const std::string& stationId, std::map<std::string, std::vector<TimefreeProgram> >& out, std::string& err);
    // 配信 URL の元 (playlist_create_url) の候補。timefree: タイムフリー用
    std::vector<std::string> GetPlaylistBaseUrls(const std::string& stationId, bool timefree);
    std::string LiveUrl(const std::string& base, const std::string& stationId, const std::string& lsid);
    std::string TimefreeUrl(const std::string& base, const std::string& stationId,
                            int64_t ft, int64_t to, int64_t seek, const std::string& lsid);
    std::vector<std::string> StreamHeaders(const AuthInfo& auth);
    bool Get(const std::string& url, Bytes& body, int& status, std::string& err, volatile LONG* cancel = nullptr,
             const std::vector<std::string>& headers = std::vector<std::string>());
    std::wstring HtmlToText(const std::string& html);
    std::vector<std::string> TimefreeDays();   // 今日から 7 日前までの放送日 (新しい順)
}
