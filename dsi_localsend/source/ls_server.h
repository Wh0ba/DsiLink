#ifndef LS_SERVER_H
#define LS_SERVER_H
#include <stdint.h>
#include <stddef.h>
#include "ls_json.h"
#include "inbox.h"
#define LS_PORT 53317
#define LS_HEADER_MAX 8192
#define LS_TOKEN_LEN 32
struct ls_callbacks {
    uint32_t (*now_ms)(void *ctx);
    int (*poll)(void *ctx); /* nonzero: stop or cancel */
    int (*approve)(void *ctx,const struct ls_batch *offer,uint32_t peer); /* network-order IPv4 */
    void (*random_bytes)(void *ctx,uint8_t *out,size_t len); /* correlation only, not auth */
    void (*progress)(void *ctx,uint32_t received,uint32_t total);
    void (*notice)(void *ctx,const char *text);
    void (*peer_seen)(void *ctx,const struct ls_peer *peer,uint32_t ip);
    void (*begin_file)(void *ctx,const struct ls_offer *file,unsigned index,unsigned count);
};
struct ls_server {
    const char *root;
    const struct ls_callbacks *cb;
    void *ctx;
    char fingerprint[LS_TOKEN_LEN+1], session[LS_TOKEN_LEN+1];
    char tokens[LS_BATCH_MAX][LS_TOKEN_LEN+1];
    unsigned remaining;
    unsigned char complete[LS_BATCH_MAX];
    uint32_t peer, expiry;
    int active;
    char last_error[80];
    struct ls_batch batch;
    struct inbox inbox;
};
void ls_server_init(struct ls_server *s,const char *root,const struct ls_callbacks *cb,void *ctx);
void ls_server_expire(struct ls_server *s);
void ls_server_stop(struct ls_server *s);
/* One request per nonblocking connected socket. Remote must already have been
 * checked against the local subnet by the caller. No listener or read API here. */
int ls_server_handle(struct ls_server *s,int fd,uint32_t peer);
int ls_peer_json(const struct ls_server *s,char *out,size_t cap,int announce);
#endif
