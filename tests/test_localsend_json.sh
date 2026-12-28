#!/bin/sh
set -eu
base=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -g \
  "$base/tests/localsend_json_test.c" "$base/dsi_localsend/source/ls_json.c" \
  -o "$tmp/ls_json_test"
"$tmp/ls_json_test"
