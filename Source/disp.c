// Displays: how each monitor is connected, the standard in use and the link's speed.
//  - Windows (QueryDisplayConfig): the connector, picture mode and colour depth, so the data rate needed
//  - the monitor's EDID: the HDMI version and speed it supports
//  - NVIDIA (NVAPI): the live DisplayPort link; for HDMI, the monitor's own status registers (SCDC)
//  - Intel (Graphics Control Library): the live DisplayPort link, its error counters and the DSC switch (DPCD)
// NVIDIA's driver has no documented way to ask about compression (DSC), so there it is worked out from the numbers.
// With other graphics the standard is worked out from the picture mode and marked "at least".

typedef struct {
    int kind;                                  // 0 not known, 1 DisplayPort, 2 HDMI
    double rate, maxRate;                      // Gbps per lane
    int lanes, maxLanes;
    int dpcd;                                  // 0x14 = 1.4
    int bpc;                                   // as the driver sends it, 0 = not known
    BOOL dscKnown, dsc;                        // compression, as the monitor was told
    BOOL dscCapKnown, dscCap;                  // whether the monitor can take it
    BOOL scdc; int frl, tmdsHi;                // HDMI: Fixed Rate Link level (0 = TMDS)
    BOOL lockKnown, locked;
    BOOL errKnown; ULONG errors;               // link errors since the last read
    const wchar_t* from;
} Link;

static const wchar_t* const g_frlName[] = { L"TMDS", L"9 Gbps", L"18 Gbps", L"24 Gbps", L"32 Gbps", L"40 Gbps", L"48 Gbps" };
static const double g_frlGbps[] = { 0, 9, 18, 24, 32, 40, 48 };

// ---------- NVIDIA ----------
typedef void* (__cdecl *PFN_NvQuery)(unsigned);
static PFN_NvQuery g_nvq;
typedef struct { ULONG version, dpcd, maxRate, maxLanes, curRate, curLanes, colorFormat, range, colorimetry, bpc, bits; } NvDp;
typedef struct {
    ULONG version, mask;
    BYTE ddc, addr;
    BYTE* reg; ULONG regSize;
    BYTE* data; ULONG size;
    ULONG speed; int speedKhz;
    BYTE port; ULONG portSet;
} NvI2c;

