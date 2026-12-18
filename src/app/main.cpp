// Dawn of War IV trainer - window (Win32). Finds the game, loads the agent DLL into it and
// talks to it through shared memory. Numpad hotkeys are polled; nothing else is read.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <math.h>
#include "../shared.h"

#define VERSION_W L"1.3.0"
#define VERSION_A "1.3.0"
#define GITHUB_USER L"Marabunta159"
#define REPO_URL L"https://github.com/Marabunta159/dow4-trainer"
#define IDR_AGENT 101

// ---------------------------------------------------------------- options
enum Kind { TOGGLE, VALUE, LOCK };
struct Option {
    int opt; const char* key; const wchar_t* hk; bool ctrl; Kind kind;
    double def, lo, hi; int dec; int resType;
    const wchar_t* en; const wchar_t* de;
};
struct Group { const wchar_t* en; const wchar_t* de; int first, count; };
static Option OPTS[] = {
    { O_LOCKREQ,  "lockReq",     L"1", false, LOCK,  10000, 0, 9999999, 0, 0, L"Requisition", L"Anforderung" },
    { O_LOCKPOW,  "lockPow",     L"2", false, LOCK,  5000, 0, 999999, 0, 1, L"Power", L"Energie" },
    { O_LOCKCP,   "lockCp",      L"3", false, LOCK,  50, 0, 9999, 0, 6, L"Command points", L"Kommandopunkte" },
    { O_INCOME,   "incomeMult",  L"4", false, VALUE, 3.0, 0.1, 100, 1, 0, L"Income ×", L"Einkommen ×" },
    { O_INFPOP,   "infPop",      L"5", false, TOGGLE, 0, 0, 0, 0, 0, L"Unlimited population", L"Unbegrenzte Bevölkerung" },
    { O_GOD,      "god",         L"6", false, TOGGLE, 0, 0, 0, 0, 0, L"God mode", L"Gottmodus" },
    { O_OHK,      "ohk",         L"7", false, TOGGLE, 0, 0, 0, 0, 0, L"One-hit kills", L"One-Hit-Kills" },
    { O_DMG,      "dmgMult",     L"8", false, VALUE, 3.0, 0.1, 100, 1, 0, L"Damage ×", L"Schaden ×" },
    { O_DEF,      "defMult",     L"9", false, VALUE, 3.0, 1.0, 100, 1, 0, L"Defense ×", L"Verteidigung ×" },
    { O_NOCD,     "noCooldown",  L"-", false, TOGGLE, 0, 0, 0, 0, 0, L"No cooldowns (abilities & stratagems)", L"Keine Abklingzeiten (Fähigkeiten & Strategeme)" },
    { O_XP,       "xpMult",      L"7", true, VALUE, 5.0, 0.1, 100, 1, 0, L"Unit XP ×", L"Einheiten-XP ×" },
    { O_VET,      "vetLevel",    L"8", true, VALUE, 10, 1, 10, 0, 0, L"Veterancy level of new units", L"Veteranenstufe neuer Einheiten" },
    { O_VETSET,   "vetSetLevel", L"9", true, VALUE, 10, 1, 10, 0, 0, L"Veterancy level of units on the map", L"Veteranenstufe vorhandener Einheiten" },
    { O_BUILD,    "instantBuild",    L"0", false, TOGGLE, 0, 0, 0, 0, 0, L"Instant construction", L"Sofort bauen" },
    { O_PROD,     "instantProd",     L".", false, TOGGLE, 0, 0, 0, 0, 0, L"Instant recruit & upgrades", L"Sofort rekrutieren & aufrüsten" },
    { O_RESEARCH, "instantResearch", L"+", false, TOGGLE, 0, 0, 0, 0, 0, L"Instant research", L"Sofort forschen" },
    { O_AIEMPTY,  "aiEmpty",     L"1", true, TOGGLE, 0, 0, 0, 0, 0, L"Empty AI resources", L"KI-Ressourcen leeren" },
    { O_AIINCOME, "aiIncomeMult",L"2", true, VALUE, 0.5, 0.0, 100, 2, 0, L"AI income ×", L"KI-Einkommen ×" },
    { O_SPEED,    "speed",       L"3", true, VALUE, 2.0, 0.1, 10, 1, 0, L"Game speed ×", L"Spielgeschwindigkeit ×" },
    { O_FREEZE,   "freeze",      L"4", true, TOGGLE, 0, 0, 0, 0, 0, L"Freeze enemies", L"Gegner einfrieren" },
    { O_REVEAL,   "revealMap",   L"5", true, TOGGLE, 0, 0, 0, 0, 0, L"Reveal map (no fog of war)", L"Karte aufdecken (kein Nebel)" },
    { O_CAPTURE,  "captureMult", L"6", true, VALUE, 10.0, 1.0, 100, 1, 0, L"Capture speed ×", L"Einnehmen ×" },
};
static const int NOPT = sizeof OPTS / sizeof OPTS[0];
static Group GROUPS[] = {
    { L"Resources", L"Ressourcen", 0, 5 }, { L"Combat", L"Kampf", 5, 8 },
    { L"Build & research", L"Bauen & Forschen", 13, 3 }, { L"AI, map & game", L"KI, Karte & Spiel", 16, 6 },
};
static int vkOf(const wchar_t* hk) {
    if (hk[0] >= L'0' && hk[0] <= L'9') return VK_NUMPAD0 + (hk[0] - L'0');
    return hk[0] == L'.' ? VK_DECIMAL : hk[0] == L'+' ? VK_ADD : VK_SUBTRACT;
}

// ---------------------------------------------------------------- texts
static bool g_de;
#define T(en, de) (g_de ? de : en)

