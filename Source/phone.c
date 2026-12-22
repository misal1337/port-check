// What an iPhone or iPad says about its charging (the current and voltage arriving over the cable), its battery and
// who made its battery and screen. Read through
// Apple's own MobileDevice.dll (installed with iTunes or Apple's driver), only from a device that already trusts
// this PC; it asks to be trusted only when the button for that is pressed. Nothing on it is written or changed. One thread keeps the list of devices and asks each every 5 s.
#include "models.h"
typedef const void* CF;
typedef struct { wchar_t id[64]; void* dev; int state; int mA, mV, batMA, percent, charging, design, nominal, cycles; wchar_t batSerial[40], batName[40], panel[40], model[64], modelId[24], number[16]; } Phone;
enum { PH_NEW, PH_OK, PH_UNTRUSTED, PH_FAILED };
#define MAX_PHONES 8
enum { ACT_NONE, ACT_DRIVER, ACT_TRUST };                 // the button a phone's row offers
#ifdef TEST_NO_DRIVER
#define AMDS_KEY L"SOFTWARE\\Port Check test: no driver"
#else
#define AMDS_KEY L"SOFTWARE\\Apple Inc.\\Apple Mobile Device Support"
#endif
static Phone g_phone[MAX_PHONES]; static int g_nphone;     // under g_phoneLock
static CRITICAL_SECTION g_phoneLock;
static volatile LONG64 g_pairUntil;
static volatile LONG g_phoneNoDll, g_phoneRound;
static HWND g_phoneWnd; static UINT g_phoneNote;

#define CF_FUNCS(X) X(CF, CFStringCreateWithCString, (CF, const char*, UINT32)) X(BYTE, CFStringGetCString, (CF, char*, INT64, UINT32)) \
    X(CF, CFDictionaryCreateMutable, (CF, INT64, const void*, const void*)) X(void, CFDictionarySetValue, (CF, CF, CF)) X(CF, CFDictionaryGetValue, (CF, CF)) \
    X(ULONG, CFGetTypeID, (CF)) X(ULONG, CFDictionaryGetTypeID, (void)) X(ULONG, CFNumberGetTypeID, (void)) X(ULONG, CFBooleanGetTypeID, (void)) \
    X(BYTE, CFNumberGetValue, (CF, INT64, void*)) X(BYTE, CFBooleanGetValue, (CF)) X(int, CFRunLoopRunInMode, (CF, double, BYTE)) X(void, CFRelease, (CF)) \
    X(CF, CFRetain, (CF)) X(ULONG, CFStringGetTypeID, (void)) X(ULONG, CFDataGetTypeID, (void)) X(const BYTE*, CFDataGetBytePtr, (CF)) X(INT64, CFDataGetLength, (CF))
#define MD_FUNCS(X) X(int, AMDeviceNotificationSubscribe, (void*, UINT32, UINT32, void*, void**)) \
    X(CF, AMDeviceCopyDeviceIdentifier, (void*)) X(CF, AMDeviceCopyValue, (void*, CF, CF)) X(int, AMDeviceGetInterfaceType, (void*)) X(int, AMDeviceConnect, (void*)) X(int, AMDeviceDisconnect, (void*)) \
    X(int, AMDeviceIsPaired, (void*)) X(int, AMDevicePair, (void*)) X(int, AMDeviceValidatePairing, (void*)) X(int, AMDeviceStartSession, (void*)) X(int, AMDeviceStopSession, (void*)) \
    X(int, AMDeviceSecureStartService, (void*, CF, CF, void**)) X(int, AMDServiceConnectionSendMessage, (void*, CF, INT64)) \
    X(int, AMDServiceConnectionReceiveMessage, (void*, CF*, void*)) X(void, AMDServiceConnectionInvalidate, (void*))
#define DECL(r, n, a) static r (*p##n) a;
CF_FUNCS(DECL) MD_FUNCS(DECL)

