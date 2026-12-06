// DiskLens — main.c
// App shell: Fluent NavigationView-style sidebar (240px) + one task per
// page. Pages: Overview, Scan, Cleanup, Duplicates, Largest Files,
// Live Monitor, Drive Lock, Settings, Help. Dark purple theme, Segoe UI,
// 4px spacing grid, empty states, status feedback on every action.
// Scan / monitor / cleanup / lock work happens on worker threads; the
// UI thread only paints and posts messages.
#include "common.h"
#include "model.h"
#include "scanner.h"
#include "rules.h"
#include "cleanup.h"
#include "monitor.h"
#include "lock.h"
#include "hashutil.h"
#include "ui.h"

#define WM_APP_LOCK_DONE (WM_APP + 7)

static const wchar_t CLASS_NAME[] = L"DiskLensWindow";
static const wchar_t APP_TITLE[] = L"DiskLens";

// ---- pages ----
enum {
    PAGE_OVERVIEW = 0, PAGE_SCAN, PAGE_CLEANUP, PAGE_DUPES, PAGE_LARGEST,
    PAGE_MONITOR, PAGE_LOCK, PAGE_SETTINGS, PAGE_HELP, PAGE_COUNT
};
static const wchar_t* g_pageTitle[PAGE_COUNT] = {
    L"Overview", L"Scan", L"Cleanup", L"Duplicates", L"Largest Files",
    L"Live Monitor", L"Drive Lock", L"Settings", L"Help"
};
static const wchar_t* g_pageSub[PAGE_COUNT] = {
    L"How full is this drive, and where did the space go?",
    L"Every file on the drive, biggest first. Click one for details.",
    L"Safe leftovers only. Review, confirm, then clean.",
    L"Files with identical content — keep one, free the rest.",
    L"The biggest files on the drive, and the ones you forgot about.",
    L"Watch files appear as they are created, in real time.",
    L"Make a drive read-only so nothing can change on it.",
    L"Administrator mode, hibernate, and about DiskLens.",
    L"How to use DiskLens, and what it can and cannot tell you."
};
static const int g_navIcon[7] = { NAV_OVERVIEW, NAV_SCAN, NAV_CLEANUP, NAV_DUPES, NAV_LARGEST, NAV_MONITOR, NAV_LOCK };

// ---- control ids ----
enum {
    IDC_NAV_PRIMARY = 100, IDC_NAV_BOTTOM,
    IDC_DRIVE_COMBO = 110, IDC_SCAN_OV, IDC_SCAN_CANCEL, IDC_RESTART_OV,
    IDC_TOPFOLDERS = 115,
    IDC_SEARCH = 120, IDC_TIME_SLIDER, IDC_TIME_UNIT, IDC_TIME_APPLY, IDC_TIME_CLEAR,
    IDC_SCAN_PAGE, IDC_LIST_FILES, IDC_DETAILS,
    IDC_LIST_CLEAN = 140, IDC_CLEAN_RUN, IDC_CLEAN_REFRESH,
    IDC_DUP_FIND = 150, IDC_LIST_DUPES, IDC_DUP_DETAILS, IDC_DUP_DELETE,
    IDC_LARGEST_T1 = 160, IDC_LARGEST_T2, IDC_LIST_LARGEST,
    IDC_MON_START = 170, IDC_MON_STOP, IDC_LIST_MON,
    IDC_LIST_LOCK = 180, IDC_LOCK_TOGGLE, IDC_LOCK_REFRESH,
    IDC_HIB_TOGGLE = 190, IDC_RESTART_SETTINGS,
    IDC_HELP_TEXT = 200,
    IDC_FOCUS_SEARCH = 300
};

// ---- app state ----
static HINSTANCE g_hInst;
static HWND g_hwnd;
static UiFonts g_fonts;
static HBRUSH g_brBg, g_brCard, g_brList;
static int g_page = PAGE_OVERVIEW;
static BOOL g_elevated = FALSE;
static wchar_t g_drive[4] = L"C:";
static wchar_t g_status[512] = L"Ready.";
static ScanResult g_scan;
static HANDLE g_hScanThread = NULL;

// View model for the file lists (indices into g_scan.items).
static int* g_view = NULL;
static size_t g_viewCount = 0, g_viewCap = 0;
static int g_sortCol = 1;      // 0 name, 1 size, 2 created, 3 modified
static int g_sortDesc = 1;
static BOOL g_timeFilterOn = FALSE;
static ULONGLONG g_timeFilterSecs = 0;
static int g_timeValue = 30, g_timeUnit = 0; // 0 minutes, 1 hours, 2 days
static wchar_t g_search[128] = L"";
static float g_progShown = 0.0f; // eased scan progress
static Anim g_pageAnim;          // header settle animation
static BOOL g_animTimerOn = FALSE; // main 16ms timer runs only while something animates/scans

// Sidebar nav hover, tracked explicitly (see NavListProc). ODS_HOTLIGHT /
// ODS_SELECTED are NOT trusted for the highlight: an owner-draw listbox
// invalidates a deselected item without erasing it, so an item that only
// ever paints a fill when selected/hovered keeps its highlight forever.
static int g_navHover[2] = { -1, -1 }; // hovered item index; 0 = primary, 1 = bottom
static WNDPROC g_navOldProc[2] = { NULL, NULL };

// Duplicates
static DupGroup* g_dupGroups = NULL;
static int g_dupCount = 0, g_dupCap = 0;
static HANDLE g_hDupThread = NULL;

// Largest / forgotten
static int* g_largest = NULL; static size_t g_largestCount = 0;
static int* g_forgotten = NULL; static size_t g_forgottenCount = 0;
static int g_largestTab = 0; // 0 largest, 1 forgotten

// Cleanup
static CleanCat g_cats[16];
static int g_catCount = 0;
static volatile LONG g_cleanCancel = 0;
static ULONGLONG g_cleanFreed = 0;
static int g_cleanErrors = 0;
static BOOL g_cleanBusy = FALSE;

// Monitor
static Monitor g_mon;
static MonEvent* g_monLog[5000];
static int g_monLogCount = 0;

// Drive lock
static LockVolume g_locks[26];
static int g_lockCount = 0;
static BOOL g_lockBusy = FALSE;

// Page control registry (controls are created once, shown per page).
typedef struct { HWND h; int page; } PageCtl;
static PageCtl g_ctls[64];
static int g_ctlCount = 0;
static void RegCtl(HWND h, int page) {
    if (g_ctlCount < 64) { g_ctls[g_ctlCount].h = h; g_ctls[g_ctlCount].page = page; g_ctlCount++; }
}

// Layout rects (recomputed on WM_SIZE).
static RECT g_content;    // x=264..W-24, y=84..H-40
static RECT g_statusBar;
static int g_winW = 1120, g_winH = 720;

static void SetStatus(const wchar_t* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    _vsnwprintf(g_status, 512, fmt, ap);
    va_end(ap);
    g_status[511] = 0;
    InvalidateRect(g_hwnd, &g_statusBar, FALSE);
}

// ---------------- view model ----------------

static int CmpView(const void* a, const void* b) {
    int ia = *(const int*)a, ib = *(const int*)b;
    const FileEntry* fa = &g_scan.items[ia];
    const FileEntry* fb = &g_scan.items[ib];
    int r = 0;
    switch (g_sortCol) {
    case 0: r = _wcsicmp(fa->path, fb->path); break;
    case 1: r = fa->size < fb->size ? -1 : fa->size > fb->size ? 1 : 0; break;
    case 2: r = CompareFileTime(&fa->created, &fb->created); break;
    case 3: r = CompareFileTime(&fa->modified, &fb->modified); break;
    }
    return g_sortDesc ? -r : r;
}

static BOOL NameMatches(const wchar_t* path) {
    if (!g_search[0]) return TRUE;
    const wchar_t* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    return PathContains(name, g_search);
}

static void RebuildView(void) {
    FILETIME cutoff;
    if (g_timeFilterOn) FileTimeFromNowMinus(&cutoff, g_timeFilterSecs);
    free(g_view); g_view = NULL; g_viewCount = 0; g_viewCap = 0;
    for (size_t i = 0; i < g_scan.count; i++) {
        FileEntry* e = &g_scan.items[i];
        if (e->isDir) continue;
        if (g_timeFilterOn && CompareFileTime(&e->created, &cutoff) < 0) continue;
        if (!NameMatches(e->path)) continue;
        if (g_viewCount >= g_viewCap) {
            size_t nc = g_viewCap ? g_viewCap * 2 : 4096;
            int* nv = (int*)realloc(g_view, nc * sizeof(int));
            if (!nv) return;
            g_view = nv; g_viewCap = nc;
        }
        g_view[g_viewCount++] = (int)i;
    }
    if (g_viewCount > 1) qsort(g_view, g_viewCount, sizeof(int), CmpView);
}

static int CmpSizeDesc(const void* a, const void* b) {
    const FileEntry* fa = &g_scan.items[*(const int*)a];
    const FileEntry* fb = &g_scan.items[*(const int*)b];
    return fa->size < fb->size ? 1 : fa->size > fb->size ? -1 : 0;
}

// Top-100 largest (same filters as Scan) + forgotten big files.
static void RebuildLargest(void) {
    free(g_largest); g_largest = NULL; g_largestCount = 0;
    free(g_forgotten); g_forgotten = NULL; g_forgottenCount = 0;
    if (g_viewCount == 0) return;
    int* tmp = (int*)malloc(g_viewCount * sizeof(int));
    if (!tmp) return;
    memcpy(tmp, g_view, g_viewCount * sizeof(int));
    qsort(tmp, g_viewCount, sizeof(int), CmpSizeDesc);
    size_t n = g_viewCount < 100 ? g_viewCount : 100;
    g_largest = (int*)malloc(n * sizeof(int));
    if (g_largest) { memcpy(g_largest, tmp, n * sizeof(int)); g_largestCount = n; }
    // Forgotten: >= 50 MB and not opened in 180 days.
    FILETIME cutoff;
    FileTimeFromNowMinus(&cutoff, 180ULL * 86400ULL);
    size_t cap = 0;
    for (size_t i = 0; i < g_viewCount; i++) {
        FileEntry* e = &g_scan.items[tmp[i]];
        if (e->size < 50ULL * 1024 * 1024) continue;
        if (CompareFileTime(&e->accessed, &cutoff) >= 0) continue;
        if (g_forgottenCount >= cap) {
            size_t nc = cap ? cap * 2 : 64;
            int* nf = (int*)realloc(g_forgotten, nc * sizeof(int));
            if (!nf) break;
            g_forgotten = nf; cap = nc;
        }
        g_forgotten[g_forgottenCount++] = tmp[i];
        if (g_forgottenCount >= 200) break;
    }
    free(tmp);
}

// ---------------- animation timer (on demand, never a permanent loop) ----------------
// The 16ms timer only runs while something is actually moving (page settle,
// button hover fade, scan progress). When everything settles it is killed,
// so the app never repaints at 60fps forever.
static void EnsureAnimTimer(void) {
    if (!g_animTimerOn && g_hwnd) {
        SetTimer(g_hwnd, 1, 16, NULL);
        g_animTimerOn = TRUE;
    }
}

