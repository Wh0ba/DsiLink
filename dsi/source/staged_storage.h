#ifndef DSILINK_STAGED_STORAGE_H
#define DSILINK_STAGED_STORAGE_H

/* M2 prototype: storage logic only, not a network entry point. A backend must
 * enforce the locally selected root and provide checked durable operations.
 * No DSi/FAT backend or production activation exists yet. */
#include <stddef.h>
#include <stdint.h>
#ifdef HOST_TEST
#include <openssl/sha.h>
typedef SHA256_CTX ds_store_hash;
#else
#include <mbedtls/sha256.h>
typedef mbedtls_sha256_context ds_store_hash;
#endif

#define DS_STORE_MAX_NAME 120u
#define DS_STORE_MAX_CHUNK 32768u
#define DS_STORE_MAX_FILE UINT64_C(4294967295)

enum ds_store_status {
    DS_STORE_OK = 0,
    DS_STORE_MORE,
    DS_STORE_STATE,
    DS_STORE_NAME,
    DS_STORE_RANGE,
    DS_STORE_DENIED,
    DS_STORE_COLLISION,
    DS_STORE_SPACE,
    DS_STORE_IO,
    DS_STORE_DIGEST,
    DS_STORE_CLEANUP,
    DS_STORE_COMMIT_UNCERTAIN
};
enum ds_store_state {
    DS_STORE_IDLE = 0,
    DS_STORE_RECEIVING,
    DS_STORE_VERIFYING,
    DS_STORE_VERIFIED
};

/* One local session, exclusive use of the backend/root. No attacker-controlled
 * root paths. begin must leave no handle on failure. read returns actual bytes
 * from the sealed stage (0 only at EOF). publish must reject all collisions,
 * never overwrite, and report uncertainty if durability cannot be proven.
 * release ALWAYS frees the stage handle; remove_stage is 0 after uncertain
 * publication to retain the recovery artifact. It may never remove a target. */
struct ds_store_ops {
    enum ds_store_status (*authorize)(void *root, const char *name);
    enum ds_store_status (*begin)(void *root, const char *name,
                                  uint64_t length, void **stage);
    enum ds_store_status (*write)(void *stage, const uint8_t *data, size_t count);
    enum ds_store_status (*seal)(void *stage);
    enum ds_store_status (*read)(void *stage, uint8_t *data,
                                 size_t capacity, size_t *count);
    enum ds_store_status (*publish)(void *root, void *stage, const char *name);
    enum ds_store_status (*release)(void *stage, int remove_stage);
};

struct ds_store {
    const struct ds_store_ops *ops;
    void *root;
    void *stage;
    char name[DS_STORE_MAX_NAME + 1];
    uint8_t expected[32];
    uint64_t length, received, verified;
    ds_store_hash hash;
    enum ds_store_state state;
    int hashing;
};

int ds_store_safe_name(const uint8_t *name, size_t n);
/* Call once before use; root/backend are locally configured by the caller.
 * Never reinitialize or copy an active instance; cancel it first. */
void ds_store_init(struct ds_store *s, const struct ds_store_ops *ops, void *root);
enum ds_store_status ds_store_begin(struct ds_store *s, const uint8_t *name,
                                    size_t name_len, uint64_t length,
                                    const uint8_t digest[32]);
enum ds_store_status ds_store_append(struct ds_store *s, uint64_t offset,
                                     const uint8_t *data, size_t count);
enum ds_store_status ds_store_seal(struct ds_store *s);
/* Read at most capacity bytes (1..32 KiB) per call from durable stage, then
 * check EOF and digest. DS_STORE_MORE means schedule another bounded tick. */
enum ds_store_status ds_store_verify_tick(struct ds_store *s, uint8_t *scratch,
                                          size_t capacity);
enum ds_store_status ds_store_commit(struct ds_store *s);
enum ds_store_status ds_store_cancel(struct ds_store *s);
#endif
