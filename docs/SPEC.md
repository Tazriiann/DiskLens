# Disk Analyzer App — SPEC (locked Dec 5, 2026, taz)

Working name: DiskLens (taz can rename). Portable Windows app, single .exe,
no installer, writes no files. Dark purple theme, same family as TimerGo.

## Core features (taz's list)
1. Fast drive scan (MFT-based) — folders/files ranked by size, visual map,
   location, size, created + modified dates.
2. File details panel — click a file: full path, size, created/modified/
   accessed dates, owner, owning application (default association).
3. Live creation monitor — watches files being created in real time, logs
   process name, app, exact time, path. LIMIT (honest): Windows does not
   record the creator process for old files — for those, show best guess
   from folder + owning app.
4. Why it exists — plain-English explanations for known patterns
   (Windows Update leftovers, browser cache, shader cache, temp files...).
5. Safe-to-delete verdict — green / yellow / red per file/folder, with reason.
6. One-click cleanup — only green "safe" items (Temp, Recycle Bin, update
   leftovers, caches, Delivery Optimization). Shows space to free first,
   asks to confirm.
7. Duplicate finder — identical files by size + hash, wasted space shown.
8. Largest files list — top 100 biggest files on the drive.
9. Forgotten big files — large files not opened in months.
10. Hibernate switch built in — off/on from inside the app (frees ~6 GB on
    taz's 16 GB PC). Sleep still works; Fast Startup note shown.
11. Drive overview — total vs free space, biggest folders at a glance.
12. Dark purple theme, same as TimerGo.
13. TIME FILTER (added Dec 5) — "created in the last [value] [unit]",
    units minutes / hours / days, from last 5 minutes up to 90 days.
    Combines with size sorting (newest space-hogs first).
14. CODE QUALITY (added Dec 5) — clean, quality code, modular, room to
    expand/improve/scale. Separate modules: scan engine, safety-rules
    engine, live monitor, cleanup engine, UI. New features plug in without
    rewriting the app.
15. ANIMATIONS (added Dec 5) — simple, smooth animations on every click:
    hover/press states, smooth slider, animated scan progress, panel
    transitions. Timer-based easing, no jank.
16. DRIVE LOCK (added Dec 5) — a "Drive Lock" panel: drive selector
    listing fixed/removable drives, plus an on/off toggle. ON sets the
    selected volume read-only (hidden diskpart script: select volume +
    "attributes volume set readonly") so no files can be created or changed
    on that drive while locked; OFF clears it ("attributes volume clear
    readonly"). Requires admin — if not elevated, use the "Restart as
    administrator" flow first. HARD GUARD: never lock the system drive
    (where Windows is installed, normally C:) or the drive the app itself
    runs from — refuse with a clear message (Windows and the browser need
    to write there constantly; locking it would break apps). UI warns that
    apps with open files on a locked drive may error while locked, and that
    the lock persists until turned off, even after a restart. On app start,
    detect each listed volume's current read-only state (diskpart
    "detail volume") and show it in the panel. Same modular structure,
    dark purple theme, smooth toggle animation.

## UI DESIGN (added Dec 5 — Fluent 2 / Windows 11 + Nielsen/Shneiderman)
- Sidebar navigation (Fluent NavigationView pattern). Window ~1100x700,
  resizable, minimum ~960x600. Left sidebar 240px, persistent.
- Sidebar zones: app logo + name at top; primary nav in the middle;
  Settings + Help at the bottom (never mixed with content nav).
- Max 7 primary items, each an icon WITH a text label (never icon-only);
  active page marked with fill + accent bar + bold label together
  (not color alone).
- One task per page, one primary action per page. Pages:
  1. Overview — drive total/free, biggest folders, status cards
     (admin mode, locked drives, hibernate state)
  2. Scan — file/folder browser ranked by size, time filter
     (last 5 min … 90 days), click a file for details panel
     (path, dates, owner, owning app, safety verdict, why it exists)
  3. Cleanup — safe items, space-to-free preview, confirm dialog,
     one-click clean (green items only)
  4. Duplicates — duplicate groups, wasted space, select-and-remove
  5. Largest Files — top-100 list, plus a Forgotten sub-tab
     (big files not opened in months)
  6. Live Monitor — real-time creation feed (process, app, time, path)
     with the honest note that files created before monitoring
     cannot be attributed
  7. Drive Lock — drive selector + on/off toggle (non-system drives
     only, admin required)
  Bottom: Settings (admin relaunch, hibernate on/off toggle, about) —
  hibernate lives here. Help (how to use, safety rules, shortcuts).
- Progressive disclosure: summary first, details on click/expand.
  No page shows everything at once.
- Design rules: Fluent 2 (Effortless, Calm, Familiar) — quiet,
  uncluttered, rounded corners, motion that informs, never shows off.
  Dark purple theme kept (TimerGo palette). 4px spacing grid
  (4/8/16/24/32), consistent margins, Segoe UI throughout, body text
  13–14px (minimum 12px), tabular numbers in tables.
- Consistency (Shneiderman): same colors, terms, button styles on every
  page; same action always works the same way.
- Informative feedback on EVERY action: hover/press states, progress
  bars, result messages. Destructive actions get a confirm dialog and
  are reversible where possible (confirm before delete; never delete
  without showing what will go).
- Every screen answers: Where am I? What can I do? Where can I go?
- Keyboard: Tab order works, Esc closes dialogs, Ctrl+F searches lists.
- Empty states: each page shows a helpful empty message before it has
  data (e.g. Monitor: "Start monitoring to see files as they are
  created").
- Modular code structure and smooth timer-based easing animations
  from the spec are kept.
16. DRIVE LOCK (added Dec 5, taz — for use while browsing YouTube):
    lock a selected drive so no files can be created on it while locked.
    Toggle on/off per drive. LIMITS: NEVER the system drive (normally C:)
    — Windows and the browser need to write there constantly; non-system
    drives only (D:, E:, USB...). Needs admin. Implemented via diskpart
    volume read-only attribute; lock persists until turned off, even after
    restart. App detects current lock state on start.

## UI DESIGN (researched Dec 5, 2026 — Fluent 2 / Windows 11 guidelines,
   Nielsen/Shneiderman, sidebar-pattern references)
- Sidebar navigation (Fluent NavigationView): 240px persistent left bar,
  logo top, primary nav middle, Settings + Help bottom. Max 7 primary
  items, icon + text label, active = fill + accent bar + bold.
- One task per page, one primary action per page. Pages: Overview, Scan,
  Cleanup, Duplicates, Largest Files (incl. Forgotten tab), Live Monitor,
  Drive Lock; Settings at bottom (admin relaunch, hibernate toggle).
- Progressive disclosure: summary first, details on click/expand.
- Rules: 4px spacing grid, Segoe UI, body 13–14px (min 12px), tabular
  numbers, consistent colors/terms/buttons everywhere, feedback on every
  action, confirm + reversible destructive actions, keyboard nav + Esc,
  helpful empty states, every screen answers Where am I / What can I do /
  Where can I go. Calm, uncluttered, dark purple theme kept.

## GitHub (Dec 5, taz — prepare now, push later on his word)
- ~/workspace/disk-analyzer-app/ is the repo root, ready to push as-is:
  README.md, MIT LICENSE, .gitignore (exe + build outputs excluded),
  src/ modules, assets/ icon, docs/ spec. Do NOT push yet. Exe goes in
  a GitHub Release later, not in the repo.

## Build notes
- Same toolchain as TimerGo: C, Win32 API, Zig cross-compiler
  (x86_64-windows-gnu), single .exe.
- TimerGo precedent: ~/workspace/timergo/ (TimerGo.c, timergo.ico, .rc).
- Taz's PC: Ryzen 7 5700X, 16 GB RAM, C: drive full (Dec 5, 2026).
