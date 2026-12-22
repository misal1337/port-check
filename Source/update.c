// Updates, only when the person asks: the button looks up the newest release on GitHub; "Install update" downloads
// it, checks it against the SHA-256 GitHub publishes for the file, puts it in place of this exe (this one is renamed
// to .old, which Windows allows while it runs) and starts it.
#include <bcrypt.h>
#ifndef UPD_API
#define UPD_API   L"https://api.github.com/repos/misal1337/port-check"
#endif
#define UPD_PAGE  L"https://github.com/misal1337/port-check/releases/latest"
#define UPD_ASSET "Port.Check.exe"                     // GitHub turns the space in the name into a dot

enum { UPD_IDLE, UPD_CHECKING, UPD_NONE, UPD_CURRENT, UPD_AVAILABLE, UPD_DOWNLOADING, UPD_FAILED };
static volatile LONG g_upd = UPD_IDLE;
static wchar_t g_updTag[32], g_updUrl[400], g_updMsg[300];
static char g_updSha[65];
static HWND g_updWnd; static UINT g_updNote;

// Runs Windows' own curl.exe, hidden; what it printed (to be freed), or NULL.
static char* runCurl(const wchar_t* args, DWORD* code) {
    wchar_t exe[MAX_PATH], cmd[1600];
    GetSystemDirectoryW(exe, MAX_PATH - 12);
    wcscat(exe, L"\\curl.exe");
    int c = _snwprintf(cmd, 1600, L"\"%ls\" -s -L -A \"Port Check\" --connect-timeout 8 %ls", exe, args);
    if (c < 0 || c >= 1600) return NULL;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return NULL;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    PROCESS_INFORMATION pi;
    BOOL ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); return NULL; }
    CloseHandle(pi.hThread);
    size_t cap = 1 << 20, len = 0;
    char* out = malloc(cap);
    DWORD got;
    while (out && len < cap - 1 && ReadFile(rd, out + len, (DWORD)(cap - len - 1), &got, NULL) && got) len += got;
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, 130000);
    GetExitCodeProcess(pi.hProcess, code);
    CloseHandle(pi.hProcess);
    if (out) out[len] = 0;
    return out;
}

// The string value of "key" between p and end (NULL: to the end of the text).
static BOOL jsonStr(const char* p, const char* end, const char* key, char* out, int cch) {
    char pat[48];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    out[0] = 0;
    const char* k = strstr(p, pat);
    if (!k || (end && k >= end)) return FALSE;
    k += strlen(pat);
    while (*k == ' ' || *k == ':') k++;
    if (*k++ != '"') return FALSE;
    int n = 0;
    while (*k && *k != '"' && n < cch - 1) out[n++] = *k++;
    out[n] = 0;
    return *k == '"';
}

// What GitHub's answer means for this version. Fills in g_updTag, g_updUrl, g_updSha, g_updMsg.
static LONG readRelease(const char* js, int http) {
    if (http == 404) return UPD_NONE;
    wcscpy(g_updMsg, http == 403 || http == 429 ? L"GitHub is limiting requests from this connection. Try again in an hour."
                                                 : L"Couldn't reach GitHub. Check the internet connection and try again.");
    if (http != 200 || !js) return UPD_FAILED;
    char tag[32], url[400] = "", dig[80] = "";
    int ma, mi, used = 0;
    wcscpy(g_updMsg, L"GitHub's answer couldn't be read. Try again later.");
    if (!jsonStr(js, NULL, "tag_name", tag, 32) || sscanf(tag, "v%d.%d%n", &ma, &mi, &used) != 2 || tag[used]) return UPD_FAILED;
    MultiByteToWideChar(CP_UTF8, 0, tag, -1, g_updTag, 32);
    if (ma < VER_MAJOR || (ma == VER_MAJOR && mi <= VER_MINOR)) return UPD_CURRENT;
    // the exe's entry: its "url" comes before the name, "digest" between the name and "browser_download_url"
    const char* a = strstr(js, "\"name\":\"" UPD_ASSET "\"");
    if (!a) a = strstr(js, "\"name\": \"" UPD_ASSET "\"");
    if (a) {
        const char *k = NULL, *e = strstr(a, "\"browser_download_url\"");
        for (const char* q = js; (q = strstr(q, "\"url\":")) && q < a; q++) k = q;
        if (k) jsonStr(k, a, "url", url, 400);
        if (e) jsonStr(a, e, "digest", dig, 80);
    }
    MultiByteToWideChar(CP_UTF8, 0, url, -1, g_updUrl, 400);
    _snwprintf(g_updMsg, 299, L"Version %ls is out, but it can't be installed from here. Get it from the release page.", g_updTag + 1);
    if (wcsncmp(g_updUrl, UPD_API L"/releases/assets/", wcslen(UPD_API L"/releases/assets/"))) return UPD_FAILED;
    if (strncmp(dig, "sha256:", 7) || strlen(dig + 7) != 64) return UPD_FAILED;    // never install what can't be checked
    strcpy(g_updSha, dig + 7);
    return UPD_AVAILABLE;
}

