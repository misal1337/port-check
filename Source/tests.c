// Checks the decoding that needs hardware nobody has on one desk. Built and run by test.ps1.
#define wWinMain appMain
#include "main.c"
#undef wWinMain
static int bad;
#define OK(c) do { if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static TestDev dev(int sect, const wchar_t* k) { TestDev t = { 0 }; t.it.sect = sect; wcscpy(t.it.key, k); t.answered = TRUE; t.reads = 600; return t; }
static int verdictOf(TestDev t) { TestRes r = { 0 }; judge(&t); return testResult(&t.it, &r) ? r.health : -1; }
int wmain(void) {
    InitializeCriticalSection(&g_resLock);
    // USB lane speeds and names
    OK(fabs(sublinkGbps(0x000A4035) - 10) < 1e-6);            // read from a real 10 Gbps hub
    OK(fabs(sublinkGbps(0x00050034) - 5) < 1e-6);
    OK(!wcscmp(usbTypeName(20, 2, 10, 0x320), L"USB 3.2 Gen 2x2"));
    OK(!wcscmp(usbTypeName(10, 2, 5, 0x320), L"USB 3.2 Gen 1x2"));
    OK(!wcscmp(usbTypeName(10, 1, 10, 0x320), L"USB 3.2 Gen 2"));
    OK(!wcscmp(usbTypeName(5, 1, 5, 0x300), L"USB 3.2 Gen 1"));
    OK(!wcscmp(usbTypeName(0.48, 1, 0.48, 0x200), L"USB 2.0 High Speed"));
    OK(!wcscmp(usbTypeName(0.0015, 1, 0.0015, 0x110), L"USB 1.1 Low Speed"));
    wchar_t t[48];
    gbpsText(0.0015, t, 48); OK(!wcscmp(t, L"1.5 Mbps"));
    gbpsText(0.48, t, 48); OK(!wcscmp(t, L"480 Mbps"));
    gbpsText(32.4, t, 48); OK(!wcscmp(t, L"32.4 Gbps"));
    gbpsText(77.37, t, 48); OK(!wcscmp(t, L"77.4 Gbps"));
    // DisplayPort rates, old and new lists
    OK(fabs(dpRate(0x1E) - 8.1) < 1e-6 && fabs(dpRate(0x7D0) - 20) < 1e-6 && fabs(dpRate(0x32A) - 8.1) < 1e-6);
    OK(bwRate(4, TRUE) == 13.5 && bwRate(1, TRUE) == 10 && bwRate(2, TRUE) == 20 && fabs(bwRate(0x14, FALSE) - 5.4) < 1e-6);
    OK(!wcscmp(dpRateName(13.5), L"UHBR13.5") && !wcscmp(dpRateName(8.1), L"HBR3") && !wcscmp(dpRateName(1.62), L"RBR"));
    // EDID: an HDMI 2.1 TV (48 Gbps), an HDMI 2.0 one, a damaged one
    BYTE e[256] = { 0 };
    e[54 + 3] = 0xFC; memcpy(e + 54 + 5, "LG TV\n", 6);
    BYTE* x = e + 128;
    x[0] = 2; x[1] = 3; x[2] = 4 + 8 + 8;
    memcpy(x + 4, (BYTE[]){ 0x67, 0x03, 0x0C, 0x00, 0x10, 0x00, 0xB8, 0x44 }, 8);
    memcpy(x + 12, (BYTE[]){ 0x67, 0xD8, 0x5D, 0xC4, 0x01, 0x78, 0x80, 0x63 }, 8);
    Edid r = { 0 };
    for (int k = 0; k < 2; k++) { BYTE s = 0; for (int i = 0; i < 127; i++) s += e[k * 128 + i]; e[k * 128 + 127] = -s; }
    parseEdid(e, 256, &r);
    OK(r.ok && r.sumOk && r.hdmi && r.frl == 6 && r.tmdsMHz == 600 && !wcscmp(r.name, L"LG TV"));
    x[18] = 0x81; memset(&r, 0, sizeof r); parseEdid(e, 256, &r);
    OK(!r.sumOk);                                             // now the checksum is wrong
    x[19] = 0x03; memset(&r, 0, sizeof r); parseEdid(e, 256, &r); OK(r.frl == 0 && r.tmdsMHz == 600);
    x[2] = 255; memset(&r, 0, sizeof r); parseEdid(e, 256, &r); OK(!r.hdmi);   // nonsense lengths are left alone
    // DSC: listed by the monitor (HDMI), and in use or not
    BYTE hf[256] = { 0 };
    hf[128] = 2; hf[129] = 3; hf[130] = 4 + 12;
    memcpy(hf + 132, (BYTE[]){ 0x6B, 0xD8, 0x5D, 0xC4, 0x01, 0x78, 0x80, 0x63, 0, 0, 0, 0x8F }, 12);
    memset(&r, 0, sizeof r); parseEdid(hf, 256, &r); OK(r.frl == 6 && r.dsc);
    hf[143] = 0x0F; memset(&r, 0, sizeof r); parseEdid(hf, 256, &r); OK(r.frl == 6 && !r.dsc);
    Item di = { 0 };
    OK(dscRow(&di, TRUE, TRUE, 1, 25.9) && !dscRow(&di, TRUE, FALSE, 40, 25.9));        // the monitor's word counts
    OK(dscRow(&di, FALSE, FALSE, 53.1, 25.92) && !dscRow(&di, FALSE, FALSE, 20, 25.92)); // 4K 240 Hz and 1440p 180 Hz on HBR3
    OK(!dscRow(&di, FALSE, FALSE, 20, 0));
    OK(dscRow(&di, FALSE, FALSE, 53.1, frlUsable(48)) && !dscRow(&di, FALSE, FALSE, 40.1, frlUsable(48))); // 4K 120 Hz 10-bit fits 48 Gbps
    // Thunderbolt chips: no ID twice, every generation there
    int gens = 0, n = sizeof g_tb / sizeof *g_tb;
    for (int i = 0; i < n; i++) { gens |= 1 << g_tb[i].gen; for (int k = i + 1; k < n; k++) OK(g_tb[i].id != g_tb[k].id); }
    OK(gens == 0x3E);
    // GitHub's answers (this build is 1.2)
    #define REL(tag, dig) "{\"url\":\"x\",\"tag_name\":\"" tag "\",\"assets\":[{\"url\":\"https://api.github.com/repos/misal1337/port-check/releases/assets/7\",\"name\":\"Port.Check.exe\",\"digest\":" dig ",\"browser_download_url\":\"y\"}]}"
    #define SHA "\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\""
    OK(readRelease("", 404) == UPD_NONE && readRelease(NULL, 0) == UPD_FAILED && readRelease("{}", 200) == UPD_FAILED);
    OK(readRelease(REL("v1.2", SHA), 200) == UPD_CURRENT && readRelease(REL("v1.1", SHA), 200) == UPD_CURRENT);
    OK(readRelease(REL("v1.3", SHA), 200) == UPD_AVAILABLE && !wcscmp(g_updUrl, UPD_API L"/releases/assets/7") && strlen(g_updSha) == 64);
    OK(readRelease(REL("v1.10", SHA), 200) == UPD_AVAILABLE && readRelease(REL("v2.0", SHA), 200) == UPD_AVAILABLE);
    OK(readRelease(REL("v1.3", "null"), 200) == UPD_FAILED);   // no fingerprint: not installed
    // USB Ethernet adapters: no ID twice; names, links and what is said about them
    n = sizeof g_netChip / sizeof *g_netChip;
    for (int i = 0; i < n; i++) for (int k = i + 1; k < n; k++) OK(g_netChip[i].vid != g_netChip[k].vid || g_netChip[i].pid != g_netChip[k].pid);
    OK(netChip(0x0b95, 0x1790, 0x100) && !netChip(0x0b95, 0x1790, 0x200) && !netChip(0x0bda, 0x0420, 0));
    static const struct { int vid, pid; double net, usb; int health; const wchar_t *name, *sub; } nt[] = {
        { 0x0bda, 0x815a, 10, 20, H_OK, L"Realtek RTL8159 10G Ethernet", L"Network at 10 Gbps · USB" }, { 0x0bda, 0x815a, -1, 20, H_OK, L"Realtek RTL8159 10G Ethernet", L"No network link · USB" },
        { 0x0bda, 0x815a, 10, 5, H_NOTE, L"Realtek RTL8159 10G Ethernet", L"Network at 10 Gbps · USB" }, { 0x0bda, 0x8153, .1, 5, H_NOTE, L"Realtek RTL8153 Gigabit Ethernet", L"Network at 100 Mbps · USB" },
        { 0x0bda, 0x8152, .1, .48, H_OK, L"Realtek RTL8152 100M Ethernet", L"Network at 100 Mbps · USB" }, { 0x0bda, 0x8157, 2.5, 5, H_OK, L"Realtek RTL8157 5G Ethernet", L"Network at 2.5 Gbps · USB" },
        { 0x0e8d, 0x7961, 1.2, 5, H_OK, L"MediaTek MT7921 Wi-Fi 6", L"Wi-Fi at 1.2 Gbps · USB" }, { 0x0a5c, 0xbd27, -1, .48, H_OK, L"Broadcom BCM43569 Wi-Fi 5", L"Wi-Fi not connected · USB" },
        { 0x050d, 0x0128, 1, 5, H_OK, L"LAN", L"Network at 1 Gbps · USB" }, { 0x0bda, 0x8156, 0, 5, H_OK, L"Realtek RTL8156 2.5G Ethernet", L"USB" }, { 1, 2, .1, 5, H_OK, L"LAN", L"Network at 100 Mbps · USB" },
    };
    for (int i = 0; i < (int)(sizeof nt / sizeof *nt); i++) {
        Item m = { 0 }; wcscpy(m.name, L"LAN"); wcscpy(m.sub, L"USB");
        netRows(&m, netChip(nt[i].vid, nt[i].pid, 0x100), nt[i].net, nt[i].usb, FALSE);
        OK(m.health == nt[i].health && !wcscmp(m.name, nt[i].name) && !wcscmp(m.sub, nt[i].sub));
    }
    static const struct { const wchar_t *id, *desc, *name; double gbps; } pc[] = {       // cards in Thunderbolt boxes
        { L"PCI\\VEN_1D6A&DEV_04C0", L"Marvell AQtion 10Gbit Network Adapter", L"Marvell AQtion AQC113 10G Ethernet", 10 },
        { L"PCI\\VEN_1D6A&DEV_94C0", L"x", L"Marvell AQtion AQC113CS 10G Ethernet", 10 }, { L"PCI\\VEN_8086&DEV_125C", L"x", L"Intel I226-V 2.5G Ethernet", 2.5 },
        { L"PCI\\VEN_8086&DEV_1563", L"x", L"Intel X550 10G Ethernet", 10 }, { L"PCI\\VEN_8086&DEV_1583", L"x", L"Intel XL710 (40G QSFP+)", 0 },
        { L"PCI\\VEN_14E4&DEV_1682", L"x", L"Broadcom NetXtreme BCM57762 Gigabit Ethernet", 1 }, { L"PCI\\VEN_14C3&DEV_7925", L"x", L"MediaTek MT7925 (Wi-Fi 7)", 0 },
        { L"PCI\\VEN_1D6A&DEV_12C0", L"x", L"Marvell AQtion AQC115C 2.5G Ethernet", 2.5 },
        { L"PCI\\VEN_14E4&DEV_168E", L"x", L"Broadcom NetXtreme II BCM57810 10G Ethernet", 10 }, { L"PCI\\VEN_14E4&DEV_16A2", L"x", L"Broadcom BCM57840 NetXtreme II 20G Ethernet", 20 },
        { L"PCI\\VEN_11AB&DEV_4346", L"x", L"Marvell 88E8061 IPMI Gigabit Ethernet", 1 }, { L"PCI\\VEN_14C3&DEV_7603", L"x", L"MediaTek MT7603E (Wi-Fi 4)", 0 },
        { L"PCI\\VEN_8086&DEV_15AC", L"x", L"Intel X552 SFP+ 10G Ethernet", 10 },
        { L"PCI\\VEN_10EC&DEV_8126", L"x", L"Realtek RTL8126 5G Ethernet", 5 }, { L"PCI\\VEN_8086&DEV_272B", L"Killer (BE200NGW)", L"Intel BE200NGW (Wi-Fi 7)", 0 },
    };
    for (int i = 0; i < (int)(sizeof pc / sizeof *pc); i++) {
        wchar_t chip[128], nice[128];
        chipsetText(pc[i].id, pc[i].desc, chip, 128);
        double g = chipSpeed(chip, nice, 128);
        if (wcscmp(nice, pc[i].name) || g != pc[i].gbps) { bad++; printf("chip: %ls (%g), wanted %ls\n", nice, g, pc[i].name); }
    }
    // model names
    OK(!wcscmp(modelName(L"iPhone10,3"), L"iPhone X") && !modelName(L"iPhone99,9")[0]);
    // makers of phone parts: battery serial, what the battery says, screen serial -> maker, maker
    static const wchar_t* const pt[][5] = {
        { L"F8YXXXX", L"", L"G9NXXXX", L"Sunwoda", L"Samsung" }, { L"F5DXXXX", L"", L"G9QXXXX", L"Desay", L"Samsung" },
        { L"FG9XXXX", L"", L"GVCXXXX", L"Simplo", L"LG" }, { L"C01XXXX", L"", L"G9PXXXX", L"Dynapack", L"Samsung" },
        { L"D86XXXX", L"", L"GH3XXXX", L"Simplo", L"LG" }, { L"QQQXXXX", L"", L"J5VXXXX", L"Unknown", L"BOE" },
        { L"QQQXXXX", L"DSY", L"QQQXXXX", L"Desay", L"Unknown" } };
    for (int i = 0; i < 7; i++) {
        Item m = { 0 };
        partRows(&m, pt[i][1], pt[i][0], pt[i][2]);
        for (int k = 0; k < m.nkv; k++) {
            if (!wcscmp(m.kv[k].k, L"Battery maker")) OK(!wcscmp(m.kv[k].v, pt[i][3]));
            if (!wcscmp(m.kv[k].k, L"Screen maker")) OK(!wcscmp(m.kv[k].v, pt[i][4]));
        }
    }
    { Item m = { 0 }; partRows(&m, L"", L"", L""); OK(m.nkv == 0); }              // nothing read: nothing shown
    // the test's verdicts
    TestDev a = dev(SEC_USB, L"a"); OK(verdictOf(a) == H_OK);
    a.errs = 1; OK(verdictOf(a) == H_WARN);
    a.errs = 60; OK(verdictOf(a) == H_BAD);
    a.errs = 0; a.drops = 1; OK(verdictOf(a) == H_BAD);
    a.drops = 0; a.slower = 1; OK(verdictOf(a) == H_BAD);
    a.slower = 0; a.answered = FALSE; OK(verdictOf(a) == H_WARN);
    a = dev(SEC_USB, L"b"); a.readDone = a.readBad = TRUE; OK(verdictOf(a) == H_BAD);
    a = dev(SEC_DISP, L"c"); OK(verdictOf(a) == H_OK);
    a.errSeen = TRUE; a.linkErrs = 5; OK(verdictOf(a) == H_WARN);
    a.linkErrs = 5000; OK(verdictOf(a) == H_BAD);
    a.linkErrs = 0; a.notLocked = 1; OK(verdictOf(a) == H_BAD);
    // a device that keeps dropping out: flagged at the third return within a minute
    static Scan with, without;
    Item* it = addItem(&with, SEC_USB); it->testable = TRUE; wcscpy(it->key, L"p#1"); wcscpy(it->ident, L"1:2:");
    for (int i = 0; i < 3; i++) { OK(with.it[0].health == H_OK); trackDrops(&with, &without); trackDrops(&without, &with); }
    OK(with.it[0].health == H_BAD);
    printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
