# Native LocalSend HTTP inbox — storage boundary

This separate experimental receive-only frontend accepts newly named files
into the dedicated SD folder `sd:/DSiLinkInbox`, after user consent and
plaintext opt-in in the LocalSend application. It is not part of DL01 and
does not enable files through the old lab transfer. The inbox API itself
does not implement transport, discovery, session authorization, or consent.
Plain HTTP permits active peers to observe or alter traffic and impersonate
senders. An optional SHA-256 value supplied by the sender does not authenticate
it. Use only an isolated trusted LAN and backed-up disposable SD.

- ARM accepts the fixed local root only; root must exist. No network-selected
  root, system/NAND access, subdirectories, delete/replace/download, resume
  or automatic stale stage recovery.
- Conservative ASCII FAT-safe leaf names (up to 120 characters); reject hidden
  names, traversal/separators, controls, encoded separators, short-name tilde
  aliases and reserved device names. Unicode names are deliberately rejected.
- One transfer at a time, 32 MiB maximum, 32 KiB maximum per append. Streaming
  SHA-256; receive exactly declared bytes. Check available space including
  a 64 KiB reserve. The limit is conservative, not a measured performance
  target.
- An exclusive `.dsilink-incoming.part` file in the dedicated root stages
  each transfer. Existing target is rejected at begin and before publication.
  Cancellation or prepublication I/O/size/hash failure removes only the active
  owned stage. If cleanup fails, the error is explicit; the stage blocks new
  transfers rather than being silently overwritten. Do not remove stale
  stages while the app runs. Inspect/remove only the known stage offline.
- Before success, verify streamed SHA-256 against optional sender hash,
  synchronize and close, reopen and rehash the stored bytes, check exact
  EOF, then publish. Readback uses an 8 KiB static buffer and cancellation
  checks between chunks; individual disk calls or directory collision scans
  may block.
- Linux uses non-replacing link publication and directory sync; the pinned
  BlocksDS libnds `fat_rename` directly invokes FatFs `f_rename`. The DSi
  app assumes exclusive SD writer ownership, checks collision again before
  FAT rename, never calls unlink on an existing destination, and reports a
  noncollision rename failure as uncertain, leaving the stage untouched.
  Physical flash durability, FAT crash behavior, long/short aliases and
  power-loss recovery require real hardware testing. No journal, replacement
  or resume.

Host tests use only a new temporary directory:
```sh
sh tests/test_localsend_inbox.sh
```
Eight regression groups pass (warnings-as-errors, UBSan): traversal/name/size,
empty/single/multichunk files, optional hash, collision, symlinks, exclusive
stage, corrupt stage/digest/size, incomplete/excess chunks, injected low space
and sync failure, cancellation, and a late collision. The same implementation
also compiled as an ARM946E-S object against the pinned ARM compiler and
BlocksDS/mbedtls headers. This does not establish real-device interoperability,
FAT behavior or throughput.
