/* Research only: never compile this engine into the default ARM9 lab ROM. */
#if defined(HOST_TEST) || defined(DSILINK_STORAGE_BACKEND_RESEARCH)
#include "staged_storage.h"
#include <string.h>

static unsigned caps(unsigned c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

int ds_store_safe_name(const uint8_t *name, size_t n) {
    if (!name || !n || n > DS_STORE_MAX_NAME ||
        name[0] == '.' || name[0] == ' ' ||
        name[n-1] == '.' || name[n-1] == ' ') return 0;
    size_t stem = n;
    for (size_t i=0; i<n; ++i) {
        unsigned c = caps(name[i]);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == ' ' || c == '_' || c == '-')) return 0;
        if (c == '.' && stem == n) stem = i;
    }
    /* Windows/FAT reserved device basenames, including extensions and
     * spaces preceding a dot. Tildes are excluded to disallow FAT aliases. */
    while (stem && name[stem-1] == ' ') --stem;
    char prefix[5] = {0};
    if (stem <= 4) for (size_t i=0; i<stem; ++i) prefix[i] = (char)caps(name[i]);
    if ((!strcmp(prefix,"CON") || !strcmp(prefix,"PRN") ||
         !strcmp(prefix,"AUX") || !strcmp(prefix,"NUL")) ||
        (stem == 4 && (!memcmp(prefix,"COM",3) || !memcmp(prefix,"LPT",3)) &&
         prefix[3] >= '0' && prefix[3] <= '9')) return 0;
    return 1;
}

void ds_store_init(struct ds_store *s, const struct ds_store_ops *ops, void *root) {
    memset(s, 0, sizeof(*s));
    s->ops = ops;
    s->root = root;
}

static int initialized(const struct ds_store *s) {
    return s && s->ops && s->root && s->ops->authorize && s->ops->begin &&
           s->ops->write && s->ops->seal && s->ops->read &&
           s->ops->publish && s->ops->release;
}

static int hash_start(struct ds_store *s) {
#ifdef HOST_TEST
    s->hashing = 1;
    return SHA256_Init(&s->hash) == 1;
#else
    mbedtls_sha256_init(&s->hash);
    s->hashing = 1;
    return mbedtls_sha256_starts(&s->hash, 0) == 0;
#endif
}

static int hash_update(struct ds_store *s, const uint8_t *data, size_t n) {
#ifdef HOST_TEST
    return SHA256_Update(&s->hash, data, n) == 1;
#else
    return mbedtls_sha256_update(&s->hash, data, n) == 0;
#endif
}

static int hash_finish(struct ds_store *s, uint8_t digest[32]) {
#ifdef HOST_TEST
    return SHA256_Final(digest, &s->hash) == 1;
#else
    return mbedtls_sha256_finish(&s->hash, digest) == 0;
#endif
}

static enum ds_store_status end(struct ds_store *s, enum ds_store_status result,
                                int remove_stage) {
    enum ds_store_status cleanup = DS_STORE_OK;
    if (s->hashing) {
#ifndef HOST_TEST
        mbedtls_sha256_free(&s->hash);
#endif
        s->hashing = 0;
    }
    if (s->stage) cleanup = s->ops->release(s->stage, remove_stage);
    s->stage = NULL;
    s->state = DS_STORE_IDLE;
    s->length = s->received = s->verified = 0;
    memset(s->name, 0, sizeof(s->name));
    memset(s->expected, 0, sizeof(s->expected));
    if (result == DS_STORE_COMMIT_UNCERTAIN) return result;
    return cleanup != DS_STORE_OK ? DS_STORE_CLEANUP : result;
}

enum ds_store_status ds_store_begin(struct ds_store *s, const uint8_t *name,
                                    size_t name_len, uint64_t length,
                                    const uint8_t digest[32]) {
    if (!initialized(s) || s->state != DS_STORE_IDLE) return DS_STORE_STATE;
    if (!ds_store_safe_name(name, name_len)) return DS_STORE_NAME;
    if (length > DS_STORE_MAX_FILE || !digest) return DS_STORE_RANGE;
    memcpy(s->name, name, name_len);
    s->name[name_len] = '\0';
    enum ds_store_status e = s->ops->authorize(s->root, s->name);
    if (e != DS_STORE_OK) return end(s, e, 1);
    e = s->ops->begin(s->root, s->name, length, &s->stage);
    if (e != DS_STORE_OK || !s->stage)
        return end(s, e == DS_STORE_OK ? DS_STORE_IO : e, 1);
    s->length = length;
    s->received = s->verified = 0;
    memcpy(s->expected, digest, sizeof(s->expected));
    s->state = DS_STORE_RECEIVING;
    return DS_STORE_OK;
}

