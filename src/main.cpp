// Odliczanie do Nowego Roku -> NDI.  Win32 + GDI+, jeden plik exe.
#define UNICODE
#define _UNICODE
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <atomic>
namespace Gdiplus { using std::min; using std::max; }
#include <psapi.h>
#include <gdiplus.h>
#include "ndi/Processing.NDI.Lib.h"
using namespace Gdiplus;
using std::wstring;

static std::atomic<bool> g_en{false};                       // jezyk: false = polski, true = English
static const wchar_t* TR(const wchar_t* pl, const wchar_t* en) { return g_en ? en : pl; }
static const wchar_t *TITLE_PL = L"DO NOWEGO ROKU", *TITLE_EN = L"NEW YEAR COUNTDOWN", *WISH_PL = L"SZCZĘŚLIWEGO NOWEGO ROKU!", *WISH_EN = L"HAPPY NEW YEAR!";
static const wchar_t *APP_VER = L"2.5", *NDI_URL = L"https://ndi.video/";
static const wchar_t* COFFEE_URL = L"https://buycoffee.to/programiki";
// ---------------------------------------------------------------- ustawienia
struct Config {
    wstring name = L"Odliczanie", font = L"", font2 = L"", title, wish;
    int w = 1920, h = 1080, fps = 50, titleSize = 100, year = 0;   // year: 0 = najblizszy Nowy Rok; titleSize: % domyslnej wielkosci napisu
    COLORREF digits = RGB(255,255,255), accent = RGB(255,200,70), bg = RGB(0,0,0);
    bool transparent = true, confetti = true;
    double offset = 0;
    bool logoOn = false; int logoSize = 20, logoPos = 2, logoRev = 0; double lx = 0.5, ly = 0.5; wstring logoName;
    wstring ntp, tz; bool tzOwn = false; DYNAMIC_TIME_ZONE_INFORMATION tzi = {};      // ntp pusty = kilka serwerow; tz pusta = strefa z Windows   // rozmiar: % wysokosci obrazu; pozycja 0-8 siatka 3x3, 9 wlasna (srodek lx, ly)
};
static Config g_cfg;                  // chronione g_cs
static CRITICAL_SECTION g_cs;
static std::atomic<int> g_cfgVer{1}, g_conns{0}, g_state{0}; // stan: 0 start, 1 nadaje, 2 blad
static std::atomic<bool> g_quit{false};
static std::atomic<long long> g_testStart{0};   // QPC, 0 = brak testu
static std::atomic<int> g_realLeft{1000000};
static std::atomic<int> g_fps10{0};
static wstring g_dir, g_ini;
static bool g_dark = true, g_themeSet = false;       // motyw: dopoki nie wybrany recznie - jak w Windows
static HWND g_wnd;
static std::atomic<int> g_logoVer{1};                 // sama zmiana logo: bez przebudowy calego obrazu
static float g_logoRc[4] = { 0, 0, 0, 0 };              // polozenie logo 0..1 (x, y, szer., wys.), chronione g_cs
static const int PW = 640, PH = 360;
static HBITMAP g_prev; static void* g_prevBits; static HDC g_prevDC;
static const double TEST_LEAD = 15, TEST_TAIL = 20;

static wstring exeDir() { wchar_t b[MAX_PATH * 2]; GetModuleFileNameW(0, b, MAX_PATH * 2); wstring p = b; return p.substr(0, p.find_last_of(L'\\')); }
// ---- dziennik: po naglym zamknieciu wiadomo, czy to blad programu, czy zamknal go ktos z zewnatrz
static wstring g_mark;
static void writeText(const wstring& path, const wstring& t, bool append) {
    HANDLE f = CreateFileW(path.c_str(), append ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, 0, append ? OPEN_ALWAYS : CREATE_ALWAYS, 0, 0); if (f == INVALID_HANDLE_VALUE) return;
    char b[4096]; int n = WideCharToMultiByte(CP_UTF8, 0, t.c_str(), (int)t.size(), b, sizeof b, 0, 0); DWORD w; WriteFile(f, b, n, &w, 0); CloseHandle(f); }
static wstring stamp() { SYSTEMTIME t; GetLocalTime(&t); wchar_t b[64]; swprintf(b, 64, L"%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return b; }
static LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    static LONG once = 0; if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = 0; wchar_t n[MAX_PATH] = L"?", b[600]; void* a = e->ExceptionRecord->ExceptionAddress; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)a, &m); if (m) GetModuleFileNameW(m, n, MAX_PATH);
    const wchar_t* s = wcsrchr(n, L'\\'); swprintf(b, 600, L"BLAD PROGRAMU %ls: kod %08lX w %ls+%llX, watek %lu\r\n", stamp().c_str(), e->ExceptionRecord->ExceptionCode, s ? s + 1 : n, (unsigned long long)((char*)a - (char*)m), GetCurrentThreadId());
    writeText(g_mark, b, true); return EXCEPTION_CONTINUE_SEARCH; }
static void journalStart() {
    g_mark = g_dir + L"\\praca.tmp"; HANDLE f = CreateFileW(g_mark.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f != INVALID_HANDLE_VALUE) { char b[2048]; DWORD n = 0; ReadFile(f, b, sizeof b, &n, 0); CloseHandle(f); wchar_t w[2048]; int k = MultiByteToWideChar(CP_UTF8, 0, b, n, w, 2047); w[k] = 0; wstring t = w;
        bool own = t.find(L"BLAD PROGRAMU") != wstring::npos;
        wstring out = L"--- " + stamp() + L"  Poprzednio program zamknal sie nagle: " + (own ? L"wlasny blad" : L"bez zapisanego bledu, prawdopodobnie zatrzymany z zewnatrz (np. antywirus, Menedzer zadan, zanik zasilania)") + L"\r\n" + t + L"\r\n";
        wstring p = exeDir() + L"\\dziennik awarii.txt"; writeText(p, out, true); if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) writeText(g_dir + L"\\dziennik awarii.txt", out, true); }
    SetUnhandledExceptionFilter(onCrash); }
static void journalBeat(bool force) {                    // co minute: ostatni znany stan
    static double last = -1e9; static wstring start = stamp(); LARGE_INTEGER q, fr; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&fr); double t = (double)q.QuadPart / fr.QuadPart; if (!force && t - last < 60) return; last = t;
    PROCESS_MEMORY_COUNTERS m = { sizeof m }; GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m); wchar_t b[400];
    swprintf(b, 400, L"wersja %ls, start %ls, ostatni znak zycia %ls, odbiorniki %d, klatki %d, pamiec %llu MB, uchwyty GDI %lu, USER %lu\r\n", APP_VER, start.c_str(), stamp().c_str(), g_conns.load(), g_fps10 / 10, (unsigned long long)(m.PagefileUsage >> 20), GetGuiResources(GetCurrentProcess(), 0), GetGuiResources(GetCurrentProcess(), 1));
    writeText(g_mark, b, false); }
static double qpc() { static LARGE_INTEGER f = []{LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x;}();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / f.QuadPart; }

static bool findTz(const wstring& key, DYNAMIC_TIME_ZONE_INFORMATION& t) { for (DWORD i = 0; EnumDynamicTimeZoneInformation(i, &t) == ERROR_SUCCESS; i++) if (key == t.TimeZoneKeyName) return true; return false; }
static const TIME_ZONE_INFORMATION* zoneRules(const Config& c, int year) {      // zasady czasu letniego dla danego roku; nullptr = strefa z Windows
    if (!c.tzOwn) return nullptr;
    static thread_local TIME_ZONE_INFORMATION t[2]; static thread_local int y[2] = { 0, 0 }; static thread_local wstring k[2]; int i = year & 1;
    if (y[i] != year || k[i] != c.tz) { DYNAMIC_TIME_ZONE_INFORMATION d = c.tzi; if (!GetTimeZoneInformationForYear((USHORT)year, &d, &t[i])) memcpy(&t[i], &c.tzi, sizeof t[i]); y[i] = year; k[i] = c.tz; }
    return &t[i]; }
static void toLocal(const Config& c, ULONGLONG ft, SYSTEMTIME& l) { FILETIME f = { (DWORD)ft, (DWORD)(ft >> 32) }; SYSTEMTIME u; FileTimeToSystemTime(&f, &u); SystemTimeToTzSpecificLocalTime(zoneRules(c, u.wYear), &u, &l); }
static wstring g_ownNtp;                              // chronione g_netCs
static wstring iniGet(const wchar_t* k, const wstring& d) {
    wchar_t b[1024]; GetPrivateProfileStringW(L"ustawienia", k, d.c_str(), b, 1024, g_ini.c_str()); return b; }
static void iniPut(const wchar_t* k, const wstring& v) { WritePrivateProfileStringW(L"ustawienia", k, (L"\"" + v + L"\"").c_str(), g_ini.c_str()); }
static bool parseRes(const wstring& s, int& w, int& h) {
    int a, b; wchar_t x;
    if (swscanf(s.c_str(), L"%d %c %d", &a, &x, &b) != 3) return false;
    if (a < 64 || b < 64 || a > 7680 || b > 7680) return false;
    w = (a + 1) & ~1; h = (b + 1) & ~1; return true; }
static void loadCfg() {
    Config& c = g_cfg; bool fresh = GetFileAttributesW(g_ini.c_str()) == INVALID_FILE_ATTRIBUTES;
    g_en = iniGet(L"jezyk", fresh && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_POLISH ? L"en" : L"pl") == L"en";
    if (fresh) c.name = TR(L"Odliczanie", L"Countdown");
    c.title = TR(TITLE_PL, TITLE_EN); c.wish = TR(WISH_PL, WISH_EN);
    c.name = iniGet(L"nazwa", c.name); c.font = iniGet(L"czcionka", c.font); c.font2 = iniGet(L"czcionka_napisow", c.font);
    c.title = iniGet(L"napis", c.title); c.wish = iniGet(L"zyczenia", c.wish);
    parseRes(iniGet(L"rozdzielczosc", L"1920x1080"), c.w, c.h);
    int f = _wtoi(iniGet(L"fps", L"50").c_str()); if (f >= 1 && f <= 120) c.fps = f;
    c.year = _wtoi(iniGet(L"rok", L"0").c_str());
    int ts = _wtoi(iniGet(L"napis_wielkosc_v2", L"0").c_str());
    if (!ts) { int o = _wtoi(iniGet(L"napis_wielkosc", L"100").c_str()); ts = o == 100 ? 100 : (int)lround(o / 1.7); }   // do wersji 1.4 skala byla 1,7x mniejsza
    c.titleSize = std::max(20, std::min(300, ts));
    c.digits = wcstoul(iniGet(L"kolor_cyfr", std::to_wstring(c.digits)).c_str(), 0, 10);
    c.accent = wcstoul(iniGet(L"kolor_napisow", std::to_wstring(c.accent)).c_str(), 0, 10);
    c.bg = wcstoul(iniGet(L"kolor_tla", std::to_wstring(c.bg)).c_str(), 0, 10);
    c.transparent = iniGet(L"przezroczyste", L"1") == L"1"; c.confetti = iniGet(L"konfetti", L"1") == L"1";
    c.ntp = g_ownNtp = iniGet(L"serwer_czasu", L""); c.tz = iniGet(L"strefa", L""); c.tzOwn = !c.tz.empty() && findTz(c.tz, c.tzi); if (!c.tzOwn) c.tz = L"";
    c.logoOn = iniGet(L"logo_wlaczone", L"0") == L"1"; c.logoName = iniGet(L"logo_nazwa", L""); c.logoSize = std::max(3, std::min(100, _wtoi(iniGet(L"logo_rozmiar", L"20").c_str())));
    c.logoPos = std::max(0, std::min(9, _wtoi(iniGet(L"logo_pozycja", L"2").c_str()))); c.lx = std::max(0.0, std::min(1.0, wcstod(iniGet(L"logo_x", L"0.5").c_str(), 0))); c.ly = std::max(0.0, std::min(1.0, wcstod(iniGet(L"logo_y", L"0.5").c_str(), 0)));
    if (GetFileAttributesW((g_dir + L"\\logo.png").c_str()) == INVALID_FILE_ATTRIBUTES) { c.logoName = L""; c.logoOn = false; }
    { wstring m = iniGet(L"motyw", L""); g_themeSet = !m.empty(); DWORD v = 1, n = sizeof v;
      if (!g_themeSet) RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, 0, &v, &n);
      g_dark = g_themeSet ? m == L"ciemny" : v == 0; }
    c.offset = wcstod(iniGet(L"korekta", L"0").c_str(), 0);
}
static void saveCfg(const Config& c) {
    if (GetFileAttributesW(g_ini.c_str()) == INVALID_FILE_ATTRIBUTES) { // BOM => plik UTF-16, polskie znaki
        HANDLE h = CreateFileW(g_ini.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
        if (h != INVALID_HANDLE_VALUE) { DWORD n; WriteFile(h, "\xFF\xFE", 2, &n, 0); CloseHandle(h); } }
    iniPut(L"serwer_czasu", c.ntp); iniPut(L"strefa", c.tz);
    iniPut(L"logo_wlaczone", c.logoOn ? L"1" : L"0"); iniPut(L"logo_nazwa", c.logoName); iniPut(L"logo_rozmiar", std::to_wstring(c.logoSize)); iniPut(L"logo_pozycja", std::to_wstring(c.logoPos));
    iniPut(L"logo_x", std::to_wstring(c.lx)); iniPut(L"logo_y", std::to_wstring(c.ly));
    if (g_themeSet) iniPut(L"motyw", g_dark ? L"ciemny" : L"jasny");
    iniPut(L"jezyk", g_en ? L"en" : L"pl"); iniPut(L"nazwa", c.name); iniPut(L"czcionka", c.font); iniPut(L"czcionka_napisow", c.font2); iniPut(L"napis", c.title); iniPut(L"zyczenia", c.wish); iniPut(L"rok", std::to_wstring(c.year)); iniPut(L"napis_wielkosc_v2", std::to_wstring(c.titleSize));
    iniPut(L"rozdzielczosc", std::to_wstring(c.w) + L"x" + std::to_wstring(c.h)); iniPut(L"fps", std::to_wstring(c.fps));
    iniPut(L"kolor_cyfr", std::to_wstring(c.digits)); iniPut(L"kolor_napisow", std::to_wstring(c.accent)); iniPut(L"kolor_tla", std::to_wstring(c.bg));
    iniPut(L"przezroczyste", c.transparent ? L"1" : L"0"); iniPut(L"konfetti", c.confetti ? L"1" : L"0");
    iniPut(L"korekta", std::to_wstring(c.offset));
}

// ---------------------------------------------------------------- czas
struct Clock { double left; int year; };   // left<=0: minelo tyle sekund od polnocy
static ULONGLONG localToFt(const Config& c, int y, int mo, int d) {
    SYSTEMTIME l = {}, u; l.wYear = y; l.wMonth = mo; l.wDay = d;
    TzSpecificLocalTimeToSystemTime(zoneRules(c, y), &l, &u);
    FILETIME f; SystemTimeToFileTime(&u, &f); return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
// Czas z internetu: NTP, a gdy siec blokuje UDP 123 - naglowek Date z HTTPS.
// Zapamietujemy "czas UTC w chwili q" i dalej liczymy licznikiem QPC, wiec zmiana zegara Windows niczego nie psuje.
struct NetTime { ULONGLONG ft = 0; double q = 0; int src = 0; char host[96] = ""; };      // src: 0 brak, 1 NTP, 2 HTTPS
static NetTime g_net; static CRITICAL_SECTION g_netCs; static std::atomic<int> g_netSrc{0}, g_netTried{0}, g_sysDiffMs{0};
static std::atomic<double> g_lastSync{0}, g_nextTry{0}; static std::atomic<ULONGLONG> g_lastSyncFt{0};
static char g_host[96] = ""; static std::atomic<bool> g_ownBad{false};      // g_host: skad pochodzi ostatni czas, chronione g_netCs
static std::atomic<bool> g_syncing{true}, g_syncFail{false}, g_force{false};
static ULONGLONG sysFt() { FILETIME f; GetSystemTimePreciseAsFileTime(&f); return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static ULONGLONG nowFt() {
    EnterCriticalSection(&g_netCs); NetTime n = g_net; LeaveCriticalSection(&g_netCs);
    return n.src ? n.ft + (LONGLONG)((qpc() - n.q) * 1e7) : sysFt(); }
static bool ntp(const char* host, ULONGLONG& ft, double& q) {
    addrinfo h = {}, *a = nullptr; h.ai_family = AF_INET; h.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, "123", &h, &a)) return false;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0); bool ok = false;
    if (s != INVALID_SOCKET && !connect(s, a->ai_addr, (int)a->ai_addrlen)) {
        DWORD to = 1500; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof to);
        BYTE o[48] = { 0x23 }, b[128]; LARGE_INTEGER c; QueryPerformanceCounter(&c); memcpy(o + 40, &c.QuadPart, 8);
        double q0 = qpc(); send(s, (char*)o, 48, 0); int n = recv(s, (char*)b, sizeof b, 0); double q3 = qpc();
        auto ts = [&](int i) { ULONGLONG sec = 0, fr = 0; for (int k = 0; k < 4; k++) { sec = sec << 8 | b[i + k]; fr = fr << 8 | b[i + 4 + k]; }
            if (sec < 0x80000000ULL) sec += 1ULL << 32; return (sec + 9435484800ULL) * 10000000ULL + (fr * 10000000ULL >> 32); };
        if (n >= 48 && (b[0] & 7) == 4 && (b[0] >> 6) != 3 && b[1] >= 1 && b[1] <= 15 && !memcmp(b + 24, o + 40, 8)) {
            ULONGLONG t1 = ts(32), t2 = ts(40); ft = t1 + (LONGLONG)(t2 - t1) / 2; q = (q0 + q3) / 2; ok = true; } }
    if (s != INVALID_SOCKET) closesocket(s);
    freeaddrinfo(a); return ok; }
