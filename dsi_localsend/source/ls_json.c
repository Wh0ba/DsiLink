/* Small bounded JSON validator and schema extractor for the LocalSend HTTP
 * lab. No heap, no network, no filesystem. All input remains untrusted. */
#include "ls_json.h"
#include <string.h>
#include <strings.h>

#define TOKENS 768
#define MAX_DEPTH 8
#define KEY_CAP 97

enum kind { OBJ, ARR, STR, NUM, TRUE, FALSE, NIL };
struct tok { uint16_t start, end, next; uint8_t kind; };
struct parser {
    const unsigned char *s;
    size_t n, pos;
    unsigned count;
    struct tok tokens[TOKENS];
};

static int ws(unsigned c) { return c==' ' || c=='\n' || c=='\r' || c=='\t'; }
static void skip_ws(struct parser *p) {
    while (p->pos < p->n && ws(p->s[p->pos])) ++p->pos;
}
static int eat(struct parser *p, unsigned c) {
    if (p->pos >= p->n || p->s[p->pos]!=c) return -1;
    ++p->pos; return 0;
}
static int hex(unsigned c) {
    if(c>='0' && c<='9') return (int)(c-'0');
    if(c>='a' && c<='f') return (int)(c-'a'+10);
    if(c>='A' && c<='F') return (int)(c-'A'+10);
    return -1;
}
static int u4(struct parser *p, uint32_t *u) {
    *u=0;
    for (unsigned i=0; i<4; ++i) {
        if (p->pos>=p->n) return -1;
        int h=hex(p->s[p->pos++]);
        if (h<0) return -1;
        *u=(*u<<4)|(unsigned)h;
    }
    return 0;
}
static int decode_utf8(struct parser *p, unsigned lead, uint32_t *u) {
    unsigned n; uint32_t min;
    if (lead<0x80) { *u=lead; return 0; }
    if (lead>=0xc2 && lead<=0xdf) { n=1; *u=lead&31u; min=0x80; }
    else if (lead>=0xe0 && lead<=0xef) { n=2; *u=lead&15u; min=0x800; }
    else if (lead>=0xf0 && lead<=0xf4) { n=3; *u=lead&7u; min=0x10000; }
    else return -1;
    for(unsigned i=0;i<n;++i) {
        if (p->pos>=p->n) return -1;
        unsigned c=p->s[p->pos++];
        if ((c&0xc0)!=0x80) return -1;
        *u=(*u<<6)|(c&63u);
    }
    if (*u<min || *u>0x10ffff || (*u>=0xd800 && *u<=0xdfff)) return -1;
    return 0;
}
static int visible(uint32_t u) {
    return !(u<0x20 || (u>=0x7f && u<=0x9f) ||
        (u>=0x200b && u<=0x200f) || (u>=0x2028 && u<=0x202e) ||
        (u>=0x2066 && u<=0x2069) || u==0xfeff);
}
static int append_utf8(char *out, size_t cap, size_t *n, uint32_t u) {
    unsigned char b[4]; unsigned k;
    if (u<0x80) { b[0]=(unsigned char)u; k=1; }
    else if(u<0x800) { b[0]=(unsigned char)(0xc0|(u>>6)); b[1]=(unsigned char)(0x80|(u&63)); k=2; }
    else if(u<0x10000) { b[0]=(unsigned char)(0xe0|(u>>12)); b[1]=(unsigned char)(0x80|((u>>6)&63)); b[2]=(unsigned char)(0x80|(u&63)); k=3; }
    else { b[0]=(unsigned char)(0xf0|(u>>18)); b[1]=(unsigned char)(0x80|((u>>12)&63)); b[2]=(unsigned char)(0x80|((u>>6)&63)); b[3]=(unsigned char)(0x80|(u&63)); k=4; }
    if (*n>=cap || k>=cap-*n) return -1;
    memcpy(out+*n,b,k); *n+=k; return 0;
}
/* With no output, validate all JSON strings, including escaped controls.
 * Schema extraction additionally rejects controls and invisible direction marks. */
