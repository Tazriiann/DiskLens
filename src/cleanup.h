// DiskLens — cleanup.h
// One-click cleanup (spec item 6): GREEN items only. Each category is a
// known-regenerable location. Sizes are computed on a worker thread;
// deletion only happens after the user confirms, and only the selected
// (green) categories are touched. Nothing here deletes system files.
#ifndef DISKLENS_CLEANUP_H
#define DISKLENS_CLEANUP_H
#include "common.h"

#define CLEAN_DIR_CONTENTS 0
#define CLEAN_RECYCLE_BIN  1
#define CLEAN_PATTERN      2   // files matching `pattern` inside `path`

typedef struct {
    wchar_t name[64];
    wchar_t path[MAX_PATH];
    wchar_t pattern[32];       // for CLEAN_PATTERN, e.g. L"thumbcache_*.db"
    int kind;
    BOOL adminOnly;
    BOOL available;            // path exists on this PC
    BOOL selected;             // green categories default to selected
    ULONGLONG size;
    ULONGLONG fileCount;
} CleanCat;

// Fill the category list (no sizes yet — call CleanupComputeSizes next).
// Returns number of categories.
int  CleanupBuildList(CleanCat* cats, int maxCats, BOOL elevated);
// Compute sizes for all categories (slow — run on a worker thread).
void CleanupComputeSizes(CleanCat* cats, int n, volatile LONG* cancel);
// Delete the selected categories. Returns bytes freed; errors counted.
ULONGLONG CleanupDeleteSelected(CleanCat* cats, int n, int* errors, volatile LONG* cancel);

#endif
