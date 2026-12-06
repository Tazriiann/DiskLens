// DiskLens — model.h
// Core data model shared by the scan engine, rules, cleanup and UI.
#ifndef DISKLENS_MODEL_H
#define DISKLENS_MODEL_H
#include "common.h"

typedef struct {
    wchar_t path[MAX_PATH];
    ULONGLONG size;
    FILETIME created, modified, accessed;
    BOOL isDir;
} FileEntry;

typedef struct {
    wchar_t path[MAX_PATH];   // e.g. C:\Windows  or  C:\Users\taz
    ULONGLONG size;
    ULONGLONG fileCount;
} FolderAgg;

typedef struct {
    FileEntry* items;
    size_t count, cap;
    ULONGLONG totalBytes;
    size_t fileCount, dirCount;
    FolderAgg* folders;
    size_t folderCount, folderCap;
    volatile LONG cancel;
    volatile LONG running;
    int usedMft;              // 1 = fast MFT scan, 0 = standard recursive scan
    int mftFailed;            // 1 = MFT was attempted and fell back
    wchar_t root[8];          // e.g. L"C:\\"
    volatile LONG scannedFiles;
    volatile ULONGLONG scannedBytes;
} ScanResult;

void ScanResultInit(ScanResult* s);
void ScanResultFree(ScanResult* s);
BOOL ScanResultAdd(ScanResult* s, const FileEntry* e);
// Aggregate top-level folders from the collected files. Call after a scan.
void AggregateFolders(ScanResult* s);

// Duplicate groups (filled by the duplicate finder).
typedef struct {
    ULONGLONG size;
    unsigned long long hash;
    int* indices;             // indices into ScanResult.items
    int count, cap;
    ULONGLONG wasted;         // size * (count - 1)
} DupGroup;

#endif
