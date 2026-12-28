# Third-party notices

Original source is MIT licensed. No commercial games, Nintendo firmware, keys, system software or Nintendo UI art are included. Nintendo and DSi are marks of their respective owner. This independent project is unaffiliated.

- BlocksDS 2.1.0 includes libnds (docs/licenses/LICENSE), FatFs (LICENSE.FatFs), ARM7 core (ARM7.txt), DSWiFi (COPYING), lwIP (COPYING.lwip) and embedded TLS notices (COPYING.mbedtls). The UI prototype uses the libnds console font. DSi Link uses an original launcher icon and tile graphics.
- Mbed TLS 3.6.4 is used under Apache-2.0. See docs/licenses/MbedTLS.txt. The ARM executable links SHA-256. The SDK toolchain includes GCC runtime libraries under the GCC runtime exception and picolibc under its component notices.
- Android uses Kotlin, AndroidX Activity, Jetpack Compose and Material 3 under Apache-2.0. See docs/licenses/Apache-2.0.txt and the metadata in dependencies and the debug APK. No proprietary Android SDK platform is distributed separately.
- Python, Tcl/Tk, OpenSSL and the Linux C compiler are user-installed runtime or test dependencies. No cryptographic keys are packaged in source.
- The Gradle 8.13 wrapper is distributed under Apache-2.0. The distribution URL and checksum are pinned in android/gradle/wrapper/gradle-wrapper.properties.

- The modified ARM7 core is derived from the BlocksDS default ARM7 core
  (Zlib; source explicitly marked modified). It preserves the SDK service
  startup and adds a coordinated physical power-button request.
- TJpgDec R0.03 (ChaN, 2021) is vendored from the installed BlocksDS
  photo-slideshow example with RGB555 output and additional input bounds
  checks; license in docs/licenses/TJpgDec.txt and in vendor/tjpgd.c.
- LodePNG 20230410 (Lode Vandevenne, Zlib) is vendored from the installed
  BlocksDS PNG screenshot example; the header config disables unnecessary
  encoder/disk/ancillary code and substitutes bounded custom allocations.
  License and copyright notice remain in vendor/lodepng.c and .h.

- The 0.5.0 touch interface uses original DSi Link pixel glyphs, geometric
  icons and raster layout code under MIT; no commercial console interface
  graphics or fonts are distributed.
