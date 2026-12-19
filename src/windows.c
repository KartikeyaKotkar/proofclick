#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <mmsystem.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const unsigned char snap_wav[] = {
#include "snap.inc"
};

#define WM_TRAYICON (WM_APP + 1)
#define ID_TRAY_MUTE 1001
#define ID_TRAY_TEST 1002
#define ID_TRAY_AUTOSTART 1003
#define ID_TRAY_QUIT 1004
#define MAX_BYTES (1024 * 1024)

static struct {
    BCRYPT_ALG_HANDLE hmac_alg;
    uint8_t key[32];
    uint8_t previous[32];
    enum { UNKNOWN, EMPTY, TEXT } baseline;
    bool muted;
    UINT fmt_exclude;
    UINT fmt_concealed;
    NOTIFYICONDATAW nid;
} app;

static bool ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++)
        diff |= a[i] ^ b[i];
    return diff == 0;
}

static void play_snap(void)
{
    if (!app.muted)
        PlaySoundW((LPCWSTR)snap_wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static void clear_baseline(void)
{
    SecureZeroMemory(app.previous, sizeof(app.previous));
    app.baseline = EMPTY;
}

static bool is_autostart_enabled(void)
{
    HKEY hkey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hkey) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, size = 0;
    LONG rc = RegQueryValueExW(hkey, L"ProofClick", NULL, &type, NULL, &size);
    RegCloseKey(hkey);
    return rc == ERROR_SUCCESS;
}

static void set_autostart(bool enable)
{
    HKEY hkey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS)
        return;
    if (enable) {
        wchar_t exe[MAX_PATH];
        DWORD len = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            wchar_t quoted[MAX_PATH + 4];
            swprintf(quoted, MAX_PATH + 4, L"\"%ls\"", exe);
            RegSetValueExW(hkey, L"ProofClick", 0, REG_SZ,
                           (const BYTE *)quoted,
                           (DWORD)((wcslen(quoted) + 1) * sizeof(wchar_t)));
        }
    } else {
        RegDeleteValueW(hkey, L"ProofClick");
    }
    RegCloseKey(hkey);
}

static void handle_clipboard(HWND hwnd)
{
    if ((app.fmt_exclude && IsClipboardFormatAvailable(app.fmt_exclude)) ||
        (app.fmt_concealed && IsClipboardFormatAvailable(app.fmt_concealed)))
        return;

    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        clear_baseline();
        return;
    }

    if (!OpenClipboard(hwnd))
        return;

    HANDLE hdata = GetClipboardData(CF_UNICODETEXT);
    if (!hdata) {
        CloseClipboard();
        clear_baseline();
        return;
    }

    const wchar_t *wtext = (const wchar_t *)GlobalLock(hdata);
    if (!wtext) {
        CloseClipboard();
        return;
    }

    SIZE_T max_chars = GlobalSize(hdata) / sizeof(wchar_t);
    size_t len = wcsnlen(wtext, max_chars);
    if (len == 0 || len * sizeof(wchar_t) > MAX_BYTES) {
        GlobalUnlock(hdata);
        CloseClipboard();
        return;
    }

    uint8_t digest[32] = {0};
    BCRYPT_HASH_HANDLE hhash = NULL;
    bool hashed = false;
    if (BCryptCreateHash(app.hmac_alg, &hhash, NULL, 0, app.key, sizeof(app.key), 0) == 0) {
        if (BCryptHashData(hhash, (PUCHAR)wtext, (ULONG)(len * sizeof(wchar_t)), 0) == 0 &&
            BCryptFinishHash(hhash, digest, sizeof(digest), 0) == 0) {
            hashed = true;
        }
        BCryptDestroyHash(hhash);
    }

    GlobalUnlock(hdata);
    CloseClipboard();

    if (!hashed)
        return;

    bool changed = app.baseline == EMPTY ||
                   (app.baseline == TEXT && !ct_equal(digest, app.previous, sizeof(digest)));
    memcpy(app.previous, digest, sizeof(digest));
    app.baseline = TEXT;
    SecureZeroMemory(digest, sizeof(digest));

    if (changed)
        play_snap();
}

static void show_tray_menu(HWND hwnd)
{
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;

    AppendMenuW(menu, MF_STRING | (app.muted ? MF_CHECKED : 0), ID_TRAY_MUTE, L"Mute");
    AppendMenuW(menu, MF_STRING, ID_TRAY_TEST, L"Test Snap");
    AppendMenuW(menu, MF_STRING | (is_autostart_enabled() ? MF_CHECKED : 0),
                ID_TRAY_AUTOSTART, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_TRAY_QUIT, L"Quit ProofClick");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_CLIPBOARDUPDATE:
        handle_clipboard(hwnd);
        return 0;
    case WM_TRAYICON:
        if (lparam == WM_RBUTTONUP || lparam == WM_LBUTTONUP)
            show_tray_menu(hwnd);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case ID_TRAY_MUTE:
            app.muted = !app.muted;
            wcsncpy(app.nid.szTip,
                    app.muted ? L"ProofClick (Muted)" : L"ProofClick (Active)",
                    ARRAYSIZE(app.nid.szTip) - 1);
            app.nid.szTip[ARRAYSIZE(app.nid.szTip) - 1] = L'\0';
            Shell_NotifyIconW(NIM_MODIFY, &app.nid);
            break;
        case ID_TRAY_TEST:
            PlaySoundW((LPCWSTR)snap_wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
            break;
        case ID_TRAY_AUTOSTART:
            set_autostart(!is_autostart_enabled());
            break;
        case ID_TRAY_QUIT:
            DestroyWindow(hwnd);
            break;
        }
        return 0;
    case WM_DESTROY:
        RemoveClipboardFormatListener(hwnd);
        Shell_NotifyIconW(NIM_DELETE, &app.nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE prev, LPWSTR cmdline, int show)
{
    (void)prev;
    (void)cmdline;
    (void)show;

    if (BCryptOpenAlgorithmProvider(&app.hmac_alg, BCRYPT_SHA256_ALGORITHM, NULL,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return 1;
    if (BCryptGenRandom(NULL, app.key, sizeof(app.key), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        BCryptCloseAlgorithmProvider(app.hmac_alg, 0);
        return 1;
    }

    app.fmt_exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    app.fmt_concealed = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"ProofClickWatcher";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"ProofClick", 0,
                                0, 0, 0, 0, HWND_MESSAGE, NULL, hinst, NULL);
    if (!hwnd || !AddClipboardFormatListener(hwnd)) {
        BCryptCloseAlgorithmProvider(app.hmac_alg, 0);
        return 1;
    }

    app.nid.cbSize = sizeof(app.nid);
    app.nid.hWnd = hwnd;
    app.nid.uID = 1;
    app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    app.nid.uCallbackMessage = WM_TRAYICON;
    app.nid.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(1));
    if (!app.nid.hIcon)
        app.nid.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wcsncpy(app.nid.szTip, L"ProofClick (Active)", ARRAYSIZE(app.nid.szTip) - 1);
    app.nid.szTip[ARRAYSIZE(app.nid.szTip) - 1] = L'\0';
    Shell_NotifyIconW(NIM_ADD, &app.nid);

    // Establish silent baseline from current clipboard contents.
    handle_clipboard(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SecureZeroMemory(app.key, sizeof(app.key));
    SecureZeroMemory(app.previous, sizeof(app.previous));
    BCryptCloseAlgorithmProvider(app.hmac_alg, 0);
    return 0;
}
