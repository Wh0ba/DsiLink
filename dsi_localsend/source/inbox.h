#ifndef DSILINK_INBOX_H
#define DSILINK_INBOX_H
#include <stddef.h>
#include <stdint.h>
#ifdef HOST_TEST
#include <openssl/sha.h>
typedef SHA256_CTX inbox_hash;
#else
#include <mbedtls/sha256.h>
typedef mbedtls_sha256_context inbox_hash;
#endif

#define INBOX_MAX_SIZE (32u * 1024u * 1024u)
#define INBOX_MAX_CHUNK 32768u
#define INBOX_MAX_NAME 120u
#define INBOX_ROOT "sd:/DSiLinkInbox"
#define INBOX_STAGE ".dsilink-incoming.part"
#define INBOX_PATH_CAP 384u

enum inbox_error {
    INBOX_OK = 0,
    INBOX_BAD_NAME,
    INBOX_BAD_SIZE,
    INBOX_COLLISION,
    INBOX_NO_SPACE,
    INBOX_IO,
    INBOX_BAD_DIGEST,
    INBOX_CANCELLED,
    INBOX_BUSY,
    INBOX_CLEANUP_FAILED,
    INBOX_COMMIT_UNCERTAIN
};

/* Zero-initialize before first use; do not copy/reinitialize while active.
 * The root is selected locally, never from an HTTP name or request. */
struct inbox {
    int fd, active, hashing, has_expected, cleanup_failed;
    uint32_t size, received;
    char root[INBOX_PATH_CAP], part[INBOX_PATH_CAP], final[INBOX_PATH_CAP];
    char name[INBOX_MAX_NAME+1];
    inbox_hash hash;
    uint8_t expected[32];
};

int inbox_safe_name(const char *name);
int inbox_preflight(const char *root,const char *name,uint32_t size,uint32_t total);
int inbox_start(struct inbox *s, const char *root, const char *name,
                uint32_t size, const uint8_t *expected_or_null);
int inbox_append(struct inbox *s, const uint8_t *data, size_t len);
/* Flush/close, hash readback, then publish new file. Poll nonzero means cancel.
 * May block on individual disk calls. Callbacks must not reenter inbox. */
int inbox_finish(struct inbox *s, int (*poll)(void *), void *ctx);
/* Deletes ONLY stage owned by this active operation, never the committed file.
 * cleanup_failed remains set if cleanup could not be proven. */
void inbox_abort(struct inbox *s);
#endif