static CF cfs(const char* s) { return pCFStringCreateWithCString(NULL, s, 0x08000100); }
static CF cfGet(CF d, const char* key) {               // from a dictionary, NULL-safe
    if (!d || pCFGetTypeID(d) != pCFDictionaryGetTypeID()) return NULL;
    CF k = cfs(key), v = pCFDictionaryGetValue(d, k);
    pCFRelease(k);
    return v;
}
static int cfInt(CF d, const char* key, int def) {
    CF v = cfGet(d, key);
    INT64 n = 0;
    if (v && pCFGetTypeID(v) == pCFNumberGetTypeID() && pCFNumberGetValue(v, 4, &n)) return (int)n;
    if (v && pCFGetTypeID(v) == pCFBooleanGetTypeID()) return pCFBooleanGetValue(v);
    return def;
}
static void cfPut(CF d, const char* key, const char* val) { CF k = cfs(key), v = cfs(val); pCFDictionarySetValue(d, k, v); pCFRelease(k); pCFRelease(v); }

// Text or bytes as a serial number: up to the first character that can't be part of one ("+", a zero byte).
static void cfSerial(CF v, wchar_t* out, int cch) {
    char s[512] = "";
    out[0] = 0;
    if (!v) return;
    if (pCFGetTypeID(v) == pCFStringGetTypeID()) pCFStringGetCString(v, s, sizeof s, 0x08000100);
    else if (pCFGetTypeID(v) == pCFDataGetTypeID()) memcpy(s, pCFDataGetBytePtr(v), (size_t)min(pCFDataGetLength(v), (INT64)sizeof s - 1));
    int n = 0;
    while (n < cch - 1 && ((s[n] >= '0' && s[n] <= '9') || (s[n] >= 'A' && s[n] <= 'Z'))) { out[n] = s[n]; n++; }
    out[n] = 0;
}

static void cfText(CF v, wchar_t* out, int cch) {       // text, or bytes up to the first zero
    char s[256] = "";
    if (v && pCFGetTypeID(v) == pCFStringGetTypeID()) pCFStringGetCString(v, s, sizeof s, 0x08000100);
    else if (v && pCFGetTypeID(v) == pCFDataGetTypeID()) memcpy(s, pCFDataGetBytePtr(v), (size_t)min(pCFDataGetLength(v), (INT64)sizeof s - 1));
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cch)) out[cch - 1] = 0;
    trimStr(out);
}
static const wchar_t* modelName(const wchar_t* id) {
    for (int i = 0; g_models[i][0]; i++) if (!wcscmp(g_models[i][0], id)) return g_models[i][1];
    return L"";
}

// Who made it, by the first letters of its serial number. Apple doesn't publish these: they are what repairers and
// owners have collected. Batteries: the maker of the pack, by the two letters coconutBattery goes by; D8, W0, C0, 9G
// and F5 were checked against Macs, whose batteries also name their maker. The first match counts.
typedef struct { const wchar_t *code, *maker; } Maker;
static const Maker g_screens[] = {
    { L"G9N", L"Samsung" }, { L"G9Q", L"Samsung" }, { L"GVC", L"LG" }, { L"G9P", L"Samsung" }, { L"GH", L"LG" },
    { L"G9L", L"Samsung" }, { L"GVE", L"LG" }, { L"GVH", L"LG" },
    { L"J5V", L"BOE" }, { L"JLN", L"BOE" }, { L"B02", L"BOE" }, { L"B03", L"BOE" },
    { L"DTP", L"LG" }, { L"C3F", L"LG" }, { L"DKH", L"Sharp" }, { L"COV", L"Sharp" },      // LCD, up to the iPhone 11
    { L"FVQ", L"Japan Display" }, { L"F7C", L"Japan Display" }, { L"C11", L"Japan Display" }, { NULL, NULL } };
