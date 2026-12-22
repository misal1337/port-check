// Names a PCI network card's chip from its PnP id ("PCI\VEN_1D6A&DEV_04C0...") and its driver's name. Shared with
// Adapter Priority. The names come from the network part of the PCI ID database: chipsets.txt, embedded as resource 3.

static void wcopy(wchar_t* dst, int cch, const wchar_t* src) { if (cch > 0) lstrcpynW(dst, src ? src : L"", cch); }
static const wchar_t* skipSpace(const wchar_t* s) { while (*s == L' ' || *s == L'\t') s++; return s; }

static char* g_chipDb;            // chipsets.txt, NUL-terminated

static void chipDbLoad(void) {
    static BOOL tried = FALSE;
    if (tried) return;
    tried = TRUE;
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(3), (LPCWSTR)RT_RCDATA);
    if (!r) return;
    HGLOBAL g = LoadResource(NULL, r);
    DWORD n = SizeofResource(NULL, r);
    const void* p = g ? LockResource(g) : NULL;
    if (p && n && (g_chipDb = (char*)malloc(n + 2))) { g_chipDb[0] = '\n'; memcpy(g_chipDb + 1, p, n); g_chipDb[n + 1] = 0; }
}

// The database's name for a key ("8086272b", or "v8086" for a vendor), or FALSE.
static BOOL chipDbFind(const char* key, wchar_t* out, int cch) {
    chipDbLoad();
    if (!g_chipDb) return FALSE;
    char pat[16];
    snprintf(pat, sizeof(pat), "\n%s\t", key);
    const char* p = strstr(g_chipDb, pat);
    if (!p) return FALSE;
    p += strlen(pat);
    const char* e = strchr(p, '\n');
    int n = e ? (int)(e - p) : (int)strlen(p);
    if (n && p[n - 1] == '\r') n--;
    int w = MultiByteToWideChar(CP_UTF8, 0, p, n, out, cch - 1);
    out[w > 0 ? w : 0] = 0;
    return w > 0;
}

// Removes every whole-word occurrence of word, ignoring case.
static void dropWord(wchar_t* s, const wchar_t* word) {
    size_t n = wcslen(word);
    for (wchar_t* p = s; *p; ) {
        if (!_wcsnicmp(p, word, n) && (p == s || !iswalnum(p[-1])) && !iswalnum(p[n])) wmemmove(p, p + n, wcslen(p + n) + 1);
        else p++;
    }
}
static void tidySpaces(wchar_t* s) {
    wchar_t* d = s;
    for (wchar_t* p = s; *p; p++) {
        if (*p == L' ' && (d == s || d[-1] == L' ')) continue;
        *d++ = *p;
    }
    *d = 0;
    while (d > s && (d[-1] == L' ' || d[-1] == L',' || d[-1] == L'-' || d[-1] == L'/')) *--d = 0;
}
// A parenthesised model number at the end of a description, as "(BE200NGW)". FALSE if there is none.
static BOOL trailingModel(const wchar_t* desc, wchar_t* out, int cch) {
    const wchar_t* open = wcsrchr(desc, L'(');
    const wchar_t* close = open ? wcschr(open, L')') : NULL;
    if (!open || !close || *skipSpace(close + 1)) return FALSE;
    int n = (int)(close - open - 1), digits = 0;
    if (n < 4 || n >= cch) return FALSE;
    for (int i = 1; i <= n; i++) {
        wchar_t c = open[i];
        if (!(iswupper(c) || iswdigit(c) || c == L'-')) return FALSE;
        if (iswdigit(c)) digits++;
    }
    if (!digits) return FALSE;
    wmemcpy(out, open + 1, n); out[n] = 0;
    return TRUE;
}

