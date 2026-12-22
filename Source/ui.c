// The window, in Uniwake's style: its own title bar over Acrylic (or Mica, or a solid colour), cards in
// groups. Everything is drawn from scratch each frame; what can be clicked is noted down as it's drawn.

#define REG_KEY L"Software\\Port Check"
#define WIN_W 560
#define WM_APP_SCAN (WM_APP + 1)
#define WM_APP_TEST (WM_APP + 2)
#define WM_APP_FIT  (WM_APP + 3)
#define WM_APP_READY (WM_APP + 4)
#define WM_APP_UPD  (WM_APP + 5)
#define WM_APP_NET  (WM_APP + 6)
#define WM_APP_PHONE (WM_APP + 7)
#define WM_APP_DRIVER (WM_APP + 8)
enum { TM_ANIM = 1, TM_SCAN, TM_TIP, TM_TOAST };

enum { ID_NONE, ID_DRAG, ID_COPY, ID_LOOK, ID_UPDATE, ID_INSTALL, ID_PAGE, ID_ACT, ID_TEST, ID_STOP, ID_DLG, ID_DLGCLOSE, ID_SCRIM,
       ID_THEME, ID_BACK = ID_THEME + 3, ID_BLUR = ID_BACK + 3, ID_ROW = 100, ID_ROWTEST = 400 };

typedef struct { int id; float x, y, w, h; const wchar_t* tip; } Hit;
static struct {
    HWND h;
    Scan* scan;                                      // what is shown; replaced by each finished scan
    BOOL scanning, rescan, scanned;
    Hit hit[MAX_ITEMS * 2 + 40]; int nhit;
    int focusable[MAX_ITEMS * 2 + 40], nfocus, focus; BOOL focusVis;
    int hover, press, ncHover, ncPress;
    BOOL tracking, ncTracking, active, cloaked, ready, dark, tip, animating, animOn, thumb;
    int look;                                        // the open dialog: 0 none, 1 Appearance, 2 Updates
    float mx, my, thumbDy;
    float off, content, listY, listH;                // the scrolled list
    float wantH, userH, sizeH; BOOL placed, fitted, fitPending, sizing;
    int blur;                                        // 1: the end of serial numbers is blurred
    int theme, back;                                 // 0 system 1 light 2 dark; 0 acrylic 1 mica 2 solid
    wchar_t toast[200]; ULONGLONG toastAt;
} U = { .active = TRUE };

typedef struct { Col page, card, cardStroke, rowHover, text, text2, text3, ctl, ctlHover, ctlPress, ctlStroke, ctlBottom, accent, onAccent, good, warn, bad, divider, dialog, scrim, subtle; } Pal;
static Pal P;

static DWORD regGet(const wchar_t* n, DWORD def) {
    DWORD v = def, cb = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, REG_KEY, n, RRF_RT_REG_DWORD, NULL, &v, &cb) == ERROR_SUCCESS ? v : def;
}
static void regSet(const wchar_t* n, DWORD v) { RegSetKeyValueW(HKEY_CURRENT_USER, REG_KEY, n, REG_DWORD, &v, sizeof v); }

static BOOL systemDark(void) {
    DWORD v = 1, cb = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &v, &cb) == ERROR_SUCCESS && v == 0;
}
static void palette(void) {
    U.dark = U.theme == 2 || (U.theme == 0 && systemDark());
    BYTE ap[32];
    DWORD cb = sizeof ap;
    BOOL acc = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, NULL, ap, &cb) == ERROR_SUCCESS && cb >= 32;
    if (U.dark) P = (Pal){ hexc(0x202020, 1), hexc(0x2b2b2b, 1), gray(0, .1f), gray(255, .03f), gray(255, 1), gray(255, .786f), gray(255, .545f),
        gray(255, .0605f), gray(255, .0837f), gray(255, .0326f), gray(255, .0698f), gray(255, .093f), hexc(0x60cdff, 1), gray(0, 1),
        hexc(0x6ccb5f, 1), hexc(0xfce100, 1), hexc(0xff99a4, 1), gray(255, .0837f), hexc(0x2b2b2b, 1), gray(0, .5f), gray(255, .0837f) };
    else P = (Pal){ hexc(0xf3f3f3, 1), hexc(0xfbfbfb, 1), gray(0, .0578f), gray(0, .0241f), gray(0, .894f), gray(0, .62f), gray(0, .447f),
        gray(255, .7f), gray(249, .5f), gray(249, .3f), gray(0, .0578f), gray(0, .1622f), hexc(0x005fb8, 1), gray(255, 1),
        hexc(0x0f7b0f, 1), hexc(0x9d5d00, 1), hexc(0xc42b1c, 1), gray(0, .0803f), hexc(0xf9f9f9, 1), gray(0, .3f), gray(0, .0373f) };
    if (acc) { const BYTE* a = ap + (U.dark ? 4 : 16); P.accent = hexc(a[0] << 16 | a[1] << 8 | a[2], 1); }
    if (U.back == 1) { P.page = gray(0, 0); P.card = U.dark ? gray(255, .0512f) : gray(255, .7f); }
    if (U.back == 0) { P.page = U.dark ? gray(0, .38f) : gray(255, .52f); P.card = U.dark ? gray(255, .07f) : gray(255, .7f); }
}
static void redraw(void) { if (U.h) InvalidateRect(U.h, NULL, FALSE); }
static void toast(const wchar_t* s) { copyStr(U.toast, s, 200); U.toastAt = GetTickCount64(); SetTimer(U.h, TM_TOAST, 4100, NULL); redraw(); }

// ---------- what stays between scans ----------
static wchar_t g_open[MAX_ITEMS][300]; static int g_nopen;
static int openIdx(const wchar_t* k) { for (int i = 0; i < g_nopen; i++) if (!wcscmp(g_open[i], k)) return i; return -1; }
static void setOpen(const wchar_t* k, BOOL on) {
    int i = openIdx(k);
    if (on && i < 0 && g_nopen < MAX_ITEMS) copyStr(g_open[g_nopen++], k, 300);
    if (!on && i >= 0) { g_nopen--; if (i != g_nopen) wcscpy(g_open[i], g_open[g_nopen]); }
}

