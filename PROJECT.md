# DSi Link — Full development prompt

You are a senior embedded systems, Android, networking and UI/UX engineering team. Build **DSi Link**, an open-source application that transforms the Nintendo DSi into a wireless file transfer device controlled from an Android phone or Windows PC.

Do not stop at a design document. Implement, compile, test and package the actual applications.

## 1. Product vision

The user installs DSi Link on their modded Nintendo DSi once. Afterwards, they can transfer personal files, homebrew applications, photos, themes and save backups over Wi-Fi without repeatedly removing the SD card.

Everything runs locally. No cloud service, subscription, account, advertisements, root access or internet connection is required.

The experience should feel like a native Nintendo-era utility, not a terminal or a generic AI-generated interface.

## 2. Architecture

Build three components in a single repository:

- **DSi client:** Native C/C++ homebrew, compiled with BlocksDS, libnds and DSWiFi into `DSiLink.nds`. Target actual DSi/DSi XL hardware running in DSi mode through TWiLight Menu++.
- **Android companion:** Kotlin, Jetpack Compose, native Android file picker and a local connection service. Test on Android 16, particularly Honor X9c, and support Android 17's local-network permission model.
- **Desktop companion:** A lightweight Python CLI and optional desktop GUI for Windows/Linux, using the same protocol. Use it as the automated integration-test host first.

Start with the phone/PC hosting a local session and the DSi connecting to it. Let the companion request transfers over that established authenticated connection. Do not implement three separate networking stacks.

Use TCP and streaming I/O. Define a documented, versioned protocol with bounded message lengths, request IDs, transfer IDs and explicit response/error codes.

Research actual SDK APIs before implementation:

- https://blocksds.skylyrac.net/docs/introduction/
- https://blocksds.skylyrac.net/dswifi/md_documentation_2internet__mode.html
- https://blocksds.skylyrac.net/docs/guides/filesystem/
- https://blocksds.skylyrac.net/docs/libs/ported_libs/
- https://developer.android.com/training/data-storage/shared/documents-files

Compare existing homebrew FTP and SFTP tools. Reuse maintained, compatible libraries where appropriate. The differentiator is a polished and safe cross-device experience.

## 3. Pairing and networking

- Connect through an existing compatible 2.4 GHz Wi-Fi network or phone hotspot. Support WPA2 in DSi mode where available.
- Provide automatic host discovery where supported, with manual IP/port entry as a reliable fallback.
- Display clear states: Connecting, Pairing, Connected, Transferring, Reconnecting and Disconnected.
- Pair one device at a time. Remember explicitly approved devices and allow revocation.
- Use a standard authenticated encrypted transport with verified certificate pinning or an interoperable vetted PSK implementation.
- Generate strong pairing credentials on the Android/PC host. Consider provisioning a pairing configuration alongside the initial NDS installation; investigate optional QR pairing later.
- **Important:** BlocksDS documents limitations in DS randomness/entropy. Verify the selected cryptographic backend and RNG before claiming secure transport. Do not invent cryptography, use a short PIN as the only protection, disable TLS validation, or silently downgrade to insecure transfer.
- If secure networking cannot yet be validated, restrict the prototype to synthetic test files on an isolated trusted LAN and clearly label it experimental.
- No internet-facing port forwarding, automatic remote access or background scanning.

## 4. File manager

The DSi should expose only folders explicitly enabled by the user on its SD card.

Supported operations:

- Browse directories, sort by name/type/date and search.
- Upload and download multiple files.
- Create folders and rename files.
- View file size, free SD space and transfer history.
- Display image thumbnails where practical.
- Back up and restore personal save files with timestamps and checksums.
- Import user-selected legitimate homebrew NDS files, themes and photos.

Use the Android Storage Access Framework rather than requesting all-files access. Restrict DSi storage operations to `sd:/` and explicitly authorized folder roots. Never modify NAND, firmware, bootloaders or system files. Do not bundle commercial ROMs or copyrighted system applications, and do not build a piracy downloader.