// "Killer(TM) Wi-Fi 7 BE1750x 320MHz Wireless Network Adapter (BE200NGW)" -> "Killer Wi-Fi 7 BE1750x 320MHz".
static void shortAdapterName(const wchar_t* desc, wchar_t* out, int cch) {
    wchar_t s[256], model[64];
    wcopy(s, 256, desc);
    if (trailingModel(s, model, 64)) *wcsrchr(s, L'(') = 0;
    static const wchar_t* marks[] = { L"(TM)", L"(R)", L"\x2122", L"\x00AE" };
    for (int i = 0; i < 4; i++) {
        size_t n = wcslen(marks[i]);
        for (wchar_t* p = s; *p; ) { if (!_wcsnicmp(p, marks[i], n)) wmemmove(p, p + n, wcslen(p + n) + 1); else p++; }
    }
    static const wchar_t* words[] = { L"Wireless Network Adapter", L"Wireless LAN Adapter", L"Network Adapter", L"Network Controller",
        L"Ethernet Controller", L"Network Connection", L"Gigabit Adapter", L"Family Controller", L"PCI-E", L"PCIe",
        L"High Band Simultaneous", L"(HBS)" };
    for (int i = 0; i < (int)(sizeof(words) / sizeof(words[0])); i++) dropWord(s, words[i]);
    tidySpaces(s);
    wcopy(out, cch, s[0] ? s : desc);
}

static const wchar_t* knownVendor(unsigned v) {
    static const struct { unsigned id; const wchar_t* name; } pci[] = {
        { 0x8086, L"Intel" }, { 0x10ec, L"Realtek" }, { 0x1d6a, L"Marvell" }, { 0x11ab, L"Marvell" }, { 0x1b4b, L"Marvell" }, { 0x14e4, L"Broadcom" },
        { 0x168c, L"Qualcomm Atheros" }, { 0x1969, L"Qualcomm Atheros" }, { 0x17cb, L"Qualcomm" }, { 0x14c3, L"MediaTek" },
        { 0x15b3, L"NVIDIA Mellanox" }, { 0x10de, L"NVIDIA" }, { 0x1077, L"QLogic" }, { 0x1924, L"Solarflare" }, { 0x1af4, L"VirtIO" },
        { 0x15ad, L"VMware" }, { 0x1414, L"Microsoft" }, { 0x1814, L"Ralink" }, { 0x1b21, L"ASMedia" }, { 0x1022, L"AMD" },
    };
    for (int i = 0; i < (int)(sizeof(pci) / sizeof(pci[0])); i++) if (pci[i].id == v) return pci[i].name;
    return NULL;
}

// The database's vendor name, less "Corporation", "Co., Ltd." and the like.
static void dbVendor(unsigned v, wchar_t* out, int cch) {
    char key[8]; snprintf(key, sizeof(key), "v%04x", v);
    out[0] = 0;
    if (!chipDbFind(key, out, cch)) return;
    wchar_t* cut = wcschr(out, L',');
    if (cut) *cut = 0;
    static const wchar_t* tails[] = { L"Corporation", L"Corp.", L"Corp", L"Inc.", L"Inc", L"Co.", L"Ltd.", L"Semiconductor", L"Technologies", L"Technology" };
    for (int i = 0; i < (int)(sizeof(tails) / sizeof(tails[0])); i++) dropWord(out, tails[i]);
    tidySpaces(out);
}

