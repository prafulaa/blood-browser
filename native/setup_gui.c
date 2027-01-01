#include <windows.h>
#include <dwmapi.h>
#include <winhttp.h>
#include <shlobj.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

static HWND g_hwnd = NULL;
static HFONT g_font_h1 = NULL;
static HFONT g_font_ui = NULL;
static HFONT g_font_sm = NULL;
static int g_state = 0; // 0=Ready, 1=Installing, 2=Done, 3=Error
static int g_progress = 0;
static wchar_t g_status[256] = L"Ready to install Blood Browser to %LOCALAPPDATA%\\Programs\\BloodBrowser";
static wchar_t g_exe_path[MAX_PATH] = {0};

static int download_to_file(const wchar_t* host, const wchar_t* path, const wchar_t* dest_file) {
    HINTERNET hSess = WinHttpOpen(L"BloodBrowserSetup/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSess) return 0;
    HINTERNET hConn = WinHttpConnect(hSess, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConn) { WinHttpCloseHandle(hSess); return 0; }
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) { WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return 0; }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (ok) ok = WinHttpReceiveResponse(hReq, NULL);
    if (!ok) { WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return 0; }

    HANDLE hf = CreateFileW(dest_file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) { WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return 0; }

    BYTE buf[16384];
    DWORD avail = 0, read = 0, written = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        DWORD to_read = avail < sizeof(buf) ? avail : sizeof(buf);
        if (!WinHttpReadData(hReq, buf, to_read, &read) || read == 0) break;
        WriteFile(hf, buf, read, &written, NULL);
    }
    CloseHandle(hf);
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    return 1;
}

static void create_shortcut(const wchar_t* lnk_path, const wchar_t* target, const wchar_t* workdir, const wchar_t* icon) {
    IShellLinkW* psl = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void**)&psl)) && psl) {
        psl->lpVtbl->SetPath(psl, target);
        psl->lpVtbl->SetWorkingDirectory(psl, workdir);
        psl->lpVtbl->SetDescription(psl, L"Blood Browser - Fast Zero-Ad Native Browser");
        if (icon && GetFileAttributesW(icon) != INVALID_FILE_ATTRIBUTES) {
            psl->lpVtbl->SetIconLocation(psl, icon, 0);
        }
        IPersistFile* ppf = NULL;
        if (SUCCEEDED(psl->lpVtbl->QueryInterface(psl, &IID_IPersistFile, (void**)&ppf)) && ppf) {
            ppf->lpVtbl->Save(ppf, lnk_path, TRUE);
            ppf->lpVtbl->Release(ppf);
        }
        psl->lpVtbl->Release(psl);
    }
}

