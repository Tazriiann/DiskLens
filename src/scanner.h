// DiskLens — scanner.h
// Scan engine (spec item 1): enumerates every file on a drive.
// Two paths:
//   - MFT scan (admin only): reads the NTFS $MFT directly — fast, like
//     WizTree. Any anomaly aborts that record (or the whole MFT attempt)
//     and the engine falls back to the recursive scan. Never crashes on
//     bad data; never pretends the MFT worked when it didn't.
//   - Recursive scan: FindFirstFileW walk of everything readable.
// Runs on a worker thread; progress via WM_APP_SCAN_PROGRESS, completion
// via WM_APP_SCAN_DONE posted to the given HWND.
#ifndef DISKLENS_SCANNER_H
#define DISKLENS_SCANNER_H
#include "model.h"

typedef struct {
    HWND hwnd;
    wchar_t drive[4];   // e.g. L"C:"
    ScanResult* out;
} ScanJob;

DWORD WINAPI ScanThread(LPVOID param);
BOOL ScanRecursive(const wchar_t* root, ScanResult* out, HWND hwnd);
BOOL ScanMft(const wchar_t* drive, ScanResult* out, HWND hwnd);

#endif