static bool httpsTime(const wchar_t* host, ULONGLONG& ft, double& q) {
    bool ok = false; HINTERNET S = WinHttpOpen(L"OdliczanieNDI/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0); if (!S) return false;
    WinHttpSetTimeouts(S, 4000, 4000, 4000, 4000); HINTERNET C = WinHttpConnect(S, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET R = C ? WinHttpOpenRequest(C, L"HEAD", L"/", 0, 0, 0, WINHTTP_FLAG_SECURE) : 0;
    if (R && WinHttpSendRequest(R, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(R, 0)) {
        // drugie zapytanie na otwartym polaczeniu = maly rozrzut
        HINTERNET R2 = WinHttpOpenRequest(C, L"HEAD", L"/", 0, 0, 0, WINHTTP_FLAG_SECURE); double q0 = qpc(); SYSTEMTIME t; DWORD n = sizeof t; FILETIME f;
        if (R2 && WinHttpSendRequest(R2, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(R2, 0)
            && WinHttpQueryHeaders(R2, WINHTTP_QUERY_DATE | WINHTTP_QUERY_FLAG_SYSTEMTIME, 0, &t, &n, 0) && SystemTimeToFileTime(&t, &f)) {
            q = (q0 + qpc()) / 2; ft = (((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime) + 5000000; ok = true; }  // Date ma dokladnosc 1 s: srodek
        if (R2) WinHttpCloseHandle(R2); }
    if (R) WinHttpCloseHandle(R); if (C) WinHttpCloseHandle(C); WinHttpCloseHandle(S); return ok; }
static DWORD WINAPI timeThread(void*) {
    WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
    while (!g_quit) {
        // tuz przy polnocy nie ruszamy juz zsynchronizowanego zegara
        if (!(g_netSrc && abs(g_realLeft.load()) < 60)) {
            g_syncing = true;
            std::vector<NetTime> v; NetTime n; std::string own; EnterCriticalSection(&g_netCs); for (wchar_t c : g_ownNtp) own += (char)c; LeaveCriticalSection(&g_netCs);
            auto add = [&](const char* h) { if (ntp(h, n.ft, n.q)) { strncpy(n.host, h, sizeof n.host - 1); v.push_back(n); return true; } return false; }; bool ownBad = false;
            if (!own.empty()) ownBad = !add(own.c_str());     // serwer wybrany przez uzytkownika; gdy milczy - pozostale
            if (v.empty()) for (const char* h : { "tempus1.gum.gov.pl", "tempus2.gum.gov.pl", "0.pl.pool.ntp.org", "time.cloudflare.com", "time.windows.com" }) { if (g_quit) break; add(h); }
            for (auto& e : v) e.src = 1;
            if (v.empty() && !g_quit && g_netSrc != 1) for (const wchar_t* h : { L"www.google.com", L"www.cloudflare.com", L"www.microsoft.com" }) if (!g_quit && httpsTime(h, n.ft, n.q)) { n.src = 2; n.host[0] = 0; for (int i = 0; h[i]; i++) { n.host[i] = (char)h[i]; n.host[i + 1] = 0; } v.push_back(n); break; }
            if (!v.empty()) {                                              // mediana: jeden zly serwer nie przeszkadza
                std::sort(v.begin(), v.end(), [](const NetTime& a, const NetTime& b) { return a.ft - a.q * 1e7 < b.ft - b.q * 1e7; });
                NetTime m = v[v.size() / 2]; double q = qpc(); LONGLONG cur = (LONGLONG)nowFt(), fresh = (LONGLONG)(m.ft + (LONGLONG)((q - m.q) * 1e7));
                bool apply = !g_netSrc || m.src < g_netSrc || llabs(fresh - cur) > (m.src == 2 ? 10000000 : 50000);
                if (apply) { EnterCriticalSection(&g_netCs); g_net = m; LeaveCriticalSection(&g_netCs); g_netSrc = m.src; }
                EnterCriticalSection(&g_netCs); strcpy(g_host, m.host); LeaveCriticalSection(&g_netCs); g_ownBad = ownBad;
                g_lastSync = qpc(); g_sysDiffMs = (int)std::max(-2e9, std::min(2e9, ((LONGLONG)sysFt() - (LONGLONG)nowFt()) / 1e4)); g_lastSyncFt = nowFt(); }
            g_syncFail = v.empty(); g_netTried = 1; g_syncing = false; }
        double e = qpc() + (!g_netSrc || g_syncFail ? 15 : g_netSrc == 1 ? 300 : 60); g_nextTry = e;
        while (!g_quit && !g_force && qpc() < e) Sleep(100);
        g_force = false;
    }
    WSACleanup(); return 0; }
static std::atomic<int> g_minYear{0};             // najwczesniejszy rok, do ktorego mozna odliczac
static Clock realClock(const Config& c) {
    double offset = c.offset; int want = c.year;
    ULONGLONG now = nowFt() + (LONGLONG)(offset * 1e7);
    SYSTEMTIME l; toLocal(c, now, l);
    bool ny = l.wMonth == 1 && l.wDay == 1;        // przez caly 1 stycznia pokazujemy zyczenia
    int year = ny ? l.wYear : l.wYear + 1; g_minYear = year;
    if (want > year) year = std::min(want, l.wYear + 60);   // rok z przeszlosci jest ignorowany -> najblizszy
    return { ((double)(LONGLONG)(localToFt(c, year, 1, 1) - now)) / 1e7, year };
}

// ---------------------------------------------------------------- grafika
static Color col(COLORREF c, int a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }
static wstring pickFont(const wstring& want) {
    for (const wchar_t* n : { want.c_str(), L"Segoe UI Black", L"Segoe UI", L"Arial", L"Liberation Sans" })
        if (*n && FontFamily(n).IsAvailable()) return n;
    return L"";
}
struct Typo {
    FontFamily *fam = nullptr, *tfam = nullptr; int style = FontStyleBold, tstyle = FontStyleBold; /* fam: cyfry, tfam: napisy */ float dw = 60, dtop = 0, dh = 100; float em = 100;
    static void load(FontFamily*& f, int& st, const wstring& n) {
        delete f; f = n.empty() ? FontFamily::GenericSansSerif()->Clone() : new FontFamily(n.c_str());
        st = f->IsStyleAvailable(FontStyleBold) ? FontStyleBold : f->IsStyleAvailable(FontStyleRegular) ? FontStyleRegular : FontStyleItalic; }
    void set(const wstring& n, const wstring& n2) {
        load(fam, style, n); load(tfam, tstyle, n2);
        em = 100; RectF all; float wmax = 0;
        for (wchar_t c = L'0'; c <= L'9'; c++) { RectF b = bounds(wstring(1, c), 100);
            wmax = std::max(wmax, b.Width); if (c == L'0') all = b; else { RectF t; RectF::Union(t, all, b); all = t; } }
        float k = 100 / std::max(1.f, all.Height); em = 100 * k; dtop = all.Y * k; dh = 100; dw = wmax * k * 1.07f; }
    void add(GraphicsPath& p, const wstring& s, float size) const {
        p.AddString(s.c_str(), (INT)s.size(), fam, style, size, PointF(0, 0), StringFormat::GenericTypographic()); }
    void addT(GraphicsPath& p, const wstring& s, float size) const {
        p.AddString(s.c_str(), (INT)s.size(), tfam, tstyle, size, PointF(0, 0), StringFormat::GenericTypographic()); }
    RectF boundsT(const wstring& s, float size) const { GraphicsPath p; addT(p, s, size); RectF r; p.GetBounds(&r); return r; }
    RectF bounds(const wstring& s, float size) const { GraphicsPath p; add(p, s, size); RectF r; p.GetBounds(&r); return r; }
    // tekst: wysrodkowany na cx, gorna krawedz wielkich liter = y, wysokosc wersalikow = cap
    void text(GraphicsPath& out, const wstring& s, float cx, float y, float cap) const {
        if (s.empty()) return;
        RectF H = boundsT(L"H", 100); float size = 100 * cap / std::max(1.f, H.Height);
        GraphicsPath p; addT(p, s, size); RectF b; p.GetBounds(&b);
        Matrix m; m.Translate(cx - b.X - b.Width / 2, y - H.Y * size / 100); p.Transform(&m); out.AddPath(&p, FALSE); }
    float width(const wstring& s, float cap) const { RectF H = boundsT(L"H", 100); return boundsT(s, 100 * cap / std::max(1.f, H.Height)).Width; }
    void number(GraphicsPath& out, const wstring& s, float x, float y) const { // stala szerokosc cyfr, wys. 100
        for (size_t i = 0; i < s.size(); i++) { wstring c(1, s[i]); GraphicsPath p; add(p, c, em); RectF b; p.GetBounds(&b);
            Matrix m; m.Translate(x + dw * i + (dw - b.Width) / 2 - b.X, y - dtop); p.Transform(&m); out.AddPath(&p, FALSE); } }
};
struct Scene { GraphicsPath main, acc; float w = 0, h = 0, fitW = 0; Scene() : main(FillModeWinding), acc(FillModeWinding) {} };

static const wchar_t* unit(int k, int n) {
    static const wchar_t* t[4][3] = { {L"DZIEŃ", L"DNI", L"DNI"}, {L"GODZINA", L"GODZINY", L"GODZIN"}, {L"MINUTA", L"MINUTY", L"MINUT"}, {L"SEKUNDA", L"SEKUNDY", L"SEKUND"} };
    int f = n == 1 ? 0 : (n % 10 >= 2 && n % 10 <= 4 && !(n % 100 >= 12 && n % 100 <= 14)) ? 1 : 2; 
    static const wchar_t* e[4][2] = { {L"DAY", L"DAYS"}, {L"HOUR", L"HOURS"}, {L"MINUTE", L"MINUTES"}, {L"SECOND", L"SECONDS"} };
    return g_en ? e[k][n != 1] : t[k][f]; }

static void addTitle(Scene& s, const Typo& t, const wstring& title, int pct, float& y) {
    if (title.empty()) return;
    float cap = 22, w = t.width(title, cap); if (w > s.w) { cap *= s.w / w; w = s.w; }
    float k = pct * 1.7f / 100; cap *= k; s.fitW = w * k;      // szerszy niz cyfry => cala plansza sie dopasuje
    t.text(s.acc, title, s.w / 2, y, cap); y += cap + 34; }

static void buildCount(Scene& s, const Typo& t, const Config& c, int total) {
    int v[4] = { total / 86400, total / 3600 % 24, total / 60 % 60, total % 60 };
    int first = v[0] ? 0 : (total >= 60 ? 1 : 3);
    if (first == 1 && total < 3600) first = 2;
    int n = 4 - first; float asp = (float)c.w / c.h;
    int cols = asp >= 1.2f ? n : asp >= 0.6f ? std::min(2, n) : 1, rows = (n + cols - 1) / cols;
    const float gap = 46, rowGap = 40; float nw[4], cellW = 0;
    for (int i = first; i < 4; i++) { nw[i] = t.dw * std::max<size_t>(2, std::to_wstring(v[i]).size()); if (cols != n || i == first) cellW = std::max(cellW, nw[i]); }
    bool line = rows == 1;
    if (line) { s.w = gap * (n - 1); for (int i = first; i < 4; i++) s.w += nw[i]; } else s.w = cols * cellW + gap * (cols - 1);
    float lcap = std::min(15.f, 15 * (2 * t.dw * 1.02f) / std::max(1.f, t.width(TR(L"GODZINY", L"SECONDS"), 15)));
    float y = 0; addTitle(s, t, c.title, c.titleSize, y);
    float x = 0;
    for (int i = first; i < 4; i++) {
        int k = i - first, r = k / cols, q = k % cols, inRow = std::min(cols, n - r * cols);
        float yy = y + r * (100 + 16 + lcap + rowGap), xx;
        if (line) xx = x; else xx = (s.w - (inRow * cellW + (inRow - 1) * gap)) / 2 + q * (cellW + gap) + (cellW - nw[i]) / 2;
        wstring num = std::to_wstring(v[i]); if (num.size() < 2 && !(total < 60)) num = L"0" + num;
        t.number(s.main, num, xx + (nw[i] - t.dw * num.size()) / 2, yy);
        t.text(s.acc, unit(i, v[i]), xx + nw[i] / 2, yy + 116, lcap);
        if (line && i < 3) { float cx = xx + nw[i] + gap / 2, d = 13; s.acc.AddEllipse(cx - d / 2, yy + 30 - d / 2, d, d); s.acc.AddEllipse(cx - d / 2, yy + 70 - d / 2, d, d); }
        x += nw[i] + gap;
    }
    s.h = y + rows * (116 + lcap) + (rows - 1) * rowGap;
}
static void buildWish(Scene& s, const Typo& t, const Config& c, int year) {
    std::vector<wstring> w; { wstring cur; for (wchar_t ch : c.wish + L" ") if (ch == L' ') { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += ch; }
    wstring ys = std::to_wstring(year); float yw = t.dw * ys.size(), best = -1; std::vector<wstring> lines; float bestW = yw;
    const float cap = 34, lead = 56; int n = std::min<int>((int)w.size(), 11);
    for (size_t i = n; i < w.size(); i++) w[n - 1] += L" " + w[i];     // bardzo dlugi tekst
    for (int m = 0; n && m < (1 << (n - 1)); m++) {
        std::vector<wstring> L(1, w[0]); for (int i = 1; i < n; i++) if (m >> (i - 1) & 1) L.push_back(w[i]); else L.back() += L" " + w[i];
        float mw = yw; static std::vector<std::pair<wstring, float>> memo; 
        for (auto& l : L) { float lw = -1; for (auto& e : memo) if (e.first == l) lw = e.second; if (lw < 0) { lw = t.width(l, cap); memo.push_back({l, lw}); } mw = std::max(mw, lw); }
        if (m + 1 == (1 << (n - 1))) memo.clear();
        float H = L.size() * lead + 118, k = std::min(c.w / mw, c.h / H);
        if (k > best) { best = k; lines = L; bestW = mw; } }
    s.w = bestW; float y = 0;
    for (auto& l : lines) { t.text(s.main, l, s.w / 2, y, cap); y += lead; }
    if (!lines.empty()) y += 6;
    t.number(s.acc, ys, (s.w - yw) / 2, y); s.h = y + 100;
}
static Bitmap* loadPng(const wstring& path) {            // do pamieci, wiec plik nie zostaje zablokowany
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0); if (f == INVALID_HANDLE_VALUE) return nullptr;
    DWORD n = GetFileSize(f, 0), got = 0; Bitmap* b = nullptr;
    if (n > 8 && n < 100u << 20) { HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, n); BYTE* p = (BYTE*)GlobalLock(m); bool ok = ReadFile(f, p, n, &got, 0) && got == n && !memcmp(p, "\x89PNG", 4); GlobalUnlock(m); IStream* st = nullptr;
        if (ok && CreateStreamOnHGlobal(m, TRUE, &st) == S_OK) { b = Bitmap::FromStream(st); st->Release(); if (b && (b->GetLastStatus() != Ok || !b->GetWidth() || !b->GetHeight() || b->GetWidth() > 16384 || b->GetHeight() > 16384)) { delete b; b = nullptr; } } else GlobalFree(m); }
    CloseHandle(f); return b; }
struct Logo {                                            // logo przeskalowane raz, potem tylko nakladane
    Bitmap* src = nullptr; int rev = -1, x = 0, y = 0, w = 0, h = 0; std::vector<UINT32> px; bool on = false;
    void update(const Config& c) {
        if (rev != c.logoRev) { delete src; src = c.logoName.empty() ? nullptr : loadPng(g_dir + L"\\logo.png"); rev = c.logoRev; w = h = 0; }
        on = c.logoOn && src;
        if (on) { double k = std::min(c.h * c.logoSize / 100.0 / src->GetHeight(), c.w * 0.96 / src->GetWidth()); int nw = std::max(1, (int)lround(src->GetWidth() * k)), nh = std::max(1, (int)lround(src->GetHeight() * k));
            if (nw != w || nh != h) { w = nw; h = nh; px.assign((size_t)w * h, 0); Bitmap b(w, h, w * 4, PixelFormat32bppARGB, (BYTE*)px.data()); Graphics g(&b); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.SetPixelOffsetMode(PixelOffsetModeHalf);
                ImageAttributes at; at.SetWrapMode(WrapModeTileFlipXY); g.DrawImage(src, Rect(0, 0, w, h), 0, 0, (INT)src->GetWidth(), (INT)src->GetHeight(), UnitPixel, &at); g.Flush(FlushIntentionSync); }
            int m = (int)(std::min(c.w, c.h) * 0.04), px_ = c.logoPos % 3, py_ = c.logoPos / 3; auto put = [](int a, int mode, int S, int m) { return mode == 0 ? std::min(m, S - a) : mode == 1 ? (S - a) / 2 : std::max(0, S - a - m); };
            if (c.logoPos == 9) { x = (int)lround(c.lx * c.w - w / 2.0); y = (int)lround(c.ly * c.h - h / 2.0); } else { x = put(w, px_, c.w, m); y = put(h, py_, c.h, m); }
            x = std::max(0, std::min(c.w - w, x)); y = std::max(0, std::min(c.h - h, y)); }
        EnterCriticalSection(&g_cs); g_logoRc[0] = on ? (float)x / c.w : 0; g_logoRc[1] = on ? (float)y / c.h : 0; g_logoRc[2] = on ? (float)w / c.w : 0; g_logoRc[3] = on ? (float)h / c.h : 0; LeaveCriticalSection(&g_cs); }
    // Gdzie i jak duza ma byc plansza, zeby nie wchodzila na logo: najpierw na srodku, a gdy to za duzo zabiera - w najwiekszym wolnym pasie obok logo.
    void room(const Config& c, const Scene& s, float fill, float& k, float& cx, float& cy) const {
        float sw = std::max(s.w, s.fitW), W = (float)c.w, H = (float)c.h, full = std::min(W * fill / sw, H * fill / s.h), m = std::min(W, H) * 0.025f; k = full; cx = W / 2; cy = H / 2; if (!on) return;
        float mid = 0; for (float f = 1; f >= 0.3f; f -= 0.01f) { float a = sw * full * f / 2 + m, b = s.h * full * f / 2 + m; if (cx - a >= x + w || cx + a <= x || cy - b >= y + h || cy + b <= y) { mid = f; break; } }
        float X0 = W * (1 - fill) / 2, X1 = W - X0, Y0 = H * (1 - fill) / 2, Y1 = H - Y0, r[4][4] = { {X0, Y0, X1, std::min(Y1, y - m)}, {X0, std::max(Y0, y + h + m), X1, Y1}, {X0, Y0, std::min(X1, x - m), Y1}, {std::max(X0, x + w + m), Y0, X1, Y1} };
        float best = 0, score = mid * 1.08f, bx = cx, by = cy; for (int i = 0; i < 4; i++) { auto& q = r[i]; float t = std::min((q[2] - q[0]) / sw, (q[3] - q[1]) / s.h) / full; float z = t * (i < 2 ? 1 : 0.65f); if (t >= 0.25f && z > score) { score = z; best = t; bx = (q[0] + q[2]) / 2; by = (q[1] + q[3]) / 2; } }
        if (best > 0) { k = full * best; cx = bx; cy = by; } else if (mid > 0) k = full * mid; }      // ogromne logo: plansza zostaje na wierzchu
};
static void drawScene(Graphics& g, Scene& s, const Config& c, float k, float cx, float cy) {
    g.ResetTransform(); g.TranslateTransform(cx, cy); g.ScaleTransform(k, k); g.TranslateTransform(-s.w / 2, -s.h / 2);
    SolidBrush a(col(c.digits)), b(col(c.accent)); g.FillPath(&a, &s.main); g.FillPath(&b, &s.acc); g.ResetTransform();
}
static float rnd(int i, int k) { double v = sin(i * 127.1 + k * 311.7) * 43758.5453; return (float)(v - floor(v)); }
static inline UINT32 over(UINT32 D, UINT32 S, UINT32 a) {     // "nad", nieprzemnozona alfa
    if (a == 255) return S | 0xFF000000u;
    UINT32 da = (D >> 24) * (255 - a) / 255, o = a + da, r = o << 24; if (!o) return 0;
    for (int k = 0; k < 24; k += 8) r |= (((S >> k & 255) * a + (D >> k & 255) * da) / o) << k;
    return r; }
static void overlay(UINT32* d, const UINT32* s, size_t n) { for (size_t i = 0; i < n; i++) if (UINT32 a = s[i] >> 24) d[i] = over(d[i], s[i], a); }
static void quad(UINT32* px, int W, int H, float cx, float cy, float ang, float hx, float hy, UINT32 rgb) {   // obrocony prostokat z wygladzaniem
    float cs = cosf(ang), sn = sinf(ang), ex = fabsf(cs) * hx + fabsf(sn) * hy + 1, ey = fabsf(sn) * hx + fabsf(cs) * hy + 1;
    int x0 = std::max(0, (int)(cx - ex)), x1 = std::min(W - 1, (int)(cx + ex)), y0 = std::max(0, (int)(cy - ey)), y1 = std::min(H - 1, (int)(cy + ey));
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float dx = x + .5f - cx, dy = y + .5f - cy, u = std::min(1.f, hx + .5f - fabsf(dx * cs + dy * sn)), v = std::min(1.f, hy + .5f - fabsf(dy * cs - dx * sn));
        if (u > 0 && v > 0) { UINT32 a = (UINT32)(u * v * 255 + .5f); if (a) { UINT32& p = px[(size_t)y * W + x]; p = over(p, rgb, a); } } } }
static void drawConfetti(UINT32* px, const Config& c, double t) {
    float u = std::min(c.w, c.h) / 100.f; int n = std::min(260, std::max(60, (int)(140.0 * c.w / c.h)));
    COLORREF pal[5] = { c.accent, RGB(255,255,255), RGB(255,90,110), RGB(90,190,255), RGB(120,225,150) };
    for (int i = 0; i < n; i++) {
        double T = t - rnd(i, 1) * 3; if (T < 0) continue;
        float v = c.h * (0.16f + 0.16f * rnd(i, 2)), span = c.h + 8 * u, y = (float)fmod(v * T, span) - 4 * u;
        int lap = (int)(v * T / span);
        float x = c.w * rnd(i, 3 + lap % 50) + 2.5f * u * (float)sin(T * (1 + rnd(i, 4)) + i), sz = u * (0.9f + 0.9f * rnd(i, 5));
        float flip = (float)cos(T * (2 + 4 * rnd(i, 6)) + i);
        COLORREF q = pal[i % 5]; float ang = (float)fmod(T * (60 + 120 * rnd(i, 7)) + 360 * rnd(i, 8), 360) * 0.01745329f;
        quad(px, c.w, c.h, x, y, ang, sz, sz * .6f * (0.15f + 0.85f * fabsf(flip)), GetRValue(q) << 16 | GetGValue(q) << 8 | GetBValue(q)); }
}

static void drawLogo(UINT32* d, int W, const Logo& l) { if (l.on) for (int y = 0; y < l.h; y++) overlay(d + (size_t)(l.y + y) * W + l.x, l.px.data() + (size_t)y * l.w, l.w); }
// ---------------------------------------------------------------- NDI
static decltype(&NDIlib_initialize) p_init; static decltype(&NDIlib_send_create) p_create; static decltype(&NDIlib_send_destroy) p_destroy;
static decltype(&NDIlib_send_send_video_v2) p_send; static decltype(&NDIlib_send_get_no_connections) p_conn;
static bool bindNDI(HMODULE m) {
#define GP(v, s) v = (decltype(v))(void*)GetProcAddress(m, s); if (!v) return false
    GP(p_init, "NDIlib_initialize"); GP(p_create, "NDIlib_send_create"); GP(p_destroy, "NDIlib_send_destroy");
    GP(p_send, "NDIlib_send_send_video_v2"); GP(p_conn, "NDIlib_send_get_no_connections");
    return p_init(); }
static std::atomic<bool> g_noDll{false}; static wstring g_ndiVer;      // g_ndiVer: chronione g_cs
static bool sameFile(HANDLE f, const BYTE* d, DWORD n) {
    LARGE_INTEGER z; if (!GetFileSizeEx(f, &z) || z.QuadPart != (LONGLONG)n) return false;
    std::vector<BYTE> b(1 << 20); DWORD at = 0, k;
    while (at < n) { if (!ReadFile(f, b.data(), (DWORD)b.size(), &k, 0) || !k || k > n - at || memcmp(b.data(), d + at, k)) return false; at += k; }
    return true; }
// Biblioteka zaszyta w exe (zasob 108): Windows wczytuje DLL tylko z dysku, wiec raz zapisujemy ja w folderze ustawien,
// a przy kolejnych startach tylko porownujemy z oryginalem. Folder zalezy od zawartosci, wiec rozne wersje sobie nie przeszkadzaja.
static HMODULE embeddedNDI() {
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(108), RT_RCDATA); if (!r) return 0;
    DWORD n = SizeofResource(0, r); const BYTE* d = (const BYTE*)LockResource(LoadResource(0, r)); if (!d || !n || g_dir.empty()) return 0;
    UINT32 h = 2166136261u; for (DWORD i = 0; i < n; i++) h = (h ^ d[i]) * 16777619u;
    wchar_t hx[16]; swprintf(hx, 16, L"%08x", h); wstring dir = g_dir + L"\\ndi-" + hx, p = dir + L"\\Processing.NDI.Lib.x64.dll"; CreateDirectoryW(dir.c_str(), 0);
    for (int i = 0; i < 2; i++) {
        HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);     // bez zgody na zapis: nikt nie podmieni pliku miedzy sprawdzeniem a wczytaniem
        if (f != INVALID_HANDLE_VALUE) { HMODULE m = sameFile(f, d, n) ? LoadLibraryExW(p.c_str(), 0, LOAD_WITH_ALTERED_SEARCH_PATH) : 0; CloseHandle(f); if (m) return m; }
        if (i) break;
        wstring t = p + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp"; f = CreateFileW(t.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); if (f == INVALID_HANDLE_VALUE) break;
        DWORD k = 0; bool ok = WriteFile(f, d, n, &k, 0) && k == n && FlushFileBuffers(f); CloseHandle(f);
        if (!ok || !MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(t.c_str()); }
    return 0; }
static bool loadNDI() {                                 // plik obok programu ma pierwszenstwo (tak wgrywa sie nowsza wersje NDI), potem biblioteka zaszyta w exe
    wstring p = exeDir() + L"\\Processing.NDI.Lib.x64.dll"; bool file = GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
    HMODULE m = file ? LoadLibraryExW(p.c_str(), 0, LOAD_WITH_ALTERED_SEARCH_PATH) : 0;
    if (!m || !bindNDI(m)) { m = embeddedNDI(); if (!m) { g_noDll = !file; return false; } if (!bindNDI(m)) return false; }
    if (auto f = (decltype(&NDIlib_version))(void*)GetProcAddress(m, "NDIlib_version")) if (const char* v = f()) { std::string t = v; size_t k = t.find_last_of(' '); if (k != std::string::npos) t = t.substr(k + 1); EnterCriticalSection(&g_cs); g_ndiVer.assign(t.begin(), t.end()); LeaveCriticalSection(&g_cs); }
    return true; }
static std::string utf8(const wstring& s) { char b[2048]; int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, b, sizeof b, 0, 0); return n ? b : "Odliczanie"; }

static DWORD WINAPI renderThread(void*) {
    if (!loadNDI()) { g_state = 2; PostMessageW(g_wnd, WM_APP, 0, 0); }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    NDIlib_send_instance_t snd = nullptr; wstring sndName; Config c; int ver = 0; Typo typo; wstring fontSet = L"?";
    std::vector<BYTE> buf; Bitmap* bmp = nullptr; Graphics* g = nullptr; Scene* sc = nullptr; long long key = -1, textKey = -2; std::vector<BYTE> layer; bool dirty = true;
    double lastPrev = 0, fpsT = qpc(), next = qpc(); int fpsN = 0; Logo logo; int logoVer = 0;
    while (!g_quit) {
        if (ver != g_cfgVer) {
            EnterCriticalSection(&g_cs); ver = g_cfgVer; c = g_cfg; LeaveCriticalSection(&g_cs);
            delete g; delete bmp; buf.assign((size_t)c.w * c.h * 4, 0);
            bmp = new Bitmap(c.w, c.h, c.w * 4, c.transparent ? PixelFormat32bppARGB : PixelFormat32bppRGB, buf.data());
            g = new Graphics(bmp); g->SetSmoothingMode(SmoothingModeAntiAlias); g->SetPixelOffsetMode(PixelOffsetModeHalf);
            wstring f = pickFont(c.font), f2 = pickFont(c.font2); if (f + L"|" + f2 != fontSet) { typo.set(f, f2); fontSet = f + L"|" + f2; }
            key = -1; textKey = -2; logoVer = 0;
            if (g_state != 2 && (!snd || sndName != c.name)) {
                if (snd) p_destroy(snd);
                std::string n = utf8(c.name); NDIlib_send_create_t sd; sd.p_ndi_name = n.c_str(); sd.p_groups = nullptr; sd.clock_video = true; sd.clock_audio = false;
                snd = p_create(&sd); sndName = c.name; g_state = snd ? 1 : 2; }
        }
        if (logoVer != g_logoVer) { EnterCriticalSection(&g_cs); logoVer = g_logoVer; c.logoOn = g_cfg.logoOn; c.logoSize = g_cfg.logoSize; c.logoPos = g_cfg.logoPos; c.logoRev = g_cfg.logoRev; c.lx = g_cfg.lx; c.ly = g_cfg.ly; c.logoName = g_cfg.logoName; LeaveCriticalSection(&g_cs);
            logo.update(c); dirty = true; textKey = -2; }
        Clock k = realClock(c); g_realLeft = (int)std::max(-1e6, std::min(1e8, k.left));
        long long ts = g_testStart; double realLeft = k.left;
        if (ts) { double left = TEST_LEAD - (qpc() - ts / 1e6);
            if ((k.left < 60 && k.left > -60) || left < -TEST_TAIL) g_testStart = 0;   // prawdziwa polnoc ma pierwszenstwo
            else { k.left = left; if (realLeft <= 0) k.year++; } }
        bool wish = k.left <= 0; int total = wish ? 0 : (int)ceil(k.left - 1e-9);
        bool final10 = !wish && total <= 10; double phase = wish ? 0 : total - k.left;     // 0..1 w obrebie sekundy
        long long nk = wish ? 10000000000LL + k.year : total;
        if (nk != key) { delete sc; sc = new Scene; key = nk; dirty = true;
            Config t = c; for (wstring* p : { &t.title, &t.wish }) for (size_t i; (i = p->find(L"{rok}")) != wstring::npos;) p->replace(i, 5, std::to_wstring(k.year));
            if (wish) buildWish(*sc, typo, t, k.year);
            else if (final10) { wstring n = std::to_wstring(total); sc->w = typo.dw * n.size(); sc->h = 100; typo.number(sc->main, n, 0, 0); }
            else buildCount(*sc, typo, t, total); }
        bool pulse = final10 && phase < 0.45, anim = pulse || (wish && (c.confetti || k.left > -1)); static bool was = false;
        if (dirty || anim || was) {
            { UINT32 bgp = c.transparent ? 0 : 0xFF000000u | GetRValue(c.bg) << 16 | GetGValue(c.bg) << 8 | GetBValue(c.bg); std::fill_n((UINT32*)buf.data(), (size_t)c.w * c.h, bgp); }
            float zoom = 1, fill = final10 ? 0.70f : 0.86f; float pk, pcx, pcy; logo.room(c, *sc, fill, pk, pcx, pcy);
            if (final10) { double e = std::min(1.0, phase / 0.4); zoom = 1 + 0.25f * (float)pow(1 - e, 3); }
            if (wish) { double e = std::min(1.0, -k.left / 0.6); zoom = 1 - 0.3f * (float)pow(1 - e, 3); if (c.confetti) drawConfetti((UINT32*)buf.data(), c, -k.left); }
            drawLogo((UINT32*)buf.data(), c.w, logo);
            if (wish && c.confetti && k.left < -0.7) {         // napis juz stoi: rysujemy go raz, potem tylko nakladamy
                if (textKey != key) { textKey = key; layer.assign(buf.size(), 0); Bitmap lb(c.w, c.h, c.w * 4, PixelFormat32bppARGB, layer.data());
                    Graphics lg(&lb); lg.SetSmoothingMode(SmoothingModeAntiAlias); lg.SetPixelOffsetMode(PixelOffsetModeHalf); drawScene(lg, *sc, c, pk, pcx, pcy); lg.Flush(FlushIntentionSync); }
                overlay((UINT32*)buf.data(), (const UINT32*)layer.data(), (size_t)c.w * c.h);
            } else drawScene(*g, *sc, c, pk * zoom, pcx, pcy);
            g->Flush(FlushIntentionSync); dirty = false; was = anim;
        }
        double now = qpc();
        if (now - lastPrev > 0.066) { lastPrev = now; EnterCriticalSection(&g_cs);
            Graphics pg(g_prevDC); pg.Clear(Color(255, 28, 30, 36)); pg.SetInterpolationMode(InterpolationModeBilinear);
            float s = std::min((float)PW / c.w, (float)PH / c.h); int w = std::max(1, (int)(c.w * s)), h = std::max(1, (int)(c.h * s)), x = (PW - w) / 2, y = (PH - h) / 2;
            SolidBrush bb(Color(255, 12, 13, 16)); pg.FillRectangle(&bb, x, y, w, h); pg.DrawImage(bmp, x, y, w, h); pg.Flush(FlushIntentionSync);
            LeaveCriticalSection(&g_cs); PostMessageW(g_wnd, WM_APP, 0, 0); }
        if (snd) {
            NDIlib_video_frame_v2_t vf; vf.xres = c.w; vf.yres = c.h; vf.FourCC = c.transparent ? NDIlib_FourCC_video_type_BGRA : NDIlib_FourCC_video_type_BGRX;
            vf.frame_rate_N = c.fps * 1000; vf.frame_rate_D = 1000; vf.picture_aspect_ratio = (float)c.w / c.h; vf.frame_format_type = NDIlib_frame_format_type_progressive;
            vf.timecode = NDIlib_send_timecode_synthesize; vf.p_data = buf.data(); vf.line_stride_in_bytes = c.w * 4; vf.p_metadata = nullptr;
            p_send(snd, &vf); g_conns = p_conn(snd, 0);          // clock_video: NDI samo trzyma tempo
        } else { next = std::max(next + 1.0 / c.fps, qpc()); Sleep((DWORD)std::max(1.0, (next - qpc()) * 1000)); }
        fpsN++; now = qpc(); if (now - fpsT >= 1) { g_fps10 = (int)(fpsN * 10 / (now - fpsT) + .5); fpsN = 0; fpsT = now; }
    }
    if (snd) p_destroy(snd);
    delete sc; delete g; delete bmp; return 0;
}

// ---------------------------------------------------------------- okno
enum { ID_NAME = 100, ID_RES, ID_FPS, ID_FONT, ID_TITLE, ID_WISH, ID_CD, ID_CA, ID_TR, ID_CB, ID_CONF, ID_OFF, ID_TEST, ID_TSIZE, ID_SYNC, ID_FONT2, ID_YEAR, ID_COFFEE, ID_LANG, ID_MINUS, ID_PLUS, ID_THEME, ID_LRES, ID_ABOUT, ID_NDILINK, ID_A_NDI, ID_A_TERMS, ID_LON, ID_LLOAD, ID_LSIZE, ID_LMINUS, ID_LPLUS, ID_LPOS, ID_NTP, ID_TZ };
static const wchar_t* NTP_LIST[] = { L"tempus1.gum.gov.pl", L"tempus2.gum.gov.pl", L"0.pl.pool.ntp.org", L"time.cloudflare.com", L"time.google.com", L"time.windows.com" };
static wstring g_clock;
static wstring g_logoMsg; static bool g_logoBad = false, g_drag = false; static double g_dx, g_dy;
static HWND g_about;
static bool g_badRes = false, g_testDone = false; static HWND g_tip;
static HFONT g_font, g_bold, g_small; static double g_s = 1; static bool g_init = true;
static int S(double v) { return (int)lround(v * g_s); }
static const int WW = 1016, WH = 685;

// ---- motyw (ciemny: paleta programu PixelMask)
struct Theme { COLORREF bg, card, field, border, fg, muted, accent, accentFg, sel, btn, hover, ok, warn, warnFg, bad, badText; };
#define H(x) RGB((x) >> 16 & 255, (x) >> 8 & 255, (x) & 255)
static const Theme THEMES[2] = {
    { H(0xf1f3f6), H(0xffffff), H(0xf7f8fa), H(0xc9cfd8), H(0x171a20), H(0x59616e), H(0x0b6bb8), H(0xffffff), H(0xd3e8fa), H(0xeceff3), H(0xdfe4ea), H(0x157a4c), H(0x9a5b00), H(0xffffff), H(0xc8101c), H(0xb00d18) },
    { H(0x14161a), H(0x1d2026), H(0x0f1114), H(0x3a414c), H(0xe6e8eb), H(0x9aa1ab), H(0x4fb3ff), H(0x05121d), H(0x24445f), H(0x2a2f38), H(0x353b46), H(0x43c48a), H(0xf0b43c), H(0x1c1503), H(0xc8101c), H(0xff6b6b) } };
static const Theme& T() { return THEMES[g_dark]; }
static HBRUSH g_brBg, g_brCard, g_brField;
static void darkTitle(HWND w);
static void applyTheme() {
    for (HBRUSH* b : { &g_brBg, &g_brCard, &g_brField }) if (*b) DeleteObject(*b);
    g_brBg = CreateSolidBrush(T().bg); g_brCard = CreateSolidBrush(T().card); g_brField = CreateSolidBrush(T().field);
    darkTitle(g_wnd);
}
static void darkTitle(HWND w) {
    if (HMODULE d = LoadLibraryExW(L"dwmapi.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32)) {        // ciemny pasek tytulu, Windows 10/11
        auto f = (HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD))(void*)GetProcAddress(d, "DwmSetWindowAttribute"); BOOL v = g_dark;
        if (f && f(w, 20, &v, sizeof v) != S_OK) f(w, 19, &v, sizeof v); }
}
static void roundPath(GraphicsPath& p, float x, float y, float w, float h, float rad) {
    float d = std::min(2 * rad, std::min(w, h)); p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90); p.CloseFigure(); }
static void box(Graphics& g, float x, float y, float w, float h, float rad, COLORREF fill, COLORREF line, float lw = 1) {
    GraphicsPath p; float o = lw / 2; roundPath(p, x + o, y + o, w - lw, h - lw, rad); SolidBrush b(col(fill)); g.FillPath(&b, &p); Pen q(col(line), lw); g.DrawPath(&q, &p); }
static void smooth(Graphics& g) { g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); }
static void put(HDC d, HFONT f, COLORREF c, const wstring& t, RECT r, UINT fl = 0) {
    HGDIOBJ o = SelectObject(d, f); SetBkMode(d, TRANSPARENT); SetTextColor(d, c); DrawTextW(d, t.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | fl); SelectObject(d, o); }
