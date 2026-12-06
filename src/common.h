// DiskLens — common.h
// Shared helpers: theme, formatting, admin/hibernate, hidden commands.
// Part of DiskLens. See main.c for the app overview.
#ifndef DISKLENS_COMMON_H
#define DISKLENS_COMMON_H

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

// ---- theme (same family as TimerGo) ----
#define COL_BG       RGB(0x17,0x12,0x26)
#define COL_CARD     RGB(0x22,0x1B,0x3D)
#define COL_CARD2    RGB(0x2B,0x23,0x4E)
#define COL_CARD3    RGB(0x33,0x2A,0x5C)
#define COL_PURPLE   RGB(0x8B,0x5C,0xF6)
#define COL_PURPLE_H RGB(0x9D,0x74,0xFF)
#define COL_PURPLE_D RGB(0x7C,0x3A,0xED)
#define COL_LILAC    RGB(0xA7,0x8B,0xFA)
#define COL_TEXT     RGB(0xF4,0xF2,0xFF)
#define COL_MUTED    RGB(0xA9,0x9E,0xC7)
#define COL_FAINT    RGB(0x7E,0x76,0x9E)
#define COL_TRACK    RGB(0x3A,0x2F,0x5E)
#define COL_LINE     RGB(0x35,0x2C,0x55)
#define COL_GREEN_BG RGB(0x17,0x3B,0x2E)
#define COL_GREEN_BD RGB(0x2E,0x7D,0x5B)
#define COL_GREEN_TX RGB(0x6E,0xE7,0xB7)
#define COL_AMBER_BG RGB(0x3D,0x2F,0x10)
#define COL_AMBER_BD RGB(0x8A,0x6D,0x1F)
#define COL_AMBER_TX RGB(0xF5,0xC8,0x5A)
#define COL_RED_BG   RGB(0x3D,0x17,0x1D)
#define COL_RED_BD   RGB(0x8A,0x2F,0x38)
#define COL_RED_TX   RGB(0xF0,0x8A,0x8A)
#define COL_LIST_BG  RGB(0x1B,0x15,0x30)
#define COL_LIST_ALT RGB(0x1F,0x19,0x38)
#define COL_LIST_SEL RGB(0x3A,0x2C,0x6B)

// ---- custom window messages ----
#define WM_APP_SCAN_PROGRESS (WM_APP + 1)
#define WM_APP_SCAN_DONE     (WM_APP + 2)
#define WM_APP_DUP_DONE      (WM_APP + 3)
#define WM_APP_CLEAN_DONE    (WM_APP + 4)
#define WM_APP_MON_EVENT     (WM_APP + 5)
#define WM_APP_ANIM_TICK     (WM_APP + 6)

// ---- helpers ----
void  FmtSize(ULONGLONG bytes, wchar_t* out, int cch);
void  FmtTime(const FILETIME* ft, wchar_t* out, int cch);       // "2026-12-05 22:10"
void  FmtDateShort(const FILETIME* ft, wchar_t* out, int cch);  // "05 Dec 2026"
void  FmtAgo(const FILETIME* ft, wchar_t* out, int cch);        // "3 days ago"
BOOL  FileTimeFromNowMinus(FILETIME* out, ULONGLONG secondsAgo);
ULONGLONG FileTimeToU64(const FILETIME* ft);
void  U64ToFileTime(ULONGLONG v, FILETIME* ft);

// Run a console command fully hidden; returns exit code, -1 on failure.
long  RunHiddenA(const char* cmdline);
// Run powercfg; returns exit code.
long  RunPowerCfg(const char* args);

BOOL  IsElevated(void);
void  RestartAsAdmin(HWND hwnd);
BOOL  FileExistsW(const wchar_t* path);
ULONGLONG DirSizeQuick(const wchar_t* path, volatile LONG* cancel, ULONGLONG* fileCount);

// Hibernate: 1 on, 0 off, -1 unknown.
int   HiberState(void);
BOOL  HiberSet(BOOL on);   // needs admin; returns success

// Known paths (no trailing backslash unless noted).
BOOL  GetUserTempPath(wchar_t* out, int cch);
BOOL  GetLocalAppDataPath(wchar_t* out, int cch);
BOOL  GetRoamingAppDataPath(wchar_t* out, int cch);
void  PathJoin2(wchar_t* out, int cch, const wchar_t* a, const wchar_t* b);

#endif
