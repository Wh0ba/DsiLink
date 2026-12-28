# DSi Link 0.3.1 — LocalSend HTTP Hotfix (historical)

> For the new bidirectional ROM, see [0.4.0 setup and test guide](LOCALSEND-0.4.md). This document records the 0.3.1 receiver-only release.

**Experimental, separately opted-in, plaintext receive-only ROM.** No custom
Android or desktop companion is required for the intended LocalSend workflow.
The owner has explicitly accepted HTTP; production TLS remains research.
HTTP can be intercepted, modified, replayed or impersonated by LAN peers;
the session tokens, source IP, peer fingerprint and optional SHA-256 do not
authenticate anyone. Use a backed-up test SD card and an isolated, trusted
2.4 GHz LAN with no public/internet-facing access. Never transfer sensitive data.

## First physical test
1. Back up the card and put the new standalone NDS in your homebrew folder.
   It never installs a system title or changes NAND. Keep the prior M1 ROM.
2. Connect the phone/PC and DSi to the same private Wi-Fi subnet; configure
   a saved compatible DSi Internet profile and allow local station traffic.
3. Launch the new ROM in DSi mode using TWiLight Menu++. Press A to explicitly
   enable HTTP. A writable SD card and private IPv4 are required. The ROM
   creates only the dedicated folder `sd:/DSiLinkInbox`.
4. In the official LocalSend app, disable Encryption in Settings and use
   standard port 53317. Choose one tiny non-sensitive file with a simple
   ASCII filename such as `test.txt`. Choose the receiver named
   **DSi Link HTTP** if discovered. Otherwise try manual IP or local-network
   discovery, if exposed by your LocalSend version; use the screen address.
5. Check the displayed filename, size and unverified sender. Press A to
   approve within 45 seconds or B to reject. A new button press is required.
6. Check the sender and the DSi for success; the ROM reports `Saved / readback verified`.
   Inspect the file on the SD card offline. Compare SHA-256 on the sender and
   the SD copy if possible. Try rejecting a second tiny file and sending the
   same filename again to see that the existing file survives.
7. B cancels or rejects; START stops the receiver/exits. Re-enable LocalSend
   encryption after testing. If a stale hidden `.dsilink-incoming.part`
   remains after interruption, inspect it only offline. Never delete other
   files blindly or interrupt power during SD writes.

If multicast discovery fails, use the synthetic direct-IP probe on a PC:
```sh
python3 tools/localsend_http_probe.py 192.168.1.100 --isolated-lan
```
Replace the example address with the DSi screen address. This only transfers
a 24 KiB generated fixture. It is not an independent LocalSend app test.
If even GET info fails, record the displayed IP and error, check whether both
devices are on the same private subnet, and check AP isolation. Do not port-forward.

## Protocol and current scope
- LocalSend v2 HTTP API per [pinned v2.2 specification](https://github.com/localsend/protocol/tree/62bd3406ec80d62f2ed46269cdc06c4dcc391083).
  The pinned README SHA-256 is 8914eba06c26744261bbd9c0df071a2d13bc99b4f3d47cc0e9627ac577a9bb4e.
  UDP multicast announcement/fallback replies (224.0.0.167:53317) where supported;
  direct TCP register/info on 53317, prepare-upload, upload, cancel.
- One approved file per session, max 32 MiB, conservative ASCII FAT-safe leaf
  name up to 120 chars. No batch, folders, outgoing files, browsing, downloads,
  overwrite, deletion, resume, PIN, background service or system file access.
  Large previews/metadata are rejected by the 8 KiB cap. Fixed-length and
  HTTP/1.1 chunked bodies are supported. The decoded payload must match the
  approved size and digest (if supplied). Ambiguous length plus chunked framing
  is rejected; no transfer-coding chains or request pipelining.
- Local approval is required before a stage file is opened; only private
  same-subnet peers are accepted. A session/token and peer address correlate
  a single live offer; 90-second postapproval expiry, 15-second idle timeout,
  15-minute transfer deadline. A serialized receiver handles remote cancel
  while awaiting upload; during an active transfer use B or disconnect the
  sender. Local SD calls may block. No untrusted incoming filename escapes
  the inbox. See [storage boundary](LOCALSEND-INBOX.md).
- SHA-256 of received bytes and SD readback checked; compare sender hash if
  provided. No cryptographic sender verification or confidentiality. This is
  not a secure transfer, even if a digest matches.
- FAT publication, multicast, socket timing, free-space/sync behavior and
  actual official-app interoperability must still be checked on a physical DSi.
  A host loopback harness cannot validate these. No measured DSi throughput.

## Build and regression
Pinned BlocksDS 2.1.0, Wonderful ARM GCC 16.2, blocksds-mbedtls 3.6.4-2,
with standard toolchain environment:
```sh
make localsend
make localsend-test
make test
```
The native C HTTP/parser/inbox code is shared between the ARM ROM and the
POSIX/OpenSSL host harness. The test harness simulates local approval; it does
not emulate the DSi screen, Wi-Fi or FAT. No old M1/M2 ROM or host app is changed.

### 0.3.0 build evidence (2026-12-28)
- ARM ROM linked and converted with BlocksDS ndstool 2.1.0.
- 14 native receiver HTTP loopback cases passed, including positive transfer,
  no-hash/empty file, explicit decline, wrong size/digest/token, cancel,
  wrong source, replay, interrupted upload, collision, malformed headers,
  traversal and batch rejection.
- Eight inbox UBSan regression groups passed; strict JSON parser passed
  valid/invalid schema cases and 20,000 deterministic mutations.
- Full host regression: 56 Python unittest cases passed, alongside the
  legacy native and staged-storage checks. No independent official LocalSend
  binary or physical DSi test performed in this build environment.


### 0.3.1 physical feedback and diagnostic fix
The owner reported actual discovery and the "Waiting for approved upload"
screen, followed by HTTP 400 from LocalSend's Rust client. A host
reproduction using a streamed, chunked body returned 400 after successful
prepare on 0.3.0, and returned 200 with identical saved bytes on 0.3.1.
This is a plausible explanation, not a capture of the phone's actual request.
The new ROM retains a "Last error" diagnostic on-screen and responds with
JSON message text for framing and query rejections. If it still fails,
record the DSi error and the phone LocalSend version, without sending
sensitive files. B cancels the active offer before retrying.
The 0.3.1 ROM compiled successfully, 21 HTTP cases and 63 full Python
regression cases passed. This hotfix remains one-file receive-only. The
separate multi-file and direct NAND photo sender work is not in this ROM.