static const Maker g_batteries[] = {
    { L"F9G", L"Simplo" }, { L"F9Y", L"Simplo" }, { L"FG", L"Simplo" }, { L"D8", L"Simplo" }, { L"D9", L"Simplo" }, { L"W0", L"Simplo" },
    { L"F8", L"Sunwoda" }, { L"64", L"Sunwoda" }, { L"77", L"Sunwoda" }, { L"79", L"Sunwoda" }, { L"LM", L"Sunwoda" }, { L"YS", L"Sunwoda" },
    { L"F5", L"Desay" }, { L"43", L"Desay" }, { L"FD", L"Desay" }, { L"FU", L"Desay" }, { L"LD", L"Desay" }, { L"LY", L"Desay" }, { L"RE", L"Desay" }, { L"ZP", L"Desay" },
    { L"C0", L"Dynapack" }, { L"9G", L"Dynapack" }, { L"DP", L"Dynapack" },
    { L"AC", L"ATL" }, { L"AE", L"ATL" }, { L"AF", L"ATL" }, { L"AX", L"ATL" }, { L"AZ", L"ATL" }, { L"YF", L"ATL" },
    { L"DV", L"Huapu" }, { L"HH", L"Huapu" }, { L"HT", L"Huapu" },
    { L"FX", L"Sony" }, { L"RD", L"Sony" }, { L"YG", L"Sony" }, { L"YV", L"Sony" }, { L"YW", L"Sony" },
    { L"LZ", L"Samsung SDI" }, { L"SB", L"Samsung SDI" }, { L"ST", L"Samsung SDI" }, { L"LN", L"LG Chem" }, { L"YH", L"LG Chem" },
    { L"TP", L"Lishen" }, { L"FQ", L"NVT" }, { NULL, NULL } };
static const Maker g_batteryNames[] = {                // what some batteries say themselves
    { L"SMP", L"Simplo" }, { L"SWD", L"Sunwoda" }, { L"DSY", L"Desay" }, { L"DP", L"Dynapack" }, { L"DYN", L"Dynapack" }, { L"ATL", L"ATL" },
    { L"LG", L"LG Chem" }, { L"SDI", L"Samsung SDI" }, { L"SONY", L"Sony" }, { NULL, NULL } };
static const Maker* makerOf(const Maker* m, const wchar_t* serial) {
    for (; m->code; m++) if (!wcsncmp(serial, m->code, wcslen(m->code))) return m;
    return NULL;
}
static void partRows(Item* it, const wchar_t* batName, const wchar_t* batSerial, const wchar_t* panel) {
    const Maker *b = makerOf(g_batteryNames, batName), *s = makerOf(g_screens, panel);
    if (!b) b = makerOf(g_batteries, batSerial);
    if (b || batSerial[0]) kvSet(it, L"Battery maker", L"%ls", b ? b->maker : L"Unknown");
    if (batSerial[0]) kvSet(it, L"Battery serial", L"%ls", batSerial);
    if (panel[0]) {
        kvSet(it, L"Screen maker", L"%ls", s ? s->maker : L"Unknown");
        kvSet(it, L"Screen serial", L"%ls", panel);
    }
}

// One question to the device's registry; the answer is to be released.
static CF registry(void* svc, const char* by, const char* name) {
    HMODULE cf = GetModuleHandleW(L"CoreFoundation.dll");
    CF q = pCFDictionaryCreateMutable(NULL, 0, GetProcAddress(cf, "kCFTypeDictionaryKeyCallBacks"), GetProcAddress(cf, "kCFTypeDictionaryValueCallBacks")), r = NULL;
    cfPut(q, "Request", "IORegistry");
    cfPut(q, by, name);
    if (pAMDServiceConnectionSendMessage(svc, q, 100) || pAMDServiceConnectionReceiveMessage(svc, &r, NULL)) r = NULL;
    pCFRelease(q);
    return r;
}
static CF either(CF b, const char* key) { CF v = cfGet(b, key); return v ? v : cfGet(cfGet(b, "BatteryData"), key); }
static CF entry(CF r) { return cfGet(cfGet(r, "Diagnostics"), "IORegistry"); }

