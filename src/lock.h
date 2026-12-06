// DiskLens — lock.h
// Drive Lock (spec item 16): set a volume read-only so nothing can be
// created or changed on it, and clear it again. Implemented by driving
// diskpart through stdin/stdout pipes — no script files are written.
//
// HARD GUARDS (never bypassed):
//   - the system drive (where Windows lives) can never be locked
//   - the drive DiskLens itself runs from can never be locked
// Both are refused with a clear message. Locking needs admin; without
// it the panel shows state "unknown" and offers the admin relaunch.
// The read-only attribute persists on the disk until cleared, even
// across restarts — the UI says so.
#ifndef DISKLENS_LOCK_H
#define DISKLENS_LOCK_H
#include "common.h"

#define LOCK_UNKNOWN  (-1)
#define LOCK_UNLOCKED 0
#define LOCK_LOCKED   1

typedef struct {
    wchar_t letter;            // L'C'
    int volumeNumber;          // diskpart volume number, -1 if unknown
    wchar_t label[64];
    wchar_t fs[16];            // NTFS, FAT32, exFAT...
    wchar_t type[16];          // Fixed / Removable
    ULONGLONG totalBytes, freeBytes;
    int state;                 // LOCK_UNKNOWN / LOCK_UNLOCKED / LOCK_LOCKED
    BOOL isSystem;             // Windows drive
    BOOL isAppDrive;           // drive the exe runs from
} LockVolume;

// List fixed + removable drives. Needs no admin; without admin the
// volume numbers and lock states stay unknown (-1).
int  LockListVolumes(LockVolume* vols, int maxVols);
// Refresh the read-only state of one volume (admin). TRUE if known.
BOOL LockRefreshState(LockVolume* v);
// Set or clear the lock. Guards refuse system/app drives. On failure
// `err` explains why. Verifies the new state afterwards.
BOOL LockSet(LockVolume* v, BOOL lockIt, wchar_t* err, int cchErr);

wchar_t LockSystemDriveLetter(void);
wchar_t LockAppDriveLetter(void);

#endif
