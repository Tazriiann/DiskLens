#!/bin/sh
# DiskLens build — cross-compile the Windows .exe with Zig (0.15.x).
# Usage: ./build.sh            (uses `zig` from PATH)
#        ZIG=/path/to/zig ./build.sh
set -e
cd "$(dirname "$0")"
ZIG="${ZIG:-zig}"
"$ZIG" cc -target x86_64-windows-gnu -O2 -o DiskLens.exe \
  src/common.c src/model.c src/hashutil.c src/rules.c src/scanner.c \
  src/cleanup.c src/monitor.c src/lock.c src/ui.c src/main.c \
  disklens.rc \
  -luser32 -lgdi32 -lshell32 -lcomctl32 -ladvapi32 -lshlwapi \
  -Wl,--subsystem,windows
ls -la DiskLens.exe
