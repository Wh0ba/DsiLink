#!/usr/bin/env bash
# Reproduce with the pinned, installed toolchain from docs/BUILD-ENVIRONMENT.md.
# Does not install dependencies, touch the device, or sign with production keys.
set -euo pipefail
cd "$(dirname "$0")/.."
make test desktop nds tls-lab apk
