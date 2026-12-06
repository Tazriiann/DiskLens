// DiskLens — hashutil.c (see hashutil.h)
#include "hashutil.h"

BOOL HashFileFNV(const wchar_t* path, unsigned long long* outHash) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    unsigned long long hash = 1469598103934665603ULL; // FNV offset basis
    unsigned char buf[262144];
    DWORD read = 0;
    BOOL ok = TRUE;
    while (ReadFile(h, buf, sizeof(buf), &read, NULL) && read > 0) {
        for (DWORD i = 0; i < read; i++) {
            hash ^= buf[i];
            hash *= 1099511628211ULL; // FNV prime
        }
    }
    if (GetLastError() != ERROR_SUCCESS && GetLastError() != ERROR_HANDLE_EOF)
        ok = FALSE;
    CloseHandle(h);
    if (ok) *outHash = hash;
    return ok;
}
