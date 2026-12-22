// USB: every hub's ports, asked through the hub driver (no administrator rights needed).
//  - the negotiated speed: NODE_CONNECTION_INFORMATION_EX (low/full/high), _EX_V2 (5 Gbps or 10+),
//    SUPERSPEEDPLUS_INFORMATION (the exact lane speed and lane count)
//  - what the device could do: its own BOS and qualifier descriptors
//  - the port: USB-C or not, and whether it has a USB 3 half

#define IOCTL_HUB_NODE_INFO     0x220408
#define IOCTL_HUB_GET_DESC      0x220410
#define IOCTL_HUB_CONN_EX       0x220448
#define IOCTL_HUB_PORT_PROPS    0x220458
#define IOCTL_HUB_CONN_V2       0x22045C
#define IOCTL_HUB_CONN_SSP      0x220484

static const GUID GUID_USB_HUB = { 0xf18a0e88, 0xc30c, 0x11d0, { 0x88, 0x15, 0x00, 0xa0, 0xc9, 0x06, 0xbe, 0xd8 } };

#pragma pack(push, 1)
typedef struct {
    ULONG index;
    BYTE desc[18];
    BYTE config, speed, isHub;
    USHORT address;
    ULONG pipes, status;
    BYTE rest[30 * 8];
} ConnEx;
typedef struct { ULONG index; BYTE bmRequest, bRequest; USHORT wValue, wIndex, wLength; } DescReq;
#pragma pack(pop)
typedef struct { ULONG index, length, protocols, flags; } ConnV2;
typedef struct { ULONG index, length, rx, rxLanes, tx, txLanes; } ConnSsp;
typedef struct { ULONG index, length, props; USHORT compIndex, compPort; wchar_t compHub[260]; } PortProps;

static HANDLE openHub(const wchar_t* path) {
    return CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

// One descriptor, asked from the device itself. Returns its length, or -1.
static int getDesc(HANDLE hub, int port, int type, int index, int lang, BYTE* out, int cb) {
    BYTE b[sizeof(DescReq) + 4096];
    if (cb > 4096) cb = 4096;
    memset(b, 0, sizeof(DescReq) + cb);
    DescReq* r = (DescReq*)b;
    r->index = port;
    r->bmRequest = 0x80; r->bRequest = 6;
    r->wValue = (USHORT)((type << 8) | index);
    r->wIndex = (USHORT)lang;
    r->wLength = (USHORT)cb;
    DWORD n = 0;
    if (!DeviceIoControl(hub, IOCTL_HUB_GET_DESC, b, sizeof(DescReq) + cb, b, sizeof(DescReq) + cb, &n, NULL)) return -1;
    if (n <= sizeof(DescReq)) return -1;
    n -= sizeof(DescReq);
    memcpy(out, b + sizeof(DescReq), n);
    return (int)n;
}

static void getString(HANDLE hub, int port, int index, wchar_t* out, int cch) {
    BYTE b[256];
    out[0] = 0;
    if (!index) return;
    int lang = 0x409, n = getDesc(hub, port, 3, 0, 0, b, 255);
    if (n >= 4) lang = b[2] | b[3] << 8;
    n = getDesc(hub, port, 3, index, lang, b, 255);
    if (n < 4 || b[1] != 3) return;
    int c = min((min(n, (int)b[0]) - 2) / 2, cch - 1);
    memcpy(out, b + 2, c * 2);
    out[c] = 0;
    trimStr(out);
}

// ---------- what the device says it can do ----------
typedef struct {
    BOOL ss, ssp;
    double laneGbps;                           // the fastest lane speed listed (SuperSpeedPlus)
    int altModes;                              // from the USB-C Billboard capability
    struct { int svid, state; } alt[8];
} Caps;

static double sublinkGbps(ULONG v) {           // mantissa · 1000^exponent bit/s
    double m = v >> 16;
    int e = (v >> 4) & 3;
    return m * pow(1000, e) / 1e9;
}

static void readBos(HANDLE hub, int port, Caps* c) {
    BYTE b[1024];
    int n = getDesc(hub, port, 15, 0, 0, b, 5);
    if (n < 5 || b[1] != 15) return;
    int total = min(b[2] | b[3] << 8, 1024);
    n = getDesc(hub, port, 15, 0, 0, b, total);
    for (int o = 5; o + 3 <= n && b[o] >= 3; o += b[o]) {
        const BYTE* d = b + o;
        int len = d[0];
        if (o + len > n) break;
        if (d[1] != 16) continue;
        if (d[2] == 3 && len >= 6 && (d[4] & 8)) c->ss = TRUE;
        if (d[2] == 10 && len >= 16) {
            c->ssp = TRUE;
            int cnt = (d[4] & 31) + 1;
            for (int i = 0; i < cnt && 12 + i * 4 + 4 <= len; i++) {
                double g = sublinkGbps(*(const UNALIGNED ULONG*)(d + 12 + i * 4));
                if (g > c->laneGbps) c->laneGbps = g;
            }
        }
        if (d[2] == 13 && len >= 44) {
            int m = min((int)d[4], 8);
            for (int i = 0; i < m && 44 + i * 4 + 4 <= len; i++) {
                c->alt[i].state = (d[8 + i / 4] >> (i % 4 * 2)) & 3;
                c->alt[i].svid = d[44 + i * 4] | d[45 + i * 4] << 8;
                c->altModes = i + 1;
            }
        }
    }
}

// ---------- hubs ----------
#define MAX_HUBS 64
typedef struct { wchar_t path[300]; DEVINST inst; int ports; } Hub;
typedef struct { Hub h[MAX_HUBS]; int n; } Hubs;

static void findHubs(Hubs* hs) {
    hs->n = 0;
    HDEVINFO di = SetupDiGetClassDevsW(&GUID_USB_HUB, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA id = { sizeof id };
    for (DWORD i = 0; hs->n < MAX_HUBS && SetupDiEnumDeviceInterfaces(di, NULL, &GUID_USB_HUB, i, &id); i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE b[1024]; } u;
        SP_DEVINFO_DATA dd = { sizeof dd };
        u.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(di, &id, &u.d, sizeof u, NULL, &dd)) continue;
        Hub* h = &hs->h[hs->n];
        copyStr(h->path, u.d.DevicePath, 300);
        h->inst = dd.DevInst;
        HANDLE f = openHub(h->path);
        if (f == INVALID_HANDLE_VALUE) continue;
        BYTE info[256] = { 0 };
        DWORD n = 0;
        h->ports = DeviceIoControl(f, IOCTL_HUB_NODE_INFO, info, sizeof info, info, sizeof info, &n, NULL) ? info[6] : 0;
        CloseHandle(f);
        if (h->ports) hs->n++;
    }
    SetupDiDestroyDeviceInfoList(di);
}