static void updFinish(LONG st) { InterlockedExchange(&g_upd, st); PostMessageW(g_updWnd, g_updNote, st, 0); }
static DWORD WINAPI updCheckThread(LPVOID p) {
    (void)p;
    DWORD code = 1;
    char* js = runCurl(L"--max-time 20 -H \"Accept: application/vnd.github+json\" -w \"\\n%{http_code}\" " UPD_API L"/releases/latest", &code);
    char* nl = js ? strrchr(js, '\n') : NULL;
    LONG st = readRelease(js, nl && !code ? atoi(nl + 1) : 0);
    free(js);
    updFinish(st);
    return 0;
}

static BOOL fileSha256(const wchar_t* path, char* hex) {
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hh = NULL;
    BYTE h[32], *buf = malloc(1 << 16);
    DWORD got = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BOOL ok = buf && f != INVALID_HANDLE_VALUE && !BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) && !BCryptCreateHash(alg, &hh, NULL, 0, NULL, 0, 0);
    while (ok && (ok = ReadFile(f, buf, 1 << 16, &got, NULL)) && got) ok = !BCryptHashData(hh, buf, got, 0);
    ok = ok && !BCryptFinishHash(hh, h, 32, 0);
    for (int i = 0; ok && i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]);
    if (hh) BCryptDestroyHash(hh);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    free(buf);
    return ok;
}

static DWORD WINAPI updInstallThread(LPVOID p) {
    (void)p;
    wchar_t exe[MAX_PATH], newf[MAX_PATH + 8], oldf[MAX_PATH + 8], args[1100];
    char hex[65] = "";
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    _snwprintf(newf, MAX_PATH + 7, L"%ls.new", exe); newf[MAX_PATH + 7] = 0;
    _snwprintf(oldf, MAX_PATH + 7, L"%ls.old", exe); oldf[MAX_PATH + 7] = 0;
    HANDLE t = CreateFileW(newf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (t == INVALID_HANDLE_VALUE) {
        wcscpy(g_updMsg, L"The app can't change the folder it is in. Get the new version from the release page.");
        updFinish(UPD_FAILED);
        return 0;
    }
    CloseHandle(t);
    _snwprintf(args, 1099, L"--fail --max-time 120 -H \"Accept: application/octet-stream\" -o \"%ls\" \"%ls\"", newf, g_updUrl);
    args[1099] = 0;
    DWORD code = 1;
    free(runCurl(args, &code));
    if (code) wcscpy(g_updMsg, L"The download didn't finish. Nothing was changed. Try again later.");
    else if (!fileSha256(newf, hex) || _stricmp(hex, g_updSha)) wcscpy(g_updMsg, L"The download doesn't match the fingerprint GitHub publishes for it, so it wasn't used. Nothing was changed.");
    else {
        wcscpy(g_updMsg, L"The new version couldn't be put in place. Nothing was changed.");
        if (MoveFileExW(exe, oldf, MOVEFILE_REPLACE_EXISTING)) {
            if (MoveFileExW(newf, exe, 0)) {
                if ((INT_PTR)ShellExecuteW(NULL, L"open", exe, L"--updated", NULL, SW_SHOWNORMAL) > 32) { updFinish(UPD_CURRENT); PostMessageW(g_updWnd, WM_CLOSE, 0, 0); return 0; }
                wcscpy(g_updMsg, L"The new version is in place but didn't start. Close the app and open it again.");
                updFinish(UPD_FAILED);
                return 0;
            }
            MoveFileExW(oldf, exe, 0);                 // put this one back
        }
    }
    DeleteFileW(newf);
    updFinish(UPD_FAILED);
    return 0;
}

static void updStart(HWND h, UINT note, BOOL install) {
    if (g_upd == UPD_CHECKING || g_upd == UPD_DOWNLOADING) return;
    g_updWnd = h; g_updNote = note;
    InterlockedExchange(&g_upd, install ? UPD_DOWNLOADING : UPD_CHECKING);
    HANDLE t = CreateThread(NULL, 0, install ? updInstallThread : updCheckThread, NULL, 0, NULL);
    if (t) CloseHandle(t); else { wcscpy(g_updMsg, L"Windows is out of memory. Try again."); InterlockedExchange(&g_upd, UPD_FAILED); }
}

// The exe the last update replaced; it can go once that one has closed.
static void updCleanUp(BOOL wait) {
    wchar_t f[MAX_PATH + 8];
    GetModuleFileNameW(NULL, f, MAX_PATH);
    wcscat(f, L".old");
    for (int i = 0; i < (wait ? 20 : 1) && !DeleteFileW(f) && GetLastError() != ERROR_FILE_NOT_FOUND; i++) Sleep(100);
}
