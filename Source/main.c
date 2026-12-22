// Port Check - what is plugged into this PC over USB, Thunderbolt, USB4, DisplayPort and HDMI: the standard
// and speed each link really runs at, what it could do, and whether the cable looks bad.
//
// Options:
//   --report[=<file>]          the report as text (to the console, or to a file), no window
//   --test                     with --report: run the ten-second cable test first
//   --snap=<folder> [--dpi=N]  save pictures of the window and quit; --demo adds made-up faults, --blur blurs serials

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <winioctl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpropdef.h>
#include <dbt.h>
#include <dwmapi.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include <wchar.h>
#include <d2d1.h>     // must follow the shell headers: it redefines a macro they depend on
#include <dwrite.h>
#include "version.h"
#ifndef WND_CLASS
#define WND_CLASS L"PortCheckWindow"
#endif
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#include "model.c"
#include "chipset.c"
#include "net.c"
#include "usb.c"
#include "tbt.c"
#define APP_NAME L"Port Check"
#include "disp.c"
#include "test.c"
#include "phone.c"
#include "gfx.c"
#include "update.c"
#include "driver.c"
#include "ui.c"
// ---------- PNG (stored deflate, for --snap) ----------
static unsigned long crcTable[256];
static unsigned long crc32buf(unsigned long c, const BYTE* b, size_t n) {
    if (!crcTable[1]) for (unsigned i = 0; i < 256; i++) { unsigned long k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320UL ^ (k >> 1) : k >> 1; crcTable[i] = k; }
    c ^= 0xFFFFFFFFUL;
    for (size_t i = 0; i < n; i++) c = crcTable[(c ^ b[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}
static void be32(BYTE* p, unsigned long v) { p[0] = (BYTE)(v >> 24); p[1] = (BYTE)(v >> 16); p[2] = (BYTE)(v >> 8); p[3] = (BYTE)v; }
static void pngChunk(FILE* f, const char* type, const BYTE* data, unsigned long n) {
    BYTE hd[8]; be32(hd, n); memcpy(hd + 4, type, 4);
    fwrite(hd, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    unsigned long c = crc32buf(0, (const BYTE*)type, 4);
    c = crc32buf(c, data, n);
    BYTE t[4]; be32(t, c); fwrite(t, 1, 4, f);
}
static BOOL writePng(const wchar_t* path, const BYTE* bgra, int w, int h) {
    size_t raw = (size_t)(w * 3 + 1) * h;
    BYTE* r = (BYTE*)malloc(raw);
    for (int y = 0; y < h; y++) {
        BYTE* d = r + (size_t)y * (w * 3 + 1);
        *d++ = 0;
        for (int x = 0; x < w; x++) { const BYTE* s = bgra + ((size_t)y * w + x) * 4; *d++ = s[2]; *d++ = s[1]; *d++ = s[0]; }
    }
    size_t blocks = (raw + 65534) / 65535;
    BYTE* z = (BYTE*)malloc(2 + raw + blocks * 5 + 4);
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    unsigned long a = 1, b = 0;
    for (size_t i = 0; i < raw; i += 65535) {
        size_t n = raw - i < 65535 ? raw - i : 65535;
        z[o++] = (i + n >= raw) ? 1 : 0;
        z[o++] = (BYTE)n; z[o++] = (BYTE)(n >> 8); z[o++] = (BYTE)~n; z[o++] = (BYTE)(~n >> 8);
        memcpy(z + o, r + i, n); o += n;
        for (size_t k = 0; k < n; k++) { a = (a + r[i + k]) % 65521; b = (b + a) % 65521; }
    }
    be32(z + o, (b << 16) | a); o += 4;
    FILE* f = _wfopen(path, L"wb");
    if (!f) { free(r); free(z); return FALSE; }
    static const BYTE sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    BYTE ihdr[13]; be32(ihdr, w); be32(ihdr + 4, h); ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    pngChunk(f, "IHDR", ihdr, 13);
    pngChunk(f, "IDAT", z, (unsigned long)o);
    pngChunk(f, "IEND", NULL, 0);
    fclose(f);
    free(r); free(z);
    return TRUE;
}

static void snap(const wchar_t* dir, const wchar_t* name) {
    paintFrame(NULL); paintFrame(NULL);                // twice: the list's height is known after the first
    Col b = U.dark ? hexc(0x202020, 1) : hexc(0xf3f3f3, 1);
    int bc[3] = { (int)(b.b * 255 + .5f), (int)(b.g * 255 + .5f), (int)(b.r * 255 + .5f) };
    BYTE* out = malloc((size_t)G.w * G.h * 4);
    if (!out) return;
    for (int i = 0; i < G.w * G.h; i++) {
        const BYTE* s = (const BYTE*)G.bits + i * 4;
        for (int k = 0; k < 3; k++) out[i * 4 + k] = (BYTE)min(255, s[k] + bc[k] * (255 - s[3]) / 255);
    }
    wchar_t p[MAX_PATH];
    _snwprintf(p, MAX_PATH - 1, L"%ls\\%ls.png", dir, name);
    p[MAX_PATH - 1] = 0;
    writePng(p, out, G.w, G.h);
    free(out);
}

// Made-up devices with the faults that are hard to have on the desk (--demo, pictures only).
static void demoItems(Scan* s) {
    static const struct { int sect, h, g; double gb; const wchar_t *name, *speed, *sub, *v; } D[] = {
        { SEC_TB, H_OK, 0xE945, 40, L"Samsung NVMe SSD, Intel Ethernet", L"up to 40 Gbps", L"Thunderbolt 4 device · Goshen Ridge chip", L"" },
        { SEC_USB, H_WARN, 0xEDA2, .48, L"Portable SSD T9", L"480 Mbps", L"USB 2.0 High Speed · USB-C · Intel USB 3.2, port 10", L"This device can do USB 3 but is running at USB 2 speed (480 Mbps), on a port that has USB 3. The usual cause is a charging or USB 2 cable, or a damaged one. Try a USB 3 cable, and with USB-C turn the plug over." },
        { SEC_USB, H_BAD, 0xE88E, 0, L"Unknown USB device", L"", L"Not working · Intel USB 3.2, port 3", L"Windows can't identify this device: it doesn't answer properly. A damaged cable or connector, or a faulty device, does this." },
        { SEC_USB, H_OK, 0xEDA2, 20, L"Extreme Pro SSD", L"20 Gbps", L"USB 3.2 Gen 2x2 · USB-C · Intel USB 3.2, port 9", L"" },
        { SEC_DISP, H_NOTE, 0xE7F4, 40, L"LG TV", L"40 Gbps", L"HDMI 2.1 · 3840 × 2160 at 120 Hz", L"" },
    };
    for (int i = 0; i < (int)(sizeof D / sizeof *D); i++) {
        Item* it = addItem(s, D[i].sect);
        if (!it) return;
        it->health = D[i].h; it->glyph = D[i].g; it->gbps = D[i].gb;
        copyStr(it->name, D[i].name, 128); copyStr(it->speed, D[i].speed, 48); copyStr(it->sub, D[i].sub, 256); copyStr(it->verdict, D[i].v, 640);
        _snwprintf(it->key, 299, L"demo%d", i);
        it->testable = D[i].sect == SEC_USB && D[i].gb > 0;
        if (it->testable) kv(it, L"Connected at", L"%ls", it->speed);
        if (D[i].h >= H_WARN) setOpen(it->key, TRUE);
    }
    qsort(s->it, s->n, sizeof(Item), itemOrder);
}

static void phoneOnce(Scan* s) {                       // without a window: wait for the first readings, 5 s at most
    BOOL any = FALSE;
    for (int i = 0; i < s->n; i++) if (!_wcsnicmp(s->it[i].ident, L"05AC:12A", 8)) any = TRUE;
    if (!any) return;
    phoneStart(NULL, 0);
    for (int i = 0; i < 100 && !g_phoneNoDll && !(g_phoneRound && g_nphone && g_phone[0].state != PH_NEW); i++) Sleep(50);
    phoneApply(s);
}

static const wchar_t* argVal(int argc, wchar_t** argv, const wchar_t* name) {
    size_t n = wcslen(name);
    for (int i = 1; i < argc; i++) if (!_wcsnicmp(argv[i], name, n) && (argv[i][n] == '=' || !argv[i][n])) return argv[i][n] ? argv[i] + n + 1 : L"";
    return NULL;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    (void)prev; (void)cmd; (void)show;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t* v;
    InitializeCriticalSection(&g_resLock);
    InitializeCriticalSection(&g_phoneLock);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    if ((v = argVal(argc, argv, L"--report"))) {
        Scan* s = calloc(1, sizeof *s);
        if (!s) return 1;
        scanAll(s);
        if (argVal(argc, argv, L"--test") && startTest(s, NULL, NULL, 0, TEST_MS)) while (g_testing) Sleep(50);
        phoneOnce(s);
        wchar_t* r = report(s);
        if (!r) return 1;
        HANDLE f = INVALID_HANDLE_VALUE;
        if (*v) f = CreateFileW(v, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        else { AttachConsole(ATTACH_PARENT_PROCESS); f = GetStdHandle(STD_OUTPUT_HANDLE); if (!f) f = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); }
        DWORD n, mode;
        BOOL ok;
        if (!*v && GetConsoleMode(f, &mode)) ok = WriteConsoleW(f, r, (DWORD)wcslen(r), &n, NULL);
        else {
            int cb = WideCharToMultiByte(CP_UTF8, 0, r, -1, NULL, 0, NULL, NULL);
            char* u = malloc(cb);
            WideCharToMultiByte(CP_UTF8, 0, r, -1, u, cb, NULL, NULL);
            ok = WriteFile(f, u, cb - 1, &n, NULL);
        }
        return ok ? 0 : 1;
    }

    if (!gInit()) return 1;
    U.theme = min(regGet(L"Theme", 0), 2);
    U.back = min(regGet(L"Background", 0), 2);
    U.blur = regGet(L"BlurSerials", 0) != 0;

    if ((v = argVal(argc, argv, L"--snap"))) {
        const wchar_t* dv = argVal(argc, argv, L"--dpi");
        gScale((dv && _wtoi(dv) >= 48 ? _wtoi(dv) : 192) / 96.f);
        U.scan = calloc(1, sizeof *U.scan);
        if (!U.scan) return 1;
        if (argVal(argc, argv, L"--blur")) U.blur = 1;
        scanAll(U.scan);
        phoneOnce(U.scan);
        U.scanned = TRUE;
        if (argVal(argc, argv, L"--demo")) demoItems(U.scan);
        if (argVal(argc, argv, L"--test") && startTest(U.scan, NULL, NULL, 0, 2000)) while (g_testing) Sleep(50);
        gResize((int)d(WIN_W), (int)d(760));
        paintFrame(NULL);
        gResize((int)d(WIN_W), (int)U.wantH);
        for (int t = 1; t <= 2; t++) { U.theme = t; snap(v, t == 1 ? L"light" : L"dark"); }
        for (int i = 0; i < U.scan->n; i++) setOpen(U.scan->it[i].key, U.scan->it[i].sect != SEC_USB || U.scan->it[i].gbps >= 5);
        gResize((int)d(WIN_W), (int)d(1100));
        snap(v, L"dark-open");
        U.off = 1e6f;
        snap(v, L"dark-open-end");
        U.look = 1;
        snap(v, L"dark-look");
        U.look = 2; g_upd = UPD_AVAILABLE; wcscpy(g_updTag, L"v9.9");
        snap(v, L"dark-update");
        U.look = 0; U.off = 0;
        g_testing = 1; g_testPhase = 1; g_testStart = GetTickCount64() - 4000; g_testCount = 5;
        snap(v, L"dark-testing");
        return 0;
    }

    BOOL updated = argVal(argc, argv, L"--updated") != NULL;    // started by the version this one replaced: let it close
    for (int i = 0; updated && i < 50 && FindWindowW(WND_CLASS, NULL); i++) Sleep(100);
    updCleanUp(updated);
    HWND old = FindWindowW(WND_CLASS, NULL);  // already open: bring it forward
    if (old) { if (IsIconic(old)) ShowWindow(old, SW_RESTORE); SetForegroundWindow(old); return 0; }

    WNDCLASSEXW wc = { sizeof wc };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = WND_CLASS;
    RegisterClassExW(&wc);
    POINT pt;
    GetCursorPos(&pt);
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    // no WS_SYSMENU: with it, DWM paints its own caption buttons behind ours
    DWORD style = WS_OVERLAPPEDWINDOW & ~WS_SYSMENU;
    HWND h = CreateWindowExW(0, wc.lpszClassName, APP_NAME, style, mi.rcWork.left + 40, mi.rcWork.top + 40, 400, 300, NULL, NULL, inst, NULL);
    if (!h) return 1;
    gScale(GetDpiForWindow(h) / 96.f);
    U.h = h;
    applyLook();
    cloak(TRUE);                                       // hidden until the first full frame is drawn
    RECT r = { 0, 0, (int)d(WIN_W), (int)d(700) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForWindow(h));
    SetWindowPos(h, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(h, loadPlace());
    startScan();
    phoneStart(h, WM_APP_PHONE);
    if (updated) toast(L"Updated to version " TEXT(VER_STR) L".");
    HANDLE net = NULL;
    NotifyIpInterfaceChange(AF_UNSPEC, netChanged, h, FALSE, &net);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