// A database device name made short: "AQtion AQC113 NBase-T/IEEE 802.3an Ethernet Controller [Antigua 10G]" ->
// "AQtion AQC113", "Wi-Fi 6E(802.11ax) AX210/AX1675* 2x2 [Typhoon Peak]" -> "AX210/AX1675*".
// The Wi-Fi generation or Ethernet speed a database name spells out ("802.11ac", "2.5GbE", "Gigabit"), in the
// form the hand-made names use: "Wi-Fi 5", "2.5G". NULL if it says neither. Earlier entries win ("Wi-Fi 6E(802.11ax)").
static const wchar_t* chipTag(const wchar_t* name) {
    wchar_t low[256];
    wcopy(low, 256, name);
    _wcslwr(low);
    static const struct { const wchar_t* pat; const wchar_t* tag; } t[] = {
        { L"802.11be", L"Wi-Fi 7" }, { L"wi-fi 7", L"Wi-Fi 7" }, { L"wi-fi 6e", L"Wi-Fi 6E" }, { L"802.11ax", L"Wi-Fi 6" },
        { L"wi-fi 6", L"Wi-Fi 6" }, { L"wifi 6", L"Wi-Fi 6" }, { L"802.11ac", L"Wi-Fi 5" }, { L"wi-fi 5", L"Wi-Fi 5" },
        { L"wireless-ac", L"Wi-Fi 5" }, { L"/ac", L"Wi-Fi 5" }, { L"802.11n", L"Wi-Fi 4" }, { L"b/g/n", L"Wi-Fi 4" },
        { L"802.11abgn", L"Wi-Fi 4" },
        { L"aqc107", L"10G" }, { L"aqc113", L"10G" }, { L"aqc100", L"10G" }, { L"aqc108", L"5G" }, { L"aqc111", L"5G" },
        { L"aqc114", L"5G" }, { L"aqc115", L"2.5G" }, { L"aqc109", L"2.5G" }, { L"aqc112", L"2.5G" },
        { L"10/20/40 gigabit", L"40G" }, { L"10/25 gigabit", L"25G" }, { L"10/20 gigabit", L"20G" }, { L"10/20-gigabit", L"20G" }, { L"10 gbe", L"10G" }, { L"10gbase-t", L"10G" }, { L"802.11b/g/n", L"Wi-Fi 4" }, { L"802.11bgn", L"Wi-Fi 4" },
        { L"10gbe", L"10G" }, { L"10-gigabit", L"10G" }, { L"10 gigabit", L"10G" }, { L"10g]", L"10G" }, { L"2.5gbe", L"2.5G" },
        { L"5gbe", L"5G" }, { L"gigabit", L"1G" }, { L"gbe", L"1G" }, { L"i217", L"1G" }, { L"i218", L"1G" }, { L"i219", L"1G" },
        { L"fast ethernet", L"100M" }, { L"express fast", L"100M" },
    };
    // a pattern starting with a letter or digit only counts at the start of a word: "I210 Gigabit" isn't "10 gigabit"
    for (int i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++)
        for (const wchar_t* p = low; (p = wcsstr(p, t[i].pat)); p++)
            if (p == low || !iswalnum(t[i].pat[0]) || !iswalnum(p[-1])) return t[i].tag;
    return NULL;
}

static void tidyChip(wchar_t* s) {
    const wchar_t* tag = chipTag(s);                    // before the "[Atlantic 10G]" kind of note is cut off
    wchar_t* br = wcschr(s, L'[');
    if (br) *br = 0;
    if (!_wcsnicmp(s, L"Wi-Fi", 5)) { wchar_t* close = wcschr(s, L')'); if (close) wmemmove(s, close + 1, wcslen(close + 1) + 1); }
    static const wchar_t* words[] = { L"NBase-T/IEEE 802.3an", L"NBase-T/IEEE 802.3bz", L"PCI-Express", L"PCI-E", L"PCI-X", L"10/20-Gigabit", L"1/10 Gigabit", L"1/10-Gigabit", L"10 GbE", L"10/20 Gigabit", L"10/20/40 Gigabit", L"10/25 Gigabit", L"10 Gigabit", L"10-Gigabit", L"Multi Function", L"Multi-Function", L"Wireless-N", L"802.11bgn", L"IEEE", L"()", L"Wireless Network Adapter", L"Wireless LAN Controller", L"Network Adapter",
        L"Network Controller", L"Ethernet Controller", L"Ethernet Connection", L"Network Connection", L"PCI Express", L"PCIe",
        L"Controller", L"Adapter", L"2x2", L"1x1", L"Wireless-AC", L"Wireless", L"Dual Band",
        L"802.11be", L"802.11ax", L"802.11a/b/g/n/ac", L"802.11ac", L"802.11a/b/g/n", L"802.11b/g/n", L"802.11abgn", L"802.11n",
        L"Wi-Fi 7", L"Wi-Fi 6E", L"Wi-Fi 6", L"Wi-Fi 5", L"WiFi 6", L"WiFi",
        L"Gigabit Ethernet", L"Gigabit", L"Fast Ethernet", L"Fast", L"10GbE", L"5GbE", L"2.5GbE", L"GbE", L"Ethernet", L"PCI" };
    for (int i = 0; i < (int)(sizeof(words) / sizeof(words[0])); i++) dropWord(s, words[i]);
    // "(7) I219-V": Intel's generation number of the same chip says nothing to the reader
    for (wchar_t* p = s; (p = wcschr(p, L'(')); ) {
        wchar_t* q = p + 1;
        while (iswdigit(*q)) q++;
        if (q > p + 1 && *q == L')') wmemmove(p, q + 1, wcslen(q + 1) + 1); else p++;
    }
    tidySpaces(s);
    while (*s == L' ') wmemmove(s, s + 1, wcslen(s));
    if (tag && s[0] && !wcsstr(s, tag)) {
        size_t n = wcslen(s);
        if (s[n - 1] == L')') swprintf(s + n - 1, 200 - n + 1, L", %s)", tag);   // "82579LM (Lewisville, 1G)"
        else swprintf(s + n, 200 - n, L" (%s)", tag);
    }
}