// Devices that keep dropping out and coming back on the same port.
typedef struct { wchar_t key[300], ident[120]; ULONGLONG lostAt, back[8]; int nback; } Drop;
static Drop g_drop[MAX_ITEMS]; static int g_ndrop;
static BOOL inScan(const Scan* s, const wchar_t* key, const wchar_t* ident) {
    for (int i = 0; i < s->n; i++) if (!wcscmp(s->it[i].key, key) && !wcscmp(s->it[i].ident, ident)) return TRUE;
    return FALSE;
}
static void trackDrops(const Scan* old, Scan* now) {
    ULONGLONG t = GetTickCount64();
    for (int i = 0; old && i < old->n; i++) {
        const Item* o = &old->it[i];
        if (o->sect != SEC_USB || !o->testable || inScan(now, o->key, o->ident)) continue;
        int k = 0;
        while (k < g_ndrop && (wcscmp(g_drop[k].key, o->key) || wcscmp(g_drop[k].ident, o->ident))) k++;
        if (k == g_ndrop) {
            if (g_ndrop == MAX_ITEMS) continue;
            memset(&g_drop[g_ndrop++], 0, sizeof(Drop));
            copyStr(g_drop[k].key, o->key, 300); copyStr(g_drop[k].ident, o->ident, 120);
        }
        g_drop[k].lostAt = t;
    }
    for (int k = 0; k < g_ndrop; k++) {
        Drop* p = &g_drop[k];
        if (p->lostAt && inScan(now, p->key, p->ident)) {
            if (t - p->lostAt < 10000) { memmove(p->back + 1, p->back, sizeof p->back - sizeof *p->back); p->back[0] = t; if (p->nback < 8) p->nback++; }
            p->lostAt = 0;
        }
        int c = 0;
        for (int i = 0; i < p->nback; i++) if (t - p->back[i] < 60000) c++;
        if (c >= 3)
            for (int i = 0; i < now->n; i++)
                if (!wcscmp(now->it[i].key, p->key) && !wcscmp(now->it[i].ident, p->ident))
                    finding(&now->it[i], H_BAD, L"It dropped out and came back %d times in the last minute. Unless you were replugging it, the cable or the connector is bad.", c);
    }
}

static int itemOrder(const void* a, const void* b) {
    const Item *x = a, *y = b;
    if (x->sect != y->sect) return x->sect - y->sect;
    if (x->sect == SEC_TB && (x->glyph == 0xE950) != (y->glyph == 0xE950)) return x->glyph == 0xE950 ? -1 : 1;   // the controller, then what is on it
    BOOL bx = x->health >= H_WARN, by = y->health >= H_WARN;
    if (bx != by) return by - bx;
    if (x->sect == SEC_USB && x->gbps != y->gbps) return x->gbps > y->gbps ? -1 : 1;
    return wcscmp(x->key, y->key);
}

static void scanAll(Scan* s) {
    s->n = s->tbGen = s->usb4 = 0;
    scanTb(s);
    scanUsb(s);
    scanDisplays(s);
    for (int i = 0; i < s->n; i++) {
        for (wchar_t* r; (r = wcsstr(s->it[i].name, L"(R)")); ) memmove(r, r + 3, (wcslen(r + 3) + 1) * sizeof(wchar_t));
        for (wchar_t* r; (r = wcsstr(s->it[i].name, L"(TM)")); ) memmove(r, r + 4, (wcslen(r + 4) + 1) * sizeof(wchar_t));
    }
    int n = 0;                                       // only what is plugged in, plus anything with a problem
    for (int i = 0; i < s->n; i++) if (!s->it[i].builtIn || s->it[i].health >= H_WARN) { if (n != i) s->it[n] = s->it[i]; n++; }
    s->n = n;
    qsort(s->it, s->n, sizeof(Item), itemOrder);
}
static DWORD WINAPI scanThread(LPVOID p) {
    Scan* s = calloc(1, sizeof *s);
    if (s) scanAll(s);
    if (!PostMessageW((HWND)p, WM_APP_SCAN, 0, (LPARAM)s)) free(s);
    return 0;
}
static void startScan(void) {
    if (U.scanning) { U.rescan = TRUE; return; }
    HANDLE t = CreateThread(NULL, 0, scanThread, U.h, 0, NULL);
    if (t) { U.scanning = TRUE; CloseHandle(t); }
    redraw();
}
static void gotScan(Scan* s) {
    U.scanning = FALSE;
    if (s) {
        trackDrops(U.scan, s);
        phoneApply(s);
        for (int i = 0; i < s->n; i++)                 // a problem that wasn't there before opens by itself
            if (s->it[i].health >= H_WARN) {
                BOOL was = FALSE;
                for (int k = 0; U.scan && k < U.scan->n; k++) if (!wcscmp(U.scan->it[k].key, s->it[i].key) && U.scan->it[k].health >= H_WARN) was = TRUE;
                if (!was) setOpen(s->it[i].key, TRUE);
            }
        free(U.scan);
        U.scan = s;
        U.scanned = TRUE;
    }
    if (U.rescan) { U.rescan = FALSE; startScan(); }
    redraw();
}

// ---------- hits and controls ----------
static void addHit(int id, float x, float y, float w, float h, const wchar_t* tip) {
    if (U.nhit < (int)(sizeof U.hit / sizeof *U.hit)) U.hit[U.nhit++] = (Hit){ id, x, y, w, h, tip };
}
static void addListHit(int id, float x, float y, float w, float h, const wchar_t* tip) {     // only the visible part
    float t = max(y, U.listY), b = min(y + h, U.listY + U.listH);
    if (b > t) addHit(id, x, t, w, b - t, tip);
}
static void focusable(int id) { if (U.nfocus < (int)(sizeof U.focusable / sizeof *U.focusable)) U.focusable[U.nfocus++] = id; }
static void focusRing(int id, float x, float y, float w, float h, float r) {
    if (U.focusVis && U.focus == id) strokeRound(x - d(3), y - d(3), w + d(6), h + d(6), r + d(3), d(2), P.text);
}
static int hitAt(float x, float y) {
    for (int i = U.nhit - 1; i >= 0; i--) { Hit* h = &U.hit[i]; if (x >= h->x && y >= h->y && x < h->x + h->w && y < h->y + h->h) return h->id; }
    return ID_NONE;
}
static float buttonW(const wchar_t* s, float least) { return max(measure(s, F_BODY, 10000, FALSE, NULL) + d(24), d(least)); }
static void button(int id, float x, float y, float w, const wchar_t* s, BOOL accent, BOOL on, BOOL list) {
    float h = d(32), r = d(4), op = on ? 1 : .45f;
    BOOL hot = on && U.hover == id, down = hot && U.press == id;
    Col tc = P.text;
    if (accent) {
        fillRound(x, y, w, h, r, fade(P.accent, (down ? .8f : hot ? .9f : 1) * op));
        strokeRound(x, y, w, h, r, d(1), gray(255, .08f * op));
        tc = P.onAccent;
    } else {
        fillRound(x, y, w, h, r, fade(down ? P.ctlPress : hot ? P.ctlHover : P.ctl, op));
        strokeRound(x, y, w, h, r, d(1), fade(P.ctlStroke, op));
        line(x + r, y + h - d(.5), x + w - r, y + h - d(.5), d(1), fade(P.ctlBottom, op));
        if (down) tc = P.text2;
    }
    text(s, F_BODY, x, y, w, h, fade(tc, op), T_CENTER | T_VC | T_ELL);
    if (on) {
        if (list) addListHit(id, x, y, w, h, NULL); else addHit(id, x, y, w, h, NULL);
        focusable(id);
        focusRing(id, x, y, w, h, r);
    }
}
static void iconButton(int id, int g, float x, float y, const wchar_t* tip, BOOL on) {
    float s = d(32);
    if (on && U.hover == id) fillRound(x, y, s, s, d(4), fade(P.subtle, U.press == id ? .6f : 1));
    Col c = on ? P.text : fade(P.text, .45f);
    if (g) glyph(g, F_ICON, x + s / 2, y + s / 2, c);
    else {                                             // Appearance: a half-filled circle
        ring(x + s / 2, y + s / 2, d(7), d(1.2), c);
        clipOn(x + s / 2, y, s / 2, s);
        circle(x + s / 2, y + s / 2, d(7), c);
        clipOff();
    }
    if (on) { addHit(id, x, y, s, s, tip); focusable(id); focusRing(id, x, y, s, s, d(4)); }
}
static Col healthCol(int h) { return h == H_BAD ? P.bad : h == H_WARN ? P.warn : h == H_NOTE ? P.accent : P.good; }

