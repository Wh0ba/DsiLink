# DSi Link · 0.5.1 LocalSend HTTP Lab

By Abdulwahab Fanar. This build adds startup and launcher credits. Launch the NDS from SD with TWiLight Menu++. The title ID is a placeholder and SysNAND installation is untested.

**Experimental bidirectional LocalSend v2 over explicitly opted-in HTTP.**
The standalone ROM uses an original touch-first dual-screen graphical
interface: picture previews and transfer progress on the top display,
touch navigation, a six-thumbnail photo browser and transfer controls on
the bottom screen. It retains read-only access to internal camera NAND,
multi-file send and receive, and coordinated ARM7/ARM9 power-off.

Start with the [0.5.0 setup and hardware test guide](docs/LOCALSEND-0.5.0.md).
The owner confirmed phone-to-DSi receive worked using the 0.3.1 hotfix.
The 0.5.0 UI and physical power-off behavior remain hardware-unverified.
Older [0.4.1](docs/LOCALSEND-0.4.1.md), [0.4.0](docs/LOCALSEND-0.4.md),
[0.3.1](docs/LOCALSEND-HTTP.md) and [M2](docs/M2-RELEASE.md) documents are
historical. HTTP is unencrypted; use a trusted private LAN and non-sensitive
test data.

## Historical 0.2.0 M2 Lab

**Development snapshot, not a production file manager.** The original M1 NDS
reported working by the owner has been rebuilt from source byte-for-byte. The
updated desktop and Android sources continue DL01; a distinct DL02 host
reference tests mutual TLS and staged synthetic storage. Personal-file
transfer, LocalSend and persistent background support are not enabled.

See [M2 acceptance matrix](docs/M2-RELEASE.md), [protected transport lab](docs/M2-SECURITY-LAB.md),
[storage prototype](docs/M2-STORAGE.md), [LocalSend research](docs/LOCALSEND.md),
and [background feasibility](docs/BACKGROUND.md). For the separate compiled
DSi TLS measurement ROM with weak SDK RNG (synthetic only), follow
[the device TLS lab walkthrough](docs/M2-DSI-TLS-LAB.md). Original v0.1 test logs and
binary hashes in docs/ are historical; see the release package for current
artifact hashes.

An experimental two-way Wi-Fi test for a modded DSi, an Android phone or a PC. **Use only on an isolated, trusted 2.4 GHz LAN with no internet uplink. There is no authentication, pairing or encryption.** This build cannot transfer your own files. It generates a 24 KiB pattern, writes and verifies a new SD file, then downloads it and checks every byte.

[Original brief](PROJECT.md) · [Protocol](docs/PROTOCOL.md) · [Security and SDK notes](docs/SECURITY.md) · [Device checklist](docs/HARDWARE.md) · [Notices](THIRD_PARTY.md)

## Run one test

1. Back up the SD card first. Use a disposable test card with at least 1 MiB free. Reserve an empty folder named DSiLink at the card root. Copy DSiLink.nds to your normal homebrew folder. No system applications, firmware or ROMs are included.
2. Configure a compatible private 2.4 GHz access point in DSi Internet settings. For WPA2 try Advanced Setup. Use one host on the same LAN. Allow communication between local stations while keeping the LAN isolated from other devices and the internet. Do not set up port forwarding.
3. Start one of the hosts below. Record its private IPv4 address and TCP port.
4. Launch the NDS file in DSi mode through TWiLight Menu++. Use Left/Right to select the four address fields and port. Up/Down changes one unit. L/R changes 100. Tap the minus or plus area to adjust. Press A or tap Run test to approve one transfer. Hold B to cancel at an upload block boundary. START exits while idle. Wi-Fi association, connection and storage calls can block.
5. Look for the verified result on both screens. The new file is sd:/DSiLink/xxxxxxxx.bin where the eight characters are a random hexadecimal ID. Each run creates a new file. Remove only known probes offline when finished. An interruption can leave a .tmp file or a verified .bin if the final reply was lost. No overwrite or automatic cleanup of earlier sessions occurs.

### Windows or Linux

Install Python 3.11+ with Tk for the optional GUI. No pip packages are required. Replace the example address with the **host's** private IPv4 from ipconfig or ip addr. On Windows use py -3, on Linux use python3.

```sh
py -3 DSiLink.pyz --bind 192.168.1.2 --isolated-lan --gui
python3 DSiLink.pyz --bind 192.168.1.2 --isolated-lan --port 4747
```

The GUI listens only after Start test session. Stop session interrupts waiting or an active transfer. Upload and verified readback are shown separately. The CLI starts immediately. Default binding is loopback for testing. Enter starts another GUI session, Esc closes the window. The last three GUI results are kept in memory. If Tk is unavailable omit --gui. The source entry point is desktop/dsilink.py.

