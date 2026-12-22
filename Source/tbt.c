// Thunderbolt and USB4: the PC's controllers and what's plugged into them.
//  - Intel's own driver: the chips show up as PCI bridges; their IDs give the generation.
//  - Windows 11's USB4 driver: routers show up as USB4\ devices.
// Windows offers no documented way to read the live Thunderbolt link rate, so the rate given is the
// most the two ends can do together, and is labelled "up to".

typedef struct { int id, gen; char kind; const wchar_t* chip; } TbChip;   // kind: h controller, b bridge, u its USB controller
static const TbChip g_tb[] = {
    // Thunderbolt 1 and 2
    { 0x1513, 1, 'b', L"Light Ridge" }, { 0x151a, 1, 'b', L"Eagle Ridge" }, { 0x151b, 1, 'b', L"Light Peak" },
    { 0x1547, 1, 'b', L"Cactus Ridge" }, { 0x1548, 1, 'b', L"Cactus Ridge" }, { 0x1549, 1, 'b', L"Port Ridge" },
    { 0x1566, 1, 'h', L"Redwood Ridge" }, { 0x1567, 1, 'b', L"Redwood Ridge" }, { 0x1568, 1, 'h', L"Redwood Ridge" }, { 0x1569, 1, 'b', L"Redwood Ridge" },
    { 0x156a, 2, 'h', L"Falcon Ridge" }, { 0x156b, 2, 'b', L"Falcon Ridge" }, { 0x156c, 2, 'h', L"Falcon Ridge" }, { 0x156d, 2, 'b', L"Falcon Ridge" },
    { 0x157d, 2, 'h', L"Win Ridge" }, { 0x157e, 2, 'b', L"Win Ridge" },
    // Thunderbolt 3
    { 0x1575, 3, 'h', L"Alpine Ridge" }, { 0x1576, 3, 'b', L"Alpine Ridge" }, { 0x1577, 3, 'h', L"Alpine Ridge" }, { 0x1578, 3, 'b', L"Alpine Ridge" },
    { 0x15bf, 3, 'h', L"Alpine Ridge" }, { 0x15c0, 3, 'b', L"Alpine Ridge" }, { 0x15d2, 3, 'h', L"Alpine Ridge" }, { 0x15d3, 3, 'b', L"Alpine Ridge" },
    { 0x15d9, 3, 'h', L"Alpine Ridge" }, { 0x15da, 3, 'b', L"Alpine Ridge" },
    { 0x15e7, 3, 'b', L"Titan Ridge" }, { 0x15e8, 3, 'h', L"Titan Ridge" }, { 0x15ea, 3, 'b', L"Titan Ridge" }, { 0x15eb, 3, 'h', L"Titan Ridge" }, { 0x15ef, 3, 'b', L"Titan Ridge" },
    { 0x8a0d, 3, 'h', L"10th Gen Core" }, { 0x8a17, 3, 'h', L"10th Gen Core" },
    // Thunderbolt 4
    { 0x0b26, 4, 'b', L"Goshen Ridge" }, { 0x1133, 4, 'b', L"Maple Ridge" }, { 0x1134, 4, 'h', L"Maple Ridge" }, { 0x1136, 4, 'b', L"Maple Ridge" }, { 0x1137, 4, 'h', L"Maple Ridge" },
    { 0x9a1b, 4, 'h', L"11th Gen Core" }, { 0x9a1d, 4, 'h', L"11th Gen Core" }, { 0x9a1f, 4, 'h', L"11th Gen Core" }, { 0x9a21, 4, 'h', L"11th Gen Core" },
    { 0x463e, 4, 'h', L"12th to 14th Gen Core" }, { 0x466d, 4, 'h', L"12th to 14th Gen Core" }, { 0xa73e, 4, 'h', L"13th Gen Core" }, { 0xa76d, 4, 'h', L"13th Gen Core" },
    { 0x7eb2, 4, 'h', L"Core Ultra" }, { 0x7ec2, 4, 'h', L"Core Ultra" }, { 0x7ec3, 4, 'h', L"Core Ultra" }, { 0xa833, 4, 'h', L"Core Ultra 200V" }, { 0xa834, 4, 'h', L"Core Ultra 200V" },
    { 0xe333, 4, 'h', L"Core Ultra Series 3" }, { 0xe334, 4, 'h', L"Core Ultra Series 3" }, { 0xe433, 4, 'h', L"Core Ultra Series 3" }, { 0xe434, 4, 'h', L"Core Ultra Series 3" }, { 0x4d33, 4, 'h', L"Core Series 3" },
    { 0x5783, 4, 'b', L"Barlow Ridge 40G" }, { 0x5784, 4, 'h', L"Barlow Ridge 40G" }, { 0x57a4, 4, 'b', L"Barlow Ridge 40G" },
    // Thunderbolt 5
    { 0x5780, 5, 'b', L"Barlow Ridge 80G" }, { 0x5781, 5, 'h', L"Barlow Ridge 80G" }, { 0x5786, 5, 'b', L"Barlow Ridge 80G" },
};
static const double g_tbGbps[] = { 0, 10, 20, 40, 40, 80 };