static BOOL nvInit(void) {
    static int state;                          // 0 not tried, 1 there, 2 not there
    if (!state) {
        state = 2;
        HMODULE m = LoadLibraryExW(L"nvapi64.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (m) g_nvq = (PFN_NvQuery)(void*)GetProcAddress(m, "nvapi_QueryInterface");
        if (g_nvq) {
            int (__cdecl *init)(void) = (int (__cdecl*)(void))g_nvq(0x0150e828);
            if (init && init() == 0) state = 1;
        }
    }
    return state == 1;
}

static double dpRate(ULONG v) {                // NVAPI: units of 0.27 Gbps, or of 10 Mbps for the newer list
    return v >= 0xA0 ? v / 100.0 : v * 0.27;
}

static BOOL nvLink(const wchar_t* gdi, int tech, Link* l) {
    if (!nvInit()) return FALSE;
    int (__cdecl *getHandle)(const char*, void**) = (int (__cdecl*)(const char*, void**))g_nvq(0x35c29134);
    int (__cdecl *getOut)(void*, ULONG*) = (int (__cdecl*)(void*, ULONG*))g_nvq(0xd995937e);
    int (__cdecl *getDp)(void*, ULONG, NvDp*) = (int (__cdecl*)(void*, ULONG, NvDp*))g_nvq(0xc64ff367);
    int (__cdecl *getGpus)(void*, void**, ULONG*) = (int (__cdecl*)(void*, void**, ULONG*))g_nvq(0x34ef9506);
    int (__cdecl *i2cRead)(void*, NvI2c*) = (int (__cdecl*)(void*, NvI2c*))g_nvq(0x2fde12c5);
    char name[64];
    void* h = NULL;
    ULONG outId = 0;
    WideCharToMultiByte(CP_ACP, 0, gdi, -1, name, 64, NULL, NULL);
    if (!getHandle || !getOut || getHandle(name, &h) != 0 || getOut(h, &outId) != 0) return FALSE;
    if (getDp && tech != 5) {
        NvDp d;
        int r = -1;
        for (int ver = 2; ver >= 1 && r; ver--) {
            memset(&d, 0, sizeof d);
            d.version = sizeof d | (ver << 16);
            r = getDp(h, outId, &d);
        }
        if (r == 0 && (d.bits & 1) && d.curRate && d.curLanes) {
            static const int bpc[] = { 0, 6, 8, 10, 12, 16 };
            l->kind = 1;
            l->rate = dpRate(d.curRate); l->lanes = d.curLanes;
            l->maxRate = dpRate(d.maxRate); l->maxLanes = d.maxLanes;
            l->dpcd = d.dpcd;
            l->bpc = d.bpc < 6 ? bpc[d.bpc] : 0;
            l->from = L"the NVIDIA driver";
            return TRUE;
        }
    }
    if (tech == 5 && getGpus && i2cRead) {     // HDMI: the monitor's status registers over the cable's control wires
        void* gpus[64];
        ULONG n = 0;
        if (getGpus(h, gpus, &n) != 0 || !n) return FALSE;
        #define SCDC(REG, BUF, LEN) ({ NvI2c q = { 0 }; BYTE rg = (REG); q.version = sizeof q | (3 << 16); q.mask = outId; q.ddc = 1; \
            q.addr = 0xA8; q.reg = &rg; q.regSize = 1; q.data = (BUF); q.size = (LEN); q.speed = 0xFFFF; i2cRead(gpus[0], &q); })
        BYTE ver = 0, cfg[2] = { 0 }, tm = 0, st = 0, e[9] = { 0 };
        if (SCDC(0x01, &ver, 1) != 0 || !ver || ver == 0xFF) return FALSE;    // a monitor without SCDC (HDMI 1.4)
        l->kind = 2; l->scdc = TRUE;
        l->from = L"the monitor (SCDC)";
        if (SCDC(0x31, cfg, 1) == 0) l->frl = cfg[0] & 15;
        if (SCDC(0x20, &tm, 1) == 0) l->tmdsHi = (tm >> 1) & 1;
        if (SCDC(0x40, &st, 1) == 0) {
            int want = l->frl >= 3 ? 0x1E : 0x0E;
            l->lockKnown = st != 0; l->locked = (st & want) == want;
        }
        if (SCDC(0x50, e, 9) == 0) {
            for (int i = 0; i < 3; i++) if (e[i * 2 + 1] & 0x80) { l->errKnown = TRUE; l->errors += (e[i * 2 + 1] & 0x7F) << 8 | e[i * 2]; }
            if (l->frl >= 3 && (e[8] & 0x80)) l->errors += (e[8] & 0x7F) << 8 | e[7];
        }
        #undef SCDC
        return TRUE;
    }
    return FALSE;
}

// ---------- Intel ----------
#pragma pack(push, 8)
typedef struct { UINT32 Size; BYTE Version; UINT32 App; UINT32 Flags; UINT32 Supported; UINT32 Uid[4]; } CtlInit;
typedef struct { UINT32 Size; BYTE Version; UINT64 Encoder; UINT64 Encoder2; UINT32 Type; BYTE Rest[172]; } CtlProps;
typedef struct { UINT32 Size; BYTE Version; UINT32 Op, Flags, Address; UINT64 Rad; UINT32 Port, DataSize; BYTE Data[132]; } CtlAux;
#pragma pack(pop)
_Static_assert(sizeof(CtlInit) == 36 && sizeof(CtlProps) == 200 && sizeof(CtlAux) == 176 && offsetof(CtlAux, Data) == 40, "Intel layouts");
typedef int (__cdecl *PFN_ctlInit)(CtlInit*, void**);
typedef int (__cdecl *PFN_ctlEnum)(void*, UINT32*, void**);
typedef int (__cdecl *PFN_ctlProps)(void*, CtlProps*);
typedef int (__cdecl *PFN_ctlAux)(void*, CtlAux*);
static void* g_ctl;
static PFN_ctlEnum g_ctlDevs, g_ctlOuts;
static PFN_ctlProps g_ctlProps;
static PFN_ctlAux g_ctlAux;

