#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:WinMainCRTStartup")


#define HUD_CLASS        L"HolySnailHudClass"
#define CFG_CLASS        L"HolySnailControlClass"
#define MAP_NAME         L"Local\\HolySnailSharedMem_v3"
#define WM_SNAIL_SYNC    (WM_USER + 102)

enum MetricFlags {
    METRIC_FPS = 1 << 0,
    METRIC_GPU = 1 << 1,
    METRIC_CPU = 1 << 2,
    METRIC_RAM = 1 << 3,
    METRIC_PING = 1 << 4,
    METRIC_VIZ = 1 << 5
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
};
#pragma pack(pop)

enum ControlIds {
    ID_CHK_FPS = 101,
    ID_CHK_GPU,
    ID_CHK_CPU,
    ID_CHK_RAM,
    ID_CHK_PING,
    ID_CHK_VIZ,
    ID_BTN_SRV_CF,
    ID_BTN_SRV_GG,
    ID_BTN_OFF_MINUS,
    ID_BTN_OFF_PLUS,
    ID_BTN_ALPHA_MINUS,
    ID_BTN_ALPHA_PLUS,
    ID_BTN_TOGGLE_HUD,
    ID_BTN_QUIT
};

static HANDLE g_hMap = NULL;
static SharedConfig* g_cfg = NULL;
static HFONT g_fontTitle = NULL;
static HFONT g_fontUi = NULL;
static HFONT g_fontSmall = NULL;
static HBRUSH g_brBg = NULL;

static void NotifyHud() {
    HWND hHud = FindWindowW(HUD_CLASS, NULL);
    if (hHud) {
        PostMessageW(hHud, WM_SNAIL_SYNC, 0, 0);
    }
}

static void EnsureHudRunning() {
    if (FindWindowW(HUD_CLASS, NULL)) return;

    WCHAR path[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, path, MAX_PATH);
    LPWSTR slash = path;
    for (LPWSTR p = path; *p; ++p) {
        if (*p == L'\\' || *p == L'/') slash = p + 1;
    }
    wcscpy_s(slash, MAX_PATH - (slash - path), L"cpu gpu.exe");

    SHELLEXECUTEINFOW sei = { 0 };
    sei.cbSize = sizeof(SHELLEXECUTEINFOW);
    sei.lpFile = path;
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);
}

static void SyncUiFromShared(HWND hwnd) {
    if (!g_cfg) return;
    CheckDlgButton(hwnd, ID_CHK_FPS, (g_cfg->metricsMask & METRIC_FPS) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_CHK_GPU, (g_cfg->metricsMask & METRIC_GPU) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_CHK_CPU, (g_cfg->metricsMask & METRIC_CPU) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_CHK_RAM, (g_cfg->metricsMask & METRIC_RAM) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_CHK_PING, (g_cfg->metricsMask & METRIC_PING) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_CHK_VIZ, (g_cfg->metricsMask & METRIC_VIZ) ? BST_CHECKED : BST_UNCHECKED);

    SetDlgItemTextW(hwnd, ID_BTN_TOGGLE_HUD, g_cfg->hudVisible ? L"Hide HUD (Alt+O)" : L"Show HUD (Alt+O)");
    InvalidateRect(hwnd, NULL, FALSE);
}