static DEVINST childAt(DEVINST hub, int port) {
    DEVINST c = 0;
    if (CM_Get_Child(&c, hub, 0) != CR_SUCCESS) return 0;
    do {
        if (devU32(c, &PK_Address, 0) == (DWORD)port) return c;
    } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
    return 0;
}

static BOOL connInfo(HANDLE hub, int port, ConnEx* c) {
    DWORD n = 0;
    memset(c, 0, sizeof *c);
    c->index = port;
    return DeviceIoControl(hub, IOCTL_HUB_CONN_EX, c, sizeof *c, c, sizeof *c, &n, NULL);
}
static BOOL connV2(HANDLE hub, int port, ConnV2* v) {
    DWORD n = 0;
    v->index = port; v->length = sizeof *v; v->protocols = 7; v->flags = 0;
    return DeviceIoControl(hub, IOCTL_HUB_CONN_V2, v, sizeof *v, v, sizeof *v, &n, NULL);
}
static BOOL connSsp(HANDLE hub, int port, ConnSsp* s) {
    DWORD n = 0;
    memset(s, 0, sizeof *s);
    s->index = port; s->length = sizeof *s;
    return DeviceIoControl(hub, IOCTL_HUB_CONN_SSP, s, sizeof *s, s, sizeof *s, &n, NULL) && s->rx;
}
static BOOL portProps(HANDLE hub, int port, PortProps* p) {
    DWORD n = 0;
    memset(p, 0, sizeof *p);
    p->index = port;
    return DeviceIoControl(hub, IOCTL_HUB_PORT_PROPS, p, sizeof *p, p, sizeof *p, &n, NULL);
}