static DWORD WINAPI install_thread(LPVOID unused) {
    (void)unused;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    wchar_t local[MAX_PATH] = {0};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    wchar_t dir[MAX_PATH], native_dir[MAX_PATH], ico_path[MAX_PATH], uninst_path[MAX_PATH];
    swprintf(dir, MAX_PATH, L"%s\\Programs\\BloodBrowser", local);
    swprintf(native_dir, MAX_PATH, L"%s\\native", dir);
    CreateDirectoryW(dir, NULL);
    CreateDirectoryW(native_dir, NULL);
    swprintf(g_exe_path, MAX_PATH, L"%s\\blood-browser.exe", dir);
    swprintf(ico_path, MAX_PATH, L"%s\\app.ico", native_dir);
    swprintf(uninst_path, MAX_PATH, L"%s\\uninstall.ps1", dir);

    wcscpy_s(g_status, 256, L"Downloading blood-browser.exe from GitHub Releases...");
    g_progress = 20;
    InvalidateRect(g_hwnd, NULL, FALSE);

    if (!download_to_file(L"github.com", L"/prafulaa/blood-browser/releases/download/v1.0.0/blood-browser.exe", g_exe_path)) {
        g_state = 3;
        wcscpy_s(g_status, 256, L"Download failed. Check your internet connection and retry.");
        InvalidateRect(g_hwnd, NULL, FALSE);
        CoUninitialize();
        return 1;
    }

    wcscpy_s(g_status, 256, L"Downloading app icon & uninstaller...");
    g_progress = 60;
    InvalidateRect(g_hwnd, NULL, FALSE);
    download_to_file(L"raw.githubusercontent.com", L"/prafulaa/blood-browser/main/native/app.ico", ico_path);
    download_to_file(L"raw.githubusercontent.com", L"/prafulaa/blood-browser/main/uninstall.ps1", uninst_path);

    wcscpy_s(g_status, 256, L"Creating Start Menu and Desktop shortcuts...");
    g_progress = 85;
    InvalidateRect(g_hwnd, NULL, FALSE);

    wchar_t start_dir[MAX_PATH] = {0}, desk_dir[MAX_PATH] = {0}, lnk[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, 0, start_dir))) {
        swprintf(lnk, MAX_PATH, L"%s\\Blood Browser.lnk", start_dir);
        create_shortcut(lnk, g_exe_path, dir, ico_path);
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, desk_dir))) {
        swprintf(lnk, MAX_PATH, L"%s\\Blood Browser.lnk", desk_dir);
        create_shortcut(lnk, g_exe_path, dir, ico_path);
    }

    // Register in HKCU Uninstall
    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\BloodBrowser", 0, NULL, 0, KEY_WRITE, NULL, &hk, NULL) == ERROR_SUCCESS) {
        const wchar_t* name = L"Blood Browser";
        const wchar_t* ver = L"1.0.0";
        const wchar_t* pub = L"Blood Browser";
        wchar_t ucmd[MAX_PATH + 64];
        swprintf(ucmd, MAX_PATH + 64, L"powershell -NoProfile -ExecutionPolicy Bypass -File \"%s\"", uninst_path);
        RegSetValueExW(hk, L"DisplayName", 0, REG_SZ, (const BYTE*)name, (DWORD)((wcslen(name) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"DisplayVersion", 0, REG_SZ, (const BYTE*)ver, (DWORD)((wcslen(ver) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"Publisher", 0, REG_SZ, (const BYTE*)pub, (DWORD)((wcslen(pub) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"InstallLocation", 0, REG_SZ, (const BYTE*)dir, (DWORD)((wcslen(dir) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"DisplayIcon", 0, REG_SZ, (const BYTE*)ico_path, (DWORD)((wcslen(ico_path) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"UninstallString", 0, REG_SZ, (const BYTE*)ucmd, (DWORD)((wcslen(ucmd) + 1) * sizeof(wchar_t)));
        RegCloseKey(hk);
    }

    g_progress = 100;
    g_state = 2;
    wcscpy_s(g_status, 256, L"Blood Browser installed successfully!");
    InvalidateRect(g_hwnd, NULL, FALSE);
    CoUninitialize();
    return 0;
}

static LRESULT CALLBACK setup_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(22, 24, 29));
            FillRect(hdc, &rc, bg); DeleteObject(bg);

            SetBkMode(hdc, TRANSPARENT);
            SelectObject(hdc, g_font_h1);
            SetTextColor(hdc, RGB(232, 234, 237));
            RECT rt = {28, 28, rc.right - 28, 66};
            DrawTextW(hdc, L"Blood Browser Setup", -1, &rt, DT_LEFT | DT_SINGLELINE);

            SelectObject(hdc, g_font_sm);
            SetTextColor(hdc, RGB(154, 160, 166));
            RECT rs = {28, 68, rc.right - 28, 92};
            DrawTextW(hdc, L"Zero Ads  |  Zero Trackers  |  Blood Core + WebView2  |  v1.0.0", -1, &rs, DT_LEFT | DT_SINGLELINE);

            SelectObject(hdc, g_font_ui);
            SetTextColor(hdc, g_state == 3 ? RGB(248, 113, 113) : (g_state == 2 ? RGB(52, 168, 83) : RGB(220, 224, 230)));
            RECT rmsg = {28, 114, rc.right - 28, 162};
            DrawTextW(hdc, g_status, -1, &rmsg, DT_LEFT | DT_WORDBREAK);

            // Progress bar
            RECT rbar_bg = {28, 170, rc.right - 28, 184};
            HBRUSH br_bg = CreateSolidBrush(RGB(40, 44, 52));
            FillRect(hdc, &rbar_bg, br_bg); DeleteObject(br_bg);
            if (g_progress > 0) {
                int pw = ((rbar_bg.right - rbar_bg.left) * g_progress) / 100;
                RECT rbar_fg = {rbar_bg.left, rbar_bg.top, rbar_bg.left + pw, rbar_bg.bottom};
                HBRUSH br_fg = CreateSolidBrush(g_state == 2 ? RGB(52, 168, 83) : RGB(220, 53, 69));
                FillRect(hdc, &rbar_fg, br_fg); DeleteObject(br_fg);
            }

            // Primary Action Button
            RECT rbtn = {rc.right - 188, rc.bottom - 62, rc.right - 28, rc.bottom - 22};
            HBRUSH br_btn = CreateSolidBrush(g_state == 2 ? RGB(52, 168, 83) : RGB(220, 53, 69));
            HPEN pen = CreatePen(PS_SOLID, 1, g_state == 2 ? RGB(52, 168, 83) : RGB(220, 53, 69));
            SelectObject(hdc, br_btn); SelectObject(hdc, pen);
            RoundRect(hdc, rbtn.left, rbtn.top, rbtn.right, rbtn.bottom, 10, 10);
            DeleteObject(br_btn); DeleteObject(pen);
            SetTextColor(hdc, RGB(255, 255, 255));
            SelectObject(hdc, g_font_ui);
            const wchar_t* lbl = (g_state == 0) ? L"Install" : (g_state == 1 ? L"Installing..." : (g_state == 2 ? L"Launch" : L"Retry"));
            DrawTextW(hdc, lbl, -1, &rbtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            RECT rc; GetClientRect(hwnd, &rc);
            RECT rbtn = {rc.right - 188, rc.bottom - 62, rc.right - 28, rc.bottom - 22};
            POINT pt = {LOWORD(lParam), HIWORD(lParam)};
            if (PtInRect(&rbtn, pt)) {
                if (g_state == 0 || g_state == 3) {
                    g_state = 1;
                    g_progress = 5;
                    CreateThread(NULL, 0, install_thread, NULL, 0, NULL);
                    InvalidateRect(hwnd, NULL, FALSE);
                } else if (g_state == 2 && g_exe_path[0]) {
                    ShellExecuteW(NULL, L"open", g_exe_path, NULL, NULL, SW_SHOWNORMAL);
                    PostQuitMessage(0);
                }
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmd, int show) {
    (void)hPrev; (void)cmd; (void)show;
    SetProcessDPIAware();
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = setup_wnd_proc;
    wc.hInstance = hInst;
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"BloodBrowserSetupWnd";
    RegisterClassExW(&wc);

    g_font_h1 = CreateFontW(-24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_font_ui = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_font_sm = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

    g_hwnd = CreateWindowExW(0, L"BloodBrowserSetupWnd", L"Blood Browser Setup",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, 520, 310, NULL, NULL, hInst, NULL);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
