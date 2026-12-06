// DiskLens — rules.c (see rules.h)
#include "rules.h"
#include <aclapi.h>

BOOL PathContains(const wchar_t* path, const wchar_t* sub) {
    if (!path || !sub) return FALSE;
    size_t n = wcslen(path), m = wcslen(sub);
    if (m == 0 || m > n) return FALSE;
    for (size_t i = 0; i + m <= n; i++)
        if (_wcsnicmp(path + i, sub, m) == 0) return TRUE;
    return FALSE;
}

const wchar_t* VerdictName(Verdict v) {
    switch (v) {
    case VERDICT_GREEN: return L"Safe";
    case VERDICT_YELLOW: return L"Caution";
    default: return L"Don't touch";
    }
}

COLORREF VerdictColor(Verdict v) {
    switch (v) {
    case VERDICT_GREEN: return COL_GREEN_TX;
    case VERDICT_YELLOW: return COL_AMBER_TX;
    default: return COL_RED_TX;
    }
}

// ---- verdicts: green patterns first, then yellow, then red, default yellow ----
Verdict VerdictForPath(const wchar_t* path, wchar_t* reason, int cchReason) {
    const wchar_t* r = L"Unknown file — leave it unless you know what it is.";
    Verdict v = VERDICT_YELLOW;
    wchar_t low[MAX_PATH];
    wcsncpy(low, path, MAX_PATH - 1); low[MAX_PATH - 1] = 0;
    _wcslwr(low);

    // --- green: known regenerable caches / temp / update leftovers ---
    if (PathContains(low, L"\\temp\\") || PathContains(low, L"\\tmp\\") ||
        PathContains(low, L"softwaredistribution\\download") ||
        PathContains(low, L"deliveryoptimization") ||
        PathContains(low, L"$recycle.bin") ||
        PathContains(low, L"thumbcache_") || PathContains(low, L"\\thumbcache") ||
        PathContains(low, L"\\dxcache") || PathContains(low, L"\\glcache") ||
        PathContains(low, L"\\shadercache") ||
        PathContains(low, L"\\inetcache\\") || PathContains(low, L"\\inetcache") ||
        (PathContains(low, L".tmp") && PathContains(low, L"\\appdata\\")) ||
        (PathContains(low, L".log") && PathContains(low, L"\\temp\\"))) {
        v = VERDICT_GREEN;
        r = L"Temporary or cached data — apps and Windows rebuild it when needed.";
    }
    else if (PathContains(low, L"\\cache\\") &&
             (PathContains(low, L"chrome") || PathContains(low, L"edge") ||
              PathContains(low, L"firefox") || PathContains(low, L"mozilla") ||
              PathContains(low, L"chromium"))) {
        v = VERDICT_GREEN;
        r = L"Browser cache — website data stored to load pages faster. It rebuilds itself.";
    }
    // --- yellow: handle with care ---
    else if (PathContains(low, L"\\downloads\\") || PathContains(low, L"\\downloads")) {
        v = VERDICT_YELLOW;
        r = L"Your Downloads folder — check it yourself, it may hold things you want.";
    }
    else if (PathContains(low, L"\\prefetch\\")) {
        v = VERDICT_YELLOW;
        r = L"Prefetch data — helps Windows launch apps faster. Safe, but barely frees space.";
    }
    else if (PathContains(low, L".old") || PathContains(low, L"windows.old")) {
        v = VERDICT_YELLOW;
        r = L"Leftovers from a Windows upgrade — only remove with Disk Cleanup.";
    }
    else if (PathContains(low, L".dmp") || PathContains(low, L"\\minidump\\") ||
             PathContains(low, L"\\crashdumps\\")) {
        v = VERDICT_YELLOW;
        r = L"Crash dump — useful for diagnosing a crash, otherwise safe to remove.";
    }
    else if (PathContains(low, L"\\windows\\installer\\")) {
        v = VERDICT_YELLOW;
        r = L"Installer cache — deleting it can break uninstalling or repairing apps.";
    }
    else if (PathContains(low, L"hiberfil.sys")) {
        v = VERDICT_YELLOW;
        r = L"Hibernation file. Turn hibernate off in Settings instead of deleting it.";
    }
    // --- red: never delete by hand ---
    else if (PathContains(low, L"pagefile.sys") || PathContains(low, L"swapfile.sys")) {
        v = VERDICT_RED;
        r = L"Virtual memory file — Windows needs it. Do not delete.";
    }
    else if (PathContains(low, L"\\windows\\system32") || PathContains(low, L"\\windows\\syswow64") ||
             PathContains(low, L"\\windows\\winsxs") ||
             PathContains(low, L"\\program files") || PathContains(low, L"\\program files (x86)") ||
             PathContains(low, L"\\windows\\") || PathContains(low, L"$winre_backups")) {
        v = VERDICT_RED;
        r = L"System or program files — deleting these breaks Windows or an app. Uninstall instead.";
    }
    else if (PathContains(low, L"\\users\\") &&
             (PathContains(low, L"\\documents\\") || PathContains(low, L"\\pictures\\") ||
              PathContains(low, L"\\desktop\\") || PathContains(low, L"\\videos\\") ||
              PathContains(low, L"\\music\\"))) {
        v = VERDICT_RED;
        r = L"Your personal files — only you can decide if these can go.";
    }
    else if (PathContains(low, L"\\appdata\\roaming\\")) {
        v = VERDICT_RED;
        r = L"App settings and data — deleting it resets or breaks that app.";
    }

    if (reason && cchReason > 0) {
        wcsncpy(reason, r, (size_t)cchReason - 1);
        reason[cchReason - 1] = 0;
    }
    return v;
}

