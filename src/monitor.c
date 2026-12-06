// DiskLens — monitor.c (see monitor.h)
#include "monitor.h"
#include "rules.h"

static void PostEvent(Monitor* m, int action, const wchar_t* path) {
    MonEvent* ev = (MonEvent*)malloc(sizeof(MonEvent));
    if (!ev) return;
    ZeroMemory(ev, sizeof(*ev));
    GetSystemTimeAsFileTime(&ev->time);
    wcsncpy(ev->path, path, MAX_PATH - 1);
    ev->action = action;
    LikelyAppForPath(path, ev->likely, 64);
    PostMessageW(m->hwnd, WM_APP_MON_EVENT, 0, (LPARAM)ev);
}

static DWORD WINAPI MonitorThread(LPVOID param) {
    Monitor* m = (Monitor*)param;
    HANDLE hDir = CreateFileW(m->root, FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (hDir == INVALID_HANDLE_VALUE) {
        m->running = 0;
        return 1;
    }
    HANDLE hStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE hDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!hStop || !hDone) {
        CloseHandle(hDir);
        m->running = 0;
        return 1;
    }
    // The stop event is shared via the Monitor struct.
    m->hStopEvent = hStop;

    unsigned char buf[65536];
    OVERLAPPED ov;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = hDone;
    HANDLE waitHandles[2] = { hDone, hStop };

    while (!m->stop) {
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = hDone;
        ResetEvent(hDone);
        DWORD got = 0;
        BOOL ok = ReadDirectoryChangesW(hDir, buf, sizeof(buf), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
            &got, &ov, NULL);
        if (!ok && GetLastError() != ERROR_IO_PENDING) {
            if (GetLastError() == ERROR_NOTIFY_ENUM_DIR)
                PostEvent(m, MON_MISSED, L"(some events were missed — too many changes at once)");
            else
                break;
            continue;
        }
        DWORD w = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0 + 1 || m->stop) {
            CancelIoEx(hDir, &ov);
            WaitForSingleObject(hDone, 1000);
            break;
        }
        if (!GetOverlappedResult(hDir, &ov, &got, FALSE)) {
            if (GetLastError() == ERROR_NOTIFY_ENUM_DIR) {
                PostEvent(m, MON_MISSED, L"(some events were missed — too many changes at once)");
                continue;
            }
            break;
        }
        if (got == 0) continue;
        DWORD off = 0;
        while (off < got) {
            FILE_NOTIFY_INFORMATION* ni = (FILE_NOTIFY_INFORMATION*)(buf + off);
            int chars = ni->FileNameLength / sizeof(wchar_t);
            if (chars > 0 && chars < MAX_PATH - 16) {
                wchar_t rel[MAX_PATH];
                wcsncpy(rel, ni->FileName, chars);
                rel[chars] = 0;
                wchar_t full[MAX_PATH];
                _snwprintf(full, MAX_PATH, L"%s%s", m->root, rel);
                full[MAX_PATH - 1] = 0;
                int act = 0;
                if (ni->Action == FILE_ACTION_ADDED) act = MON_CREATED;
                else if (ni->Action == FILE_ACTION_RENAMED_NEW_NAME) act = MON_RENAMED;
                else if (ni->Action == FILE_ACTION_MODIFIED) act = MON_CHANGED;
                if (act) PostEvent(m, act, full);
            }
            if (ni->NextEntryOffset == 0) break;
            off += ni->NextEntryOffset;
        }
    }
    CloseHandle(hDir);
    CloseHandle(hStop);
    CloseHandle(hDone);
    m->running = 0;
    return 0;
}

BOOL MonitorStart(Monitor* m, HWND hwnd, const wchar_t* root) {
    if (m->running) return TRUE;
    ZeroMemory(m, sizeof(*m));
    m->hwnd = hwnd;
    wcsncpy(m->root, root, MAX_PATH - 1);
    m->running = 1;
    m->stop = 0;
    m->hThread = CreateThread(NULL, 0, MonitorThread, m, 0, NULL);
    if (!m->hThread) { m->running = 0; return FALSE; }
    return TRUE;
}

void MonitorStop(Monitor* m) {
    if (!m->running) return;
    m->stop = 1;
    if (m->hStopEvent) SetEvent(m->hStopEvent);
    WaitForSingleObject(m->hThread, 3000);
    CloseHandle(m->hThread);
    m->hThread = NULL;
    m->hStopEvent = NULL;
    m->running = 0;
}