// The app's own icon, its tile s wide at x, y (the tile is 467/512 of the picture).
static void logo(float x, float y, float s) {
    static const int sizes[] = { 32, 40, 48, 64, 96, 128, 256 };       // frames in app.ico
    static UINT32 px[256 * 256];
    static int have;
    float full = s * 512 / 467;
    int n = 256;
    for (int i = 6; i >= 0; i--) if (sizes[i] >= full - 1.5f) n = sizes[i];
    if (have != n) {
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, n, n, 0);
        ICONINFO ii = { 0 };
        if (!ic) return;
        if (GetIconInfo(ic, &ii)) {
            BITMAPINFO bi = { 0 };
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = n; bi.bmiHeader.biHeight = -n;
            bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
            HDC dc = GetDC(NULL);
            if (GetDIBits(dc, ii.hbmColor, 0, n, px, &bi, DIB_RGB_COLORS) == n) {
                have = n;
                for (int i = 0; i < n * n; i++) {                      // premultiplied, as Direct2D wants it
                    UINT32 c = px[i], a = c >> 24;
                    px[i] = a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255;
                }
            }
            ReleaseDC(NULL, dc);
            DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask);
        }
        DestroyIcon(ic);
        if (have != n) return;
    }
    ID2D1Bitmap* b = NULL;
    D2D1_SIZE_U sz = { n, n };
    D2D1_BITMAP_PROPERTIES bp = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96 };
    if (FAILED(RT->lpVtbl->CreateBitmap(RT, sz, px, n * 4, &bp, &b))) return;
    float m = (full - s) / 2;
    D2D1_RECT_F to = { x - m, y - m, x - m + full, y - m + full };
    RT->lpVtbl->DrawBitmap(RT, b, &to, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL);
    RELEASE(b);
}

// ---------- the list ----------
#define KEYCOL 122
static BOOL isSerial(const wchar_t* k) { return !wcscmp(k, L"Battery serial") || !wcscmp(k, L"Screen serial"); }
// A serial number with its last five characters blurred. The blur is made of stand-ins, never of the real
// characters, so a picture of the window can't be sharpened to read them.
static void blurredSerial(const wchar_t* v, float x, float y, float w) {
    wchar_t head[200];
    copyStr(head, v, 200);
    int n = (int)wcslen(head);
    head[n > 5 ? n - 5 : 0] = 0;
    text(head, F_SMALL, x, y, w, d(18), P.text, 0);
    x += measure(head, F_SMALL, 10000, FALSE, NULL) + d(1);
    for (int i = -3; i <= 3; i++)
        for (int k = -3; k <= 3; k++) text(L"8B8B8", F_SMALL, x + d(i * .9), y + d(k * .9), d(80), d(18), fade(P.text, .055f), 0);
}
static float detailsH(const Item* it, float w, BOOL draw, float x, float y) {
    float y0 = y, vx = x + d(KEYCOL), vw = w - d(KEYCOL), h;
    if (it->verdict[0]) {
        measure(it->verdict, F_SMALL, w - d(24), TRUE, &h);
        if (draw) {
            Col c = healthCol(it->health);
            fillRound(x, y, w, h + d(16), d(4), fade(c, .10f));
            clipOn(x, y, d(3), h + d(16));
            fillRound(x, y, d(12), h + d(16), d(4), c);
            clipOff();
            text(it->verdict, F_SMALL, x + d(14), y + d(8), w - d(24), h + d(2), P.text, T_WRAP);
        }
        y += h + d(24);
    }
    for (int i = 0; i < it->nkv; i++) {
        measure(it->kv[i].v, F_SMALL, vw, TRUE, &h);
        if (draw) {
            text(it->kv[i].k, F_SMALL, x, y, d(KEYCOL - 8), d(18), P.text3, T_ELL);
            if (U.blur && isSerial(it->kv[i].k)) blurredSerial(it->kv[i].v, vx, y, vw);
            else text(it->kv[i].v, F_SMALL, vx, y, vw, h + d(2), P.text, T_WRAP);
        }
        y += h + d(5);
    }
    return y - y0;
}

static float row(int i, float x, float y, float w) {
    const Item* it = &U.scan->it[i];
    BOOL open = openIdx(it->key) >= 0;
    float head = d(52), h = head, dx = x + d(54), dw = w - d(54) - d(16), dh = 0;
    TestRes tr;
    BOOL tested = it->testable && testResult(it, &tr);
    if (open) { dh = detailsH(it, dw, FALSE, 0, 0); h += dh + d(6) + (it->testable ? d(42) : 0) + (it->act ? d(40) : 0); }
    if (y + h < U.listY || y > U.listY + U.listH) { if (it->testable && open) focusable(ID_ROWTEST + i); focusable(ID_ROW + i); return h; }

    fillRound(x, y, w, h, d(8), P.card);
    if (U.hover == ID_ROW + i) fillRound(x, y, w, open ? head : h, d(8), P.rowHover);
    strokeRound(x, y, w, h, d(8), d(1), P.cardStroke);
    addListHit(ID_ROW + i, x, y, w, head, NULL);
    focusable(ID_ROW + i);
    focusRing(ID_ROW + i, x + d(3), y + d(3), w - d(6), head - d(6), d(5));

    int health = max(it->health, tested ? tr.health : 0);
    float ix = x + d(10), iy = y + d(10);
    glyph(it->glyph, F_ICONL, ix + d(16), iy + d(16), P.text2);
    circle(ix + d(30), iy + d(29), d(7), U.dark ? hexc(0x2b2b2b, 1) : hexc(0xf9f9f9, 1));
    circle(ix + d(30), iy + d(29), d(5), healthCol(health));

    float rx = x + w - d(38);
    float a = open ? -1.f : 1.f, cx = x + w - d(22), cy = y + head / 2;       // chevron
    line(cx - d(4), cy - a * d(2), cx, cy + a * d(2), d(1.2), P.text2);
    line(cx, cy + a * d(2), cx + d(4), cy - a * d(2), d(1.2), P.text2);
    float sw = it->speed[0] ? measure(it->speed, F_BODYB, 10000, FALSE, NULL) + d(2) : 0;
    text(it->speed, F_BODYB, rx - sw, y, sw, head, it->health >= H_WARN ? healthCol(it->health) : P.text, T_VC | T_RIGHT);
    float tw = rx - sw - d(12) - dx;
    text(it->name, F_BODY, dx, y + d(7), tw, d(20), P.text, T_ELL);
    const wchar_t* tail = tested ? (tr.health == H_OK ? L"Test passed" : tr.health == H_NOTE ? NULL : L"Test failed") : NULL;
    float px = dx;
    if (tail) {
        float lw = measure(tail, F_SMALL, 10000, FALSE, NULL);
        text(tail, F_SMALL, px, y + d(27), lw + d(2), d(18), healthCol(tr.health), 0);
        px += lw;
        text(L" · ", F_SMALL, px, y + d(27), d(12), d(18), P.text2, 0);
        px += measure(L" · ", F_SMALL, 10000, FALSE, NULL);
    }
    if (it->power[0]) {
        wchar_t c[80];
        _snwprintf(c, 79, L"Charging at %ls · ", it->power); c[79] = 0;
        text(c, F_SMALL, px, y + d(27), dx + tw - px, d(18), P.text2, T_ELL);
        px += measure(c, F_SMALL, 10000, FALSE, NULL);
    }
    text(it->sub, F_SMALL, px, y + d(27), dx + tw - px, d(18), P.text2, T_ELL);

    if (open) {
        detailsH(it, dw, TRUE, dx, y + head);
        if (it->act) {
            const wchar_t* l = it->act == ACT_TRUST ? L"Ask it to trust this PC" : g_drv == DRV_LOADING ? L"Downloading from Apple…" : g_drv == DRV_INSTALLING ? L"Installing…" : L"Install Apple's driver (40 MB)";
            button(ID_ACT, dx, y + head + dh + d(2), buttonW(l, 96), l, TRUE, it->act == ACT_TRUST || !g_drv, TRUE);
            dh += d(40);
        }
        if (it->testable) {
            const wchar_t* l = tested ? L"Test again" : L"Test this cable";
            float bw = buttonW(l, 96), by = y + head + dh + d(2), th;
            button(ID_ROWTEST + i, dx, by, bw, l, FALSE, !g_testing, TRUE);
            if (tested) {
                measure(tr.text, F_SMALL, dw - bw - d(12), TRUE, &th);
                text(tr.text, F_SMALL, dx + bw + d(12), by + (d(32) - th) / 2, dw - bw - d(12), th + d(2), healthCol(tr.health), T_WRAP);
            }
        }
    }
    return h;
}

