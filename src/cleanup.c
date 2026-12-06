// DiskLens — cleanup.c (see cleanup.h)
#include "cleanup.h"

static ULONGLONG DeleteDirContents(const wchar_t* path, int* errors, volatile LONG* cancel) {
    ULONGLONG freed = 0;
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
            freed += DeleteDirContents(full, errors, cancel);
            if (!RemoveDirectoryW(full) && errors) (*errors)++;
        } else {
            ULARGE_INTEGER sz;
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            if (DeleteFileW(full)) freed += sz.QuadPart;
            else if (errors) (*errors)++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return freed;
}

static ULONGLONG DeletePatternFiles(const wchar_t* path, const wchar_t* pattern, int* errors) {
    ULONGLONG freed = 0;
    wchar_t pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%s\\%s", path, pattern);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        wchar_t full[MAX_PATH];
        _snwprintf(full, MAX_PATH, L"%s\\%s", path, fd.cFileName);
        full[MAX_PATH - 1] = 0;
        ULARGE_INTEGER sz;
        sz.LowPart = fd.nFileSizeLow;
        sz.HighPart = fd.nFileSizeHigh;
        if (DeleteFileW(full)) freed += sz.QuadPart;
        else if (errors) (*errors)++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return freed;
}

static void AddCat(CleanCat* cats, int* n, int maxCats, const wchar_t* name,
                   const wchar_t* path, int kind, BOOL adminOnly, const wchar_t* pattern) {
    if (*n >= maxCats) return;
    CleanCat* c = &cats[(*n)++];
    ZeroMemory(c, sizeof(*c));
    wcsncpy(c->name, name, 63);
    wcsncpy(c->path, path, MAX_PATH - 1);
    if (pattern) wcsncpy(c->pattern, pattern, 31);
    c->kind = kind;
    c->adminOnly = adminOnly;
    c->selected = TRUE; // green only, so all default selected
    c->available = (kind == CLEAN_RECYCLE_BIN) ? TRUE : FileExistsW(path);
}

int CleanupBuildList(CleanCat* cats, int maxCats, BOOL elevated) {
    int n = 0;
    wchar_t tmp[MAX_PATH], lad[MAX_PATH];
    (void)elevated;
    if (GetUserTempPath(tmp, MAX_PATH))
        AddCat(cats, &n, maxCats, L"Temporary files (your account)", tmp, CLEAN_DIR_CONTENTS, FALSE, NULL);
    AddCat(cats, &n, maxCats, L"Windows temporary files", L"C:\\Windows\\Temp", CLEAN_DIR_CONTENTS, TRUE, NULL);
    AddCat(cats, &n, maxCats, L"Recycle Bin", L"", CLEAN_RECYCLE_BIN, FALSE, NULL);
    AddCat(cats, &n, maxCats, L"Windows Update downloads", L"C:\\Windows\\SoftwareDistribution\\Download", CLEAN_DIR_CONTENTS, TRUE, NULL);
    AddCat(cats, &n, maxCats, L"Delivery Optimization files", L"C:\\Windows\\SoftwareDistribution\\DeliveryOptimization", CLEAN_DIR_CONTENTS, TRUE, NULL);
    if (GetLocalAppDataPath(lad, MAX_PATH)) {
        wchar_t p[MAX_PATH];
        PathJoin2(p, MAX_PATH, lad, L"Google\\Chrome\\User Data\\Default\\Cache");
        AddCat(cats, &n, maxCats, L"Chrome cache", p, CLEAN_DIR_CONTENTS, FALSE, NULL);
        PathJoin2(p, MAX_PATH, lad, L"Microsoft\\Edge\\User Data\\Default\\Cache");
        AddCat(cats, &n, maxCats, L"Edge cache", p, CLEAN_DIR_CONTENTS, FALSE, NULL);
        // Firefox: one category per profile that has a cache2 folder.
        wchar_t prof[MAX_PATH];
        PathJoin2(prof, MAX_PATH, lad, L"Mozilla\\Firefox\\Profiles");
        WIN32_FIND_DATAW fd;
        wchar_t pat[MAX_PATH];
        _snwprintf(pat, MAX_PATH, L"%s\\*", prof);
        pat[MAX_PATH - 1] = 0;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            int found = 0;
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                wchar_t c2[MAX_PATH];
                _snwprintf(c2, MAX_PATH, L"%s\\%s\\cache2", prof, fd.cFileName);
                c2[MAX_PATH - 1] = 0;
                if (FileExistsW(c2) && found < 3) {
                    wchar_t nm[64];
                    _snwprintf(nm, 64, L"Firefox cache (%s)", fd.cFileName);
                    nm[63] = 0;
                    AddCat(cats, &n, maxCats, nm, c2, CLEAN_DIR_CONTENTS, FALSE, NULL);
                    found++;
                }
            } while (FindNextFileW(h, &fd) && found < 3);
            FindClose(h);
        }
        PathJoin2(p, MAX_PATH, lad, L"Microsoft\\Windows\\Explorer");
        AddCat(cats, &n, maxCats, L"Thumbnail cache", p, CLEAN_PATTERN, FALSE, L"thumbcache_*.db");
    }
    return n;
}

void CleanupComputeSizes(CleanCat* cats, int n, volatile LONG* cancel) {
    for (int i = 0; i < n; i++) {
        CleanCat* c = &cats[i];
        c->size = 0;
        c->fileCount = 0;
        if (!c->available) continue;
        if (cancel && *cancel) break;
        if (c->kind == CLEAN_RECYCLE_BIN) {
            SHQUERYRBINFO rb;
            ZeroMemory(&rb, sizeof(rb));
            rb.cbSize = sizeof(rb);
            if (SHQueryRecycleBinW(NULL, &rb) == S_OK) {
                c->size = rb.i64Size;
                c->fileCount = rb.i64NumItems;
            }
        } else if (c->kind == CLEAN_DIR_CONTENTS) {
            c->size = DirSizeQuick(c->path, cancel, &c->fileCount);
        } else if (c->kind == CLEAN_PATTERN) {
            wchar_t pat[MAX_PATH];
            _snwprintf(pat, MAX_PATH, L"%s\\%s", c->path, c->pattern);
            pat[MAX_PATH - 1] = 0;
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    ULARGE_INTEGER sz;
                    sz.LowPart = fd.nFileSizeLow;
                    sz.HighPart = fd.nFileSizeHigh;
                    c->size += sz.QuadPart;
                    c->fileCount++;
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        }
    }
}

ULONGLONG CleanupDeleteSelected(CleanCat* cats, int n, int* errors, volatile LONG* cancel) {
    ULONGLONG freed = 0;
    for (int i = 0; i < n; i++) {
        CleanCat* c = &cats[i];
        if (!c->selected || !c->available) continue;
        if (cancel && *cancel) break;
        if (c->kind == CLEAN_RECYCLE_BIN) {
            ULONGLONG before = c->size;
            if (SHEmptyRecycleBinW(NULL, NULL, SHERB_NOCONFIRMATION | SHERB_NOSOUND) == S_OK)
                freed += before;
            else if (errors) (*errors)++;
        } else if (c->kind == CLEAN_DIR_CONTENTS) {
            freed += DeleteDirContents(c->path, errors, cancel);
        } else if (c->kind == CLEAN_PATTERN) {
            freed += DeletePatternFiles(c->path, c->pattern, errors);
        }
    }
    return freed;
}
