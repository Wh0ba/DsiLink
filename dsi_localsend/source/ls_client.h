#ifndef LS_CLIENT_H
#define LS_CLIENT_H
#include "ls_catalog.h"
struct ls_sender_callbacks {
    uint32_t (*now_ms)(void *);
    int (*poll)(void *);
    void (*status)(void *,const char *);
    void (*progress)(void *,const char *,unsigned,unsigned,uint32_t,uint32_t);
};
struct ls_send_result {
    unsigned accepted,sent,skipped;
    int http_status;
    char message[96];
};
/* All addresses are user-selected private LAN addresses (network order).
 * No redirects, TLS fallback, remote-supplied file paths or downloads. */
int ls_client_register(uint32_t ip,uint16_t port,const char *identity,
                       const struct ls_sender_callbacks *,void *,struct ls_peer *);
int ls_client_send(uint32_t ip,uint16_t port,const char *identity,
                   const struct ls_send_item *,unsigned,
                   const struct ls_sender_callbacks *,void *,struct ls_send_result *);
#endif
