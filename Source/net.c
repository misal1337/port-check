// Network adapters: the live network link, and which chip is inside a USB Ethernet adapter.

// The chips, by USB ID. The IDs are the ones the Linux drivers for these chips list; gbps is the most the network side does.
typedef struct { WORD vid, pid; double gbps; const wchar_t* chip; const wchar_t* wifi; } NetChip;   // wifi: its generation, for Wi-Fi ones
static const NetChip g_netChip[] = {
    { 0x0bda, 0x8152, .1, L"Realtek RTL8152" }, { 0x0bda, 0x8153, 1, L"Realtek RTL8153" }, { 0x0bda, 0x8156, 2.5, L"Realtek RTL8156" },
    { 0x0bda, 0x8157, 5, L"Realtek RTL8157" }, { 0x0bda, 0x815a, 10, L"Realtek RTL8159" },
    { 0x0b95, 0x1790, 1, L"ASIX AX88179" }, { 0x0b95, 0x178a, 1, L"ASIX AX88178A" },
    { 0x0b95, 0x7720, .1, L"ASIX AX88772" }, { 0x0b95, 0x772a, .1, L"ASIX AX88772A" }, { 0x0b95, 0x772b, .1, L"ASIX AX88772B" },
    { 0x0b95, 0x7e2b, .1, L"ASIX AX88772B" }, { 0x0b95, 0x1780, 1, L"ASIX AX88178" },
    { 0x0b95, 0x2790, 5, L"Aquantia AQC111U" }, { 0x0b95, 0x2791, 2.5, L"Aquantia AQC112U" }, { 0x2eca, 0xc101, 5, L"Aquantia AQC111U" },
    { 0x0424, 0x7800, 1, L"Microchip LAN7800" }, { 0x0424, 0x7850, 1, L"Microchip LAN7850" },
    { 0x0424, 0x9500, .1, L"Microchip LAN9500" }, { 0x0424, 0x9505, .1, L"Microchip LAN9505" }, { 0x0424, 0xec00, .1, L"Microchip LAN9512/9514" },
    { 0x0424, 0x9530, .1, L"Microchip LAN9530" }, { 0x0424, 0x9730, .1, L"Microchip LAN9730" },
    // Wi-Fi
    { 0x0e8d, 0x6639, 0, L"MediaTek MT7927", L"Wi-Fi 7" }, { 0x0e8d, 0x7925, 0, L"MediaTek MT7925", L"Wi-Fi 7" }, { 0x0e8d, 0x7902, 0, L"MediaTek MT7902", L"Wi-Fi 6E" },
    { 0x0e8d, 0x7961, 0, L"MediaTek MT7921", L"Wi-Fi 6" }, { 0x0e8d, 0x7663, 0, L"MediaTek MT7663", L"Wi-Fi 5" }, { 0x0e8d, 0x7612, 0, L"MediaTek MT7612", L"Wi-Fi 5" },
    { 0x0e8d, 0x7632, 0, L"MediaTek MT7632", L"Wi-Fi 5" }, { 0x0e8d, 0x7610, 0, L"MediaTek MT7610", L"Wi-Fi 5" }, { 0x148f, 0x7610, 0, L"MediaTek MT7610", L"Wi-Fi 5" },
    { 0x148f, 0x7601, 0, L"MediaTek MT7601", L"Wi-Fi 4" },
    { 0x0a5c, 0xbd27, 0, L"Broadcom BCM43569", L"Wi-Fi 5" }, { 0x0a5c, 0xbd1f, 0, L"Broadcom BCM43242", L"Wi-Fi 4" }, { 0x0a5c, 0xbd17, 0, L"Broadcom BCM43236", L"Wi-Fi 4" },
    { 0x0a5c, 0xbd1e, 0, L"Broadcom BCM43143", L"Wi-Fi 4" }, { 0x13b1, 0x0039, 0, L"Broadcom BCM43235", L"Wi-Fi 4" },
    { 0x1286, 0x2052, 0, L"Marvell 88W8997", L"Wi-Fi 5" }, { 0x1286, 0x204e, 0, L"Marvell 88W8997", L"Wi-Fi 5" }, { 0x1286, 0x2043, 0, L"Marvell 88W8797", L"Wi-Fi 4" },
    { 0x1286, 0x2044, 0, L"Marvell 88W8797", L"Wi-Fi 4" }, { 0x1286, 0x2041, 0, L"Marvell 88W8766", L"Wi-Fi 4" }, { 0x1286, 0x2042, 0, L"Marvell 88W8766", L"Wi-Fi 4" },
    { 0x1286, 0x2049, 0, L"Marvell 88W8801", L"Wi-Fi 4" }, { 0x1286, 0x204a, 0, L"Marvell 88W8801", L"Wi-Fi 4" },
    { 0x0bda, 0x8812, 0, L"Realtek RTL8812AU", L"Wi-Fi 5" }, { 0x0bda, 0xb812, 0, L"Realtek RTL8812BU", L"Wi-Fi 5" }, { 0x0bda, 0xc811, 0, L"Realtek RTL8821CU", L"Wi-Fi 5" },
    // sold under other names, with one of the chips above
    { 0x1c04, 0x0015, 5, L"Aquantia AQC111U" }, { 0x20f4, 0xe05a, 5, L"Aquantia AQC111U" }, { 0x04b4, 0x3610, 1, L"Cypress GX3" },
    { 0x2001, 0x4a00, 1, L"ASIX AX88179" }, { 0x0df6, 0x0072, 1, L"ASIX AX88179" }, { 0x04e8, 0xa100, 1, L"ASIX AX88179" },
    { 0x17ef, 0x304b, 1, L"ASIX AX88179" }, { 0x050d, 0x0128, 1, L"ASIX AX88179" },
};
static const NetChip* netChip(int vid, int pid, int rev) {
    if (vid == 0x0b95 && pid == 0x1790 && rev != 0x100) return NULL;      // ASIX gave later chips, 100 Mbps ones too, the same ID
    for (int i = 0; i < (int)(sizeof g_netChip / sizeof *g_netChip); i++) if (g_netChip[i].vid == vid && g_netChip[i].pid == pid) return &g_netChip[i];
    return NULL;
}