// Lane counts are zero-based (a one-lane link reads 0); USB 3.2 has at most two.
// The link speed of what's on a port, in Gbps (one direction, all lanes). lanes may be NULL.
static double linkSpeed(HANDLE hub, int port, const ConnEx* c, int* lanes, double* lane) {
    ConnV2 v;
    ConnSsp s;
    int ln = 1;
    double g = c->speed == 0 ? 0.0015 : c->speed == 1 ? 0.012 : c->speed == 2 ? 0.48 : 5, per = g;
    if (connV2(hub, port, &v)) {
        if (v.flags & 1) per = g = 5;
        if (v.flags & 4) {
            per = g = 10;
            if (connSsp(hub, port, &s)) {
                double x = sublinkGbps(s.rx);
                if (x >= 1) { ln = s.rxLanes ? 2 : 1; per = x; g = x * ln; }
            }
        }
    }
    if (lanes) *lanes = ln;
    if (lane) *lane = per;
    return g;
}

static const wchar_t* usbTypeName(double g, int lanes, double lane, int bcd) {
    if (g < 0.002) return bcd >= 0x200 ? L"USB 2.0 Low Speed" : L"USB 1.1 Low Speed";
    if (g < 0.02) return bcd >= 0x200 ? L"USB 2.0 Full Speed" : L"USB 1.1 Full Speed";
    if (g < 1) return L"USB 2.0 High Speed";
    if (lanes >= 2) return lane >= 9 ? L"USB 3.2 Gen 2x2" : L"USB 3.2 Gen 1x2";
    return lane >= 9 ? L"USB 3.2 Gen 2" : L"USB 3.2 Gen 1";
}

static const wchar_t* connStatusText(ULONG st) {
    switch (st) {
    case 2: return L"Windows can't identify this device: it doesn't answer properly. A damaged cable or connector, or a faulty device, does this.";
    case 3: return L"The device failed after it was plugged in. Try another cable, then another port.";
    case 4: return L"The device drew too much power and the port was switched off. Unplug it: the cable or the device may have a short circuit.";
    case 5: return L"This port can't give the device enough power. Plug it into the PC directly or use a hub with its own power supply.";
    case 6: return L"There isn't enough USB bandwidth left for this device. Move it to a port on another controller.";
    case 7: return L"There are too many hubs in a row between this device and the PC.";
    case 8: return L"The device is on a hub that is too old for it.";
    }
    return NULL;
}

static int glyphFor(int devClass, DEVINST d, BOOL hub) {
    if (hub) return 0xE88E;                // USB
    wchar_t cls[64];
    DEVINST q[24];
    int n = 0;
    if (d) q[n++] = d;
    for (int i = 0; i < n; i++) {                           // the device and the functions below it
        if (devStr(q[i], &PK_Class, cls, 64)) {
            if (!_wcsicmp(cls, L"WPD") || !_wcsicmp(cls, L"Apple iPhone")) return 0xE8EA;
            if (!_wcsicmp(cls, L"DiskDrive")) return 0xEDA2;
            if (!_wcsicmp(cls, L"Bluetooth")) return 0xE702;
            if (!_wcsicmp(cls, L"Net")) return 0xE839;
            if (!_wcsicmp(cls, L"Camera") || !_wcsicmp(cls, L"Image")) return 0xE722;
            if (!_wcsicmp(cls, L"MEDIA")) return 0xE7F5;
            if (!_wcsicmp(cls, L"Mouse")) return 0xE962;
            if (!_wcsicmp(cls, L"Keyboard")) return 0xE92E;
            if (!_wcsicmp(cls, L"Printer")) return 0xE749;
            if (!_wcsicmp(cls, L"SmartCardReader")) return 0xE8D7;
        }
        DEVINST c;
        if (CM_Get_Child(&c, q[i], 0) == CR_SUCCESS)
            do { if (n < 24) q[n++] = c; } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
    }
    (void)devClass;
    return 0xE88E;
}

static BOOL genericName(const wchar_t* s) {
    static const wchar_t* const g[] = { L"USB Composite Device", L"USB Device", L"Composite Device", L"USB Input Device", L"USB Mass Storage Device", L"Generic USB Hub", L"Generic SuperSpeed USB Hub" };
    for (int i = 0; i < (int)(sizeof g / sizeof *g); i++) if (!_wcsicmp(s, g[i])) return TRUE;
    return FALSE;
}

