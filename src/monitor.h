// DiskLens — monitor.h
// Live creation monitor (spec item 3): watches a drive root with
// ReadDirectoryChangesW and logs every file creation / rename / change
// with time, path and a likely-app guess.
//
// HONEST LIMIT: Windows does not tell an app which process created a
// file. ReadDirectoryChangesW reports the change, not the actor. So the
// monitor logs the event instantly and guesses the app from the path;
// it never invents a process name. Files created before monitoring
// started cannot be attributed at all.
#ifndef DISKLENS_MONITOR_H
#define DISKLENS_MONITOR_H
#include "common.h"

#define MON_CREATED 1
#define MON_RENAMED 2
#define MON_CHANGED 3
#define MON_MISSED  4   // event buffer overflowed; some events were lost

typedef struct {
    FILETIME time;
    wchar_t path[MAX_PATH];
    int action;
    wchar_t likely[64];
} MonEvent;

typedef struct {
    HWND hwnd;
    wchar_t root[MAX_PATH];
    volatile LONG running;
    volatile LONG stop;
    HANDLE hThread;
    HANDLE hStopEvent;   // signalled by MonitorStop to cancel the pending read
} Monitor;

// Start watching `root` (e.g. L"C:\\"). Events arrive as heap-allocated
// MonEvent* via WM_APP_MON_EVENT; the receiver must free() them.
BOOL MonitorStart(Monitor* m, HWND hwnd, const wchar_t* root);
void MonitorStop(Monitor* m);

#endif