enum ds_store_status ds_store_append(struct ds_store *s, uint64_t offset,
                                     const uint8_t *data, size_t count) {
    if (!initialized(s) || s->state != DS_STORE_RECEIVING) return DS_STORE_STATE;
    enum ds_store_status e = s->ops->authorize(s->root, s->name);
    if (e != DS_STORE_OK) return end(s, e, 1);
    if (!data || !count || count > DS_STORE_MAX_CHUNK || offset != s->received ||
        count > s->length - s->received) return end(s, DS_STORE_RANGE, 1);
    e = s->ops->write(s->stage, data, count);
    if (e != DS_STORE_OK) return end(s, e, 1);
    s->received += count;
    return DS_STORE_OK;
}

enum ds_store_status ds_store_seal(struct ds_store *s) {
    if (!initialized(s) || s->state != DS_STORE_RECEIVING) return DS_STORE_STATE;
    enum ds_store_status e = s->ops->authorize(s->root, s->name);
    if (e != DS_STORE_OK) return end(s, e, 1);
    if (s->received != s->length) return end(s, DS_STORE_RANGE, 1);
    e = s->ops->seal(s->stage);
    if (e != DS_STORE_OK) return end(s, e, 1);
    if (!hash_start(s)) return end(s, DS_STORE_IO, 1);
    s->state = DS_STORE_VERIFYING;
    return DS_STORE_OK;
}

enum ds_store_status ds_store_verify_tick(struct ds_store *s, uint8_t *scratch,
                                          size_t capacity) {
    if (!initialized(s) || s->state != DS_STORE_VERIFYING) return DS_STORE_STATE;
    enum ds_store_status e = s->ops->authorize(s->root, s->name);
    if (e != DS_STORE_OK) return end(s, e, 1);
    if (!scratch || !capacity || capacity > DS_STORE_MAX_CHUNK)
        return end(s, DS_STORE_RANGE, 1);
    size_t got = 0;
    size_t n = capacity;
    uint64_t remaining = s->length - s->verified;
    /* A separate one-byte EOF probe detects trailing unexpected bytes. */
    if (!remaining) n = 1;
    else if (remaining < n) n = (size_t)remaining;
    e = s->ops->read(s->stage, scratch, n, &got);
    if (e != DS_STORE_OK) return end(s, e, 1);
    if (got > n) return end(s, DS_STORE_IO, 1);
    if (remaining) {
        if (!got) return end(s, DS_STORE_DIGEST, 1);
        if (!hash_update(s, scratch, got)) return end(s, DS_STORE_IO, 1);
        s->verified += got;
        return DS_STORE_MORE;
    }
    uint8_t digest[32];
    if (got) return end(s, DS_STORE_DIGEST, 1);
    if (!hash_finish(s, digest)) return end(s, DS_STORE_IO, 1);
    if (memcmp(digest, s->expected, sizeof(digest))) return end(s, DS_STORE_DIGEST, 1);
    s->state = DS_STORE_VERIFIED;
    return DS_STORE_OK;
}

enum ds_store_status ds_store_commit(struct ds_store *s) {
    if (!initialized(s) || s->state != DS_STORE_VERIFIED) return DS_STORE_STATE;
    enum ds_store_status e = s->ops->authorize(s->root, s->name);
    if (e != DS_STORE_OK) return end(s, e, 1);
    e = s->ops->publish(s->root, s->stage, s->name);
    return end(s, e, e != DS_STORE_COMMIT_UNCERTAIN);
}

enum ds_store_status ds_store_cancel(struct ds_store *s) {
    if (!initialized(s)) return DS_STORE_STATE;
    if (s->state == DS_STORE_IDLE) return DS_STORE_OK;
    return end(s, DS_STORE_OK, 1);
}
#endif