static void drawList(float W, float y0, float y1) {
    static const wchar_t* const names[] = { L"Thunderbolt and USB4", L"USB", L"Displays" };
    const wchar_t* none[] = { L"This PC has no Thunderbolt or USB4 port, or its driver isn't installed.", L"No USB devices connected.", L"No displays connected." };
    wchar_t tb[96];
    if (U.scan->tbGen) { _snwprintf(tb, 95, L"Nothing connected. This PC has Thunderbolt %d.", U.scan->tbGen); none[0] = tb; }
    else if (U.scan->usb4) none[0] = L"Nothing connected. This PC has USB4.";
    U.listY = y0; U.listH = y1 - y0;
    float maxOff = max(0, U.content - U.listH);
    U.off = max(0, min(U.off, maxOff));
    clipOn(0, y0, W, y1 - y0);
    float y = y0 + d(2) - U.off, x = d(16), w = W - d(32), folded = 0;
    for (int s = 0; s < SEC_COUNT; s++) {
        y += d(4);
        text(names[s], F_BODYB, x + d(4), y, w, d(20), P.text, 0);
        y += d(26);
        folded += d(30);
        int n = 0;
        for (int i = 0; i < U.scan->n; i++) {
            if (U.scan->it[i].sect != s) continue;
            float h = row(i, x, y, w);
            y += h + d(2);
            folded += (U.scan->it[i].health >= H_WARN ? h : d(52)) + d(2);
            n++;
        }
        if (!n) {
            fillRound(x, y, w, d(40), d(8), P.card);
            strokeRound(x, y, w, d(40), d(8), d(1), P.cardStroke);
            text(none[s], F_SMALL, x + d(14), y, w - d(28), d(40), P.text2, T_VC | T_ELL);
            y += d(42); folded += d(42);
        }
        y += d(12); folded += d(12);
    }
    clipOff();
    U.content = y + U.off - y0;
    U.wantH = y0 + folded + d(4) + d(28);
    if (U.content > U.listH + 1) {
        float th = max(U.listH * U.listH / U.content, d(24)), ty = y0 + U.off / (U.content - U.listH) * (U.listH - th);
        BOOL wide = U.thumb || (U.mx >= W - d(12) && U.my >= y0 && U.my < y1);
        float bw = d(wide ? 6 : 3);
        fillRound(W - d(3) - bw, ty + d(2), bw, th - d(4), bw / 2, fade(P.text3, .8f));
    }
}

static void drawMain(void) {
    float W = (float)G.w, H = (float)G.h, top = d(32), cy = top + d(22);
    addHit(ID_DRAG, 0, 0, W, top + d(54), NULL);
    logo(d(16), cy - d(15), d(30));
    float tw = buttonW(L"Test cables", 64), x = W - d(16) - tw;
    static const struct { int id, g; const wchar_t* tip; } ic[] = { { ID_COPY, 0xE8C8, L"Copy a report" }, { ID_LOOK, 0, L"Appearance" }, { ID_UPDATE, 0xE896, L"Check for updates" } };
    float ix = x - d(8) - d(32 * 3 + 4);
    for (int i = 0; i < 3; i++) iconButton(ic[i].id, ic[i].g, ix + i * d(34), cy - d(16), ic[i].tip, U.scanned);
    button(g_testing ? ID_STOP : ID_TEST, x, cy - d(16), tw, g_testing ? L"Stop" : L"Test cables", !g_testing, U.scanned, FALSE);

    float tx = d(56);
    text(APP_NAME, F_TITLE, tx, cy - d(22), ix - tx, d(26), P.text, T_ELL);
    wchar_t sub[96] = L"Looking at your ports…";
    Col sc = P.text2;
    if (U.scanned) {
        int bad = 0, dev = 0;
        for (int i = 0; i < U.scan->n; i++) {
            TestRes tr;
            const Item* it = &U.scan->it[i];
            int h = max(it->health, it->testable && testResult(it, &tr) ? tr.health : 0);
            if (h >= H_WARN) bad++;
            if (it->glyph != 0xE950) dev++;            // the PC's own controller isn't a connection
        }
        if (bad) { _snwprintf(sub, 95, bad == 1 ? L"1 device needs a look" : L"%d devices need a look", bad); sc = P.warn; }
        else _snwprintf(sub, 95, dev == 1 ? L"1 device connected, no problems found" : L"%d devices connected, no problems found", dev);
    }
    text(sub, F_SMALL, tx, cy + d(4), ix - tx - d(8), d(18), sc, T_ELL);

    float y = top + d(54);
    if (g_testing) {                                   // the running test
        float bx = d(16), bw = W - d(32), bh = d(60);
        double p = min(1.0, (GetTickCount64() - g_testStart) / (double)TEST_MS);
        wchar_t t[160];
        int left = (int)ceil((1 - p) * TEST_MS / 1000);
        if (g_testPhase == 2) wcscpy(t, L"Finishing: reading files from USB drives to check them…");
        else _snwprintf(t, 159, L"Gently wiggle %ls at both ends. %d second%ls left.", g_testCount == 1 ? L"the cable" : L"each cable", left, left == 1 ? L"" : L"s");
        fillRound(bx, y, bw, bh, d(8), P.card);
        strokeRound(bx, y, bw, bh, d(8), d(1), P.cardStroke);
        text(t, F_BODY, bx + d(16), y + d(10), bw - d(32), d(20), P.text, T_ELL);
        fillRound(bx + d(16), y + d(41), bw - d(32), d(3), d(1.5), P.divider);
        if (g_testPhase == 2) {                        // no known length: a moving bar
            float u = (GetTickCount64() % 1600) / 1600.f, l = bw - d(32), a = max(0, u * 1.3f - .3f), b = min(1, u * 1.3f);
            fillRound(bx + d(16) + l * a, y + d(41), max(d(3), l * (b - a)), d(3), d(1.5), P.accent);
        } else fillRound(bx + d(16), y + d(41), max(d(3), (float)((bw - d(32)) * p)), d(3), d(1.5), P.accent);
        y += bh + d(8);
        U.animating = TRUE;
    }
    float fy = H - d(28);
    if (U.scan) drawList(W, y, fy);
    wchar_t ver[40];
    _snwprintf(ver, 39, L"v%ls", TEXT(VER_STR));
    text(ver, F_SMALL, d(16), fy, W - d(32), d(22), P.text3, T_RIGHT | T_VC);
}