For a separate **local computer-only** TLS experiment (no LAN or actual DSi),
install OpenSSL 3 CLI and run:

```sh
python3 DSiLink.pyz --secure-lab
```

The experiment uses disposable certificates and TLS 1.3; it verifies the
generated data in a local connected socket pair, then deletes the ephemeral
identities. It does not enable DSi user-file access or establish physical pairing.

### Android

Install the locally built v0.2-lab debug APK on a test device. Android may reject an update from an older APK signed by a different debug key; uninstall the old experimental package first only if needed (this removes its app-local data). Confirm package link.dsi.experimental. Select the appropriate private interface and tap Start test session. Allow local network access when prompted on Android 17. Keep the host screen open. Switching apps or rotating may cancel the bound service. The phone listens on TCP 4747. Verify local test file opens the native document picker and compares the selected stream to the pattern locally. It does not send it. English and Arabic UI strings, RTL support and light/dark themes are included.

### If it fails

- Need DSi mode or SD means to check launch mode, SD write protection and the folder name. Check space includes failure to query free clusters.
- If Wi-Fi fails, check the saved profile, WPA2 compatibility and 2.4 GHz support, then restart the app. Do not weaken your normal network.
- For a timeout, confirm the exact private interface, host port, station isolation and firewall. Limit any firewall rule to the test LAN. Hotspots may block inbound traffic. Try a standalone isolated router.
- If access is denied on Android, check the local-network grant and choose the correct interface again. On a name collision use a fresh session. On a checksum failure, stop and inspect the test card offline.

## Build from source

Use the repository root. Builds are versioned recipes. Local debug keys, build paths and timestamps can change artifact hashes.

| Target | Prerequisites | Command |
|---|---|---|
| dsi/DSiLink.nds | BlocksDS 2.1.0, Wonderful GCC ARM 16.2, blocksds-mbedtls 3.6.4-2 | make nds |
| DSiLink.pyz | Python 3.11+ | make desktop |
| DSiLink-Android.apk | JDK 21, included Gradle 8.13 wrapper, Android platform 36 and build tools 35.0.0 | make apk |
| Linux loopback suite | GNU make, GCC, GNU ld, OpenSSL 3 CLI and development headers, Python 3.11+ | make test |
| Kotlin interoperability | After make test, Kotlin 2.2.21 and Java on PATH | bash tests/kotlin.sh |
| GUI smoke test | After make test desktop, Linux with X display, Tk and ImageMagick | python3 tests/gui.py |
| Host microbenchmark | Python 3.11+ | python3 tests/bench.py |

Follow [BlocksDS setup](https://blocksds.skylyrac.net/docs/setup/linux/) and install blocksds-toolchain plus blocksds-mbedtls. If relocated, export WONDERFUL_TOOLCHAIN, BLOCKSDS and BLOCKSDSEXT to the Wonderful root, core and external directories. Set ANDROID_HOME to the Android SDK. Use the Google and Maven Central repositories in android/settings.gradle. The Gradle build compiles against API 36, targets API 37 and references the new permission by name. Install dependencies before offline builds. No network is required at runtime beyond the LAN.

## Scope of the evidence

- The lab program implements only one generated file, manual IPv4, progress, exclusive file creation, readback and failure handling. The device transfer buffer is 8192 bytes. There is no authenticated general file browser, automatic discovery, persisted trust, notification queue, real-device resume, save manager or release signing.
- The Linux harness compiles the same C protocol and file logic with POSIX sockets and OpenSSL SHA-256. The ARM build uses DSWiFi, libnds FAT and Mbed TLS SHA-256. The host tests cannot validate flash semantics or real radio behavior.
- tests/sd_model.py is an offline single-writer model of traversal rejection, Unicode, partial resume, search, named conflicts, timestamped backups and restore. Its grant flag simulates revocation. It never exposes a server. tests/test_tls.py is an independent host-only experiment.
- docs/host-benchmark.csv measures a Python socket pair, temporary file and SHA-256. Peak traced allocations exclude OS buffers and native memory. No DSi performance claims can be drawn from it.
- [Desktop.png](docs/Desktop.png) shows the running Linux GUI after a loopback test. [Prototype.png](docs/Prototype.png) is a simulated DSi layout from the C drawing routines and libnds font, not a hardware capture. See [emulator results](docs/EMULATOR.md) for separate melonDS runs. The owner subsequently reported M1 success on a real DSi; this is an owner-reported result, not an independently repeated device test. M2 device security, FAT and Android lifecycle remain unverified.