static const TbChip* tbChip(DEVINST d) {
    wchar_t id[300];
    devId(d, id, 300);
    if (_wcsnicmp(id, L"PCI\\VEN_8086", 12)) return NULL;
    int dev = hexAfter(id, L"DEV_");
    for (int i = 0; i < (int)(sizeof g_tb / sizeof *g_tb); i++) if (g_tb[i].id == dev) return &g_tb[i];
    return NULL;
}
static BOOL isUsb4Controller(DEVINST d) {          // any maker: PCI class 0C0340
    wchar_t id[300];
    devId(d, id, 300);
    return !_wcsnicmp(id, L"PCI\\", 4) && devListHas(d, &PK_CompatIds, L"CC_0C0340");
}
static BOOL behindThunderbolt(DEVINST d) {
    DEVINST p;
    while (CM_Get_Parent(&p, d, 0) == CR_SUCCESS) {
        const TbChip* c = tbChip(p);
        if (c && c->kind == 'b') return TRUE;
        d = p;
    }
    return FALSE;
}

// What a function behind Thunderbolt runs at right now: its PCI Express link, and the network link of an
// Ethernet adapter. Both are live; the PCIe link is the one inside the box, between its chips.
static const DEVPROPKEY PK_LinkSpeed = { { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 9 };
static const DEVPROPKEY PK_LinkWidth = { { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 10 };
static double pcieGbps(int gen, int width) {        // after line coding
    static const double g[] = { 0, 2, 4, 7.877, 15.754, 31.508, 60.5 };
    return gen > 0 && gen < 7 ? g[gen] * width : 0;
}
static double netGbps(DEVINST d) {                  // 0 = not a network adapter; -1 = no cable or switched off
    wchar_t guid[64] = L"";
    HKEY k;
    DWORD cb = sizeof guid;
    if (CM_Open_DevNode_Key(d, KEY_READ, 0, RegDisposition_OpenExisting, &k, CM_REGISTRY_SOFTWARE) != CR_SUCCESS) return 0;
    LONG r = RegGetValueW(k, NULL, L"NetCfgInstanceId", RRF_RT_REG_SZ, NULL, guid, &cb);
    RegCloseKey(k);
    GUID g;
    MIB_IF_ROW2 row = { 0 };
    if (r != ERROR_SUCCESS || FAILED(CLSIDFromString(guid, &g)) || ConvertInterfaceGuidToLuid(&g, &row.InterfaceLuid) != NO_ERROR || GetIfEntry2(&row) != NO_ERROR) return 0;
    return row.MediaConnectState == MediaConnectStateConnected && row.ReceiveLinkSpeed != ~0ull ? row.ReceiveLinkSpeed / 1e9 : -1;
}
static void liveLinks(DEVINST d, const wchar_t* name, Item* it) {
    wchar_t t[48];
    int gen = devU32(d, &PK_LinkSpeed, 0), width = devU32(d, &PK_LinkWidth, 0);
    double p = pcieGbps(gen, width), n = netGbps(d);
    if (n > 0) {
        gbpsText(n, t, 48);
        kv(it, L"Network link", L"%ls", t);
        if (!it->speed[0]) _snwprintf(it->speed, 47, L"network at %ls", t);
    } else if (n < 0) kv(it, L"Network link", L"Not connected");
    if (p > 0) { gbpsText(p, t, 48); kv(it, L"PCIe link", L"%ls: PCIe %d.0 x%d (%ls)", t, gen, width, name); }
}

// The functions behind a peripheral's bridges ("Samsung SSD, Realtek Ethernet"), bridges left out.
static void tbContents(DEVINST d, Item* it, wchar_t* out, int cch, int depth) {
    DEVINST c;
    if (depth > 8 || CM_Get_Child(&c, d, 0) != CR_SUCCESS) return;
    do {
        wchar_t cls[64] = L"", nm[128] = L"", id[300];
        devId(c, id, 300);
        devStr(c, &PK_Class, cls, 64);
        BOOL pci = !_wcsnicmp(id, L"PCI\\", 4);
        BOOL bridge = pci && devListHas(c, &PK_CompatIds, L"CC_0604");
        if (pci && !bridge) {
            devName(c, nm, 128);
            size_t n = wcslen(out);
            if (nm[0] && !wcsstr(out, nm)) _snwprintf(out + n, cch - 1 - n, L"%ls%ls", n ? L", " : L"", nm);
            out[cch - 1] = 0;
            liveLinks(c, nm, it);
        }
        if (bridge && !(depth && tbChip(c))) tbContents(c, it, out, cch, depth + 1);   // a chip below a downstream port is the next device
    } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
}

static BOOL hasHostBelow(DEVINST d, int depth) {
    DEVINST c;
    if (depth > 2 || CM_Get_Child(&c, d, 0) != CR_SUCCESS) return FALSE;
    do {
        const TbChip* t = tbChip(c);
        if (t && t->kind == 'h') return TRUE;
        if (t && hasHostBelow(c, depth + 1)) return TRUE;
    } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
    return FALSE;
}

typedef struct { int hosts, devices, gen; } TbSum;

static void tbDevice(Scan* out, DEVINST d, const TbChip* t, int hostGen, TbSum* sum) {
    Item* it = addItem(out, SEC_TB);
    if (!it) return;
    int gen = hostGen ? min(hostGen, t->gen) : t->gen;
    it->glyph = 0xE945;
    it->devinst = d;
    devId(d, it->key, 300);
    copyStr(it->ident, it->key, 120);
    static Item links;                          // the live links found below it, listed after the summary
    memset(&links, 0, sizeof links);
    wchar_t cont[200] = L"";
    tbContents(d, &links, cont, 200, 0);
    copyStr(it->name, cont[0] ? cont : L"Thunderbolt device", 128);
    it->gbps = g_tbGbps[gen];
    _snwprintf(it->speed, 47, L"up to %.0f Gbps", it->gbps);
    _snwprintf(it->sub, 255, L"Thunderbolt %d device · %ls chip", t->gen, t->chip);
    kv(it, L"Connected at", L"Up to %.0f Gbps over the cable. Windows doesn't show its live rate.", it->gbps);
    for (int i = 0; i < links.nkv; i++) kv(it, links.kv[i].k, L"%ls", links.kv[i].v);
    if (links.speed[0]) {
        size_t n = wcslen(it->sub);
        _snwprintf(it->sub + n, 255 - n, L" · %ls", links.speed);
    }
    kv(it, L"Device", L"Thunderbolt %d (%ls)", t->gen, t->chip);
    if (hostGen) kv(it, L"PC's port", L"Thunderbolt %d", hostGen);
    if (cont[0]) kv(it, L"Contains", L"%ls", cont);
    ULONG pb = devProblem(d);
    if (pb) finding(it, H_BAD, L"Windows reports problem code %lu for this device. Try another Thunderbolt cable.", pb);
    if (hostGen && t->gen > hostGen && g_tbGbps[t->gen] > g_tbGbps[hostGen])
        finding(it, H_NOTE, L"The device supports Thunderbolt %d; this PC's port limits it to Thunderbolt %d.", t->gen, hostGen);
    if (sum) sum->devices++;
}

// Bridges alternate: a chip's upstream port, then its downstream ports, then the next chip.
static void tbWalk(Scan* out, DEVINST d, int upstream, int hostGen, int depth, TbSum* sum) {
    DEVINST c;
    if (depth > 24 || CM_Get_Child(&c, d, 0) != CR_SUCCESS) return;
    do {
        wchar_t id[300];
        devId(c, id, 300);
        if (_wcsnicmp(id, L"PCI\\", 4) && _wcsnicmp(id, L"ACPI", 4) && _wcsnicmp(id, L"ROOT\\ACPI", 9)) continue;
        const TbChip* t = tbChip(c);
        int up = 0, hg = hostGen;
        if (t && t->kind == 'b' && !upstream) {         // a chip starts here
            up = 1;
            if (hasHostBelow(c, 0)) hg = t->gen;        // the PC's own add-in or motherboard chip
            else tbDevice(out, c, t, hostGen, sum);
        }
        tbWalk(out, c, up, hg, depth + 1, sum);
    } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
}

static void scanTb(Scan* out) {
    TbSum sum = { 0 };
    // the PC's controllers
    HDEVINFO di = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    int hostGen = 0;
    if (di != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA dd = { sizeof dd };
        for (DWORD i = 0; SetupDiEnumDeviceInfo(di, i, &dd); i++) {
            const TbChip* t = tbChip(dd.DevInst);
            if (!(t && t->kind == 'h') && !isUsb4Controller(dd.DevInst)) continue;
            Item* it = addItem(out, SEC_TB);
            if (!it) break;
            wchar_t nm[128];
            devName(dd.DevInst, nm, 128);
            it->glyph = 0xE950;
            it->builtIn = TRUE;
            it->devinst = dd.DevInst;
            devId(dd.DevInst, it->key, 300);
            copyStr(it->ident, it->key, 120);
            sum.hosts++;
            if (t) {
                hostGen = max(hostGen, t->gen);
                out->tbGen = hostGen;
                it->gbps = g_tbGbps[t->gen];
                _snwprintf(it->name, 127, L"Thunderbolt %d controller", t->gen);
                _snwprintf(it->speed, 47, L"up to %.0f Gbps", it->gbps);
                kv(it, L"Standard", t->gen == 5 ? L"Thunderbolt 5 / USB4 v2, 80 Gbps (120 Gbps one way for displays)" :
                                    t->gen == 4 ? L"Thunderbolt 4 / USB4, 40 Gbps" : L"Thunderbolt %d, %.0f Gbps", t->gen, it->gbps);
                kv(it, L"Chip", L"Intel, %ls", t->chip);
            } else {
                copyStr(it->name, L"USB4 controller", 128);
                out->usb4 = TRUE;
                kv(it, L"Standard", L"USB4 (20, 40 or 80 Gbps: Windows doesn't say which)");
            }
            kv(it, L"Windows calls it", L"%ls", nm);
            ULONG pb = devProblem(dd.DevInst);
            if (pb) finding(it, H_BAD, L"The controller isn't working: Windows reports problem code %lu. Reinstall the motherboard's Thunderbolt driver.", pb);
        }
        SetupDiDestroyDeviceInfoList(di);
    }
    int hostRows = out->n;

    // peripherals under Intel's driver
    DEVINST rootInst;
    if (CM_Locate_DevNodeW(&rootInst, NULL, 0) == CR_SUCCESS) tbWalk(out, rootInst, 0, hostGen, 0, &sum);

    // peripherals under Windows 11's own USB4 driver
    di = SetupDiGetClassDevsW(NULL, L"USB4", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (di != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA dd = { sizeof dd };
        for (DWORD i = 0; SetupDiEnumDeviceInfo(di, i, &dd); i++) {
            BOOL tb3 = devListHas(dd.DevInst, &PK_HwIds, L"TBT3_DEVICE_ROUTER") || devListHas(dd.DevInst, &PK_CompatIds, L"TBT3_DEVICE_ROUTER");
            BOOL usb4 = devListHas(dd.DevInst, &PK_HwIds, L"USB4\\DEVICE_ROUTER") || devListHas(dd.DevInst, &PK_CompatIds, L"USB4\\DEVICE_ROUTER");
            if (!tb3 && !usb4) continue;                 // the PC's own router, power helpers
            // the same box may already be listed through its PCI bridge: this entry says more, so it replaces it
            for (int k = hostRows; k < out->n; k++)
                if (out->it[k].sect == SEC_TB && out->it[k].glyph == 0xE945 && !StrStrIW(out->it[k].key, L"USB4\\")) {
                    memmove(&out->it[k], &out->it[k + 1], (out->n - k - 1) * sizeof(Item));
                    out->n--; k--;
                }
            Item* it = addItem(out, SEC_TB);
            if (!it) break;
            wchar_t nm[128];
            devName(dd.DevInst, nm, 128);
            it->glyph = 0xE945;
            it->devinst = dd.DevInst;
            devId(dd.DevInst, it->key, 300);
            copyStr(it->ident, it->key, 120);
            // "USB4 Router (1.0), Maker - Model"
            wchar_t* cm = wcschr(nm, L',');
            copyStr(it->name, cm && cm[1] ? cm + 2 : nm, 128);
            wcscpy(it->speed, tb3 ? L"up to 40 Gbps" : hostGen == 5 ? L"up to 80 Gbps" : L"up to 40 Gbps");
            wcscpy(it->sub, tb3 ? L"Thunderbolt 3 device" : L"USB4 or Thunderbolt 4/5 device");
            kv(it, L"Connected at", L"%lc%ls. Windows doesn't show the live rate.", L'U', it->speed + 1);
            kv(it, L"Windows calls it", L"%ls", nm);
            ULONG pb = devProblem(dd.DevInst);
            if (pb) finding(it, H_BAD, L"Windows reports problem code %lu for this device. Try another Thunderbolt or USB4 cable.", pb);
            sum.devices++;
        }
        SetupDiDestroyDeviceInfoList(di);
    }
    for (int i = 0; i < hostRows; i++)
        if (out->it[i].sect == SEC_TB)
            _snwprintf(out->it[i].sub, 255, sum.devices ? L"In this PC · %d %ls connected" : L"In this PC · nothing connected", sum.devices, sum.devices == 1 ? L"device" : L"devices");
}