static double netGbps(DEVINST d, BOOL* wired) {      // 0 = not a network adapter; -1 = no cable or switched off
    wchar_t guid[64] = L"";
    HKEY k;
    DWORD cb = sizeof guid;
    if (CM_Open_DevNode_Key(d, KEY_READ, 0, RegDisposition_OpenExisting, &k, CM_REGISTRY_SOFTWARE) != CR_SUCCESS) return 0;
    LONG r = RegGetValueW(k, NULL, L"NetCfgInstanceId", RRF_RT_REG_SZ, NULL, guid, &cb);
    RegCloseKey(k);
    GUID g;
    MIB_IF_ROW2 row = { 0 };
    if (r != ERROR_SUCCESS || FAILED(CLSIDFromString(guid, &g)) || ConvertInterfaceGuidToLuid(&g, &row.InterfaceLuid) != NO_ERROR || GetIfEntry2(&row) != NO_ERROR) return 0;
    if (wired) *wired = row.Type == IF_TYPE_ETHERNET_CSMACD;
    return row.MediaConnectState == MediaConnectStateConnected && row.ReceiveLinkSpeed != ~0ull ? row.ReceiveLinkSpeed / 1e9 : -1;
}

static const DEVPROPKEY PK_DrvProvider = { { 0xa8b865dd, 0x2e3d, 0x4094, { 0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd6 } }, 9 };
static BOOL windowsDriver(DEVINST d) { wchar_t p[64]; return devStr(d, &PK_DrvProvider, p, 64) && !_wcsicmp(p, L"Microsoft"); }

