// What a scan finds: one Item per row of the window, with its details and what's wrong with it.

enum { SEC_TB, SEC_USB, SEC_DISP, SEC_COUNT };
enum { H_OK, H_NOTE, H_WARN, H_BAD };          // fine / could be faster / probably the cable / a fault

#define MAX_ITEMS 160
#define MAX_KV 26

typedef struct { wchar_t k[40]; wchar_t v[200]; } KV;

typedef struct {
    int sect, health;
    int glyph;
    wchar_t key[300];                          // stays the same between scans (USB: hub + port)
    wchar_t ident[120];                        // what is plugged in there (USB: VID, PID, serial)
    wchar_t name[128];
    wchar_t sub[256];                          // "USB 3.2 Gen 2 · Intel controller, port 25"
    wchar_t speed[48];                         // "10 Gbps"
    wchar_t power[48];                         // "1.44 A": what a phone takes right now
    wchar_t verdict[640];                      // plain words, when health isn't H_OK
    KV kv[MAX_KV]; int nkv;
    // USB, for the test
    wchar_t hub[300]; int port;
    int act;                                   // a phone: what its extra button does
    BOOL testable, isHub, builtIn;             // builtIn: part of the PC, or a hub: listed only when something is wrong
    DWORD devinst;
    double gbps;
    // displays, for the test
    wchar_t gdi[32]; UINT32 target;
    wchar_t mon[300];
} Item;

typedef struct { Item it[MAX_ITEMS]; int n; int tbGen; BOOL usb4; } Scan;   // tbGen, usb4: what the PC's own controller does

static void kv(Item* it, const wchar_t* k, const wchar_t* fmt, ...) {
    if (it->nkv >= MAX_KV) return;
    KV* e = &it->kv[it->nkv++];
    wcsncpy(e->k, k, 39); e->k[39] = 0;
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(e->v, 199, fmt, ap);
    va_end(ap);
    e->v[199] = 0;
}

static void kvSet(Item* it, const wchar_t* k, const wchar_t* fmt, ...) {     // replaces the row of that name
    wchar_t b[200];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 199, fmt, ap);
    va_end(ap);
    b[199] = 0;
    for (int i = 0; i < it->nkv; i++) if (!wcscmp(it->kv[i].k, k)) { wcscpy(it->kv[i].v, b); return; }
    kv(it, k, L"%ls", b);
}

// Adds a finding; the worst one decides the row's colour, all of them are listed.
static void finding(Item* it, int health, const wchar_t* fmt, ...) {
    wchar_t b[400];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 399, fmt, ap);
    va_end(ap);
    b[399] = 0;
    size_t n = wcslen(it->verdict);
    if (health > it->health && n) {                          // the worst first
        wchar_t old[640];
        wcscpy(old, it->verdict);
        _snwprintf(it->verdict, 639, L"%ls %ls", b, old);
    } else _snwprintf(it->verdict + n, 639 - n, L"%ls%ls", n ? L" " : L"", b);
    it->verdict[639] = 0;
    if (health > it->health) it->health = health;
}

static Item* addItem(Scan* s, int sect) {
    if (s->n >= MAX_ITEMS) return NULL;
    Item* it = &s->it[s->n++];
    memset(it, 0, sizeof *it);
    it->sect = sect;
    return it;
}

static void copyStr(wchar_t* d, const wchar_t* s, int cch) { wcsncpy(d, s, cch - 1); d[cch - 1] = 0; }

static void trimStr(wchar_t* s) {
    int n = (int)wcslen(s);
    while (n && (s[n - 1] <= ' ' || s[n - 1] == 0xFFFD)) s[--n] = 0;
    int i = 0;
    while (s[i] && s[i] <= ' ') i++;
    if (i) memmove(s, s + i, (n - i + 1) * sizeof(wchar_t));
}

static void gbpsText(double g, wchar_t* out, int cch) {
    if (g <= 0) out[0] = 0;
    else if (g < 0.01) _snwprintf(out, cch, L"%.1f Mbps", g * 1000);
    else if (g < 1) _snwprintf(out, cch, L"%.0f Mbps", g * 1000);
    else if (fabs(g - floor(g + 0.5)) < 0.05) _snwprintf(out, cch, L"%.0f Gbps", g);
    else _snwprintf(out, cch, L"%.1f Gbps", g);
    out[cch - 1] = 0;
}

// ---------- device tree helpers (cfgmgr32) ----------
static const DEVPROPKEY PK_Friendly  = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
static const DEVPROPKEY PK_Desc      = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
static const DEVPROPKEY PK_HwIds     = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 3 };
static const DEVPROPKEY PK_CompatIds = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 4 };
static const DEVPROPKEY PK_Class     = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 9 };
static const DEVPROPKEY PK_Address   = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 30 };
static const DEVPROPKEY PK_BusDesc   = { { 0x540b947e, 0x8b40, 0x45bc, { 0xa8, 0xa2, 0x6a, 0x0b, 0x89, 0x4c, 0xbd, 0xa2 } }, 4 };

static BOOL devStr(DEVINST d, const DEVPROPKEY* k, wchar_t* out, int cch) {   // the first string of a list
    wchar_t b[1024];
    DEVPROPTYPE t;
    ULONG cb = sizeof b - 2 * sizeof(wchar_t);
    out[0] = 0;
    memset(b, 0, sizeof b);
    if (CM_Get_DevNode_PropertyW(d, k, &t, (BYTE*)b, &cb, 0) != CR_SUCCESS) return FALSE;
    copyStr(out, b, cch);
    trimStr(out);
    return out[0] != 0;
}
static BOOL devListHas(DEVINST d, const DEVPROPKEY* k, const wchar_t* part) {
    wchar_t b[2048];
    DEVPROPTYPE t;
    ULONG cb = sizeof b - 2 * sizeof(wchar_t);
    memset(b, 0, sizeof b);
    if (CM_Get_DevNode_PropertyW(d, k, &t, (BYTE*)b, &cb, 0) != CR_SUCCESS) return FALSE;
    for (const wchar_t* p = b; *p; p += wcslen(p) + 1) if (StrStrIW(p, part)) return TRUE;
    return FALSE;
}
static DWORD devU32(DEVINST d, const DEVPROPKEY* k, DWORD def) {
    DWORD v = 0;
    DEVPROPTYPE t;
    ULONG cb = sizeof v;
    return CM_Get_DevNode_PropertyW(d, k, &t, (BYTE*)&v, &cb, 0) == CR_SUCCESS ? v : def;
}
static void devId(DEVINST d, wchar_t* out, int cch) {
    if (CM_Get_Device_IDW(d, out, cch, 0) != CR_SUCCESS) out[0] = 0;
}
static ULONG devProblem(DEVINST d) {
    ULONG st = 0, pb = 0;
    if (CM_Get_DevNode_Status(&st, &pb, d, 0) != CR_SUCCESS) return 0;
    return (st & DN_HAS_PROBLEM) ? pb : 0;
}
static void devName(DEVINST d, wchar_t* out, int cch) {
    if (!devStr(d, &PK_Friendly, out, cch)) devStr(d, &PK_Desc, out, cch);
}
static int hexAfter(const wchar_t* s, const wchar_t* tag) {   // "VEN_8086" → 0x8086; -1 when absent
    const wchar_t* p = StrStrIW(s, tag);
    return p ? (int)wcstoul(p + wcslen(tag), NULL, 16) : -1;
}
