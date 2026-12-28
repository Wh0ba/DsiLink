#ifndef DSILINK_LS_JSON_H
#define DSILINK_LS_JSON_H

#include <stddef.h>
#include <stdint.h>

#define LS_JSON_MAX 32768u
#define LS_BATCH_MAX 16u
#define LS_BATCH_BYTES (128u * 1024u * 1024u)
#define LS_MAX_FILE (32u * 1024u * 1024u)

struct ls_offer {
    char alias[65], file_id[97], name[121];
    uint32_t size;
    int has_sha;
    uint8_t sha[32];
};

struct ls_batch {
    char alias[65];
    unsigned count;
    uint32_t total;
    struct ls_offer files[LS_BATCH_MAX];
};
struct ls_peer {
    char alias[65], fingerprint[129];
    uint16_t port;
    int announce;
};
struct ls_acceptance {
    char session[97], tokens[LS_BATCH_MAX][129];
    unsigned count;
};
int ls_parse_batch(const char *json, size_t n, struct ls_batch *out);
int ls_parse_peer_response(const char *json,size_t n,uint16_t port,struct ls_peer *out);
int ls_parse_peer(const char *json, size_t n, struct ls_peer *out);
int ls_parse_acceptance(const char *json, size_t n,
                        const char ids[][97], unsigned count, struct ls_acceptance *out);

/* 0 on success, -1 on malformed/unsupported input. Outputs are cleared on
 * failure. HTTP-only, v2, exactly one file. No authorization implied. */
int ls_parse_prepare(const char *json, size_t n, struct ls_offer *out);
int ls_parse_announce(const char *json, size_t n, int *announce,
                      char *fingerprint, size_t cap);

#endif