void WhyForPath(const wchar_t* path, wchar_t* out, int cch) {
    wchar_t low[MAX_PATH];
    wcsncpy(low, path, MAX_PATH - 1); low[MAX_PATH - 1] = 0;
    _wcslwr(low);
    const wchar_t* w = L"DiskLens doesn't recognise this file's purpose yet — leave it unless you know it.";
    if (PathContains(low, L"softwaredistribution\\download"))
        w = L"Files Windows Update downloaded. Windows keeps them after installing updates.";
    else if (PathContains(low, L"deliveryoptimization"))
        w = L"Delivery Optimization cache — update files Windows shares with other PCs on your network.";
    else if (PathContains(low, L"\\temp\\") || PathContains(low, L"\\tmp\\"))
        w = L"Temporary file left by an app or installer. Apps are supposed to clean these up, but often don't.";
    else if (PathContains(low, L"$recycle.bin"))
        w = L"A file you deleted, sitting in the Recycle Bin. Emptying the bin removes it for good.";
    else if (PathContains(low, L"thumbcache"))
        w = L"Thumbnail cache — the small preview images Explorer shows for files. Windows rebuilds it.";
    else if (PathContains(low, L"dxcache") || PathContains(low, L"glcache") || PathContains(low, L"shadercache"))
        w = L"Graphics shader cache — compiled shaders so games and apps load faster. Rebuilds automatically.";
    else if (PathContains(low, L"\\cache\\") && (PathContains(low, L"chrome") || PathContains(low, L"edge") || PathContains(low, L"firefox") || PathContains(low, L"mozilla")))
        w = L"Browser cache — images and scripts from websites, stored so pages load faster next time.";
    else if (PathContains(low, L"\\prefetch\\"))
        w = L"Prefetch data — Windows records how apps start so they launch faster.";
    else if (PathContains(low, L"hiberfil.sys"))
        w = L"The hibernation file — a copy of your RAM so the PC can resume from hibernate.";
    else if (PathContains(low, L"pagefile.sys"))
        w = L"Virtual memory — Windows uses this disk space as extra RAM when memory runs low.";
    else if (PathContains(low, L".dmp") || PathContains(low, L"minidump"))
        w = L"Crash dump — a snapshot Windows saved when something crashed, for diagnosing the problem.";
    else if (PathContains(low, L"windows.old"))
        w = L"Your previous Windows installation, kept after an upgrade so you can roll back.";
    else if (PathContains(low, L"\\downloads"))
        w = L"Something downloaded from the internet into your Downloads folder.";
    else if (PathContains(low, L".tmp"))
        w = L"A temporary file.";
    else if (PathContains(low, L".log"))
        w = L"A log file — an app wrote a record of what it did here.";
    wcsncpy(out, w, (size_t)cch - 1);
    out[cch - 1] = 0;
}

void LikelyAppForPath(const wchar_t* path, wchar_t* out, int cch) {
    struct { const wchar_t* sub; const wchar_t* app; } map[] = {
        { L"google\\chrome", L"Google Chrome" },
        { L"microsoft\\edge", L"Microsoft Edge" },
        { L"mozilla\\firefox", L"Mozilla Firefox" },
        { L"softwaredistribution", L"Windows Update" },
        { L"deliveryoptimization", L"Windows Update" },
        { L"\\steam\\", L"Steam" },
        { L"epic games", L"Epic Games" },
        { L"\\nvidia", L"NVIDIA driver" },
        { L"onedrive", L"OneDrive" },
        { L"spotify", L"Spotify" },
        { L"discord", L"Discord" },
        { L"microsoft\\windows\\explorer", L"Windows Explorer" },
        { L"\\windows\\temp", L"Windows" },
        { L"$recycle.bin", L"Recycle Bin" },
    };
    wchar_t low[MAX_PATH];
    wcsncpy(low, path, MAX_PATH - 1); low[MAX_PATH - 1] = 0;
    _wcslwr(low);
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (PathContains(low, map[i].sub)) {
            wcsncpy(out, map[i].app, (size_t)cch - 1);
            out[cch - 1] = 0;
            return;
        }
    }
    // Fallback: owning app by extension.
    if (!OwningAppForFile(path, out, cch)) {
        wcsncpy(out, L"Unknown", (size_t)cch - 1);
        out[cch - 1] = 0;
    }
}

BOOL OwningAppForFile(const wchar_t* path, wchar_t* out, int cch) {
    const wchar_t* ext = wcsrchr(path, L'.');
    if (!ext || ext == path) return FALSE;
    wchar_t app[256];
    DWORD cchApp = 256;
    HRESULT hr = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_FRIENDLYAPPNAME,
        ext, NULL, app, &cchApp);
    if (SUCCEEDED(hr) && app[0]) {
        wcsncpy(out, app, (size_t)cch - 1);
        out[cch - 1] = 0;
        return TRUE;
    }
    return FALSE;
}

BOOL OwnerForFile(const wchar_t* path, wchar_t* out, int cch) {
    PSECURITY_DESCRIPTOR sd = NULL;
    PSID owner = NULL;
    BOOL ok = FALSE;
    if (GetNamedSecurityInfoW(path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
            &owner, NULL, NULL, NULL, &sd) == ERROR_SUCCESS && owner) {
        wchar_t name[256], domain[256];
        DWORD nName = 256, nDom = 256;
        SID_NAME_USE use;
        if (LookupAccountSidW(NULL, owner, name, &nName, domain, &nDom, &use)) {
            _snwprintf(out, cch, L"%s\\%s", domain, name);
            out[cch - 1] = 0;
            ok = TRUE;
        }
    }
    if (sd) LocalFree(sd);
    return ok;
}
