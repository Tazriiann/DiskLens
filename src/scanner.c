// DiskLens — scanner.c (see scanner.h)
#include "scanner.h"
#include <winioctl.h>

// One scan at a time; progress is throttled to ~5 posts/second.
static DWORD g_lastProgTick = 0;

static void MaybePostProgress(ScanResult* out, HWND hwnd) {
    DWORD now = GetTickCount();
    if (now - g_lastProgTick < 200) return;
    g_lastProgTick = now;
    if (hwnd)
        PostMessageW(hwnd, WM_APP_SCAN_PROGRESS,
            (WPARAM)(DWORD)out->scannedFiles, (LPARAM)(out->scannedBytes >> 20));
}

// ---------------- recursive scan ----------------

static void ScanDir(const wchar_t* dir, ScanResult* out, HWND hwnd) {
    if (out->cancel) return;
    wchar_t pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (out->cancel) break;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue; // no junction loops
        wchar_t full[MAX_PATH];
        _snwprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        full[MAX_PATH - 1] = 0;
        FileEntry e;
        ZeroMemory(&e, sizeof(e));
        wcsncpy(e.path, full, MAX_PATH - 1);
        e.created = fd.ftCreationTime;
        e.modified = fd.ftLastWriteTime;
        e.accessed = fd.ftLastAccessTime;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            e.isDir = TRUE;
            e.size = 0;
            ScanResultAdd(out, &e);
            ScanDir(full, out, hwnd);
        } else {
            ULARGE_INTEGER sz;
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            e.size = sz.QuadPart;
            e.isDir = FALSE;
            ScanResultAdd(out, &e);
            InterlockedIncrement(&out->scannedFiles);
            InterlockedExchangeAdd64((volatile LONGLONG*)&out->scannedBytes, (LONGLONG)e.size);
            MaybePostProgress(out, hwnd);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

BOOL ScanRecursive(const wchar_t* root, ScanResult* out, HWND hwnd) {
    g_lastProgTick = GetTickCount();
    ScanDir(root, out, hwnd);
    return out->cancel == 0;
}

// ---------------- MFT scan ----------------
// Reads $MFT directly from the volume. Every read is bounds-checked;
// a bad record is skipped, bad geometry aborts the whole attempt.

typedef struct {
    ULONGLONG ref;
    ULONGLONG parent;
    DWORD nameOff;      // offset into the name arena
    WORD nameLen;       // chars
    ULONGLONG size;
    FILETIME created, modified, accessed;
    BOOL isDir;
} MftEntry;

static WORD Rd16(const unsigned char* p) { return (WORD)(p[0] | (p[1] << 8)); }
static DWORD Rd32(const unsigned char* p) { return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24); }
static ULONGLONG Rd64(const unsigned char* p) {
    ULONGLONG v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

// Parse one MFT record. Returns FALSE if the record is unusable.
static BOOL ParseMftRecord(const unsigned char* rec, DWORD recSize, DWORD sectorSize,
                           ULONGLONG refNum, MftEntry* out, wchar_t* nameBuf, int nameBufChars) {
    if (recSize < 48) return FALSE;
    if (memcmp(rec, "FILE", 4) != 0) return FALSE;
    WORD usaOff = Rd16(rec + 4);
    WORD usaCount = Rd16(rec + 6);
    WORD firstAttr = Rd16(rec + 20);
    WORD flags = Rd16(rec + 22);
    if (!(flags & 0x01)) return FALSE;                    // not in use
    if (usaOff + (DWORD)usaCount * 2 > recSize) return FALSE;
    if (usaCount != recSize / sectorSize + 1) return FALSE;
    if (firstAttr < 24 || firstAttr >= recSize) return FALSE;

    // Apply the update-sequence fixup onto a scratch copy is not needed:
    // validate it instead — the fields we read sit before the first sector
    // end in practice, and we refuse records whose fixup does not check out.
    const WORD* usa = (const WORD*)(rec + usaOff);
    for (WORD i = 1; i < usaCount; i++) {
        DWORD sectorEnd = (DWORD)i * sectorSize - 2;
        if (sectorEnd + 2 > recSize) return FALSE;
        if (Rd16(rec + sectorEnd) != usa[0]) return FALSE;
    }

    BOOL haveName = FALSE;
    ULONGLONG parent = 0;
    ULONGLONG dataSize = 0;
    BOOL haveData = FALSE;
    DWORD off = firstAttr;
    while (off + 8 <= recSize) {
        DWORD type = Rd32(rec + off);
        if (type == 0xFFFFFFFF) break;
        DWORD len = Rd32(rec + off + 4);
        if (len < 8 || off + len > recSize) break;
        BYTE nonRes = rec[off + 8];
        BYTE nameLen = rec[off + 9];
        if (type == 0x30 && !nonRes) {                   // $FILE_NAME, resident
            WORD cSize = (WORD)Rd32(rec + off + 16);
            WORD cOff = Rd16(rec + off + 20);
            if (off + cOff + cSize > off + len) { off += len; continue; }
            const unsigned char* c = rec + off + cOff;
            if (cSize < 66) { off += len; continue; }
            BYTE nType = c[65];
            BYTE nLen = c[64];
            if (nLen == 0 || nLen > 255) { off += len; continue; }
            if (haveName && nType == 2) { off += len; continue; } // skip DOS-only alias
            parent = Rd64(c) & 0x0000FFFFFFFFFFFFULL;
            out->created.dwLowDateTime = Rd32(c + 8);
            out->created.dwHighDateTime = Rd32(c + 12);
            out->modified.dwLowDateTime = Rd32(c + 16);
            out->modified.dwHighDateTime = Rd32(c + 20);
            out->accessed.dwLowDateTime = Rd32(c + 24);
            out->accessed.dwHighDateTime = Rd32(c + 28);
            int copy = nLen < nameBufChars - 1 ? nLen : nameBufChars - 1;
            for (int i = 0; i < copy; i++)
                nameBuf[i] = (wchar_t)Rd16(c + 66 + i * 2);
            nameBuf[copy] = 0;
            haveName = TRUE;
        } else if (type == 0x80 && nameLen == 0 && !haveData) { // $DATA, unnamed
            if (nonRes) {
                if (len < 56) { off += len; continue; }
                dataSize = Rd64(rec + off + 48);
            } else {
                dataSize = Rd32(rec + off + 16);
            }
            haveData = TRUE;
        }
        off += len;
    }
    if (!haveName) return FALSE;
    if (refNum < 16) return FALSE;                        // system metadata ($MFT itself...)
    out->ref = refNum;
    out->parent = parent;
    out->size = haveData ? dataSize : 0;
    out->isDir = (flags & 0x02) != 0;
    return TRUE;
}

BOOL ScanMft(const wchar_t* drive, ScanResult* out, HWND hwnd) {
    wchar_t volPath[16];
    _snwprintf(volPath, 16, L"\\\\.\\%s", drive);
    volPath[15] = 0;
    HANDLE hVol = CreateFileW(volPath, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hVol == INVALID_HANDLE_VALUE) return FALSE;

    NTFS_VOLUME_DATA_BUFFER vd;
    DWORD ret = 0;
    BOOL ok = DeviceIoControl(hVol, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0,
        &vd, sizeof(vd), &ret, NULL);
    if (!ok) { CloseHandle(hVol); return FALSE; }

    DWORD sectorSize = vd.BytesPerSector;
    DWORD clusterSize = vd.BytesPerCluster;
    DWORD recSize = vd.BytesPerFileRecordSegment;
    ULONGLONG mftBytes = (ULONGLONG)vd.MftValidDataLength.QuadPart;
    ULONGLONG mftStart = (ULONGLONG)vd.MftStartLcn.QuadPart * clusterSize;
    if (sectorSize < 512 || sectorSize > 4096 || recSize < 512 || recSize > 8192 ||
        clusterSize == 0 || mftBytes == 0 || (mftBytes % recSize) != 0) {
        CloseHandle(hVol);
        return FALSE;
    }
    ULONGLONG totalRecs = mftBytes / recSize;
    if (totalRecs > 20000000ULL) { CloseHandle(hVol); return FALSE; }

    // Entry store + name arena (memory-efficient: names live in one pool).
    size_t cap = 65536, count = 0;
    MftEntry* entries = (MftEntry*)malloc(cap * sizeof(MftEntry));
    size_t arenaCap = 1 << 20, arenaLen = 0;
    wchar_t* arena = (wchar_t*)malloc(arenaCap * sizeof(wchar_t));
    if (!entries || !arena) {
        free(entries); free(arena);
        CloseHandle(hVol);
        return FALSE;
    }

    const DWORD CHUNK = 1 << 20; // 1 MB reads
    unsigned char* chunk = (unsigned char*)malloc(CHUNK);
    if (!chunk) {
        free(entries); free(arena);
        CloseHandle(hVol);
        return FALSE;
    }

    g_lastProgTick = GetTickCount();
    ULONGLONG recsDone = 0;
    BOOL failed = FALSE;
    for (ULONGLONG base = 0; base < totalRecs && !failed; ) {
        if (out->cancel) { failed = TRUE; break; }
        DWORD want = CHUNK;
        ULONGLONG remain = (totalRecs - base) * recSize;
        if (remain < want) want = (DWORD)remain;
        want = (want / recSize) * recSize; // whole records only
        if (want == 0) break;
        LARGE_INTEGER pos;
        pos.QuadPart = (LONGLONG)(mftStart + base * recSize);
        if (!SetFilePointerEx(hVol, pos, NULL, FILE_BEGIN)) { failed = TRUE; break; }
        DWORD got = 0;
        if (!ReadFile(hVol, chunk, want, &got, NULL) || got != want) { failed = TRUE; break; }
        DWORD nRecs = got / recSize;
        for (DWORD i = 0; i < nRecs; i++) {
            MftEntry e;
            wchar_t name[256];
            ZeroMemory(&e, sizeof(e));
            if (!ParseMftRecord(chunk + i * recSize, recSize, sectorSize, base + i, &e, name, 256))
                continue;
            if (count >= cap) {
                size_t ncap = cap * 2;
                MftEntry* ne = (MftEntry*)realloc(entries, ncap * sizeof(MftEntry));
                if (!ne) { failed = TRUE; break; }
                entries = ne;
                cap = ncap;
            }
            size_t nlen = wcslen(name);
            if (arenaLen + nlen + 1 > arenaCap) {
                size_t ncap = arenaCap * 2;
                wchar_t* na = (wchar_t*)realloc(arena, ncap * sizeof(wchar_t));
                if (!na) { failed = TRUE; break; }
                arena = na;
                arenaCap = ncap;
            }
            e.nameOff = (DWORD)arenaLen;
            e.nameLen = (WORD)nlen;
            memcpy(arena + arenaLen, name, (nlen + 1) * sizeof(wchar_t));
            arenaLen += nlen + 1;
            entries[count++] = e;
        }
        base += nRecs;
        recsDone = base;
        InterlockedExchange((volatile LONG*)&out->scannedFiles, (LONG)(recsDone > 0x7FFFFFFF ? 0x7FFFFFFF : recsDone));
        MaybePostProgress(out, hwnd);
    }
    free(chunk);
    CloseHandle(hVol);
    if (failed || out->cancel) {
        free(entries); free(arena);
        return FALSE;
    }

    // Ref -> index hash map (open addressing, capacity power of two).
    size_t hcap = 1024;
    while (hcap < count * 2) hcap *= 2;
    DWORD* hmap = (DWORD*)calloc(hcap, sizeof(DWORD));
    if (!hmap) { free(entries); free(arena); return FALSE; }
    for (size_t i = 0; i < count; i++) {
        size_t h = (size_t)(entries[i].ref * 2654435761ULL) & (hcap - 1);
        while (hmap[h]) h = (h + 1) & (hcap - 1);
        hmap[h] = (DWORD)(i + 1);
    }
    // Resolve full paths by walking parent chains (depth-guarded).
    wchar_t driveLetter = drive[0];
    for (size_t i = 0; i < count; i++) {
        if (out->cancel) { free(entries); free(arena); free(hmap); return FALSE; }
        wchar_t segs[64][128];
        int depth = 0;
        ULONGLONG cur = entries[i].parent;
        BOOL bad = FALSE;
        while (cur != 5 && depth < 64) {
            size_t h = (size_t)(cur * 2654435761ULL) & (hcap - 1);
            DWORD idx = 0;
            while (hmap[h]) {
                if (entries[hmap[h] - 1].ref == cur) { idx = hmap[h]; break; }
                h = (h + 1) & (hcap - 1);
            }
            if (!idx) { bad = TRUE; break; }
            MftEntry* p = &entries[idx - 1];
            int n = p->nameLen < 127 ? p->nameLen : 127;
            wcsncpy(segs[depth], arena + p->nameOff, n);
            segs[depth][n] = 0;
            depth++;
            cur = p->parent;
        }
        if (bad) continue;
        wchar_t full[MAX_PATH];
        _snwprintf(full, MAX_PATH, L"%c:\\", driveLetter);
        full[MAX_PATH - 1] = 0;
        for (int d = depth - 1; d >= 0; d--) {
            if (wcslen(full) + wcslen(segs[d]) + 2 >= MAX_PATH) { bad = TRUE; break; }
            wcscat(full, segs[d]);
            wcscat(full, L"\\");
        }
        if (bad) continue;
        if (wcslen(full) + entries[i].nameLen + 1 >= MAX_PATH) continue;
        wcscat(full, arena + entries[i].nameOff);
        FileEntry fe;
        ZeroMemory(&fe, sizeof(fe));
        wcsncpy(fe.path, full, MAX_PATH - 1);
        fe.size = entries[i].size;
        fe.created = entries[i].created;
        fe.modified = entries[i].modified;
        fe.accessed = entries[i].accessed;
        fe.isDir = entries[i].isDir;
        if (!ScanResultAdd(out, &fe)) { free(entries); free(arena); free(hmap); return FALSE; }
        if (!fe.isDir) {
            InterlockedIncrement(&out->scannedFiles);
            InterlockedExchangeAdd64((volatile LONGLONG*)&out->scannedBytes, (LONGLONG)fe.size);
        }
    }
    free(entries);
    free(arena);
    free(hmap);
    out->usedMft = 1;
    return out->cancel == 0;
}

// ---------------- thread entry ----------------

DWORD WINAPI ScanThread(LPVOID param) {
    ScanJob* job = (ScanJob*)param;
    ScanResult* out = job->out;
    out->running = 1;
    out->usedMft = 0;
    out->mftFailed = 0;
    g_lastProgTick = GetTickCount();
    BOOL ok = FALSE;
    if (IsElevated()) {
        ok = ScanMft(job->drive, out, job->hwnd);
        if (!ok) out->mftFailed = 1;
    }
    if (!ok && !out->cancel) {
        // Honest fallback: standard recursive scan. Keep the mftFailed
        // flag across the reset so the UI can say what happened.
        int mftFailed = out->mftFailed;
        ScanResultFree(out);
        ScanResultInit(out); // zeroes the struct — restore the live state
        out->running = 1;
        out->mftFailed = mftFailed;
        wcsncpy(out->root, job->drive, 7);
        ok = ScanRecursive(job->drive, out, job->hwnd);
    }
    AggregateFolders(out);
    out->running = 0;
    PostMessageW(job->hwnd, WM_APP_SCAN_DONE, (WPARAM)ok, (LPARAM)out->cancel);
    free(job);
    return 0;
}
