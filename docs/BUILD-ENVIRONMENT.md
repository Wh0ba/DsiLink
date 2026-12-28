# Build and evidence

- Linux development/test environment: GNU Make, a GCC host compiler, OpenSSL 3,
  Python 3.12.16. Host code requires Python >=3.11; TLS lab requires OpenSSL 3 CLI
  and Python linked against TLS 1.3-capable OpenSSL.
- Nintendo DSi: Wonderful GCC ARM 16.2.0, BlocksDS 2.1.0-1, Mbed TLS 3.6.4-2.
  See [toolchain-lock.json](evidence/toolchain-lock.json) for exact package
  filenames, versions and archive SHA-256 values obtained from the repositories.
  Follow the [official installation instructions](https://blocksds.skylyrac.net/docs/setup/linux/).
  The scratch system required relocated host toolchain executables; a normal
  /opt/wonderful SDK installation should not need that workaround.
- Android: Eclipse Temurin JDK 21.0.13.1+2, Gradle 8.13 wrapper (pinned distribution hash), Android
  Gradle Plugin 8.13.2, Kotlin 2.2.21, platform API 36 revision 2, build tools
  35.0.0, target SDK 37, min SDK 26. Dependencies are from the pinned
  Google/Maven Central declarations. No production signing key is included. The Android artifact was built with all
  37 tasks executed and debug APK v2 signature verified. The temporary
  build-local Maven cache forwarded requests to official HTTPS repositories
  (verified TLS); shipped source has original normal repositories.
- Desktop: `make desktop`, run `python3 DSiLink.pyz --help`. Tk is optional.
- Host regression: `make test` on Linux (OpenSSL dev headers, GNU compiler).
- Full development build: `bash scripts/build-all.sh` with the toolchains
  already installed. Source is not dependent on any scratch build proxy,
  local host paths, test identities, or generated private keys.
- Release hashes verify exact artifacts in the release ZIP; debug signing,
  dependency metadata, build paths and ZIP timestamps may affect rebuild
  hashes. We verified the original M1 NDS was exactly reproducible in this
  session, not that every platform binary must be byte-for-byte deterministic.

GUI smoke test was attempted, but this execution environment denies new
AF_UNIX listening sockets needed by Xvfb, so no fresh GUI screenshot is claimed.
The development workspace includes historical docs/results.txt and
docs/SHA256SUMS for v0.1 M1; new evidence is under docs/evidence. No
performance, Wi-Fi, FAT power-loss or Android-device claim follows from
host build/loopback results alone.
