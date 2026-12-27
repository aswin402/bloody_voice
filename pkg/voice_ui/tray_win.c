// Native Windows System Tray (Notification Area) toggle for bloody-voice using Shell_NotifyIconW.
// Left-click toggles Bloody Voice ON / OFF (like Wi-Fi/Bluetooth); right-click opens the quick menu.

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#define WM_BV_TRAY (WM_USER + 42)
#define IDM_POWER    1001
#define IDM_DICTATE  1002
#define IDM_PILL     1003
#define IDM_REALTIME 1004
#define IDM_RECORD   1005
#define IDM_QUIT     1006

typedef struct {
    HWND hwnd;
    NOTIFYICONDATAW nid;
    HICON icon_on;
    HICON icon_off;
    HICON icon_rec;
    int opened;
    int active;
    int phase;
    int style;
    int pill_visible;
    char model_label[96];
    char pending_cmd[128];
} WinTrayCtx;

static WinTrayCtx g_wt;

static void wt_queue_cmd(const char *cmd) {
    if (!cmd) return;
    strncpy(g_wt.pending_cmd, cmd, sizeof(g_wt.pending_cmd) - 1);
    g_wt.pending_cmd[sizeof(g_wt.pending_cmd) - 1] = '\0';
}

static HICON make_dot_icon(COLORREF bg, COLORREF fg) {
    HDC screen = GetDC(NULL);
    HDC dc = CreateCompatibleDC(screen);
    static const uint8_t zero_mask[32] = { 0 };
    HBITMAP color_bmp = CreateCompatibleBitmap(screen, 16, 16);
    HBITMAP mask_bmp = CreateBitmap(16, 16, 1, 1, zero_mask);
    HGDIOBJ old = SelectObject(dc, color_bmp);

    HBRUSH br_bg = CreateSolidBrush(bg);
    HBRUSH br_fg = CreateSolidBrush(fg);
    RECT r = { 0, 0, 16, 16 };
    FillRect(dc, &r, br_bg);
    RECT bar1 = { 3, 6, 5, 10 };
    RECT bar2 = { 7, 3, 9, 13 };
    RECT bar3 = { 11, 6, 13, 10 };
    FillRect(dc, &bar1, br_fg);
    FillRect(dc, &bar2, br_fg);
    FillRect(dc, &bar3, br_fg);

    SelectObject(dc, old);
    DeleteObject(br_bg);
    DeleteObject(br_fg);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);

    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask_bmp;
    ii.hbmColor = color_bmp;
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(color_bmp);
    DeleteObject(mask_bmp);
    return ic;
}

static void show_win_menu(HWND hwnd) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (g_wt.active ? MF_CHECKED : 0), IDM_POWER,
        g_wt.active ? L"Bloody Voice: ON" : L"Bloody Voice: OFF");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_wt.active ? 0 : MF_GRAYED), IDM_DICTATE,
        g_wt.phase == 1 ? L"Stop Dictating" : L"Start Dictating");
    AppendMenuW(m, MF_STRING | (g_wt.active ? 0 : MF_GRAYED) | (g_wt.pill_visible ? MF_CHECKED : 0),
        IDM_PILL, L"Floating Pill");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_wt.style == 1 ? MF_CHECKED : 0), IDM_REALTIME, L"Realtime Cursor (Wispr Flow)");
    AppendMenuW(m, MF_STRING | (g_wt.style == 0 ? MF_CHECKED : 0), IDM_RECORD, L"Record & Text");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_QUIT, L"Quit Bloody Voice");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(m);

    switch (cmd) {
        case IDM_POWER:    wt_queue_cmd("power_toggle"); break;
        case IDM_DICTATE:  wt_queue_cmd("toggle"); break;
        case IDM_PILL:     wt_queue_cmd("pill_toggle"); break;
        case IDM_REALTIME: wt_queue_cmd("mode:realtime"); break;
        case IDM_RECORD:   wt_queue_cmd("mode:record"); break;
        case IDM_QUIT:     wt_queue_cmd("quit"); break;
        default: break;
    }
}

