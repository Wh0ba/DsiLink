#include "../dsi_localsend/source/ls_json.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define INFO "\"info\":{\"alias\":\"Phone\",\"version\":\"2.2\",\"protocol\":\"http\",\"port\":53317,\"fingerprint\":\"abc-123\",\"deviceModel\":null,\"download\":false},"
#define HEAD "{" INFO "\"files\":{\"abc\":{"
#define TAIL "}}}"
#define FIELDS "\"id\":\"abc\",\"fileName\":\"Probe 01.bin\",\"fileType\":\"application/octet-stream\",\"size\":24576"
#define SHA "\"sha256\":\"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\""
#define VALID HEAD FIELDS "," SHA TAIL

static void rejects(const char *s) {
    struct ls_offer out, empty={0};
    memset(&out,0xAA,sizeof(out));
    assert(ls_parse_prepare(s,strlen(s),&out)!=0);
    assert(!memcmp(&out,&empty,sizeof(out)));
}
static void good(const char *s, int sha, uint32_t size) {
    struct ls_offer out;
    assert(ls_parse_prepare(s,strlen(s),&out)==0);
    assert(out.has_sha==sha && out.size==size);
    assert(!strcmp(out.alias,"Phone"));
    assert(!strcmp(out.file_id,"abc"));
    assert(!strcmp(out.name,"Probe 01.bin"));
    if(sha) for(unsigned i=0;i<32;++i) assert(out.sha[i]==i);
}
#define NAME(n) HEAD "\"id\":\"abc\",\"fileName\":\"" n "\",\"fileType\":\"application/octet-stream\",\"size\":0" TAIL
#define SIZE(n) HEAD "\"id\":\"abc\",\"fileName\":\"Probe 01.bin\",\"fileType\":\"application/octet-stream\",\"size\":" n TAIL

int main(void) {
    good(VALID,1,24576);
    good(HEAD FIELDS TAIL,0,24576);
    good(HEAD FIELDS ",\"sha256\":null" TAIL,0,24576);
    good(SIZE("0"),0,0);
    good(SIZE("33554432"),0,33554432);
    rejects(VALID "null"); rejects(VALID ","); rejects("{}");
    rejects(HEAD FIELDS ",\"size\":0" TAIL);
    rejects(HEAD FIELDS ",\"s\\u0069ze\":0" TAIL);
    rejects(HEAD FIELDS ",\"sha256\":\"abc\"" TAIL);
    rejects(HEAD FIELDS ",\"sha256\":17" TAIL);
    rejects(HEAD FIELDS ",\"sha256\":null,\"sha256\":null" TAIL);
    rejects(HEAD FIELDS "},\"def\":{" FIELDS TAIL);
    rejects(HEAD "\"id\":\"ABC\",\"fileName\":\"test.bin\",\"size\":3,\"fileType\":\"text/plain\"" TAIL);
    rejects(HEAD "\"id\":\"abc\",\"fileName\":\"test.bin\",\"size\":1" TAIL);
    rejects(HEAD "\"id\":\"abc\",\"fileName\":\"test.bin\",\"size\":0,\"fileType\":\"bad\"" TAIL);
    rejects(SIZE("-1")); rejects(SIZE("33554433")); rejects(SIZE("4294967296"));
    rejects(SIZE("1e0")); rejects(SIZE("1.0")); rejects(SIZE("01")); rejects(SIZE("1e"));
    rejects(NAME("../rx.bin")); rejects(NAME("..\\/rx.bin")); rejects(NAME("a\\u002fb.bin"));
    rejects(NAME("a\\u0000b.bin")); rejects(NAME("a%2fb.bin")); rejects(NAME("a\\\\b.bin"));
    rejects(NAME("CON.txt")); rejects(NAME("nUl .bin")); rejects(NAME("AUX")); rejects(NAME("lPt9.bin"));
    rejects(NAME(".hidden")); rejects(NAME("trailing.")); rejects(NAME("leading ")); rejects(NAME(" name.bin"));
    rejects(NAME("short~1.bin")); rejects(NAME("a\\u00e9.txt"));
    rejects(NAME("abc\x80.bin")); rejects(NAME("abc\\ud800.bin"));
    rejects(HEAD FIELDS ",\"x\":[[[[[[[[[[0]]]]]]]]]]" TAIL);
    struct ls_offer out;
    char over[LS_JSON_MAX+1]; memset(over,' ',sizeof(over));
    assert(ls_parse_prepare(over,sizeof(over),&out)!=0);
    for(size_t i=0;i<strlen(VALID);++i) assert(ls_parse_prepare(VALID,i,&out)!=0);

    const char *announce="{\"alias\":\"\\u0627\\u0644\\u0647\\u0627\\u062a\\u0641\",\"version\":\"2.0\",\"protocol\":\"http\",\"port\":53317,\"fingerprint\":\"abc-123\",\"announce\":true}";
    const char *reg="{\"alias\":\"PC\",\"version\":\"2.2\",\"protocol\":\"http\",\"port\":53317,\"fingerprint\":\"abc-123\"}";
    const char *spaced="{\"alias\":\"PC\",\"version\":\"2.2\",\"protocol\":\"http\",\"port\":53317,\"fingerprint\":\"random string\"}";
    const char *tls="{\"alias\":\"PC\",\"version\":\"2.2\",\"protocol\":\"https\",\"port\":53317,\"fingerprint\":\"abc-123\"}";
    const char *v3="{\"alias\":\"PC\",\"version\":\"3.0\",\"protocol\":\"http\",\"port\":53317,\"fingerprint\":\"abc-123\"}";
    const char *loophole="{\"alias\":\"PC\",\"version\":\"2.2\",\"protocol\":\"http\",\"port\":0,\"fingerprint\":\"abc-123\"}";
    char fp[129]; int a;
    assert(ls_parse_announce(announce,strlen(announce),&a,fp,sizeof(fp))==0 && a && !strcmp(fp,"abc-123"));
    assert(ls_parse_announce(reg,strlen(reg),&a,fp,sizeof(fp))==0 && !a && !strcmp(fp,"abc-123"));
    assert(ls_parse_announce(spaced,strlen(spaced),&a,fp,sizeof(fp))==0 && !strcmp(fp,"random string"));
    assert(ls_parse_announce(tls,strlen(tls),&a,fp,sizeof(fp))!=0 && !a && !*fp);
    assert(ls_parse_announce(v3,strlen(v3),&a,fp,sizeof(fp))!=0);
    assert(ls_parse_announce(loophole,strlen(loophole),&a,fp,sizeof(fp))!=0);
    assert(ls_parse_announce(reg,strlen(reg),&a,fp,4)!=0);

    /* Deterministic mutation smoke: bounded arbitrary bytes never overread,
     * hang, or leave partially-authorized out state. */
    uint32_t rng=0x31415926;
    char buf[sizeof(VALID)];
    for(unsigned j=0;j<20000;++j) {
        memcpy(buf,VALID,sizeof(buf));
        rng=rng*1664525u+1013904223u;
        size_t k=rng%(sizeof(buf)-1);
        rng=rng*1664525u+1013904223u;
        buf[k]=(char)(rng>>24);
        int result=ls_parse_prepare(buf,sizeof(buf)-1,&out);
        if(result) assert(!out.name[0] && !out.file_id[0]);
        assert(result==0 || result==-1);
    }
    puts("LocalSend strict JSON: valid/invalid, bounded schema, 20,000 mutations passed");
    return 0;
}