// ---------- Appearance ----------
static void segmented(int id, float x, float y, float w, const wchar_t* const* s, int n, int on) {
    fillRound(x, y, w, d(32), d(4), P.ctl);
    strokeRound(x, y, w, d(32), d(4), d(1), P.ctlStroke);
    for (int i = 0; i < n; i++) {
        float sw = w / n, sx = x + i * sw;
        if (i == on) { fillRound(sx + d(2), y + d(2), sw - d(4), d(28), d(3), P.ctlHover); strokeRound(sx + d(2), y + d(2), sw - d(4), d(28), d(3), d(1), P.ctlStroke); fillRound(sx + sw / 2 - d(8), y + d(27), d(16), d(3), d(1.5), P.accent); }
        else if (U.hover == id + i) fillRound(sx + d(2), y + d(2), sw - d(4), d(28), d(3), P.subtle);
        text(s[i], F_BODY, sx, y, sw, d(31), i == on ? P.text : P.text2, T_CENTER | T_VC);
        addHit(id + i, sx, y, sw, d(32), NULL);
        focusable(id + i);
        focusRing(id + i, sx, y, sw, d(32), d(4));
    }
}
static void dialogBox(const wchar_t* title, float h, float* px, float* py, float* pw) {
    float W = (float)G.w, H = (float)G.h, w = min(d(380), W - d(32)), x = (W - w) / 2, y = max(d(40), (H - h) / 2);
    U.nhit = U.nfocus = 0;                             // nothing behind the dialog can be clicked
    fillRect(0, 0, W, H, P.scrim);
    addHit(ID_SCRIM, 0, 0, W, H, NULL);
    fillRound(x, y, w, h, d(8), P.dialog);
    strokeRound(x, y, w, h, d(8), d(1), P.ctlStroke);
    addHit(ID_DLG, x, y, w, h, NULL);
    text(title, F_TITLE, x + d(24), y + d(20), w - d(48), d(28), P.text, 0);
    *px = x; *py = y; *pw = w;
}
static void drawLook(void) {
    static const wchar_t* const th[] = { L"Windows", L"Light", L"Dark" };
    static const wchar_t* const bk[] = { L"Acrylic", L"Mica", L"Solid" };
    static const wchar_t* const sn[] = { L"Show in full", L"Blur last 5" };
    float x, y, w, h = d(314);
    dialogBox(L"Appearance", h, &x, &y, &w);
    text(L"Theme", F_SMALL, x + d(24), y + d(58), w, d(18), P.text2, 0);
    segmented(ID_THEME, x + d(24), y + d(78), w - d(48), th, 3, U.theme);
    text(L"Background", F_SMALL, x + d(24), y + d(120), w, d(18), P.text2, 0);
    segmented(ID_BACK, x + d(24), y + d(140), w - d(48), bk, 3, U.back);
    text(L"Serial numbers", F_SMALL, x + d(24), y + d(182), w, d(18), P.text2, 0);
    segmented(ID_BLUR, x + d(24), y + d(202), w - d(48), sn, 2, U.blur);
    button(ID_DLGCLOSE, x + w - d(24) - d(96), y + h - d(24) - d(32), d(96), L"Close", TRUE, TRUE, FALSE);
}

static void drawUpdates(void) {
    float x, y, w, th, tw = min(d(380), G.w - d(32)) - d(48);
    wchar_t t[400];
    LONG st = g_upd;
    BOOL busy = st == UPD_CHECKING || st == UPD_DOWNLOADING;
    if (st == UPD_CHECKING) wcscpy(t, L"Asking GitHub for the newest version…");
    else if (st == UPD_DOWNLOADING) _snwprintf(t, 399, L"Downloading version %ls. The app restarts by itself.", g_updTag + 1);
    else if (st == UPD_NONE) wcscpy(t, L"You have version " TEXT(VER_STR) L". No release has been published on GitHub yet.");
    else if (st == UPD_AVAILABLE) _snwprintf(t, 399, L"Version %ls is available. You have %ls.", g_updTag + 1, TEXT(VER_STR));
    else if (st == UPD_FAILED) copyStr(t, g_updMsg, 400);
    else wcscpy(t, L"You have the newest version, " TEXT(VER_STR) L".");
    t[399] = 0;
    measure(t, F_BODY, tw, TRUE, &th);
    float h = d(58) + max(th, d(40)) + d(20) + d(56);
    dialogBox(L"Updates", h, &x, &y, &w);
    text(t, F_BODY, x + d(24), y + d(58), tw, th + d(2), st == UPD_FAILED ? P.bad : P.text, T_WRAP);
    if (busy) {
        float u = (GetTickCount64() % 1600) / 1600.f, a = max(0, u * 1.3f - .3f), b = min(1, u * 1.3f), by = y + d(58) + max(th, d(40)) + d(4);
        fillRound(x + d(24), by, tw, d(3), d(1.5), P.divider);
        fillRound(x + d(24) + tw * a, by, max(d(3), tw * (b - a)), d(3), d(1.5), P.accent);
        U.animating = TRUE;
    }
    float by = y + h - d(56), r = x + w - d(24);
    if (st == UPD_AVAILABLE) { float bw = buttonW(L"Install", 96); r -= bw; button(ID_INSTALL, r, by, bw, L"Install", TRUE, TRUE, FALSE); r -= d(8); }
    button(ID_DLGCLOSE, r - d(96), by, d(96), L"Close", st != UPD_AVAILABLE, TRUE, FALSE);
    if (st == UPD_AVAILABLE || st == UPD_FAILED) button(ID_PAGE, x + d(24), by, buttonW(L"Release page", 96), L"Release page", FALSE, TRUE, FALSE);
}