struct Buf { HDC dst, dc; HBITMAP bm; HGDIOBJ old; int w, h;                       // rysowanie bez migotania
    Buf(HDC d, int W, int H) : dst(d), w(W), h(H) { dc = CreateCompatibleDC(d); bm = CreateCompatibleBitmap(d, W, H); old = SelectObject(dc, bm); }
    ~Buf() { BitBlt(dst, 0, 0, w, h, dc, 0, 0, SRCCOPY); SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc); } };

static int fontH() { static int h = 0; if (!h) { HDC d = GetDC(0); HGDIOBJ o = SelectObject(d, g_font); TEXTMETRICW t; GetTextMetricsW(d, &t); h = t.tmHeight; SelectObject(d, o); ReleaseDC(0, d); } return h; }
struct Frame { RECT r; int id; }; static std::vector<Frame> g_frames;               // ramki pol tekstowych rysuje okno
static wstring txt(int id) { wchar_t b[512]; GetDlgItemTextW(g_wnd, id, b, 512); return b; }

static LRESULT CALLBACK hoverProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && !GetPropW(h, L"hot")) { SetPropW(h, L"hot", (HANDLE)1); TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); InvalidateRect(h, 0, FALSE); }
    if (m == WM_MOUSELEAVE) { RemovePropW(h, L"hot"); InvalidateRect(h, 0, FALSE); }
    if (m == WM_SETCURSOR) { int id = GetDlgCtrlID(h); if (id == ID_NDILINK || id == ID_A_NDI || id == ID_COFFEE) { SetCursor(LoadCursor(0, IDC_HAND)); return TRUE; } }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_NCDESTROY) { RemovePropW(h, L"hot"); RemoveWindowSubclass(h, hoverProc, 1); }
    return DefSubclassProc(h, m, w, l); }