static BOOL behindThunderbolt(DEVINST d);       // tbt.c

// The network function of a USB device: the device itself, or one of its interfaces.
static DEVINST netNode(DEVINST d) {
    wchar_t cls[64];
    if (!d) return 0;
    if (devStr(d, &PK_Class, cls, 64) && !_wcsicmp(cls, L"Net")) return d;
    DEVINST c;
    if (CM_Get_Child(&c, d, 0) == CR_SUCCESS)
        do { if (devStr(c, &PK_Class, cls, 64) && !_wcsicmp(cls, L"Net")) return c; } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
    return 0;
}

static void scanUsb(Scan* out) {
    static Hubs hs;                             // scans run one at a time
    findHubs(&hs);
    for (int hi = 0; hi < hs.n; hi++) {
        Hub* H = &hs.h[hi];
        HANDLE hub = openHub(H->path);
        if (hub == INVALID_HANDLE_VALUE) continue;

        // where this hub hangs: the controller's name, or the hub's own
        wchar_t hid[300], where[128] = L"";
        devId(H->inst, hid, 300);
        BOOL root = StrStrIW(hid, L"ROOT_HUB") != NULL;
        if (root) {
            DEVINST pc;
            wchar_t nm[128] = L"";
            if (CM_Get_Parent(&pc, H->inst, 0) == CR_SUCCESS) devName(pc, nm, 128);
            wchar_t* cut = StrStrIW(nm, L" eXtensible");
            if (cut) *cut = 0;
            for (wchar_t* r; (r = wcsstr(nm, L"(R)")); ) memmove(r, r + 3, (wcslen(r + 3) + 1) * sizeof(wchar_t));
            size_t nl = wcslen(nm);                 // "Intel USB 3.20" is USB 3.2
            if (nl > 3 && nm[nl - 1] == '0' && nm[nl - 3] == '.') nm[nl - 1] = 0;
            _snwprintf(where, 127, L"%ls", nm);
        } else {
            wchar_t nm[128] = L"";
            if (!devStr(H->inst, &PK_BusDesc, nm, 128)) devName(H->inst, nm, 128);
            _snwprintf(where, 127, L"%ls", nm);
        }
        BOOL tb = behindThunderbolt(H->inst);

        int hubVid[64], hubFast[64], nh = 0;       // the hubs on this hub, to pair the two halves of USB 3 ones
        for (int port = 1; port <= H->ports && nh < 64; port++) {
            ConnEx c;
            ConnV2 v = { 0 };
            if (connInfo(hub, port, &c) && c.status == 1 && c.isHub && connV2(hub, port, &v) && (v.flags & 2)) {
                hubVid[nh] = c.desc[8] | c.desc[9] << 8;
                hubFast[nh++] = v.flags & 1;
            }
        }

        for (int port = 1; port <= H->ports; port++) {
            ConnEx c;
            if (!connInfo(hub, port, &c) || c.status == 0) continue;
            PortProps pp;
            BOOL havePP = portProps(hub, port, &pp);
            ConnV2 v = { 0 };
            BOOL haveV2 = connV2(hub, port, &v);
            DEVINST dev = childAt(H->inst, port);
            // A real failure always leaves an "Unknown USB Device" behind. Without one it is a controller's
            // spare or debug port, which reports a failure all the time.
            if ((c.status == 2 || c.status == 3) && !dev) continue;
            const BYTE* dd = c.desc;
            int bcd = dd[2] | dd[3] << 8, vid = dd[8] | dd[9] << 8, pid = dd[10] | dd[11] << 8;
            int lanes = 1;
            double lane = 0, g = linkSpeed(hub, port, &c, &lanes, &lane);
            BOOL answers = c.status == 1 && vid;

            // The other half of the connector: USB 2 and USB 3 are separate ports to Windows.
            BOOL compSS = FALSE, compUsed = FALSE, compKnown = havePP && pp.compPort;
            if (havePP && pp.compPort && pp.compHub[0]) {
                wchar_t cp[300];
                _snwprintf(cp, 299, L"\\\\?\\%ls", pp.compHub[0] == '\\' ? pp.compHub + 4 : pp.compHub);
                cp[299] = 0;
                HANDLE ch = openHub(cp);
                if (ch != INVALID_HANDLE_VALUE) {
                    ConnV2 cv;
                    ConnEx cc;
                    if (connV2(ch, pp.compPort, &cv)) compSS = (cv.protocols & 4) != 0;
                    if (connInfo(ch, pp.compPort, &cc)) compUsed = cc.status == 1 && cc.isHub;
                    CloseHandle(ch);
                }
            }
            // A USB 3 hub is a USB 2 hub and a USB 3 hub in one box: the row is the USB 3 half.
            if (c.isHub && g < 1 && !compUsed) {           // boards that don't say which ports belong together
                int slow = 0, fast = 0;
                for (int i = 0; i < nh; i++) if (hubVid[i] == vid) { if (hubFast[i]) fast++; else slow++; }
                compUsed = (v.flags & 2) && slow && fast >= slow;
            }
            if (c.isHub && g < 1 && compUsed) continue;

            Item* it = addItem(out, SEC_USB);
            if (!it) break;
            copyStr(it->hub, H->path, 300);
            it->port = port;
            it->isHub = c.isHub;
            // soldered to the board: a port nobody can reach. Some boards mark real USB-C ports that way too,
            // so USB-C ports and ports with a USB 3 half always count as reachable.
            it->builtIn = c.isHub || (havePP && !(pp.props & 9) && !compKnown);
            it->devinst = dev;
            it->testable = answers;
            it->gbps = g;
            _snwprintf(it->key, 299, L"%ls#%d", H->path, port);

            wchar_t maker[128] = L"", prod[128] = L"", serial[96] = L"", desc[128] = L"";
            if (answers) {
                getString(hub, port, dd[14], maker, 128);
                getString(hub, port, dd[15], prod, 128);
                getString(hub, port, dd[16], serial, 96);
            }
            if (dev) {
                if (!prod[0]) devStr(dev, &PK_BusDesc, prod, 128);
                devName(dev, desc, 128);
            }
            _snwprintf(it->ident, 119, L"%04X:%04X:%ls", vid, pid, serial);
            // the name: Windows' own when it says something, else the device's
            if (!answers) copyStr(it->name, L"Unknown USB device", 128);
            else if (prod[0]) copyStr(it->name, prod, 128);
            else if (desc[0] && !genericName(desc)) copyStr(it->name, desc, 128);
            else copyStr(it->name, c.isHub ? L"USB hub" : desc[0] ? desc : L"USB device", 128);
            if (c.isHub && !StrStrIW(it->name, L"hub")) copyStr(it->name, L"USB hub", 128);
            it->glyph = glyphFor(dd[4], dev, c.isHub);

            Caps caps = { 0 };
            if (answers && bcd >= 0x201) readBos(hub, port, &caps);
            if (haveV2 && (v.flags & 2)) caps.ss = TRUE;
            if (haveV2 && (v.flags & 8)) caps.ssp = TRUE;

            const wchar_t* type = usbTypeName(g, lanes, lane, bcd);
            BOOL typeC = havePP && (pp.props & 8);
            BOOL usb3Port = haveV2 && ((v.protocols & 4) || compSS);

            if (answers) {
                gbpsText(g, it->speed, 48);
                _snwprintf(it->sub, 255, L"%ls%ls · %ls%ls, port %d", type, typeC ? L" · USB-C" : L"", tb ? L"through Thunderbolt, " : L"", where, port);
            } else _snwprintf(it->sub, 255, L"Not working · %ls, port %d", where, port);

            // details
            if (answers) {
                if (lanes > 1) kv(it, L"Connected at", L"%ls: %ls (%d lanes of %.0f Gbps)", it->speed, type, lanes, lane);
                else kv(it, L"Connected at", L"%ls: %ls", it->speed, type);
                double can = caps.laneGbps > 0 ? caps.laneGbps : caps.ssp ? 10 : caps.ss ? 5 : 0;
                if (can > 0) {
                    wchar_t t[48];
                    gbpsText(can, t, 48);
                    kv(it, L"Device supports", L"%ls%ls", t, caps.ssp ? L" per lane" : L"");
                }
                kv(it, L"USB version", L"%d.%d%ls", bcd >> 8, (bcd >> 4) & 15, (bcd & 15) ? L"1" : L"");
            }
            kv(it, L"Port", L"%d on %ls%ls", port, where, typeC ? L" (USB-C)" : L"");
            if (usb3Port || compKnown) kv(it, L"Port supports", L"%ls", usb3Port ? L"USB 3 and USB 2" : L"USB 2 only");
            if (maker[0] && _wcsicmp(maker, L"Generic")) kv(it, L"Maker", L"%ls", maker);
            if (desc[0] && _wcsicmp(desc, it->name)) kv(it, L"Windows calls it", L"%ls", desc);
            if (vid) kv(it, L"Hardware ID", L"VID %04X, PID %04X", vid, pid);
            if (answers) {
                BYTE cfg[9];
                if (getDesc(hub, port, 2, 0, 0, cfg, 9) >= 9)
                    {
                    int ma = cfg[8] * (g >= 1 ? 8 : 2);
                    if (!ma) kv(it, L"Power", (cfg[7] & 0x40) ? L"Has its own supply" : L"Asks for none from the port");
                    else kv(it, L"Power", (cfg[7] & 0x40) ? L"Has its own supply, may draw %d mA" : L"From the port, up to %d mA", ma);
                }
            }

            // what's wrong
            const wchar_t* bad = connStatusText(c.status);
            ULONG pb = dev ? devProblem(dev) : 0;
            if (bad) finding(it, H_BAD, L"%ls", bad);
            else if (!vid || pb == 43) finding(it, H_BAD, L"%ls", connStatusText(2));
            else if (pb == 28) finding(it, H_NOTE, L"No driver is installed for this device. The cable is fine.");
            else if (pb == 22) finding(it, H_NOTE, L"This device is disabled in Device Manager.");
            else if (pb) finding(it, H_WARN, L"Windows reports problem code %lu for this device.", pb);
            if (answers) {
                if (caps.ss && g < 1) {
                    if (usb3Port)
                        finding(it, H_WARN, L"This device can do USB 3 but is running at USB 2 speed (%ls), on a port that has USB 3. "
                                L"The usual cause is a charging or USB 2 cable, or a damaged one. Try a USB 3 cable, and with USB-C turn the plug over.", it->speed);
                    else if (!compKnown)
                        finding(it, H_WARN, L"This device can do USB 3 but is running at USB 2 speed (%ls). Either the port is USB 2 only, or the cable is, or it's damaged. "
                                L"Try a USB 3 port and a USB 3 cable.", it->speed);
                    else
                        finding(it, H_NOTE, L"This device can do USB 3, but this port is USB 2 only. Move it to a USB 3 port.");
                } else if (caps.laneGbps >= 9 && lane < 9)
                    finding(it, H_NOTE, L"This device can do 10 Gbps and is running at 5 Gbps. The port may only do 5 Gbps; if it does 10, the cable is holding it back.");
                else if (g < 0.02 && g > 0.002 && bcd >= 0x200) {
                    BYTE q[10];                          // only High Speed devices running slower answer this one
                    if (getDesc(hub, port, 6, 0, 0, q, 10) >= 10 && q[1] == 6)
                        finding(it, H_WARN, L"This device can do 480 Mbps but is running at 12 Mbps. A damaged or very long cable, or an old USB 1 hub, does this.");
                }
                if (!c.isHub) {                          // Ethernet adapters; a phone sharing its connection stays a phone
                    const NetChip* nc = netChip(vid, pid, dd[12] | dd[13] << 8);
                    DEVINST nd = netNode(dev);
                    BOOL wired = FALSE;
                    double net = nd ? netGbps(nd, &wired) : 0;
                    if (nc || (wired && it->glyph == 0xE839 && vid != 0x05AC)) netRows(it, nc, net, g, nd && windowsDriver(nd));
                }
                for (int i = 0; i < caps.altModes; i++) {
                    const wchar_t* w = caps.alt[i].svid == 0xFF01 ? L"DisplayPort" : caps.alt[i].svid == 0x8087 ? L"Thunderbolt" : NULL;
                    static const wchar_t* const st[] = { L"failed", L"not tried", L"not successful", L"working" };
                    if (w) kv(it, L"USB-C mode", L"%ls: %ls", w, st[caps.alt[i].state]);
                    if (w && (caps.alt[i].state == 0 || caps.alt[i].state == 2))
                        finding(it, H_WARN, L"%ls over this USB-C connection didn't start. The cable, or this port, doesn't support it.", w);
                }
            }
        }
        CloseHandle(hub);
    }
}