static int string(struct parser *p, char *out, size_t cap) {
    size_t n=0;
    if (eat(p,'"')) return -1;
    while (p->pos<p->n) {
        unsigned c=p->s[p->pos++];
        uint32_t u;
        if (c=='"') {
            if (out) { if(n>=cap) return -1; out[n]=0; }
            return 0;
        }
        if(c=='\\') {
            if(p->pos>=p->n) return -1;
            c=p->s[p->pos++];
            switch(c) {
            case '"': case '\\': case '/': u=c; break;
            case 'b': u=8; break;
            case 'f': u=12; break;
            case 'n': u=10; break;
            case 'r': u=13; break;
            case 't': u=9; break;
            case 'u':
                if (u4(p,&u)) return -1;
                if (u>=0xd800 && u<=0xdbff) {
                    uint32_t lo;
                    if (eat(p,'\\') || eat(p,'u') || u4(p,&lo) || lo<0xdc00 || lo>0xdfff) return -1;
                    u=0x10000+((u-0xd800)<<10)+(lo-0xdc00);
                } else if(u>=0xdc00 && u<=0xdfff) return -1;
                break;
            default: return -1;
            }
        } else {
            if (c<0x20 || decode_utf8(p,c,&u)) return -1;
        }
        if (out && (!visible(u) || append_utf8(out,cap,&n,u))) return -1;
    }
    return -1;
}
static int digit(unsigned c) { return c>='0' && c<='9'; }
static unsigned peek(const struct parser *p) { return p->pos<p->n?p->s[p->pos]:0; }
static int number(struct parser *p) {
    if (peek(p)=='-') ++p->pos;
    if (peek(p)=='0') ++p->pos;
    else {
        if (peek(p)<'1' || peek(p)>'9') return -1;
        do { ++p->pos; } while (digit(peek(p)));
    }
    if (peek(p)=='.') {
        ++p->pos;
        if (!digit(peek(p))) return -1;
        do { ++p->pos; } while (digit(peek(p)));
    }
    if (peek(p)=='E' || peek(p)=='e') {
        ++p->pos;
        if (peek(p)=='+' || peek(p)=='-') ++p->pos;
        if (!digit(peek(p))) return -1;
        do { ++p->pos; } while (digit(peek(p)));
    }
    return 0;
}
static int literal(struct parser *p, const char *s) {
    size_t len=strlen(s);
    if (len>p->n-p->pos || memcmp(p->s+p->pos,s,len)) return -1;
    p->pos+=len; return 0;
}
static int value(struct parser *p, unsigned depth) {
    skip_ws(p);
    if (depth>MAX_DEPTH || p->count==TOKENS || p->pos>=p->n) return -1;
    unsigned i=p->count++;
    struct tok *t=&p->tokens[i];
    t->start=(uint16_t)p->pos;
    unsigned c=peek(p);
    if (c=='{' || c=='[') {
        const int object=c=='{';
        unsigned end=object?'}':']';
        t->kind=object?OBJ:ARR;
        ++p->pos; skip_ws(p);
        if (peek(p)!=end) {
            for (;;) {
                if (object) {
                    if (peek(p)!='"' || value(p,depth+1)<0) return -1;
                    skip_ws(p);
                    if (eat(p,':')) return -1;
                }
                if (value(p,depth+1)<0) return -1;
                skip_ws(p);
                if (peek(p)==end) break;
                if (eat(p,',')) return -1;
                skip_ws(p);
            }
        }
        if (eat(p,end)) return -1;
    } else if(c=='"') {
        t->kind=STR; if(string(p,NULL,0)) return -1;
    } else if(c=='t') {
        t->kind=TRUE; if(literal(p,"true")) return -1;
    } else if(c=='f') {
        t->kind=FALSE; if(literal(p,"false")) return -1;
    } else if(c=='n') {
        t->kind=NIL; if(literal(p,"null")) return -1;
    } else {
        t->kind=NUM; if(number(p)) return -1;
    }
    t->end=(uint16_t)p->pos;
    t->next=(uint16_t)p->count;
    return (int)i;
}
static int getstr(struct parser *p, unsigned i, char *out, size_t cap) {
    if (i>=p->count || p->tokens[i].kind!=STR || !out || !cap) return -1;
    p->pos=p->tokens[i].start;
    return string(p,out,cap) || p->pos!=p->tokens[i].end ? -1:0;
}
/* Ensure no duplicate keys, including escape-equivalent spellings. A bounded
 * token budget limits the quadratic walk; object key lengths are also bounded. */
