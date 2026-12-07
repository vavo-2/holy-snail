#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <shellapi.h>
#include <pdh.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:WinMainCRTStartup")

#define HUD_CLASS        L"HolySnailHudClass"
#define PANEL_CLASS      L"HolySnailPanelClass"
#define MAP_NAME         L"Local\\HolySnailSharedMem_v3"
#define WM_SNAIL_SYNC    (WM_USER + 102)
#define COLOR_KEY_BG     RGB(18, 19, 20)
#define TMR_ANIM         1
#define TMR_LAYOUT       2
#define HK_TOGGLE_HUD    1001
#define HK_OPEN_PANEL    1002

#define DEV_BUILD        1

enum MetricFlags {
    M_GPU = 1 << 0,
    M_RAM = 1 << 1,
    M_NET = 1 << 2,
    M_PING = 1 << 3,
    M_CPU = 1 << 4,
    M_DISK = 1 << 5
};

enum ControlIds {
    ID_CHK_GPU = 201,
    ID_CHK_RAM,
    ID_CHK_NET,
    ID_CHK_PING,
    ID_CHK_CPU,
    ID_CHK_DISK,
    ID_CBO_SERVER,
    ID_SLD_ALPHA,
    ID_SLD_OFFSET,
    ID_BTN_TOGGLE,
    ID_BTN_EXIT,
    ID_DEV_COFFEE = 301,
    ID_DEV_SHADES,
    ID_DEV_FIRE,
    ID_DEV_ICE,
    ID_DEV_ROCKET,
    ID_DEV_DJ,
    ID_DEV_SONG1,
    ID_DEV_SONG2,
    ID_DEV_SONG3
};

struct PingTarget {
    LPCWSTR label;
    LPCSTR  ip;
};

static const PingTarget kPingServers[] = {
    { L"1.1.1.1 (Cloudflare)", "1.1.1.1" },
    { L"8.8.8.8 (Google)",     "8.8.8.8" },
    { L"77.88.8.8 (Yandex)",   "77.88.8.8" }
};

#pragma pack(push, 1)
struct SharedConfig {
    DWORD version;
    DWORD metricsMask;
    int   pingServerIdx;
    int   offsetFromTray;
    BYTE  alpha;
    bool  hudVisible;
    bool  requestQuit;
    int   debugEggTrigger;
    int   weatherTempC;
    bool  weatherReady;
};
#pragma pack(pop)

struct AppState {
    HANDLE        hMap;
    SharedConfig* shared;
    HWND          hudWnd;
    HWND          panelWnd;
    HFONT         fontHud;
    HFONT         fontUi;
    HBRUSH        brKey;
    HBRUSH        brDark;

    volatile bool alive;
    volatile int  cpuPct;
    volatile int  gpuPct;
    volatile int  ramPct;
    volatile int  diskPct;
    volatile int  pingMs;
    volatile int  rxKbps;
    volatile int  txKbps;

    float         animPhase;
    int           heartTimer;
    int           coffeeTimer;
    int           shadesTimer;
    int           fireTimer;
    int           iceTimer;
    int           rocketTimer;
    int           djTimer;
    int           songScene;
    int           songTimer;
    int           clickCount;
    ULONGLONG     lastClickTick;
    int           eggCooldown;
    float         sleepFactor;
};

static AppState g = { 0 };

static bool IsFullHudVisible() {
    if (!g.shared || !g.shared->hudVisible) return false;
    HWND fg = GetForegroundWindow();
    if (!fg || fg == g.hudWnd || fg == g.panelWnd) return true;
    HWND hBar = FindWindowW(L"Shell_TrayWnd", NULL);
    if (fg == hBar || fg == GetDesktopWindow() || fg == GetShellWindow()) return true;

    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof(MONITORINFO) };
    if (!GetMonitorInfoW(mon, &mi)) return true;

    RECT rc;
    GetWindowRect(fg, &rc);
    bool isFullscreen = (rc.left <= mi.rcMonitor.left && rc.top <= mi.rcMonitor.top &&
        rc.right >= mi.rcMonitor.right && rc.bottom >= mi.rcMonitor.bottom);
    return !isFullscreen;
}

