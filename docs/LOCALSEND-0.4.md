# DSi Link 0.4.0 — Multi-file and direct camera album HTTP lab

This standalone ROM includes the 0.3.1 chunked-upload hotfix and adds send
and batch receive via LocalSend v2. Use the official LocalSend app, no custom
host app required. HTTP is unencrypted and peer identities are unverified:
use only a trusted private LAN, never transfer sensitive photos or private
files, never port-forward. Back up the SD card. Physical NAND mounting,
network connection, FAT writes and official app compatibility are unconfirmed
for this build. The prior receiver-only ROM is retained.

## Camera photos from internal memory

The pinned BlocksDS 2.1.0 SDK example examples/demos/photo_slideshow/source/main.c
documents the camera album path nand2:/photo/DCIM/<folder>/HNI_XXXX.JPG and
mounts with nandInit(true). The [BlocksDS filesystem guide](https://blocksds.skylyrac.net/docs/guides/filesystem/)
and [peripherals guide](https://blocksds.skylyrac.net/tutorial/intermediate/peripherals/)
document the NAND photo partition. The new ROM explicitly calls nandInit(true)
and nand_WriteProtect(true) before enumerating the photo directory. It only
opens selected original photos with O_RDONLY and streams their bytes; no copy
to SD, recompression, deletion, save-data access or NAND write is implemented.
It visits the immediate album subfolders and includes JPEG/JPG candidates
whose first two bytes match the JPEG signature. The main system NAND filesystem
is never browsed or used as a source. The SD inbox directory is created only
after approval of an incoming batch.

## How to test

1. Put the new NDS in your normal homebrew folder, keeping the old hotfix.
   Launch in DSi mode through TWiLight Menu++ using the saved Wi-Fi profile.
   Put the phone/PC on the same trusted private IPv4 subnet. Disable Encryption
   in LocalSend and keep port 53317 (or note its configured port).
2. Press **A** on the initial warning to enable plaintext networking.
3. Press **X** on the DSi home screen to open the camera album from NAND.
   Confirm the top screen says CAMERA NAND (READ ONLY). If empty/unavailable,
   record the displayed error and whether the official camera shows internal
   photos. Do not alter NAND or the exploit.
4. Use Up/Down or L/R to browse pages; each entry shows its original camera
   filename and containing folder on the lower screen. A toggles one file.
   X selects eligible files on the current page (up to the batch limit).
   Y proceeds to send. B first clears selections, then backs out.
5. Choose the phone/PC by alias and IP, and press A to test registration. If
   discovery does not show it, X opens manual IPv4/port input; use arrows to
   choose the field, Up/Down to adjust one and L/R to adjust ten. The entered
   address must be in the DSi private subnet. Confirm the displayed
   destination, count and byte total with a second A press.
6. Accept on the receiving LocalSend device. The DSi hashes sources first,
   then streams each accepted file in sequence and displays its progress;
   partial acceptance is supported. A successful batch shows confirmed file
   count. Compare photo files with known originals if possible. Initially
   choose one non-sensitive photo, then two or three. Press B to cancel before
   sending further files; START exits. An interrupted response is not proof
   the receiver did not save a file, so inspect it before resending.
7. To send ordinary SD files, press **Y** from the DSi home screen; navigate
   directories with A, mark files with A, then Y to send. Selection is limited
   to the current directory. B clears selections before moving up. No SD
   source write, browsing over the network, rename, or delete is implemented.
8. To receive, use LocalSend normally and choose DSi Link HTTP. On the DSi
   offer screen review file names with Up/Down, then press A to accept the
   whole batch or B to reject. Received files go only to sd:/DSiLinkInbox.
   Existing names are not overwritten. Re-enable encryption after testing.

## Limits and error behavior

- Up to 16 files per batch, 32 MiB each and 128 MiB aggregate, conservative
  ASCII FAT-safe names; no folder transfer, PIN, resume or reverse-download
  endpoint. Camera filenames are kept, except same-name selected photos from
  different folders are sent with a folder prefix to prevent collision.
  Source filenames and bytes are unchanged. Album and SD lists are capped at
  1,024 entries; there is no on-device JPEG thumbnail/decoding in this lab.
- The source is hashed before preparation; uploads carry its SHA-256 and
  size, then are hashed again while reading. If the local file changes or
  read fails, the sender stops; completed files are not rolled back.
- Source read-only is enforced by source open flags and explicit SDK NAND
  write-protection; physical behavior has not been checked on a real DSi.
  Some disk or SDK calls can block.
- Incoming sessions have one consented batch, separate tokens for each file,
  staged per-file write and readback verification. Upload connections are
  serialized (TCP backlog 8); host test with three simultaneous clients
  succeeded, but large parallel transfers may time out on physical Wi-Fi.
  Completed files survive cancellation of the rest. Any storage failure
  terminates the remaining batch. No remote read or delete support.
- The 0.3.1 support for fixed-length or chunked HTTP request bodies and
  on-screen HTTP diagnostics remains present. Sender handles fixed-length,
  chunked and close-delimited responses. Direct register only contacts
  explicitly selected same-subnet IP/port; no redirects or encryption downgrade.
  Metadata is only sent after the second local confirmation. HTTP provides
  no verified identity or confidentiality.
- If sending fails, report DSi status/confirmed count, whether the phone
  showed an offer, LocalSend version and phone error. If receive fails,
  report Last error from the DSi. Do not share private photos as bug reports.

## Regression evidence (2026-12-28)

- Pinned BlocksDS/Wonderful ARM toolchain compiled and linked the ROM.
- 76 Python unittest cases passed: 25 native receiver HTTP tests (including
  chunked, malformed, 16-file batch, three parallel clients, cancel, collision
  and digest verification); 9 native sender HTTP and catalog tests; 42 prior
  protected/diagnostic tests. Separate storage, strict JSON mutation, and
  staged-native checks also passed.
- Independent Python HTTP peer exercised direct registration, chunked response
  JSON, multi-camera fixture transfer, same-basename disambiguation, SHA-256
  and byte checks, rejection of unknown authorization, partial acceptance,
  no-upload-needed, PIN/HTTPS refusal, abort and cancel, and ordinary SD
  fixture files. Source trees were byte-for-byte identical afterward.
  Native-C sender to native-C receiver also succeeded.
- Camera fixtures represent a host directory tree with JPEG signatures and
  synthetic bytes, not a physical NAND or full JPEG decoder test. Tests do
  not prove official LocalSend mobile interoperability, Wi-Fi throughput,
  device UI behavior, or physical NAND write protection.

Build via make localsend; check via make localsend-test and make test, using
the pinned prior SDK and OpenSSL development headers.