// Called by the UI toolkit (ui.c) when a button hover fade is mid-flight,
// so the fade can finish even if the timer was stopped while idle.
void UiAnimKick(void) { EnsureAnimTimer(); }

// The Cancel button exists only while a scan is actually running.
static void UpdateCancelButton(void) {
    HWND b = GetDlgItem(g_hwnd, IDC_SCAN_CANCEL);
    if (!b) return;
    BOOL show = (g_page == PAGE_OVERVIEW && g_scan.running);
    ShowWindow(b, show ? SW_SHOW : SW_HIDE);
    EnableWindow(b, show);
}

// ---------------- scan control ----------------

static void StartScan(void) {
    if (g_scan.running) return;
    ScanResultFree(&g_scan);
    ScanResultInit(&g_scan);
    g_scan.running = 1; // set here (not only in the worker thread) so the UI state is exact
    wcsncpy(g_scan.root, g_drive, 7);
    free(g_view); g_view = NULL; g_viewCount = 0;
    free(g_largest); g_largest = NULL; g_largestCount = 0;
    free(g_forgotten); g_forgotten = NULL; g_forgottenCount = 0;
    g_progShown = 0.0f;
    ScanJob* job = (ScanJob*)malloc(sizeof(ScanJob));
    job->hwnd = g_hwnd;
    wcsncpy(job->drive, g_drive, 3);
    job->out = &g_scan;
    g_hScanThread = CreateThread(NULL, 0, ScanThread, job, 0, NULL);
    SetStatus(L"Scanning %s …", g_drive);
    EnsureAnimTimer();
    UpdateCancelButton();
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void CancelScan(void) {
    if (g_scan.running) {
        g_scan.cancel = 1;
        EnableWindow(GetDlgItem(g_hwnd, IDC_SCAN_CANCEL), FALSE); // no double-cancel while stopping
        SetStatus(L"Cancelling scan…");
    }
}

// ---------------- duplicates (worker thread) ----------------

static int CmpDupSize(const void* a, const void* b) {
    const FileEntry* fa = &g_scan.items[*(const int*)a];
    const FileEntry* fb = &g_scan.items[*(const int*)b];
    if (fa->size != fb->size) return fa->size < fb->size ? -1 : 1;
    return _wcsicmp(fa->path, fb->path);
}

static DWORD WINAPI DupThread(LPVOID p) {
    (void)p;
    // Free old groups.
    for (int i = 0; i < g_dupCount; i++) free(g_dupGroups[i].indices);
    free(g_dupGroups); g_dupGroups = NULL; g_dupCount = 0; g_dupCap = 0;
    size_t n = g_scan.fileCount;
    if (n < 2) { PostMessageW(g_hwnd, WM_APP_DUP_DONE, 0, 0); return 0; }
    int* idx = (int*)malloc(n * sizeof(int));
    if (!idx) { PostMessageW(g_hwnd, WM_APP_DUP_DONE, 0, 0); return 0; }
    size_t m = 0;
    for (size_t i = 0; i < g_scan.count; i++)
        if (!g_scan.items[i].isDir && g_scan.items[i].size > 0) idx[m++] = (int)i;
    qsort(idx, m, sizeof(int), CmpDupSize);
    size_t i = 0;
    while (i < m) {
        size_t j = i + 1;
        while (j < m && g_scan.items[idx[j]].size == g_scan.items[idx[i]].size) j++;
        if (j - i >= 2) {
            // Hash every file in this size group, then group by hash.
            // (Files are only read when another file shares their size.)
            typedef struct { unsigned long long h; int idx; } Pair;
            size_t gc = j - i;
            Pair* pairs = (Pair*)malloc(gc * sizeof(Pair));
                if (pairs) {
                    size_t pc = 0;
                    for (size_t k = i; k < j; k++) {
                        unsigned long long h = 0;
                        if (HashFileFNV(g_scan.items[idx[k]].path, &h)) {
                            pairs[pc].h = h; pairs[pc].idx = idx[k]; pc++;
                        }
                    }
                    // sort pairs by hash
                    for (size_t a = 1; a < pc; a++) {
                        Pair tmp = pairs[a]; size_t b = a;
                        while (b > 0 && pairs[b - 1].h > tmp.h) { pairs[b] = pairs[b - 1]; b--; }
                        pairs[b] = tmp;
                    }
                    size_t a = 0;
                    while (a < pc) {
                        size_t b = a + 1;
                        while (b < pc && pairs[b].h == pairs[a].h) b++;
                        if (b - a >= 2) {
                            if (g_dupCount >= g_dupCap) {
                                int nc = g_dupCap ? g_dupCap * 2 : 16;
                                DupGroup* ng = (DupGroup*)realloc(g_dupGroups, nc * sizeof(DupGroup));
                                if (!ng) break;
                                g_dupGroups = ng; g_dupCap = nc;
                            }
                            DupGroup* g = &g_dupGroups[g_dupCount];
                            ZeroMemory(g, sizeof(*g));
                            g->size = g_scan.items[pairs[a].idx].size;
                            g->hash = pairs[a].h;
                            g->cap = (int)(b - a);
                            g->indices = (int*)malloc(g->cap * sizeof(int));
                            g->count = 0;
                            for (size_t k = a; k < b; k++) g->indices[g->count++] = pairs[k].idx;
                            g->wasted = g->size * (ULONGLONG)(g->count - 1);
                            g_dupCount++;
                        }
                        a = b;
                    }
                    free(pairs);
                }
        }
        i = j;
    }
    free(idx);
    PostMessageW(g_hwnd, WM_APP_DUP_DONE, (WPARAM)g_dupCount, 0);
    return 0;
}

// ---------------- cleanup threads ----------------

static DWORD WINAPI CleanSizeThread(LPVOID p) {
    (void)p;
    CleanupComputeSizes(g_cats, g_catCount, &g_cleanCancel);
    PostMessageW(g_hwnd, WM_APP_CLEAN_DONE, 1, 0);
    return 0;
}

static DWORD WINAPI CleanRunThread(LPVOID p) {
    (void)p;
    int errors = 0;
    g_cleanFreed = CleanupDeleteSelected(g_cats, g_catCount, &errors, &g_cleanCancel);
    g_cleanErrors = errors;
    PostMessageW(g_hwnd, WM_APP_CLEAN_DONE, 2, 0);
    return 0;
}

// ---------------- drive lock thread ----------------

static DWORD WINAPI LockThread(LPVOID p) {
    (void)p;
    g_lockCount = LockListVolumes(g_locks, 26);
    if (g_elevated) {
        for (int i = 0; i < g_lockCount; i++)
            LockRefreshState(&g_locks[i]);
    }
    PostMessageW(g_hwnd, WM_APP_LOCK_DONE, 0, 0);
    return 0;
}

// ---------------- list helpers ----------------

static void LvInitColumns(HWND lv, const wchar_t* names[], const int widths[], int n) {
    LVCOLUMNW col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    for (int i = 0; i < n; i++) {
        col.pszText = (LPWSTR)names[i];
        col.cx = widths[i];
        col.iSubItem = i;
        ListView_InsertColumn(lv, i, &col);
    }
}

static HWND LvCreate(HWND parent, int id, DWORD style) {
    return CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_TABSTOP | style,
        0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
}

// ---------------- page switching ----------------

static void ShowPage(int page) {
    if (page < 0 || page >= PAGE_COUNT) return;
    g_page = page;
    // Header settle only: the new page's controls are shown instantly, the
    // header eases 8px into place. Content and header are never two pages
    // at once — the animation is one small settle, not a transition.
    AnimInit(&g_pageAnim, 0, 10);
    AnimSet(&g_pageAnim, 1.0f);
    EnsureAnimTimer();
    for (int i = 0; i < g_ctlCount; i++)
        ShowWindow(g_ctls[i].h, g_ctls[i].page == page ? SW_SHOW : SW_HIDE);
    UpdateCancelButton(); // the page loop above would re-show Cancel; hide it unless scanning
    // Page-enter refresh.
    if (page == PAGE_CLEANUP && g_catCount == 0) {
        g_catCount = CleanupBuildList(g_cats, 16, g_elevated);
        g_cleanCancel = 0;
        CreateThread(NULL, 0, CleanSizeThread, NULL, 0, NULL);
        SetStatus(L"Measuring safe cleanup items…");
    }
    if (page == PAGE_LOCK && !g_lockBusy) {
        g_lockBusy = TRUE;
        CreateThread(NULL, 0, LockThread, NULL, 0, NULL);
        SetStatus(L"Reading drives…");
    }
    ListBox_SetCurSel(GetDlgItem(g_hwnd, IDC_NAV_PRIMARY),
        page < 7 ? page : -1);
    ListBox_SetCurSel(GetDlgItem(g_hwnd, IDC_NAV_BOTTOM),
        page == PAGE_SETTINGS ? 0 : page == PAGE_HELP ? 1 : -1);
    // Hover is explicitly tracked: clear it on page change and force both
    // nav lists to redraw every item from current state, so no stale
    // highlight can survive a page switch.
    g_navHover[0] = -1; g_navHover[1] = -1;
    InvalidateRect(GetDlgItem(g_hwnd, IDC_NAV_PRIMARY), NULL, FALSE);
    InvalidateRect(GetDlgItem(g_hwnd, IDC_NAV_BOTTOM), NULL, FALSE);
    InvalidateRect(g_hwnd, NULL, FALSE);
}

// ---------------- details panel ----------------

static void ShowFileDetails(int viewIndex) {
    HWND ed = GetDlgItem(g_hwnd, IDC_DETAILS);
    if (viewIndex < 0 || (size_t)viewIndex >= g_viewCount) {
        SetWindowTextW(ed, L"Select a file above to see where it lives, when it was made, and whether it is safe to delete.");
        return;
    }
    FileEntry* e = &g_scan.items[g_view[viewIndex]];
    wchar_t size[32], created[32], modified[32], accessed[32];
    wchar_t owner[280], app[256], likely[64], why[512], reason[256];
    FmtSize(e->size, size, 32);
    FmtTime(&e->created, created, 32);
    FmtTime(&e->modified, modified, 32);
    FmtTime(&e->accessed, accessed, 32);
    if (!OwnerForFile(e->path, owner, 280)) wcscpy(owner, L"(could not read)");
    if (!OwningAppForFile(e->path, app, 256)) {
        LikelyAppForPath(e->path, likely, 64);
        _snwprintf(app, 256, L"%s (best guess)", likely);
        app[255] = 0;
    }
    WhyForPath(e->path, why, 512);
    Verdict v = VerdictForPath(e->path, reason, 256);
    wchar_t buf[2048];
    _snwprintf(buf, 2048,
        L"Path: %s\r\nSize: %s\r\nCreated: %s      Modified: %s      Last opened: %s\r\n"
        L"Owner: %s\r\nOpens with: %s\r\nSafety: %s — %s\r\nWhy it exists: %s",
        e->path, size, created, modified, accessed, owner, app,
        VerdictName(v), reason, why);
    buf[2047] = 0;
    SetWindowTextW(ed, buf);
}

// ---------------- layout ----------------

static void LayoutControls(void) {
    RECT rc; GetClientRect(g_hwnd, &rc);
    g_winW = rc.right; g_winH = rc.bottom;
    int cx = 264, cw = g_winW - 264 - 24;
    int cy = 84, ch = g_winH - 84 - 40;
    g_content.left = cx; g_content.top = cy;
    g_content.right = cx + cw; g_content.bottom = cy + ch;
    g_statusBar.left = 0; g_statusBar.top = g_winH - 28;
    g_statusBar.right = g_winW; g_statusBar.bottom = g_winH;

    HWND h;
    // Sidebar listboxes.
    h = GetDlgItem(g_hwnd, IDC_NAV_PRIMARY);
    MoveWindow(h, 12, 96, 216, g_winH - 96 - 112, TRUE);
    h = GetDlgItem(g_hwnd, IDC_NAV_BOTTOM);
    MoveWindow(h, 12, g_winH - 104, 216, 92, TRUE);

    // Overview.
    h = GetDlgItem(g_hwnd, IDC_DRIVE_COMBO);
    MoveWindow(h, cx, cy + 8, 180, 28, TRUE);
    h = GetDlgItem(g_hwnd, IDC_SCAN_OV);
    MoveWindow(h, cx + 192, cy + 8, 130, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_SCAN_CANCEL);
    MoveWindow(h, cx + 330, cy + 8, 110, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_RESTART_OV);
    MoveWindow(h, cx + cw - 220, cy + 48, 220, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_TOPFOLDERS);
    MoveWindow(h, cx, cy + 312, cw, ch - 312, TRUE);

    // Scan page.
    h = GetDlgItem(g_hwnd, IDC_SEARCH);
    MoveWindow(h, cx, cy + 8, 260, 28, TRUE);
    h = GetDlgItem(g_hwnd, IDC_TIME_SLIDER);
    MoveWindow(h, cx + 280, cy + 8, 220, 28, TRUE);
    h = GetDlgItem(g_hwnd, IDC_TIME_UNIT);
    MoveWindow(h, cx + 508, cy + 8, 110, 28, TRUE);
    h = GetDlgItem(g_hwnd, IDC_TIME_APPLY);
    MoveWindow(h, cx + 626, cy + 8, 90, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_TIME_CLEAR);
    MoveWindow(h, cx + 724, cy + 8, 90, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_SCAN_PAGE);
    MoveWindow(h, cx + cw - 130, cy + 8, 130, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LIST_FILES);
    MoveWindow(h, cx, cy + 48, cw, ch - 48 - 150, TRUE);
    h = GetDlgItem(g_hwnd, IDC_DETAILS);
    MoveWindow(h, cx, cy + ch - 142, cw, 142, TRUE);

    // Cleanup.
    h = GetDlgItem(g_hwnd, IDC_LIST_CLEAN);
    MoveWindow(h, cx, cy + 8, cw, ch - 8 - 90, TRUE);
    h = GetDlgItem(g_hwnd, IDC_CLEAN_REFRESH);
    MoveWindow(h, cx, cy + ch - 78, 130, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_CLEAN_RUN);
    MoveWindow(h, cx + cw - 190, cy + ch - 78, 190, 30, TRUE);

    // Duplicates.
    h = GetDlgItem(g_hwnd, IDC_DUP_FIND);
    MoveWindow(h, cx, cy + 8, 170, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_DUP_DELETE);
    MoveWindow(h, cx + cw - 260, cy + 8, 260, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LIST_DUPES);
    MoveWindow(h, cx, cy + 48, cw, ch - 48 - 150, TRUE);
    h = GetDlgItem(g_hwnd, IDC_DUP_DETAILS);
    MoveWindow(h, cx, cy + ch - 142, cw, 142, TRUE);

    // Largest.
    h = GetDlgItem(g_hwnd, IDC_LARGEST_T1);
    MoveWindow(h, cx, cy + 8, 130, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LARGEST_T2);
    MoveWindow(h, cx + 138, cy + 8, 160, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LIST_LARGEST);
    MoveWindow(h, cx, cy + 48, cw, ch - 48, TRUE);

    // Monitor.
    h = GetDlgItem(g_hwnd, IDC_MON_START);
    MoveWindow(h, cx, cy + 8, 170, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_MON_STOP);
    MoveWindow(h, cx + 178, cy + 8, 110, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LIST_MON);
    MoveWindow(h, cx, cy + 48, cw, ch - 48, TRUE);

    // Drive lock.
    h = GetDlgItem(g_hwnd, IDC_LIST_LOCK);
    MoveWindow(h, cx, cy + 8, cw, ch - 8 - 170, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LOCK_TOGGLE);
    MoveWindow(h, cx + 8, cy + ch - 150, 56, 28, TRUE);
    h = GetDlgItem(g_hwnd, IDC_LOCK_REFRESH);
    MoveWindow(h, cx + cw - 130, cy + ch - 154, 130, 30, TRUE);

    // Settings.
    h = GetDlgItem(g_hwnd, IDC_RESTART_SETTINGS);
    MoveWindow(h, cx, cy + 56, 220, 30, TRUE);
    h = GetDlgItem(g_hwnd, IDC_HIB_TOGGLE);
    MoveWindow(h, cx, cy + 156, 56, 28, TRUE);

    // Help.
    h = GetDlgItem(g_hwnd, IDC_HELP_TEXT);
    MoveWindow(h, cx, cy + 8, cw, ch - 8, TRUE);
}

// ---------------- sidebar nav hover (explicit tracking) ----------------

static int NavSlot(HWND hwnd) {
    if (hwnd == GetDlgItem(g_hwnd, IDC_NAV_PRIMARY)) return 0;
    if (hwnd == GetDlgItem(g_hwnd, IDC_NAV_BOTTOM)) return 1;
    return -1;
}

static void NavInvalidateItem(HWND hwnd, int idx) {
    if (idx < 0) return;
    RECT rc;
    if (SendMessageW(hwnd, LB_GETITEMRECT, (WPARAM)idx, (LPARAM)&rc) != LB_ERR)
        InvalidateRect(hwnd, &rc, FALSE);
}

// Subclass proc for both nav listboxes: tracks the hovered item index
// explicitly and clears it on mouse-leave, so the hover fill can never
// stick. Everything else is passed to the listbox's own proc.
static LRESULT CALLBACK NavListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int slot = NavSlot(hwnd);
    WNDPROC old = (slot >= 0) ? g_navOldProc[slot] : NULL;
    switch (msg) {
    case WM_MOUSEMOVE: {
        if (slot >= 0) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            LRESULT r = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lp);
            int idx = (HIWORD(r) == 0) ? (int)(short)LOWORD(r) : -1;
            if (idx != g_navHover[slot]) {
                NavInvalidateItem(hwnd, g_navHover[slot]);
                g_navHover[slot] = idx;
                NavInvalidateItem(hwnd, idx);
            }
        }
        break;
    }
    case WM_MOUSELEAVE:
        if (slot >= 0 && g_navHover[slot] >= 0) {
            NavInvalidateItem(hwnd, g_navHover[slot]);
            g_navHover[slot] = -1;
        }
        break;
    }
    return old ? CallWindowProcW(old, hwnd, msg, wp, lp)
               : DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------- creation ----------------