// ---------------------------------------------------------------- state
static HWND g_wnd;
static Shared* g_sh;                       // mapping of the running game, or null
static volatile int g_state;               // 0 starting, 1 no game, 2 waiting/injecting, 3 attached, 4 old agent
static wchar_t g_err[160];
static bool g_on[O_COUNT];
static double g_val[O_COUNT];
// Some factions have their own resource where the others have a common one: Orks have WAAAGH! instead of command
// points, Necrons have Dominion instead of requisition. The row of that option then shows and edits the value of
// the faction that is being played (the agent reports it; between battles the rows keep the last faction).
static const int FACTION_ORK = 2, FACTION_NECRON = 3;
struct Alt { int opt, faction; const char* key; double val, lo, hi; const wchar_t* en; const wchar_t* de; };
enum { ALT_WAAAGH, ALT_DOMINION };
static Alt ALTS[] = {
    { O_LOCKCP,  FACTION_ORK,    "lockWaaagh",   100, 0, 9999,  L"WAAAGH! (Orks)",     L"WAAAGH! (Orks)" },
    { O_LOCKREQ, FACTION_NECRON, "lockDominion", 500, 0, 99999, L"Dominion (Necrons)", L"Herrschaft (Necrons)" },
};
static int g_faction = -1;
static bool g_campaign;                    // campaign map: Num 1 holds requisition there, for every faction
static Alt* altOf(int i) {
    for (auto& a : ALTS) if (a.opt == OPTS[i].opt && a.faction == g_faction && !(g_campaign && a.opt == O_LOCKREQ)) return &a;
    return nullptr;
}
static double& valOf(int i) { Alt* a = altOf(i); return a ? a->val : g_val[OPTS[i].opt]; }
static double loOf(int i) { Alt* a = altOf(i); return a ? a->lo : OPTS[i].lo; }
static double hiOf(int i) { Alt* a = altOf(i); return a ? a->hi : OPTS[i].hi; }
static const wchar_t* labelOf(int i) { Alt* a = altOf(i); return a ? T(a->en, a->de) : T(OPTS[i].en, OPTS[i].de); }
static bool g_hotkeys = true;
static wchar_t g_note[128];
static wchar_t g_updTag[32];
static CRITICAL_SECTION g_lock;

// ---------------------------------------------------------------- settings (%APPDATA%\DoW4Trainer\settings.json)
static void settingsPath(wchar_t* out) {
    wchar_t* app = nullptr; SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &app);
    swprintf_s(out, MAX_PATH, L"%s\\DoW4Trainer", app); CoTaskMemFree(app);
    CreateDirectoryW(out, nullptr); wcscat_s(out, MAX_PATH, L"\\settings.json");
}
static void loadSettings() {
    for (auto& o : OPTS) g_val[o.opt] = o.def;
    wchar_t p[MAX_PATH]; settingsPath(p);
    FILE* f; if (_wfopen_s(&f, p, L"rb") || !f) return;
    char buf[8192]; size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f);
    auto num = [&](const char* key, double lo, double hi, double* out) {
        char k[64]; sprintf_s(k, "\"%s\"", key);
        char* s = strstr(buf, k); if (!s) return; s = strchr(s + strlen(k), ':'); if (!s) return;
        double v = atof(s + 1); if (v >= lo && v <= hi) *out = v;
    };
    for (auto& o : OPTS) num(o.key, o.lo, o.hi, &g_val[o.opt]);
    for (auto& a : ALTS) num(a.key, a.lo, a.hi, &a.val);
    char* l = strstr(buf, "\"language\""); if (l && strstr(l, "\"de\"") && strstr(l, "\"de\"") - l < 20) g_de = true;
}
static void saveSettings() {
    wchar_t p[MAX_PATH]; settingsPath(p);
    FILE* f; if (_wfopen_s(&f, p, L"wb") || !f) return;
    fprintf(f, "{\n");
    for (auto& o : OPTS) if (o.kind != TOGGLE) fprintf(f, " \"%s\": %.*f,\n", o.key, o.dec, g_val[o.opt]);
    for (auto& a : ALTS) fprintf(f, " \"%s\": %.0f,\n", a.key, a.val);
    fprintf(f, " \"language\": \"%s\"\n}\n", g_de ? "de" : "en");
    fclose(f);
}

// ---------------------------------------------------------------- talking to the agent
static void pushConfig() {                 // copy the window state into shared memory
    EnterCriticalSection(&g_lock);
    if (g_sh) {
        for (auto& o : OPTS) { g_sh->val[o.opt] = (float)g_val[o.opt]; g_sh->on[o.opt] = g_on[o.opt]; }
        g_sh->campaignLock = g_on[O_LOCKREQ] ? (int)g_val[O_LOCKREQ] : -1;
        g_sh->waaaghVal = (float)ALTS[ALT_WAAAGH].val; g_sh->dominionVal = (float)ALTS[ALT_DOMINION].val;
        g_sh->exeBeat = GetTickCount();
    }
    LeaveCriticalSection(&g_lock);
}
static void setRes(int type, double v) {
    EnterCriticalSection(&g_lock);
    if (g_sh) { uint32_t w = g_sh->cmdWrite; g_sh->cmd[w % 16] = { type, (float)v }; MemoryBarrier(); g_sh->cmdWrite = w + 1; }
    LeaveCriticalSection(&g_lock);
}

