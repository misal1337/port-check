// The cable test: keeps every link busy for ten seconds while the person moves the cables, and counts
// what goes wrong. Software can't measure a wire, so it looks for what bad ones cause:
//  - USB: the device vanishing, answers that fail or differ, the link coming back slower
//  - USB drives: a large file read twice, straight from the drive, and compared (nothing is written)
//  - displays: the link losing lock, and the monitor's own error counters where they can be read

#define TEST_MS 10000

typedef struct {
    wchar_t key[300], ident[120];
    BOOL done;
    int health;
    wchar_t text[400];
} TestRes;

typedef struct {
    Item it;
    BYTE ref[512]; int refLen;
    ULONG reads, errs, drops, slower, notLocked, linkErrs;
    BOOL gone, errSeen, primed, answered;
    double startG, mbps;
    ULONG64 bytes;
    BOOL readDone, readBad;
} TestDev;

static TestRes g_res[MAX_ITEMS];
static int g_nres;
static CRITICAL_SECTION g_resLock;
static volatile LONG g_testing, g_testStop;
static volatile LONG g_testPhase;              // 1 = moving the cables, 2 = reading drives
static ULONGLONG g_testStart;
static int g_testCount;

static BOOL testResult(const Item* it, TestRes* out) {
    BOOL f = FALSE;
    EnterCriticalSection(&g_resLock);
    for (int i = 0; i < g_nres && !f; i++)
        if (!wcscmp(g_res[i].key, it->key) && !wcscmp(g_res[i].ident, it->ident)) { *out = g_res[i]; f = TRUE; }
    LeaveCriticalSection(&g_resLock);
    return f;
}
static void putResult(const Item* it, int health, const wchar_t* fmt, ...) {
    wchar_t b[400];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 399, fmt, ap);
    va_end(ap);
    b[399] = 0;
    EnterCriticalSection(&g_resLock);
    int i = 0;
    while (i < g_nres && wcscmp(g_res[i].key, it->key)) i++;
    if (i < MAX_ITEMS) {
        if (i == g_nres) g_nres++;
        copyStr(g_res[i].key, it->key, 300);
        copyStr(g_res[i].ident, it->ident, 120);
        g_res[i].done = TRUE;
        g_res[i].health = health;
        copyStr(g_res[i].text, b, 400);
    }
    LeaveCriticalSection(&g_resLock);
}

static int readCfg(HANDLE hub, int port, BYTE* b, int cb) {
    int n = getDesc(hub, port, 2, 0, 0, b, 9);
    if (n < 9) return -1;
    int total = min(b[2] | b[3] << 8, cb);
    n = getDesc(hub, port, 2, 0, 0, b, total);
    return n == total ? n : -1;
}

static void stepUsb(TestDev* t) {
    BYTE b[512];
    ConnEx c;
    HANDLE hub = openHub(t->it.hub);
    if (hub == INVALID_HANDLE_VALUE) { if (!t->gone) { t->gone = TRUE; t->drops++; } return; }
    BOOL here = connInfo(hub, t->it.port, &c) && c.status == 1 && (c.desc[8] | c.desc[9]);
    if (!here) {
        if (!t->gone) { t->gone = TRUE; t->drops++; }
        CloseHandle(hub);
        return;
    }
    if (t->gone) { t->gone = FALSE; t->refLen = 0; }
    double g = linkSpeed(hub, t->it.port, &c, NULL, NULL);
    if (g < t->startG * 0.9) t->slower++;
    int n = readCfg(hub, t->it.port, b, 512);
    t->reads++;
    if (n < 0) {
        Sleep(5);                                    // vanished meanwhile, or a real error?
        if (connInfo(hub, t->it.port, &c) && c.status == 1) t->errs++;
    } else {
        t->answered = TRUE;
        if (!t->refLen) { memcpy(t->ref, b, n); t->refLen = n; }
        else if (n != t->refLen || memcmp(t->ref, b, n)) t->errs++;
    }
    CloseHandle(hub);
}

static void stepDisplay(TestDev* t) {
    Link l;
    if (!readLink(t->it.gdi, t->it.target, t->it.port, &l)) return;
    t->answered = TRUE;
    t->reads++;
    double g = l.kind == 1 ? l.rate * l.lanes : 0;
    if (l.lockKnown && !l.locked) t->notLocked++;
    if (l.errKnown) {
        t->errSeen = TRUE;
        if (t->primed) t->linkErrs += l.errors;      // the first read holds whatever happened before
        t->primed = TRUE;
    }
    if (t->startG <= 0) t->startG = g;
    else if (g < t->startG * 0.9) t->slower++;
}