static void phoneRead(Phone* p) {
    p->state = PH_FAILED;
    if (pAMDeviceConnect(p->dev)) return;
    if (!p->modelId[0]) {                              // the model ID is told to any PC, trusted or not
        CF k = cfs("ProductType"), v = pAMDeviceCopyValue(p->dev, NULL, k);
        cfText(v, p->modelId, 24);
        if (v) pCFRelease(v);
        pCFRelease(k);
        copyStr(p->model, modelName(p->modelId), 64);
    }
    BOOL ask = GetTickCount64() < (ULONGLONG)g_pairUntil;     // asked again and again until Trust was tapped
    if ((pAMDeviceIsPaired(p->dev) != 1 && !(ask && !pAMDevicePair(p->dev))) || pAMDeviceValidatePairing(p->dev)) p->state = PH_UNTRUSTED;
    else if (!pAMDeviceStartSession(p->dev)) {
        void* svc = NULL;
        CF name = cfs("com.apple.mobile.diagnostics_relay"), r = NULL;
        if (!pAMDeviceSecureStartService(p->dev, name, NULL, &svc) && svc) {
            if ((r = registry(svc, "EntryClass", "IOPMPowerSource"))) {
                CF b = entry(r), t = cfGet(b, "PowerTelemetryData");
                if (b) {
                    p->state = PH_OK;
                    p->mA = cfInt(t, "SystemCurrentIn", 0);
                    p->mV = cfInt(t, "SystemVoltageIn", 0);
                    p->batMA = cfInt(b, "InstantAmperage", 0);
                    p->percent = cfInt(b, "CurrentCapacity", -1);
                    p->charging = cfInt(b, "IsCharging", 0);
                    p->design = cfInt(b, "DesignCapacity", cfInt(cfGet(b, "BatteryData"), "DesignCapacity", 0));
                    p->nominal = cfInt(b, "NominalChargeCapacity", cfInt(cfGet(b, "BatteryData"), "NominalChargeCapacity", 0));
                    if (!p->nominal) p->nominal = cfInt(b, "AppleRawMaxCapacity", 0);   // older iOS
                    p->cycles = cfInt(b, "CycleCount", cfInt(cfGet(b, "BatteryData"), "CycleCount", -1));
                    cfSerial(either(b, "Serial"), p->batSerial, 40);
                    if (!p->batSerial[0]) cfSerial(either(b, "BatterySerialNumber"), p->batSerial, 40);      // older iOS
                    cfSerial(either(b, "Manufacturer"), p->batName, 40);
                }
                pCFRelease(r);
            }
            if (p->state == PH_OK && !p->number[0]) {      // its own name for itself beats the list
                wchar_t own[64] = L"";
                if ((r = registry(svc, "EntryName", "product"))) { cfText(cfGet(entry(r), "product-name"), own, 64); pCFRelease(r); }
                if (own[0]) copyStr(p->model, own, 64);
                if ((r = registry(svc, "EntryName", "device-tree"))) { cfText(cfGet(entry(r), "regulatory-model-number"), p->number, 16); pCFRelease(r); }
                if (!p->number[0]) wcscpy(p->number, L"-");
            }
            if (p->state == PH_OK && !p->panel[0]) {       // the screen doesn't change: asked until it answered once
                if ((r = registry(svc, "EntryClass", "IOMobileFramebuffer"))) { cfSerial(cfGet(entry(r), "Panel_ID"), p->panel, 40); pCFRelease(r); }
                static const char* const at[] = { "product", "disp0", "lcd", "backlight" };      // older models: in the device tree
                for (int i = 0; i < 4 && !p->panel[0]; i++) if ((r = registry(svc, "EntryName", at[i]))) { cfSerial(cfGet(entry(r), "raw-panel-serial-number"), p->panel, 40); pCFRelease(r); }
            }
            pAMDServiceConnectionInvalidate(svc);
            pCFRelease(svc);
        }
        pCFRelease(name);
        pAMDeviceStopSession(p->dev);
    }
    pAMDeviceDisconnect(p->dev);
}