static DWORD findGame() {
    DWORD pid = 0; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e = { sizeof e };
    for (BOOL ok = Process32FirstW(s, &e); ok; ok = Process32NextW(s, &e)) if (!_wcsicmp(e.szExeFile, L"DawnOfWar4.exe")) { pid = e.th32ProcessID; break; }
    CloseHandle(s); return pid;
}
static bool writeAgent(wchar_t* path) {     // embedded agent DLL -> %TEMP%\DoW4Trainer\agent-<version>.dll
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_AGENT), RT_RCDATA); if (!r) return false;
    DWORD size = SizeofResource(nullptr, r); const void* data = LockResource(LoadResource(nullptr, r));
    uint32_t h = 2166136261u; for (DWORD i = 0; i < size; i++) h = (h ^ ((const uint8_t*)data)[i]) * 16777619u;   // FNV-1a: new build, new file
    wchar_t dir[MAX_PATH]; GetTempPathW(MAX_PATH, dir); wcscat_s(dir, L"DoW4Trainer"); CreateDirectoryW(dir, nullptr);
    swprintf_s(path, MAX_PATH, L"%s\\agent-%s-%08x.dll", dir, VERSION_W, h);
    WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExW(path, GetFileExInfoStandard, &a) && a.nFileSizeLow == size) return true;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;   // in use by a running game
    DWORD w; WriteFile(f, data, size, &w, nullptr); CloseHandle(f); return w == size;
}
static bool inject(DWORD pid) {
    wchar_t path[MAX_PATH]; if (!writeAgent(path)) { wcscpy_s(g_err, L"agent"); return false; }
    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!p) { swprintf_s(g_err, L"OpenProcess %lu", GetLastError()); return false; }
    size_t bytes = (wcslen(path) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool ok = mem && WriteProcessMemory(p, mem, path, bytes, nullptr);
    HANDLE t = ok ? CreateRemoteThread(p, nullptr, 0, (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), mem, 0, nullptr) : nullptr;
    if (t) { WaitForSingleObject(t, 15000); CloseHandle(t); }
    if (mem) VirtualFreeEx(p, mem, 0, MEM_RELEASE);
    CloseHandle(p);
    if (!t) swprintf_s(g_err, L"CreateRemoteThread %lu", GetLastError());
    return t != nullptr;
}
static Shared* openShared(DWORD pid, HANDLE* h) {
    wchar_t name[64]; swprintf_s(name, SHM_NAME_FMT, pid);
    *h = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name); if (!*h) return nullptr;
    Shared* s = (Shared*)MapViewOfFile(*h, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!s) { CloseHandle(*h); *h = nullptr; }
    return s;
}
static volatile bool g_quit;
static DWORD WINAPI linkThread(LPVOID) {
    while (!g_quit) {
        DWORD pid = findGame();
        if (!pid) { g_state = 1; Sleep(1500); continue; }
        HANDLE h; Shared* s = openShared(pid, &h);
        if (!s) {
            g_state = 2;
            Sleep(3000);                    // give a freshly started game a moment
            if (findGame() != pid) continue;
            if (!inject(pid)) { Sleep(3000); continue; }
            for (int i = 0; i < 50 && !(s = openShared(pid, &h)); i++) Sleep(200);
            if (!s) { wcscpy_s(g_err, L"agent did not start"); Sleep(3000); continue; }
        }
        if (s->magic == SHM_MAGIC && s->version != SHM_VERSION && s->version >= 4) {   // other agent version: ask it to unload
            s->unload = 1;
            for (int i = 0; i < 50 && s->magic == SHM_MAGIC; i++) Sleep(100);
            UnmapViewOfFile(s); CloseHandle(h); Sleep(500); continue;
        }
        if (s->magic == 0) { UnmapViewOfFile(s); CloseHandle(h); Sleep(500); continue; }    // agent is unloading
        if (s->magic != SHM_MAGIC || s->version != SHM_VERSION) {   // agent of an old trainer version is still loaded
            g_state = 4;
            while (!g_quit && findGame() == pid) Sleep(1000);
            UnmapViewOfFile(s); CloseHandle(h); continue;
        }
        EnterCriticalSection(&g_lock); g_sh = s; LeaveCriticalSection(&g_lock);
        g_state = 3; pushConfig();
        HANDLE proc = OpenProcess(SYNCHRONIZE, FALSE, pid);
        while (!g_quit && proc && WaitForSingleObject(proc, 300) == WAIT_TIMEOUT) {}
        if (proc) CloseHandle(proc);
        EnterCriticalSection(&g_lock); g_sh = nullptr; LeaveCriticalSection(&g_lock);
        UnmapViewOfFile(s); CloseHandle(h);
    }
    return 0;
}

// ---------------------------------------------------------------- update check (plain request, no user data)
static int cmpVersion(const char* a, const char* b) {
    while (*a && !isdigit((unsigned char)*a)) a++; while (*b && !isdigit((unsigned char)*b)) b++;
    for (;;) {
        long x = strtol(a, (char**)&a, 10), y = strtol(b, (char**)&b, 10);
        if (x != y) return x < y ? -1 : 1;
        if (*a != '.' && *b != '.') return 0;
        if (*a == '.') a++; if (*b == '.') b++;
    }
}
static DWORD WINAPI updateThread(LPVOID) {
    HINTERNET s = WinHttpOpen(L"DoW4-Trainer", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/Marabunta159/dow4-trainer/releases/latest", nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    static char buf[65536]; DWORD total = 0;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD got; while (total < sizeof buf - 1 && WinHttpReadData(r, buf + total, sizeof buf - 1 - total, &got) && got) total += got;
    }
    buf[total] = 0;
    if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s);
    char* t = strstr(buf, "\"tag_name\""); if (!t) return 0;
    t = strchr(t + 10, '"'); if (!t) return 0; t++;
    char tag[32] = {}; for (int i = 0; i < 31 && t[i] && t[i] != '"'; i++) tag[i] = t[i];
    if (cmpVersion(tag, VERSION_A) > 0) { MultiByteToWideChar(CP_UTF8, 0, tag, -1, g_updTag, 32); InvalidateRect(g_wnd, nullptr, FALSE); }
    return 0;
}