static LRESULT CALLBACK comboProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT r; GetClientRect(h, &r); COMBOBOXINFO ci = { sizeof ci }; GetComboBoxInfo(h, &ci);
        bool edit = ci.hwndItem && ci.hwndItem != h && IsWindowVisible(ci.hwndItem); if (edit) { RECT e; GetWindowRect(ci.hwndItem, &e); MapWindowPoints(0, h, (POINT*)&e, 2); ExcludeClipRect(d, e.left, e.top, e.right, e.bottom); }
        { Buf b(d, r.right, r.bottom); FillRect(b.dc, &r, GetDlgCtrlID(h) == ID_LANG ? g_brBg : g_brCard); HWND f = GetFocus(); bool foc = f == h || (f && f == ci.hwndItem);
          { Graphics g(b.dc); smooth(g); float u = (float)g_s; box(g, 0, 0, (float)r.right, (float)r.bottom, 5 * u, T().field, GetDlgCtrlID(h) == ID_RES && g_badRes ? T().badText : foc ? T().accent : T().border, foc ? 1.6f * u : u);
            Pen c(col(GetPropW(h, L"hot") ? T().fg : T().muted), 1.6f * u); PointF v[3] = { {r.right - 18 * u, r.bottom / 2.f - 2 * u}, {r.right - 14 * u, r.bottom / 2.f + 2 * u}, {r.right - 10 * u, r.bottom / 2.f - 2 * u} }; g.DrawLines(&c, v, 3); }
          if (!edit) { wchar_t t[256] = L""; int i = (int)SendMessageW(h, CB_GETCURSEL, 0, 0); if (i >= 0) SendMessageW(h, CB_GETLBTEXT, i, (LPARAM)t); RECT q = { S(10), 0, r.right - S(22), r.bottom }; put(b.dc, g_font, T().fg, t, q); } }
        EndPaint(h, &p); return 0; }
    case WM_NCDESTROY: RemovePropW(h, L"hot"); RemoveWindowSubclass(h, comboProc, 2); break;
    case WM_MOUSEMOVE: if (!GetPropW(h, L"hot")) { SetPropW(h, L"hot", (HANDLE)1); TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); InvalidateRect(h, 0, FALSE); } break;
    case WM_MOUSELEAVE: RemovePropW(h, L"hot"); InvalidateRect(h, 0, FALSE); break;
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_COMMAND: { LRESULT x = DefSubclassProc(h, m, w, l); InvalidateRect(h, 0, FALSE); return x; }
    }
    return DefSubclassProc(h, m, w, l); }

static HWND ctl(const wchar_t* cls, const wchar_t* t, DWORD st, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(w), S(h), g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(0), 0);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, 0); return c; }
static void lab(const wchar_t* t, int x, int y, int w) { SendMessageW(ctl(L"STATIC", t, SS_LEFT | SS_NOPREFIX, x, y, w, 16, -1), WM_SETFONT, (WPARAM)g_small, TRUE); }
static HWND btn(const wchar_t* t, int x, int y, int w, int h, int id) { HWND b = ctl(L"BUTTON", t, WS_TABSTOP | BS_OWNERDRAW, x, y, w, h, id); SetWindowSubclass(b, hoverProc, 1, 0); return b; }
static HWND edit(const wchar_t* t, int x, int y, int w, int id, DWORD st = 0, int pad = 0) {   // pad: miejsce na przyciski po prawej
    g_frames.push_back({ { S(x), S(y), S(x + w), S(y + 30) }, id }); HWND e = ctl(L"EDIT", t, WS_TABSTOP | ES_AUTOHSCROLL | st, x + 10, y + 6, w - 18 - pad, 18, id);
    MoveWindow(e, S(x + 10), S(y) + (S(30) - fontH()) / 2, S(w - 18 - pad), fontH(), FALSE); SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0); return e; }
static HWND combo(int x, int y, int w, int id, DWORD st = CBS_DROPDOWNLIST, int ch = 30) {
    HWND c = ctl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | st, x, y, w, 320, id);
    SendMessageW(c, CB_SETITEMHEIGHT, 0, S(24)); RECT r; SendMessageW(c, CB_SETITEMHEIGHT, (WPARAM)-1, S(24)); GetWindowRect(c, &r);
    int diff = S(ch) - (int)(r.bottom - r.top); if (diff) SendMessageW(c, CB_SETITEMHEIGHT, (WPARAM)-1, S(24) + diff);
    if (st == CBS_DROPDOWN) { COMBOBOXINFO ci = { sizeof ci }; if (GetComboBoxInfo(c, &ci) && ci.hwndItem) { MoveWindow(ci.hwndItem, S(10), (S(30) - fontH()) / 2, S(w - 34), fontH(), FALSE); SendMessageW(ci.hwndItem, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0); } }
    SetWindowSubclass(c, comboProc, 2, 0); return c; }
static void tip(int id, const wchar_t* t) {
    if (!g_tip) { g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, 0, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, g_wnd, 0, GetModuleHandleW(0), 0); SendMessageW(g_tip, TTM_SETMAXTIPWIDTH, 0, S(320)); SendMessageW(g_tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 15000); }
    TOOLINFOW i = {}; i.cbSize = TTTOOLINFOW_V1_SIZE; i.uFlags = TTF_IDISHWND | TTF_SUBCLASS; i.hwnd = g_wnd; i.uId = (UINT_PTR)GetDlgItem(g_wnd, id); i.lpszText = (LPWSTR)t; SendMessageW(g_tip, TTM_ADDTOOLW, 0, (LPARAM)&i); }
static int CALLBACK fontCb(const LOGFONTW* l, const TEXTMETRICW*, DWORD type, LPARAM c) {
    if ((type & TRUETYPE_FONTTYPE) && l->lfFaceName[0] != L'@' && SendMessageW((HWND)c, CB_FINDSTRINGEXACT, -1, (LPARAM)l->lfFaceName) < 0
        && FontFamily(l->lfFaceName).IsAvailable()) SendMessageW((HWND)c, CB_ADDSTRING, 0, (LPARAM)l->lfFaceName);
    return 1; }

