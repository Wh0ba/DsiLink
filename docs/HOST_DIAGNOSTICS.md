# Host diagnostic improvements (M2 development snapshot)

These changes continue the v0.1 DL01 diagnostic only. The .nds wire bytes,
port default, deterministic 24 KiB test payload and SHA-256 checks are unchanged.
Real-file and LocalSend controls remain unavailable.

- Desktop CLI/GUI report the three 8 KiB upload blocks and three readback blocks
  separately (48 KiB combined payload progress, excluding control bytes). The GUI
  stays below completion until readback matches. The Start button becomes Stop
  during a session; Esc or window close requests cancellation. Cancellation
  stops the host side and does not promise rollback of a DSi file already
  committed or removal of interrupted temporary files.
- Listen up to 120 seconds on the configured interface, then close the listener
  once a client connects. Post-connect desktop transfer has a 20-second idle
  timeout and a 120-second absolute deadline; cancellation wakes a blocked
  connected socket and polls the waiting listener at most every 250 ms. No
  auto-reconnect/second client; users may explicitly start a new session.
- Android source similarly displays the direction-specific progress, explicitly
  locks real-file modes, requires isolation acknowledgement, closes its listener
  after acceptance and sets a timer to truncate stalled exchanges. The timer is
  serviced by the Android main looper and is not a demonstrated real-time
  wall-clock guarantee during OS suspend. The new 0.2-lab debug APK was
  successfully rebuilt and signature-verified; new physical Android testing
  remains required. See [APK evidence](apk-check.txt).
- These screens make no throughput, battery, DSi TLS, pairing or compatibility
  claims. Progress counts verified synthetic payload bytes, not radio bandwidth.

Host regression: `python3 -m unittest discover -s tests -p test_lab_session.py -v`
after the existing C probe is compiled by `make test`. Covers waiting
cancellation, connected stalled cancellation, an absolute read deadline under
drip-feed and unchanged C wire roundtrip with upload/readback progress.

Kotlin 2.2.21 host regression compiled the same Android Probe.kt and
passed a native C roundtrip, including the expected progress sequence
(0, 8192, 16384, 24576, 32768, 40960, 49152). This is not an Android
activity/lifecycle test.
