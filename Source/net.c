// Network adapters: the live network link, and which chip is inside a USB Ethernet adapter.

// The chips, by USB ID. The IDs are the ones the Linux drivers for these chips list; gbps is the most the network side does.
typedef struct { WORD vid, pid; double gbps; const wchar_t* chip; } NetChip;
static const NetChip g_netChip[] = {
    { 0x0bda, 0x8152, .1, L"Realtek RTL8152" }, { 0x0bda, 0x8153, 1, L"Realtek RTL8153" }, { 0x0bda, 0x8156, 2.5, L"Realtek RTL8156" },
    { 0x0bda, 0x8157, 5, L"Realtek RTL8157" }, { 0x0bda, 0x815a, 10, L"Realtek RTL8159" },
    { 0x0b95, 0x1790, 1, L"ASIX AX88179" }, { 0x0b95, 0x178a, 1, L"ASIX AX88178A" },
    { 0x0b95, 0x7720, .1, L"ASIX AX88772" }, { 0x0b95, 0x772a, .1, L"ASIX AX88772A" }, { 0x0b95, 0x772b, .1, L"ASIX AX88772B" },
    { 0x0b95, 0x2790, 5, L"Aquantia AQC111U" }, { 0x0b95, 0x2791, 2.5, L"Aquantia AQC112U" }, { 0x2eca, 0xc101, 5, L"Aquantia AQC111U" },
    { 0x0424, 0x7800, 1, L"Microchip LAN7800" }, { 0x0424, 0x7850, 1, L"Microchip LAN7850" },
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

// The rows and findings of a USB Ethernet adapter. net is its network link (netGbps), usb its USB link in Gbps.
static void netRows(Item* it, const NetChip* c, double net, double usb) {
    wchar_t t[48], most[48] = L"", s[256];
    if (c) {
        gbpsText(c->gbps, most, 48);
        if (c->vid == 0x0bda || c->vid == 0x0b95 || c->vid == 0x0424 || c->vid == 0x2eca) {   // the chip maker's own ID: "USB 10/100/1000 LAN" says little
            kv(it, L"Calls itself", L"%ls", it->name);
            _snwprintf(it->name, 127, L"%ls %ls Ethernet", c->chip, c->gbps >= 10 ? L"10G" : c->gbps >= 5 ? L"5G" : c->gbps >= 2.5 ? L"2.5G" : c->gbps >= 1 ? L"Gigabit" : L"100M");
        }
        kv(it, L"Network chip", L"%ls, up to %ls", c->chip, most);
    }
    if (!net) return;                                  // no driver, or switched off: Windows has nothing on it
    gbpsText(net, t, 48);
    copyStr(s, it->sub, 256);
    if (net > 0) { kv(it, L"Network link", L"%ls", t); _snwprintf(it->sub, 255, L"Network at %ls · %ls", t, s); }
    else { kv(it, L"Network link", L"Not connected"); _snwprintf(it->sub, 255, L"No network link · %ls", s); }
    if (!c) return;
    if (net > 0 && net < .15 && c->gbps >= 1)
        finding(it, H_NOTE, L"The network link runs at %ls, though the adapter can do %ls. If the router or switch is faster too, the network cable or its plug is probably damaged: "
                L"this happens when one of its wires is broken.", t, most);
    if (usb >= 1 && usb < c->gbps - .01) {
        gbpsText(usb, t, 48);
        finding(it, H_NOTE, L"The network side can do %ls, but the USB link carries only %ls. A faster USB port or cable is needed for full speed.", most, t);
    }
}
