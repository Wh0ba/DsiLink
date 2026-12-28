#!/bin/bash
set -eu
base=$(pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
kotlinc android/src/main/java/link/dsi/Probe.kt tests/KotlinHost.kt -include-runtime -d "$tmp/host.jar"
cd "$tmp"
java -jar host.jar > host.log &
pid=$!
for i in {1..100}; do [ -s host.log ] && break; sleep .1; done
"$base/tests/native" "$(head -1 host.log)"
wait "$pid"
cat host.log
