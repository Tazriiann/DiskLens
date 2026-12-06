// DiskLens — model.c (see model.h)
#include "model.h"

void ScanResultInit(ScanResult* s) {
    ZeroMemory(s, sizeof(*s));
    s->root[0] = L'C'; s->root[1] = L':'; s->root[2] = L'\\'; s->root[3] = 0;
}

void ScanResultFree(ScanResult* s) {
    free(s->items); s->items = NULL;
    free(s->folders); s->folders = NULL;
    s->count = s->cap = s->folderCount = s->folderCap = 0;
    s->totalBytes = 0; s->fileCount = 0; s->dirCount = 0;
}

BOOL ScanResultAdd(ScanResult* s, const FileEntry* e) {
    if (s->count >= s->cap) {
        size_t ncap = s->cap ? s->cap * 2 : 4096;
        FileEntry* ni = (FileEntry*)realloc(s->items, ncap * sizeof(FileEntry));
        if (!ni) return FALSE;
        s->items = ni;
        s->cap = ncap;
    }
    s->items[s->count++] = *e;
    s->totalBytes += e->size;
    if (e->isDir) s->dirCount++; else s->fileCount++;
    return TRUE;
}

// Top-folder key: C:\Windows, C:\Program Files, C:\Users\<name>, ...
static void TopFolderKey(const wchar_t* path, wchar_t* out, int cch) {
    // path is like C:\A\B\C\file.ext
    const wchar_t* p = path + 3; // skip "C:\"
    const wchar_t* slash = wcschr(p, L'\\');
    if (!slash) { _snwprintf(out, cch, L"%s", path); out[cch-1]=0; return; }
    int seg1 = (int)(slash - path);
    if (_wcsnicmp(path, L"C:\\Users\\", 9) == 0) {
        const wchar_t* p2 = wcschr(slash + 1, L'\\');
        int end = p2 ? (int)(p2 - path) : (int)wcslen(path);
        if (end >= cch) end = cch - 1;
        wcsncpy(out, path, end);
        out[end] = 0;
    } else {
        if (seg1 >= cch) seg1 = cch - 1;
        wcsncpy(out, path, seg1);
        out[seg1] = 0;
    }
}

void AggregateFolders(ScanResult* s) {
    free(s->folders);
    s->folders = NULL; s->folderCount = 0; s->folderCap = 0;
    for (size_t i = 0; i < s->count; i++) {
        FileEntry* e = &s->items[i];
        if (e->isDir) continue;
        wchar_t key[MAX_PATH];
        TopFolderKey(e->path, key, MAX_PATH);
        size_t j;
        for (j = 0; j < s->folderCount; j++)
            if (!_wcsicmp(s->folders[j].path, key)) break;
        if (j >= s->folderCount) {
            if (s->folderCount >= s->folderCap) {
                size_t ncap = s->folderCap ? s->folderCap * 2 : 32;
                FolderAgg* nf = (FolderAgg*)realloc(s->folders, ncap * sizeof(FolderAgg));
                if (!nf) return;
                s->folders = nf;
                s->folderCap = ncap;
            }
            FolderAgg* f = &s->folders[s->folderCount++];
            ZeroMemory(f, sizeof(*f));
            wcsncpy(f->path, key, MAX_PATH - 1);
        }
        s->folders[j].size += e->size;
        s->folders[j].fileCount++;
    }
    // Sort folders by size desc (simple insertion sort; few folders).
    for (size_t i = 1; i < s->folderCount; i++) {
        FolderAgg tmp = s->folders[i];
        size_t j = i;
        while (j > 0 && s->folders[j - 1].size < tmp.size) {
            s->folders[j] = s->folders[j - 1];
            j--;
        }
        s->folders[j] = tmp;
    }
}