// ---------------------------------------------------------------- layout and painting
static int g_dpi = 96;
static int S(int v) { return MulDiv(v, g_dpi, 96); }
static const int MARGIN_X = 16, MARGIN_Y = 14, CTRL_H = 26, SPIN_W = 104, BTN_W = 72, WIN_W = 600, ARROW_W = 20;
static HFONT fNormal, fTitle, fMono, fBold;
static COLORREF C_BG = RGB(0x15, 0x17, 0x1a), C_TEXT = RGB(0xd8, 0xda, 0xde), C_GOLD = RGB(0xe8, 0xc1, 0x70), C_SUB = RGB(0x8b, 0x90, 0x99),
                C_HK = RGB(0xc9, 0xa9, 0x5c), C_BOX = RGB(0x22, 0x26, 0x2b), C_FIELD = RGB(0x0f, 0x11, 0x13), C_BORDER = RGB(0x3a, 0x40, 0x49),
                C_BTN = RGB(0x2a, 0x2f, 0x36), C_BTNHOT = RGB(0x34, 0x3a, 0x42), C_ON = RGB(0x2f, 0x6b, 0x3a), C_ONB = RGB(0x3f, 0x8a, 0x4c);
static HBRUSH bBg, bField;

struct Row { int y; HWND btn, edit, up, down; };
static Row g_rows[NOPT];
static int g_groupY[4], g_headerY, g_subY, g_statusY, g_footY, g_clientH;
static HWND g_langBtn, g_offBtn;
static RECT g_linkRect, g_updRect;
static int g_hot = -1;                     // hovered owner-drawn button id

enum { ID_BTN = 1000, ID_EDIT = 2000, ID_UP = 3000, ID_DOWN = 4000, ID_LANG = 5000, ID_OFF = 5001, TIMER_KEYS = 1, TIMER_STATUS = 2 };

static void makeFonts() {
    auto mk = [](int pt, int weight, const wchar_t* face) {
        return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
    };
    HFONT old[] = { fNormal, fTitle, fMono, fBold };
    for (HFONT f : old) if (f) DeleteObject(f);
    fNormal = mk(10, FW_NORMAL, L"Segoe UI"); fTitle = mk(16, FW_SEMIBOLD, L"Segoe UI");
    fMono = mk(10, FW_NORMAL, L"Consolas"); fBold = mk(10, FW_SEMIBOLD, L"Segoe UI");
}
static void fmtVal(int i, wchar_t* out, size_t n) { swprintf_s(out, n, L"%.*f", OPTS[i].dec, valOf(i)); }