// Cards the PCI ID database lists by their brand rather than their chip (Killer Ethernet is Realtek silicon), or
// under a family name (FastConnect 7800 covers several modules). The real chip, with the brand after it.
static const wchar_t* knownChip(unsigned v, unsigned d) {
    static const struct { unsigned v, d; const wchar_t* chip; } t[] = {
        // Intel 2.5G Ethernet
        { 0x8086, 0x15f2, L"Intel I225-LM (2.5G)" }, { 0x8086, 0x15f3, L"Intel I225-V (2.5G)" }, { 0x8086, 0x0d9f, L"Intel I225-IT (2.5G)" },
        { 0x8086, 0x5502, L"Intel I225-LMvP (2.5G)" },
        { 0x8086, 0x125b, L"Intel I226-LM (2.5G)" }, { 0x8086, 0x125c, L"Intel I226-V (2.5G)" }, { 0x8086, 0x125d, L"Intel I226-IT (2.5G)" },
        { 0x8086, 0x3102, L"Intel I226-K (2.5G)" }, { 0x8086, 0x5503, L"Intel I226-LMvP (2.5G)" },
        // Intel 10G and faster Ethernet
        { 0x8086, 0x1528, L"Intel X540-AT2 (10G)" }, { 0x8086, 0x1560, L"Intel X540 (10G)" }, { 0x8086, 0x1515, L"Intel X540 (10G, virtual function)" },
        { 0x8086, 0x1563, L"Intel X550 (10G)" }, { 0x8086, 0x15d1, L"Intel X550-T (10G)" },
        { 0x8086, 0x104e, L"Intel X710 (10G SFP+)" }, { 0x8086, 0x104f, L"Intel X710 (10G)" }, { 0x8086, 0x1572, L"Intel X710 (10G SFP+)" },
        { 0x8086, 0x1581, L"Intel X710 (10G)" }, { 0x8086, 0x1585, L"Intel X710 (10G QSFP+)" }, { 0x8086, 0x1586, L"Intel X710-T (10G)" },
        { 0x8086, 0x1589, L"Intel X710-T (10G)" }, { 0x8086, 0x15ff, L"Intel X710-T (10G)" }, { 0x8086, 0x0cf8, L"Intel X710 (10G)" },
        { 0x8086, 0x1580, L"Intel XL710 (40G)" }, { 0x8086, 0x1583, L"Intel XL710 (40G QSFP+)" }, { 0x8086, 0x1584, L"Intel XL710 (40G QSFP+)" },
        { 0x8086, 0x1587, L"Intel XL710 (20G)" }, { 0x8086, 0x1588, L"Intel XL710 (20G)" },
        { 0x8086, 0x158a, L"Intel XXV710 (25G)" }, { 0x8086, 0x158b, L"Intel XXV710 (25G SFP28)" }, { 0x8086, 0x0d58, L"Intel XXV710 (25G)" },
        { 0x8086, 0x57ac, L"Intel E610 (10G)" }, { 0x8086, 0x57ae, L"Intel E610 (10G)" }, { 0x8086, 0x57af, L"Intel E610 (10G SFP)" },
        { 0x8086, 0x57b0, L"Intel E610-XT (10G)" }, { 0x8086, 0x57b1, L"Intel E610-AT2 (1G)" }, { 0x8086, 0x57b2, L"Intel E610 (1G SGMII)" },
        { 0x8086, 0x57ad, L"Intel E610 (virtual function)" },
        // Realtek PCIe Ethernet
        { 0x10ec, 0x8168, L"Realtek RTL8111/8168 (1G)" }, { 0x10ec, 0x8161, L"Realtek RTL8111/8168 (1G)" },
        { 0x10ec, 0x8125, L"Realtek RTL8125 (2.5G)" },
        { 0x10ec, 0x8126, L"Realtek RTL8126 (5G)" },
        { 0x10ec, 0x8127, L"Realtek RTL8127 (10G)" },
        // MediaTek Wi-Fi
        { 0x14c3, 0x7663, L"MediaTek MT7663 (Wi-Fi 5)" },
        { 0x14c3, 0x7961, L"MediaTek MT7921 (Wi-Fi 6)" },
        { 0x14c3, 0x7915, L"MediaTek MT7915 (Wi-Fi 6)" }, { 0x14c3, 0x7916, L"MediaTek MT7915 (Wi-Fi 6)" },
        { 0x14c3, 0x7906, L"MediaTek MT7916 (Wi-Fi 6)" },
        { 0x14c3, 0x7902, L"MediaTek MT7902 (Wi-Fi 6E)" },
        { 0x14c3, 0x7922, L"MediaTek MT7922 (Wi-Fi 6E)" },
        { 0x14c3, 0x7925, L"MediaTek MT7925 (Wi-Fi 7)" },
        { 0x14c3, 0x7927, L"MediaTek MT7927 (Wi-Fi 7)" },
        { 0x14c3, 0x7990, L"MediaTek MT7996 (Wi-Fi 7)" }, { 0x14c3, 0x7991, L"MediaTek MT7996 (Wi-Fi 7)" },
        { 0x14c3, 0x7992, L"MediaTek MT7992 (Wi-Fi 7)" }, { 0x14c3, 0x799a, L"MediaTek MT7992 (Wi-Fi 7)" },
        // Realtek Wi-Fi (the database's names say 802.11ax for 6E too, and nothing for some Wi-Fi 4 chips)
        { 0x10ec, 0x8179, L"Realtek RTL8188EE (Wi-Fi 4)" }, { 0x10ec, 0x818b, L"Realtek RTL8192EE (Wi-Fi 4)" },
        { 0x10ec, 0xb723, L"Realtek RTL8723BE (Wi-Fi 4)" }, { 0x10ec, 0xd723, L"Realtek RTL8723DE (Wi-Fi 4)" },
        { 0x10ec, 0x8812, L"Realtek RTL8812AE (Wi-Fi 5)" }, { 0x10ec, 0x8821, L"Realtek RTL8821AE (Wi-Fi 5)" },
        { 0x10ec, 0xb821, L"Realtek RTL8821CE (Wi-Fi 5)" }, { 0x10ec, 0xc821, L"Realtek RTL8821CE (Wi-Fi 5)" },
        { 0x10ec, 0xb822, L"Realtek RTL8822BE (Wi-Fi 5)" }, { 0x10ec, 0xc822, L"Realtek RTL8822CE (Wi-Fi 5)" }, { 0x10ec, 0xc82f, L"Realtek RTL8822CE (Wi-Fi 5)" },
        { 0x10ec, 0x8852, L"Realtek RTL8852AE (Wi-Fi 6)" }, { 0x10ec, 0xa85a, L"Realtek RTL8852AE (Wi-Fi 6)" },
        { 0x10ec, 0xb852, L"Realtek RTL8852BE (Wi-Fi 6)" }, { 0x10ec, 0xb85b, L"Realtek RTL8852BE (Wi-Fi 6)" },
        { 0x10ec, 0x4321, L"Realtek RTL8852BE (Wi-Fi 6)" }, { 0x10ec, 0xb520, L"Realtek RTL8852BE-VT (Wi-Fi 6)" },
        { 0x10ec, 0xb851, L"Realtek RTL8851BE (Wi-Fi 6)" },
        { 0x10ec, 0xc852, L"Realtek RTL8852CE (Wi-Fi 6E)" },
        { 0x10ec, 0x8922, L"Realtek RTL8922AE (Wi-Fi 7)" }, { 0x10ec, 0x892d, L"Realtek RTL8922DE (Wi-Fi 7)" }, { 0x10ec, 0x895d, L"Realtek RTL8922DE (Wi-Fi 7)" },
        // Qualcomm Wi-Fi
        { 0x168c, 0x003e, L"Qualcomm Atheros QCA6174 (Wi-Fi 5)" },
        { 0x168c, 0x0042, L"Qualcomm Atheros QCA9377 (Wi-Fi 5)" },
        { 0x168c, 0x003c, L"Qualcomm Atheros QCA988x (Wi-Fi 5)" },
        { 0x168c, 0x0041, L"Qualcomm Atheros QCA6164 (Wi-Fi 5)" },
        { 0x168c, 0x0036, L"Qualcomm Atheros QCA9565 (Wi-Fi 4)" },
        { 0x17cb, 0x1101, L"Qualcomm QCA6390 (Wi-Fi 6)" },
        { 0x17cb, 0x1112, L"Qualcomm QCC2072 (FastConnect C7700, Wi-Fi 7)" },
        // Qualcomm Atheros Ethernet (Killer E2xxx before Killer moved to Realtek chips)
        { 0x1969, 0x1091, L"Qualcomm Atheros AR8161 (1G)" },
        { 0x1969, 0x10a1, L"Qualcomm Atheros QCA8171 (1G)" },
        { 0x1969, 0x1083, L"Qualcomm Atheros AR8151 (1G)" },
        { 0x1969, 0xe091, L"Qualcomm Atheros (Killer E2200, 1G)" },
        { 0x1969, 0xe0a1, L"Qualcomm Atheros (Killer E2400, 1G)" },
        { 0x1969, 0xe0b1, L"Qualcomm Atheros (Killer E2500, 1G)" },
        // brands on other makers' chips, or families
        { 0x10ec, 0x2600, L"Realtek RTL8111H (Killer E2600, 1G)" },
        { 0x10ec, 0x3000, L"Realtek RTL8125 (Killer E3000, 2.5G)" },
        { 0x10ec, 0x5000, L"Realtek RTL8126 (Killer E5000, 5G)" },
        { 0x17cb, 0x1107, L"Qualcomm QCNCM865 (FastConnect 7800, Wi-Fi 7)" },
        { 0x17cb, 0x1103, L"Qualcomm QCNFA765 (FastConnect 6900, Wi-Fi 6E)" },
        { 0x8086, 0x272b, L"Intel BE200NGW (Wi-Fi 7)" },     // the M.2 card, sold as Killer BE1750x too
        { 0x8086, 0xa840, L"Intel BE200 series (CNVi)" },    // built into the processor, with a CNVi module
        { 0x8086, 0x2725, L"Intel AX210 (Wi-Fi 6E)" },
        { 0x8086, 0x2723, L"Intel AX200 (Wi-Fi 6)" },
        { 0x8086, 0x2526, L"Intel 9260/9560 (Wi-Fi 5)" },
        { 0x8086, 0x24fd, L"Intel 8265 (Wi-Fi 5)" }, { 0x8086, 0x24f3, L"Intel 8260 (Wi-Fi 5)" },
        { 0x8086, 0x095a, L"Intel 7265 (Wi-Fi 5)" }, { 0x8086, 0x095b, L"Intel 7265 (Wi-Fi 5)" },
        { 0x8086, 0x3165, L"Intel 3165 (Wi-Fi 5)" }, { 0x8086, 0x3166, L"Intel 3165 (Wi-Fi 5)" },
        { 0x14c3, 0x0616, L"MediaTek MT7922 (RZ616, Wi-Fi 6E)" },
        { 0x14c3, 0x0608, L"MediaTek MT7921K (RZ608, Wi-Fi 6E)" },
        { 0x14c3, 0x0717, L"MediaTek MT7925 (RZ717, Wi-Fi 7)" },
    };
    for (int i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) if (t[i].v == v && t[i].d == d) return t[i].chip;
    return NULL;
}

