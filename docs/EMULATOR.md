# melonDS 1.1 evidence

These Linux emulator runs used DS mode. No DSi firmware, BIOS dump, NAND image or physical hardware was available.

| Program | Observed result |
|---|---|
| Packaged DSiLink.nds | The DSi mode guard displayed the expected refusal. [Capture](melonDS-guard.png) |
| UI-only test ROM | Both screens rendered. The simulated progress at 16 KiB and interface controls come from the product drawing code. No networking or storage runs in this preview. [Capture](melonDS-layout.png) |
| ARM FAT test ROM | The receiver processed a compiled-in synthetic packet stream, wrote three 8192-byte blocks, verified SHA-256 with Mbed TLS and read back 24576 correct bytes. Repeating BEGIN returned collision code 3. [Capture](melonDS-fat.png) |

The FAT harness substitutes a disposable emulated DLDI volume and in-memory socket callbacks for the production sd:/ volume and TCP. The emulator logged a DLDI driver fit warning. An independent check of the resulting scratch image found the directory entry 00000001BIN and the exact expected 24576-byte sequence at byte offset 385024, including the final byte. This confirms the data reached the image. It does not validate a DSi SD controller, the DSi filesystem mount, Wi-Fi or timing.

To reproduce, set up BlocksDS as in README, run tests/build-ui-preview.sh and tests/build-fat-test.sh separately and load the printed ROM paths into melonDS in DS mode. Use a **new empty disposable DLDI image** with no folder synchronization for the FAT test. Reusing an image intentionally causes a duplicate on the first request. Do not install these test ROMs on hardware. Only the normal DSiLink.nds is distributed as a handheld executable.
