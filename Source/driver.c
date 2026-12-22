// Apple's device driver for iPhones and iPads (Apple Mobile Device Support, the part of iTunes that talks to them),
// installed on its own when asked: downloaded from Apple, compared with the fingerprint below, then run by Windows
// Installer, which asks for administrator rights.
#define DRV_URL L"https://swcdn.apple.com/content/downloads/20/49/047-76422/qcw2a7028lr8yp4rdkrfyzkvlhi9q1gg2g/AppleMobileDeviceSupport64.msi"
#define DRV_SHA "b60533fb54e7bd81ffc52d99678a9cce04e58cb54a76281bd7b1309f20d360e9"       // version 19.4.0.10
enum { DRV_IDLE, DRV_LOADING, DRV_INSTALLING };
static volatile LONG g_drv;
static wchar_t g_drvMsg[200];
typedef struct { HWND h; UINT note; } DrvJob;

static DWORD WINAPI drvThread(LPVOID p) {
    DrvJob j = *(DrvJob*)p;
    free(p);
    wchar_t dir[MAX_PATH], f[MAX_PATH + 40], args[1000];
    char hex[65] = "";
    DWORD code = 1;
    GetTempPathW(MAX_PATH, dir);
    _snwprintf(f, MAX_PATH + 39, L"%lsPortCheck-AppleDriver-%lu.msi", dir, GetCurrentProcessId()); f[MAX_PATH + 39] = 0;
    _snwprintf(args, 999, L"--fail --max-time 600 -o \"%ls\" \"%ls\"", f, DRV_URL); args[999] = 0;
    free(runCurl(args, &code));
    // held open without write sharing: what is installed is what was checked
    HANDLE hold = code ? INVALID_HANDLE_VALUE : CreateFileW(f, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hold == INVALID_HANDLE_VALUE) wcscpy(g_drvMsg, L"The driver couldn't be downloaded from Apple. Installing iTunes from apple.com also brings it.");
    else if (!fileSha256(f, hex) || strcmp(hex, DRV_SHA)) wcscpy(g_drvMsg, L"The download isn't the driver this app knows, so it wasn't installed. Installing iTunes from apple.com also brings it.");
    else {
        InterlockedExchange(&g_drv, DRV_INSTALLING);
        InvalidateRect(j.h, NULL, FALSE);
        wchar_t exe[MAX_PATH];
        GetSystemDirectoryW(exe, MAX_PATH - 14);
        wcscat(exe, L"\\msiexec.exe");
        _snwprintf(args, 999, L"/i \"%ls\" /passive /norestart", f); args[999] = 0;
        SHELLEXECUTEINFOW si = { sizeof si };
        si.fMask = SEE_MASK_NOCLOSEPROCESS;
        si.hwnd = j.h; si.lpVerb = L"runas"; si.lpFile = exe; si.lpParameters = args; si.nShow = SW_SHOWNORMAL;
        code = ERROR_CANCELLED;
#ifndef TEST_NO_DRIVER
        if (ShellExecuteExW(&si) && si.hProcess) { WaitForSingleObject(si.hProcess, INFINITE); GetExitCodeProcess(si.hProcess, &code); CloseHandle(si.hProcess); }
#endif
        if (code == 0) wcscpy(g_drvMsg, L"Apple's driver is installed. If the phone asks, tap Trust.");
        else if (code == ERROR_SUCCESS_REBOOT_REQUIRED) wcscpy(g_drvMsg, L"Apple's driver is installed. Restart the PC to finish.");
        else if (code == ERROR_CANCELLED || code == ERROR_INSTALL_USEREXIT) wcscpy(g_drvMsg, L"Cancelled. Nothing was installed.");
        else _snwprintf(g_drvMsg, 199, L"Windows couldn't install the driver (error %lu).", code);
    }
    if (hold != INVALID_HANDLE_VALUE) CloseHandle(hold);
    DeleteFileW(f);
    InterlockedExchange(&g_drv, DRV_IDLE);
    PostMessageW(j.h, j.note, 0, 0);
    return 0;
}
static void drvStart(HWND h, UINT note) {
    if (g_drv) return;
    DrvJob* j = malloc(sizeof *j);
    if (!j) return;
    *j = (DrvJob){ h, note };
    g_drv = DRV_LOADING;
    HANDLE t = CreateThread(NULL, 0, drvThread, j, 0, NULL);
    if (t) CloseHandle(t); else { free(j); g_drv = DRV_IDLE; }
}