static const wchar_t* speedWord(double g) { return g >= 10 ? L"10G" : g >= 5 ? L"5G" : g >= 2.5 ? L"2.5G" : g >= 1 ? L"Gigabit" : L"100M"; }

static void slowNet(Item* it, double net, double most, BOOL msDriver) {      // 100 Mbps on something faster
    if (!(net > 0 && net < .15 && most >= 1)) return;
    wchar_t t[48], m[48];
    gbpsText(net, t, 48);
    gbpsText(most, m, 48);
    finding(it, H_NOTE, L"The network link runs at %ls, though the adapter can do %ls. %lsIf the router or switch is faster too, the network cable or its plug may be damaged: "
            L"one broken wire does this.", t, m, msDriver ? L"It uses Windows' own driver: try the chip maker's first. " : L"");
}

// "Marvell AQtion AQC113 (10G)" -> 10, and "Marvell AQtion AQC113 10G Ethernet". 0 when the name doesn't end in a speed.
static double chipSpeed(const wchar_t* chip, wchar_t* name, int cch) {
    copyStr(name, chip, cch);
    wchar_t* o = wcsrchr(name, L'(');
    if (!o || !iswdigit(o[1])) return 0;
    wchar_t* e;
    double g = wcstod(o + 1, &e);
    if ((*e != L'G' && *e != L'M') || e[1] != L')' || e[2]) return 0;
    if (*e == L'M') g /= 1000;
    *o = 0;
    size_t n = wcslen(name);
    if (g > 10) _snwprintf(name + n, cch - 1 - n, L"%.0fG Ethernet", g); else _snwprintf(name + n, cch - 1 - n, L"%ls Ethernet", speedWord(g));
    name[cch - 1] = 0;
    return g;
}

// The rows and findings of a USB network adapter. net is its network link (netGbps), usb its USB link in Gbps.
static void netRows(Item* it, const NetChip* c, double net, double usb, BOOL msDriver) {
    wchar_t t[48], most[48] = L"", s[256];
    const wchar_t* what = c && c->wifi ? L"Wi-Fi" : L"Network";
    if (c) {
        gbpsText(c->gbps, most, 48);
        static const WORD makers[] = { 0x0bda, 0x0b95, 0x0424, 0x2eca, 0x0e8d, 0x148f, 0x0a5c, 0x1286 };
        for (int i = 0; i < (int)(sizeof makers / sizeof *makers); i++) if (c->vid == makers[i]) {   // the chip maker's own ID: "USB 10/100/1000 LAN" says little
            kv(it, L"Calls itself", L"%ls", it->name);
            _snwprintf(it->name, 127, c->wifi ? L"%ls %ls" : L"%ls %ls Ethernet", c->chip, c->wifi ? c->wifi : speedWord(c->gbps));
            break;
        }
        if (c->wifi) kv(it, L"Network chip", L"%ls, %ls", c->chip, c->wifi); else kv(it, L"Network chip", L"%ls, up to %ls", c->chip, most);
    }
    if (!net) return;                                  // no driver, or switched off: Windows has nothing on it
    gbpsText(net, t, 48);
    copyStr(s, it->sub, 256);
    if (net > 0) { kv(it, L"Network link", L"%ls", t); _snwprintf(it->sub, 255, L"%ls at %ls · %ls", what, t, s); }
    else { kv(it, L"Network link", L"Not connected"); _snwprintf(it->sub, 255, L"%ls · %ls", c && c->wifi ? L"Wi-Fi not connected" : L"No network link", s); }
    if (!c || c->wifi) return;
    slowNet(it, net, c->gbps, msDriver);
    if (usb >= 1 && usb < c->gbps - .01) {
        gbpsText(usb, t, 48);
        finding(it, H_NOTE, L"The network side can do %ls, but the USB link carries only %ls. A faster USB port or cable is needed for full speed.", most, t);
    }
}
