#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp /tmp/dsilink-inbox-test.XXXXXXXX)
trap 'rm -f "$bin"' EXIT HUP INT TERM
"${CC:-cc}" -DHOST_TEST -std=c11 -Wall -Wextra -Werror -g \
  -Wno-deprecated-declarations -fsanitize=undefined \
  tests/localsend_inbox_test.c dsi_localsend/source/inbox.c -lcrypto \
  -Wl,--wrap=statvfs -Wl,--wrap=fsync -o "$bin"
"$bin"
