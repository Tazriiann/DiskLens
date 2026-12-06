// DiskLens — hashutil.h / hashutil.c
// FNV-1a 64-bit file hash. Used by the duplicate finder: files are first
// grouped by size, then only same-size groups are hashed, so most files
// are never read at all.
#ifndef DISKLENS_HASHUTIL_H
#define DISKLENS_HASHUTIL_H
#include "common.h"

// Hash a whole file in chunks. Returns FALSE if the file cannot be read.
BOOL HashFileFNV(const wchar_t* path, unsigned long long* outHash);

#endif
