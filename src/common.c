// DiskLens — common.c
// Shared helpers: formatting, admin/hibernate, hidden commands.
#include "common.h"

void FmtSize(ULONGLONG bytes, wchar_t* out, int cch) {
    if (bytes >= (ULONGLONG)1024 * 1024 * 1024 * 1024)
        _snwprintf(out, cch, L"%.2f TB", bytes / 1099511627776.0);
    else if (bytes >= (ULONGLONG)1024 * 1024 * 1024)
        _snwprintf(out, cch, L"%.2f GB", bytes / 1073741824.0);
    else if (bytes >= (ULONGLONG)1024 * 1024)
        _snwprintf(out, cch, L"%.1f MB", bytes / 1048576.0);
    else if (bytes >= 1024)
        _snwprintf(out, cch, L"%.0f KB", bytes / 1024.0);
    else
        _snwprintf(out, cch, L"%llu B", bytes);
    out[cch - 1] = 0;
}

static void FileTimeToLocalParts(const FILETIME* ft, SYSTEMTIME* st) {
    FILETIME local;
    FileTimeToLocalFileTime(ft, &local);
    FileTimeToSystemTime(&local, st);
}

void FmtTime(const FILETIME* ft, wchar_t* out, int cch) {
    SYSTEMTIME st;
    FileTimeToLocalParts(ft, &st);
    _snwprintf(out, cch, L"%04d-%02d-%02d %02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    out[cch - 1] = 0;
}

void FmtDateShort(const FILETIME* ft, wchar_t* out, int cch) {
    static const wchar_t* months[] = { L"Jan",L"Feb",L"Mar",L"Apr",L"May",L"Jun",
        L"Jul",L"Aug",L"Sep",L"Oct",L"Nov",L"Dec" };
    SYSTEMTIME st;
    FileTimeToLocalParts(ft, &st);
    _snwprintf(out, cch, L"%02d %s %04d", st.wDay,
        (st.wMonth >= 1 && st.wMonth <= 12) ? months[st.wMonth - 1] : L"?", st.wYear);
    out[cch - 1] = 0;
}

ULONGLONG FileTimeToU64(const FILETIME* ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft->dwLowDateTime;
    u.HighPart = ft->dwHighDateTime;
    return u.QuadPart;
}

void U64ToFileTime(ULONGLONG v, FILETIME* ft) {
    ULARGE_INTEGER u;
    u.QuadPart = v;
    ft->dwLowDateTime = u.LowPart;
    ft->dwHighDateTime = u.HighPart;
}

void FmtAgo(const FILETIME* ft, wchar_t* out, int cch) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULONGLONG diff = FileTimeToU64(&now);
    ULONGLONG then = FileTimeToU64(ft);
    if (diff <= then) { _snwprintf(out, cch, L"just now"); out[cch-1]=0; return; }
    ULONGLONG secs = (diff - then) / 10000000ULL;
    if (secs < 60) _snwprintf(out, cch, L"%llu sec ago", secs);
    else if (secs < 3600) _snwprintf(out, cch, L"%llu min ago", secs / 60);
    else if (secs < 86400) _snwprintf(out, cch, L"%llu hr ago", secs / 3600);
    else if (secs < 86400 * 30) _snwprintf(out, cch, L"%llu days ago", secs / 86400);
    else if (secs < 86400 * 365) _snwprintf(out, cch, L"%llu months ago", secs / (86400 * 30));
    else _snwprintf(out, cch, L"%llu years ago", secs / (86400 * 365));
    out[cch - 1] = 0;
}

BOOL FileTimeFromNowMinus(FILETIME* out, ULONGLONG secondsAgo) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULONGLONG v = FileTimeToU64(&now);
    ULONGLONG sub = secondsAgo * 10000000ULL;
    U64ToFileTime(v > sub ? v - sub : 0, out);
    return TRUE;
}

long RunHiddenA(const char* cmdline) {
    char cmd[512];
    strncpy(cmd, cmdline, sizeof(cmd) - 1);
    cmd[sizeof(cmd) - 1] = 0;
    STARTUPINFOA si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (long)code;
}

long RunPowerCfg(const char* args) {
    char cmd[128];
    _snprintf(cmd, sizeof(cmd), "powercfg.exe %s", args);
    cmd[sizeof(cmd) - 1] = 0;
    return RunHiddenA(cmd);
}

BOOL IsElevated(void) {
    BOOL elevated = FALSE;
    HANDLE tok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION el;
        DWORD ret = 0;
        if (GetTokenInformation(tok, TokenElevation, &el, sizeof(el), &ret))
            elevated = el.TokenIsElevated != 0;
        CloseHandle(tok);
    }
    return elevated;
}

void RestartAsAdmin(HWND hwnd) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.hwnd = hwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);
}

BOOL FileExistsW(const wchar_t* path) {
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

ULONGLONG DirSizeQuick(const wchar_t* path, volatile LONG* cancel, ULONGLONG* fileCount) {
    ULONGLONG total = 0;
    wchar_t pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%s\\*", path);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (cancel && *cancel) break;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        wchar_t full[MAX_PATH];
        _snwprintf(full, MAX_PATH, L"%s\\%s", path, fd.cFileName);
        full[MAX_PATH - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            total += DirSizeQuick(full, cancel, fileCount);
        } else {
            ULARGE_INTEGER sz;
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            total += sz.QuadPart;
            if (fileCount) (*fileCount)++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return total;
}

int HiberState(void) {
    wchar_t winDir[MAX_PATH];
    GetWindowsDirectoryW(winDir, MAX_PATH);
    wchar_t hib[MAX_PATH];
    _snwprintf(hib, MAX_PATH, L"%c:\\hiberfil.sys", winDir[0]);
    hib[MAX_PATH - 1] = 0;
    return FileExistsW(hib) ? 1 : 0;
}

BOOL HiberSet(BOOL on) {
    return RunPowerCfg(on ? "/hibernate on" : "/hibernate off") == 0;
}

BOOL GetUserTempPath(wchar_t* out, int cch) {
    return GetTempPathW((DWORD)cch, out) != 0;
}

BOOL GetLocalAppDataPath(wchar_t* out, int cch) {
    return SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, out) == S_OK;
}

BOOL GetRoamingAppDataPath(wchar_t* out, int cch) {
    return SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, out) == S_OK;
}

void PathJoin2(wchar_t* out, int cch, const wchar_t* a, const wchar_t* b) {
    _snwprintf(out, cch, L"%s", a);
    size_t n = wcslen(out);
    if (n > 0 && out[n - 1] != L'\\' && n + 1 < (size_t)cch) {
        out[n] = L'\\';
        out[n + 1] = 0;
    }
    wcsncat(out, b, (size_t)cch - wcslen(out) - 1);
    out[cch - 1] = 0;
}