static int keys(struct parser *p) {
    char a[KEY_CAP],b[KEY_CAP];
    for(unsigned i=0;i<p->count;++i) {
        if(p->tokens[i].kind!=OBJ) continue;
        unsigned end=p->tokens[i].next;
        for(unsigned k=i+1;k<end;k=p->tokens[k+1].next) {
            if (getstr(p,k,a,sizeof(a))) return -1;
            for(unsigned j=p->tokens[k+1].next;j<end;j=p->tokens[j+1].next) {
                if(getstr(p,j,b,sizeof(b)) || !strcmp(a,b)) return -1;
            }
        }
    }
    return 0;
}
static int parse(struct parser *p, const char *s, size_t n) {
    if (!s || !n || n>LS_JSON_MAX) return -1;
    p->s=(const unsigned char *)s; p->n=n; p->pos=0; p->count=0;
    if(value(p,0)!=0 || p->tokens[0].kind!=OBJ) return -1;
    skip_ws(p);
    if(p->pos!=n) return -1;
    return keys(p);
}
static int member(struct parser *p, unsigned object, const char *name) {
    if(object>=p->count || p->tokens[object].kind!=OBJ) return -1;
    char key[KEY_CAP];
    for(unsigned k=object+1;k<p->tokens[object].next;k=p->tokens[k+1].next)
        if(!getstr(p,k,key,sizeof(key)) && !strcmp(key,name)) return (int)(k+1);
    return -1;
}
static int text(struct parser *p, unsigned obj, const char *key, char *out, size_t cap) {
    int i=member(p,obj,key);
    return i<0 || getstr(p,(unsigned)i,out,cap) || !out[0] ? -1:0;
}
static int u32(struct parser *p, unsigned obj, const char *key, uint32_t limit, uint32_t *out) {
    int i=member(p,obj,key);
    if(i<0 || p->tokens[i].kind!=NUM) return -1;
    uint32_t n=0;
    for(size_t k=p->tokens[i].start;k<p->tokens[i].end;++k) {
        unsigned c=p->s[k];
        if(!digit(c) || c-'0'>limit || n>(limit-(c-'0'))/10) return -1;
        n=n*10+(c-'0');
    }
    *out=n; return 0;
}
static int alnum_ascii(unsigned c) {
    return digit(c) || (c>='A' && c<='Z') || (c>='a' && c<='z');
}
static int id_safe(const char *s) {
    if(!*s) return 0;
    for(;*s;++s) {
        unsigned c=(unsigned char)*s;
        if(!alnum_ascii(c) && c!='_' && c!='.' && c!='-') return 0;
    }
    return 1;
}
static unsigned upper(unsigned c) { return c>='a' && c<='z'? c-'a'+'A':c; }
static int fat_safe(const char *s) {
    size_t n=strlen(s), stem=n;
    if(!n || s[0]=='.' || s[0]==' ' || s[n-1]=='.' || s[n-1]==' ') return 0;
    for(size_t i=0;i<n;++i) {
        unsigned c=(unsigned char)s[i];
        if(!alnum_ascii(c) && c!='_' && c!='.' && c!='-' && c!=' ') return 0;
        if(c=='.' && stem==n) stem=i;
    }
    while(stem && s[stem-1]==' ') --stem;
    if(stem<=4) {
        char a[5]={0};
        for(size_t i=0;i<stem;++i) a[i]=(char)upper((unsigned char)s[i]);
        if(!strcmp(a,"CON") || !strcmp(a,"NUL") || !strcmp(a,"PRN") || !strcmp(a,"AUX")) return 0;
        if(stem==4 && (!memcmp(a,"COM",3) || !memcmp(a,"LPT",3)) && digit((unsigned char)a[3])) return 0;
    }
    return 1;
}
static int mime_safe(const char *s) {
    unsigned slash=0;
    if(!*s || s[0]=='/') return 0;
    for(;*s;++s) {
        unsigned c=(unsigned char)*s;
        if(c=='/') { if(++slash>1 || !s[1]) return 0; }
        else if(!alnum_ascii(c) && c!='+' && c!='-' && c!='.' && c!='_' && c!='!') return 0;
    }
    return slash==1;
}
static int version_safe(const char *s) {
    if(s[0]!='2' || s[1]!='.' || !digit((unsigned char)s[2])) return 0;
    for(s+=2;*s;++s) if(!digit((unsigned char)*s)) return 0;
    return 1;
}
static int optional_string(struct parser *p,unsigned obj,const char *key,size_t cap) {
    char buf[129];
    int i=member(p,obj,key);
    if(i<0 || p->tokens[i].kind==NIL) return 0;
    if(cap>sizeof(buf)) return -1;
    return getstr(p,(unsigned)i,buf,cap);
}
static int bool_optional(struct parser *p,unsigned obj,const char *key,int *out) {
    int i=member(p,obj,key);
    if(i<0) {*out=0;return 0;}
    if(p->tokens[i].kind!=TRUE && p->tokens[i].kind!=FALSE) return -1;
    *out=p->tokens[i].kind==TRUE;
    return 0;
}
static int info(struct parser *p,unsigned obj,char *alias,size_t aliascap,char *fp,size_t fpcap,uint16_t *port_out) {
    char version[16], protocol[16];
    uint32_t port; int download;
    if(text(p,obj,"alias",alias,aliascap) || text(p,obj,"version",version,sizeof(version)) ||
       !version_safe(version) || text(p,obj,"protocol",protocol,sizeof(protocol)) || strcmp(protocol,"http") ||
       text(p,obj,"fingerprint",fp,fpcap) ||
       u32(p,obj,"port",65535,&port) || !port ||
       optional_string(p,obj,"deviceModel",129) || optional_string(p,obj,"deviceType",33) ||
       bool_optional(p,obj,"download",&download)) return -1;
    if(port_out) *port_out=(uint16_t)port;
    return 0;
}
static int file_info(struct parser *p,unsigned key,unsigned file,struct ls_offer *offer) {
    char mapid[97],mime[129],digest[65];
    if(p->tokens[file].kind!=OBJ ||
       getstr(p,key,mapid,sizeof(mapid)) || !id_safe(mapid) ||
       text(p,file,"id",offer->file_id,sizeof(offer->file_id)) ||
       strcmp(mapid,offer->file_id) ||
       text(p,file,"fileName",offer->name,sizeof(offer->name)) || !fat_safe(offer->name) ||
       text(p,file,"fileType",mime,sizeof(mime)) || !mime_safe(mime) ||
       u32(p,file,"size",LS_MAX_FILE,&offer->size)) return -1;
    int sha=member(p,file,"sha256");
    if(sha>=0 && p->tokens[sha].kind!=NIL) {
        if(getstr(p,(unsigned)sha,digest,sizeof(digest)) || strlen(digest)!=64) return -1;
        for(unsigned k=0;k<32;++k) {
            int a=hex((unsigned char)digest[k*2]), b=hex((unsigned char)digest[k*2+1]);
            if(a<0 || b<0) return -1;
            offer->sha[k]=(uint8_t)((a<<4)|b);
        }
        offer->has_sha=1;
    }
    return 0;
}
int ls_parse_batch(const char *json,size_t n,struct ls_batch *out) {
    /* Single-threaded caller. Static scratch prevents ARM stack pressure. */
    static struct parser p;
    static struct ls_batch batch;
    char fp[129];
    if(!out) return -1;
    memset(out,0,sizeof(*out)); memset(&batch,0,sizeof(batch));
    if(parse(&p,json,n)) return -1;
    int i=member(&p,0,"info"),f=member(&p,0,"files");
    if(i<0||f<0||p.tokens[i].kind!=OBJ||p.tokens[f].kind!=OBJ||
       info(&p,(unsigned)i,batch.alias,sizeof(batch.alias),fp,sizeof(fp),NULL)) return -1;
    for(unsigned k=(unsigned)f+1;k<p.tokens[f].next;k=p.tokens[k+1].next) {
        if(batch.count==LS_BATCH_MAX) return -1;
        struct ls_offer *o=&batch.files[batch.count];
        if(file_info(&p,k,k+1,o)||o->size>LS_BATCH_BYTES-batch.total) return -1;
        for(unsigned j=0;j<batch.count;j++)
            if(!strcasecmp(o->name,batch.files[j].name)) return -1;
        memcpy(o->alias,batch.alias,strlen(batch.alias)+1);
        batch.total+=o->size;batch.count++;
    }
    if(!batch.count)return -1;
    *out=batch;return 0;
}
int ls_parse_prepare(const char *json,size_t n,struct ls_offer *out) {
    static struct ls_batch b;
    if(!out)return -1;
    memset(out,0,sizeof(*out));
    if(ls_parse_batch(json,n,&b)||b.count!=1)return -1;
    *out=b.files[0];return 0;
}
int ls_parse_peer(const char *json,size_t n,struct ls_peer *out) {
    static struct parser p;
    struct ls_peer peer={0};
    if(!out)return -1;
    memset(out,0,sizeof(*out));
    if(parse(&p,json,n) || info(&p,0,peer.alias,sizeof(peer.alias),peer.fingerprint,sizeof(peer.fingerprint),&peer.port) ||
       bool_optional(&p,0,"announce",&peer.announce))return -1;
    *out=peer;return 0;
}
int ls_parse_announce(const char *json,size_t n,int *announce,char *fingerprint,size_t cap) {
    struct ls_peer peer;
    if(!announce||!fingerprint||!cap)return -1;
    *announce=0;fingerprint[0]=0;
    if(ls_parse_peer(json,n,&peer)||strlen(peer.fingerprint)>=cap)return -1;
    memcpy(fingerprint,peer.fingerprint,strlen(peer.fingerprint)+1);*announce=peer.announce;return 0;
}
int ls_parse_acceptance(const char *json,size_t n,const char ids[][97],unsigned count,struct ls_acceptance *out) {
    static struct parser p;
    struct ls_acceptance a={0};
    if(!out)return -1;
    memset(out,0,sizeof(*out));
    if(!ids||!count||count>LS_BATCH_MAX||parse(&p,json,n)||
       text(&p,0,"sessionId",a.session,sizeof(a.session))||!id_safe(a.session))return -1;
    int f=member(&p,0,"files");
    if(f<0||p.tokens[f].kind!=OBJ)return -1;
    for(unsigned k=(unsigned)f+1;k<p.tokens[f].next;k=p.tokens[k+1].next){
        char id[97];unsigned j;
        if(getstr(&p,k,id,sizeof(id)))return -1;
        for(j=0;j<count;j++)if(!strcmp(id,ids[j]))break;
        if(j==count||getstr(&p,k+1,a.tokens[j],sizeof(a.tokens[j]))||!id_safe(a.tokens[j]))return -1;
        a.count++;
    }
    if(!a.count)return -1;
    *out=a;return 0;
}

int ls_parse_peer_response(const char *json,size_t n,uint16_t port,struct ls_peer *out){
    static struct parser p;
    struct ls_peer peer={0};char version[16],protocol[16];uint32_t returned;
    if(!out||!port)return -1;
    memset(out,0,sizeof(*out));
    if(parse(&p,json,n)||text(&p,0,"alias",peer.alias,sizeof peer.alias)||
       text(&p,0,"version",version,sizeof version)||!version_safe(version)||
       text(&p,0,"fingerprint",peer.fingerprint,sizeof peer.fingerprint))return -1;
    if(member(&p,0,"protocol")>=0&&(text(&p,0,"protocol",protocol,sizeof protocol)||strcmp(protocol,"http")))return -1;
    if(member(&p,0,"port")>=0&&(u32(&p,0,"port",65535,&returned)||!returned))return -1;
    peer.port=port;
    *out=peer;return 0;
}
