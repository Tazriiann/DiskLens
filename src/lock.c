// DiskLens — lock.c (see lock.h)
#include "lock.h"

// Run diskpart with commands fed on stdin; capture stdout.
// Returns TRUE if diskpart ran (exit code 0). Output is ANSI text.
static BOOL RunDiskpart(const char* commands, char* out, int cchOut) {
    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hInRead = NULL, hInWrite = NULL, hOutRead = NULL, hOutWrite = NULL;
    if (!CreatePipe(&hInRead, &hInWrite, &sa, 0)) return FALSE;
    if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 0)) {
        CloseHandle(hInRead); CloseHandle(hInWrite);
        return FALSE;
    }
    // Parent ends must not be inherited by the child.
    SetHandleInformation(hInWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hInRead;
    si.hStdOutput = hOutWrite;
    si.hStdError = hOutWrite;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    wchar_t cmd[] = L"diskpart.exe";
    BOOL started = CreateProcessW(NULL, cmd, NULL, NULL, TRUE,
        CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(hInRead);
    CloseHandle(hOutWrite);
    if (!started) {
        CloseHandle(hInWrite); CloseHandle(hOutRead);
        return FALSE;
    }
    DWORD written = 0;
    WriteFile(hInWrite, commands, (DWORD)strlen(commands), &written, NULL);
    CloseHandle(hInWrite);
    // Read all output until the child exits / pipe closes.
    int total = 0;
    for (;;) {
        char buf[4096];
        DWORD got = 0;
        if (!ReadFile(hOutRead, buf, sizeof(buf), &got, NULL) || got == 0) break;
        if (total + (int)got < cchOut - 1) {
            memcpy(out + total, buf, got);
            total += got;
        }
    }
    out[total] = 0;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hOutRead);
    return code == 0;
}

wchar_t LockSystemDriveLetter(void) {
    wchar_t winDir[MAX_PATH];
    GetWindowsDirectoryW(winDir, MAX_PATH);
    return (wchar_t)towupper(winDir[0]);
}

wchar_t LockAppDriveLetter(void) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    return (wchar_t)towupper(exe[0]);
}

// Map drive letter -> diskpart volume number by parsing "list volume".
// Returns -1 when it cannot be determined (e.g. not elevated).
static int VolumeNumberForLetter(wchar_t letter, DWORD driveMask) {
    char out[16384];
    if (!RunDiskpart("list volume\nexit\n", out, sizeof(out))) return -1;
    // Walk lines looking for "Volume <n>" with the letter as a token.
    char* p = out;
    while (*p) {
        char* eol = strchr(p, '\n');
        if (!eol) eol = p + strlen(p);
        if (_strnicmp(p, "Volume", 6) == 0) {
            int num = -1;
            if (sscanf(p + 6, "%d", &num) == 1 && num >= 0) {
                // Scan tokens after the number for a lone drive letter.
                char* t = p + 6;
                while (*t && *t != '\n') {
                    while (*t == ' ' || *t == '\t') t++;
                    char* ts = t;
                    while (*t && *t != ' ' && *t != '\t' && *t != '\n') t++;
                    if (t - ts == 1 && ts[0] >= 'A' && ts[0] <= 'Z') {
                        wchar_t L = (wchar_t)ts[0];
                        if (towupper(letter) == L && (driveMask & (1u << (L - 'A')))) return num;
                    }
                }
            }
        }
        if (*eol == 0) break;
        p = eol + 1;
    }
    return -1;
}

int LockListVolumes(LockVolume* vols, int maxVols) {
    DWORD mask = GetLogicalDrives();
    wchar_t sysLetter = LockSystemDriveLetter();
    wchar_t appLetter = LockAppDriveLetter();
    BOOL elevated = IsElevated();
    int n = 0;
    for (int i = 0; i < 26 && n < maxVols; i++) {
        if (!(mask & (1u << i))) continue;
        wchar_t letter = (wchar_t)('A' + i);
        wchar_t root[4] = { letter, L':', L'\\', 0 };
        UINT dtype = GetDriveTypeW(root);
        if (dtype != DRIVE_FIXED && dtype != DRIVE_REMOVABLE) continue;
        LockVolume* v = &vols[n];
        ZeroMemory(v, sizeof(*v));
        v->letter = letter;
        v->volumeNumber = -1;
        v->state = LOCK_UNKNOWN;
        wcsncpy(v->type, dtype == DRIVE_FIXED ? L"Fixed" : L"Removable", 15);
        wchar_t label[64] = { 0 }, fs[16] = { 0 };
        if (GetVolumeInformationW(root, label, 64, NULL, NULL, NULL, fs, 16)) {
            wcsncpy(v->label, label[0] ? label : L"(no label)", 63);
            wcsncpy(v->fs, fs, 15);
        } else {
            wcsncpy(v->label, L"(unavailable)", 63);
            wcsncpy(v->fs, L"?", 15);
        }
        ULARGE_INTEGER total, freeB;
        if (GetDiskFreeSpaceExW(root, NULL, &total, &freeB)) {
            v->totalBytes = total.QuadPart;
            v->freeBytes = freeB.QuadPart;
        }
        v->isSystem = (towupper(letter) == sysLetter);
        v->isAppDrive = (towupper(letter) == appLetter);
        if (elevated)
            v->volumeNumber = VolumeNumberForLetter(letter, mask);
        n++;
    }
    return n;
}

