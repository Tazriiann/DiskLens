<div align="center">

<img src="assets/disklens-icon-256.png" width="96" height="96" alt="DiskLens icon">

# DiskLens

**See what fills your drive — and clean it safely.**

A tiny portable Windows disk analyzer. One `.exe`, no installer, nothing written to your PC.

[![Release](https://img.shields.io/github/v/release/Tazriiann/DiskLens)](https://github.com/Tazriiann/DiskLens/releases)
[![License: MIT](https://img.shields.io/github/license/Tazriiann/DiskLens)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%2F%2011-8B5CF6)](https://github.com/Tazriiann/DiskLens/releases)
[![Language](https://img.shields.io/badge/language-C%20%2F%20Win32-8B5CF6)](src/)
[![Size](https://img.shields.io/badge/size-~300%20KB%20single%20.exe-8B5CF6)](https://github.com/Tazriiann/DiskLens/releases)

</div>

![DiskLens — Overview page](DiskLens-preview.png)

## Why DiskLens?

Your C: drive is full and Windows won't tell you why. DiskLens shows you — every folder ranked by size, every file with its story: when it was created, which app it belongs to, why it exists, and whether it's safe to delete. And when you find the junk, it cleans it in one click — only the safe stuff, only after you confirm.

## Features

1. **Fast drive scan** — run as administrator and it reads the NTFS `$MFT` directly; otherwise it falls back to a standard scan and says so.
2. **File details** — click any file for its full path, size, created / modified / last-opened dates, owner, the app that opens it, a safety verdict, and why it exists.
3. **Live creation monitor** — watches the drive in real time and logs files as they are created, with time, path, and a best-guess app.
4. **Why it exists** — plain-English explanations for known patterns (Windows Update leftovers, browser caches, shader caches, temp files…).
5. **Safe-to-delete verdicts** — every file gets a green / yellow / red verdict with the reason, so you never have to guess.
6. **One-click cleanup** — green (safe) items only: Temp files, Recycle Bin, update leftovers, browser and thumbnail caches. Shows how much space you'll free, asks you to confirm, and touches nothing else.
7. **Duplicate finder** — groups identical files (same size + same content hash) and shows the wasted space; deleting keeps one copy.
8. **Largest files** — the top 100 biggest files on the drive.
9. **Forgotten files** — big files you haven't opened in 6 months.
10. **Hibernate switch** — turn hibernate off from Settings to delete `hiberfil.sys` and free disk space (about 6 GB on 16 GB of RAM). Sleep still works.
11. **Drive overview** — total vs. free space, biggest folders, and headline stats at a glance.
12. **Dark purple theme** — quiet, uncluttered Fluent-style UI with a sidebar: one page per job, nothing crammed together.
13. **Time filter** — show only files created in the last 5 minutes … 90 days (minutes / hours / days), combined with size sorting and name search.
14. **Clean, modular code** — separate modules for the scanner, safety rules, monitor, cleanup, drive lock, and UI, so new features plug in without rewrites.
15. **Smooth animations** — timer-based easing on hover states, toggles, the slider, and scan progress. No 60-fps repaint loop: the UI only redraws what changed.
16. **Drive Lock** — make a non-system drive read-only so nothing can be created or changed on it, and unlock it again. Needs administrator rights, and **never** locks the Windows system drive or the drive DiskLens runs from.

## Download

Get `DiskLens.exe` from the [**Releases**](https://github.com/Tazriiann/DiskLens/releases) page and double-click it. No installation, no setup. If Windows SmartScreen warns you on first run (it's a new, unsigned app), click **More info → Run anyway**.

## How to use

1. Pick a drive on the **Overview** page and press **Scan drive**.
2. Browse **Scan** for the biggest files, **Cleanup** for safe leftovers, **Duplicates** for wasted copies, **Largest Files** for the top 100, **Live Monitor** to watch new files appear, and **Drive Lock** to freeze a drive.
3. For the full picture — system folders, fast MFT scan, system cleanup, hibernate, and Drive Lock — press **Restart as administrator**. The app runs without admin by default and tells you exactly what is hidden.

## How to build

Requirements: [Zig](https://ziglang.org/download/) 0.15.x (it cross-compiles the Windows `.exe`; no Visual Studio needed).

```sh
./build.sh
# or, by hand:
zig cc -target x86_64-windows-gnu -O2 -o DiskLens.exe \
  src/common.c src/model.c src/hashutil.c src/rules.c src/scanner.c \
  src/cleanup.c src/monitor.c src/lock.c src/ui.c src/main.c \
  disklens.rc \
  -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lshlwapi \
  -Wl,--subsystem,windows
```

Source layout:

```
DiskLens/
├── src/            # C sources — one module per concern (see docs/SPEC.md)
├── assets/         # app icon (.ico + preview png)
├── docs/           # full feature spec
├── disklens.rc     # icon resource
├── build.sh        # build script
├── README.md
└── LICENSE
```

## Honest notes and limits

- **Admin is needed for the full scan, system cleanup, hibernate, and Drive Lock.** Without it, DiskLens scans only what your account can read — and it shows a banner saying what is hidden instead of hiding it silently.
- **The live monitor only attributes files created while it is running.** Windows does not record which process created a file, so the monitor logs creations instantly with a best-guess app from the folder — it never invents a process name.
- **Drive Lock never locks the system drive** (where Windows lives) or the drive DiskLens runs from. The lock stays on until you turn it off, even after a restart, and apps with open files on a locked drive may show errors while it is locked.
- **Last-opened dates can be stale** — Windows often has last-access updates turned off.
- **The MFT scan is best-effort.** If the `$MFT` cannot be read or a record looks wrong, DiskLens falls back to a standard scan and tells you in the status bar.
- DiskLens only ever deletes what you tick in Cleanup / Duplicates, after a confirmation dialog. It never deletes system files on its own.

## License

MIT — see [LICENSE](LICENSE). Copyright © 2026 Tazrian Rafin.