// Intel Wi-Fi built into the processor or chipset (CNVi): the PCI id names the platform ("Core Ultra Processors
// (Series 3) CNVi Wi-Fi"), and the companion module plugged into it (BE211, AX211…) is known only from the
// driver's name, as "Intel(R) Wi-Fi 7 BE211 320MHz". Plain "Intel CNVi" if the driver's name doesn't say.
static void cnviText(const wchar_t* desc, wchar_t* out, int cch) {
    static const struct { const wchar_t* model; const wchar_t* text; } t[] = {
        { L"BE213", L"Intel BE213 (CNVio3, Wi-Fi 7)" }, { L"BE211", L"Intel BE211 (CNVio3, Wi-Fi 7)" },
        { L"BE202", L"Intel BE202 (CNVio2, Wi-Fi 7)" }, { L"BE201", L"Intel BE201 (CNVio2, Wi-Fi 7)" },
        { L"AX211", L"Intel AX211 (CNVio2, Wi-Fi 6E)" }, { L"AX203", L"Intel AX203 (CNVio2, Wi-Fi 6)" },
        { L"AX201", L"Intel AX201 (CNVio2, Wi-Fi 6)" }, { L"AX101", L"Intel AX101 (CNVio2, Wi-Fi 6)" },
        { L"9560", L"Intel 9560 (CNVio, Wi-Fi 5)" }, { L"9462", L"Intel 9462 (CNVio, Wi-Fi 5)" }, { L"9461", L"Intel 9461 (CNVio, Wi-Fi 5)" },
    };
    for (int i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) {
        size_t n = wcslen(t[i].model);
        for (const wchar_t* p = desc; (p = wcsstr(p, t[i].model)); p++)
            if ((p == desc || !iswalnum(p[-1])) && !iswalnum(p[n])) { wcopy(out, cch, t[i].text); return; }
    }
    wcopy(out, cch, L"Intel CNVi");
}