struct Zone { wstring key, name; LONG bias; }; static std::vector<Zone> g_zones;
static void fillZones(HWND c) {                         // nazwy stref takie jak w ustawieniach Windows, od zachodu na wschod
    if (g_zones.empty()) { DYNAMIC_TIME_ZONE_INFORMATION t; for (DWORD i = 0; EnumDynamicTimeZoneInformation(i, &t) == ERROR_SUCCESS; i++) {
            wchar_t b[256] = L""; DWORD n = sizeof b; wstring k = wstring(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\") + t.TimeZoneKeyName; HKEY h;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, k.c_str(), 0, KEY_READ, &h) == ERROR_SUCCESS) { if (RegLoadMUIStringW(h, L"MUI_Display", b, sizeof b, 0, 0, 0) != ERROR_SUCCESS || !b[0]) { n = sizeof b; if (RegGetValueW(h, 0, L"Display", RRF_RT_REG_SZ, 0, b, &n) != ERROR_SUCCESS) b[0] = 0; } RegCloseKey(h); }
            wstring nm = b; if (nm.empty()) { LONG a = labs(t.Bias); swprintf(b, 256, L"(UTC%lc%02ld:%02ld) %ls", t.Bias > 0 ? L'-' : L'+', a / 60, a % 60, t.TimeZoneKeyName); nm = b; }
            g_zones.push_back({ t.TimeZoneKeyName, nm, t.Bias }); }
        std::stable_sort(g_zones.begin(), g_zones.end(), [](const Zone& a, const Zone& b) { return a.bias != b.bias ? a.bias > b.bias : a.name < b.name; }); }
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)TR(L"Jak w Windows", L"Same as Windows")); int sel = 0;
    for (size_t i = 0; i < g_zones.size(); i++) { SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)g_zones[i].name.c_str()); if (g_cfg.tzOwn && g_zones[i].key == g_cfg.tz) sel = (int)i + 1; }
    SendMessageW(c, CB_SETCURSEL, sel, 0); }
static const int CX = 686, CW = 300;      // wnetrze kart po prawej
static void build() {
    Config& c = g_cfg; const int X = CX, W = CW; g_frames.clear();
    // karta 1: sygnal
    lab(TR(L"Nazwa źródła NDI®", L"NDI® source name"), X, 48, 212); edit(c.name.c_str(), X, 65, 212, ID_NAME);
    lab(TR(L"Do roku", L"Year"), X + 222, 48, 78); combo(X + 222, 65, 78, ID_YEAR);
    { HWND q = ctl(L"STATIC", TR(L"Rozdzielczość (lub wpisz swoją)", L"Resolution (or type your own)"), SS_LEFT, X, 103, 212, 16, ID_LRES); SendMessageW(q, WM_SETFONT, (WPARAM)g_small, TRUE); g_badRes = false; } HWND r = combo(X, 120, 212, ID_RES, CBS_DROPDOWN);
    for (auto s : { L"1920x1080", L"1280x720", L"3840x2160", L"1080x1920", L"1080x1080", L"1920x540" }) SendMessageW(r, CB_ADDSTRING, 0, (LPARAM)s);
    SetWindowTextW(r, (std::to_wstring(c.w) + L"x" + std::to_wstring(c.h)).c_str());
    lab(TR(L"Klatki/s", L"FPS"), X + 222, 103, 78); HWND f = combo(X + 222, 120, 78, ID_FPS);
    for (auto s : { L"25", L"30", L"50", L"60" }) SendMessageW(f, CB_ADDSTRING, 0, (LPARAM)s);
    if (SendMessageW(f, CB_SELECTSTRING, -1, (LPARAM)std::to_wstring(c.fps).c_str()) < 0) SendMessageW(f, CB_SETCURSEL, 2, 0);
    // karta 2: wyglad
    lab(TR(L"Czcionka zegara", L"Clock font"), X, 208, 146); lab(TR(L"Czcionka napisów", L"Text font"), X + 154, 208, 146);
    c.font = pickFont(c.font); c.font2 = pickFont(c.font2); HWND q1 = nullptr;
    for (int i = 0; i < 2; i++) {
        HWND q = combo(X + 154 * i, 225, 146, i ? ID_FONT2 : ID_FONT, CBS_DROPDOWNLIST | CBS_SORT); SendMessageW(q, CB_SETDROPPEDWIDTH, S(260), 0);
        if (!i) { q1 = q; HDC d = GetDC(g_wnd); LOGFONTW l = {}; l.lfCharSet = EASTEUROPE_CHARSET; EnumFontFamiliesExW(d, &l, fontCb, (LPARAM)q, 0); ReleaseDC(g_wnd, d); }
        else { int n = (int)SendMessageW(q1, CB_GETCOUNT, 0, 0); wchar_t b[256]; for (int k = 0; k < n; k++) { SendMessageW(q1, CB_GETLBTEXT, k, (LPARAM)b); SendMessageW(q, CB_ADDSTRING, 0, (LPARAM)b); } }
        SendMessageW(q, CB_SETCURSEL, SendMessageW(q, CB_FINDSTRINGEXACT, -1, (LPARAM)(i ? c.font2 : c.font).c_str()), 0); }
    lab(TR(L"Napis nad odliczaniem", L"Text above the clock"), X, 263, 192); edit(c.title.c_str(), X, 280, 192, ID_TITLE);
    lab(TR(L"Wielkość %", L"Size %"), X + 202, 263, 98); edit(std::to_wstring(c.titleSize).c_str(), X + 202, 280, 98, ID_TSIZE, ES_NUMBER, 46);
    btn(L"−", X + 246, 283, 25, 24, ID_MINUS); btn(L"+", X + 272, 283, 25, 24, ID_PLUS);
    lab(TR(L"Życzenia po północy", L"Greeting after midnight"), X, 318, W); edit(c.wish.c_str(), X, 335, W, ID_WISH);
    btn(TR(L"Kolor cyfr", L"Digit colour"), X, 377, 146, 30, ID_CD); btn(TR(L"Kolor napisów", L"Text colour"), X + 154, 377, 146, 30, ID_CA);
    btn(TR(L"Przezroczyste tło", L"Transparent"), X, 415, 166, 30, ID_TR); btn(TR(L"Kolor tła", L"Background"), X + 172, 415, 128, 30, ID_CB); EnableWindow(GetDlgItem(g_wnd, ID_CB), !c.transparent);
    // karta 3: polnoc i czas
    auto side = [&](const wchar_t* t, int x, int y, int w) { SendMessageW(ctl(L"STATIC", t, SS_LEFT | SS_NOPREFIX, x, y + 7, w, 16, -1), WM_SETFONT, (WPARAM)g_small, TRUE); };
    side(TR(L"Serwer NTP", L"NTP server"), X, 505, 72); HWND np = combo(X + 76, 505, 224, ID_NTP, CBS_DROPDOWN); SendMessageW(np, CB_ADDSTRING, 0, (LPARAM)TR(L"Auto (kilka serwerów)", L"Auto (several servers)")); for (auto h : NTP_LIST) SendMessageW(np, CB_ADDSTRING, 0, (LPARAM)h);
    SetWindowTextW(np, c.ntp.empty() ? TR(L"Auto (kilka serwerów)", L"Auto (several servers)") : c.ntp.c_str());
    side(TR(L"Strefa", L"Time zone"), X, 541, 72); HWND tz = combo(X + 76, 541, 224, ID_TZ); SendMessageW(tz, CB_SETDROPPEDWIDTH, S(400), 0); SendMessageW(tz, CB_SETMINVISIBLE, 14, 0); fillZones(tz);
    btn(TR(L"Konfetti po północy", L"Confetti at midnight"), X, 577, 172, 30, ID_CONF);
    wchar_t o[32]; swprintf(o, 32, L"%g", c.offset); side(TR(L"Przesuń (s)", L"Shift (s)"), X + 174, 577, 64); edit(o, X + 240, 577, 60, ID_OFF);
    // lewa strona
    btn(TR(L"Test: ostatnie 15 s", L"Test: last 15 s"), 478, 398, 166, 36, ID_TEST);
    btn(TR(L"Synchronizacja czasu", L"Time synchronisation"), 16, 456, 640, 56, ID_SYNC);
    // logo
    btn(TR(L"Pokaż logo", L"Show logo"), 27, 579, 118, 30, ID_LON); btn(TR(L"Wczytaj PNG…", L"Load PNG…"), 150, 579, 128, 30, ID_LLOAD);
    lab(TR(L"Rozmiar %", L"Size %"), 296, 562, 116); edit(std::to_wstring(c.logoSize).c_str(), 296, 579, 108, ID_LSIZE, ES_NUMBER, 46); btn(L"−", 350, 582, 25, 24, ID_LMINUS); btn(L"+", 376, 582, 25, 24, ID_LPLUS);
    lab(TR(L"Pozycja", L"Position"), 418, 562, 200); HWND lp = combo(418, 579, 224, ID_LPOS);
    for (auto t : { TR(L"Lewy górny róg", L"Top left"), TR(L"Góra, środek", L"Top centre"), TR(L"Prawy górny róg", L"Top right"), TR(L"Lewa strona", L"Middle left"), TR(L"Środek", L"Centre"), TR(L"Prawa strona", L"Middle right"), TR(L"Lewy dolny róg", L"Bottom left"), TR(L"Dół, środek", L"Bottom centre"), TR(L"Prawy dolny róg", L"Bottom right"), TR(L"Własna (przeciągnij)", L"Custom (drag it)") }) SendMessageW(lp, CB_ADDSTRING, 0, (LPARAM)t);
    SendMessageW(lp, CB_SETCURSEL, c.logoPos, 0);
    btn(TR(L"Postaw kawę", L"Buy me a coffee"), 16, 639, g_en ? 150 : 130, 30, ID_COFFEE); btn(TR(L"O programie", L"About"), g_en ? 176 : 156, 639, 120, 30, ID_ABOUT);
    btn(L"NDI – ndi.video", CX + CW - 52, 20, 58, 26, ID_NDILINK); tip(ID_LSIZE, TR(L"Wysokość logo w procentach wysokości obrazu (3–100).", L"Logo height as a percentage of the picture height (3–100).")); tip(ID_LLOAD, TR(L"Możesz też upuścić plik PNG na okno programu.", L"You can also drop a PNG file onto the window.")); tip(ID_NDILINK, TR(L"NDI® jest zastrzeżonym znakiem towarowym Vizrt NDI AB. Otwiera stronę ndi.video.", L"NDI® is a registered trademark of Vizrt NDI AB. Opens ndi.video."));
    btn(g_dark ? TR(L"Tryb jasny", L"Light mode") : TR(L"Tryb ciemny", L"Dark mode"), 672, 639, 160, 30, ID_THEME);
    HWND lg = combo(840, 639, 160, ID_LANG); SendMessageW(lg, CB_ADDSTRING, 0, (LPARAM)L"Polski"); SendMessageW(lg, CB_ADDSTRING, 0, (LPARAM)L"English"); SendMessageW(lg, CB_SETCURSEL, g_en ? 1 : 0, 0);
    tip(ID_YEAR, TR(L"Auto = najbliższy Nowy Rok. Lat, które minęły, nie ma na liście.", L"Auto = the next New Year. Past years are not listed."));
    tip(ID_TITLE, TR(L"{rok} zamieni się w wybrany rok, np. „DO ROKU {rok}”.", L"{rok} is replaced with the selected year, e.g. \"COUNTDOWN TO {rok}\"."));
    tip(ID_WISH, TR(L"Widoczne od północy przez cały 1 stycznia.", L"Shown from midnight through the whole of January 1."));
    tip(ID_TR, TR(L"Wysyła kanał alfa: pod cyframi widać to, co jest niżej w Resolume lub mikserze.", L"Sends an alpha channel: whatever is below the digits stays visible in Resolume or your mixer."));
    tip(ID_NTP, TR(L"Wybierz serwer albo wpisz własny, np. adres w sieci lokalnej. Gdy nie odpowie, program użyje innych.", L"Pick a server or type your own, e.g. one on the local network. If it does not answer, others are used."));
    tip(ID_TZ, TR(L"Strefa, w której wypada północ. Zmień ją, gdy odliczasz dla innego kraju.", L"The zone whose midnight counts. Change it when counting down for another country."));
    tip(ID_OFF, TR(L"1 = północ wypadnie sekundę wcześniej, -1 = sekundę później. Zwykle zostaw 0.", L"1 = midnight comes one second earlier, -1 = one second later. Normally leave at 0."));
    tip(ID_TEST, TR(L"Odgrywa ostatnie 15 sekund i życzenia. Test widzą też odbiorniki NDI.", L"Plays the last 15 seconds and the greeting. NDI receivers will see the test too."));
}
static void apply() {
    Config c = g_cfg; wstring s = txt(ID_NAME); if (s.find_first_not_of(L' ') != wstring::npos) c.name = s;
    bool bad = !parseRes(txt(ID_RES), c.w, c.h);
    if (bad != g_badRes) { g_badRes = bad; SetDlgItemTextW(g_wnd, ID_LRES, bad ? TR(L"Wpisz np. 1920x1080 (64–7680)", L"Type e.g. 1920x1080 (64–7680)") : TR(L"Rozdzielczość (lub wpisz swoją)", L"Resolution (or type your own)"));
        InvalidateRect(GetDlgItem(g_wnd, ID_LRES), 0, TRUE); InvalidateRect(GetDlgItem(g_wnd, ID_RES), 0, FALSE); }
    int f = _wtoi(txt(ID_FPS).c_str()); if (f > 0) c.fps = f;
    s = txt(ID_FONT); if (!s.empty()) c.font = s;
    { int i = (int)SendDlgItemMessageW(g_wnd, ID_YEAR, CB_GETCURSEL, 0, 0); if (i >= 0) c.year = (int)SendDlgItemMessageW(g_wnd, ID_YEAR, CB_GETITEMDATA, i, 0); }
    s = txt(ID_FONT2); if (!s.empty()) c.font2 = s;
    c.title = txt(ID_TITLE); { int z = _wtoi(txt(ID_TSIZE).c_str()); if (z > 0) c.titleSize = std::max(20, std::min(300, z)); } c.wish = txt(ID_WISH);
    { wstring n; for (wchar_t ch : txt(ID_NTP)) if (ch > 32 && ch < 127) n += ch; if (txt(ID_NTP).compare(0, 4, L"Auto") == 0 || n.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_") != wstring::npos || n.size() > 90) n = L"";
      if (n != c.ntp) { c.ntp = n; EnterCriticalSection(&g_netCs); g_ownNtp = n; LeaveCriticalSection(&g_netCs); g_force = true; }
      int z = (int)SendDlgItemMessageW(g_wnd, ID_TZ, CB_GETCURSEL, 0, 0); DYNAMIC_TIME_ZONE_INFORMATION d; if (z == 0) { c.tz = L""; c.tzOwn = false; } else if (z > 0 && z <= (int)g_zones.size() && findTz(g_zones[z - 1].key, d)) { c.tz = g_zones[z - 1].key; c.tzi = d; c.tzOwn = true; } }
    s = txt(ID_OFF); std::replace(s.begin(), s.end(), L',', L'.'); double o = wcstod(s.c_str(), 0); c.offset = std::isfinite(o) ? std::max(-3600.0, std::min(3600.0, o)) : 0;
    EnterCriticalSection(&g_cs); g_cfg = c; g_cfgVer++; LeaveCriticalSection(&g_cs); saveCfg(c);
}
static void toggleTest() { if (g_testStart) g_testStart = 0; else if (abs(g_realLeft.load()) > 60) g_testStart = (long long)(qpc() * 1e6); }
// ---- pasek stanu czasu: 0 = internet, 1 = w toku / ostatnia proba nieudana, 2 = zegar komputera (czerwony)
struct SyncView { int st = 0; wstring a, b; bool operator!=(const SyncView& o) const { return st != o.st || a != o.a || b != o.b; } };
static SyncView g_sv;
static wstring hhmmss(ULONGLONG ft) {
    SYSTEMTIME l, n; toLocal(g_cfg, ft, l); toLocal(g_cfg, nowFt(), n);
    wchar_t b[64]; if (l.wDay == n.wDay && l.wMonth == n.wMonth) swprintf(b, 64, L"%02d:%02d:%02d", l.wHour, l.wMinute, l.wSecond);
    else swprintf(b, 64, L"%02d.%02d, %02d:%02d:%02d", l.wDay, l.wMonth, l.wHour, l.wMinute, l.wSecond); return b; }
static void syncStatus() {
    SyncView v; wchar_t b[256]; int src = g_netSrc; bool busy = g_syncing;
    if (!src) {
        if (!g_netTried) { v.st = 1; v.a = TR(L"Pobieram czas z internetu…", L"Getting time from the internet…"); v.b = TR(L"Do tego momentu liczę według zegara komputera", L"Using the computer clock until then"); }
        else { v.st = 2; v.a = TR(L"BRAK SYNCHRONIZACJI – ZEGAR KOMPUTERA", L"NOT SYNCED – USING COMPUTER CLOCK");
            if (busy) v.b = TR(L"Próbuję połączyć się z serwerem czasu…", L"Trying to reach a time server…");
            else { swprintf(b, 256, TR(L"Jeszcze nie zsynchronizowano. Sprawdź internet, kolejna próba za %d s", L"Never synced yet. Check the internet, next attempt in %d s"), std::max(0, (int)ceil(g_nextTry - qpc()))); v.b = b; } }
    } else {
        int m = (int)((qpc() - g_lastSync) / 60); wchar_t ago[48];
        if (m < 1) wcscpy(ago, TR(L"przed chwilą", L"just now")); else if (m < 60) swprintf(ago, 48, TR(L"%d min temu", L"%d min ago"), m); else swprintf(ago, 48, TR(L"%d godz. %d min temu", L"%d h %d min ago"), m / 60, m % 60);
        v.st = g_syncFail ? 1 : 0;
        double sd = g_sysDiffMs / 1000.0, ad = fabs(sd); wchar_t df[48]; if (ad < 60) swprintf(df, 48, L"%.2f s", ad); else if (ad < 5400) swprintf(df, 48, L"%d min", (int)(ad / 60 + .5)); else swprintf(df, 48, TR(L"%d godz.", L"%d h"), (int)(ad / 3600 + .5));
        if (ad < 0.1) wcscpy(b, TR(L", zegar komputera zgodny", L", computer clock matches")); else swprintf(b, 256, sd < 0 ? TR(L", zegar komputera spóźnia się o %ls", L", computer clock is %ls slow") : TR(L", zegar komputera śpieszy się o %ls", L", computer clock is %ls fast"), df);
        for (wchar_t* p = b + 1; *p; p++) if (*p == L'.' && !g_en && p[1] >= L'0' && p[1] <= L'9') *p = L',';
        v.a = g_syncFail ? wstring(TR(L"Brak połączenia z serwerem czasu", L"Cannot reach the time server")) : (src == 1 ? TR(L"Czas z internetu (NTP)", L"Internet time (NTP)") : TR(L"Czas z internetu (HTTPS, ±0,5 s)", L"Internet time (HTTPS, ±0.5 s)")) + wstring(b);
        wchar_t hs[96]; EnterCriticalSection(&g_netCs); MultiByteToWideChar(CP_UTF8, 0, g_host, -1, hs, 96); LeaveCriticalSection(&g_netCs);
        if (!g_syncFail && g_ownBad) { v.st = 1; v.a = TR(L"Wybrany serwer nie odpowiada, czas z innego", L"Selected server is not responding, using another"); }
        if (busy) v.a = TR(L"Synchronizuję czas…", L"Syncing time…");
        swprintf(b, 256, g_syncFail ? TR(L"Liczę dalej od synchronizacji o %ls (%ls)", L"Still running from the sync at %ls (%ls)") : TR(L"Ostatnia synchronizacja: %ls (%ls)", L"Last sync: %ls (%ls)"), hhmmss(g_lastSyncFt).c_str(), ago); v.b = b; if (!g_syncFail && hs[0]) v.b += wstring(L", ") + hs; }
    if (v != g_sv) { g_sv = v; HWND h = GetDlgItem(g_wnd, ID_SYNC); SetWindowTextW(h, (v.a + L". " + v.b).c_str()); InvalidateRect(h, 0, FALSE); }
}

static int g_yearsShown = 0;
static void fillYears() {                                  // lista zaczyna sie od najblizszego Nowego Roku wg czasu z internetu
    int& shown = g_yearsShown; int y0 = g_minYear; if (!y0 || y0 == shown) return;
    HWND q = GetDlgItem(g_wnd, ID_YEAR); if (SendMessageW(q, CB_GETDROPPEDSTATE, 0, 0)) return;
    shown = y0; SendMessageW(q, CB_RESETCONTENT, 0, 0); int sel = 0;
    SendMessageW(q, CB_SETITEMDATA, SendMessageW(q, CB_ADDSTRING, 0, (LPARAM)L"Auto"), 0);
    for (int y = y0; y <= y0 + 50; y++) { int i = (int)SendMessageW(q, CB_ADDSTRING, 0, (LPARAM)std::to_wstring(y).c_str()); SendMessageW(q, CB_SETITEMDATA, i, y); if (y == g_cfg.year) sel = i; }
    SendMessageW(q, CB_SETCURSEL, sel, 0);
}

struct NdiView { int st = 0; wstring a, b; bool operator!=(const NdiView& o) const { return st != o.st || a != o.a || b != o.b; } }; static NdiView g_nv; static wstring g_oldBtn;
static void status() {
    { SYSTEMTIME l; toLocal(g_cfg, nowFt() + (LONGLONG)(g_cfg.offset * 1e7), l); wchar_t q[64]; swprintf(q, 64, TR(L"%02d.%02d.%04d  %02d:%02d:%02d", L"%02d/%02d/%04d  %02d:%02d:%02d"), g_en ? l.wMonth : l.wDay, g_en ? l.wDay : l.wMonth, l.wYear, l.wHour, l.wMinute, l.wSecond);
      if (g_clock != q) { g_clock = q; RECT r = { S(CX + 110), S(479), S(CX + CW), S(501) }; InvalidateRect(g_wnd, &r, FALSE); } }
    journalBeat(false); fillYears(); syncStatus(); NdiView v; wchar_t b[256]; bool test = g_testStart != 0; static int prim = -1; if (test) g_testDone = true;
    { int p = g_testDone || g_sv.st == 2; if (p != prim) { prim = p; InvalidateRect(GetDlgItem(g_wnd, ID_TEST), 0, FALSE); } }
    if (g_state == 2) { v.st = 2; v.a = TR(L"NDI nie działa", L"NDI is not running"); v.b = g_noDll ? TR(L"Połóż plik Processing.NDI.Lib.x64.dll obok programu", L"Put Processing.NDI.Lib.x64.dll next to the program") : TR(L"Nie udało się uruchomić NDI, nic nie jest wysyłane", L"Could not start NDI, nothing is being sent"); }
    else if (g_state == 0) { v.st = 1; v.a = TR(L"Uruchamianie…", L"Starting…"); }
    else {
        static wchar_t pc[64] = L""; if (!pc[0]) { DWORD k = 64; if (!GetComputerNameW(pc, &k)) wcscpy(pc, L"PC"); }
        static double slowT = 0; int fp = g_fps10; if (!fp || fp >= g_cfg.fps * 9) slowT = qpc(); bool slow = qpc() - slowT > 3;
        swprintf(b, 256, TR(L"%d×%d  ·  %d,%d kl./s  ·  odbiorniki: %d", L"%d×%d  ·  %d.%d fps  ·  receivers: %d"), g_cfg.w, g_cfg.h, fp / 10, fp % 10, g_conns.load()); v.b = b;
        if (test) { v.st = 1; v.a = g_conns ? TR(L"TEST – widzą go odbiorniki NDI", L"TEST – NDI receivers can see it") : TR(L"TEST na wyjściu NDI", L"TEST on the NDI output"); }
        else if (slow) { v.st = 1; v.a = TR(L"Za mało klatek – zmniejsz rozdzielczość lub klatki/s", L"Too few frames – lower the resolution or FPS"); }
        else if (!g_conns) { v.st = 1; v.a = TR(L"Gotowe, ale nikt jeszcze nie odbiera", L"Ready, but nobody is receiving yet"); v.b = TR(L"Wybierz w odbiorniku źródło NDI: ", L"In your receiver, pick the NDI source: ") + wstring(pc) + L" (" + g_cfg.name + L")"; }
        else v.a = TR(L"Nadaje przez NDI", L"Sending over NDI"); }
    if (v != g_nv) { g_nv = v; RECT r = { S(28), S(390), S(470), S(442) }; InvalidateRect(g_wnd, &r, FALSE); }
    wstring t = test ? TR(L"Zakończ test", L"Stop test") : TR(L"Test: ostatnie 15 s", L"Test: last 15 s"); if (t != g_oldBtn) { SetDlgItemTextW(g_wnd, ID_TEST, t.c_str()); InvalidateRect(GetDlgItem(g_wnd, ID_TEST), 0, FALSE); g_oldBtn = t; }
}
static Bitmap* resImage(int id) {                     // PNG z zasobow
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), RT_RCDATA); if (!r) return nullptr; DWORD n = SizeofResource(0, r);
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, n); memcpy(GlobalLock(m), LockResource(LoadResource(0, r)), n); GlobalUnlock(m);
    IStream* st = nullptr; return CreateStreamOnHGlobal(m, TRUE, &st) == S_OK ? Bitmap::FromStream(st) : nullptr; }
