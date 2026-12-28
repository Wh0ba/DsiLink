# DL01 wire protocol

This is a disposable synthetic test profile. It carries no filenames, credentials, user content or general file commands. The DSi opens one TCP connection to a private IPv4 host. The host initiates all eight requests in order and waits for a response before continuing. No discovery, compression, encryption or authentication is negotiated. A future secure protocol must use a separate listener and must never fall back to DL01.

Each frame starts with a 20-byte header. Integers are unsigned, big endian. TCP boundaries are irrelevant. Read the exact header, validate every field against the current state, then read exactly the allowed payload. Unknown values terminate the session. The largest payload is 8192 bytes.

| Offset | Bytes | Meaning |
|---|---|---|
| 0 | 4 | ASCII DL01, version 01 |
| 4 | 1 | Request opcode or response status |
| 5 | 1 | Reserved, zero |
| 6 | 2 | Request ID, mandatory sequence 1 through 8 |
| 8 | 4 | Nonzero host-generated transfer ID for one session |
| 12 | 4 | Request byte offset or successful next offset |
| 16 | 4 | Payload byte count |

| Request | Op | Offset | Request body | Success body and next offset |
|---|---|---|---|---|
| 1 | 1 BEGIN | 0 | empty | empty, 0 |
| 2–4 | 2 PUT | (ID − 2) × 8192 | 8192 bytes | empty, offset + 8192 |
| 5 | 3 COMMIT | 24576 | 32 raw SHA-256 bytes | same digest from SD, 24576 |
| 6–8 | 4 GET | (ID − 6) × 8192 | empty | 8192 bytes, offset + 8192 |

Byte i is i modulo 251, starting at 0. Digest is
`0b0dc76edcab4939c5e942e63d0eeeb2ac0a874561bfa945ed054cc4eb14b146`.
The receiver checks the pattern before writing each block, on SD reread and before returning each block. Hosts compare all downloaded bytes with the generator. The server accepts no path from the client. The DSi formats a fixed eight-digit lowercase hexadecimal ID in sd:/DSiLink with a .tmp extension, then changes it to .bin only after close, reread, size and digest checks.

Responses echo both IDs. Success is 128. Errors have no body. Codes are 129 disconnected (normally just EOF), 130 invalid frame or state, 131 name collision or inaccessible name, 132 I/O error, 133 pattern or digest failure, 134 insufficient or unknown free space, 135 cancelled. Ignore the offset on error. Reject malformed responses and stop immediately. A failed reply or download after COMMIT can leave an already verified file. Restart with a fresh ID. No network resume or overwrite is implemented.
