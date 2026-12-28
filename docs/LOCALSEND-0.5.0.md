# DSi Link 0.5.0 — Touch-first album and transfer interface

This update retains the 0.4.1 photo decoders, read-only camera NAND path,
multi-file LocalSend HTTP transfers, chunked HTTP receiver fix and coordinated
power-off code. It introduces an original, DS-resolution dual-screen graphical
interface using the native 256 × 192 displays. The design takes inspiration
from the ease of a handheld photo browser, not from copied Nintendo artwork,
fonts or application screens.

## Layout

- **Top display:** the currently focused image fills the screen in the photo
  browser. During network operations, it shows connection/transfer status,
  selected peer and filename details or progress. Images are aspect-fit.
- **Touchscreen:** home navigation, camera/received photo thumbnails, SD
  file lists, destination choice, confirmation and cancellation controls.
  The renderer uses original 5 × 7 ASCII bitmap glyphs, a light neutral
  touchscreen, muted dark photo/transfer stage and teal buttons. No Nintendo
  system UI graphics are bundled.
- Touch actions use the rising edge of a stylus press. Holding or dragging
  the stylus across screens must not activate a second control. Physical
  D-pad and face/shoulder button shortcuts remain.

## Using it

Copy the standalone NDS to your normal homebrew folder; run in DSi mode
with a saved Wi-Fi profile. Keep a backup and the known-working 0.3.1 ROM.
Disable encryption in LocalSend on the phone or PC and use a trusted private
LAN. DSi Link still explicitly requires enabling insecure HTTP; it doesn't
silently fall back to HTTP from TLS. Peer identity is not authenticated;
never send sensitive test files over an untrusted network.

After enabling HTTP, select Camera photos, SD files or Inbox photos on the
touchscreen (X, Y and L hardware shortcuts respectively).

### Camera and received photos

The upper display continuously previews the focused photo. The lower
display contains six thumbnails per page and touch controls. Tap a
thumbnail to focus it; focusing is not a transfer selection. In the NAND
camera browser, Mark/Unmark (A) selects the focused photo, Page+ (X) selects
eligible photos on the current page, and Send (Y) proceeds to receiver
selection. The page arrows and L/R browse pages; D-pad moves focus.
Back (B) clears a nonempty selection first, then returns. No selection is
sent until the receiver is chosen, registration is verified reachable,
and the local send confirmation is accepted. The receiver also accepts
the batch in LocalSend.

The received-photo browser uses the same layouts and reads files from
`sd:/DSiLinkInbox`. Tap a thumbnail or use Prev/Next, D-pad or page
controls to move focus. Use Back or B to return to the home screen.
No images are imported into the Nintendo camera album or edited.

Camera NAND is still opened with `nandInit(true)` and explicit
`nand_WriteProtect(true)`. Camera originals are read only, with no
thumbnail cache files, no NAND writes and no copying to SD required.
Decoding limits and baseline JPEG / PNG support are unchanged from
[0.4.1](LOCALSEND-0.4.1.md); progressive JPEG and other formats remain
unsupported. Thumbnails and previews are cached only in RAM.

### Send and receive

SD browser and destination selection retain the same local-only
restrictions, file and batch caps (16 files, 32 MiB/file, 128 MiB/batch),
collision handling, and explicit review/approval. The transfer status
and graphical progress bar appear on the top screen; the lower screen
offers Cancel, as well as transfer context. Use B or the touch Cancel
control during transfers. The physical START button exits. A brief
power-button press requests the 0.4.1 coordinated cleanup before power-off.
Some SDK and filesystem operations can delay cooperative cancellation.
No changes were made to the LocalSend wire protocol.

## Hardware test checklist

1. Boot to the new warning screen. Check both screens, then use the
   stylus to enable HTTP. Test idle power-off and normal START exit.
2. Open Camera; verify the previews are actual existing internal photos.
   Test page arrows, scrolling with D-pad and L/R, checkmarks, Clear/Back,
   and selecting a few images. Confirm the original photo names.
3. Transfer a couple of non-sensitive camera images to LocalSend, with
   explicit outgoing confirmation and receiver approval. Verify the
   originals remain visible in the official camera app.
4. Receive several baseline JPG/PNG test images from the phone, accepting
   on the DSi. Watch upper-screen progress. Open Inbox photos after
   the batch completes and view their previews.
5. Test SD file list, receiver selection, manual IPv4/port and explicit
   consent with both the stylus and physical buttons.
6. If all above succeed, on backed-up disposable media try Cancel and
   Power during a non-sensitive transfer. Keep the known-working ROM
   available. If anything fails, report the on-screen status and the
   stage where it happened.

## Validation scope

The clean pinned BlocksDS 2.1.0 ARM build succeeded; ndstool reports DSi
unit code 0x02. All 83 Python unittest cases passed, with separate native
touch, renderer, staged storage, strict JSON and inbox checks. The raster
and image tests run with ASan/UBSan (LeakSanitizer disabled on this host).

Host raster tests exercise both independent framebuffers, rendering bounds,
button drawing, clipping, rounded panels, glyphs and ellipses. Touch tests
exercise screen-edge hitboxes and the press/release latch. Photo tests use
synthetic JPEG/PNG fixtures and malformed input; the existing receive/send,
staged storage, JSON and TLS lab regression suite remains part of the build.
Host-rendered preview images, when included in the lab, are framebuffer
captures of synthetic data—not photos of a physical DSi.

The new ROM requires real DSi hardware verification for VRAM display, touch
calibration, speed, Wi-Fi, NAND mounting, and power-off. The earlier 0.3.1
phone-to-DSi receive hotfix is the only physical transfer explicitly confirmed
by the owner. No claim of a physical device test is made for 0.5.0.