static void drawToastTip(void) {
    float W = (float)G.w, H = (float)G.h, h;
    if (U.toast[0] && GetTickCount64() - U.toastAt < 4000) {
        float w = measure(U.toast, F_BODY, W - d(72), TRUE, &h), x = (W - w - d(32)) / 2, y = H - d(60) - h;
        for (int i = 1; i <= 6; i++) fillRound(x - d(i), y - d(i * .5) + d(i), w + d(32 + 2 * i), h + d(20 + 2 * i), d(8 + i), gray(0, (U.dark ? .12f : .05f) / i));
        fillRound(x, y, w + d(32), h + d(20), d(8), P.dialog);
        strokeRound(x, y, w + d(32), h + d(20), d(8), d(1), P.ctlStroke);
        text(U.toast, F_BODY, x + d(16), y + d(10), w + d(2), h + d(2), P.text, T_WRAP);
    }
    if (U.tip)
        for (int i = 0; i < U.nhit; i++) {
            Hit* k = &U.hit[i];
            if (k->id != U.hover || !k->tip) continue;
            float w = measure(k->tip, F_SMALL, d(260), TRUE, &h) + d(16), x = max(d(4), min(k->x + k->w / 2 - w / 2, W - w - d(4))), y = k->y + k->h + d(6);
            fillRound(x, y, w, h + d(10), d(4), P.dialog);
            strokeRound(x, y, w, h + d(10), d(4), d(1), P.ctlStroke);
            text(k->tip, F_SMALL, x + d(8), y + d(5), w - d(14), h + d(2), P.text, T_WRAP);
            break;
        }
}
static void drawCaption(void) {
    const struct { int ht, g; } b[] = { { HTMINBUTTON, 0xE921 }, { HTMAXBUTTON, U.h && IsZoomed(U.h) ? 0xE923 : 0xE922 }, { HTCLOSE, 0xE8BB } };
    float bw = d(46), bh = d(32), x = G.w - 3 * bw;
    for (int i = 0; i < 3; i++, x += bw) {
        Col c = U.active ? P.text : P.text3;
        BOOL hot = U.ncHover == b[i].ht, down = U.ncPress == b[i].ht;
        if (b[i].ht == HTCLOSE && (hot || down)) { fillRect(x, 0, bw, bh, hexc(down ? 0xc84031 : 0xc42b1c, 1)); c = gray(255, 1); }
        else if (hot || down) fillRect(x, 0, bw, bh, fade(P.subtle, down ? .6f : 1));
        glyph(b[i].g, F_ICONS, x + bw / 2, bh / 2, c);
    }
}

static BOOL paintFrame(HDC to) {
    palette();
    U.nhit = U.nfocus = 0;
    U.animating = FALSE;
    if (!gBegin(P.page)) return FALSE;
    drawMain();
    if (U.look == 1) drawLook();
    if (U.look == 2) drawUpdates();
    drawToastTip();
    drawCaption();
    gEnd(to);
    return TRUE;
}

// ---------- the report ----------
static wchar_t* report(const Scan* s) {
    static const wchar_t* const names[] = { L"Thunderbolt and USB4", L"USB", L"Displays" };
    static const wchar_t* const hs[] = { L"OK", L"Note", L"Check", L"Fault" };
    size_t cap = 1 << 20, n = 0;
    wchar_t* b = malloc(cap * sizeof *b);
    if (!b) return NULL;
    #define PUT(...) do { int put_ = _snwprintf(b + n, cap - n - 1, __VA_ARGS__); if (put_ > 0) n += put_; } while (0)
    b[0] = 0;
    PUT(L"%ls %ls\r\n", APP_NAME, TEXT(VER_STR));
    for (int c = 0; c < SEC_COUNT; c++) {
        PUT(L"\r\n== %ls ==\r\n", names[c]);
        for (int i = 0; i < s->n; i++) {
            const Item* it = &s->it[i];
            if (it->sect != c) continue;
            TestRes tr;
            PUT(L"\r\n[%ls] %ls%ls%ls\r\n  %ls\r\n", hs[it->health], it->name, it->speed[0] ? L": " : L"", it->speed, it->sub);
            if (it->verdict[0]) PUT(L"  %ls\r\n", it->verdict);
            if (it->testable && testResult(it, &tr)) PUT(L"  Cable test: %ls\r\n", tr.text);
            for (int k = 0; k < it->nkv; k++) {         // reports get passed on: a phone's part numbers are cut short
                BOOL cut = isSerial(it->kv[k].k);
                PUT(cut ? L"    %-18ls %.6ls...\r\n" : L"    %-18ls %ls\r\n", it->kv[k].k, it->kv[k].v);
            }
        }
    }
    #undef PUT
    b[n] = 0;
    return b;
}
static void copyReport(void) {
    wchar_t* r = U.scan ? report(U.scan) : NULL;
    BOOL ok = FALSE;
    if (r && OpenClipboard(U.h)) {
        size_t cb = (wcslen(r) + 1) * sizeof *r;
        HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, cb);
        void* p = m ? GlobalLock(m) : NULL;
        EmptyClipboard();
        if (p) { memcpy(p, r, cb); GlobalUnlock(m); ok = SetClipboardData(CF_UNICODETEXT, m) != NULL; }
        if (m && !ok) GlobalFree(m);
        CloseClipboard();
    }
    free(r);
    toast(ok ? L"Report copied." : L"Couldn't copy the report. Try again.");
}

// ---------- window ----------
static void applyLook(void) {
    BOOL dark = U.theme == 2 || (U.theme == 0 && systemDark());
    int corner = 2, back = U.back == 0 ? 3 : U.back == 1 ? 2 : 1;
    MARGINS m = { -1, -1, -1, -1 };
    DwmSetWindowAttribute(U.h, 20, &dark, sizeof dark);
    DwmSetWindowAttribute(U.h, 33, &corner, sizeof corner);
    DwmExtendFrameIntoClientArea(U.h, &m);
    if (FAILED(DwmSetWindowAttribute(U.h, 38, &back, sizeof back))) U.back = 2;   // before Windows 11 22H2: a solid colour
    SetWindowPos(U.h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
static void cloak(BOOL on) { DwmSetWindowAttribute(U.h, 13, &on, sizeof on); U.cloaked = on; }

// Where the window was and how big, kept between runs. The height counts only when the person chose it; otherwise
// the window stays as tall as its list. Sizes are kept with their DPI, for screens that differ.
#ifndef PLACE_VALUE
#define PLACE_VALUE L"Window"
#endif
typedef struct { DWORD cb, dpi, sized; WINDOWPLACEMENT wp; } Place;
static void savePlace(void) {
    Place p = { sizeof p, GetDpiForWindow(U.h), U.userH > 0, { sizeof p.wp } };
    if (U.fitted && GetWindowPlacement(U.h, &p.wp)) RegSetKeyValueW(HKEY_CURRENT_USER, REG_KEY, PLACE_VALUE, REG_BINARY, &p, sizeof p);
}
static int loadPlace(void) {                           // how to show the window
    Place p;
    DWORD cb = sizeof p;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, PLACE_VALUE, RRF_RT_REG_BINARY, NULL, &p, &cb) != ERROR_SUCCESS || cb != sizeof p || p.cb != sizeof p || p.dpi < 48 || p.dpi > 960) return SW_SHOW;
    RECT r = p.wp.rcNormalPosition;
    if (r.right - r.left < 200 || r.bottom - r.top < 200 || !MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) return SW_SHOW;    // its screen is gone
    BOOL max = p.wp.showCmd == SW_SHOWMAXIMIZED || (p.wp.showCmd == SW_SHOWMINIMIZED && (p.wp.flags & WPF_RESTORETOMAXIMIZED));
    p.wp.length = sizeof p.wp;
    p.wp.showCmd = SW_HIDE;
    if (!SetWindowPlacement(U.h, &p.wp)) return SW_SHOW;
    int dpi = GetDpiForWindow(U.h);
    gScale(dpi / 96.f);
    SetWindowPos(U.h, NULL, 0, 0, MulDiv(r.right - r.left, dpi, p.dpi), MulDiv(r.bottom - r.top, dpi, p.dpi), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT c;
    GetClientRect(U.h, &c);
    if (p.sized) U.userH = c.bottom / G.s;
    U.placed = TRUE;
    return max ? SW_SHOWMAXIMIZED : SW_SHOW;
}

// As tall as the folded list, within the screen; a height the person chose is kept.
static void fitWindow(void) {
    U.fitPending = FALSE;
    if (IsZoomed(U.h) || IsIconic(U.h)) { U.fitted = TRUE; redraw(); return; }
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(U.h, MONITOR_DEFAULTTONEAREST), &mi);
    RECT w, c;
    GetWindowRect(U.h, &w); GetClientRect(U.h, &c);
    int nc = (w.bottom - w.top) - c.bottom, workH = mi.rcWork.bottom - mi.rcWork.top;
    float want = U.userH > 0 ? d(U.userH) : min(U.wantH, d(820));
    int H = min((int)(max(want, d(320)) + .5f) + nc, workH - (int)d(24)), y = w.top, x = w.left;
    if (!U.fitted && !U.placed) { y = mi.rcWork.top + (workH - H) / 2; x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - (w.right - w.left)) / 2; }
    else if (y + H > mi.rcWork.bottom) y = max(mi.rcWork.top, mi.rcWork.bottom - H);
    U.fitted = TRUE;
    SetWindowPos(U.h, NULL, x, y, w.right - w.left, H, SWP_NOZORDER | SWP_NOACTIVATE);
    redraw();
}

