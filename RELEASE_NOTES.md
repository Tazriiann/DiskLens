# DiskLens v1.0.1 — Release Notes

First public release. A tiny portable Windows disk analyzer: one ~300 KB
`.exe`, no installer, nothing written to your PC. Download `DiskLens.exe`
below and double-click it. (If Windows SmartScreen warns on first run,
click **More info → Run anyway** — it's a new, unsigned app.)

## What's in it

- **See what's eating your drive** — fast scan (NTFS `$MFT` when run as
  administrator, standard scan otherwise), folders ranked by size, biggest
  folders and top-100 largest files at a glance.
- **Every file tells its story** — click any file for its location, size,
  created / modified / last-opened dates, owner, owning app, a green /
  yellow / red safe-to-delete verdict, and a plain-English explanation of
  why it exists.
- **Time filter** — show only files created in the last 5 minutes … 90 days
  (minutes / hours / days), combined with size sorting and name search.
- **Live creation monitor** — watch files appear in real time, with time,
  path, and a best-guess app.
- **One-click cleanup** — safe items only (Temp, Recycle Bin, update
  leftovers, caches), with the space you'll free shown first and a
  confirmation dialog. Never touches system files on its own.
- **Duplicate finder** — identical files by size + content hash, wasted
  space shown, deleting keeps one copy.
- **Forgotten files** — big files you haven't opened in 6 months.
- **Hibernate switch** — turn hibernate off from Settings and free ~6 GB
  on 16 GB of RAM. Sleep still works.
- **Drive Lock** — make a non-system drive read-only so nothing can be
  created or changed on it, and unlock it again. Needs administrator
  rights; it **never** locks the Windows system drive or the drive
  DiskLens runs from.
- **Fluent-style sidebar UI** — one page per job, dark purple theme,
  smooth animations, keyboard friendly (Ctrl+F to search, Esc closes
  dialogs).

## Fixed since the first build

- **Overview text overlap** — the "No scan yet…" hint was drawn on top of
  the admin banner; it now sits inside its own list area on every page,
  and the banner shortens its text instead of overflowing.
- **UI stuttering** — the app repainted the whole window 60 times a
  second; it now redraws only what changed, on demand.
- **Sidebar highlight sticking** — clicked menu items stayed highlighted;
  the highlight is now driven purely by the current page, with hover
  tracked explicitly and cleared on page change.

## Honest limits

- Needs administrator rights for the full scan, system cleanup,
  hibernate, and Drive Lock. Without admin it scans what your account
  can read and says what's hidden.
- The live monitor can't name the creating process — Windows doesn't
  record it — so it shows a best guess from the folder, never an
  invented name.
- MFT scan is best-effort with a standard-scan fallback; Drive Lock
  state detection assumes English diskpart output.
- Tested by building and static checks only; please report issues.

## Build

`./build.sh` with Zig 0.15.x — see README.md. Source is C / Win32 API
only, no third-party libraries. MIT licensed.
