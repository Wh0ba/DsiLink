# Separate experimental DSi TLS measurement ROM (DL02)

**Not a secure DSi file-transfer release. The SDK entropy path is not a
cryptographically secure randomness source.** A successful authenticated
TLS exchange is useful measurement evidence, not evidence of protection on
this platform. The ROM carries generated data only. It does not expose user
files, accept remote paths, issue file commands, intentionally create files,
or fallback to DL01. Neither production DSi pairing nor real LocalSend
transfer is enabled. Test with a disposable, backed-up SD card and an
isolated private LAN containing only the two test endpoints, with no uplink,
forwarding or other peers. Never reuse these disposable certificates.

## Source and build

The M1 baseline remains independent in `dsi/`. This separate ROM in
`dsi_tls_lab/` uses the SDK's shipped DSWiFi and ARM7 DSWiFi core, Mbed TLS
3.6.4, BlocksDS 2.1.0 and ARM GCC 16.2. It compiled successfully here. The
device UI and network/TLS runtime have **not** been exercised on physical
hardware or demonstrated in emulation.

```sh
make -C dsi_tls_lab
```

Output: `dsi_tls_lab/DSiLink-TLS-Lab.nds`. The host adapter is
`desktop/tls_lan_lab.py`; run via Python 3 and OpenSSL 3 in PATH, or the
separate TLS lab zipapp if packaged. The stock M1 desktop app remains a
different entrypoint.

## Hardware test procedure

1. Back up the SD card and use disposable media/profile. Connect the PC and
   DSi to an isolated private network. No Internet access or sharing with
   other devices. On the DSi use saved DSi-mode Wi-Fi credentials. Correct
   the DSi date/time before testing; validation of certificate times must not
   be bypassed.
2. From the source folder, use Python and OpenSSL on the PC to generate
   one-time disposable test keys. Replace the sample IP with the **PC's
   actual private LAN IPv4 address**. Both output directories must be new
   (not pre-existing). Example:

   ```
   python3 desktop/tls_lan_lab.py provision --bind 192.168.1.5 --port 4748 --state tls-pc-test --export DSiLinkTLSLab
   ```

   Packaged equivalent, if supplied:

   ```
   python3 DSiLink-TLS-Lab.pyz provision --bind 192.168.1.5 --port 4748 --state tls-pc-test --export DSiLinkTLSLab
   ```

   The PC state holds the host private key and only the simulated device's
   public certificate; the export contains only the device's private key
   plus both public certificates and literal endpoint. The test generates
   keys through host OpenSSL (short-lived 24-hour certificates). The
   device's credential may be exposed due to weak entropy during the test;
   no identity may be reused elsewhere. Do not copy the PC state folder
   to SD. It must stay private on the PC. Directory/file mode restrictions
   are applied on POSIX; this is not integrated with host keychain or
   Android Keystore. Do not send any key files or SD contents in reports.
3. Copy the `DSiLinkTLSLab` export directory to the SD root:
   `sd:/DSiLinkTLSLab/{host.pem,device.pem,device.key,endpoint.txt}`.
   Copy the separate `DSiLink-TLS-Lab.nds` ROM onto SD and launch it in
   DSi mode with TWiLight Menu++. The app displays the complete host
   certificate SHA-256 fingerprint across four lines. Compare **all 64 hex
   characters** to the provisioning command's printed host fingerprint.
4. Start the listener on PC:

   ```
   python3 desktop/tls_lan_lab.py serve --state tls-pc-test --isolated-lan
   ```

   Or `python3 DSiLink-TLS-Lab.pyz serve --state tls-pc-test --isolated-lan`
   when supplied. The explicit isolation flag is compulsory. The listener
   uses only the provisioned private literal IP and expires after two
   minutes. It closes after accepting one client. If firewall approval is
   required, restrict it to the isolated test network/private interface;
   refuse public access. No firewall modification is attempted by this tool.
5. Press A **only if** the host fingerprint matches and network isolation
   is confirmed. B or START aborts the device interaction. The app uses
   the fixed private IPv4 endpoint, requires the assigned DSi IPv4 to
   share that private subnet, and connects without DNS or discovery.
   The app performs TLS 1.3 with certificate verification required,
   server hostname `host`, exact approved leaf DER match, ALPN
   `dsilink-lab-dl02`, and built-in cryptographic functions. The host
   requires the disposable device certificate and checks its exact pin
   before sending DL02 frames. Ticket-based session resumption is
   disabled; the client requires certificate-based ephemeral TLS 1.3.