static void AddNavItems(HWND lb, const wchar_t* items[], int n) {
    for (int i = 0; i < n; i++)
        ListBox_AddString(lb, items[i]);
}

static void CreateControls(void) {
    // Sidebar nav (owner-draw listboxes).
    HWND nav = CreateWindowExW(0, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_HASSTRINGS | WS_VSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_NAV_PRIMARY, g_hInst, NULL);
    const wchar_t* items[7] = { L"Overview", L"Scan", L"Cleanup", L"Duplicates", L"Largest Files", L"Live Monitor", L"Drive Lock" };
    AddNavItems(nav, items, 7);
    for (int i = 0; i < 7; i++) ListBox_SetItemData(nav, i, i);
    HWND navB = CreateWindowExW(0, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_HASSTRINGS,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_NAV_BOTTOM, g_hInst, NULL);
    const wchar_t* itemsB[2] = { L"Settings", L"Help" };
    AddNavItems(navB, itemsB, 2);
    ListBox_SetItemData(navB, 0, PAGE_SETTINGS);
    ListBox_SetItemData(navB, 1, PAGE_HELP);
    // Subclass both nav lists so hover is tracked explicitly (see NavListProc).
    g_navOldProc[0] = (WNDPROC)SetWindowLongPtrW(nav, GWLP_WNDPROC, (LONG_PTR)NavListProc);
    g_navOldProc[1] = (WNDPROC)SetWindowLongPtrW(navB, GWLP_WNDPROC, (LONG_PTR)NavListProc);

    // Overview.
    HWND combo = CreateWindowExW(0, L"COMBOBOX", L"",
        WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_DRIVE_COMBO, g_hInst, NULL);
    SendMessageW(combo, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    DWORD mask = GetLogicalDrives();
    int selIdx = 0, idx = 0;
    for (int i = 0; i < 26; i++) {
        if (!(mask & (1u << i))) continue;
        wchar_t root[4] = { (wchar_t)('A' + i), L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_FIXED) continue;
        wchar_t label[8];
        _snwprintf(label, 8, L"%c: drive", 'A' + i);
        label[7] = 0;
        ComboBox_AddString(combo, label);
        ComboBox_SetItemData(combo, idx, i);
        if (towupper(g_drive[0]) == 'A' + i) selIdx = idx;
        idx++;
    }
    ComboBox_SetCurSel(combo, selIdx);
    RegCtl(combo, PAGE_OVERVIEW);
    RegCtl(UiCreateButton(g_hwnd, IDC_SCAN_OV, 0, 0, 10, 10, L"Scan drive", TRUE), PAGE_OVERVIEW);
    RegCtl(UiCreateButton(g_hwnd, IDC_SCAN_CANCEL, 0, 0, 10, 10, L"Cancel", FALSE), PAGE_OVERVIEW);
    RegCtl(UiCreateButton(g_hwnd, IDC_RESTART_OV, 0, 0, 10, 10, L"Restart as administrator", FALSE), PAGE_OVERVIEW);
    HWND topf = LvCreate(g_hwnd, IDC_TOPFOLDERS, WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* tfCols[] = { L"Folder", L"Size", L"Files" };
    int tfW[] = { 420, 140, 120 };
    LvInitColumns(topf, tfCols, tfW, 3);
    ListView_SetExtendedListViewStyle(topf, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(topf, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(topf, PAGE_OVERVIEW);

    // Scan page.
    HWND search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_SEARCH, g_hInst, NULL);
    SendMessageW(search, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SendMessageW(search, EM_SETCUEBANNER, FALSE, (LPARAM)L"Filter by name…  (Ctrl+F)");
    RegCtl(search, PAGE_SCAN);
    HWND slider = UiSliderCreate(g_hwnd, IDC_TIME_SLIDER, 0, 0, 10, 10, 5, 59, 30);
    RegCtl(slider, PAGE_SCAN);
    HWND unit = CreateWindowExW(0, L"COMBOBOX", L"",
        WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_TIME_UNIT, g_hInst, NULL);
    SendMessageW(unit, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    ComboBox_AddString(unit, L"Minutes");
    ComboBox_AddString(unit, L"Hours");
    ComboBox_AddString(unit, L"Days");
    ComboBox_SetCurSel(unit, 0);
    RegCtl(unit, PAGE_SCAN);
    RegCtl(UiCreateButton(g_hwnd, IDC_TIME_APPLY, 0, 0, 10, 10, L"Apply filter", TRUE), PAGE_SCAN);
    RegCtl(UiCreateButton(g_hwnd, IDC_TIME_CLEAR, 0, 0, 10, 10, L"Clear", FALSE), PAGE_SCAN);
    RegCtl(UiCreateButton(g_hwnd, IDC_SCAN_PAGE, 0, 0, 10, 10, L"Scan drive", TRUE), PAGE_SCAN);
    HWND files = LvCreate(g_hwnd, IDC_LIST_FILES, WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* fCols[] = { L"Name", L"Size", L"Created", L"Modified", L"Safety" };
    int fW[] = { 320, 110, 120, 120, 110 };
    LvInitColumns(files, fCols, fW, 5);
    ListView_SetExtendedListViewStyle(files, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(files, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(files, PAGE_SCAN);
    HWND det = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_DETAILS, g_hInst, NULL);
    SendMessageW(det, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SetWindowTextW(det, L"Select a file above to see where it lives, when it was made, and whether it is safe to delete.");
    RegCtl(det, PAGE_SCAN);

    // Cleanup.
    HWND cl = LvCreate(g_hwnd, IDC_LIST_CLEAN, WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS);
    const wchar_t* cCols[] = { L"Safe item", L"Size", L"Status" };
    int cW[] = { 380, 130, 220 };
    LvInitColumns(cl, cCols, cW, 3);
    ListView_SetExtendedListViewStyle(cl, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_CHECKBOXES);
    SendMessageW(cl, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(cl, PAGE_CLEANUP);
    RegCtl(UiCreateButton(g_hwnd, IDC_CLEAN_REFRESH, 0, 0, 10, 10, L"Re-measure", FALSE), PAGE_CLEANUP);
    RegCtl(UiCreateButton(g_hwnd, IDC_CLEAN_RUN, 0, 0, 10, 10, L"Clean selected", TRUE), PAGE_CLEANUP);

    // Duplicates.
    RegCtl(UiCreateButton(g_hwnd, IDC_DUP_FIND, 0, 0, 10, 10, L"Find duplicates", TRUE), PAGE_DUPES);
    RegCtl(UiCreateButton(g_hwnd, IDC_DUP_DELETE, 0, 0, 10, 10, L"Delete selected (keep one copy)", FALSE), PAGE_DUPES);
    HWND dup = LvCreate(g_hwnd, IDC_LIST_DUPES, WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* dCols[] = { L"File", L"Copies", L"Size each", L"Wasted space" };
    int dW[] = { 380, 80, 120, 140 };
    LvInitColumns(dup, dCols, dW, 4);
    ListView_SetExtendedListViewStyle(dup, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(dup, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(dup, PAGE_DUPES);
    HWND dd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_DUP_DETAILS, g_hInst, NULL);
    SendMessageW(dd, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SetWindowTextW(dd, L"Select a duplicate group to see every copy of that file.");
    RegCtl(dd, PAGE_DUPES);

    // Largest.
    RegCtl(UiCreateButton(g_hwnd, IDC_LARGEST_T1, 0, 0, 10, 10, L"Largest", TRUE), PAGE_LARGEST);
    RegCtl(UiCreateButton(g_hwnd, IDC_LARGEST_T2, 0, 0, 10, 10, L"Forgotten", FALSE), PAGE_LARGEST);
    HWND lg = LvCreate(g_hwnd, IDC_LIST_LARGEST, WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* lCols[] = { L"Name", L"Size", L"Last opened", L"Path" };
    int lW[] = { 260, 110, 130, 420 };
    LvInitColumns(lg, lCols, lW, 4);
    ListView_SetExtendedListViewStyle(lg, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(lg, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(lg, PAGE_LARGEST);

    // Monitor.
    RegCtl(UiCreateButton(g_hwnd, IDC_MON_START, 0, 0, 10, 10, L"Start monitoring", TRUE), PAGE_MONITOR);
    RegCtl(UiCreateButton(g_hwnd, IDC_MON_STOP, 0, 0, 10, 10, L"Stop", FALSE), PAGE_MONITOR);
    HWND mon = LvCreate(g_hwnd, IDC_LIST_MON, WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* mCols[] = { L"Time", L"Event", L"Likely app", L"Path" };
    int mW[] = { 90, 90, 150, 520 };
    LvInitColumns(mon, mCols, mW, 4);
    ListView_SetExtendedListViewStyle(mon, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(mon, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(mon, PAGE_MONITOR);

    // Drive lock.
    HWND lk = LvCreate(g_hwnd, IDC_LIST_LOCK, WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL);
    const wchar_t* kCols[] = { L"Drive", L"Label", L"Type", L"File system", L"Size", L"Free", L"Lock state" };
    int kW[] = { 70, 160, 100, 100, 120, 120, 130 };
    LvInitColumns(lk, kCols, kW, 7);
    ListView_SetExtendedListViewStyle(lk, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(lk, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    RegCtl(lk, PAGE_LOCK);
    HWND tog = UiToggleCreate(g_hwnd, IDC_LOCK_TOGGLE, 0, 0, FALSE);
    RegCtl(tog, PAGE_LOCK);
    RegCtl(UiCreateButton(g_hwnd, IDC_LOCK_REFRESH, 0, 0, 10, 10, L"Refresh", FALSE), PAGE_LOCK);

    // Settings.
    RegCtl(UiCreateButton(g_hwnd, IDC_RESTART_SETTINGS, 0, 0, 10, 10, L"Restart as administrator", TRUE), PAGE_SETTINGS);
    HWND hib = UiToggleCreate(g_hwnd, IDC_HIB_TOGGLE, 0, 0, HiberState() == 1);
    RegCtl(hib, PAGE_SETTINGS);

    // Help.
    HWND help = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
        0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)IDC_HELP_TEXT, g_hInst, NULL);
    SendMessageW(help, WM_SETFONT, (WPARAM)g_fonts.body, TRUE);
    SetWindowTextW(help,
        L"HOW TO USE DISKLENS\r\n\r\n"
        L"1. Overview — pick a drive and press Scan. The bar shows how full it is; the cards show the headline numbers; the list shows the biggest folders.\r\n"
        L"2. Scan — every file, biggest first. Use the slider to show only files created in the last 5 minutes … 90 days, or type in the filter box (Ctrl+F). Click a file for the details panel: path, dates, owner, the app that opens it, a safety verdict, and why it exists.\r\n"
        L"3. Cleanup — only safe (green) leftovers are listed. Tick what you want, press Clean selected, confirm, and DiskLens deletes just those.\r\n"
        L"4. Duplicates — Find duplicates groups identical files (same size + same content). Deleting keeps one copy of each group.\r\n"
        L"5. Largest Files — the top 100 biggest files. The Forgotten tab shows big files you have not opened in 6 months.\r\n"
        L"6. Live Monitor — press Start monitoring and watch files appear as they are created. It only sees what happens while it is running.\r\n"
        L"7. Drive Lock — pick a non-system drive and flip the switch to make it read-only. Flip it back to unlock. The lock stays on until you turn it off, even after a restart.\r\n\r\n"
        L"SAFETY RULES\r\n\r\n"
        L"- Green (Safe): temp files, caches, update leftovers, Recycle Bin. They rebuild themselves.\r\n"
        L"- Yellow (Caution): Downloads, crash dumps, old Windows installs. Check before you delete.\r\n"
        L"- Red (Don't touch): Windows, Program Files, your documents and photos, app settings. Never delete these by hand — uninstall the app instead.\r\n\r\n"
        L"HONEST LIMITS\r\n\r\n"
        L"- Windows does not record which process created a file. The Live Monitor logs creations instantly with a best-guess app from the folder; files created before monitoring started cannot be attributed to any process.\r\n"
        L"- Without administrator rights, DiskLens can only read what your account can read. Some system folders stay hidden, and system cleanup, hibernate and Drive Lock need admin. Use Settings to restart as administrator.\r\n"
        L"- The fast MFT scan needs admin. Without it, DiskLens uses a standard scan, which is slower.\r\n"
        L"- Last-opened dates can be stale: Windows often has last-access updates turned off.\r\n\r\n"
        L"SHORTCUTS\r\n\r\n"
        L"Ctrl+F — jump to the name filter on the Scan page.  Tab / Shift+Tab — move between controls.  Arrow keys — move in lists and sliders.  Esc — close dialogs.");
    RegCtl(help, PAGE_HELP);
}

// ---------------- painting ----------------

static void PaintSidebar(HDC hdc) {
    RECT sb = { 0, 0, 240, g_winH };
    HBRUSH br = CreateSolidBrush(RGB(0x1D, 0x17, 0x33));
    FillRect(hdc, &sb, br);
    DeleteObject(br);
    // Logo: embedded icon + name.
    HICON hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(1));
    if (hIcon) DrawIconEx(hdc, 20, 20, hIcon, 36, 36, 0, NULL, DI_NORMAL);
    RECT rt = { 64, 22, 236, 62 };
    DrawTextC(hdc, g_fonts.title, COL_TEXT, rt, L"Disk", DT_LEFT | DT_TOP | DT_SINGLELINE);
    int w1 = TextW(hdc, g_fonts.title, L"Disk");
    RECT rt2 = { 64 + w1, 22, 236, 62 };
    DrawTextC(hdc, g_fonts.title, COL_LILAC, rt2, L"Lens", DT_LEFT | DT_TOP | DT_SINGLELINE);
    RECT rs = { 20, 62, 236, 84 };
    DrawTextC(hdc, g_fonts.small, COL_MUTED, rs, L"See what fills your drive", DT_LEFT | DT_TOP | DT_SINGLELINE);
    // Divider above the bottom nav.
    HPEN pen = CreatePen(PS_SOLID, 1, COL_LINE);
    HPEN old = (HPEN)SelectObject(hdc, pen);
    MoveToEx(hdc, 16, g_winH - 112, NULL);
    LineTo(hdc, 224, g_winH - 112);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

static void PaintHeader(HDC hdc) {
    float slide = g_pageAnim.cur;
    int dy = (int)((1.0f - EaseOutCubic(slide)) * 8.0f);
    RECT rt = { 264, 18 + dy, g_winW - 24, 18 + dy + 30 };
    DrawTextC(hdc, g_fonts.title, COL_TEXT, rt, g_pageTitle[g_page], DT_LEFT | DT_TOP | DT_SINGLELINE);
    RECT rs = { 264, 50 + dy, g_winW - 24, 50 + dy + 20 };
    DrawTextC(hdc, g_fonts.subtitle, COL_MUTED, rs, g_pageSub[g_page], DT_LEFT | DT_TOP | DT_SINGLELINE);
}

static void PaintEmptyState(HDC hdc, const wchar_t* msg, const RECT* area) {
    // Centred inside the given list area — never at a fixed offset from the
    // top of the page, so it can never land on the banner or drive bar.
    RECT r = *area;
    int h = r.bottom - r.top;
    int y = r.top + (h > 40 ? (h - 20) / 2 : 10);
    r.top = y; r.bottom = y + 20;
    DrawTextC(hdc, g_fonts.body, COL_MUTED, r, msg, DT_CENTER | DT_TOP | DT_WORDBREAK);
}

static void PaintOverview(HDC hdc) {
    int cx = 264, cw = g_winW - 264 - 24, cy = 84;
    // Admin banner. Text is measured and shortened so it can never
    // overflow its rect at narrower widths or larger DPI fonts.
    if (!g_elevated) {
        RECT b = { cx, cy + 48, cx + cw - 232, cy + 80 };
        FillRound(hdc, b, 10, COL_AMBER_BG);
        StrokeRound(hdc, b, 10, COL_AMBER_BD, 1);
        const wchar_t* full = L"Running without administrator rights — some system folders are hidden.";
        const wchar_t* shortT = L"Running without administrator rights.";
        const wchar_t* txt = full;
        if (TextW(hdc, g_fonts.body, full) > (b.right - b.left) - 28) txt = shortT;
        RECT t = b; t.left += 14; t.top += 8; t.right -= 14;
        DrawTextC(hdc, g_fonts.body, COL_AMBER_TX, t, txt,
            DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    // Drive usage bar.
    ULARGE_INTEGER total, freeB, avail;
    wchar_t driveRoot[4] = { g_drive[0], L':', L'\\', 0 };
    if (GetDiskFreeSpaceExW(driveRoot, &avail, &total, &freeB)) {
        ULONGLONG used = total.QuadPart - freeB.QuadPart;
        RECT bar = { cx, cy + 96, cx + cw, cy + 108 };
        DrawUsageBar(hdc, bar, used, total.QuadPart);
        wchar_t t1[128], t2[32], t3[32];
        FmtSize(freeB.QuadPart, t2, 32);
        FmtSize(total.QuadPart, t3, 32);
        _snwprintf(t1, 128, L"%s free of %s on %s  (%llu%% used)",
            t2, t3, g_drive, total.QuadPart ? used * 100 / total.QuadPart : 0);
        t1[127] = 0;
        RECT rt = { cx, cy + 112, cx + cw, cy + 132 };
        DrawTextC(hdc, g_fonts.small, COL_MUTED, rt, t1, DT_LEFT | DT_TOP | DT_SINGLELINE);
    }
    // Stat cards.
    int cardW = (cw - 3 * 16) / 4, cardH = 96, cardY = cy + 140;
    wchar_t v1[32], v2[32], v3[32], v4[64];
    _snwprintf(v1, 32, L"%zu", g_scan.fileCount);
    _snwprintf(v2, 32, L"%zu", g_scan.dirCount);
    FmtSize(g_scan.totalBytes, v3, 32);
    if (g_largestCount > 0) FmtSize(g_scan.items[g_largest[0]].size, v4, 64);
    else wcscpy(v4, L"—");
    RECT c;
    c.left = cx; c.top = cardY; c.right = cx + cardW; c.bottom = cardY + cardH;
    DrawStatCard(hdc, &g_fonts, c, L"FILES", v1, g_scan.running ? L"scanning…" : L"found on this drive");
    c.left += cardW + 16; c.right += cardW + 16;
    DrawStatCard(hdc, &g_fonts, c, L"FOLDERS", v2, L"");
    c.left += cardW + 16; c.right += cardW + 16;
    DrawStatCard(hdc, &g_fonts, c, L"TOTAL SIZE", v3, g_scan.usedMft ? L"fast MFT scan" : g_scan.mftFailed ? L"standard scan (MFT unavailable)" : L"");
    c.left += cardW + 16; c.right += cardW + 16;
    DrawStatCard(hdc, &g_fonts, c, L"LARGEST FILE", v4, L"");
    // Scan progress (only while a scan is running).
    if (g_scan.running) {
        RECT pr = { cx, cy + 246, cx + cw, cy + 258 };
        DrawProgress(hdc, pr, g_progShown);
        wchar_t pt[128];
        _snwprintf(pt, 128, L"Scanning… %ld files", (long)g_scan.scannedFiles);
        pt[127] = 0;
        RECT rt = { cx, cy + 262, cx + cw, cy + 282 };
        DrawTextC(hdc, g_fonts.small, COL_MUTED, rt, pt, DT_LEFT | DT_TOP | DT_SINGLELINE);
    }
    // Status line (admin / hibernate / locked drives) — when not scanning.
    if (!g_scan.running) {
        int y = cy + 246;
        wchar_t a1[64], a2[64], a3[64];
        _snwprintf(a1, 64, L"Admin: %s", g_elevated ? L"yes" : L"no");
        _snwprintf(a2, 64, L"Hibernate: %s", HiberState() == 1 ? L"on" : L"off");
        int locked = 0;
        for (int i = 0; i < g_lockCount; i++) if (g_locks[i].state == LOCK_LOCKED) locked++;
        _snwprintf(a3, 64, L"Locked drives: %d", locked);
        RECT r1 = { cx, y, cx + cw, y + 20 };
        wchar_t line[256];
        _snwprintf(line, 256, L"%s    •    %s    •    %s", a1, a2, a3);
        line[255] = 0;
        DrawTextC(hdc, g_fonts.small, COL_MUTED, r1, line, DT_LEFT | DT_TOP | DT_SINGLELINE);
    }
    // "Biggest folders" label above the list.
    RECT lb = { cx, cy + 288, cx + cw, cy + 308 };
    DrawTextC(hdc, g_fonts.bodyBold, COL_TEXT, lb, L"Biggest folders", DT_LEFT | DT_TOP | DT_SINGLELINE);
    if (g_scan.count == 0 && !g_scan.running) {
        RECT listArea = { cx, cy + 312, cx + cw, g_winH - 40 }; // inside the folders list, below the label
        PaintEmptyState(hdc, L"No scan yet. Choose a drive and press “Scan drive”.", &listArea);
    }
}

static void PaintStatusBar(HDC hdc) {
    HBRUSH br = CreateSolidBrush(COL_CARD);
    FillRect(hdc, &g_statusBar, br);
    DeleteObject(br);
    RECT r = g_statusBar;
    r.left = 12; r.top += 6;
    DrawTextC(hdc, g_fonts.small, COL_MUTED, r, g_status, DT_LEFT | DT_TOP | DT_SINGLELINE);
    if (g_scan.count > 0) {
        wchar_t right[128];
        _snwprintf(right, 128, L"%s", g_scan.usedMft ? L"Fast MFT scan" : g_scan.mftFailed ? L"Standard scan — MFT unavailable" : L"Standard scan");
        right[127] = 0;
        RECT rr = g_statusBar;
        rr.right -= 12; rr.top += 6;
        DrawTextC(hdc, g_fonts.small, COL_MUTED, rr, right, DT_RIGHT | DT_TOP | DT_SINGLELINE);
    }
}

static void Paint(HWND hwnd, HDC hdc, const RECT* dirty) {
    RECT rc; GetClientRect(hwnd, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
    // Paint only the dirty region: GDI skips everything outside this clip,
    // so a progress-bar tick no longer redraws the whole window.
    IntersectClipRect(mem, dirty->left, dirty->top, dirty->right, dirty->bottom);
    HBRUSH bg = CreateSolidBrush(COL_BG);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    PaintSidebar(mem);
    PaintHeader(mem);
    // Content geometry, shared by the empty states below (each one is
    // centred inside its own list area, matching LayoutControls).
    int pcx = g_content.left, pcy = g_content.top;
    int pcw = g_content.right - g_content.left;
    int pch = g_content.bottom - g_content.top;
    RECT area;
    switch (g_page) {
    case PAGE_OVERVIEW:
        PaintOverview(mem);
        break;
    case PAGE_SCAN:
        if (g_scan.count == 0 && !g_scan.running) {
            area.left = pcx; area.top = pcy + 48; area.right = pcx + pcw; area.bottom = pcy + pch - 150;
            PaintEmptyState(mem, L"No scan yet. Press “Scan drive” to analyse this drive.", &area);
        }
        break;
    case PAGE_CLEANUP:
        if (g_catCount == 0) {
            area.left = pcx; area.top = pcy + 8; area.right = pcx + pcw; area.bottom = pcy + pch - 90;
            PaintEmptyState(mem, L"Measuring safe cleanup items…", &area);
        }
        break;
    case PAGE_DUPES:
        if (g_dupCount == 0 && !g_hDupThread) {
            area.left = pcx; area.top = pcy + 48; area.right = pcx + pcw; area.bottom = pcy + pch - 150;
            PaintEmptyState(mem, L"No duplicates found yet. Press “Find duplicates”.", &area);
        }
        break;
    case PAGE_LARGEST:
        if (g_scan.count == 0 && !g_scan.running) {
            area.left = pcx; area.top = pcy + 48; area.right = pcx + pcw; area.bottom = pcy + pch;
            PaintEmptyState(mem, L"Scan a drive first — the biggest files will appear here.", &area);
        }
        break;
    case PAGE_MONITOR:
        if (!g_mon.running && g_monLogCount == 0) {
            area.left = pcx; area.top = pcy + 48; area.right = pcx + pcw; area.bottom = pcy + pch;
            PaintEmptyState(mem, L"Start monitoring to see files as they are created.", &area);
        }
        break;
    case PAGE_LOCK:
        break;
    case PAGE_SETTINGS: {
        int cx = 264, cy = 84;
        int cr = g_content.right; // text stays inside the content area at any window width
        RECT r1 = { cx, cy + 8, cx + 600, cy + 28 };
        DrawTextC(mem, g_fonts.bodyBold, COL_TEXT, r1, L"Administrator mode", DT_LEFT | DT_TOP | DT_SINGLELINE);
        RECT r2 = { cx, cy + 30, cr, cy + 52 };
        DrawTextC(mem, g_fonts.small, COL_MUTED, r2,
            g_elevated ? L"DiskLens is running as administrator — full scan, system cleanup, hibernate and Drive Lock are available."
                       : L"DiskLens is running without administrator rights. Some system folders are hidden and admin features are locked.",
            DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        RECT r3 = { cx, cy + 108, cx + 600, cy + 128 };
        DrawTextC(mem, g_fonts.bodyBold, COL_TEXT, r3, L"Hibernate", DT_LEFT | DT_TOP | DT_SINGLELINE);
        RECT r4 = { cx, cy + 130, cr, cy + 152 };
        DrawTextC(mem, g_fonts.small, COL_MUTED, r4,
            L"Turn hibernate off to delete hiberfil.sys and free disk space (about 6 GB on 16 GB of RAM). Sleep still works. Fast Startup uses hibernate, so it turns off too.",
            DT_LEFT | DT_TOP | DT_WORDBREAK);
        RECT r5 = { cx, cy + 210, cx + 600, cy + 230 };
        DrawTextC(mem, g_fonts.bodyBold, COL_TEXT, r5, L"About", DT_LEFT | DT_TOP | DT_SINGLELINE);
        RECT r6 = { cx, cy + 232, cr, cy + 280 };
        DrawTextC(mem, g_fonts.small, COL_MUTED, r6,
            L"DiskLens 1.0 — see what fills your drive, and clean it safely.\nSingle portable file, no installer, writes no files.\nMIT License — Copyright © 2026 Tazrian Rafin.",
            DT_LEFT | DT_TOP | DT_WORDBREAK);
        break;
    }
    case PAGE_HELP:
        break;
    }
    // Drive Lock page painted texts.
    if (g_page == PAGE_LOCK) {
        int cx = 264, cy = 84;
        int listH = g_content.bottom - g_content.top - 178;
        int y = cy + listH + 24;
        RECT r1 = { cx + 76, y - 4, cx + 700, y + 24 };
        DrawTextC(mem, g_fonts.body, COL_TEXT, r1, L"Lock selected drive (read-only)", DT_LEFT | DT_TOP | DT_SINGLELINE);
        RECT r2 = { cx, y + 28, cx + 700, y + 76 };
        DrawTextC(mem, g_fonts.small, COL_MUTED, r2,
            L"Apps with open files on a locked drive may show errors while it is locked.\nThe lock stays on until you turn it off — even after a restart.",
            DT_LEFT | DT_TOP | DT_WORDBREAK);
        RECT r3 = { cx, y + 80, cx + 700, y + 104 };
        DrawTextC(mem, g_fonts.small, COL_AMBER_TX, r3,
            L"DiskLens will never lock the Windows system drive or the drive it runs from.",
            DT_LEFT | DT_TOP | DT_SINGLELINE);
        if (!g_elevated) {
            RECT r4 = { cx, y + 108, cx + 700, y + 130 };
            DrawTextC(mem, g_fonts.small, COL_MUTED, r4,
                L"Drive Lock needs administrator rights — restart DiskLens as administrator to use it.",
                DT_LEFT | DT_TOP | DT_SINGLELINE);
        }
    }
    PaintStatusBar(mem);
    // Copy back only the region Windows asked for (see WM_PAINT).
    BitBlt(hdc, dirty->left, dirty->top, dirty->right - dirty->left, dirty->bottom - dirty->top,
        mem, dirty->left, dirty->top, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// ---------------- list filling ----------------

static void FillTopFolders(void) {
    HWND lv = GetDlgItem(g_hwnd, IDC_TOPFOLDERS);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < g_scan.folderCount; i++) {
        FolderAgg* f = &g_scan.folders[i];
        LVITEMW it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = (int)i;
        it.pszText = f->path;
        int row = ListView_InsertItem(lv, &it);
        wchar_t sz[32], fc[32];
        FmtSize(f->size, sz, 32);
        _snwprintf(fc, 32, L"%llu", f->fileCount);
        ListView_SetItemText(lv, row, 1, sz);
        ListView_SetItemText(lv, row, 2, fc);
    }
}

static void FillCleanList(void) {
    HWND lv = GetDlgItem(g_hwnd, IDC_LIST_CLEAN);
    ListView_DeleteAllItems(lv);
    for (int i = 0; i < g_catCount; i++) {
        CleanCat* c = &g_cats[i];
        LVITEMW it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = c->name;
        int row = ListView_InsertItem(lv, &it);
        wchar_t sz[32];
        FmtSize(c->size, sz, 32);
        ListView_SetItemText(lv, row, 1, c->available ? sz : L"—");
        ListView_SetItemText(lv, row, 2,
            !c->available ? L"Not found on this PC" :
            c->adminOnly && !g_elevated ? L"Needs administrator rights" : L"Safe to clean");
        ListView_SetCheckState(lv, row, c->selected && c->available);
    }
}

static void FillLockList(void) {
    HWND lv = GetDlgItem(g_hwnd, IDC_LIST_LOCK);
    ListView_DeleteAllItems(lv);
    for (int i = 0; i < g_lockCount; i++) {
        LockVolume* v = &g_locks[i];
        wchar_t drv[8];
        _snwprintf(drv, 8, L"%c:", v->letter);
        LVITEMW it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = drv;
        int row = ListView_InsertItem(lv, &it);
        ListView_SetItemText(lv, row, 1, v->label);
        ListView_SetItemText(lv, row, 2, v->type);
        ListView_SetItemText(lv, row, 3, v->fs);
        wchar_t sz[32], fr[32];
        FmtSize(v->totalBytes, sz, 32);
        FmtSize(v->freeBytes, fr, 32);
        ListView_SetItemText(lv, row, 4, sz);
        ListView_SetItemText(lv, row, 5, fr);
        const wchar_t* st = v->state == LOCK_LOCKED ? L"Locked" :
            v->state == LOCK_UNLOCKED ? L"Unlocked" : L"Unknown";
        ListView_SetItemText(lv, row, 6, (LPWSTR)st);
    }
}

// ---------------- window proc ----------------

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        g_elevated = IsElevated();
        ScanResultInit(&g_scan);
        AnimInit(&g_pageAnim, 1, 10);
        CreateControls();
        LayoutControls();
        ShowPage(PAGE_OVERVIEW);
        // No timer here: it starts on demand (EnsureAnimTimer) when an
        // animation or a scan begins, and stops when everything settles.
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* m = (MINMAXINFO*)lp;
        m->ptMinTrackSize.x = 960;
        m->ptMinTrackSize.y = 600;
        return 0;
    }
    case WM_SIZE:
        LayoutControls();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_TIMER: {
        UiBtnTickAll(0.016f);
        // Scan progress: ease at ~30fps and repaint only the stat-cards +
        // progress area — never the whole window.
        if (g_scan.running) {
            static int s_scanTick = 0;
            if ((++s_scanTick & 1) == 0) {
                float target = g_scan.totalBytes > 0 ? 0.9f : 0.0f;
                g_progShown += (target - g_progShown) * 0.08f;
                RECT pr = { g_content.left, g_content.top + 140,
                            g_content.right, g_content.top + 282 };
                InvalidateRect(hwnd, &pr, FALSE);
            }
        }
        // Header settle: repaint only the header strip.
        if (AnimStep(&g_pageAnim, 0.016f)) {
            RECT hr = { 264, 18, g_winW - 24, 80 };
            InvalidateRect(hwnd, &hr, FALSE);
        }
        // Nothing moving and no scan: stop the timer entirely.
        if (!g_scan.running && g_pageAnim.cur == g_pageAnim.target && !UiBtnAnyActive()) {
            KillTimer(hwnd, 1);
            g_animTimerOn = FALSE;
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        Paint(hwnd, hdc, &ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, COL_TEXT);
        SetBkColor(hdc, COL_LIST_BG);
        return (LRESULT)g_brList;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* di = (DRAWITEMSTRUCT*)lp;
        if (di->CtlType == ODT_BUTTON) {
            BOOL primary = GetWindowLongPtrW(di->hwndItem, GWLP_USERDATA) != 0;
            wchar_t txt[128];
            GetWindowTextW(di->hwndItem, txt, 128);
            UiBtnPaint(di->hDC, di, txt, primary);
            return TRUE;
        }
        if (di->CtlType == ODT_LISTBOX) {
            int id = (int)di->itemID;
            if (id < 0) return TRUE;
            wchar_t txt[64];
            ListBox_GetText(di->hwndItem, id, txt);
            int page = (int)ListBox_GetItemData(di->hwndItem, id);
            // Highlight is driven purely by g_page (exactly one active item
            // in the whole sidebar) plus the explicitly tracked hover index.
            // ODS_SELECTED / ODS_HOTLIGHT are deliberately ignored: the
            // listbox invalidates a deselected item without erasing it, and
            // the old code painted a fill only for selected/hot items — so
            // every item ever clicked kept its highlight forever.
            // The background is ALWAYS painted, so a deselected item is
            // truly cleared.
            BOOL active = (g_page == page);
            int slot = (di->hwndItem == GetDlgItem(hwnd, IDC_NAV_PRIMARY)) ? 0 : 1;
            BOOL hovered = (!active && slot >= 0 && g_navHover[slot] == id);
            RECT rc = di->rcItem;
            if (active) FillRound(di->hDC, rc, 8, COL_CARD2);
            else if (hovered) FillRound(di->hDC, rc, 8, COL_CARD);
            else FillRect(di->hDC, &rc, g_brList); // plain: list background
            if (active) {
                RECT bar = { rc.left + 2, rc.top + 10, rc.left + 5, rc.bottom - 10 };
                FillRound(di->hDC, bar, 2, COL_PURPLE);
            }
            int icon = NAV_OVERVIEW;
            if (di->hwndItem == GetDlgItem(hwnd, IDC_NAV_PRIMARY)) icon = g_navIcon[id];
            else icon = (id == 0) ? NAV_SETTINGS : NAV_HELP;
            RECT ir = { rc.left + 14, rc.top + 12, rc.left + 34, rc.top + 32 };
            DrawNavIcon(di->hDC, icon, ir, active ? COL_LILAC : COL_MUTED);
            RECT tr = { rc.left + 42, rc.top, rc.right - 8, rc.bottom };
            DrawTextC(di->hDC, active ? g_fonts.bodyBold : g_fonts.body, active ? COL_TEXT : COL_MUTED, tr, txt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        break;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)lp;
        if (mi->CtlType == ODT_LISTBOX) mi->itemHeight = 44;
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        HWND ctl = (HWND)lp;
        // Sidebar nav listboxes notify through WM_COMMAND, not WM_NOTIFY.
        if ((id == IDC_NAV_PRIMARY || id == IDC_NAV_BOTTOM) && code == LBN_SELCHANGE) {
            int sel = ListBox_GetCurSel(ctl);
            if (sel >= 0) ShowPage((int)ListBox_GetItemData(ctl, sel));
            return 0;
        }
        if (id == IDC_FOCUS_SEARCH) {
            ShowPage(PAGE_SCAN);
            SetFocus(GetDlgItem(hwnd, IDC_SEARCH));
            return 0;
        }
        switch (id) {
        case IDC_DRIVE_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = ComboBox_GetCurSel(ctl);
                int letter = (int)ComboBox_GetItemData(ctl, sel);
                g_drive[0] = (wchar_t)('A' + letter);
                g_drive[1] = L':'; g_drive[2] = 0;
                SetStatus(L"Drive %s selected — press Scan.", g_drive);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case IDC_SCAN_OV:
        case IDC_SCAN_PAGE:
            StartScan();
            break;
        case IDC_SCAN_CANCEL:
            CancelScan();
            break;
        case IDC_RESTART_OV:
        case IDC_RESTART_SETTINGS:
            RestartAsAdmin(hwnd);
            PostQuitMessage(0);
            break;
        case IDC_SEARCH:
            if (code == EN_CHANGE) {
                GetWindowTextW(ctl, g_search, 128);
                RebuildView();
                ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_FILES), (int)g_viewCount, LVSICF_NOSCROLL);
                RebuildLargest();
                ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST),
                    (int)(g_largestTab == 0 ? g_largestCount : g_forgottenCount), LVSICF_NOSCROLL);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case IDC_TIME_SLIDER:
            if (code == 1) {
                g_timeValue = UiSliderGetValue(ctl);
                SetStatus(L"Time filter: last %d %s — press Apply filter.",
                    g_timeValue,
                    g_timeUnit == 0 ? (g_timeValue == 1 ? L"minute" : L"minutes") :
                    g_timeUnit == 1 ? (g_timeValue == 1 ? L"hour" : L"hours") :
                    (g_timeValue == 1 ? L"day" : L"days"));
            }
            break;
        case IDC_TIME_UNIT:
            if (code == CBN_SELCHANGE) {
                int sel = ComboBox_GetCurSel(ctl);
                g_timeUnit = sel;
                HWND sl = GetDlgItem(hwnd, IDC_TIME_SLIDER);
                if (sel == 0) { UiSliderSetRange(sl, 5, 59, 30); g_timeValue = 30; }
                else if (sel == 1) { UiSliderSetRange(sl, 1, 23, 1); g_timeValue = 1; }
                else { UiSliderSetRange(sl, 1, 90, 7); g_timeValue = 7; }
                SetStatus(L"Time filter range: %s.",
                    sel == 0 ? L"5–59 minutes" : sel == 1 ? L"1–23 hours" : L"1–90 days");
            }
            break;
        case IDC_TIME_APPLY: {
            ULONGLONG secs = g_timeUnit == 0 ? (ULONGLONG)g_timeValue * 60 :
                g_timeUnit == 1 ? (ULONGLONG)g_timeValue * 3600 :
                (ULONGLONG)g_timeValue * 86400;
            g_timeFilterSecs = secs;
            g_timeFilterOn = TRUE;
            RebuildView();
            RebuildLargest();
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_FILES), (int)g_viewCount, LVSICF_NOSCROLL);
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST),
                (int)(g_largestTab == 0 ? g_largestCount : g_forgottenCount), LVSICF_NOSCROLL);
            SetStatus(L"Showing files created in the last %d %s — %zu files.",
                g_timeValue,
                g_timeUnit == 0 ? L"minutes" : g_timeUnit == 1 ? L"hours" : L"days",
                g_viewCount);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        case IDC_TIME_CLEAR:
            g_timeFilterOn = FALSE;
            RebuildView();
            RebuildLargest();
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_FILES), (int)g_viewCount, LVSICF_NOSCROLL);
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST),
                (int)(g_largestTab == 0 ? g_largestCount : g_forgottenCount), LVSICF_NOSCROLL);
            SetStatus(L"Time filter cleared — showing all %zu files.", g_viewCount);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case IDC_CLEAN_REFRESH:
            g_cleanCancel = 0;
            CreateThread(NULL, 0, CleanSizeThread, NULL, 0, NULL);
            SetStatus(L"Measuring safe cleanup items…");
            break;
        case IDC_CLEAN_RUN: {
            if (g_cleanBusy) break;
            ULONGLONG total = 0;
            int selCount = 0;
            HWND lv = GetDlgItem(hwnd, IDC_LIST_CLEAN);
            for (int i = 0; i < g_catCount; i++) {
                if (ListView_GetCheckState(lv, i)) { total += g_cats[i].size; selCount++; }
            }
            if (selCount == 0) {
                MessageBoxW(hwnd, L"Nothing selected. Tick at least one safe item first.",
                    L"DiskLens", MB_ICONINFORMATION | MB_OK);
                break;
            }
            wchar_t sz[32];
            FmtSize(total, sz, 32);
            wchar_t msg[512];
            _snwprintf(msg, 512,
                L"DiskLens will delete the selected safe items and free about %s.\n\n"
                L"Only the ticked categories are touched — nothing else is deleted.\n\nContinue?",
                sz);
            msg[511] = 0;
            if (MessageBoxW(hwnd, msg, L"Confirm cleanup", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES)
                break;
            g_cleanBusy = TRUE;
            g_cleanCancel = 0;
            for (int i = 0; i < g_catCount; i++)
                g_cats[i].selected = ListView_GetCheckState(lv, i) != 0;
            CreateThread(NULL, 0, CleanRunThread, NULL, 0, NULL);
            SetStatus(L"Cleaning…");
            break;
        }
        case IDC_DUP_FIND:
            if (g_hDupThread) break;
            SetStatus(L"Finding duplicates… (hashing same-size files)");
            g_hDupThread = CreateThread(NULL, 0, DupThread, NULL, 0, NULL);
            break;
        case IDC_DUP_DELETE: {
            HWND lv = GetDlgItem(hwnd, IDC_LIST_DUPES);
            int sel = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
            if (sel < 0 || sel >= g_dupCount) {
                MessageBoxW(hwnd, L"Select a duplicate group first.", L"DiskLens", MB_ICONINFORMATION | MB_OK);
                break;
            }
            DupGroup* g = &g_dupGroups[sel];
            wchar_t sz[32], fsz[32];
            FmtSize(g->wasted, sz, 32);
            FmtSize(g->size, fsz, 32);
            wchar_t msg[512];
            _snwprintf(msg, 512,
                L"This group has %d identical copies of a %s file.\n\n"
                L"DiskLens will keep the first copy and delete the other %d, freeing about %s.\n\nContinue?",
                g->count, fsz, g->count - 1, sz);
            msg[511] = 0;
            if (MessageBoxW(hwnd, msg, L"Confirm delete", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES)
                break;
            int deleted = 0, errors = 0;
            for (int i = 1; i < g->count; i++) {
                if (DeleteFileW(g_scan.items[g->indices[i]].path)) deleted++;
                else errors++;
            }
            wchar_t done[256];
            _snwprintf(done, 256, L"Deleted %d copies%s.", deleted,
                errors ? L" (some files could not be deleted — they may be in use)" : L"");
            done[255] = 0;
            SetStatus(L"%s", done);
            MessageBoxW(hwnd, done, L"DiskLens", MB_ICONINFORMATION | MB_OK);
            // Refresh the group list.
            if (g_hDupThread) break;
            SetStatus(L"Finding duplicates…");
            g_hDupThread = CreateThread(NULL, 0, DupThread, NULL, 0, NULL);
            break;
        }
        case IDC_LARGEST_T1:
            g_largestTab = 0;
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST), (int)g_largestCount, LVSICF_NOSCROLL);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case IDC_LARGEST_T2:
            g_largestTab = 1;
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST), (int)g_forgottenCount, LVSICF_NOSCROLL);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case IDC_MON_START: {
            wchar_t root[8];
            _snwprintf(root, 8, L"%s\\", g_drive);
            root[7] = 0;
            if (MonitorStart(&g_mon, hwnd, root)) {
                SetStatus(L"Monitoring %s — new files will appear as they are created.", root);
            } else {
                MessageBoxW(hwnd, L"Could not start monitoring that drive.", L"DiskLens", MB_ICONWARNING | MB_OK);
            }
            break;
        }
        case IDC_MON_STOP:
            MonitorStop(&g_mon);
            SetStatus(L"Monitoring stopped.");
            break;
        case IDC_LOCK_REFRESH:
            if (!g_lockBusy) {
                g_lockBusy = TRUE;
                CreateThread(NULL, 0, LockThread, NULL, 0, NULL);
                SetStatus(L"Reading drives…");
            }
            break;
        case IDC_LOCK_TOGGLE: {
            HWND lv = GetDlgItem(hwnd, IDC_LIST_LOCK);
            int sel = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
            BOOL want = UiToggleGetChecked(ctl);
            if (sel < 0 || sel >= g_lockCount) {
                UiToggleSetChecked(ctl, !want);
                MessageBoxW(hwnd, L"Select a drive in the list first.", L"DiskLens", MB_ICONINFORMATION | MB_OK);
                break;
            }
            LockVolume* v = &g_locks[sel];
            if (!g_elevated) {
                UiToggleSetChecked(ctl, !want);
                if (MessageBoxW(hwnd,
                        L"Drive Lock needs administrator rights.\n\nRestart DiskLens as administrator now?",
                        L"DiskLens", MB_ICONQUESTION | MB_YESNO) == IDYES) {
                    RestartAsAdmin(hwnd);
                    PostQuitMessage(0);
                }
                break;
            }
            wchar_t err[512];
            if (LockSet(v, want, err, 512)) {
                wchar_t sz[64];
                _snwprintf(sz, 64, L"Drive %c: is now %s.", v->letter, want ? L"locked (read-only)" : L"unlocked");
                sz[63] = 0;
                SetStatus(L"%s", sz);
                FillLockList();
            } else {
                UiToggleSetChecked(ctl, !want);
                MessageBoxW(hwnd, err, L"Drive Lock", MB_ICONWARNING | MB_OK);
            }
            break;
        }
        case IDC_HIB_TOGGLE: {
            BOOL want = UiToggleGetChecked(ctl);
            if (!g_elevated) {
                UiToggleSetChecked(ctl, !want);
                if (MessageBoxW(hwnd,
                        L"Changing hibernate needs administrator rights.\n\nRestart DiskLens as administrator now?",
                        L"DiskLens", MB_ICONQUESTION | MB_YESNO) == IDYES) {
                    RestartAsAdmin(hwnd);
                    PostQuitMessage(0);
                }
                break;
            }
            if (HiberSet(want)) {
                SetStatus(want ? L"Hibernate is on." : L"Hibernate is off — hiberfil.sys will be removed.");
            } else {
                UiToggleSetChecked(ctl, !want);
                MessageBoxW(hwnd, L"Could not change the hibernate setting.", L"DiskLens", MB_ICONWARNING | MB_OK);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        }
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)lp;
        // Virtual lists: supply text.
        if (nm->code == LVN_GETDISPINFO) {
            NMLVDISPINFOW* di = (NMLVDISPINFOW*)lp;
            int row = di->item.iItem;
            if (nm->idFrom == IDC_LIST_FILES) {
                if (row < 0 || (size_t)row >= g_viewCount) return 0;
                FileEntry* e = &g_scan.items[g_view[row]];
                wchar_t buf[128];
                switch (di->item.iSubItem) {
                case 0: {
                    const wchar_t* name = wcsrchr(e->path, L'\\');
                    wcsncpy(di->item.pszText, name ? name + 1 : e->path, di->item.cchTextMax - 1);
                    break;
                }
                case 1: FmtSize(e->size, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 2: FmtDateShort(&e->created, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 3: FmtDateShort(&e->modified, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 4: {
                    wchar_t reason[256];
                    Verdict v = VerdictForPath(e->path, reason, 256);
                    wcsncpy(di->item.pszText, VerdictName(v), di->item.cchTextMax - 1);
                    break;
                }
                }
                di->item.pszText[di->item.cchTextMax - 1] = 0;
                return 0;
            }
            if (nm->idFrom == IDC_LIST_LARGEST) {
                int* arr = g_largestTab == 0 ? g_largest : g_forgotten;
                size_t cnt = g_largestTab == 0 ? g_largestCount : g_forgottenCount;
                if (row < 0 || (size_t)row >= cnt) return 0;
                FileEntry* e = &g_scan.items[arr[row]];
                wchar_t buf[128];
                switch (di->item.iSubItem) {
                case 0: {
                    const wchar_t* name = wcsrchr(e->path, L'\\');
                    wcsncpy(di->item.pszText, name ? name + 1 : e->path, di->item.cchTextMax - 1);
                    break;
                }
                case 1: FmtSize(e->size, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 2: FmtAgo(&e->accessed, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 3: wcsncpy(di->item.pszText, e->path, di->item.cchTextMax - 1); break;
                }
                di->item.pszText[di->item.cchTextMax - 1] = 0;
                return 0;
            }
            if (nm->idFrom == IDC_LIST_DUPES) {
                if (row < 0 || row >= g_dupCount) return 0;
                DupGroup* g = &g_dupGroups[row];
                FileEntry* e = &g_scan.items[g->indices[0]];
                wchar_t buf[128];
                switch (di->item.iSubItem) {
                case 0: {
                    const wchar_t* name = wcsrchr(e->path, L'\\');
                    wcsncpy(di->item.pszText, name ? name + 1 : e->path, di->item.cchTextMax - 1);
                    break;
                }
                case 1: _snwprintf(buf, 128, L"%d", g->count); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 2: FmtSize(g->size, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                case 3: FmtSize(g->wasted, buf, 128); wcsncpy(di->item.pszText, buf, di->item.cchTextMax - 1); break;
                }
                di->item.pszText[di->item.cchTextMax - 1] = 0;
                return 0;
            }
            return 0;
        }
        // Selection changes.
        if (nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW* lv = (NMLISTVIEW*)lp;
            if (nm->idFrom == IDC_LIST_FILES && (lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                ShowFileDetails(lv->iItem);
                return 0;
            }
            if (nm->idFrom == IDC_LIST_DUPES && (lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                HWND ed = GetDlgItem(hwnd, IDC_DUP_DETAILS);
                if (lv->iItem >= 0 && lv->iItem < g_dupCount) {
                    DupGroup* g = &g_dupGroups[lv->iItem];
                    wchar_t buf[4096];
                    buf[0] = 0;
                    for (int i = 0; i < g->count; i++) {
                        wcsncat(buf, g_scan.items[g->indices[i]].path, 4095 - wcslen(buf));
                        wcsncat(buf, L"\r\n", 4095 - wcslen(buf));
                    }
                    SetWindowTextW(ed, buf);
                }
                return 0;
            }
            if (nm->idFrom == IDC_LIST_LOCK && (lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                HWND tog = GetDlgItem(hwnd, IDC_LOCK_TOGGLE);
                if (lv->iItem >= 0 && lv->iItem < g_lockCount) {
                    LockVolume* v = &g_locks[lv->iItem];
                    UiToggleSetChecked(tog, v->state == LOCK_LOCKED);
                    // The toggle stays enabled: clicking it on a guarded or
                    // non-admin drive shows the reason instead of silence.
                }
                return 0;
            }
            return 0;
        }
        // Column click sorting (Files list).
        if (nm->code == LVN_COLUMNCLICK) {
            NMLISTVIEW* lv = (NMLISTVIEW*)lp;
            if (nm->idFrom == IDC_LIST_FILES) {
                int col = lv->iSubItem;
                int mapCol[5] = { 0, 1, 2, 3, 1 };
                int sc = mapCol[col];
                if (g_sortCol == sc) g_sortDesc = !g_sortDesc;
                else { g_sortCol = sc; g_sortDesc = 1; }
                RebuildView();
                ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_FILES), (int)g_viewCount, LVSICF_NOSCROLL);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        // Dark list rows.
        if (nm->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                BOOL sel = (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
                cd->clrText = sel ? COL_TEXT : COL_TEXT;
                cd->clrTextBk = sel ? COL_LIST_SEL : (cd->nmcd.dwItemSpec % 2 ? COL_LIST_ALT : COL_LIST_BG);
                return CDRF_NEWFONT;
            }
            if (cd->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                int row = (int)cd->nmcd.dwItemSpec;
                int sub = cd->iSubItem;
                BOOL sel = (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
                cd->clrTextBk = sel ? COL_LIST_SEL : (row % 2 ? COL_LIST_ALT : COL_LIST_BG);
                // Safety column on the Files list gets the verdict color.
                if (nm->idFrom == IDC_LIST_FILES && sub == 4 && row >= 0 && (size_t)row < g_viewCount) {
                    wchar_t reason[256];
                    Verdict v = VerdictForPath(g_scan.items[g_view[row]].path, reason, 256);
                    cd->clrText = VerdictColor(v);
                } else {
                    cd->clrText = COL_TEXT;
                }
                return CDRF_NEWFONT;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_APP_SCAN_PROGRESS: {
        wchar_t s[32];
        FmtSize((ULONGLONG)lp << 20, s, 32);
        SetStatus(L"Scanning %s… %ld files • %s", g_drive, (long)wp, s);
        return 0;
    }
    case WM_APP_SCAN_DONE: {
        BOOL ok = (BOOL)wp;
        BOOL cancelled = (BOOL)lp; // lp carries the cancel flag from the scan thread
        g_progShown = 1.0f;
        if (ok) {
            RebuildView();
            RebuildLargest();
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_FILES), (int)g_viewCount, LVSICF_NOSCROLL);
            ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_LARGEST), (int)g_largestCount, LVSICF_NOSCROLL);
            FillTopFolders();
            wchar_t sz[32];
            FmtSize(g_scan.totalBytes, sz, 32);
            SetStatus(L"Scan complete — %zu files, %s (%s).",
                g_scan.fileCount, sz,
                g_scan.usedMft ? L"fast MFT scan" : g_scan.mftFailed ? L"standard scan — MFT unavailable" : L"standard scan");
        } else if (cancelled) {
            SetStatus(L"Scan was cancelled.");
        } else {
            SetStatus(L"Scan failed — could not read drive %s. Try running as administrator.", g_drive);
        }
        if (g_hScanThread) { CloseHandle(g_hScanThread); g_hScanThread = NULL; }
        UpdateCancelButton();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_APP_DUP_DONE: {
        if (g_hDupThread) { CloseHandle(g_hDupThread); g_hDupThread = NULL; }
        ListView_SetItemCountEx(GetDlgItem(hwnd, IDC_LIST_DUPES), g_dupCount, LVSICF_NOSCROLL);
        ULONGLONG wasted = 0;
        for (int i = 0; i < g_dupCount; i++) wasted += g_dupGroups[i].wasted;
        wchar_t sz[32];
        FmtSize(wasted, sz, 32);
        SetStatus(L"Found %d duplicate groups — %s wasted.", g_dupCount, sz);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_APP_CLEAN_DONE: {
        if (wp == 1) {
            FillCleanList();
            ULONGLONG total = 0;
            for (int i = 0; i < g_catCount; i++) total += g_cats[i].size;
            wchar_t sz[32];
            FmtSize(total, sz, 32);
            SetStatus(L"Safe cleanup items measured — about %s can be freed.", sz);
        } else {
            g_cleanBusy = FALSE;
            FillCleanList();
            g_catCount = CleanupBuildList(g_cats, 16, g_elevated);
            g_cleanCancel = 0;
            CreateThread(NULL, 0, CleanSizeThread, NULL, 0, NULL);
            wchar_t sz[32];
            FmtSize(g_cleanFreed, sz, 32);
            SetStatus(L"Cleanup done — freed %s%s.", sz,
                g_cleanErrors ? L" (some files could not be deleted)" : L"");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_APP_MON_EVENT: {
        MonEvent* ev = (MonEvent*)lp;
        if (g_monLogCount < 5000) {
            MonEvent* copy = (MonEvent*)malloc(sizeof(MonEvent));
            *copy = *ev;
            g_monLog[g_monLogCount++] = copy;
        }
        HWND lv = GetDlgItem(hwnd, IDC_LIST_MON);
        wchar_t t[32], act[32];
        FmtTime(&ev->time, t, 32);
        switch (ev->action) {
        case MON_CREATED: wcscpy(act, L"Created"); break;
        case MON_RENAMED: wcscpy(act, L"Renamed"); break;
        case MON_CHANGED: wcscpy(act, L"Changed"); break;
        default: wcscpy(act, L"Notice"); break;
        }
        LVITEMW it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = 0;
        it.pszText = t;
        int row = ListView_InsertItem(lv, &it);
        ListView_SetItemText(lv, row, 1, act);
        ListView_SetItemText(lv, row, 2, ev->action == MON_MISSED ? L"—" : ev->likely);
        ListView_SetItemText(lv, row, 3, ev->path);
        if (ListView_GetItemCount(lv) > 5000)
            ListView_DeleteItem(lv, ListView_GetItemCount(lv) - 1);
        free(ev);
        return 0;
    }
    case WM_APP_LOCK_DONE: {
        g_lockBusy = FALSE;
        FillLockList();
        SetStatus(g_elevated ? L"Drives loaded." : L"Drives loaded — restart as administrator to see lock states.");
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        g_scan.cancel = 1;
        g_cleanCancel = 1;
        MonitorStop(&g_mon);
        UiFontsFree(&g_fonts);
        DeleteObject(g_brBg);
        DeleteObject(g_brCard);
        DeleteObject(g_brList);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR pCmdLine, int nCmdShow) {
    (void)hPrev; (void)pCmdLine;
    g_hInst = hInst;
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX ice;
    ice.dwSize = sizeof(ice);
    ice.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&ice);
    UiSliderRegister(hInst);
    UiToggleRegister(hInst);
    UiFontsInit(&g_fonts);
    g_brBg = CreateSolidBrush(COL_BG);
    g_brCard = CreateSolidBrush(COL_CARD);
    g_brList = CreateSolidBrush(COL_LIST_BG);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = g_brBg;
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    RECT wr = { 0, 0, 1120, 720 };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    int w = wr.right - wr.left, h = wr.bottom - wr.top;
    HWND hwnd = CreateWindowExW(0, CLASS_NAME, APP_TITLE,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        (sw - w) / 2, (sh - h) / 2, w, h,
        NULL, NULL, hInst, NULL);
    if (!hwnd) return 0;
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    // Ctrl+F focuses the Scan name filter.
    ACCEL acc[1];
    acc[0].fVirt = FCONTROL | FVIRTKEY;
    acc[0].key = 'F';
    acc[0].cmd = IDC_FOCUS_SEARCH;
    HACCEL hAcc = CreateAcceleratorTableW(acc, 1);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (!TranslateAcceleratorW(hwnd, hAcc, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    DestroyAcceleratorTable(hAcc);
    return (int)msg.wParam;
}
