# DSi Link protocol families

- DL01: existing 24 KiB plaintext diagnostic, documented in [PROTOCOL](../docs/PROTOCOL.md). Isolated LAN only.
- DL02: TLS 1.3 laboratory synthetic-only protocol, wire contract in [M2-SECURITY-LAB](../docs/M2-SECURITY-LAB.md).
  [Static header fixtures](fixtures/dl02-headers.json) are public deterministic parsing inputs, never session credentials.
- General file operations: not yet versioned or enabled. Never interpret DL01/DL02 synthetic success as authorization for user files.
- LocalSend: independent future official v2.2 adapter, with pinned revision and test matrix in [LOCALSEND](../docs/LOCALSEND.md).