static void clicked(int id) {
    if (id >= ID_ROWTEST && U.scan && id - ID_ROWTEST < U.scan->n) {
        startTest(U.scan, U.scan->it[id - ID_ROWTEST].key, U.h, WM_APP_TEST, TEST_MS);
        redraw();
        return;
    }
    if (id >= ID_ROW && id < ID_ROWTEST && U.scan && id - ID_ROW < U.scan->n) {
        const wchar_t* k = U.scan->it[id - ID_ROW].key;
        setOpen(k, openIdx(k) < 0);
        redraw();
        return;
    }
    if (id >= ID_THEME && id < ID_THEME + 3) { U.theme = id - ID_THEME; regSet(L"Theme", U.theme); applyLook(); }
    else if (id >= ID_BACK && id < ID_BACK + 3) { U.back = id - ID_BACK; regSet(L"Background", U.back); applyLook(); }
    else if (id == ID_BLUR || id == ID_BLUR + 1) { U.blur = id - ID_BLUR; regSet(L"BlurSerials", U.blur); }
    else switch (id) {
    case ID_COPY: copyReport(); break;
    case ID_LOOK: U.look = 1; U.focus = 0; break;
    case ID_UPDATE: U.look = 2; U.focus = 0; if (g_upd != UPD_AVAILABLE) updStart(U.h, WM_APP_UPD, FALSE); break;
    case ID_INSTALL: updStart(U.h, WM_APP_UPD, TRUE); break;
    case ID_ACT:
        if (g_phoneNoDll) drvStart(U.h, WM_APP_DRIVER);
        else { InterlockedExchange64(&g_pairUntil, (LONG64)GetTickCount64() + 60000); phoneApply(U.scan); }
        break;
    case ID_PAGE: ShellExecuteW(U.h, L"open", UPD_PAGE, NULL, NULL, SW_SHOWNORMAL); break;
    case ID_DLGCLOSE: case ID_SCRIM: U.look = FALSE; U.focus = 0; break;
    case ID_TEST: if (!startTest(U.scan, NULL, U.h, WM_APP_TEST, TEST_MS)) toast(L"There is nothing connected to test."); break;
    case ID_STOP: InterlockedExchange(&g_testStop, 1); break;
    }
    redraw();
}
static void setHover(int id) {
    if (id == U.hover) return;
    U.hover = id; U.tip = FALSE;
    KillTimer(U.h, TM_TIP);
    if (id) SetTimer(U.h, TM_TIP, 500, NULL);
    redraw();
}
static BOOL key(int vk) {
    switch (vk) {
    case VK_F5: startScan(); return TRUE;
    case VK_ESCAPE: if (U.look) { U.look = FALSE; redraw(); } else PostMessageW(U.h, WM_CLOSE, 0, 0); return TRUE;
    case VK_TAB: {
        if (!U.nfocus) return TRUE;
        int at = -1;
        for (int i = 0; i < U.nfocus; i++) if (U.focusable[i] == U.focus) at = i;
        BOOL back = GetKeyState(VK_SHIFT) < 0;
        at = at < 0 ? (back ? U.nfocus - 1 : 0) : (at + (back ? U.nfocus - 1 : 1)) % U.nfocus;
        U.focus = U.focusable[at]; U.focusVis = TRUE;
        if (U.focus >= ID_ROW && U.scan) {             // bring the row into view
            BOOL test = U.focus >= ID_ROWTEST;
            int r = U.focus - (test ? ID_ROWTEST : ID_ROW), sec = -1;
            float y = d(2), w = G.w - d(32);
            for (int i = 0; i <= r && i < U.scan->n; i++) {
                const Item* it = &U.scan->it[i];
                for (; sec < it->sect; sec++) y += d(sec < 0 ? 30 : 42);
                if (i == r) break;
                y += d(54) + (openIdx(it->key) >= 0 ? detailsH(it, w - d(70), FALSE, 0, 0) + d(it->testable ? 48 : 6) : 0);
            }
            if (test) y += d(52) + detailsH(&U.scan->it[r], w - d(70), FALSE, 0, 0);
            if (y - d(30) < U.off) U.off = y - d(30);
            if (y + d(58) > U.off + U.listH) U.off = y + d(58) - U.listH;
        }
        redraw();
        return TRUE; }
    case VK_RETURN: case VK_SPACE: if (U.focus) { U.focusVis = TRUE; clicked(U.focus); return TRUE; } break;
    case VK_DOWN: U.off += d(54); redraw(); return TRUE;
    case VK_UP: U.off -= d(54); redraw(); return TRUE;
    case VK_NEXT: U.off += U.listH; redraw(); return TRUE;
    case VK_PRIOR: U.off -= U.listH; redraw(); return TRUE;
    }
    return FALSE;
}
// An Ethernet adapter gets its link seconds after it was plugged in, and Windows sends no device message for that.
static void WINAPI netChanged(void* ctx, MIB_IPINTERFACE_ROW* row, MIB_NOTIFICATION_TYPE type) { (void)row; (void)type; PostMessageW((HWND)ctx, WM_APP_NET, 0, 0); }

static BOOL capBtn(WPARAM c) { return c == HTMINBUTTON || c == HTMAXBUTTON || c == HTCLOSE; }