static void phoneEvent(void** info, void* ctx) {       // on the phone thread, from its run loop
    (void)ctx;
    void* dev = info[0];
    UINT32 what = *(UINT32*)(info + 1);
    EnterCriticalSection(&g_phoneLock);
    int i = 0;
    while (i < g_nphone && g_phone[i].dev != dev) i++;
    if (what == 1 && i == g_nphone && i < MAX_PHONES && pAMDeviceGetInterfaceType(dev) == 1) {     // 1: over USB, not Wi-Fi
        Phone* p = &g_phone[g_nphone++];
        memset(p, 0, sizeof *p);
        p->dev = (void*)pCFRetain(dev);
        CF id = pAMDeviceCopyDeviceIdentifier(dev);
        char s[64] = "";
        if (id) { pCFStringGetCString(id, s, 64, 0x08000100); pCFRelease(id); }
        int n = 0;
        for (char* c = s; *c; c++) if (*c != '-') p->id[n++] = *c;     // the USB serial number is the same, without the dash
    } else if (what == 2 && i < g_nphone) { pCFRelease(dev); g_phone[i] = g_phone[--g_nphone]; }
    LeaveCriticalSection(&g_phoneLock);
}

static CF* phoneLoad(void) {
    wchar_t dir[MAX_PATH] = L"", f[MAX_PATH + 24];
    DWORD cb = sizeof dir;
    static HMODULE cf, md;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, AMDS_KEY, L"InstallDir", RRF_RT_REG_SZ, NULL, dir, &cb) == ERROR_SUCCESS) {
        DWORD how = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
        PathAddBackslashW(dir);
        _snwprintf(f, MAX_PATH + 23, L"%lsCoreFoundation.dll", dir); cf = LoadLibraryExW(f, NULL, how);
        _snwprintf(f, MAX_PATH + 23, L"%lsMobileDevice.dll", dir); if (cf) md = LoadLibraryExW(f, NULL, how);
    }
    BOOL ok = cf && md;
    #define LOADCF(r, n, a) ok = ok && (p##n = (void*)GetProcAddress(cf, #n));
    #define LOADMD(r, n, a) ok = ok && (p##n = (void*)GetProcAddress(md, #n));
    CF_FUNCS(LOADCF) MD_FUNCS(LOADMD)
    CF* mode = ok ? (CF*)GetProcAddress(cf, "kCFRunLoopDefaultMode") : NULL;
    void* note;
    return mode && !pAMDeviceNotificationSubscribe(phoneEvent, 0, 0, NULL, &note) ? mode : NULL;
}
static DWORD WINAPI phoneThread(LPVOID arg) {
    (void)arg;
    CF* mode;
    while (!(mode = phoneLoad())) {                    // no driver yet: it may be installed while the app is open
        if (!InterlockedExchange(&g_phoneNoDll, 1) && g_phoneWnd) PostMessageW(g_phoneWnd, g_phoneNote, 0, 0);
        Sleep(2000);
    }
    InterlockedExchange(&g_phoneNoDll, 0);
    for (ULONGLONG next = GetTickCount64() + 300; ; ) {
        ULONGLONG t0 = GetTickCount64();
        pCFRunLoopRunInMode(*mode, .1, 0);
        if (GetTickCount64() - t0 < 50) Sleep(100);    // the loop returns at once when it has nothing to wait for
        BOOL fresh = FALSE;
        for (int i = 0; i < g_nphone; i++) if (g_phone[i].state == PH_NEW) fresh = TRUE;
        if (GetTickCount64() < next || (!fresh && g_phoneWnd && IsIconic(g_phoneWnd))) continue;
        for (int i = 0; i < g_nphone; i++) {           // only this thread adds or removes devices
            Phone p = g_phone[i];
            phoneRead(&p);
            EnterCriticalSection(&g_phoneLock);
            g_phone[i] = p;
            LeaveCriticalSection(&g_phoneLock);
        }
        InterlockedIncrement(&g_phoneRound);
        if (g_nphone && g_phoneWnd) PostMessageW(g_phoneWnd, g_phoneNote, 0, 0);
        next = GetTickCount64() + (fresh || !g_nphone || GetTickCount64() < (ULONGLONG)g_pairUntil ? 1000 : 5000);
    }
}
static void phoneStart(HWND h, UINT note) {
    g_phoneWnd = h; g_phoneNote = note;
    HANDLE t = CreateThread(NULL, 0, phoneThread, NULL, 0, NULL);
    if (t) CloseHandle(t); else g_phoneNoDll = 1;
}