static Bitmap* coffeeIcon() { static Bitmap* b = resImage(102); return b; }          // znaczek buycoffee.to
static void drawNdi(Graphics& g, bool nano, float right, float cy, float h) {          // oficjalny znak NDI: czarny na jasnym, bialy na ciemnym, ksztalt bez zmian
    static Bitmap *a = resImage(106), *b = resImage(107); Bitmap* i = nano ? a : b; if (!i) return; float w = h * i->GetWidth() / i->GetHeight(), v = g_dark ? 1.f : 0.05f;
    ColorMatrix m = {{ {0,0,0,0,0}, {0,0,0,0,0}, {0,0,0,0,0}, {0,0,0,1,0}, {v,v,v,0,1} }}; ImageAttributes at; at.SetColorMatrix(&m); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.DrawImage(i, RectF(right - w, cy - h / 2, w, h), 0, 0, (REAL)i->GetWidth(), (REAL)i->GetHeight(), UnitPixel, &at); }
static void drawSyncIcon(Graphics& g, float cx, float cy, float u, Color c, Color hole, bool alarm) {
    SolidBrush w(c);
    if (alarm) { PointF t[3] = { {cx, cy - 16 * u}, {cx + 18 * u, cy + 14 * u}, {cx - 18 * u, cy + 14 * u} }; g.FillPolygon(&w, t, 3); SolidBrush k(hole);
        g.FillRectangle(&k, cx - 1.8f * u, cy - 6 * u, 3.6f * u, 10 * u); g.FillEllipse(&k, cx - 2.2f * u, cy + 6.5f * u, 4.4f * u, 4.4f * u); return; }
    float R = 11.5f * u; Pen p(c, 2.8f * u);
    for (int i = 0; i < 2; i++) { g.DrawArc(&p, cx - R, cy - R, 2 * R, 2 * R, 200.f + 180 * i, 115.f); GraphicsState st = g.Save(); g.TranslateTransform(cx, cy); g.RotateTransform(315.f + 180 * i);
        PointF a[3] = { {R - 6 * u, 0}, {R + 6 * u, 0}, {R, 8 * u} }; g.FillPolygon(&w, a, 3); g.Restore(st); } }
static void drawButton(DRAWITEMSTRUCT* d) {
    int id = d->CtlID, W = d->rcItem.right, H = d->rcItem.bottom; float u = (float)g_s, fw = (float)W, fh = (float)H; const Theme& t = T();
    bool dn = d->itemState & ODS_SELECTED, dis = d->itemState & ODS_DISABLED, foc = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT), hot = !dis && GetPropW(d->hwndItem, L"hot");
    bool onBg = id == ID_SYNC || id == ID_COFFEE || id == ID_THEME || id == ID_ABOUT || id == ID_A_NDI || id == IDCANCEL, step = id == ID_MINUS || id == ID_PLUS || id == ID_LMINUS || id == ID_LPLUS, tog = id == ID_TR || id == ID_CONF || id == ID_LON; wchar_t s[128]; GetWindowTextW(d->hwndItem, s, 128);
    Buf b(d->hDC, W, H); RECT all = { 0, 0, W, H }; FillRect(b.dc, &all, onBg ? g_brBg : step ? g_brField : g_brCard);
    COLORREF line = foc ? t.accent : t.border; float lw = foc ? 1.6f * u : u;
    if (step) { { Graphics g(b.dc); smooth(g); if (hot || dn || foc) box(g, 0, 0, fw, fh, 4 * u, dn ? t.sel : t.hover, foc ? t.accent : t.hover, u);
            Pen p(col(t.fg), 1.6f * u); float cx = fw / 2, cy = fh / 2, k = 4.5f * u; g.DrawLine(&p, cx - k, cy, cx + k, cy); if (id == ID_PLUS || id == ID_LPLUS) g.DrawLine(&p, cx, cy - k, cx, cy + k); } return; }
    if (tog) { bool on = id == ID_TR ? g_cfg.transparent : id == ID_LON ? g_cfg.logoOn : g_cfg.confetti; float w = 34 * u, h = 18 * u, y = (fh - h) / 2, k = 12 * u;
        { Graphics g(b.dc); smooth(g); if (foc) { GraphicsPath f; roundPath(f, .8f * u, y - 3 * u, w + 4.4f * u, h + 6 * u, 12 * u); Pen p(col(t.accent), 1.4f * u); g.DrawPath(&p, &f); }
          box(g, 3 * u, y, w, h, 9 * u, on ? t.accent : t.field, on ? t.accent : hot ? t.fg : t.muted, 1.2f * u); SolidBrush n(col(on ? t.accentFg : t.muted)); g.FillEllipse(&n, on ? 3 * u + w - k - 3 * u : 6 * u, y + 3 * u, k, k); }
        RECT r = { S(45), 0, W, H }; put(b.dc, g_font, t.fg, s, r); return; }
    if (id == ID_SYNC) { int st = g_sv.st; COLORREF fill = st == 2 ? t.bad : t.card, ic = st == 2 ? RGB(255,255,255) : st == 1 ? t.warn : t.ok, a = st == 2 ? RGB(255,255,255) : t.fg, m = st == 2 ? RGB(255,255,255) : t.muted;
        float bw = 104 * u, bx = fw - bw - 12 * u, bh = 32 * u, by = (fh - bh) / 2;
        { Graphics g(b.dc); smooth(g); box(g, 0, 0, fw, fh, 8 * u, fill, st == 2 ? t.bad : t.border, u); drawSyncIcon(g, 32 * u, fh / 2, u, col(ic), col(fill), st == 2);
          box(g, bx, by, bw, bh, 5 * u, st == 2 ? (hot || dn ? RGB(255,222,224) : RGB(255,255,255)) : dn ? t.sel : hot ? t.hover : t.btn, foc ? (st == 2 ? RGB(255,255,255) : t.accent) : st == 2 ? RGB(255,255,255) : t.border, foc ? 2 * u : u); }
        int R = (int)bx - S(8); RECT r1 = { S(62), S(8), R, S(29) }, r2 = { S(62), S(28), R, S(48) }, r3 = { (int)bx, 0, (int)(bx + bw), H }; put(b.dc, g_bold, a, g_sv.a, r1); put(b.dc, g_font, m, g_sv.b, r2); put(b.dc, st == 2 ? g_bold : g_font, st == 2 ? t.bad : a, TR(L"Synchronizuj", L"Sync now"), r3, DT_CENTER); return; }
    if (id == ID_NDILINK || id == ID_A_NDI) { bool nano = id == ID_NDILINK; Graphics g(b.dc); smooth(g); if (hot || foc || dn) box(g, 0, 0, fw, fh, 5 * u, dn ? t.sel : hot ? t.hover : nano ? t.card : t.bg, foc ? t.accent : t.border, lw);
        drawNdi(g, nano, nano ? fw - 7 * u : fw - 10 * u, fh / 2, (nano ? 16 : 40) * u); return; }
    if (id == ID_ABOUT || id == IDCANCEL || id == ID_LLOAD) { bool pr = id == IDCANCEL; COLORREF c = pr ? t.accent : dn ? t.sel : hot ? t.hover : t.btn;
        { Graphics g(b.dc); smooth(g); box(g, 0, 0, fw, fh, 5 * u, c, foc ? (pr ? t.fg : t.accent) : pr ? c : t.border, lw); } put(b.dc, pr ? g_bold : g_font, pr ? t.accentFg : t.fg, s, all, DT_CENTER); return; }
    if (id == ID_COFFEE) { { Graphics g(b.dc); smooth(g); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); COLORREF c = dn ? RGB(0,48,26) : hot ? RGB(0,90,50) : RGB(0,69,38);
          box(g, 0, 0, fw, fh, fh / 2, c, foc ? t.accent : g_dark ? RGB(20,104,64) : c, foc ? 2 * u : u); if (Bitmap* i = coffeeIcon()) { float z = std::min(20 * u, fh - 6 * u); g.DrawImage(i, RectF(6 * u, (fh - z) / 2, z, z)); } }
        RECT r = { S(33), 0, W - S(8), H }; put(b.dc, g_font, RGB(255,255,255), s, r); return; }
    if (id == ID_TEST) { bool on = g_testStart != 0, prim = !on && !g_testDone && g_sv.st != 2;   // niebieski, dopoki testu nie bylo; przy braku czasu wazniejsza jest synchronizacja
        COLORREF c = on ? t.warn : prim ? t.accent : dn ? t.sel : hot ? t.hover : t.btn;
        { Graphics g(b.dc); smooth(g); box(g, 0, 0, fw, fh, 6 * u, c, foc ? (on || prim ? t.fg : t.accent) : on || prim ? c : t.border, foc ? 2 * u : u);
          if ((on || prim) && (hot || dn)) { GraphicsPath p; roundPath(p, 0, 0, fw, fh, 6 * u); SolidBrush o(dn ? Color(50, 0, 0, 0) : Color(40, 255, 255, 255)); g.FillPath(&o, &p); } }
        put(b.dc, on || prim ? g_bold : g_font, on ? t.warnFg : prim ? t.accentFg : t.fg, s, all, DT_CENTER); return; }
    { Graphics g(b.dc); smooth(g); box(g, 0, 0, fw, fh, 5 * u, dn ? t.sel : hot ? t.hover : t.btn, line, lw);
      if (id == ID_THEME) { float cx = 19 * u, cy = fh / 2; SolidBrush f(col(t.fg)); Pen p(col(t.fg), 1.6f * u);
          if (g_dark) { g.FillEllipse(&f, cx - 3.6f * u, cy - 3.6f * u, 7.2f * u, 7.2f * u); for (int i = 0; i < 8; i++) { float a = i * 0.785398f; g.DrawLine(&p, cx + 5.6f * u * cosf(a), cy + 5.6f * u * sinf(a), cx + 8 * u * cosf(a), cy + 8 * u * sinf(a)); } }
          else { GraphicsPath m; m.AddArc(cx - 7 * u, cy - 7 * u, 14 * u, 14 * u, 310, -260); PointF e; m.GetLastPoint(&e); m.AddBezier(e.X, e.Y, cx - 1 * u, cy + 4 * u, cx - 1.5f * u, cy - 4 * u, cx + 7 * u * cosf(-0.8727f), cy + 7 * u * sinf(-0.8727f)); m.CloseFigure(); g.FillPath(&f, &m); } }
      else { COLORREF c = id == ID_CD ? g_cfg.digits : id == ID_CA ? g_cfg.accent : g_cfg.bg; box(g, 9 * u, (fh - 16 * u) / 2, 16 * u, 16 * u, 4 * u, dis ? t.field : c, dis ? t.border : t.muted, u); } }
    RECT r = { S(34), 0, W - S(6), H }; COLORREF mix = RGB((GetRValue(t.muted) + GetRValue(t.card)) / 2, (GetGValue(t.muted) + GetGValue(t.card)) / 2, (GetBValue(t.muted) + GetBValue(t.card)) / 2);
    put(b.dc, g_font, dis ? mix : t.fg, s, r);
}
static void drawItem(DRAWITEMSTRUCT* d) {                                     // pozycje rozwijanych list
    if (d->itemID == (UINT)-1) return; bool sel = d->itemState & ODS_SELECTED; HBRUSH b = CreateSolidBrush(sel ? T().sel : T().field); FillRect(d->hDC, &d->rcItem, b); DeleteObject(b);
    wchar_t t[256] = L""; SendMessageW(d->hwndItem, CB_GETLBTEXT, d->itemID, (LPARAM)t); RECT r = d->rcItem; r.left += S(10); put(d->hDC, g_font, T().fg, t, r); }