BOOL LockRefreshState(LockVolume* v) {
    if (v->volumeNumber < 0) { v->state = LOCK_UNKNOWN; return FALSE; }
    char cmds[128];
    _snprintf(cmds, sizeof(cmds), "select volume %d\ndetail volume\nexit\n", v->volumeNumber);
    cmds[sizeof(cmds) - 1] = 0;
    char out[8192];
    if (!RunDiskpart(cmds, out, sizeof(out))) { v->state = LOCK_UNKNOWN; return FALSE; }
    // Find "Read-only" (English diskpart output) and read Yes/No after ':'.
    char* p = out;
    while (*p) {
        if (_strnicmp(p, "Read-only", 9) == 0) {
            char* colon = strchr(p, ':');
            if (colon) {
                colon++;
                while (*colon == ' ' || *colon == '\t') colon++;
                if (_strnicmp(colon, "Yes", 3) == 0) { v->state = LOCK_LOCKED; return TRUE; }
                if (_strnicmp(colon, "No", 2) == 0) { v->state = LOCK_UNLOCKED; return TRUE; }
            }
            break;
        }
        char* eol = strchr(p, '\n');
        if (!eol) break;
        p = eol + 1;
    }
    v->state = LOCK_UNKNOWN;
    return FALSE;
}

BOOL LockSet(LockVolume* v, BOOL lockIt, wchar_t* err, int cchErr) {
    if (v->isSystem) {
        _snwprintf(err, cchErr,
            L"DiskLens will not lock drive %c: — that is the Windows system drive. "
            L"Windows and your browser need to write there constantly, so locking it would break apps.",
            v->letter);
        err[cchErr - 1] = 0;
        return FALSE;
    }
    if (v->isAppDrive) {
        _snwprintf(err, cchErr,
            L"DiskLens will not lock drive %c: — DiskLens itself is running from that drive.",
            v->letter);
        err[cchErr - 1] = 0;
        return FALSE;
    }
    if (!IsElevated()) {
        _snwprintf(err, cchErr,
            L"Locking a drive needs administrator rights. Restart DiskLens as administrator and try again.");
        err[cchErr - 1] = 0;
        return FALSE;
    }
    if (v->volumeNumber < 0) {
        _snwprintf(err, cchErr,
            L"DiskLens could not find drive %c: in diskpart. Try again, or run diskpart yourself.",
            v->letter);
        err[cchErr - 1] = 0;
        return FALSE;
    }
    char cmds[160];
    _snprintf(cmds, sizeof(cmds), "select volume %d\nattributes volume %s readonly\nexit\n",
        v->volumeNumber, lockIt ? "set" : "clear");
    cmds[sizeof(cmds) - 1] = 0;
    char out[4096];
    if (!RunDiskpart(cmds, out, sizeof(out))) {
        _snwprintf(err, cchErr, L"diskpart did not run. Make sure you are running as administrator.");
        err[cchErr - 1] = 0;
        return FALSE;
    }
    // Verify the new state — trust the disk, not the command output.
    if (!LockRefreshState(v)) {
        _snwprintf(err, cchErr, L"diskpart ran, but DiskLens could not verify the new lock state.");
        err[cchErr - 1] = 0;
        return FALSE;
    }
    if (lockIt && v->state != LOCK_LOCKED) {
        _snwprintf(err, cchErr, L"diskpart ran, but drive %c: is still writable.", v->letter);
        err[cchErr - 1] = 0;
        return FALSE;
    }
    if (!lockIt && v->state != LOCK_UNLOCKED) {
        _snwprintf(err, cchErr, L"diskpart ran, but drive %c: is still read-only.", v->letter);
        err[cchErr - 1] = 0;
        return FALSE;
    }
    return TRUE;
}