6. Each side verifies all bytes of the generated 24 KiB synthetic payload
   in both directions; there are no user transfers or intentional data
   writes to SD. The ROM displays coarse RTC seconds for TLS handshake
   and transfer; the host prints more precise monotonic measurements.
   Record the on-screen status, any TLS error code, timings, firmware
   mode and host log. Do not send the private key files. USB/PC/DSi
   clocks, UI responsiveness, peak RAM and entropy are not benchmarked
   until a real test is recorded. START exits. If a failure occurs,
   do not disable certificate checks or retry by falling back to
   plaintext. Check time, saved Wi-Fi settings, literal host IP,
   fingerprint, IPv4 address and isolation.
7. Each host listener attempt consumes the profile (even a failed or
   timed-out attempt). The state folder gains a `used` marker; the
   host refuses a second accept attempt. Generate a new export and PC
   state for another test, remove the old export from SD before copying,
   and delete old disposable credentials after testing. Deleting files
   does not guarantee secure erasure, another reason not to reuse keys.

The device uses cooperative nonblocking TCP/TLS I/O and a bounded
90-second session deadline (RTC and VBlank polling); SDK firmware
association and individual crypto computations may still block for brief
periods. The host has 120 seconds to accept, 15 seconds for TLS handshake,
and a 90-second bounded data phase with 15-second idle timeout. Its
listener rejects non-RFC1918 remotes; the device additionally checks its
local subnet. Private addressing is not proof of network isolation.

## Actual SDK entropy audit: production gate is blocked

We inspected the exact cross-compiled SDK package used to build this ROM:

- `mbedtls_config.h` enables `MBEDTLS_NO_PLATFORM_ENTROPY` and
  `MBEDTLS_ENTROPY_HARDWARE_ALT`; no OS-quality randomness is available
  through the default platform collector.
- The actual `libmbedcrypto.a` implementation symbol
  `mbedtls_hardware_poll` calls `Wifi_Random` once per requested byte,
  stores its low byte, sets output length equal to the requested length,
  and always reports success. This routine does not validate source entropy
  or check random-generator health.
- The actual `libdswifi9.a` implementation symbol `Wifi_Random`
  reads and updates a shared 32-bit state using xorshift32 (shift/XOR 13,
  17, 5). `Wifi_RandomAddEntropy` separately mixes values into state,
  but no valid cryptographic unpredictability/lifecycle has been shown.
  A simple 32-bit PRNG is not itself an acceptable strong entropy source.
- `MBEDTLS_HAVE_TIME_DATE`, TLS 1.3, ALPN and peer-certificate retention
  are available in the installed config. PSA persistent storage and
  ITS file support are also compiled in. The ROM does not request
  persistent keys or intentional writes; absence of all library-level
  filesystem side effects still requires device verification.

Reproducible inspection commands (adjust root exactly to SDK install):

```
arm-none-eabi-objdump -dr --disassemble=mbedtls_hardware_poll "$BLOCKSDSEXT/mbedtls/lib/libmbedcrypto.a"
arm-none-eabi-objdump -dr --disassemble=Wifi_Random "$BLOCKSDS/libs/dswifi/lib/libdswifi9.a"
arm-none-eabi-objdump -dr --disassemble=Wifi_RandomAddEntropy "$BLOCKSDS/libs/dswifi/lib/libdswifi9.a"
```

This is negative evidence for production security. TLS tests with this
SDK can give functional/measurement data only and must be labeled weak-RNG
lab tests. Good-looking random samples, successful Wi-Fi or handshake
completion do not change the gate. Next, audit and validate a maintained,
strong entropy implementation on the actual hardware, or seek an
independently reviewed provisioning/reseed design with strong unique
randomness and safe rollback behavior. Never enable personal data or
persistent production keys with the current entropy path. No alternative
clock-based or bespoke RNG is present here.

Host verification tests live in `tests/test_tls_lan_lab.py` (provisioning
isolation, explicit private bind, one-shot state, pin mismatch, public peer
rejection) and `tests/test_secure_lab.py` (actual local mutual TLS and
malformed/replayed frame rejection). These tests do not listen on a real
LAN. No physical DSi TLS interoperability claim is made.