static void paint(HWND h) {
    PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT pv = { S(16), S(16), S(16 + PW), S(16 + PH) }, c; GetClientRect(h, &c); const RECT& q = p.rcPaint;
    auto prev = [&](HDC x) { SetStretchBltMode(x, HALFTONE); SetBrushOrgEx(x, 0, 0, 0); EnterCriticalSection(&g_cs); StretchBlt(x, pv.left, pv.top, pv.right - pv.left, pv.bottom - pv.top, g_prevDC, 0, 0, PW, PH, SRCCOPY); LeaveCriticalSection(&g_cs); };
    if (q.left >= pv.left && q.top >= pv.top && q.right <= pv.right && q.bottom <= pv.bottom) prev(d);
    else { Buf b(d, c.right, c.bottom); FillRect(b.dc, &c, g_brBg); const Theme& t = T(); float u = (float)g_s;
        { Graphics g(b.dc); smooth(g); auto card = [&](float x, float y, float w, float H) { box(g, x * u, y * u, w * u, H * u, 8 * u, t.card, t.border, u); };
          card(672, 16, 328, 148); card(672, 176, 328, 283); card(672, 471, 328, 156); card(16, 388, 640, 56); card(16, 524, 640, 103); box(g, 15 * u, 15 * u, 642 * u, 362 * u, 2 * u, t.border, t.border, u);
          SolidBrush dot(col(g_nv.st == 0 ? t.ok : g_nv.st == 1 ? t.warn : t.badText)); g.FillEllipse(&dot, 42 * u, 410 * u, 12 * u, 12 * u); HWND f = GetFocus();
          for (auto& e : g_frames) { bool on = f && f == GetDlgItem(h, e.id); box(g, (float)e.r.left, (float)e.r.top, (float)(e.r.right - e.r.left), (float)(e.r.bottom - e.r.top), 5 * u, t.field, on ? t.accent : t.border, on ? 1.6f * u : u); } }
        auto head = [&](const wchar_t* s, int y) { RECT r = { S(CX), S(y), S(CX + CW), S(y + 18) }; put(b.dc, g_bold, t.fg, s, r); };
        { RECT r = { S(30), S(533), S(120), S(551) }; put(b.dc, g_bold, t.fg, L"Logo", r); wstring m = g_logoBad ? g_logoMsg : g_cfg.logoName.empty() ? TR(L"Wczytaj plik PNG, najlepiej z przezroczystym tłem", L"Load a PNG file, ideally with a transparent background") : g_cfg.logoName + (g_cfg.logoOn ? TR(L"  ·  przeciągnij logo na podglądzie, aby je przesunąć", L"  ·  drag the logo in the preview to move it") : TR(L"  ·  wyłączone", L"  ·  off"));
          RECT q = { S(78), S(533), S(642), S(551) }; put(b.dc, g_small, g_logoBad ? t.badText : t.muted, m, q); }
        head(TR(L"Sygnał", L"Signal"), 25); head(TR(L"Wygląd", L"Appearance"), 185); head(TR(L"Północ i czas", L"Midnight and time"), 481);
        { RECT r = { S(CX + 110), S(479), S(CX + CW), S(501) }; put(b.dc, g_bold, g_sv.st == 2 ? t.badText : t.accent, g_clock, r, DT_RIGHT); }
        RECT r1 = { S(78), S(395), S(470), S(416) }, r2 = { S(78), S(416), S(470), S(436) }; put(b.dc, g_bold, t.fg, g_nv.a, r1); put(b.dc, g_font, t.muted, g_nv.b, r2); prev(b.dc); }
    EndPaint(h, &p);
}
// ---- okno "O programie"
static const int AW = 560, AH = 540;
static wstring resText(int id) {
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), RT_RCDATA); if (!r) return L""; int n = (int)SizeofResource(0, r); const char* p = (const char*)LockResource(LoadResource(0, r));
    wstring w(MultiByteToWideChar(CP_UTF8, 0, p, n, 0, 0), 0); MultiByteToWideChar(CP_UTF8, 0, p, n, &w[0], (int)w.size()); return w; }
static void open(HWND h, const wchar_t* url) { ShellExecuteW(h, L"open", url, 0, 0, SW_SHOWNORMAL); }
static LRESULT CALLBACK aboutProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: { g_about = h; HINSTANCE hi = GetModuleHandleW(0);
        auto mk = [&](const wchar_t* cls, const wchar_t* t, DWORD st, int x, int y, int W, int H, int id, HFONT f) { HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | st, S(x), S(y), S(W), S(H), h, (HMENU)(INT_PTR)id, hi, 0); SendMessageW(c, WM_SETFONT, (WPARAM)f, 0); return c; };
        wstring t = resText(g_en ? 104 : 103) + L"\r\n" + TR(L"LICENCJE BIBLIOTEK (oryginał po angielsku)", L"LIBRARY LICENCES") + L"\r\n\r\n" + resText(105);
        HWND e = mk(L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_VSCROLL, 28, 202, AW - 46, 266, ID_A_TERMS, g_small); SendMessageW(e, EM_SETLIMITTEXT, 0, 0); SetWindowTextW(e, t.c_str());
        auto bt = [&](const wchar_t* t, int x, int W, int id) { HWND b = mk(L"BUTTON", t, BS_OWNERDRAW, x, 492, W, 30, id, g_font); SetWindowSubclass(b, hoverProc, 1, 0); return b; };
        bt(TR(L"Postaw kawę", L"Buy me a coffee"), 16, g_en ? 144 : 124, ID_COFFEE); SetWindowSubclass(mk(L"BUTTON", L"NDI – ndi.video", BS_OWNERDRAW, AW - 130, 16, 114, 60, ID_A_NDI, g_font), hoverProc, 1, 0); SetFocus(bt(TR(L"Zamknij", L"Close"), AW - 126, 110, IDCANCEL));
        darkTitle(h); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT c; GetClientRect(h, &c); const Theme& t = T(); { Buf b(d, c.right, c.bottom); FillRect(b.dc, &c, g_brBg); float u = (float)g_s;
        { Graphics g(b.dc); smooth(g); box(g, 16 * u, 192 * u, (AW - 32) * u, 286 * u, 6 * u, t.card, t.border, u); }
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(0), MAKEINTRESOURCEW(1), IMAGE_ICON, S(56), S(56), 0); DrawIconEx(b.dc, S(20), S(20), ic, S(56), S(56), 0, 0, DI_NORMAL); DestroyIcon(ic);
        HFONT big = CreateFontW(-S(20), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        auto line = [&](HFONT f, COLORREF k, const wstring& s, int x, int y, int H) { RECT r = { S(x), S(y), S(y < 80 ? AW - 136 : AW - 16), S(y + H) }; put(b.dc, f, k, s, r); };
        line(big, t.fg, TR(L"Odliczanie do Nowego Roku", L"New Year Countdown"), 92, 18, 30); DeleteObject(big);
        EnterCriticalSection(&g_cs); wstring nv = g_ndiVer; LeaveCriticalSection(&g_cs);
        line(g_font, t.muted, wstring(TR(L"Wersja ", L"Version ")) + APP_VER + (nv.empty() ? L"" : L"  ·  NDI " + nv) + TR(L"  ·  autor: programiki", L"  ·  by programiki"), 92, 50, 20);
        line(g_font, t.fg, TR(L"Pokazuje, ile zostało do Nowego Roku, i wysyła ten obraz przez NDI®.", L"Shows the time left until the New Year and sends the picture over NDI®."), 20, 92, 20);
        line(g_font, t.fg, TR(L"Darmowy. Czas bierze z internetu, a o północy pokazuje życzenia.", L"Free. Takes the time from the internet and shows a greeting at midnight."), 20, 112, 20);
        line(g_small, t.muted, L"NDI® is a registered trademark of Vizrt NDI AB.  ·  ndi.video", 20, 142, 18);
        line(g_bold, t.fg, TR(L"Warunki korzystania i licencje", L"Terms of use and licences"), 20, 168, 20); } EndPaint(h, &p); return 0; }
    case WM_DRAWITEM: drawButton((DRAWITEMSTRUCT*)l); return TRUE;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: SetTextColor((HDC)w, T().fg); SetBkColor((HDC)w, T().card); return (LRESULT)g_brCard;
    case WM_COMMAND: if (HIWORD(w) != BN_CLICKED) return 0; if (LOWORD(w) == IDOK) { HWND f = GetFocus(); wchar_t c[16] = L""; if (f) GetClassNameW(f, c, 16); if (!lstrcmpiW(c, L"Button")) PostMessageW(f, BM_CLICK, 0, 0); return 0; } if (LOWORD(w) == IDCANCEL) DestroyWindow(h); else if (LOWORD(w) == ID_COFFEE) open(h, COFFEE_URL); else if (LOWORD(w) == ID_A_NDI) open(h, NDI_URL); return 0;
    case WM_DESTROY: g_about = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l); }
static void showAbout() {
    if (g_about) { SetForegroundWindow(g_about); return; }
    HINSTANCE hi = GetModuleHandleW(0); static bool reg = false; if (!reg) { WNDCLASSW c = {}; c.lpfnWndProc = aboutProc; c.hInstance = hi; c.lpszClassName = L"OdliczanieNDIAbout"; c.hCursor = LoadCursor(0, IDC_ARROW); c.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassW(&c); reg = true; }
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN; RECT r = { 0, 0, S(AW), S(AH) }, o; AdjustWindowRect(&r, st, FALSE); GetWindowRect(g_wnd, &o); int w = r.right - r.left, h = r.bottom - r.top;
    HWND a = CreateWindowExW(0, L"OdliczanieNDIAbout", TR(L"O programie", L"About"), st, o.left + (o.right - o.left - w) / 2, std::max(0L, o.top + (o.bottom - o.top - h) / 2), w, h, g_wnd, 0, hi, 0); ShowWindow(a, SW_SHOW); }