static void layout() {
    int y = MARGIN_Y;
    g_headerY = y; y += 30 + 8;
    g_subY = y; y += 18 + 8;
    g_statusY = y; y += 30 + 8;
    int gi = 0;
    for (auto& g : GROUPS) {
        g_groupY[gi++] = y; y += 24 + 4;
        for (int i = g.first; i < g.first + g.count; i++) { g_rows[i].y = y; y += CTRL_H + 4; }
    }
    y += 8; g_footY = y; y += CTRL_H + MARGIN_Y;
    g_clientH = y;
    int colBtn = WIN_W - MARGIN_X - BTN_W, colSpin = colBtn - 10 - SPIN_W;
    for (int i = 0; i < NOPT; i++) {
        Row& r = g_rows[i];
        SetWindowPos(r.btn, nullptr, S(colBtn), S(r.y), S(BTN_W), S(CTRL_H), SWP_NOZORDER);
        if (r.edit) {
            int fh = S(18);
            SetWindowPos(r.edit, nullptr, S(colSpin + 6), S(r.y) + (S(CTRL_H) - fh) / 2, S(SPIN_W - ARROW_W - 8), fh, SWP_NOZORDER);
            SetWindowPos(r.up, nullptr, S(colSpin + SPIN_W - ARROW_W), S(r.y) + 1, S(ARROW_W) - 1, S(CTRL_H) / 2 - 1, SWP_NOZORDER);
            SetWindowPos(r.down, nullptr, S(colSpin + SPIN_W - ARROW_W), S(r.y) + S(CTRL_H) / 2, S(ARROW_W) - 1, S(CTRL_H) - S(CTRL_H) / 2 - 1, SWP_NOZORDER);
        }
    }
    SetWindowPos(g_langBtn, nullptr, S(WIN_W - MARGIN_X - SPIN_W), S(g_headerY + 2), S(SPIN_W), S(CTRL_H), SWP_NOZORDER);
    SetWindowPos(g_offBtn, nullptr, S(colBtn), S(g_footY), S(BTN_W), S(CTRL_H), SWP_NOZORDER);
    RECT rc = { 0, 0, S(WIN_W), S(g_clientH) };
    DWORD st = (DWORD)GetWindowLongW(g_wnd, GWL_STYLE);
    AdjustWindowRectExForDpi(&rc, st, FALSE, 0, g_dpi);
    SetWindowPos(g_wnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
}

static void roundRect(HDC dc, RECT r, COLORREF fill, COLORREF border, int rad) {
    HBRUSH b = CreateSolidBrush(fill); HPEN p = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(rad), S(rad));
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
}
static void text(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, const wchar_t* s, UINT fl = DT_LEFT) {
    SelectObject(dc, f); SetTextColor(dc, c); RECT r = { x, y, x + w, y + h };
    DrawTextW(dc, s, -1, &r, fl | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// compact: short labels (CP, Pop.) for when the full battle line does not fit the status box
static void statusText(wchar_t* out, size_t n, COLORREF* col, bool compact = false) {
    Shared* s = g_sh;
    if (g_state == 0) { wcscpy_s(out, n, T(L"Starting …", L"Starte …")); *col = C_SUB; }
    else if (g_state == 1) { wcscpy_s(out, n, T(L"Game not found – start Dawn of War IV.", L"Spiel nicht gefunden – starte Dawn of War IV.")); *col = C_SUB; }
    else if (g_state == 2) { swprintf_s(out, n, L"%s%s%s%s", T(L"Waiting for the game …", L"Warte auf das Spiel …"), g_err[0] ? L" (" : L"", g_err, g_err[0] ? L")" : L""); *col = RGB(0xc9, 0xa2, 0x27); }
    else if (g_state == 4) { wcscpy_s(out, n, T(L"An older trainer version is loaded in the game – restart the game.", L"Im Spiel läuft noch eine ältere Trainer-Version – Spiel neu starten.")); *col = RGB(0xd9, 0x53, 0x4f); }
    else if (!s || !s->ready) { wcscpy_s(out, n, T(L"Waiting for the game …", L"Warte auf das Spiel …")); *col = RGB(0xc9, 0xa2, 0x27); }
    else if (s->mp) { wcscpy_s(out, n, T(L"Multiplayer detected – all options paused.", L"Mehrspieler erkannt – alle Optionen pausiert.")); *col = RGB(0xd9, 0x53, 0x4f); }
    else if (s->battle) {
        wchar_t third[64];
        bool necron = s->faction == FACTION_NECRON;
        const wchar_t* sep = (necron || compact) ? L" · " : L"  ·  ";      // Necrons show five values: narrower separators
        const wchar_t* cpL = compact ? T(L"CP", L"KP") : T(L"Command points", L"Kommandopunkte");
        const wchar_t* popL = compact ? T(L"Pop.", L"Bev.") : T(L"Population", L"Bevölkerung");
        if (s->faction == FACTION_ORK) swprintf_s(third, L"WAAAGH! %.0f", (double)s->waaagh);
        else if (necron) swprintf_s(third, L"%s %.0f%s%s %.0f", T(L"Dominion", L"Herrschaft"), (double)s->dominion, sep, cpL, (double)s->cp);
        else swprintf_s(third, L"%s %.0f", cpL, (double)s->cp);
        swprintf_s(out, n, T(L"Requisition %.0f%sPower %.0f%s%s%s%s %.0f/%.0f", L"Anforderung %.0f%sEnergie %.0f%s%s%s%s %.0f/%.0f"),
                   (double)s->req, sep, (double)s->pow, sep, third, sep, popL, (double)s->pop, (double)s->popLim);
        *col = RGB(0x5c, 0xb8, 0x5c);
    }
    else if (s->campaignReq >= 0) { swprintf_s(out, n, T(L"Campaign map: requisition %d", L"Kampagnenkarte: Anforderung %d"), s->campaignReq); *col = RGB(0x5c, 0xb8, 0x5c); }
    else { wcscpy_s(out, n, T(L"Connected – waiting for a mission or skirmish.", L"Verbunden – wartet auf Mission oder Gefecht.")); *col = RGB(0x5b, 0xc0, 0xde); }
    if (!g_hotkeys) wcscat_s(out, n, T(L"  ·  Hotkeys OFF", L"  ·  Hotkeys AUS"));
}

static void paint(HDC dc) {
    RECT cr; GetClientRect(g_wnd, &cr);
    FillRect(dc, &cr, bBg); SetBkMode(dc, TRANSPARENT);
    int W = S(WIN_W), mx = S(MARGIN_X);
    text(dc, fTitle, C_GOLD, mx, S(g_headerY), S(360), S(30), L"DAWN OF WAR IV  ·  TRAINER");
    RECT lb; GetWindowRect(g_langBtn, &lb); MapWindowPoints(nullptr, g_wnd, (POINT*)&lb, 2);
    text(dc, fNormal, C_TEXT, lb.left - S(90), S(g_headerY + 2), S(82), S(CTRL_H), L"Language", DT_RIGHT);
    text(dc, fNormal, C_SUB, mx, S(g_subY), W - 2 * mx, S(18),
         T(L"Single player  ·  Num = numpad  ·  Ctrl+Shift+Home: hotkeys on/off", L"Einzelspieler  ·  Num = Ziffernblock  ·  Strg+Umschalt+Pos1: Hotkeys an/aus"));
    RECT sb = { mx, S(g_statusY), W - mx, S(g_statusY + 30) };
    roundRect(dc, sb, C_BOX, C_BOX, 8);
    wchar_t st[256]; COLORREF sc; statusText(st, 256, &sc);
    SIZE ext; SelectObject(dc, fNormal);
    if (GetTextExtentPoint32W(dc, st, (int)wcslen(st), &ext) && ext.cx > sb.right - sb.left - S(20)) statusText(st, 256, &sc, true);
    text(dc, fNormal, sc, sb.left + S(10), sb.top, sb.right - sb.left - S(20), S(30), st);
    int colBtn = WIN_W - MARGIN_X - BTN_W, colSpin = colBtn - 10 - SPIN_W;
    for (int gi = 0; gi < 4; gi++) text(dc, fBold, C_GOLD, mx + S(2), S(g_groupY[gi] + 6), S(300), S(18), T(GROUPS[gi].en, GROUPS[gi].de));
    for (int i = 0; i < NOPT; i++) {
        const Option& o = OPTS[i]; int y = S(g_rows[i].y);
        wchar_t hk[32]; swprintf_s(hk, L"%sNum %s", o.ctrl ? T(L"Ctrl+", L"Strg+") : L"", o.hk);
        text(dc, fMono, C_HK, mx + S(2), y, S(80), S(CTRL_H), hk);
        text(dc, fNormal, C_TEXT, mx + S(88), y, S(colSpin - MARGIN_X - 96), S(CTRL_H), labelOf(i));
        if (g_rows[i].edit) {
            RECT r = { S(colSpin), y, S(colSpin + SPIN_W), y + S(CTRL_H) };
            roundRect(dc, r, C_FIELD, C_BORDER, 6);
            RECT a = { S(colSpin + SPIN_W - ARROW_W) - 1, y + 1, S(colSpin + SPIN_W) - 1, y + S(CTRL_H) - 1 };
            HBRUSH bb = CreateSolidBrush(C_BORDER); FrameRect(dc, &a, bb); DeleteObject(bb);
        }
    }
    // footer: GitHub link, version, note, update link
    int fy = S(g_footY);
    SelectObject(dc, fNormal);
    wchar_t gh[64]; swprintf_s(gh, L"GitHub: %s", GITHUB_USER);
    SIZE sz; GetTextExtentPoint32W(dc, gh, (int)wcslen(gh), &sz);
    HFONT ul = CreateFontW(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, TRUE, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    text(dc, ul, C_SUB, mx + S(2), fy, sz.cx + 4, S(CTRL_H), gh);
    g_linkRect = { mx + S(2), fy, mx + S(2) + sz.cx, fy + S(CTRL_H) };
    wchar_t ver[16]; swprintf_s(ver, L"v%s", VERSION_W);
    text(dc, fNormal, RGB(0x5a, 0x5f, 0x66), g_linkRect.right + S(8), fy, S(50), S(CTRL_H), ver);
    int noteX = g_linkRect.right + S(58), rightEnd = S(colBtn - 10);
    g_updRect = {};
    if (g_updTag[0]) {
        wchar_t u[64]; swprintf_s(u, T(L"Update %s available", L"Update %s verfügbar"), g_updTag);
        SelectObject(dc, ul); GetTextExtentPoint32W(dc, u, (int)wcslen(u), &sz);
        g_updRect = { rightEnd - sz.cx, fy, rightEnd, fy + S(CTRL_H) };
        text(dc, ul, C_GOLD, g_updRect.left, fy, sz.cx + 2, S(CTRL_H), u);
        rightEnd = g_updRect.left - S(8);
    }
    DeleteObject(ul);
    text(dc, fNormal, C_SUB, noteX, fy, rightEnd - noteX, S(CTRL_H), g_note);
}

static void drawButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID; HDC dc = d->hDC; RECT r = d->rcItem;
    FillRect(dc, &r, bBg); SetBkMode(dc, TRANSPARENT);
    bool dis = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED, hot = g_hot == id;
    if (id >= ID_UP && id < ID_DOWN + 100) {          // spin arrows
        RECT f = r; HBRUSH b = CreateSolidBrush(hot || down ? C_BTNHOT : C_BOX); FillRect(dc, &f, b); DeleteObject(b);
        bool up = id < ID_DOWN; int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, w = S(4), h = S(3);
        POINT p[3] = { { cx - w, up ? cy + h / 2 + 1 : cy - h / 2 }, { cx + w, up ? cy + h / 2 + 1 : cy - h / 2 }, { cx, up ? cy - h + 1 : cy + h } };
        HBRUSH ab = CreateSolidBrush(C_TEXT); HPEN ap = CreatePen(PS_SOLID, 1, C_TEXT);
        HGDIOBJ ob = SelectObject(dc, ab), op = SelectObject(dc, ap); Polygon(dc, p, 3);
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(ab); DeleteObject(ap);
        return;
    }
    bool isOn = id >= ID_BTN && id < ID_BTN + NOPT && g_on[OPTS[id - ID_BTN].opt];
    COLORREF fill = dis ? RGB(0x1d, 0x20, 0x24) : isOn ? C_ON : (hot || down) ? C_BTNHOT : C_BTN;
    roundRect(dc, r, fill, isOn ? C_ONB : C_BORDER, 8);
    wchar_t t[64]; GetWindowTextW(d->hwndItem, t, 64);
    text(dc, fNormal, dis ? RGB(0x55, 0x55, 0x55) : isOn ? RGB(255, 255, 255) : C_TEXT, r.left, r.top, r.right - r.left, r.bottom - r.top,
         t, DT_CENTER);
}

static void refreshTexts() {
    for (int i = 0; i < NOPT; i++) {
        bool miss = g_sh && g_sh->ready && (g_sh->missing & (1u << OPTS[i].opt));
        SetWindowTextW(g_rows[i].btn, miss ? L"n/a" : g_on[OPTS[i].opt] ? T(L"ON", L"AN") : T(L"OFF", L"AUS"));
        EnableWindow(g_rows[i].btn, !miss);
    }
    SetWindowTextW(g_offBtn, T(L"All off", L"Alles aus"));
    SetWindowTextW(g_langBtn, g_de ? L"Deutsch  ▾" : L"English  ▾");
    InvalidateRect(g_wnd, nullptr, FALSE);
    for (int i = 0; i < NOPT; i++) InvalidateRect(g_rows[i].btn, nullptr, FALSE);
}

// ---------------------------------------------------------------- option handling
static void apply(int i) {
    const Option& o = OPTS[i];
    pushConfig();                                                         // values first: the command below reads them
    // set once, then keep at least this value (an option that follows the faction: the agent sets that faction's resource and value)
    if (o.kind == LOCK && g_on[o.opt]) setRes(o.resType, g_val[o.opt]);
}
static void toggle(int i) {
    if (!IsWindowEnabled(g_rows[i].btn)) return;
    int o = OPTS[i].opt; g_on[o] = !g_on[o];
    apply(i);
    swprintf_s(g_note, L"%s: %s", labelOf(i), g_on[o] ? T(L"ON", L"AN") : T(L"OFF", L"AUS"));
    refreshTexts();
}
static void readEdit(int i) {
    wchar_t t[32]; GetWindowTextW(g_rows[i].edit, t, 32);
    for (wchar_t* c = t; *c; c++) if (*c == L',') *c = L'.';
    const Option& o = OPTS[i];
    double v = _wtof(t); if (v < loOf(i)) v = loOf(i); if (v > hiOf(i)) v = hiOf(i);
    double p = pow(10.0, o.dec); v = floor(v * p + 0.5) / p;
    bool changed = v != valOf(i); valOf(i) = v;
    wchar_t f[32]; fmtVal(i, f, 32); SetWindowTextW(g_rows[i].edit, f);
    if (changed && g_on[o.opt]) apply(i);
}
static void step(int i, int dir) {
    readEdit(i);
    const Option& o = OPTS[i];
    double st = o.dec == 0 ? (hiOf(i) >= 999999 ? 1000 : hiOf(i) <= 100 ? 1 : 10) : o.dec == 1 ? 0.5 : 0.1;
    double v = valOf(i) + dir * st; if (v < loOf(i)) v = loOf(i); if (v > hiOf(i)) v = hiOf(i);
    valOf(i) = v; wchar_t f[32]; fmtVal(i, f, 32); SetWindowTextW(g_rows[i].edit, f);
    if (g_on[o.opt]) apply(i);
}

// hotkeys: only numpad keys plus Ctrl/Shift/Home are checked, nothing is recorded
static bool g_prev[NOPT + 1];
static void pollKeys() {
    auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    bool ctrl = down(VK_CONTROL), shift = down(VK_SHIFT);
    bool now[NOPT + 1] = {};
    now[NOPT] = ctrl && shift && down(VK_HOME);
    for (int i = 0; i < NOPT; i++) now[i] = down(vkOf(OPTS[i].hk)) && ctrl == OPTS[i].ctrl && !shift;
    if (now[NOPT] && !g_prev[NOPT]) { g_hotkeys = !g_hotkeys; wcscpy_s(g_note, g_hotkeys ? T(L"Hotkeys enabled", L"Hotkeys aktiv") : T(L"Hotkeys disabled", L"Hotkeys deaktiviert")); InvalidateRect(g_wnd, nullptr, FALSE); }
    for (int i = 0; i < NOPT; i++) if (now[i] && !g_prev[i] && g_hotkeys) toggle(i);
    memcpy(g_prev, now, sizeof now);
}

// ---------------------------------------------------------------- window
static WNDPROC g_editProc, g_btnProc;
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int i = GetDlgCtrlID(h) - ID_EDIT;
    if (m == WM_KEYDOWN && w == VK_RETURN) { readEdit(i); return 0; }
    if (m == WM_KEYDOWN && (w == VK_UP || w == VK_DOWN)) { step(i, w == VK_UP ? 1 : -1); return 0; }
    if (m == WM_CHAR && w == VK_RETURN) return 0;
    if (m == WM_MOUSEWHEEL) { step(i, GET_WHEEL_DELTA_WPARAM(w) > 0 ? 1 : -1); return 0; }
    if (m == WM_KILLFOCUS) readEdit(i);
    return CallWindowProcW(g_editProc, h, m, w, l);
}
static LRESULT CALLBACK btnProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int id = GetDlgCtrlID(h);
    if (m == WM_MOUSEMOVE && g_hot != id) {
        int old = g_hot; g_hot = id; InvalidateRect(h, nullptr, FALSE);
        if (old >= 0) { HWND o = GetDlgItem(g_wnd, old); if (o) InvalidateRect(o, nullptr, FALSE); }
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
    }
    if (m == WM_MOUSELEAVE && g_hot == id) { g_hot = -1; InvalidateRect(h, nullptr, FALSE); }
    if (m == WM_LBUTTONDBLCLK) m = WM_LBUTTONDOWN;      // fast clicks on spin arrows count as clicks
    return CallWindowProcW(g_btnProc, h, m, w, l);
}
static HWND mkButton(int id) {
    HWND b = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
    g_btnProc = (WNDPROC)SetWindowLongPtrW(b, GWLP_WNDPROC, (LONG_PTR)btnProc);
    return b;
}
static void applyFonts() {
    for (int i = 0; i < NOPT; i++) if (g_rows[i].edit) SendMessageW(g_rows[i].edit, WM_SETFONT, (WPARAM)fNormal, TRUE);
}