static BOOL ctlStart(void) {
    static int state;
    if (!state) {
        state = 2;
        HMODULE m = LoadLibraryExW(L"ControlLib.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (m) {
            PFN_ctlInit init = (PFN_ctlInit)(void*)GetProcAddress(m, "ctlInit");
            g_ctlDevs = (PFN_ctlEnum)(void*)GetProcAddress(m, "ctlEnumerateDevices");
            g_ctlOuts = (PFN_ctlEnum)(void*)GetProcAddress(m, "ctlEnumerateDisplayOutputs");
            g_ctlProps = (PFN_ctlProps)(void*)GetProcAddress(m, "ctlGetDisplayProperties");
            g_ctlAux = (PFN_ctlAux)(void*)GetProcAddress(m, "ctlAUXAccess");
            CtlInit a = { 0 };
            a.Size = sizeof a; a.App = 0x10001;
            if (init && g_ctlDevs && g_ctlOuts && g_ctlProps && g_ctlAux && init(&a, &g_ctl) == 0) state = 1;
        }
    }
    return state == 1;
}
static BOOL auxRead(void* out, UINT32 addr, BYTE* d, int n) {
    CtlAux a = { 0 };
    a.Size = sizeof a; a.Op = 1; a.Flags = 1; a.Address = addr; a.DataSize = n;
    if (g_ctlAux(out, &a) != 0) return FALSE;
    memcpy(d, a.Data, n);
    return TRUE;
}
static double bwRate(int code, BOOL uhbr) {
    if (uhbr) return code == 1 ? 10 : code == 2 ? 20 : code == 4 ? 13.5 : 0;
    return code * 0.27;
}
static BOOL intelLink(UINT32 target, Link* l) {
    if (!ctlStart()) return FALSE;
    void* dev[8]; void* outs[32];
    UINT32 nd = 0;
    if (g_ctlDevs(g_ctl, &nd, NULL) != 0 || !nd) return FALSE;
    nd = min(nd, 8);
    if (g_ctlDevs(g_ctl, &nd, dev) != 0) return FALSE;
    for (UINT32 i = 0; i < nd; i++) {
        UINT32 no = 0;
        if (g_ctlOuts(dev[i], &no, NULL) != 0 || !no) continue;
        no = min(no, 32);
        if (g_ctlOuts(dev[i], &no, outs) != 0) continue;
        for (UINT32 k = 0; k < no; k++) {
            CtlProps p = { 0 };
            p.Size = sizeof p;
            if (!outs[k] || g_ctlProps(outs[k], &p) != 0 || (UINT32)p.Encoder != target || p.Type != 1) continue;
            BYTE caps[3], set[9], st[3], er[8], dsc = 0;
            if (!auxRead(outs[k], 0x000, caps, 3) || !auxRead(outs[k], 0x100, set, 9)) return FALSE;
            BOOL uhbr = set[8] == 2;
            l->rate = bwRate(set[0], uhbr);
            l->lanes = set[1] & 31;
            if (l->rate <= 0 || !l->lanes) return FALSE;
            l->kind = 1;
            l->maxRate = max(l->rate, bwRate(caps[1], FALSE));
            l->maxLanes = caps[2] & 31;
            l->dpcd = caps[0];
            l->from = L"the monitor (DPCD)";
            if (auxRead(outs[k], 0x160, &dsc, 1)) { l->dscKnown = TRUE; l->dsc = dsc & 1; }
            if (caps[0] >= 0x14 && auxRead(outs[k], 0x060, &dsc, 1)) { l->dscCapKnown = TRUE; l->dscCap = dsc & 1; }
            if (auxRead(outs[k], 0x202, st, 3)) {
                l->lockKnown = TRUE; l->locked = (st[2] & 1) != 0;
                for (int n = 0; n < l->lanes && n < 4; n++) if (((st[n / 2] >> (n % 2 * 4)) & 7) != 7) l->locked = FALSE;
            }
            if (!uhbr && auxRead(outs[k], 0x210, er, 8))
                for (int n = 0; n < l->lanes && n < 4; n++)
                    if (er[n * 2 + 1] & 0x80) { l->errKnown = TRUE; l->errors += (er[n * 2 + 1] & 0x7F) << 8 | er[n * 2]; }
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL readLink(const wchar_t* gdi, UINT32 target, int tech, Link* l) {
    memset(l, 0, sizeof *l);
    if (nvLink(gdi, tech, l)) return TRUE;
    memset(l, 0, sizeof *l);
    if (tech != 5 && intelLink(target, l)) return TRUE;
    memset(l, 0, sizeof *l);
    return FALSE;
}

// ---------- EDID ----------
typedef struct { BOOL ok, sumOk, hdmi, dsc; int tmdsMHz, frl; wchar_t name[32]; } Edid;

static void parseEdid(const BYTE* b, DWORD cb, Edid* e);
static void readEdid(const wchar_t* monPath, Edid* e) {
    memset(e, 0, sizeof *e);
    wchar_t p[300], key[400];
    if (wcslen(monPath) < 8) return;
    copyStr(p, monPath + 4, 300);                   // DISPLAY#SAM7346#5&…#{guid}
    wchar_t* g = wcsstr(p, L"#{");
    if (g) *g = 0;
    for (wchar_t* c = p; *c; c++) if (*c == '#') *c = '\\';
    _snwprintf(key, 399, L"SYSTEM\\CurrentControlSet\\Enum\\%ls\\Device Parameters", p);
    key[399] = 0;
    BYTE b[1024];
    DWORD cb = sizeof b;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"EDID", RRF_RT_REG_BINARY, NULL, b, &cb) != ERROR_SUCCESS || cb < 128) return;
    parseEdid(b, cb, e);
}
static void parseEdid(const BYTE* b, DWORD cb, Edid* e) {
    e->ok = e->sumOk = TRUE;
    for (DWORD o = 0; o + 128 <= cb; o += 128) {
        BYTE s = 0;
        for (int i = 0; i < 128; i++) s += b[o + i];
        if (s) e->sumOk = FALSE;
    }
    for (int o = 54; o < 126; o += 18)
        if (!b[o] && !b[o + 1] && b[o + 3] == 0xFC) {
            for (int i = 0; i < 13 && b[o + 5 + i] != 10; i++) e->name[i] = b[o + 5 + i];
            trimStr(e->name);
        }
    for (DWORD o = 128; o + 128 <= cb; o += 128) {
        if (b[o] != 2) continue;                    // CTA-861 extension
        int end = b[o + 2];
        if (end < 4 || end > 127) continue;
        for (int i = 4; i < end; ) {
            int tag = b[o + i] >> 5, len = b[o + i] & 31;
            const BYTE* d = b + o + i + 1;
            if (i + 1 + len > end) break;
            int oui = len >= 3 ? d[0] | d[1] << 8 | d[2] << 16 : 0;
            if (tag == 3 && oui == 0x000C03) { e->hdmi = TRUE; if (len >= 7) e->tmdsMHz = max(e->tmdsMHz, d[6] * 5); }
            if ((tag == 3 && oui == 0xC45DD8) || (tag == 7 && len && d[0] == 0x79)) {
                e->hdmi = TRUE;
                if (len >= 5) e->tmdsMHz = max(e->tmdsMHz, d[4] * 5);
                if (len >= 7) e->frl = max(e->frl, d[6] >> 4);
                if (len >= 11 && (d[10] & 0x80)) e->dsc = TRUE;
            }
            i += 1 + len;
        }
    }
}

// ---------- the scan ----------
static const wchar_t* dpRateName(double r) {
    return r < 1.7 ? L"RBR" : r < 2.8 ? L"HBR" : r < 5.5 ? L"HBR2" : r < 8.2 ? L"HBR3" : r < 11 ? L"UHBR10" : r < 14 ? L"UHBR13.5" : L"UHBR20";
}

// What an HDMI Fixed Rate Link has left for the picture: 16 of every 18 bits, less about 2% for error correction.
static double frlUsable(double gbps) { return gbps * 16 / 18 * 0.98; }

// Display Stream Compression: what the monitor was told, else whether the picture fits the link without it.
static BOOL dscRow(Item* it, BOOL known, BOOL on, double need, double usable) {
    if (known) kv(it, L"Compression (DSC)", on ? L"In use" : L"Not in use");
    else if (need <= 0 || usable <= 0) return FALSE;    // not known: no row
    else if ((on = need > usable * 1.001)) kv(it, L"Compression (DSC)", L"In use: the picture needs %.1f Gbps and the link carries %.1f", need, usable);
    else kv(it, L"Compression (DSC)", L"Not needed: the picture fits the link uncompressed");
    return on;
}

static void scanDisplays(Scan* out) {
    UINT32 np = 0, nm = 0;
    DISPLAYCONFIG_PATH_INFO* paths = NULL;
    DISPLAYCONFIG_MODE_INFO* modes = NULL;
    LONG r = ERROR_INSUFFICIENT_BUFFER;
    for (int tries = 0; tries < 4 && r == ERROR_INSUFFICIENT_BUFFER; tries++) {
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return;
        free(paths); free(modes);
        paths = calloc(np + 1, sizeof *paths);
        modes = calloc(nm + 1, sizeof *modes);
        r = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths, &nm, modes, NULL);
    }
    if (r != ERROR_SUCCESS) np = 0;
    BOOL laptop = FALSE;
    SYSTEM_POWER_STATUS ps;
    if (GetSystemPowerStatus(&ps)) laptop = !(ps.BatteryFlag & 128) && ps.BatteryFlag != 255;

    for (UINT32 i = 0; i < np; i++) {
        DISPLAYCONFIG_PATH_INFO* p = &paths[i];
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn = { 0 };
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sn = { 0 };
        DISPLAYCONFIG_ADAPTER_NAME an = { 0 };
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO ci = { 0 };
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME; tn.header.size = sizeof tn;
        tn.header.adapterId = p->targetInfo.adapterId; tn.header.id = p->targetInfo.id;
        sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; sn.header.size = sizeof sn;
        sn.header.adapterId = p->sourceInfo.adapterId; sn.header.id = p->sourceInfo.id;
        an.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME; an.header.size = sizeof an;
        an.header.adapterId = p->targetInfo.adapterId;
        ci.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO; ci.header.size = sizeof ci;
        ci.header.adapterId = p->targetInfo.adapterId; ci.header.id = p->targetInfo.id;
        DisplayConfigGetDeviceInfo(&tn.header);
        DisplayConfigGetDeviceInfo(&sn.header);
        DisplayConfigGetDeviceInfo(&an.header);
        BOOL haveCi = DisplayConfigGetDeviceInfo(&ci.header) == ERROR_SUCCESS;

        Item* it = addItem(out, SEC_DISP);
        if (!it) break;
        int tech = (int)p->targetInfo.outputTechnology;
        BOOL dp = tech == 10 || tech == 11 || tech == 18, hdmi = tech == 5;
        copyStr(it->gdi, sn.viewGdiDeviceName, 32);
        copyStr(it->mon, tn.monitorDevicePath, 300);
        it->target = p->targetInfo.id;
        it->port = tech;
        it->testable = dp || hdmi;
        it->builtIn = tech == 11 || tech == (int)0x80000000;
        it->glyph = tech == 11 || tech == (int)0x80000000 ? 0xE7F8 : 0xE7F4;
        _snwprintf(it->key, 299, L"%ls", tn.monitorDevicePath);
        copyStr(it->ident, it->key, 120);

        Edid e;
        readEdid(tn.monitorDevicePath, &e);
        copyStr(it->name, tn.monitorFriendlyDeviceName[0] ? tn.monitorFriendlyDeviceName : e.name[0] ? e.name : tech == 11 || tech == (int)0x80000000 ? L"Built-in screen" : L"Monitor", 128);

        // the graphics card behind it
        wchar_t gpu[128] = L"", gid[300];
        copyStr(gid, wcslen(an.adapterDevicePath) > 4 ? an.adapterDevicePath + 4 : L"", 300);
        wchar_t* g = wcsstr(gid, L"#{");
        if (g) *g = 0;
        for (wchar_t* c = gid; *c; c++) if (*c == '#') *c = '\\';
        DEVINST gd;
        if (gid[0] && CM_Locate_DevNodeW(&gd, gid, 0) == CR_SUCCESS) devName(gd, gpu, 128);
        BOOL nv = StrStrIW(gid, L"VEN_10DE") != NULL, amd = StrStrIW(gid, L"VEN_1002") != NULL;

        // the picture
        double hz = 0, pix = 0;
        int w = 0, h = 0;
        if (p->targetInfo.modeInfoIdx < nm && modes[p->targetInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
            DISPLAYCONFIG_VIDEO_SIGNAL_INFO* s = &modes[p->targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
            pix = (double)s->pixelRate;
            w = s->activeSize.cx; h = s->activeSize.cy;
            if (s->vSyncFreq.Denominator) hz = (double)s->vSyncFreq.Numerator / s->vSyncFreq.Denominator;
        }
        int bpc = haveCi && ci.bitsPerColorChannel ? (int)ci.bitsPerColorChannel : 8;
        int enc = haveCi ? (int)ci.colorEncoding : 0;
        Link l;
        BOOL live = readLink(it->gdi, it->target, tech, &l);
        if (live && l.bpc) bpc = l.bpc;
        double bpp = enc == 2 ? bpc * 2 : enc == 3 ? bpc * 1.5 : bpc * 3;
        double need = pix * bpp / 1e9;               // picture data, Gbps
        static const wchar_t* const encName[] = { L"RGB", L"YCbCr 4:4:4", L"YCbCr 4:2:2", L"YCbCr 4:2:0", L"" };

        const wchar_t* conn = tech == 18 ? L"DisplayPort through USB4 or Thunderbolt" : tech == 11 || tech == (int)0x80000000 ? L"Built in" :
            tech == 10 ? (laptop || !nv ? L"DisplayPort, or USB-C carrying DisplayPort" : L"DisplayPort") : hdmi ? L"HDMI" : tech == 4 ? L"DVI" : tech == 0 ? L"VGA" :
            tech == 15 ? L"Wireless (Miracast)" : tech == 16 ? L"USB display adapter" : tech == 17 ? L"Virtual display" : L"Other";
        wchar_t std[96] = L"", t[48];

        if (live && l.kind == 1) {
            double raw = l.rate * l.lanes, pay = l.rate > 9.9 ? raw * 128 / 132 : raw * 0.8;
            BOOL dsc = l.dscKnown ? l.dsc : need > pay * 1.001;
            // the oldest DisplayPort version that has this link rate and compression
            wcscpy(std, l.rate > 9.9 ? L"DisplayPort 2.1" : l.rate > 8 || dsc ? L"DisplayPort 1.4" : l.rate > 5 ? L"DisplayPort 1.2" : L"DisplayPort 1.1");
            it->gbps = raw;
            gbpsText(raw, it->speed, 48);
            kv(it, L"Link", L"%ls: %d lane%ls of %.2f Gbps (%ls)", it->speed, l.lanes, l.lanes == 1 ? L"" : L"s", l.rate, dpRateName(l.rate));
            kv(it, L"Standard in use", L"%ls", std);
            if (l.maxRate > 0) kv(it, L"Link can do", L"%d lanes of %.2f Gbps (%ls)", l.maxLanes, l.maxRate, dpRateName(l.maxRate));
            if (l.dpcd) kv(it, L"Monitor reports", L"DisplayPort %d.%d", l.dpcd >> 4, l.dpcd & 15);
            kv(it, L"Picture data", dsc ? L"%.1f Gbps before compression, %.1f usable" : L"%.1f Gbps of %.1f usable", need, pay);
            dscRow(it, l.dscKnown, l.dsc, need, pay);
            if (l.dscCapKnown) kv(it, L"Monitor takes DSC", l.dscCap ? L"Yes" : L"No");
            if (l.lockKnown && !l.locked) finding(it, H_BAD, L"The DisplayPort link isn't stable right now. Reseat or replace the cable.");
            if (l.maxLanes && l.lanes < l.maxLanes)
                finding(it, tech == 18 ? H_NOTE : H_WARN, L"Only %d of %d DisplayPort lanes are in use. A damaged cable or connector does this, and so does a USB-C dock that shares its lanes with USB.", l.lanes, l.maxLanes);
            else if (l.maxRate > l.rate + 0.1)
                finding(it, H_NOTE, L"The link runs at %ls and could do %ls. That's normal if this picture mode doesn't need more. If higher refresh rates are missing, try a better cable.",
                        dpRateName(l.rate), dpRateName(l.maxRate));
        } else if (hdmi) {
            double mhz = pix * (enc == 3 ? 0.5 : 1) * (enc == 2 ? 1 : bpc / 8.0) / 1e6;    // TMDS character rate
            if (live && l.frl > 0) {
                wcscpy(std, L"HDMI 2.1");
                if (l.frl < 7) { copyStr(it->speed, g_frlName[l.frl], 48); it->gbps = g_frlGbps[l.frl]; }
                kv(it, L"Link", l.frl < 7 ? L"%ls Fixed Rate Link (FRL %d)" : L"%ls Fixed Rate Link, level %d", l.frl < 7 ? g_frlName[l.frl] : L"", l.frl);
            } else {
                BOOL v21 = mhz > 601;
                wcscpy(std, v21 ? L"HDMI 2.1" : mhz > 341 || (live && l.tmdsHi) ? L"HDMI 2.0" : mhz > 226 ? L"HDMI 1.3/1.4" : L"HDMI 1.x");
                it->gbps = v21 ? need : mhz * 30 / 1000;
                gbpsText(it->gbps, t, 48);
                if (v21) _snwprintf(it->speed, 47, L"%ls needed", t); else copyStr(it->speed, t, 48);
                if (v21) kv(it, L"Link", L"Fixed Rate Link; the exact rate isn't readable here");
                else kv(it, L"Link", L"%ls: TMDS at %.0f MHz", t, mhz);
            }
            kv(it, L"Standard in use", L"%ls", std);
            if (e.hdmi) {
                if (e.frl && e.frl < 7) kv(it, L"Monitor supports", L"HDMI 2.1, %ls", g_frlName[e.frl]);
                else if (e.frl) kv(it, L"Monitor supports", L"HDMI 2.1 or newer");
                else if (e.tmdsMHz > 340) kv(it, L"Monitor supports", L"HDMI 2.0, %.1f Gbps", e.tmdsMHz * 0.03);
                else if (e.tmdsMHz) kv(it, L"Monitor supports", L"HDMI 1.4, %.1f Gbps", e.tmdsMHz * 0.03);
            }
            kv(it, L"Picture data", L"%.1f Gbps", need);
            if (!amd) {                              // AMD's driver gives no live link, so nothing is said about DSC there
                double most = e.frl && e.frl < 7 ? g_frlGbps[e.frl] : 48;
                if (live && l.frl > 0) dscRow(it, FALSE, FALSE, need, l.frl < 7 ? frlUsable(g_frlGbps[l.frl]) : 0);
                else if (mhz > 601) { if (need > frlUsable(most) * 1.001) dscRow(it, FALSE, FALSE, need, frlUsable(most)); }    // else not known: no row
                else if (mhz > 0) kv(it, L"Compression (DSC)", live ? L"Not in use: this kind of HDMI link has none" : L"Not needed: the picture fits an HDMI 2.0 link");
                if (e.frl) kv(it, L"Monitor takes DSC", e.dsc ? L"Yes" : L"Not listed");
            }
            if (live && l.lockKnown && !l.locked) finding(it, H_BAD, L"The monitor reports that the HDMI signal isn't locked. Reseat or replace the cable.");
            if (live && l.frl > 0 && e.frl > l.frl && e.frl < 7)
                finding(it, H_NOTE, L"The link runs at %ls and the monitor can do %ls. The graphics card may be the limit; if not, use an Ultra High Speed HDMI cable.", g_frlName[min(l.frl, 6)], g_frlName[e.frl]);
        } else if (dp) {
            // no driver to ask: the slowest full-size link that carries this picture
            const wchar_t* least = need <= 8.64 ? L"DisplayPort 1.1" : need <= 17.28 ? L"DisplayPort 1.2" : L"DisplayPort 1.4";
            _snwprintf(std, 95, L"at least %ls", least);
            it->gbps = need;
            gbpsText(need, t, 48);
            _snwprintf(it->speed, 47, L"%ls needed", t);
            kv(it, L"Standard in use", L"At least %ls, worked out from the picture mode", least);
            kv(it, L"Picture data", L"%.1f Gbps", need);
            kv(it, L"Live link", L"This graphics driver doesn't share it");
        } else if (need > 0) kv(it, L"Picture data", L"%.1f Gbps", need);

        if (w) kv(it, L"Picture", L"%d × %d at %.0f Hz, %d-bit %ls%ls", w, h, hz, bpc, enc >= 0 && enc < 5 ? encName[enc] : L"", haveCi && (ci.value & 2) ? L", HDR on" : L"");
        kv(it, L"Connector", L"%ls", conn);
        if (gpu[0]) kv(it, L"Graphics card", L"%ls", gpu);
        if (live && l.from) kv(it, L"Read from", L"%ls", l.from);

        _snwprintf(it->sub, 255, L"%ls · %d × %d at %.0f Hz", std[0] ? std : conn, w, h, hz);
        if (tech == 18) {
            size_t n = wcslen(it->sub);
            _snwprintf(it->sub + n, 255 - n, L" · through USB-C");
        }
        if (e.ok && !e.sumOk) finding(it, H_WARN, L"The monitor's identification data (EDID) is damaged. A bad cable or adapter can do this.");

        // a faster mode at this size
        DEVMODEW dm = { 0 }, cur = { 0 };
        DWORD best = 0;
        dm.dmSize = cur.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(it->gdi, ENUM_CURRENT_SETTINGS, &cur))
            for (DWORD k = 0; EnumDisplaySettingsW(it->gdi, k, &dm); k++)
                if (dm.dmPelsWidth == cur.dmPelsWidth && dm.dmPelsHeight == cur.dmPelsHeight && dm.dmDisplayFrequency > best) best = dm.dmDisplayFrequency;
        if (best > cur.dmDisplayFrequency + 1) {
            kv(it, L"Fastest here", L"%lu Hz at this resolution", best);
            finding(it, H_NOTE, L"This screen can run at %lu Hz over this cable and is set to %lu Hz. Change it in Settings, System, Display, Advanced display.", best, cur.dmDisplayFrequency);
        }
    }
    free(paths); free(modes);
}