static void rebuild() {                               // okno budowane od nowa (jezyk, motyw)
    if (g_about) DestroyWindow(g_about);
    g_init = true; if (g_tip) { DestroyWindow(g_tip); g_tip = nullptr; } while (HWND c = GetWindow(g_wnd, GW_CHILD)) DestroyWindow(c);
    g_yearsShown = 0; g_oldBtn = L""; g_nv = NdiView(); g_sv = SyncView(); g_sv.st = 1; SetWindowTextW(g_wnd, TR(L"Odliczanie do Nowego Roku", L"New Year Countdown"));
    build(); status(); g_init = false; RedrawWindow(g_wnd, 0, 0, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
static void switchLang(bool en) {
    if (en == g_en) return;
    KillTimer(g_wnd, 1); apply(); g_en = en;
    EnterCriticalSection(&g_cs);                      // domyslne napisy tlumaczymy, wlasnych nie ruszamy
    if (g_cfg.title == (en ? TITLE_PL : TITLE_EN)) g_cfg.title = en ? TITLE_EN : TITLE_PL;
    if (g_cfg.wish == (en ? WISH_PL : WISH_EN)) g_cfg.wish = en ? WISH_EN : WISH_PL;
    g_cfgVer++; LeaveCriticalSection(&g_cs); saveCfg(g_cfg); rebuild(); SetFocus(GetDlgItem(g_wnd, ID_LANG));
}
static void switchTheme() { KillTimer(g_wnd, 1); g_dark = !g_dark; g_themeSet = true; apply(); applyTheme(); rebuild(); SetFocus(GetDlgItem(g_wnd, ID_THEME)); }
static void logoRow() { RECT r = { S(16), S(524), S(656), S(562) }; InvalidateRect(g_wnd, &r, FALSE); InvalidateRect(GetDlgItem(g_wnd, ID_LON), 0, FALSE); }
static void logoSet(void (*f)(Config&, int), int v) { if (g_logoBad) { g_logoBad = false; logoRow(); } EnterCriticalSection(&g_cs); f(g_cfg, v); g_logoVer++; LeaveCriticalSection(&g_cs); }
static void loadLogo(HWND h, wstring path) {
    if (path.empty()) { wchar_t b[MAX_PATH * 4] = L""; OPENFILENAMEW o = { sizeof o }; o.hwndOwner = h; o.lpstrFilter = TR(L"Obraz PNG (*.png)\0*.png\0", L"PNG image (*.png)\0*.png\0"); o.lpstrFile = b; o.nMaxFile = MAX_PATH * 4; o.lpstrTitle = TR(L"Wybierz logo", L"Choose a logo"); o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (!GetOpenFileNameW(&o)) return; path = b; }
    Bitmap* t = loadPng(path); g_logoBad = !t || !CopyFileW(path.c_str(), (g_dir + L"\\logo.png").c_str(), FALSE);       // kopia: logo zostaje, nawet gdy oryginal zniknie
    if (g_logoBad) g_logoMsg = t ? TR(L"Nie udało się zapisać kopii logo", L"Could not save a copy of the logo") : TR(L"Nie udało się wczytać. Wybierz poprawny plik PNG", L"Could not load it. Choose a valid PNG file");
    else { SetFileAttributesW((g_dir + L"\\logo.png").c_str(), FILE_ATTRIBUTE_NORMAL); size_t i = path.find_last_of(L"\\/"); wstring n = i == wstring::npos ? path : path.substr(i + 1); EnterCriticalSection(&g_cs); g_cfg.logoName = n; g_cfg.logoOn = true; g_cfg.logoRev++; g_logoVer++; LeaveCriticalSection(&g_cs); saveCfg(g_cfg); }
    delete t; logoRow(); }
static bool overLogo(HWND h, POINT p, double& fx, double& fy) {      // punkt w oknie -> 0..1 obrazu; czy na logo
    float s = std::min((float)PW / g_cfg.w, (float)PH / g_cfg.h), w = g_cfg.w * s, H = g_cfg.h * s; fx = (p.x / g_s - 16 - (PW - w) / 2) / w; fy = (p.y / g_s - 16 - (PH - H) / 2) / H;
    EnterCriticalSection(&g_cs); float r[4]; memcpy(r, g_logoRc, sizeof r); LeaveCriticalSection(&g_cs); return r[2] > 0 && fx >= r[0] && fx <= r[0] + r[2] && fy >= r[1] && fy <= r[1] + r[3]; }
static bool confirmClose(HWND h) {
    const wchar_t *cap = TR(L"Odliczanie do Nowego Roku", L"New Year Countdown"), *q = TR(L"Odliczanie jest teraz odbierane", L"The countdown is being received right now"); wchar_t b[256];
    swprintf(b, 256, TR(L"Liczba odbiorników: %d. Po zamknięciu programu stracą obraz.", L"Receivers: %d. They will lose the picture when the program closes."), g_conns.load());
    if (HMODULE m = GetModuleHandleW(L"comctl32.dll")) if (auto f = (HRESULT(WINAPI*)(const TASKDIALOGCONFIG*, int*, int*, BOOL*))(void*)GetProcAddress(m, "TaskDialogIndirect")) {
        TASKDIALOG_BUTTON k[2] = { {101, TR(L"Nadawaj dalej", L"Keep sending")}, {102, TR(L"Zamknij program", L"Close the program")} }; TASKDIALOGCONFIG c = {}; c.cbSize = sizeof c; c.hwndParent = h; c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        c.pszWindowTitle = cap; c.pszMainIcon = TD_WARNING_ICON; c.pszMainInstruction = q; c.pszContent = b; c.cButtons = 2; c.pButtons = k; c.nDefaultButton = 101; int r = 0;
        if (f(&c, &r, 0, 0) == S_OK) return r == 102; }
    return MessageBoxW(h, (wstring(q) + L"\n\n" + b + L"\n\n" + TR(L"Zamknąć program?", L"Close the program?")).c_str(), cap, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_APP: { RECT r = { S(16), S(16), S(16 + PW), S(16 + PH) }; InvalidateRect(h, &r, FALSE); status(); return 0; }
    case WM_APP + 1: switchLang(w != 0); return 0;
    case WM_APP + 2: switchTheme(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(h); return 0;
    case WM_MEASUREITEM: ((MEASUREITEMSTRUCT*)l)->itemHeight = S(24); return TRUE;
    case WM_DRAWITEM: { auto* d = (DRAWITEMSTRUCT*)l; if (d->CtlType == ODT_COMBOBOX) drawItem(d); else drawButton(d); return TRUE; }
    case WM_DROPFILES: { wchar_t b[MAX_PATH * 4] = L""; DragQueryFileW((HDROP)w, 0, b, MAX_PATH * 4); DragFinish((HDROP)w); if (b[0]) loadLogo(h, b); return 0; }
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT && (HWND)w == h) { POINT p; GetCursorPos(&p); ScreenToClient(h, &p); double x, y; if (g_drag || overLogo(h, p, x, y)) { SetCursor(LoadCursor(0, IDC_SIZEALL)); return TRUE; } } break;
    case WM_MOUSEMOVE: if (g_drag) { POINT p = { (short)LOWORD(l), (short)HIWORD(l) }; double x, y; overLogo(h, p, x, y); EnterCriticalSection(&g_cs); double hw = g_logoRc[2] / 2, hh = g_logoRc[3] / 2;
            g_cfg.logoPos = 9; g_cfg.lx = std::max(hw, std::min(1 - hw, x + g_dx)); g_cfg.ly = std::max(hh, std::min(1 - hh, y + g_dy)); g_logoVer++; LeaveCriticalSection(&g_cs); } return 0;
    case WM_LBUTTONUP: if (g_drag) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (g_drag) { g_drag = false; SendDlgItemMessageW(h, ID_LPOS, CB_SETCURSEL, g_cfg.logoPos, 0); InvalidateRect(GetDlgItem(h, ID_LPOS), 0, FALSE); saveCfg(g_cfg); } return 0;
    case WM_LBUTTONDOWN: { POINT p = { (short)LOWORD(l), (short)HIWORD(l) }; { double x, y; if (overLogo(h, p, x, y)) { g_dx = g_logoRc[0] + g_logoRc[2] / 2 - x; g_dy = g_logoRc[1] + g_logoRc[3] / 2 - y; SetFocus(h); g_drag = true; SetCapture(h); SetCursor(LoadCursor(0, IDC_SIZEALL)); return 0; } } for (auto& f : g_frames) if (PtInRect(&f.r, p)) { SetFocus(GetDlgItem(h, f.id)); return 0; } SetFocus(h); return 0; }
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)w, GetDlgCtrlID((HWND)l) == ID_LRES && g_badRes ? T().badText : T().muted); SetBkColor((HDC)w, T().card); return (LRESULT)g_brCard;
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: SetTextColor((HDC)w, T().fg); SetBkColor((HDC)w, T().field); return (LRESULT)g_brField;
    case WM_COMMAND: { if (g_init) return 0; int id = LOWORD(w), n = HIWORD(w);
        if (n == EN_SETFOCUS || n == EN_KILLFOCUS) for (auto& f : g_frames) if (f.id == id) InvalidateRect(h, &f.r, FALSE);
        if (n == EN_KILLFOCUS && (id == ID_TSIZE || id == ID_OFF || id == ID_NAME)) {     // po wyjsciu z pola widac wartosc naprawde uzyta
            KillTimer(h, 1); apply(); wchar_t b[64]; swprintf(b, 64, L"%g", g_cfg.offset); wstring v = id == ID_TSIZE ? std::to_wstring(g_cfg.titleSize) : id == ID_OFF ? wstring(b) : g_cfg.name;
            if (v != txt(id)) { SetDlgItemTextW(h, id, v.c_str()); KillTimer(h, 1); } return 0; }
        if ((id == ID_MINUS || id == ID_PLUS) && (n == BN_CLICKED || n == BN_DOUBLECLICKED)) { int z = _wtoi(txt(ID_TSIZE).c_str()); z = std::max(20, std::min(300, z + (id == ID_PLUS ? 5 : -5))); SetDlgItemTextW(h, ID_TSIZE, std::to_wstring(z).c_str()); return 0; }
        if ((id == ID_LMINUS || id == ID_LPLUS) && (n == BN_CLICKED || n == BN_DOUBLECLICKED)) { SetDlgItemTextW(h, ID_LSIZE, std::to_wstring(std::max(3, std::min(100, g_cfg.logoSize + (id == ID_LPLUS ? 1 : -1)))).c_str()); return 0; }
        if (id == ID_LSIZE && n == EN_CHANGE) { int z = _wtoi(txt(ID_LSIZE).c_str()); if (z > 0) { logoSet([](Config& c, int v) { c.logoSize = std::max(3, std::min(100, v)); }, z); SetTimer(h, 1, 800, 0); } return 0; }
        if (id == ID_LSIZE && n == EN_KILLFOCUS) { wstring v = std::to_wstring(g_cfg.logoSize); if (v != txt(id)) SetDlgItemTextW(h, id, v.c_str()); return 0; }
        if (id == ID_LPOS && n == CBN_SELCHANGE) { logoSet([](Config& c, int v) { c.logoPos = v; }, (int)SendMessageW((HWND)l, CB_GETCURSEL, 0, 0)); saveCfg(g_cfg); return 0; }
        if (id == ID_LLOAD && n == BN_CLICKED) { loadLogo(h, L""); return 0; }
        if (id == ID_LON && (n == BN_CLICKED || n == BN_DOUBLECLICKED)) { if (g_cfg.logoName.empty()) loadLogo(h, L""); else { logoSet([](Config& c, int) { c.logoOn = !c.logoOn; }, 0); saveCfg(g_cfg); logoRow(); } return 0; }
        if (id == ID_COFFEE && n == BN_CLICKED) { ShellExecuteW(h, L"open", COFFEE_URL, 0, 0, SW_SHOWNORMAL); return 0; }
        if (id == IDOK && !l) { HWND f = GetFocus(); wchar_t c[16] = L""; if (f) GetClassNameW(f, c, 16); if (!lstrcmpiW(c, L"Button")) PostMessageW(f, BM_CLICK, 0, 0); return 0; }
        if (id == ID_ABOUT && n == BN_CLICKED) { showAbout(); return 0; }
        if (id == ID_NDILINK && n == BN_CLICKED) { open(h, NDI_URL); return 0; }
        if (id == ID_THEME && n == BN_CLICKED) { PostMessageW(h, WM_APP + 2, 0, 0); return 0; }
        if (id == ID_LANG && n == CBN_SELCHANGE) { PostMessageW(h, WM_APP + 1, SendMessageW((HWND)l, CB_GETCURSEL, 0, 0) == 1, 0); return 0; }
        if (id == ID_SYNC && n == BN_CLICKED) { if (!g_syncing) g_force = true; return 0; }
        if (id == ID_TEST && n == BN_CLICKED) { toggleTest(); status(); return 0; }
        if ((id == ID_CD || id == ID_CA || id == ID_CB) && n == BN_CLICKED) { static COLORREF cust[16]; COLORREF& t = id == ID_CD ? g_cfg.digits : id == ID_CA ? g_cfg.accent : g_cfg.bg;
            CHOOSECOLORW cc = { sizeof cc }; cc.hwndOwner = h; cc.lpCustColors = cust; cc.rgbResult = t; cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&cc)) { EnterCriticalSection(&g_cs); t = cc.rgbResult; LeaveCriticalSection(&g_cs); InvalidateRect(GetDlgItem(h, id), 0, FALSE); apply(); } return 0; }
        if ((id == ID_TR || id == ID_CONF) && (n == BN_CLICKED || n == BN_DOUBLECLICKED)) { EnterCriticalSection(&g_cs); bool& v = id == ID_TR ? g_cfg.transparent : g_cfg.confetti; v = !v; LeaveCriticalSection(&g_cs);
            InvalidateRect((HWND)l, 0, FALSE); EnableWindow(GetDlgItem(h, ID_CB), !g_cfg.transparent); InvalidateRect(GetDlgItem(h, ID_CB), 0, FALSE); apply(); return 0; }
        if ((n == EN_CHANGE && (id == ID_NAME || id == ID_TITLE || id == ID_WISH || id == ID_OFF)) || (id == ID_RES && (n == CBN_EDITCHANGE || n == CBN_SELCHANGE)) || ((id == ID_FPS || id == ID_FONT || id == ID_FONT2 || id == ID_YEAR || id == ID_TZ || id == ID_NTP) && n == CBN_SELCHANGE))
            SetTimer(h, 1, 800, 0);                         // zastosuj chwile po zakonczeniu pisania
        if (id == ID_NTP && n == CBN_EDITCHANGE) SetTimer(h, 1, 2000, 0);       // nie pytamy serwera o kazda wpisana litere
        if (id == ID_NTP && n == CBN_KILLFOCUS) { KillTimer(h, 1); apply(); if (g_cfg.ntp.empty()) SetDlgItemTextW(h, id, TR(L"Auto (kilka serwerów)", L"Auto (several servers)")); InvalidateRect((HWND)l, 0, FALSE); return 0; }
        if (id == ID_TSIZE && n == EN_CHANGE) SetTimer(h, 1, 200, 0);
        return 0; }
    case WM_TIMER: KillTimer(h, 1); apply(); return 0;
    case WM_CLOSE: if (g_conns > 0 && !confirmClose(h)) return 0;
        DestroyWindow(h); return 0;
    case WM_ENDSESSION: if (w) DeleteFileW(g_mark.c_str()); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR cmd, int show) {
    CreateMutexW(0, TRUE, L"OdliczanieNDI_v1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { HWND o = FindWindowW(L"OdliczanieNDI", 0); if (o) { ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; }
    wchar_t* p; if (SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, 0, &p) == S_OK) g_dir = p; g_dir += L"\\OdliczanieNDI"; CreateDirectoryW(g_dir.c_str(), 0); g_ini = g_dir + L"\\ustawienia.ini";
    journalStart(); journalBeat(true);
#ifdef TEST_CRASH
    CreateThread(0, 0, [](void*) -> DWORD { Sleep(6000); *(volatile int*)0 = 1; return 0; }, 0, 0, 0);
#endif
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_STANDARD_CLASSES | ICC_UPDOWN_CLASS }; InitCommonControlsEx(&ic);
    GdiplusStartupInput gi; ULONG_PTR tok; GdiplusStartup(&tok, &gi, 0); InitializeCriticalSection(&g_cs); InitializeCriticalSection(&g_netCs); loadCfg();
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);  // komputer nie usnie przed polnoca
    { HDC d = GetDC(0); g_s = GetDeviceCaps(d, LOGPIXELSX) / 96.0; g_prevDC = CreateCompatibleDC(d); ReleaseDC(0, d);
      RECT wa; if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) g_s = std::max(0.7, std::min(g_s, std::min((wa.bottom - wa.top - GetSystemMetrics(SM_CYCAPTION) - 16) / (double)WH, (wa.right - wa.left - 16) / (double)WW)));
      BITMAPINFO b = {}; b.bmiHeader = { sizeof(BITMAPINFOHEADER), PW, -PH, 1, 32, BI_RGB }; g_prev = CreateDIBSection(g_prevDC, &b, 0, &g_prevBits, 0, 0); SelectObject(g_prevDC, g_prev); }
    g_font = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); g_small = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); g_bold = CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    WNDCLASSW wc = {}; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.lpszClassName = L"OdliczanieNDI"; wc.hbrBackground = nullptr; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassW(&wc);
    DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN; RECT r = { 0, 0, S(WW), S(WH) }; AdjustWindowRect(&r, st, FALSE);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, TR(L"Odliczanie do Nowego Roku", L"New Year Countdown"), st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, 0, 0, hi, 0);
    DragAcceptFiles(g_wnd, TRUE); applyTheme(); build(); status(); g_init = false; ShowWindow(g_wnd, show);
    if (wcsstr(cmd, L"/test")) toggleTest();
    HANDLE t = CreateThread(0, 0, renderThread, 0, 0, 0);
    HANDLE tt = CreateThread(0, 0, timeThread, 0, 0, 0);
    MSG m; while (GetMessageW(&m, 0, 0, 0) > 0) if (!IsDialogMessageW(g_about && (m.hwnd == g_about || IsChild(g_about, m.hwnd)) ? g_about : g_wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    g_quit = true; WaitForSingleObject(t, 3000); WaitForSingleObject(tt, 300); DeleteFileW(g_mark.c_str()); return 0;
}
