#include "common.h"
#include <wincrypt.h>
#include <cstdarg>
#include <cstdio>
#include <cctype>
#include <ctime>

std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& w)
{
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

std::wstring LoadStr(UINT id)
{
    const wchar_t* p = NULL;
    int n = LoadStringW(GetModuleHandleW(NULL), id, (LPWSTR)&p, 0);
    if (n <= 0 || !p) return std::wstring();
    return std::wstring(p, n);
}

std::wstring FormatStr(UINT id, ...)
{
    std::wstring fmt = LoadStr(id);
    wchar_t buf[2048];
    va_list ap;
    va_start(ap, id);
    _vsnwprintf(buf, 2047, fmt.c_str(), ap);
    va_end(ap);
    buf[2047] = 0;
    return buf;
}

std::string Trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

std::wstring TrimW(const std::wstring& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] <= L' ' || s[a] == 0x3000)) a++;
    while (b > a && (s[b - 1] <= L' ' || s[b - 1] == 0x3000)) b--;
    return s.substr(a, b - a);
}

bool StartsWith(const std::string& s, const char* prefix)
{
    size_t n = strlen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

std::string ToLower(const std::string& s)
{
    std::string r = s;
    for (size_t i = 0; i < r.size(); i++) r[i] = (char)tolower((unsigned char)r[i]);
    return r;
}

std::string HexRandom(int bytes)
{
    std::vector<unsigned char> buf(bytes);
    HCRYPTPROV prov = 0;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(prov, bytes, &buf[0]);
        CryptReleaseContext(prov, 0);
    } else {
        for (int i = 0; i < bytes; i++) buf[i] = (unsigned char)(GetTickCount() * 31 + i * 17);
    }
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < bytes; i++) { s += hex[buf[i] >> 4]; s += hex[buf[i] & 15]; }
    return s;
}

// ---- 時刻 ----

static int64_t DaysFromCivil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static void CivilFromDays(int64_t z, int& y, unsigned& m, unsigned& d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = (int)(yoe + era * 400) + (m <= 2);
}

int64_t NowUtc()
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (int64_t)(u.QuadPart / 10000000ULL) - 11644473600LL;
}

static const int64_t kJst = 9 * 3600;

int64_t ParseJst(const std::string& s0)
{
    std::string s = Trim(s0);
    if (s.size() < 12) return 0;
    for (size_t i = 0; i < s.size(); i++) if (!isdigit((unsigned char)s[i])) return 0;
    int y = atoi(s.substr(0, 4).c_str());
    int mo = atoi(s.substr(4, 2).c_str());
    int d = atoi(s.substr(6, 2).c_str());
    int h = atoi(s.substr(8, 2).c_str());
    int mi = atoi(s.substr(10, 2).c_str());
    int se = s.size() >= 14 ? atoi(s.substr(12, 2).c_str()) : 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
    int64_t days = DaysFromCivil(y, mo, d);
    return days * 86400 + h * 3600 + mi * 60 + se - kJst;
}

std::string FormatJst(int64_t utc)
{
    int64_t t = utc + kJst;
    int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    int64_t sec = t - days * 86400;
    int y; unsigned m, d;
    CivilFromDays(days, y, m, d);
    char buf[32];
    sprintf(buf, "%04d%02u%02u%02d%02d%02d", y, m, d, (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
    return buf;
}

std::string BroadcastDateOf(int64_t utc)
{
    return FormatJst(utc - 5 * 3600).substr(0, 8);
}

static bool ToLocalSystemTime(int64_t utc, SYSTEMTIME& local)
{
    ULARGE_INTEGER u;
    u.QuadPart = (ULONGLONG)(utc + 11644473600LL) * 10000000ULL;
    FILETIME ft;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    SYSTEMTIME st;
    if (!FileTimeToSystemTime(&ft, &st)) return false;
    return SystemTimeToTzSpecificLocalTime(NULL, &st, &local) != 0;
}

std::wstring LocalTimeText(int64_t utc)
{
    SYSTEMTIME st;
    if (!ToLocalSystemTime(utc, st)) return L"";
    wchar_t buf[64];
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, NULL, buf, 64);
    return buf;
}

std::wstring LocalDateText(int64_t utc, bool withDay)
{
    SYSTEMTIME st;
    if (!ToLocalSystemTime(utc, st)) return L"";
    wchar_t buf[64], day[32];
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, NULL, buf, 64);
    std::wstring s = buf;
    if (withDay) {
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"ddd", day, 32);
        s += L" (";
        s += day;
        s += L")";
    }
    return s;
}

std::wstring TimeRangeText(int64_t start, int64_t end)
{
    return LocalTimeText(start) + L" - " + LocalTimeText(end);
}

std::wstring DurationText(int64_t sec)
{
    if (sec < 0) sec = 0;
    wchar_t buf[32];
    if (sec >= 3600)
        swprintf(buf, 32, L"%d:%02d:%02d", (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
    else
        swprintf(buf, 32, L"%d:%02d", (int)(sec / 60), (int)(sec % 60));
    return buf;
}

std::wstring ExeDir()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    std::wstring s = path;
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"." : s.substr(0, p);
}

void DebugLog(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, 1023, fmt, ap);
    va_end(ap);
    buf[1023] = 0;
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
    if (getenv("RADIKOXP_LOG")) {
        FILE* f = fopen(getenv("RADIKOXP_LOG"), "a");
        if (f) { fprintf(f, "%s\n", buf); fclose(f); }
    }
}
