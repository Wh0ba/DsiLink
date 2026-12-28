# DSi Link 0.2.0 M2 laboratory snapshot
**2026-12-28 · Read before installing.**

This release continues the exact M1 source snapshot identified by original
archive comment commit `d6877f3b3139b5eca27a9bbccf6489a09b80a436`. The Git
bundle contains a local imported baseline branch `baseline-v0.1-m1` and the
`migration/m2` branch. The source archive is not the original complete Git
history; the local import commit is a new checkpoint, not the upstream commit.
There has been no NAND, firmware, bootloader, launcher, or system-file
modification.

## Two different laboratories

- **M1 / DL01, port 4747:** unchanged NDS. Owner-reported hardware success
  and fresh byte-identical rebuild. Desktop and Android diagnostic releases
  add clear upload/readback progress and bounded session lifecycle.
  Unauthenticated. Generated 24 KiB probe only. Use an isolated trusted LAN.
- **M2 / DL02, port 4748:** separate experimental ROM and PC helper for
  synthetic TLS handshake testing. No real-user-file commands. Despite TLS
  peer validation, the SDK entropy source is unsuitable as a production
  cryptographic RNG. Use a disposable isolated setup and disposable
  credentials, never trust a successful handshake as evidence of security.
  The protected host-only reference is also available via
  `python3 DSiLink.pyz --secure-lab`.

## Acceptance matrix

| Milestone | Evidence in this delivery | Status |
|---|---|---|
| M0 | Source imported; baseline branch + migration branch; exact package manifest | Passed |
| M1 | Original 17 regressions rerun; uploaded ROM/desktop checksums match historical manifest; original ROM rebuilt byte-identical; owner previously reported real DSi success | Baseline preserved; new hardware run pending |
| M2 | Host Python/ C TLS 1.3 synthetic interoperability, exact pin/replay/size checks; C storage backend test suite with staged actual filesystem write/readback, collision and interruption; separate ARM TLS ROM compiled with actual SDK | Research only; production blocked by weak SDK entropy, untested DSi TLS, FAT backend and durable recovery |
| M3 | Android/desktop DL01 improvements: progress, cancellation and scope labels | Signed debug APK built and Kotlin↔C loopback passed; full file manager, SAF uploads, queues and Android foreground hosting not implemented |
| M4 | Pinned LocalSend v2.2 protocol revision, target versions and direct vs bridge matrix | Not implemented/tested |
| M5 | Cooperative/launcher/background research and test gates | No resident service or launcher patches |
| M6 | Build scripts, host test CI recipe, hashes, source archive, rollback/hardware checklist | Lab delivery only, not production |

## Security stop conditions

The actual linked SDK archives were disassembled in this environment. The
Mbed TLS entropy hardware callback loops over DSWiFi `Wifi_Random`, copies the
low byte and unconditionally returns success; the DSWiFi primitive updates a
32-bit xorshift state. This is not a cryptographically secure source.
See [SDK entropy audit](evidence/entropy-audit.txt). Production must use a
reviewed entropy and credential-provisioning design with the vetted TLS
library and verified failure/cold-boot behavior. A PIN, WPA2 or a TLS handshake
on weak entropy cannot substitute for that. No general file features are
connected to either lab. No unsecured fallback.

The staged storage engine's verified POSIX backend is separate from the
shipped ROMs. FAT rename, aliases, recovery journaling and cancellation
during SD writes still require an actual backend and physical tests on
disposable media; ASCII-only strict names are a conservative prototype choice.
No overwrite, backup/replace, browsing, resume or delete is offered to a
remote peer. No automatic system or existing SD modifications.

## Verification summary

63 regression checks/groups passed: 8 original DL01 native wire checks, 42
Python unittest cases (including 9 original model/TLS cases), and 13 C staged
storage groups (including 20,000 deterministic invalid-name checks). Kotlin/C
roundtrip independently passed, and both packaged Python entrypoints were
smoke-tested. Both NDS artifacts built and passed header CRC checks; the M1
ROM reproduced byte-identically. The APK was built, debug-signed, signature
and ZIP alignment checked; no phone/emulator install test. GUI smoke testing
was blocked by the sandbox X server socket restriction, so the preserved
screenshots are historical. No new DSi hardware throughput, memory high-water,
secure entropy, or FAT power-loss result was collected.

## Verifying and reproducing

See [BUILD-ENVIRONMENT](BUILD-ENVIRONMENT.md) and [HARDWARE](HARDWARE.md).
Check release hashes before using the files. On Windows PowerShell:
`Get-FileHash -Algorithm SHA256 .\DSiLink.nds`; on Linux:
`sha256sum -c SHA256SUMS` in the release folder.

Host regression: `make test`. Linux host integration tests exercise actual
native C logic, not emulated ARM networking. The tests require no personal data
or credentials; use private temporary directories. The test-only C TLS client
requires an inherited connected AF_UNIX socketpair, so it cannot expose a
remote service and writes only a fixed generated file in a scratch root.
Build-test logs are in docs/evidence. Original v0.1 screenshots and historical
test logs are retained; they must not be presented as new device captures.

## Owner's next test

First repeat the original DL01 probe on the familiar SD/test LAN using the
updated host. Confirm the generated file size and digest from PROTOCOL.md.
Only after that, optionally run the separately labeled TLS lab on a backed-up
disposable SD test setup following [its dedicated instructions](M2-DSI-TLS-LAB.md). Report the
exact build hash, console model, launcher/DSi mode, handshake success or error,
elapsed handshake/transfer shown, and whether any unexpected SD changes were
observed. Do not share device/host private keys, certificates, raw entropy,
SSID, private IP, personal files, or device identifiers. Do not intentionally
interrupt power on the valuable SD.