static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (!U.h) return DefWindowProcW(h, m, wp, lp);
    switch (m) {
    case WM_NCCALCSIZE:                                // the client area runs up into the title bar
        if (wp) {
            RECT* r = (RECT*)lp;
            LONG top = r->top;
            DefWindowProcW(h, m, wp, lp);
            r->top = top;
            if (IsZoomed(h)) { UINT p = GetDpiForWindow(h); r->top += GetSystemMetricsForDpi(SM_CYFRAME, p) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, p); }
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        LRESULT r = DefWindowProcW(h, m, wp, lp);
        if (r != HTCLIENT) return r;
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &p);
        float bw = d(46);
        if (p.y < d(32) && p.x >= G.w - 3 * bw) return p.x >= G.w - bw ? HTCLOSE : p.x >= G.w - 2 * bw ? HTMAXBUTTON : HTMINBUTTON;
        if (!IsZoomed(h) && p.y < d(6)) return p.x < d(8) ? HTTOPLEFT : HTTOP;
        return hitAt((float)p.x, (float)p.y) == ID_DRAG ? HTCAPTION : HTCLIENT; }
    case WM_NCMOUSEMOVE:
        if ((int)wp != U.ncHover) {
            U.ncHover = (int)wp;
            if (!U.ncTracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE | TME_NONCLIENT, h, 0 }; TrackMouseEvent(&t); U.ncTracking = TRUE; }
            setHover(0); redraw();
        }
        if (capBtn(wp)) return 0;
        break;
    case WM_NCMOUSELEAVE: U.ncTracking = FALSE; U.ncHover = U.ncPress = 0; redraw(); break;
    case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK: if (capBtn(wp)) { U.ncPress = (int)wp; redraw(); return 0; } break;
    case WM_NCLBUTTONUP:
        if (capBtn(wp)) {
            int was = U.ncPress;
            U.ncPress = 0; redraw();
            if (was == (int)wp) {
                if (wp == HTMINBUTTON) ShowWindow(h, SW_MINIMIZE);
                else if (wp == HTMAXBUTTON) ShowWindow(h, IsZoomed(h) ? SW_RESTORE : SW_MAXIMIZE);
                else PostMessageW(h, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        U.mx = (float)GET_X_LPARAM(lp); U.my = (float)GET_Y_LPARAM(lp);
        if (!U.tracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); U.tracking = TRUE; }
        if (U.ncHover) { U.ncHover = 0; redraw(); }
        if (U.thumb) {
            float th = max(U.listH * U.listH / U.content, d(24));
            U.off = (U.my - U.thumbDy - U.listY) / max(1, U.listH - th) * (U.content - U.listH);
            redraw();
        } else { setHover(hitAt(U.mx, U.my)); if (U.mx > G.w - d(20)) redraw(); }
        return 0;
    case WM_MOUSELEAVE: U.tracking = FALSE; U.mx = U.my = -1; setHover(0); redraw(); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
        SetCapture(h);
        U.focusVis = FALSE;
        if (!U.look && x >= G.w - d(12) && y >= U.listY && y < U.listY + U.listH && U.content > U.listH + 1) {
            float th = max(U.listH * U.listH / U.content, d(24)), ty = U.listY + U.off / (U.content - U.listH) * (U.listH - th);
            U.thumbDy = y >= ty && y < ty + th ? y - ty : th / 2;
            U.thumb = TRUE;
            SendMessageW(h, WM_MOUSEMOVE, wp, lp);
            return 0;
        }
        U.press = hitAt(x, y); U.hover = U.press; U.tip = FALSE;
        redraw();
        return 0; }
    case WM_LBUTTONUP: {
        int id = hitAt((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp)), was = U.press;
        U.press = 0; U.thumb = FALSE;
        ReleaseCapture();
        if (was && id == was) { U.focus = id; clicked(id); }
        redraw();
        return 0; }
    case WM_CAPTURECHANGED: U.thumb = FALSE; U.press = 0; return 0;
    case WM_MOUSEWHEEL: if (!U.look) { U.off -= GET_WHEEL_DELTA_WPARAM(wp) / 120.f * d(54); redraw(); } return 0;
    case WM_KEYDOWN: if (key((int)wp)) return 0; break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        BOOL ok = paintFrame(dc);
        EndPaint(h, &ps);
        if (ok && U.scanned && !U.fitted && !U.fitPending) { U.fitPending = TRUE; PostMessageW(h, WM_APP_FIT, 0, 0); }
        if (ok && U.cloaked && !U.ready && U.fitted) { U.ready = TRUE; PostMessageW(h, WM_APP_READY, 0, 0); }
        if (U.animating != U.animOn) { U.animOn = U.animating; if (U.animOn) SetTimer(h, TM_ANIM, 33, NULL); else KillTimer(h, TM_ANIM); }
        return 0; }
    case WM_SIZE: { RECT r; GetClientRect(h, &r); if (r.bottom > 0) gResize(r.right, r.bottom); redraw(); return 0; }
    case WM_GETMINMAXINFO: { MINMAXINFO* i = (MINMAXINFO*)lp; i->ptMinTrackSize.x = (LONG)d(460); i->ptMinTrackSize.y = (LONG)d(320); return 0; }
    case WM_ENTERSIZEMOVE: U.sizing = TRUE; U.sizeH = (float)G.h; break;
    case WM_EXITSIZEMOVE: U.sizing = FALSE; if (U.sizeH != G.h) U.userH = G.h / G.s; savePlace(); break;
    case WM_DPICHANGED: {
        RECT* r = (RECT*)lp;
        gScale(LOWORD(wp) / 96.f);
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0; }
    case WM_SETTINGCHANGE: applyLook(); redraw(); break;
    case WM_ACTIVATE: U.active = LOWORD(wp) != 0; redraw(); break;
    case WM_APP_UPD: redraw(); return 0;
    case WM_APP_DRIVER: toast(g_drvMsg); return 0;
    case WM_APP_PHONE: phoneApply(U.scan); redraw(); return 0;
    case WM_DEVICECHANGE: case WM_DISPLAYCHANGE: case WM_APP_NET:       // something was plugged in or out: look again once it settles
        SetTimer(h, TM_SCAN, 400, NULL);
        break;
    case WM_TIMER:
        if (wp == TM_SCAN) { KillTimer(h, TM_SCAN); startScan(); }
        if (wp == TM_TIP) { KillTimer(h, TM_TIP); U.tip = TRUE; }
        if (wp == TM_TOAST) { KillTimer(h, TM_TOAST); U.toast[0] = 0; }
        redraw();
        return 0;
    case WM_APP_SCAN: gotScan((Scan*)lp); return 0;
    case WM_APP_TEST: {
        if (g_testStop) toast(L"Test stopped.");
        else for (int i = 0; U.scan && i < U.scan->n; i++) {
            TestRes tr;
            if (testResult(&U.scan->it[i], &tr) && tr.health >= H_WARN) setOpen(U.scan->it[i].key, TRUE);
        }
        startScan();
        return 0; }
    case WM_APP_FIT: fitWindow(); return 0;
    case WM_APP_READY: cloak(FALSE); SetForegroundWindow(h); return 0;
    case WM_ENDSESSION: if (wp) savePlace(); break;
    case WM_DESTROY: savePlace(); InterlockedExchange(&g_testStop, 1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}
