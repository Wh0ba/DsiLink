#!/usr/bin/env sh
# Linux C prototype only. No sockets or user files are accessed.
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp /tmp/dsilink-storage-test.XXXXXXXX)
trap 'rm -f "$bin"' EXIT HUP INT TERM
"${CC:-cc}" -DHOST_TEST -std=c11 -g -Wall -Wextra -Werror \
    -Wno-deprecated-declarations -fsanitize=undefined \
    tests/staged_storage_test.c tests/storage_posix.c dsi/source/staged_storage.c \
    -lcrypto -o "$bin"
"$bin"