## 5. Transfer reliability

Design for limited memory and older Wi-Fi hardware.

- Transfer in bounded chunks, initially benchmark 8–32 KiB buffers.
- Do not load whole files or giant directories into RAM.
- Show progress, current speed, transferred bytes, remaining size and estimated time.
- Support pause, cancel and resume after a connection interruption.
- Write incoming data to temporary partial files. Verify the completed file's SHA-256 before promoting it to its final name.
- Existing files must never be overwritten silently. Offer Skip, Keep Both or Replace with Backup.
- Check available storage before writing. Preserve existing files on power loss, disconnect, write error or insufficient space.
- Reject path traversal, oversized messages, malformed filenames, unauthorized directories and invalid transfer offsets.
- Keep the UI responsive while reading, writing and networking.

## 6. Visual design

**DSi:** Design a distinctive retro-tech interface for two 256×192 screens.

Top screen:

- Connected device identity and connection status.
- Current transfer, progress bar and statistics.
- Compact illustration of the phone and DSi connected by an animated wireless signal.

Bottom touchscreen:

- Three primary tabs: Connect, Files, Transfers.
- Large tappable rows with recognizable file-type icons.
- D-pad navigation, A to select and B to return.
- Simple, tactile animations within the hardware's performance budget.
- Clearly readable pixel typography, restrained indigo/teal palette and original icons. No stock Nintendo assets, oversized popups or clutter.

**Android:** A refined Material-based companion with a retro handheld-inspired identity. One-tap connection, clear Send Files and Receive Files actions, dual-pane directory navigation where space permits, and accessible transfer cards. Support dark mode, Arabic RTL, readable text and reduced motion.

## 7. Implementation milestones

**M1 — Prove hardware feasibility:** Build a minimal DSi app with real SD access, Wi-Fi connection status, and a small transfer to a desktop test server. Measure memory and verify the connection on physical hardware when available.

**M2 — Core transfer system:** Implement authenticated sessions, streamed uploads/downloads, checksum validation, safe writes, error handling and reconnection.

**M3 — Full Android companion:** Add discovery/pairing, native file picker, browsing, multi-file queues and progress notifications with proper lifecycle handling.

**M4 — Polish and convenience:** Original dual-screen UI, backup management, transfer history, keyboard/controller navigation and desktop GUI. Add optional diagnostic logs with private values redacted.

**M5 — Release:** Package reproducible binaries, documentation and tests. Future features such as homebrew update management and photo galleries should not delay the reliable core.

## 8. Testing and acceptance

Create automated host-side integration tests and a simulated DSi filesystem for:

- Zero-byte, small and large files.
- Unicode filenames, duplicate names and nested folders.
- Interrupted transfers at multiple offsets, resume, cancellation and restart.
- Bad checksum, malformed packet, wrong pairing credentials and full SD card.
- Permission denial or revoked Android folder access.
- All transferred bytes matching their source.
- Memory usage and throughput with different buffer sizes.

Test UI and filesystem behavior in melonDS where supported. Do not treat emulator networking as proof of real Wi-Fi compatibility. Provide a real-device test checklist for DSi/DSi XL and Android.

Run a baseline benchmark on actual hardware before claiming performance numbers. Never fabricate screenshots, test results or compatibility claims. If a required SDK or device is unavailable, complete the parts that can be verified and clearly report the remaining hardware tests.

## 9. Deliverables

- `DSiLink.nds`
- `DSiLink-Android.apk`
- Windows desktop companion or runnable Python package
- Full source and reproducible build scripts
- README with installation, pairing and troubleshooting instructions
- Protocol specification, security limitations and threat model
- Automated regression tests and hardware testing checklist
- LICENSE and third-party notices
- Real screenshots or accurately labeled prototypes

**First action:** inspect the current BlocksDS examples, DSWiFi APIs and existing transfer software. Scaffold the repository and implement M1 immediately. Do not spend the entire session planning. Build one working vertical slice before expanding features. Prefer correctness and actual device compatibility over an inflated feature list.