static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        g_wnd = h; g_dpi = GetDpiForWindow(h); makeFonts();
        for (int i = 0; i < NOPT; i++) {
            g_rows[i].btn = mkButton(ID_BTN + i);
            if (OPTS[i].kind != TOGGLE) {
                g_rows[i].edit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, h, (HMENU)(INT_PTR)(ID_EDIT + i), nullptr, nullptr);
                g_editProc = (WNDPROC)SetWindowLongPtrW(g_rows[i].edit, GWLP_WNDPROC, (LONG_PTR)editProc);
                wchar_t f[32]; fmtVal(i, f, 32); SetWindowTextW(g_rows[i].edit, f);
                g_rows[i].up = mkButton(ID_UP + i); g_rows[i].down = mkButton(ID_DOWN + i);
            }
        }
        g_langBtn = mkButton(ID_LANG); g_offBtn = mkButton(ID_OFF);
        applyFonts(); layout(); refreshTexts();
        SetTimer(h, TIMER_KEYS, 30, nullptr); SetTimer(h, TIMER_STATUS, 250, nullptr);
        return 0;
    }
    case WM_DPICHANGED: {
        g_dpi = HIWORD(w); makeFonts(); applyFonts();
        RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        layout(); InvalidateRect(h, nullptr, TRUE); return 0;
    }
    case WM_TIMER:
        if (w == TIMER_KEYS) { pollKeys(); pushConfig(); }   // pushConfig also refreshes the heartbeat
        else {
            static int lastState = -1, lastReady = -1; static uint32_t lastMissing;
            int ready = g_sh ? g_sh->ready : -1; uint32_t miss = g_sh ? g_sh->missing : 0;
            if (g_state != lastState || ready != lastReady || miss != lastMissing) { lastState = g_state; lastReady = ready; lastMissing = miss; refreshTexts(); }
            int fac = (g_sh && g_sh->ready) ? g_sh->faction : -1;                      // unknown between battles: the rows keep the last faction
            bool camp = g_sh && g_sh->ready && !g_sh->battle && g_sh->campaignReq >= 0 && g_sh->local <= 0;
            if ((fac > 0 && fac != g_faction) || camp != g_campaign) {
                for (int i = 0; i < NOPT; i++) if (g_rows[i].edit && GetFocus() == g_rows[i].edit) readEdit(i);   // a typed value belongs to the old assignment
                if (fac > 0) g_faction = fac;
                g_campaign = camp;
                g_note[0] = 0;                                                             // it may name the old assignment
                for (int i = 0; i < NOPT; i++) if (OPTS[i].kind == LOCK) { wchar_t f[32]; fmtVal(i, f, 32); SetWindowTextW(g_rows[i].edit, f); }
                InvalidateRect(h, nullptr, FALSE);
            }
            RECT sb = { 0, S(g_statusY), S(WIN_W), S(g_statusY + 30) }; InvalidateRect(h, &sb, FALSE);
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= ID_BTN && id < ID_BTN + NOPT) toggle(id - ID_BTN);
        else if (id >= ID_UP && id < ID_UP + NOPT) step(id - ID_UP, 1);
        else if (id >= ID_DOWN && id < ID_DOWN + NOPT) step(id - ID_DOWN, -1);
        else if (id == ID_OFF) { for (int i = 0; i < NOPT; i++) if (g_on[OPTS[i].opt]) toggle(i); }
        else if (id == ID_LANG) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING | (g_de ? 0 : MF_CHECKED), 1, L"English");
            AppendMenuW(menu, MF_STRING | (g_de ? MF_CHECKED : 0), 2, L"Deutsch");
            RECT r; GetWindowRect(g_langBtn, &r);
            int c = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, h, nullptr);
            DestroyMenu(menu);
            if (c) { g_de = c == 2; refreshTexts(); }
        }
        return 0;
    }
    case WM_DRAWITEM: drawButton((DRAWITEMSTRUCT*)l); return TRUE;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_TEXT); SetBkColor((HDC)w, C_FIELD); return (LRESULT)bField;
    case WM_LBUTTONDOWN: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (PtInRect(&g_linkRect, p)) ShellExecuteW(nullptr, L"open", REPO_URL, nullptr, nullptr, SW_SHOWNORMAL);
        else if (PtInRect(&g_updRect, p)) ShellExecuteW(nullptr, L"open", REPO_URL L"/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
        SetFocus(h);
        return 0;
    }
    case WM_SETCURSOR: {
        POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
        if ((HWND)w == h && (PtInRect(&g_linkRect, p) || PtInRect(&g_updRect, p))) { SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE; }
        break;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        paint(mem);
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0;
    }
    case WM_CLOSE:
        for (int i = 0; i < NOPT; i++) if (g_rows[i].edit) readEdit(i);
        saveSettings();
        memset(g_on, 0, sizeof g_on); pushConfig();          // everything off, normal speed
        Sleep(300);
        DestroyWindow(h); return 0;
    case WM_DESTROY: g_quit = true; PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
    SetCurrentProcessExplicitAppUserModelID(L"dow4.trainer");
    InitializeCriticalSection(&g_lock);
    loadSettings();
    bBg = CreateSolidBrush(C_BG); bField = CreateSolidBrush(C_FIELD);
    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = wndProc; wc.hInstance = inst; wc.lpszClassName = L"DoW4Trainer";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = bBg;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);
    wchar_t title[64]; swprintf_s(title, L"Dawn of War IV Trainer %s", VERSION_W);
    HWND h = CreateWindowExW(0, wc.lpszClassName, title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 600, 800, nullptr, nullptr, inst, nullptr);
    BOOL dark = TRUE;
    {   // dark title bar (Windows 10 2004+ / 11)
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        typedef HRESULT(WINAPI* F)(HWND, DWORD, LPCVOID, DWORD);
        F f = dwm ? (F)GetProcAddress(dwm, "DwmSetWindowAttribute") : nullptr;
        if (f) f(h, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    }
    ShowWindow(h, show);
    CloseHandle(CreateThread(nullptr, 0, linkThread, nullptr, 0, nullptr));
    CloseHandle(CreateThread(nullptr, 0, updateThread, nullptr, 0, nullptr));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) { /* no dialog navigation */ }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return 0;
}
