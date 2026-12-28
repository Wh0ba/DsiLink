# Acceptance log — M1 owner-reported success; new checks pending

The owner reported a successful M1 test on a physical DSi. The supplied NDS was rebuilt byte-for-byte in this migration. All checkboxes below are new structured verification tasks, not claims about previous hardware evidence.

Record build SHA-256, console model, launcher version and mode, phone and OS build, router or hotspot setup, error code and outcome. Use a disposable FAT32 test card with a backup. Keep private addresses, SSIDs, certificates and device identifiers out of published logs.

## DSi and DSi XL, repeat for each

- [ ] Start in DS mode and check the refusal. Start in DSi mode via TWiLight Menu++, check the SD directory and the two displays. Check legibility, touch targets, D-pad repeat, A, B and START. Check a write-protected or missing card.
- [ ] Configure a compatible 2.4 GHz WPA2 advanced profile, disable internet and client isolation on a private test AP. Repeat with an isolated Android hotspot if available. Check connection failure, incorrect port and an unavailable host.
- [ ] Run PC then Android as host. Confirm one new 24576-byte file and compare SHA-256 with PROTOCOL.md on a separate reader. Verify no unrelated files changed. Repeat after relaunch and with low space.
- [ ] Hold B at a block boundary. Drop the link before BEGIN, during each PUT and during GET. Expect no new final file before validated COMMIT. After COMMIT a valid final file can remain. Inspect leftover .tmp files offline. Restart with a fresh ID.
- [ ] Measure peak heap, stack and frame response on both systems. Log elapsed association, first byte, writes, reread, download, SD free space and retries over at least five runs. Benchmark alternative buffers in separate compatible lab builds before changing DL01. No device performance baseline exists yet.

## Phone and PC

- [ ] Honor X9c on Android 16, then an Android 17 test device. Check installation, UI scaling, Arabic RTL, dark theme, TalkBack, rotation, background cancellation and port reuse. On Android 17 deny, grant and revoke local network access. Check airplane mode with Wi-Fi re-enabled and mobile data disabled.
- [ ] With SAF select a valid probe, an empty file and a document whose grant is withdrawn. Cancel the picker. Confirm no document content leaves the phone.
- [ ] Run the Python package on Windows and Linux. Check firewall scope, start twice, timeout, cancel by closing the window, and verify repeated connections.
- [ ] In melonDS with legally supplied DSi system files and a scratch SD image, check UI and file writes if supported. Never record emulated Wi-Fi as hardware validation.

## Before any release with personal data

- [ ] Review and validate entropy, authenticated encryption, negative pairing tests, revocation and fail-closed behavior on actual devices.
- [ ] Bring offline filesystem cases to real FAT and SAF, including aliases, interrupted replacement, recovery, revoked roots and full storage. Validate safe power-loss behavior on disposable media.