// ---------- reading a USB drive ----------
static void findDisks(DEVINST d, DEVINST* out, int* n, int depth) {
    DEVINST c;
    if (depth > 6 || CM_Get_Child(&c, d, 0) != CR_SUCCESS) return;
    do {
        wchar_t cls[64];
        if (devStr(c, &PK_Class, cls, 64) && !_wcsicmp(cls, L"DiskDrive") && *n < 8) out[(*n)++] = c;
        findDisks(c, out, n, depth + 1);
    } while (CM_Get_Sibling(&c, c, 0) == CR_SUCCESS);
}
static int diskNumber(const wchar_t* path) {
    HANDLE f = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    STORAGE_DEVICE_NUMBER sn;
    DWORD cb;
    int r = DeviceIoControl(f, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &sn, sizeof sn, &cb, NULL) && sn.DeviceType == FILE_DEVICE_DISK ? (int)sn.DeviceNumber : -1;
    CloseHandle(f);
    return r;
}
static wchar_t driveOf(DEVINST usb) {
    static const GUID GUID_DISK = { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
    DEVINST dk[8];
    int n = 0;
    if (!usb) return 0;
    findDisks(usb, dk, &n, 0);
    if (!n) return 0;
    wchar_t found = 0;
    HDEVINFO di = SetupDiGetClassDevsW(&GUID_DISK, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return 0;
    SP_DEVICE_INTERFACE_DATA id = { sizeof id };
    for (DWORD i = 0; !found && SetupDiEnumDeviceInterfaces(di, NULL, &GUID_DISK, i, &id); i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE b[1024]; } u;
        SP_DEVINFO_DATA dd = { sizeof dd };
        u.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(di, &id, &u.d, sizeof u, NULL, &dd)) continue;
        for (int k = 0; k < n && !found; k++) {
            if (dk[k] != dd.DevInst) continue;
            int num = diskNumber(u.d.DevicePath);
            DWORD mask = GetLogicalDrives();
            for (wchar_t c = 'A'; num >= 0 && c <= 'Z' && !found; c++) {
                wchar_t v[] = { '\\', '\\', '.', '\\', c, ':', 0 }, r[] = { c, ':', '\\', 0 };
                UINT ty = (mask >> (c - 'A')) & 1 ? GetDriveTypeW(r) : 0;
                if ((ty == DRIVE_FIXED || ty == DRIVE_REMOVABLE) && diskNumber(v) == num) found = c;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(di);
    return found;
}
static void biggestFile(const wchar_t* dir, int depth, int* budget, wchar_t* best, ULONG64* size) {
    wchar_t p[600];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, 599, L"%ls\\*", dir);
    p[599] = 0;
    HANDLE h = FindFirstFileExW(p, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == '.' || --*budget < 0 || g_testStop) continue;
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE)) continue;
        if (_snwprintf(p, 599, L"%ls\\%ls", dir, fd.cFileName) < 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 3) biggestFile(p, depth + 1, budget, best, size); continue; }
        ULONG64 s = (ULONG64)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        if (s > *size) { *size = s; copyStr(best, p, 600); }
    } while (*budget >= 0 && FindNextFileW(h, &fd));
    FindClose(h);
}
static ULONG64 mixHash(ULONG64 h, const BYTE* b, DWORD n) {
    const ULONG64* p = (const ULONG64*)b;
    for (DWORD i = 0; i < n / 8; i++) { h ^= p[i]; h *= 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
    return h;
}
static void readDrive(TestDev* t) {
    wchar_t c = driveOf(t->it.devinst), root[] = { c, ':', 0 }, best[600] = L"";
    ULONG64 size = 0, hash[2] = { 0 }, len[2] = { 0 };
    int budget = 6000;
    if (!c) return;
    biggestFile(root, 0, &budget, best, &size);
    if (size < 16 << 20) return;                          // nothing large enough to say anything
    const DWORD CH = 4 << 20;
    BYTE* buf = VirtualAlloc(NULL, CH, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) return;
    ULONG64 want = min(size & ~(ULONG64)(CH - 1), (ULONG64)512 << 20);
    if (!want) want = 16 << 20;
    BOOL ok = TRUE;
    for (int pass = 0; pass < 2 && ok && !g_testStop; pass++) {
        // not shared for writing: nothing can change the file between the two passes' reads unnoticed
        HANDLE f = CreateFileW(best, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (f == INVALID_HANDLE_VALUE) { VirtualFree(buf, 0, MEM_RELEASE); return; }
        LARGE_INTEGER q0, q1, fq;
        QueryPerformanceFrequency(&fq);
        QueryPerformanceCounter(&q0);
        double sec = 0;
        while (len[pass] < want && !g_testStop) {
            DWORD n = 0;
            if (!ReadFile(f, buf, CH, &n, NULL) || !n) { ok = FALSE; break; }
            hash[pass] = mixHash(hash[pass], buf, n);
            len[pass] += n;
            QueryPerformanceCounter(&q1);
            sec = (double)(q1.QuadPart - q0.QuadPart) / fq.QuadPart;
            if (pass == 0 && sec > 6) want = len[0];      // slow drive: compare what fits in six seconds
        }
        if (pass == 0 && sec > 0) t->mbps = len[0] / sec / 1e6;
        CloseHandle(f);
    }
    VirtualFree(buf, 0, MEM_RELEASE);
    if (g_testStop) return;
    t->readDone = TRUE;
    t->bytes = len[0];
    t->readBad = !ok || len[0] != len[1] || hash[0] != hash[1];
}

static void judge(TestDev* t) {
    const Item* it = &t->it;
    if (it->sect == SEC_USB) {
        wchar_t extra[160] = L"";
        if (t->readDone && !t->readBad) _snwprintf(extra, 159, L" Read %.0f MB twice at %.0f MB/s, identical.", t->bytes / 1e6, t->mbps);
        if (t->drops) putResult(it, H_BAD, L"Lost the connection %lu time%ls during the test. If you didn't unplug it, the cable or the connector is bad.", t->drops, t->drops == 1 ? L"" : L"s");
        else if (t->readDone && t->readBad) putResult(it, H_BAD, L"Reading the drive failed or gave different data the second time. Try another cable, and back up the drive.");
        else if (t->slower) putResult(it, H_BAD, L"The link fell back to a slower speed during the test. The cable or the connector is bad.");
        else if (!t->answered) putResult(it, H_WARN, L"The device didn't answer the test. Unplug it, plug it back in and test again.");
        else if (t->errs) putResult(it, t->errs * 50 > t->reads ? H_BAD : H_WARN, L"%lu of %lu test reads failed. Try another cable.%ls", t->errs, t->reads, extra);
        else putResult(it, H_OK, L"Passed: %lu reads, no errors or dropouts.%ls", t->reads, extra);
    } else {
        if (!t->answered) putResult(it, H_NOTE, L"This connection doesn't share its link status, so the cable can't be tested here.");
        else if (t->notLocked) putResult(it, H_BAD, L"The monitor lost the signal's lock during the test. Reseat or replace the cable.");
        else if (t->slower) putResult(it, H_BAD, L"The link fell back to a slower speed during the test. Reseat or replace the cable.");
        else if (t->linkErrs) putResult(it, t->linkErrs > 100 ? H_BAD : H_WARN, L"The monitor counted %lu link errors during the test. Try another cable.", t->linkErrs);
        else if (t->errSeen) putResult(it, H_OK, L"Passed: the link held its speed and the monitor counted no errors.");
        else putResult(it, H_OK, L"Passed: the link held its speed. This monitor connection has no error counter to read.");
    }
}

typedef struct { int n; HWND notify; UINT msg; int ms; TestDev d[1]; } TestJob;

static DWORD WINAPI testThread(LPVOID p) {
    TestJob* j = p;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ULONGLONG t0 = GetTickCount64(), nextDisp = 0;
    InterlockedExchange(&g_testPhase, 1);
    for (int i = 0; i < j->n; i++) j->d[i].startG = j->d[i].it.sect == SEC_USB ? j->d[i].it.gbps : 0;
    while (GetTickCount64() - t0 < (ULONGLONG)j->ms && !g_testStop) {
        BOOL disp = GetTickCount64() >= nextDisp;
        if (disp) nextDisp = GetTickCount64() + 500;
        for (int i = 0; i < j->n && !g_testStop; i++) {
            if (j->d[i].it.sect == SEC_USB) stepUsb(&j->d[i]);
            else if (disp) stepDisplay(&j->d[i]);
        }
        Sleep(2);
    }
    InterlockedExchange(&g_testPhase, 2);
    for (int i = 0; i < j->n && !g_testStop; i++) if (j->d[i].it.sect == SEC_USB && !j->d[i].gone) readDrive(&j->d[i]);
    if (!g_testStop) for (int i = 0; i < j->n; i++) judge(&j->d[i]);
    InterlockedExchange(&g_testing, 0);
    if (j->notify) PostMessageW(j->notify, j->msg, 0, 0);
    free(j);
    CoUninitialize();
    return 0;
}

// Tests every testable item, or only the one with this key.
static BOOL startTest(const Scan* s, const wchar_t* only, HWND notify, UINT msg, int ms) {
    if (g_testing) return FALSE;
    TestJob* j = calloc(1, sizeof(TestJob) + sizeof(TestDev) * s->n);
    if (!j) return FALSE;
    for (int i = 0; i < s->n; i++)
        if (s->it[i].testable && (!only || !wcscmp(only, s->it[i].key))) j->d[j->n++].it = s->it[i];
    if (!j->n) { free(j); return FALSE; }
    j->notify = notify; j->msg = msg; j->ms = ms;
    g_testCount = j->n;
    g_testStart = GetTickCount64();
    InterlockedExchange(&g_testStop, 0);
    InterlockedExchange(&g_testing, 1);
    HANDLE h = CreateThread(NULL, 0, testThread, j, 0, NULL);
    if (!h) { InterlockedExchange(&g_testing, 0); free(j); return FALSE; }
    CloseHandle(h);
    return TRUE;
}