static LRESULT CALLBACK ControlWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_fontTitle = CreateFontW(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_fontUi = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_fontSmall = CreateFontW(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        auto mkBtn = [&](LPCWSTR text, int id, int x, int y, int w, int h) {
            HWND b = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                x, y, w, h, hwnd, (HMENU)(UINT_PTR)id, NULL, NULL);
            SendMessageW(b, WM_SETFONT, (WPARAM)g_fontUi, TRUE);
            };
        auto mkChk = [&](LPCWSTR text, int id, int x, int y, int w, int h) {
            HWND c = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                x, y, w, h, hwnd, (HMENU)(UINT_PTR)id, NULL, NULL);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_fontUi, TRUE);
            };

        mkChk(L"FPS", ID_CHK_FPS, 24, 58, 95, 22);
        mkChk(L"GPU Temp", ID_CHK_GPU, 130, 58, 95, 22);
        mkChk(L"CPU %", ID_CHK_CPU, 236, 58, 95, 22);
        mkChk(L"RAM %", ID_CHK_RAM, 24, 86, 95, 22);
        mkChk(L"Ping", ID_CHK_PING, 130, 86, 95, 22);
        mkChk(L"Equalizer", ID_CHK_VIZ, 236, 86, 110, 22);

        mkBtn(L"Cloudflare (1.1.1.1)", ID_BTN_SRV_CF, 24, 132, 155, 28);
        mkBtn(L"Google (8.8.8.8)", ID_BTN_SRV_GG, 189, 132, 155, 28);

        mkBtn(L"- Offset", ID_BTN_OFF_MINUS, 24, 188, 74, 26);
        mkBtn(L"+ Offset", ID_BTN_OFF_PLUS, 104, 188, 74, 26);
        mkBtn(L"- Alpha", ID_BTN_ALPHA_MINUS, 192, 188, 74, 26);
        mkBtn(L"+ Alpha", ID_BTN_ALPHA_PLUS, 272, 188, 74, 26);

        mkBtn(L"Hide HUD (Alt+O)", ID_BTN_TOGGLE_HUD, 24, 236, 200, 30);
        mkBtn(L"Exit", ID_BTN_QUIT, 234, 236, 110, 30);

        SyncUiFromShared(hwnd);
        break;
    }
    case WM_COMMAND: {
        if (!g_cfg) break;
        int id = LOWORD(wp);

        if (id >= ID_CHK_FPS && id <= ID_CHK_VIZ) {
            DWORD mask = 0;
            if (IsDlgButtonChecked(hwnd, ID_CHK_FPS) == BST_CHECKED) mask |= METRIC_FPS;
            if (IsDlgButtonChecked(hwnd, ID_CHK_GPU) == BST_CHECKED) mask |= METRIC_GPU;
            if (IsDlgButtonChecked(hwnd, ID_CHK_CPU) == BST_CHECKED) mask |= METRIC_CPU;
            if (IsDlgButtonChecked(hwnd, ID_CHK_RAM) == BST_CHECKED) mask |= METRIC_RAM;
            if (IsDlgButtonChecked(hwnd, ID_CHK_PING) == BST_CHECKED) mask |= METRIC_PING;
            if (IsDlgButtonChecked(hwnd, ID_CHK_VIZ) == BST_CHECKED) mask |= METRIC_VIZ;
            g_cfg->metricsMask = mask;
        }
        else if (id == ID_BTN_SRV_CF) {
            g_cfg->pingServerIdx = 0;
        }
        else if (id == ID_BTN_SRV_GG) {
            g_cfg->pingServerIdx = 1;
        }
        else if (id == ID_BTN_OFF_MINUS) {
            g_cfg->offsetFromTray -= 12;
            if (g_cfg->offsetFromTray < 4) g_cfg->offsetFromTray = 4;
        }
        else if (id == ID_BTN_OFF_PLUS) {
            g_cfg->offsetFromTray += 12;
            if (g_cfg->offsetFromTray > 1400) g_cfg->offsetFromTray = 1400;
        }
        else if (id == ID_BTN_ALPHA_MINUS) {
            int a = (int)g_cfg->alpha - 20;
            g_cfg->alpha = (BYTE)(a < 90 ? 90 : a);
        }
        else if (id == ID_BTN_ALPHA_PLUS) {
            int a = (int)g_cfg->alpha + 20;
            g_cfg->alpha = (BYTE)(a > 255 ? 255 : a);
        }
        else if (id == ID_BTN_TOGGLE_HUD) {
            g_cfg->hudVisible = !g_cfg->hudVisible;
        }
        else if (id == ID_BTN_QUIT) {
            g_cfg->requestQuit = true;
            NotifyHud();
            DestroyWindow(hwnd);
            return 0;
        }

        EnsureHudRunning();
        NotifyHud();
        SyncUiFromShared(hwnd);
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, RGB(230, 238, 228));
        SetBkColor(hdc, RGB(26, 28, 30));
        return (LRESULT)g_brBg;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_brBg);

        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, g_fontTitle);
        SetTextColor(hdc, RGB(145, 218, 78));
        RECT rHead = { 24, 16, 350, 42 };
        DrawTextW(hdc, L"holy-snail  |  Control Panel", -1, &rHead, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, g_fontSmall);
        SetTextColor(hdc, RGB(155, 165, 160));

        WCHAR info[128] = { 0 };
        if (g_cfg) {
            wsprintfW(info, L"Server: %s   |   Offset: %d px   |   Alpha: %d",
                g_cfg->pingServerIdx == 0 ? L"Cloudflare" : L"Google",
                g_cfg->offsetFromTray, (int)g_cfg->alpha);
        }
        RECT rInfo = { 24, 166, 350, 184 };
        DrawTextW(hdc, info, -1, &rInfo, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        EndPaint(hwnd, &ps);
        break;
    }
    case WM_DESTROY:
        if (g_fontTitle) DeleteObject(g_fontTitle);
        if (g_fontUi) DeleteObject(g_fontUi);
        if (g_fontSmall) DeleteObject(g_fontSmall);
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    HWND hExisting = FindWindowW(CFG_CLASS, NULL);
    if (hExisting) {
        ShowWindow(hExisting, SW_RESTORE);
        SetForegroundWindow(hExisting);
        return 0;
    }

    g_hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SharedConfig), MAP_NAME);
    if (!g_hMap) return 1;

    bool isNew = (GetLastError() != ERROR_ALREADY_EXISTS);
    g_cfg = (SharedConfig*)MapViewOfFile(g_hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedConfig));
    if (!g_cfg) return 1;

    if (isNew || g_cfg->version != 3) {
        g_cfg->version = 3;
        g_cfg->metricsMask = METRIC_FPS | METRIC_GPU | METRIC_CPU | METRIC_RAM | METRIC_PING | METRIC_VIZ;
        g_cfg->pingServerIdx = 0;
        g_cfg->offsetFromTray = 8;
        g_cfg->alpha = 245;
        g_cfg->hudVisible = true;
        g_cfg->requestQuit = false;
        g_cfg->debugEggTrigger = 0;
    }

    EnsureHudRunning();

    g_brBg = CreateSolidBrush(RGB(26, 28, 30));

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = ControlWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = CFG_CLASS;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_brBg;
    RegisterClassW(&wc);
    int winW = 376;
    int winH = 318;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    HWND hwnd = CreateWindowExW(0, CFG_CLASS, L"holy-snail control",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        sx, sy, winW, winH,
        NULL, NULL, hInst, NULL);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_brBg) DeleteObject(g_brBg);
    if (g_cfg) UnmapViewOfFile(g_cfg);
    if (g_hMap) CloseHandle(g_hMap);
    return 0;
}
int main() {
    return WinMain(GetModuleHandleW(NULL), NULL, GetCommandLineA(), SW_SHOWNORMAL);
}