static LRESULT CALLBACK wt_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_BV_TRAY) {
        if (lp == WM_LBUTTONUP) {
            wt_queue_cmd("power_toggle");
            return 0;
        }
        if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            show_win_menu(hwnd);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int32_t bv_tray_open(void) {
    if (g_wt.opened) return 0;
    memset(&g_wt, 0, sizeof(g_wt));
    g_wt.active = 1;
    g_wt.pill_visible = 1;

    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wt_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"BloodyVoiceTrayClass";
    RegisterClassW(&wc);

    g_wt.hwnd = CreateWindowExW(0, wc.lpszClassName, L"Bloody Voice", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!g_wt.hwnd) return -1;

    g_wt.icon_on  = make_dot_icon(RGB(16, 16, 20), RGB(255, 255, 255));
    g_wt.icon_off = make_dot_icon(RGB(45, 45, 52), RGB(140, 142, 152));
    g_wt.icon_rec = make_dot_icon(RGB(235, 52, 72), RGB(255, 255, 255));

    g_wt.nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_wt.nid.hWnd = g_wt.hwnd;
    g_wt.nid.uID = 1;
    g_wt.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_wt.nid.uCallbackMessage = WM_BV_TRAY;
    g_wt.nid.hIcon = g_wt.icon_on;
    wcscpy(g_wt.nid.szTip, L"Bloody Voice — ON");
    Shell_NotifyIconW(NIM_ADD, &g_wt.nid);

    g_wt.opened = 1;
    return 0;
}

void bv_tray_set_state(int32_t active, int32_t phase_code, int32_t style_code, int32_t pill_visible, const char *model_cstr) {
    if (!g_wt.opened) return;
    int act = active ? 1 : 0;
    int changed = (g_wt.active != act || g_wt.phase != phase_code);
    g_wt.active = act;
    g_wt.phase = phase_code;
    g_wt.style = style_code;
    g_wt.pill_visible = pill_visible ? 1 : 0;
    if (model_cstr) {
        strncpy(g_wt.model_label, model_cstr, sizeof(g_wt.model_label) - 1);
        g_wt.model_label[sizeof(g_wt.model_label) - 1] = '\0';
    }
    if (changed) {
        g_wt.nid.hIcon = !act ? g_wt.icon_off : (phase_code == 1 ? g_wt.icon_rec : g_wt.icon_on);
        wcscpy(g_wt.nid.szTip, !act ? L"Bloody Voice — OFF" : (phase_code == 1 ? L"Bloody Voice — Listening..." : L"Bloody Voice — ON"));
        Shell_NotifyIconW(NIM_MODIFY, &g_wt.nid);
    }
}

int32_t bv_tray_step(void) {
    if (!g_wt.opened) return 0;
    MSG msg;
    while (PeekMessageW(&msg, g_wt.hwnd, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return g_wt.pending_cmd[0] != '\0' ? 1 : 0;
}

int32_t bv_tray_take_command(uint8_t *buf, size_t len) {
    if (!g_wt.opened || !buf || len == 0 || g_wt.pending_cmd[0] == '\0') return 0;
    size_t n = strlen(g_wt.pending_cmd);
    if (n > len) n = len;
    memcpy(buf, g_wt.pending_cmd, n);
    g_wt.pending_cmd[0] = '\0';
    return (int32_t)n;
}

void bv_tray_close(void) {
    if (!g_wt.opened) return;
    Shell_NotifyIconW(NIM_DELETE, &g_wt.nid);
    if (g_wt.icon_on) DestroyIcon(g_wt.icon_on);
    if (g_wt.icon_off) DestroyIcon(g_wt.icon_off);
    if (g_wt.icon_rec) DestroyIcon(g_wt.icon_rec);
    if (g_wt.hwnd) DestroyWindow(g_wt.hwnd);
    g_wt.opened = 0;
}
#endif