// "Marvell AQtion AQC113", "Intel BE200NGW". Empty for virtual adapters.
static void chipsetText(const wchar_t* pnp, const wchar_t* desc, wchar_t* out, int cch) {
    out[0] = 0;
    if (!pnp || !pnp[0]) return;
    wchar_t up[200]; wcopy(up, 200, pnp); _wcsupr(up);
    if (wcsncmp(up, L"PCI\\", 4)) return;
    unsigned v = hexAfter(up, L"VEN_"), d = hexAfter(up, L"DEV_");
    if (v == 0xFFFFFFFFu || d == 0xFFFFFFFFu) return;
    wchar_t vendor[96], model[128] = L"";
    const wchar_t* kv = knownVendor(v);
    if (kv) wcopy(vendor, 96, kv); else dbVendor(v, vendor, 96);
    if (!vendor[0]) swprintf(vendor, 96, L"%04X", v);
    char key[12]; snprintf(key, sizeof(key), "%04x%04x", v, d);
    wchar_t dbName[200];
    const wchar_t* known = knownChip(v, d);
    if (trailingModel(desc, model, 128)) {                       // the driver names the exact module, as BE200NGW
        if (known && wcsstr(known, model)) { wcopy(out, cch, known); return; }   // known too: with its speed / Wi-Fi tag
    }
    else if (known) { wcopy(out, cch, known); return; }
    else if (chipDbFind(key, dbName, 200)) {
        // Wi-Fi built into Intel's chipset: the PCI id names the platform ("Alder Lake-P PCH CNVi WiFi"), not the
        // module (AX211, BE201), which only the driver's own name says
        if (wcsstr(dbName, L"CNVi")) { cnviText(desc, out, cch); return; }
        // Ethernet built into Intel's 400/500-series chipsets: an I219 inside
        if (v == 0x8086 && wcsstr(dbName, L"On-Package") && wcsstr(dbName, L"GbE")) { wcopy(out, cch, L"Intel I219 (1G)"); return; }
        tidyChip(dbName); wcopy(model, 128, dbName);
    }
    if (!model[0]) swprintf(model, 128, L"(%04x:%04x)", v, d);
    // don't say the maker twice, as "Realtek Realtek RTL8125"
    if (!_wcsnicmp(model, vendor, wcslen(vendor))) wcopy(out, cch, model);
    else swprintf(out, cch, L"%s %s", vendor, model);
}

