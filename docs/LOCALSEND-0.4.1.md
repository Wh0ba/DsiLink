# DSi Link 0.4.1 — Photo galleries and coordinated power-off

This is an experimental DSi-mode LocalSend v2 HTTP ROM. The owner confirmed
the 0.3.1 phone-to-DSi HTTP hotfix worked on a physical DSi. This release
retains that server and the 0.4.0 bidirectional, up-to-16-file support.
Keep the known-working ROM and a backup of the SD card. All network traffic
is unencrypted; use a trusted private LAN and non-sensitive test files.
The new ROM has compiled and passed host checks, but has not been run on
physical DSi hardware.

## Start

Copy the NDS to the normal homebrew folder and launch in **DSi mode**.
With LocalSend on the same private IPv4 subnet, disable Encryption in
LocalSend, then press A on the DSi Link warning screen. The inbox is
`sd:/DSiLinkInbox`.

### Camera album

Press **X** from the main screen to browse internal camera photos.
The top screen shows a 3 × 3 thumbnail gallery; bottom screen shows
filename, album folder, size/dimensions, count selected and controls.
- D-pad moves the yellow cursor; L/R changes page.
- A marks/unmarks a photo (green check); X marks the current page.
- SELECT opens a full-screen preview. In preview, L/R move between
  photos, A marks/unmarks and B/SELECT returns to the grid.
- Y proceeds to receiver selection and confirmation. B clears selections
  first, then leaves the gallery. START exits.
- The original camera JPEG is sent, not the scaled thumbnail. The NAND
  photo volume remains mounted read-only using `nandInit(true)` and
  `nand_WriteProtect(true)`. No thumbnails, edits or caches are written to
  NAND or SD. You do not need to select SD storage in the Camera app.

### View received photos

After a phone/PC transfer completes, press **L** on the main screen.
The received-photo gallery opens the inbox in read-only mode and lists
JPG/JPEG/PNG images. D-pad moves selection, L/R changes page, A or SELECT
opens the selected image on the top screen. L/R browse adjacent photos
in preview; B/A/SELECT returns to the grid; B leaves the gallery.
No camera import, copy, delete, auto-open, or file edit is implemented.
Non-image files remain available through the ordinary SD browser (Y).

The decoder supports baseline JPEG (up to 8192 pixels per axis and 24 Mi
pixels) and PNG (up to 3 MiB input, 1.5 million pixels, 4096 pixels per
axis, with an independent bounded heap). Larger/unsupported/corrupt images
display a placeholder rather than preventing selection for sending.
Progressive JPEG, GIF, WebP and HEIC are not supported; send a standard
baseline JPEG or PNG instead. EXIF orientation is not applied. Images
retain aspect ratio and are letterboxed; PNG alpha is composited on black.
Only nine thumbnails are cached in RAM at a time. Loading can take a
moment on DSi hardware. Catalogs retain the 1,024-entry bound.

## Power button

The previous ROM embedded the stock BlocksDS dswifi ARM7 core. Its
power-button callback changes an exit flag, allowing ARM7's main loop
to return without waiting for the app on ARM9 to stop network/file
operations. That is a plausible explanation for the physical shutdown
crash reported by the owner, not a verified root cause.

This ROM builds a modified ARM7 core with the same SDK service startup
(input, sound, Wi-Fi, system/storage, camera in DSi mode and RTC). It
latches the power button and delivers a private FIFO_USER_01 request to
ARM9 rather than exiting its service loop. The ARM9 handler only records
the request. Foreground loops and HTTP callbacks observe it, cancel
transfers, unwind open photo/source files, stop the staged-receive
session and close TCP/UDP listeners. Only after cleanup and Wi-Fi
disconnect/disable does ARM9 send FIFO_PM / PM_REQ_SHUTDOWN. ARM7 stays
alive to service the shutdown request. START still requests normal
app exit; the SDK four-button chord is now also routed to ARM9 for
cleanup. Blocking SDK association, filesystem or image-decoder calls
may delay the cooperative power-off until they return. Forced or
unexpected power loss cannot be made safe by software.

## Physical test order

1. Launch, accept HTTP, wait for Wi-Fi, and briefly press Power while idle.
   Check that the console powers off rather than freezing or exceptioning.
   If that succeeds, reboot and repeat in each gallery.
2. Receive a small baseline JPEG from the phone. Wait for completion, open
   the L gallery, view its thumbnail and full-screen image.
3. Open X camera gallery. Verify existing internal camera photos appear.
   Preview one, then select and transfer two or three non-sensitive
   photos. Check they arrive as original JPEGs. Check the official camera
   app still shows its internal photos afterwards.
4. With disposable data and backed-up media, test Power while waiting for
   approval and during transfer. A completed file should remain and an
   active partial upload should be cleaned up where storage permits.
   Avoid repeatedly forcing power off during disk writes.

Physical NAND access, actual Wi-Fi transfer in this new ROM, VRAM rendering,
startup and shutdown timing have not been verified on a real DSi. If the
power-button issue persists, report whether this happened before the HTTP
warning, idle, in a gallery, or during a transfer, and whether any error text
or frozen screen appeared. Keep the previous ROM available.

## Verification

- Clean ARM7/ARM9 build against pinned BlocksDS 2.1.0 toolchain; ndstool
  reports unit code 0x02 (DSi-enhanced homebrew) with both cores.
- 82 Python unittest cases passed, including 6 new gallery tests; previous
  storage, JSON and native checks passed too.
- New gallery host checks use synthetic colored test JPEGs (640×480 and
  odd dimensions, portrait, and 4032×3024); PNG alpha; exact framebuffer
  guard checks; unsupported/oversize failure; non-image filtering, selected
  tile borders, and no source modifications; 90 deterministic malformed
  or truncated image inputs under ASan and UBSan. LeakSanitizer is disabled
  due to the host sandbox, so leaks are not separately verified.
- Host network tests exercise prior LocalSend fixed/chunked requests,
  multi-file sends/receives, readback, cancellation and malformed input.
- No claim that a physical power-off, graphics or on-device camera mount has
  already been tested. Header and compiled core checks are not hardware tests.
