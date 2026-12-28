#!/bin/bash
# Build an emulator-only layout preview. No Wi-Fi, no SD mount, no file operations.
set -eu
dest=$(mktemp -d)
mkdir "$dest/source"
cp dsi/Makefile dsi/icon.gif "$dest"
cp dsi/source/*.h "$dest/source/"
sed -i 's/^NAME .*/NAME := Preview/' "$dest/Makefile"
sed '/    status("Checking SD");/,$d' dsi/source/main.c >"$dest/source/main.c"
cat >>"$dest/source/main.c" <<'C'
    meter(16384);
    controls(0);
    consoleSelect(&top);
    printf("\n  UI SIMULATION");
    for (int frame=0;;frame=(frame+1)%72) {
        if (pollKeys() & KEY_START) return 0;
        if(frame%12==0) devices(frame/12);
    }
}
C
make -C "$dest"
echo "$dest/Preview.nds"
