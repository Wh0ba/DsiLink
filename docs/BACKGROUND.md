# Background / cooperative integration feasibility — M5 research

No resident DSi Link agent or launcher patch is shipped.

The current DSi program uses ARM9 application code, the standard DSWiFi ARM7 core,
and a mounted SD FAT filesystem. It owns its Wi-Fi and filesystem lifetime and
expects a single foreground diagnostic session. An ARM7 networking core is not
a daemon that can be expected to survive title launch; launching another
application may replace both ARM binaries or change memory/interrupt ownership.
Simultaneous unsynchronized writes to the same FAT filesystem risk corruption.

Primary source review links:
- [TWiLight Menu++ launcher source](https://github.com/DS-Homebrew/TWiLightMenu/blob/master/romsel_dsimenutheme/arm9/source/main.cpp).
  Its launch path has per-game nds-bootstrap configuration including DSi mode,
  CPU/card settings and other game-specific options; integration is not merely
  leaving a process open.
- [nds-bootstrap source repository](https://github.com/DS-Homebrew/nds-bootstrap)
  describes booting titles, with TWiLight Menu++ as a recommended frontend.
- [nds-bootstrap menu controls](https://github.com/DS-Homebrew/wiki/blob/main/pages/_en-US/nds-bootstrap/controls.md)
  document an in-game menu for supported retail titles and explicitly exclude
  homebrew from those controls.
- [nds-bootstrap FAQ](https://github.com/DS-Homebrew/wiki/blob/main/pages/_en-US/nds-bootstrap/faq.md)
  describes compatibility constraints involving different ARM7 binaries and
  memory-bank settings. These reinforce the need to test title families
  separately.

Only source excerpts/documentation were accessible here, not full pinned source
trees, compilation or hardware testing. No supported universally safe hook
allowing persistent network and SD access has been established.

## Practical roadmap, gated by M2 security

| Path | Contract | Evidence gate |
|---|---|---|
| Standalone | User opens DSi Link; host waits for an approved session; close sockets and SD handles before return to menu. | Currently only DL01 standalone is hardware-reported working. New secure sessions and reconnect remain untested. |
| Cooperative SDK | Homebrew opts in to init/tick/pause/shutdown/status; bounded transfer slices share Wi-Fi and SD ownership with app. | Explicit resource leases, no competing FAT writers; measure UI/timing/memory, lid close, radio loss, launch cleanup. |
| Quick launch | Optional isolated launcher fork/shortcut invokes standalone app; no automatic replacement of user installation. | Pinned source and license, launcher rollback, verified no unexpected SD writes. |
| In-game menu | Separate investigation, not a promised feature. | Pin nds-bootstrap source, inspect supported hooks, both processors' RAM/interrupt ownership, and filesystem arbitration. No title injections or patches unless an explicitly supported, safe integration exists, and only after consent. |

Until those gates pass, use manual return to the menu and relaunch DSi Link.
Future host queuing must preserve visible user consent and should wait for an
authenticated DSi session rather than writing in the background.

Android can support a user-started foreground service with notification/Stop
once production transfer is safe. The present app intentionally uses a
foreground-screen bound service; stop/rotate/background may disconnect it.
No wake-lock persistence, boot autorun, root or hidden listener. Android
lifecycle, notification, local-network permission and OS version checks need
physical tests. A future desktop tray mode likewise requires explicit activation
and a visible stop action; it is not enabled here.
