# LocalSend interoperability research — historical M2 security gate

> **Update:** The owner opted into explicit plaintext HTTP. The separate 0.3 experimental receiver is described in [LOCALSEND-HTTP.md](LOCALSEND-HTTP.md). The encrypted-production gate below remains closed; this historical M2 document is not a status claim about the new receiver.

**Status: no LocalSend implementation, bridge, discovery listener or real-file
feature is enabled in this release.** DL01 is a different synthetic diagnostic
wire protocol; successful DL01 roundtrips are not LocalSend compatibility tests.

## Upstream target selection (2026-12-28)

The official [v2.2 specification](https://github.com/localsend/protocol/tree/62bd3406ec80d62f2ed46269cdc06c4dcc391083) and
[protocol changelog](https://github.com/localsend/protocol/blob/main/CHANGELOG.md)
describe the stable v2 API. Selected immutable protocol revision: `62bd3406ec80d62f2ed46269cdc06c4dcc391083` (commit message “add 2.2”). The exact README at that revision was retrieved and SHA-256 verified locally: `8914eba06c26744261bbd9c0df071a2d13bc99b4f3d47cc0e9627ac577a9bb4e`. Pin the full upstream checkout and licenses before implementing the adapter. Do not
assume the experimental v3 material is a supported wire protocol.

The first independent unmodified client test target is **LocalSend v1.19.1**
(Android, iOS, Windows, Linux), release tag commit **e81861cbb444a423a86262b2731c917ba7ed2eaf**;
the [upstream releases](https://github.com/localsend/localsend/releases)
and [app changelog](https://github.com/localsend/localsend/blob/main/app/assets/CHANGELOG.md)
identify 1.19.2 as a macOS-only update. Where available, use 1.19.2 on macOS.
Record the exact installed version, build identifiers and binary hash for each
test, rather than claiming all LocalSend releases are compatible. No release
assets or full source checkout were obtained here and none was tested.

Do not start from older v1.18.x builds for a secure target: upstream's 1.19.0
and 1.19.1 changelog documents relevant authentication, input-size and
resource-bound fixes. Review its
[security advisories](https://github.com/localsend/localsend/security/advisories)
before each compatibility run, including the
[web sharing authentication issue](https://github.com/localsend/localsend/security/advisories/GHSA-hxmj-fjxh-v795).
HTTPS is necessary but not sufficient for trusted peer identity.

## Required adapter contract

| Operation | Wire target | DSi Link requirement |
|---|---|---|
| Discover | UDP IPv4 multicast 224.0.0.167:53317 | Explicitly selected interface, bounded peer cache and JSON; drop loopback/self announcements; reply only to announcement requests. Untrusted discovery metadata. |
| Register | POST /api/localsend/v2/register | Native HTTPS peer exchange, direct-IP fallback; no background scanning; associate verified TLS certificate fingerprint with peer, not the untrusted JSON alias/IP. |
| Prepare upload | POST /api/localsend/v2/prepare-upload | Bounded metadata with sender info and file IDs, names, types, declared lengths and optional SHA-256. Get local consent before issuing per-file tokens and session ID; support partial acceptance. |
| Upload | POST /api/localsend/v2/upload | Stream opaque bytes; require sessionId, fileId and token, matching authorized live peer. Check length, optional digest and committed storage result before reporting success. |
| Cancel | POST /api/localsend/v2/cancel | Match authenticated sessionId; cancel pending work and clean safe staged data, preserve existing files. No unsupported resume scheme. |

Use TCP 53317 by default, permit explicit configuration, and reject incompatible
major versions. Native TLS sessions have no browser-download mode, no auto-accept,
and no insecure fallback. An announced fingerprint locates a peer, but only
verified certificate possession and a user-approved out-of-band comparison
establish durable trust. A short PIN, peer alias, claimed fingerprint or source
address alone is never durable identity. Verify identity on each request and
prevent an untrusted HTTP endpoint from replacing a remembered HTTPS channel.

Error contract: preparation accepts/partially accepts through the documented
session/token response; malformed request 400; explicit rejection 403;
contention 409; applicable PIN handling 401/429. Upload requires validated
parameters and returns 403 for unauthorized use and 422 for supplied digest
mismatch (introduced in protocol 2.2), never success for partial bytes. Enforce
deadlines, maximum requests, constrained metadata, filename/FAT safety and
bounded concurrency. See upstream for precise success/error schemas. LocalSend
1.19.0 made sending checksums opt-in; test both supplied and absent hashes
without claiming an absent remote digest checked. Unsupported HTTP-only and
browser modes are disabled, not advertised as safe interoperability.

## Architecture decisions

1. **Direct**: M2's validated protected DSi session, bounded staging/storage and
   security review are prerequisites. A native HTTPS server/client must be
   measured against BlocksDS ARM7/ARM9 resources on the physical device, with
   secure entropy provisioning and real client certificates. No HTTP parser
   or listener is enabled merely for discovery before this gate.
2. **Optional bridge**: if direct TLS exceeds measured DSi limits, a PC/Android
   may represent the DSi as a clearly labeled virtual LocalSend device. Each
   stage must independently require an authenticated, consented session; a
   bridge cannot forward personal files to DL01. Separate terminal states
   distinguish accepted/staged on bridge from checksum-verified DSi commit.
   A bridge should advertise only while a protected DSi endpoint is available.
3. **Reverse direction** means DSi/bridge uploads to standard receiving client
   endpoints, not enabling LocalSend's optional browser download API.
4. Never report direct compatibility from bridge logs or from mocks.

## Acceptance matrix

All listed client tests use explicitly approved, synthetic/generated payloads
first, then user-approved files only after M2/M4 gates. Each cell records
actual discovery, confirmation and both transfer directions, matching independent
SHA-256, no SD mutations beyond allowed test root, and observed release/version.

| Platform / target | Direct DSi | Optional bridge |
|---|---|---|
| Honor X9c Android / v1.19.1 | Not implemented or tested | Not implemented or tested |
| iOS / v1.19.1 | Not implemented or tested | Not implemented or tested |
| Windows x64 / v1.19.1 | Not implemented or tested | Not implemented or tested |
| Linux x64 / v1.19.1 | Not implemented or tested | Not implemented or tested |
| macOS / v1.19.2 (if available) | Not implemented or tested | Not implemented or tested |

For every client/platform pairing, require all these result records before
release: multicast discovery and direct-IP fallback; local confirmation and
explicit rejection; empty file, multi-file and multi-chunk; collision/FAT names;
byte-for-byte integrity; malformed/oversized metadata; token mismatch and replay;
supplied wrong SHA-256; missing SHA-256; unverified/changed peer certificate;
cancel and disconnect at multiple offsets; busy receiver; reconnect after network
change; and denial of plaintext/browser modes. Exercise known upstream issues
defensively with bounded, synthetic test data. Measure device memory, handshake
time, throughput and UI response on real hardware. Capture redacted logs only
(no keys, tokens, PINs, personal names or private file paths).