static void phoneText(const Phone* p, Item* it) {      // the readings as rows of the device's details
    it->power[0] = 0;
    it->act = ACT_NONE;
    if (p->model[0]) copyStr(it->name, p->model, 128);
    if (p->modelId[0]) kvSet(it, L"Model", p->number[0] && p->number[0] != '-' ? L"%ls, %ls" : L"%ls", p->modelId, p->number);
    if (p->state == PH_UNTRUSTED) { BOOL asked = GetTickCount64() < (ULONGLONG)g_pairUntil; it->act = asked ? ACT_NONE : ACT_TRUST; kvSet(it, L"Charging", asked ? L"Unlock the device, tap Trust and enter its passcode" : L"Shown once the device trusts this PC"); return; }
    if (p->state == PH_FAILED) { kvSet(it, L"Charging", L"The device didn't answer"); return; }
    if (p->state != PH_OK) return;
    if (p->mA > 0 && p->mV > 0) {
        _snwprintf(it->power, 47, L"%.2f A", p->mA / 1000.);
        kvSet(it, L"Charging", L"%.2f A at %.2f V (%.1f W) arriving over the cable", p->mA / 1000., p->mV / 1000., p->mA / 1000. * p->mV / 1000.);
    } else kvSet(it, L"Charging", p->charging ? L"Yes. This model doesn't say how much arrives over the cable" : L"Taking no power from the port right now");
    wchar_t pc[16] = L"";
    if (p->percent >= 0) _snwprintf(pc, 15, L"%d%%, ", p->percent);
    if (p->batMA > 0) kvSet(it, L"Battery", L"%lsfilling at %.2f A", pc, p->batMA / 1000.);
    else if (p->batMA < 0) kvSet(it, L"Battery", L"%lsdraining at %.2f A", pc, -p->batMA / 1000.);
    else kvSet(it, L"Battery", L"%lsneither filling nor draining", pc);
    if (p->design > 0 && p->nominal > 0) {
        wchar_t cy[40] = L"";
        if (p->cycles >= 0) _snwprintf(cy, 39, L", %d charge cycle%ls", p->cycles, p->cycles == 1 ? L"" : L"s");
        kvSet(it, L"Battery health", L"%d%%: holds %d mAh, designed for %d%ls", (int)(p->nominal * 100. / p->design + .5), p->nominal, p->design, cy);
    }
    partRows(it, p->batName, p->batSerial, p->panel);
    if (p->panel[0]) kvSet(it, L"Screen serial", L"%ls", p->panel);
}
static void phoneApply(Scan* s) {
    for (int i = 0; s && i < s->n; i++) {
        Item* it = &s->it[i];
        if (it->sect != SEC_USB || _wcsnicmp(it->ident, L"05AC:12A", 8)) continue;     // iPhone, iPad, iPod
        const wchar_t* serial = wcsrchr(it->ident, ':') + 1;
        if (g_phoneNoDll) { it->act = ACT_DRIVER; kvSet(it, L"Charging", L"Charging, battery and screen details need Apple's driver"); continue; }
        EnterCriticalSection(&g_phoneLock);
        for (int k = 0; k < g_nphone; k++) if (*serial && !_wcsicmp(g_phone[k].id, serial)) phoneText(&g_phone[k], it);
        LeaveCriticalSection(&g_phoneLock);
    }
}
