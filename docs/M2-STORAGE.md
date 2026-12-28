# M2 storage engine research: offline-only, Linux-tested

**This is not an enabled DSi file-transfer feature.** The baseline DL01 lab
transport still processes only synthetic 24 KiB probes. There is no socket
entry point, test PIN, permission override or UI option that can invoke the
new engine. The default ARM9 build excludes its implementation at
preprocessor level. `DSILINK_STORAGE_BACKEND_RESEARCH` is reserved for a future
build of the isolated storage engine, not a feature unlock. No ARM/FAT backend
is supplied and this code has not been built against the BlocksDS SDK here.

## What exists

- `dsi/source/staged_storage.{h,c}`: C state machine with a backend contract
  for a root chosen by local policy, before handling remote input. Receive
  sequential buffers of 1–32 KiB at explicit 64-bit offsets, with checked
  remaining-length accounting against the FAT32 limit (4 GiB − 1). Zero-byte
  files are allowed. No resume, rename, replacement, delete, list, download,
  nested path or arbitrary execution.
- Conservative ASCII basename subset (max 120 bytes, no Unicode in this
  prototype). Reject empty names, controls/NUL, slash/backslash, colon,
  percent-encoded separators, leading dot/space, trailing dot/space, DOS
  device names (including extensions), and short-name tilde aliases. This is
  deliberately stricter than full FAT long-name behavior.
- No root path from the wire. The backend rechecks authorization at begin,
  each append, seal, each verification tick and commit. No new target is
  published until flush/close, readback size/EOF and SHA-256 match. This is
  integrity checking, not authentication. Verification has bounded input
  buffers and explicit cooperative ticks; physical I/O/flush can still block.
- `tests/storage_posix.{h,c}`: private Linux reference backend for the test
  harness. Holds a locally opened directory descriptor, reserves an exclusive
  hidden stage using OpenSSL RNG, and rejects ASCII case-insensitive
  collisions. Uses `fsync` and close before reopening the stage for readback.
  Publishes a new name only using non-replacing `linkat`, then synchronizes the
  directory. The test backend assumes exclusive writers, so the ASCII
  case-collision scan has no competing case-variant writer between scan and
  publication. It also assumes a trusted local root path, including ancestors.
  It never authorizes a network-selected root.
- A failed write, size/hash mismatch, authorization revocation or explicit
  cancellation releases only the stage owned by that transaction. A failure
  to prove durability after publish returns **COMMIT_UNCERTAIN**, not success,
  retains the stage and does not delete the final. An unlink/sync failure
  becomes **CLEANUP**, not success. Stale stages are never automatically
  reused, deleted, promoted or returned to the peer.

Backend contract: callbacks must authorize the locally selected root and the
exact requested name; enforce exclusive stage ownership; flush/close and
read back the same object; detect collisions without replacing; return
uncertainty when publication durability cannot be established; and release
only owned stages. Out-of-state operations return STATE without publishing.
The caller must cancel on malformed/disconnected sessions. `ds_store_init`
is only for an unused instance; never copy or reset an active store.

## Reproduce

From the repository root, on Linux with a C compiler and OpenSSL development
headers:

```sh
sh tests/test_staged_storage.sh
```

This compiles the actual C state machine with warnings-as-errors and UBSan,
then creates/deletes only a fresh temporary test directory. Test groups cover
empty/one-byte/multi-chunk reads, path and size checks, case and symlink
collisions, late collisions, single session, wrong offset/digest/size,
injected space/write/flush failure, grant revocation, cancellation during
verification, stale stages and ambiguous publication. The deterministic name
fuzz loop tests 20,000 byte arrays. The historical Python FAT model/lab tests
remain independent.

## Release blockers and next hardware evidence

The POSIX backend uses Linux operations that are **not** libnds/FAT semantics.
The directory scan is streaming but not yet time-budgeted. FAT short/long-name
collision, FAT case/Unicode mapping and file attributes need actual device
tests. The locally selected root must be validated to exclude system, boot,
launcher, NAND and other protected paths. Root selection/authorization UI,
transaction journals, power-loss recovery, resume metadata, backup/replace
and download are unimplemented. Existing lab SDK versions and working Wi-Fi
initialization are unchanged.

Before connecting these operations to a real DSi session:

1. Validate authenticated encrypted DSi transport and entropy/provisioning
   on hardware; complete the security gate. Never connect to DL01.
2. Implement and test a FAT-specific backend on disposable SD media. Verify
   exclusive creation and no-overwrite promotion semantics, actual flush/
   close behavior, long/short aliases, hidden attributes, cluster accounting,
   first and last bytes, power-loss effects and the behavior of interrupted
   sync/rename. Avoid destructive power-loss trials on valuable media.
3. Implement a persistent transaction journal and recoverable staging/resume
   with strong identity; handle published-but-unacknowledged transfers and
   lingering stages explicitly. This prototype preserves ambiguous artifacts
   for manual inspection only and has no automatic recovery.
4. Measure peak RAM/CPU, tick time, and storage throughput on the target
   DSi/DSi XL; verify UI nonblocking behavior and single-writer SD ownership.
5. Wire the tested backend only to a mutually authenticated session with
   consent, root restrictions, explicit result codes, correct disconnect
   cleanup, bounded parsing and verified commit acknowledgement.

The Linux tests cannot prove durable physical writes after power loss,
ARM memory behavior, DSi/FAT recovery, or security against compromised local
writers. Keep DSi user-file operations disabled until these are resolved.