static void DrawCell(HDC dc, int ox, int oy, int sc, int gx, int gy, int gw, int gh, COLORREF col) {
    RECT rc = { ox + gx * sc, oy + gy * sc, ox + (gx + gw) * sc, oy + (gy + gh) * sc };
    HBRUSH br = CreateSolidBrush(col);
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

static void DrawKiwiSnail(HDC dc, int ox, int oy, int sc, float phase, int heartTimer, float sleepFactor, bool fullHud) {
    int step = ((int)phase) & 3;
    bool sleeping = fullHud && (sleepFactor > 0.65f);

    bool hasSongScene = fullHud && (g.songScene > 0 && g.songTimer > 0);
    bool wCold = fullHud && g.shared && g.shared->weatherReady && (g.shared->weatherTempC <= -15);
    bool wHot = fullHud && g.shared && g.shared->weatherReady && (g.shared->weatherTempC >= 23);

    bool isFire = ((fullHud && g.fireTimer > 0) || wHot) && !hasSongScene;
    bool isIce = ((fullHud && g.iceTimer > 0) || wCold) && !hasSongScene;
    bool isRocket = fullHud && (g.rocketTimer > 0) && !hasSongScene;
    bool isDj = fullHud && (g.djTimer > 0) && !hasSongScene;

    COLORREF colBody = RGB(222, 206, 182);
    COLORREF colBodyShade = RGB(186, 168, 144);
    COLORREF colShellDark = RGB(112, 74, 42);
    COLORREF colShellMid = RGB(166, 114, 64);
    COLORREF colShellSpir = RGB(214, 162, 102);
    COLORREF colEye = RGB(24, 28, 24);

    if (isIce) {
        colBody = RGB(175, 225, 250);
        colBodyShade = RGB(125, 185, 230);
        colShellDark = RGB(55, 115, 175);
        colShellMid = RGB(115, 195, 245);
        colShellSpir = RGB(215, 245, 255);
    }

    int shellBounce = (!sleeping && !isIce && (step == 1 || step == 2)) ? -1 : 0;
    if (isDj && (step & 1)) shellBounce = -1;

    int sx = sleeping ? 4 : 3;
    int sy = 2 + shellBounce;

    
    DrawCell(dc, ox, oy, sc, sx + 2, sy, 5, 1, colShellDark);
    DrawCell(dc, ox, oy, sc, sx + 1, sy + 1, 7, 1, colShellDark);
    DrawCell(dc, ox, oy, sc, sx, sy + 2, 9, 5, colShellDark);
    DrawCell(dc, ox, oy, sc, sx + 1, sy + 7, 7, 1, colShellDark);
    DrawCell(dc, ox, oy, sc, sx + 2, sy + 8, 5, 1, colShellDark);

    DrawCell(dc, ox, oy, sc, sx + 2, sy + 1, 5, 7, colShellMid);
    DrawCell(dc, ox, oy, sc, sx + 1, sy + 2, 7, 5, colShellMid);

    DrawCell(dc, ox, oy, sc, sx + 2, sy + 2, 4, 1, colShellSpir);
    DrawCell(dc, ox, oy, sc, sx + 6, sy + 3, 1, 3, colShellSpir);
    DrawCell(dc, ox, oy, sc, sx + 3, sy + 6, 3, 1, colShellSpir);
    DrawCell(dc, ox, oy, sc, sx + 2, sy + 4, 1, 2, colShellSpir);
    DrawCell(dc, ox, oy, sc, sx + 4, sy + 4, 1, 1, colShellDark);

    if (isIce) {
        DrawCell(dc, ox, oy, sc, sx + 2, sy + 9, 1, 2, RGB(185, 238, 255));
        DrawCell(dc, ox, oy, sc, sx + 5, sy + 9, 1, 3, RGB(215, 248, 255));
        DrawCell(dc, ox, oy, sc, 1, 1 + (step % 3), 1, 1, RGB(230, 250, 255));
        DrawCell(dc, ox, oy, sc, 15, 2 + ((step + 1) % 3), 1, 1, RGB(230, 250, 255));
    }

    if (isRocket) {
        DrawCell(dc, ox, oy, sc, 0, sy + 3, 3, 3, RGB(120, 130, 145));
        DrawCell(dc, ox, oy, sc, 1, sy + 4, 2, 1, RGB(220, 60, 70));
        COLORREF cFlame = (step & 1) ? RGB(255, 195, 50) : RGB(255, 85, 35);
        DrawCell(dc, ox, oy, sc, -2, sy + 3, 2, 3, cFlame);
        DrawCell(dc, ox, oy, sc, -3, sy + 4, 1, 1, RGB(255, 245, 180));
    }

    if (!sleeping) {
        int tailShift = (!isIce && (step == 2 || step == 3)) ? 1 : 0;
        DrawCell(dc, ox, oy, sc, 1 + tailShift, 10, 2, 1, colBodyShade);
        DrawCell(dc, ox, oy, sc, 2 + tailShift, 9, 2, 1, colBody);

        DrawCell(dc, ox, oy, sc, 3, 10, 11, 1, colBody);
        DrawCell(dc, ox, oy, sc, 3, 11, 11, 1, colBodyShade);

        int headX = 12;
        DrawCell(dc, ox, oy, sc, headX, 7, 3, 3, colBody);
        DrawCell(dc, ox, oy, sc, headX + 1, 6, 2, 1, colBody);
        DrawCell(dc, ox, oy, sc, headX, 4, 1, 2, colBody);
        DrawCell(dc, ox, oy, sc, headX + 2, 4, 1, 2, colBody);

        if ((fullHud && g.shadesTimer > 0) || isDj) {
            COLORREF cGlass = RGB(20, 22, 26);
            DrawCell(dc, ox, oy, sc, headX - 1, 3, 5, 1, cGlass);
            DrawCell(dc, ox, oy, sc, headX, 4, 1, 1, cGlass);
            DrawCell(dc, ox, oy, sc, headX + 2, 4, 1, 1, cGlass);
            DrawCell(dc, ox, oy, sc, headX, 3, 1, 1, RGB(115, 225, 255));
        }
        else {
            DrawCell(dc, ox, oy, sc, headX, 3, 1, 1, colEye);
            DrawCell(dc, ox, oy, sc, headX + 2, 3, 1, 1, colEye);
        }

        if (isDj) {
            DrawCell(dc, ox, oy, sc, headX, 6, 3, 1, RGB(45, 50, 58));
            DrawCell(dc, ox, oy, sc, headX - 1, 6, 1, 2, RGB(235, 65, 145));
            DrawCell(dc, ox, oy, sc, headX + 3, 6, 1, 2, RGB(55, 225, 255));
            int noteY = (step & 1);
            DrawCell(dc, ox, oy, sc, 15, 1 + noteY, 1, 2, RGB(255, 215, 65));
            DrawCell(dc, ox, oy, sc, 16, 1 + noteY, 1, 1, RGB(255, 215, 65));
        }

        if (fullHud && g.coffeeTimer > 0 && !isFire && !isDj && !hasSongScene) {
            DrawCell(dc, ox, oy, sc, 15, 8, 2, 3, RGB(240, 245, 250));
            DrawCell(dc, ox, oy, sc, 17, 9, 1, 1, RGB(240, 245, 250));
            int steamY = (step & 1);
            DrawCell(dc, ox, oy, sc, 15, 5 + steamY, 1, 2, RGB(190, 215, 230));
        }

        if (isFire) {
            DrawCell(dc, ox, oy, sc, 14, 8, 2, 1, RGB(130, 82, 45));
            DrawCell(dc, ox, oy, sc, 16, 8, 1, 1, RGB(250, 250, 255));
            DrawCell(dc, ox, oy, sc, 16, 11, 3, 1, RGB(120, 75, 40));
            COLORREF cF1 = (step & 1) ? RGB(255, 95, 35) : RGB(255, 155, 45);
            COLORREF cF2 = (step & 1) ? RGB(255, 215, 65) : RGB(255, 115, 40);
            DrawCell(dc, ox, oy, sc, 16, 10, 3, 1, cF1);
            DrawCell(dc, ox, oy, sc, 17, 9, 1, 1, cF2);
        }

        if (hasSongScene) {
            if (g.songScene == 1) {
                int rX = 11 + (step & 1);
                DrawCell(dc, ox, oy, sc, rX, 5, 3, 1, RGB(130, 82, 45));
                DrawCell(dc, ox, oy, sc, rX - 1, 4, 1, 1, RGB(165, 105, 55));
                DrawCell(dc, ox, oy, sc, rX + 3, 6, 1, 1, RGB(165, 105, 55));
                DrawCell(dc, ox, oy, sc, 16, 10, 3, 2, RGB(230, 120, 45));
                DrawCell(dc, ox, oy, sc, 17, 9, 1, 1, RGB(85, 195, 95));
            }
            else if (g.songScene == 2) {
                DrawCell(dc, ox, oy, sc, 15, 6, 2, 3, RGB(35, 38, 44));
                DrawCell(dc, ox, oy, sc, 15, 6, 2, 1, RGB(215, 225, 235));
                int aX = (step & 1);
                DrawCell(dc, ox, oy, sc, 16, 3 + aX, 1, 2, RGB(245, 75, 105));
                DrawCell(dc, ox, oy, sc, 17, 4 - aX, 1, 1, RGB(255, 185, 65));
            }
            else if (g.songScene == 3) {
                int fY = (step & 1);
                DrawCell(dc, ox, oy, sc, 15, 8 + fY, 2, 3, RGB(245, 240, 220));
                DrawCell(dc, ox, oy, sc, 15, 8 + fY, 2, 1, RGB(235, 65, 65));
                DrawCell(dc, ox, oy, sc, 16, 7 + fY, 1, 1, RGB(255, 215, 65));
                DrawCell(dc, ox, oy, sc, 17, 10, 2, 2, RGB(180, 125, 70));
            }
        }
    }
    else {
        int zOff = (step & 1);
        DrawCell(dc, ox, oy, sc, 13, 2 - zOff, 2, 1, RGB(145, 185, 245));
        DrawCell(dc, ox, oy, sc, 13, 3 - zOff, 1, 1, RGB(145, 185, 245));
        DrawCell(dc, ox, oy, sc, 13, 4 - zOff, 2, 1, RGB(145, 185, 245));
    }
    if (fullHud && heartTimer > 0) {
        COLORREF colHeart = RGB(245, 75, 105);
        int hy = (step & 1);
        DrawCell(dc, ox, oy, sc, 6, 0 + hy, 1, 1, colHeart);
        DrawCell(dc, ox, oy, sc, 8, 0 + hy, 1, 1, colHeart);
        DrawCell(dc, ox, oy, sc, 6, 1 + hy, 3, 1, colHeart);
        DrawCell(dc, ox, oy, sc, 7, 2 + hy, 1, 1, colHeart);
    }
}
static void CheckSpotifyEgg() {
    HWND hSpot = FindWindowW(L"Chrome_WidgetWin_0", NULL);
    if (!hSpot) hSpot = FindWindowW(L"Chrome_WidgetWin_1", NULL);
    if (!hSpot) return;
    WCHAR title[256] = { 0 };
    GetWindowTextW(hSpot, title, 256);
    if (title[0] == 0) return;
    if (wcsstr(title, L"Rape Me") || wcsstr(title, L"Nirvana")) {
        g.songScene = 1;
        g.songTimer = 260;
    }
    else if (wcsstr(title, L"R.I.P") || wcsstr(title, L"Playboi Carti")) {
        g.songScene = 2;
        g.songTimer = 260;
    }
    else if (wcsstr(title, L"One Beer") || wcsstr(title, L"MF DOOM")) {
        g.songScene = 3;
        g.songTimer = 260;
    }
}
static ULONGLONG FileTimeToU64(const FILETIME& ft) {
    return (((ULONGLONG)ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}
static DWORD WINAPI TelemetryThread(LPVOID) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    HANDLE hIcmp = IcmpCreateFile();
    char sendBuf[16] = "snail_ping";
    BYTE replyBuf[sizeof(ICMP_ECHO_REPLY) + 32] = { 0 };
    FILETIME prevIdle = { 0 }, prevKern = { 0 }, prevUser = { 0 };
    GetSystemTimes(&prevIdle, &prevKern, &prevUser);
    ULONGLONG prevRx = 0, prevTx = 0;
    ULONGLONG prevNetTick = GetTickCount64();
    PDH_HQUERY hQuery = NULL;
    PDH_HCOUNTER hGpuCounter = NULL;
    PDH_HCOUNTER hDiskCounter = NULL;
    bool pdhReady = false;
    if (PdhOpenQueryW(NULL, 0, &hQuery) == ERROR_SUCCESS) {
        bool okGpu = (PdhAddEnglishCounterW(hQuery, L"\GPU Engine(*)\Utilization Percentage", 0, &hGpuCounter) == ERROR_SUCCESS);
        bool okDisk = (PdhAddEnglishCounterW(hQuery, L"\PhysicalDisk(_Total)\% Disk Time", 0, &hDiskCounter) == ERROR_SUCCESS);
        if (okGpu || okDisk) {
            PdhCollectQueryData(hQuery);
            pdhReady = true;
        }
    }
    int pingTick = 0;
    while (g.alive) {
        Sleep(1000);
        if (!g.alive) break;
        FILETIME idle, kern, user;
        if (GetSystemTimes(&idle, &kern, &user)) {
            ULONGLONG dIdle = FileTimeToU64(idle) - FileTimeToU64(prevIdle);
            ULONGLONG dKern = FileTimeToU64(kern) - FileTimeToU64(prevKern);
            ULONGLONG dUser = FileTimeToU64(user) - FileTimeToU64(prevUser);
            ULONGLONG dSys = dKern + dUser;
            if (dSys > 0) {
                int cpu = (int)(((dSys - dIdle) * 100ULL) / dSys);
                if (cpu < 0) cpu = 0;
                if (cpu > 100) cpu = 100;
                g.cpuPct = cpu;
            }
            prevIdle = idle; prevKern = kern; prevUser = user;
        }
        MEMORYSTATUSEX ms = { sizeof(ms) };
        if (GlobalMemoryStatusEx(&ms)) {
            g.ramPct = (int)ms.dwMemoryLoad;
        }
        if (pdhReady) {
            if (PdhCollectQueryData(hQuery) == ERROR_SUCCESS) {
                DWORD bufSize = 0, itemCount = 0;
                if (PdhGetFormattedCounterArrayW(hGpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, NULL) == PDH_MORE_DATA) {
                    PDH_FMT_COUNTERVALUE_ITEM_W* items = (PDH_FMT_COUNTERVALUE_ITEM_W*)HeapAlloc(GetProcessHeap(), 0, bufSize);
                    if (items) {
                        if (PdhGetFormattedCounterArrayW(hGpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, items) == ERROR_SUCCESS) {
                            double sumGpu = 0.0;
                            for (DWORD i = 0; i < itemCount; ++i) {
                                if (items[i].FmtValue.CStatus == ERROR_SUCCESS) {
                                    sumGpu += items[i].FmtValue.doubleValue;
                                }
                            }
                            int gp = (int)(sumGpu + 0.5);
                            if (gp > 100) gp = 100;
                            if (gp < 0) gp = 0;
                            g.gpuPct = gp;
                        }
                        HeapFree(GetProcessHeap(), 0, items);
                    }
                }
                PDH_FMT_COUNTERVALUE diskVal = { 0 };
                if (PdhGetFormattedCounterValue(hDiskCounter, PDH_FMT_DOUBLE, NULL, &diskVal) == ERROR_SUCCESS) {
                    int dp = (int)(diskVal.doubleValue + 0.5);
                    if (dp > 100) dp = 100;
                    if (dp < 0) dp = 0;
                    g.diskPct = dp;
                }
            }
        }
        MIB_IF_TABLE2* pTable = NULL;
        if (GetIfTable2(&pTable) == NO_ERROR && pTable) {
            ULONGLONG sumRx = 0, sumTx = 0;
            for (ULONG i = 0; i < pTable->NumEntries; ++i) {
                const MIB_IF_ROW2& r = pTable->Table[i];
                if (r.OperStatus == IfOperStatusUp &&
                    r.Type != IF_TYPE_SOFTWARE_LOOPBACK &&
                    !r.InterfaceAndOperStatusFlags.FilterInterface) {
                    sumRx += r.InOctets;
                    sumTx += r.OutOctets;
                }
            }
            FreeMibTable(pTable);
            ULONGLONG now = GetTickCount64();
            double dt = (now - prevNetTick) / 1000.0;
            if (prevRx > 0 && dt > 0.1) {
                g.rxKbps = (int)(((sumRx - prevRx) / 1024.0) / dt);
                g.txKbps = (int)(((sumTx - prevTx) / 1024.0) / dt);
            }
            prevRx = sumRx; prevTx = sumTx; prevNetTick = now;
        }
        pingTick++;
        if (pingTick >= 2) {
            pingTick = 0;
            int idx = g.shared ? g.shared->pingServerIdx : 0;
            if (idx < 0 || idx > 2) idx = 0;
            IN_ADDR addr;
            if (hIcmp != INVALID_HANDLE_VALUE && inet_pton(AF_INET, kPingServers[idx].ip, &addr) == 1) {
                DWORD res = IcmpSendEcho(hIcmp, addr.s_addr, sendBuf, sizeof(sendBuf), NULL, replyBuf, sizeof(replyBuf), 800);
                if (res > 0) {
                    PICMP_ECHO_REPLY pReply = (PICMP_ECHO_REPLY)replyBuf;
                    g.pingMs = (int)pReply->RoundTripTime;
                }
                else {
                    g.pingMs = -1;
                }
            }
        }
    }
    if (hQuery) PdhCloseQuery(hQuery);
    if (hIcmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(hIcmp);
    WSACleanup();
    return 0;
}
static void PositionHudNearTray() {
    if (!g.hudWnd || !g.shared) return;
    HWND hTaskbar = FindWindowW(L"Shell_TrayWnd", NULL);
    HWND hTray = hTaskbar ? FindWindowExW(hTaskbar, NULL, L"TrayNotifyWnd", NULL) : NULL;
    bool fullHud = IsFullHudVisible();
    DWORD mask = g.shared->metricsMask;
    int activeCols = 0;
    if (mask & M_GPU)  activeCols++;
    if (mask & M_RAM)  activeCols++;
    if (mask & M_NET)  activeCols++;
    if (mask & M_PING) activeCols++;
    if (mask & M_CPU)  activeCols++;
    if (mask & M_DISK) activeCols++;
    int w = fullHud ? (42 + activeCols * 60 + 8) : 44;
    if (fullHud && activeCols == 0) w = 44;
    int h = 32;
    int x = GetSystemMetrics(SM_CXSCREEN) - w - 260;
    int y = GetSystemMetrics(SM_CYSCREEN) - h - 6;
    if (hTaskbar && hTray) {
        RECT rcBar, rcTray;
        GetWindowRect(hTaskbar, &rcBar);
        GetWindowRect(hTray, &rcTray);
        int barH = rcBar.bottom - rcBar.top;
        x = rcTray.left - w - g.shared->offsetFromTray;
        y = rcBar.top + (barH - h) / 2;
        if (x < rcBar.left + 8) x = rcBar.left + 8;
    }
    SetWindowPos(g.hudWnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_NOREDRAW);
}
static void SyncPanelControls() {
    if (!g.panelWnd || !g.shared) return;
    DWORD m = g.shared->metricsMask;
    CheckDlgButton(g.panelWnd, ID_CHK_GPU, (m & M_GPU) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.panelWnd, ID_CHK_RAM, (m & M_RAM) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.panelWnd, ID_CHK_NET, (m & M_NET) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.panelWnd, ID_CHK_PING, (m & M_PING) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.panelWnd, ID_CHK_CPU, (m & M_CPU) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.panelWnd, ID_CHK_DISK, (m & M_DISK) ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessageW(g.panelWnd, ID_CBO_SERVER, CB_SETCURSEL, g.shared->pingServerIdx, 0);
    SendDlgItemMessageW(g.panelWnd, ID_SLD_ALPHA, 0x0405, TRUE, g.shared->alpha);
    SendDlgItemMessageW(g.panelWnd, ID_SLD_OFFSET, 0x0405, TRUE, g.shared->offsetFromTray);
    SetDlgItemTextW(g.panelWnd, ID_BTN_TOGGLE, g.shared->hudVisible ? L"Hide Metrics (Alt+S)" : L"Show Metrics (Alt+S)");
}
static LRESULT CALLBACK HudWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g.fontHud = CreateFontW(12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
        RegisterHotKey(hwnd, HK_TOGGLE_HUD, MOD_ALT, 'S');
        RegisterHotKey(hwnd, HK_OPEN_PANEL, MOD_ALT, 'H');
        SetTimer(hwnd, TMR_ANIM, 85, NULL);
        SetTimer(hwnd, TMR_LAYOUT, 500, NULL);
        break;
    case WM_HOTKEY:
        if (wp == HK_TOGGLE_HUD && g.shared) {
            g.shared->hudVisible = !g.shared->hudVisible;
            PositionHudNearTray();
            SyncPanelControls();
        }
        else if (wp == HK_OPEN_PANEL && g.panelWnd) {
            ShowWindow(g.panelWnd, SW_SHOWNORMAL);
            SetForegroundWindow(g.panelWnd);
        }
        break;
    case WM_SNAIL_SYNC:
        if (g.shared) {
            if (g.shared->requestQuit) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (g.shared->debugEggTrigger > 0) {
                int trig = g.shared->debugEggTrigger;
                g.shared->debugEggTrigger = 0;
                if (trig == 1) g.coffeeTimer = 140;
                else if (trig == 2) g.shadesTimer = 260;
                else if (trig == 3) g.fireTimer = 180;
                else if (trig == 4) g.iceTimer = 180;
                else if (trig == 5) g.rocketTimer = 150;
                else if (trig == 6) g.djTimer = 180;
                else if (trig == 7) { g.songScene = 1; g.songTimer = 240; }
                else if (trig == 8) { g.songScene = 2; g.songTimer = 240; }
                else if (trig == 9) { g.songScene = 3; g.songTimer = 240; }
            }
            SetLayeredWindowAttributes(hwnd, COLOR_KEY_BG, g.shared->alpha, LWA_COLORKEY | LWA_ALPHA);
            PositionHudNearTray();
            SyncPanelControls();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;
    case WM_TIMER:
        if (wp == TMR_ANIM) {
            g.animPhase += 0.28f;
            if (g.animPhase >= 4.0f) g.animPhase -= 4.0f;
            if (g.heartTimer > 0)  g.heartTimer--;
            if (g.coffeeTimer > 0) g.coffeeTimer--;
            if (g.shadesTimer > 0) g.shadesTimer--;
            if (g.fireTimer > 0)   g.fireTimer--;
            if (g.iceTimer > 0)    g.iceTimer--;
            if (g.rocketTimer > 0) g.rocketTimer--;
            if (g.djTimer > 0)     g.djTimer--;
            if (g.songTimer > 0) {
                g.songTimer--;
                if (g.songTimer == 0) g.songScene = 0;
            }
            if (g.eggCooldown > 0) {
                g.eggCooldown--;
            }
            else if (g.coffeeTimer == 0 && g.fireTimer == 0 && g.iceTimer == 0 && g.rocketTimer == 0 && g.djTimer == 0 && g.songScene == 0) {
                if ((GetTickCount() % 700) == 0) {
                    int rnd = GetTickCount() % 5;
                    if (rnd == 0) g.coffeeTimer = 110;
                    else if (rnd == 1) g.fireTimer = 130;
                    else if (rnd == 2) g.iceTimer = 130;
                    else if (rnd == 3) g.rocketTimer = 110;
                    else g.djTimer = 130;
                    g.eggCooldown = 900;
                }
            }
            LASTINPUTINFO lii = { sizeof(LASTINPUTINFO), 0 };
            bool idle = false;
            if (GetLastInputInfo(&lii)) {
                if ((GetTickCount() - lii.dwTime) > 3UL * 60UL * 1000UL) idle = true;
            }
            if (idle) {
                g.sleepFactor += 0.015f;
                if (g.sleepFactor > 1.0f) g.sleepFactor = 1.0f;
            }
            else {
                g.sleepFactor -= 0.04f;
                if (g.sleepFactor < 0.0f) g.sleepFactor = 0.0f;
            }
            InvalidateRect(hwnd, NULL, FALSE);
        }
        else if (wp == TMR_LAYOUT) {
            CheckSpotifyEgg();
            PositionHudNearTray();
        }
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONUP: {
        ULONGLONG now = GetTickCount64();
        if (now - g.lastClickTick < 1500) {
            g.clickCount++;
        }
        else {
            g.clickCount = 1;
        }
        g.lastClickTick = now;
        g.heartTimer = 28;
        if (g.clickCount >= 5) {
            g.shadesTimer = 280;
            g.clickCount = 0;
        }
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }
    case WM_RBUTTONUP:
        if (g.panelWnd) {
            ShowWindow(g.panelWnd, SW_SHOWNORMAL);
            SetForegroundWindow(g.panelWnd);
        }
        break;
    case WM_MBUTTONUP:
        DestroyWindow(hwnd);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HDC dcBuf = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(dcBuf, bmp);
        FillRect(dcBuf, &rc, g.brKey);
        bool fullHud = IsFullHudVisible();
        DrawKiwiSnail(dcBuf, 4, 4, 2, g.animPhase, g.heartTimer, g.sleepFactor, fullHud);
        if (fullHud && g.shared) {
            SetBkMode(dcBuf, TRANSPARENT);
            SelectObject(dcBuf, g.fontHud);
            DWORD m = g.shared->metricsMask;
            int colX = 46;
            WCHAR topStr[32] = { 0 };
            WCHAR botStr[32] = { 0 };
            if (m & M_GPU) {
                swprintf_s(topStr, 32, L"GPU %d%%", g.gpuPct);
                swprintf_s(botStr, 32, L"RAM %d%%", g.ramPct);
                SetTextColor(dcBuf, (g.gpuPct > 85) ? RGB(255, 110, 90) : RGB(150, 235, 165));
                RECT r1 = { colX, 3, colX + 58, 17 };
                DrawTextW(dcBuf, topStr, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(dcBuf, RGB(195, 210, 220));
                RECT r2 = { colX, 16, colX + 58, 30 };
                DrawTextW(dcBuf, botStr, -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                colX += 60;
            }
            else if (m & M_RAM) {
                swprintf_s(topStr, 32, L"RAM %d%%", g.ramPct);
                SetTextColor(dcBuf, RGB(195, 210, 220));
                RECT r1 = { colX, 9, colX + 58, 24 };
                DrawTextW(dcBuf, topStr, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                colX += 60;
            }
            if (m & M_NET) {
                if (g.rxKbps >= 1024) swprintf_s(topStr, 32, L"D %.1fM", g.rxKbps / 1024.0);
                else                  swprintf_s(topStr, 32, L"D %dK", g.rxKbps);
                if (g.txKbps >= 1024) swprintf_s(botStr, 32, L"U %.1fM", g.txKbps / 1024.0);
                else                  swprintf_s(botStr, 32, L"U %dK", g.txKbps);
                SetTextColor(dcBuf, RGB(115, 215, 255));
                RECT r1 = { colX, 3, colX + 58, 17 };
                DrawTextW(dcBuf, topStr, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(dcBuf, RGB(245, 195, 115));
                RECT r2 = { colX, 16, colX + 58, 30 };
                DrawTextW(dcBuf, botStr, -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                colX += 60;
            }
            if (m & M_PING) {
                if (g.pingMs >= 0) swprintf_s(topStr, 32, L"%d ms", g.pingMs);
                else               wcscpy_s(topStr, 32, L"ERR");
                COLORREF cPing = (g.pingMs < 0) ? RGB(255, 95, 95) :
                    (g.pingMs < 60 ? RGB(130, 235, 145) :
                        (g.pingMs < 130 ? RGB(255, 215, 95) : RGB(255, 105, 95)));
                SetTextColor(dcBuf, cPing);
                RECT r1 = { colX, 3, colX + 58, 17 };
                DrawTextW(dcBuf, topStr, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(dcBuf, RGB(150, 165, 175));
                RECT r2 = { colX, 16, colX + 58, 30 };
                DrawTextW(dcBuf, L"PING", -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                colX += 60;
            }
            if ((m & M_CPU) || (m & M_DISK)) {
                swprintf_s(topStr, 32, L"CPU %d%%", g.cpuPct);
                swprintf_s(botStr, 32, L"DSK %d%%", g.diskPct);
                SetTextColor(dcBuf, RGB(225, 230, 235));
                RECT r1 = { colX, 3, colX + 58, 17 };
                DrawTextW(dcBuf, topStr, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(dcBuf, RGB(165, 180, 190));
                RECT r2 = { colX, 16, colX + 58, 30 };
                DrawTextW(dcBuf, botStr, -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
        }
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, dcBuf, 0, 0, SRCCOPY);
        SelectObject(dcBuf, old);
        DeleteObject(bmp);
        DeleteDC(dcBuf);
        EndPaint(hwnd, &ps);
        break;
    }
    case WM_DESTROY:
        g.alive = false;
        UnregisterHotKey(hwnd, HK_TOGGLE_HUD);
        UnregisterHotKey(hwnd, HK_OPEN_PANEL);
        KillTimer(hwnd, TMR_ANIM);
        KillTimer(hwnd, TMR_LAYOUT);
        if (g.fontHud) DeleteObject(g.fontHud);
        if (g.brKey) DeleteObject(g.brKey);
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return 0;
}
static void AddCheck(HWND parent, LPCWSTR text, int id, int x, int y, int w) {
    HWND h = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        x, y, w, 22, parent, (HMENU)(UINT_PTR)id, NULL, NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
}
static LRESULT CALLBACK PanelWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g.fontUi = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        AddCheck(hwnd, L"GPU Usage", ID_CHK_GPU, 16, 14, 110);
        AddCheck(hwnd, L"RAM Usage", ID_CHK_RAM, 136, 14, 110);
        AddCheck(hwnd, L"Net Speed", ID_CHK_NET, 16, 40, 110);
        AddCheck(hwnd, L"Ping (ms)", ID_CHK_PING, 136, 40, 110);
        AddCheck(hwnd, L"CPU Usage", ID_CHK_CPU, 16, 66, 110);
        AddCheck(hwnd, L"Disk Load", ID_CHK_DISK, 136, 66, 110);
        HWND lblSrv = CreateWindowW(L"STATIC", L"Ping server:", WS_CHILD | WS_VISIBLE,
            16, 100, 90, 20, hwnd, NULL, NULL, NULL);
        SendMessageW(lblSrv, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        HWND cbo = CreateWindowW(L"COMBOBOX", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
            110, 97, 155, 110, hwnd, (HMENU)ID_CBO_SERVER, NULL, NULL);
        SendMessageW(cbo, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        for (int i = 0; i < 3; ++i) {
            SendMessageW(cbo, CB_ADDSTRING, 0, (LPARAM)kPingServers[i].label);
        }
        HWND lblOp = CreateWindowW(L"STATIC", L"Opacity:", WS_CHILD | WS_VISIBLE,
            16, 132, 85, 20, hwnd, NULL, NULL, NULL);
        SendMessageW(lblOp, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        HWND sldA = CreateWindowW(L"msctls_trackbar32", NULL, WS_CHILD | WS_VISIBLE | 0x0010,
            105, 130, 160, 24, hwnd, (HMENU)ID_SLD_ALPHA, NULL, NULL);
        SendMessageW(sldA, 0x0406, TRUE, MAKELONG(80, 255));
        HWND lblOff = CreateWindowW(L"STATIC", L"Tray gap:", WS_CHILD | WS_VISIBLE,
            16, 162, 85, 20, hwnd, NULL, NULL, NULL);
        SendMessageW(lblOff, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        HWND sldO = CreateWindowW(L"msctls_trackbar32", NULL, WS_CHILD | WS_VISIBLE | 0x0010,
            105, 160, 160, 24, hwnd, (HMENU)ID_SLD_OFFSET, NULL, NULL);
        SendMessageW(sldO, 0x0406, TRUE, MAKELONG(0, 120));
        HWND btnTog = CreateWindowW(L"BUTTON", L"Hide Metrics (Alt+S)", WS_CHILD | WS_VISIBLE,
            16, 194, 165, 28, hwnd, (HMENU)ID_BTN_TOGGLE, NULL, NULL);
        SendMessageW(btnTog, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        HWND btnEx = CreateWindowW(L"BUTTON", L"Exit", WS_CHILD | WS_VISIBLE,
            190, 194, 75, 28, hwnd, (HMENU)ID_BTN_EXIT, NULL, NULL);
        SendMessageW(btnEx, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
#if DEV_BUILD
        HWND lblDev = CreateWindowW(L"STATIC", L"DEV Easter Eggs:", WS_CHILD | WS_VISIBLE,
            16, 232, 130, 18, hwnd, NULL, NULL, NULL);
        SendMessageW(lblDev, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        const struct { LPCWSTR name; int id; } devBtns[] = {
        { L"Coffee",  ID_DEV_COFFEE },
        { L"Shades",  ID_DEV_SHADES },
        { L"Fire",    ID_DEV_FIRE },
        { L"Ice",     ID_DEV_ICE },
        { L"Rocket",  ID_DEV_ROCKET },
        { L"DJ",      ID_DEV_DJ },
        { L"Nirvana", ID_DEV_SONG1 },
        { L"Carti",   ID_DEV_SONG2 },
        { L"DOOM",    ID_DEV_SONG3 }
        };
        for (int i = 0; i < 9; ++i) {
            int col = i % 3;
            int row = i / 3;
            HWND b = CreateWindowW(L"BUTTON", devBtns[i].name, WS_CHILD | WS_VISIBLE,
                16 + col * 85, 254 + row * 28, 80, 24,
                hwnd, (HMENU)(UINT_PTR)devBtns[i].id, NULL, NULL);
            SendMessageW(b, WM_SETFONT, (WPARAM)g.fontUi, TRUE);
        }
#endif
        break;
    }
    case WM_HSCROLL:
        if (g.shared) {
            g.shared->alpha = (BYTE)SendDlgItemMessageW(hwnd, ID_SLD_ALPHA, 0x0400, 0, 0);
            g.shared->offsetFromTray = (int)SendDlgItemMessageW(hwnd, ID_SLD_OFFSET, 0x0400, 0, 0);
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (!g.shared) break;
        if (id >= ID_CHK_GPU && id <= ID_CHK_DISK) {
            DWORD m = 0;
            if (IsDlgButtonChecked(hwnd, ID_CHK_GPU) == BST_CHECKED) m |= M_GPU;
            if (IsDlgButtonChecked(hwnd, ID_CHK_RAM) == BST_CHECKED) m |= M_RAM;
            if (IsDlgButtonChecked(hwnd, ID_CHK_NET) == BST_CHECKED) m |= M_NET;
            if (IsDlgButtonChecked(hwnd, ID_CHK_PING) == BST_CHECKED) m |= M_PING;
            if (IsDlgButtonChecked(hwnd, ID_CHK_CPU) == BST_CHECKED) m |= M_CPU;
            if (IsDlgButtonChecked(hwnd, ID_CHK_DISK) == BST_CHECKED) m |= M_DISK;
            g.shared->metricsMask = m;
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        else if (id == ID_CBO_SERVER && HIWORD(wp) == CBN_SELCHANGE) {
            g.shared->pingServerIdx = (int)SendDlgItemMessageW(hwnd, ID_CBO_SERVER, CB_GETCURSEL, 0, 0);
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        else if (id == ID_BTN_TOGGLE) {
            g.shared->hudVisible = !g.shared->hudVisible;
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        else if (id == ID_BTN_EXIT) {
            g.shared->requestQuit = true;
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        else if (id >= ID_DEV_COFFEE && id <= ID_DEV_SONG3) {
            g.shared->debugEggTrigger = (id - ID_DEV_COFFEE) + 1;
            PostMessageW(g.hudWnd, WM_SNAIL_SYNC, 0, 0);
        }
        break;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_DESTROY:
        if (g.fontUi) DeleteObject(g.fontUi);
        break;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return 0;
}
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    bool openPanelOnly = false;
    LPWSTR cmd = GetCommandLineW();
    if (cmd && wcsstr(cmd, L"--panel")) {
        openPanelOnly = true;
    }
    g.hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SharedConfig), MAP_NAME);
    if (!g.hMap) return 1;
    bool isNew = (GetLastError() != ERROR_ALREADY_EXISTS);
    g.shared = (SharedConfig*)MapViewOfFile(g.hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedConfig));
    if (!g.shared) {
        CloseHandle(g.hMap);
        return 1;
    }
    if (isNew || g.shared->version != 3) {
        g.shared->version = 3;
        g.shared->metricsMask = M_GPU | M_RAM | M_NET | M_PING | M_CPU | M_DISK;
        g.shared->pingServerIdx = 0;
        g.shared->offsetFromTray = 8;
        g.shared->alpha = 245;
        g.shared->hudVisible = true;
        g.shared->requestQuit = false;
        g.shared->debugEggTrigger = 0;
    }
    HWND hExistingHud = FindWindowW(HUD_CLASS, NULL);
    if (hExistingHud) {
        HWND hExistingPanel = FindWindowW(PANEL_CLASS, NULL);
        if (hExistingPanel) {
            ShowWindow(hExistingPanel, SW_SHOWNORMAL);
            SetForegroundWindow(hExistingPanel);
        }
        UnmapViewOfFile(g.shared);
        CloseHandle(g.hMap);
        return 0;
    }
    g.alive = true;
    g.brKey = CreateSolidBrush(COLOR_KEY_BG);
    g.brDark = CreateSolidBrush(RGB(242, 244, 248));
    WNDCLASSW wcHud = { 0 };
    wcHud.lpfnWndProc = HudWndProc;
    wcHud.hInstance = hInst;
    wcHud.lpszClassName = HUD_CLASS;
    wcHud.hCursor = LoadCursor(NULL, IDC_HAND);
    RegisterClassW(&wcHud);
    WNDCLASSW wcPan = { 0 };
    wcPan.lpfnWndProc = PanelWndProc;
    wcPan.hInstance = hInst;
    wcPan.lpszClassName = PANEL_CLASS;
    wcPan.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcPan.hbrBackground = g.brDark;
    RegisterClassW(&wcPan);
    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE;
    g.hudWnd = CreateWindowExW(exStyle, HUD_CLASS, L"holy-snail-hud",
        WS_POPUP, 100, 100, 320, 32,
        NULL, NULL, hInst, NULL);
    SetLayeredWindowAttributes(g.hudWnd, COLOR_KEY_BG, g.shared->alpha, LWA_COLORKEY | LWA_ALPHA);
    PositionHudNearTray();
    ShowWindow(g.hudWnd, SW_SHOWNA);
#if DEV_BUILD
    int panH = 385;
#else
    int panH = 268;
#endif
    int sx = (GetSystemMetrics(SM_CXSCREEN) - 295) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - panH) / 2;
    g.panelWnd = CreateWindowW(PANEL_CLASS, L"holy-snail control panel",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        sx, sy, 295, panH,
        NULL, NULL, hInst, NULL);
    SyncPanelControls();
    if (openPanelOnly) {
        ShowWindow(g.panelWnd, SW_SHOWNORMAL);
    }
    HANDLE hThread = CreateThread(NULL, 0, TelemetryThread, NULL, 0, NULL);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g.alive = false;
    if (hThread) {
        WaitForSingleObject(hThread, 2500);
        CloseHandle(hThread);
    }
    if (g.brDark) DeleteObject(g.brDark);
    UnmapViewOfFile(g.shared);
    CloseHandle(g.hMap);
    return 0;
}