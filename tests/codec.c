#include "common/protocol.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "codec check line %d\n", __LINE__); return 1; } } while (0)

static int bytes(const char *hex, uint8_t *dst, unsigned n) {
    for (unsigned i = 0; i < n; ++i) {
        unsigned x;
        if (sscanf(hex + 2*i, "%2x", &x) != 1) return 0;
        dst[i] = (uint8_t)x;
    }
    return 1;
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    FILE *f = fopen(argv[1], "r");
    char line[160], name[10], req[8], resp[8];
    unsigned a,c,n,rows = 0;
    CHECK(f && fgets(line, sizeof line, f));
    while (fgets(line, sizeof line, f)) {
        uint8_t expected[3], actual[3], reply[3];
        uint32_t count = 0;
        CHECK(sscanf(line,"%9[^,],%u,%u,%u,%7[^,],%7s",name,&a,&c,&n,req,resp)==6);
        unsigned op = strcmp(name,"READ")==0 ? OBC_READ : OBC_STATUS;
        unsigned len = op==OBC_READ ? 3u : 1u;
        CHECK(strlen(req)==2*len && strlen(resp)==6 && bytes(req,expected,len) && bytes(resp,reply,3));
        if (op==OBC_STATUS) actual[0]=(uint8_t)obc_header(op,a,c,0);
        else CHECK(obc_read_request(a,c,n,actual));
        CHECK(memcmp(expected,actual,len)==0 && obc_response(op,a,c,reply,&count)==1 && count==n);
        unsigned decoded_op, decoded_ch;
        CHECK(obc_decode_request(actual,len,a,4,&decoded_op,&decoded_ch,&count));
        CHECK(decoded_op==op && decoded_ch==c && count==(op==OBC_READ ? n : 0));
        CHECK(!obc_decode_request(actual,len,(a+1)%4,4,&decoded_op,&decoded_ch,&count));
        CHECK(obc_encode_response(op,a,c,1,n,actual) && !memcmp(reply,actual,3));
        ++rows;
    }
    fclose(f);
    CHECK(rows==10);
    uint32_t count;
    uint8_t reply[3] = {0,0,0};
    CHECK(obc_response(0,0,0,reply,&count)==0);
    reply[0]=3; reply[1]=1;
    CHECK(obc_response(0,0,0,reply,&count)<0);
    CHECK(obc_response(1,0,0,reply,&count)<0);
    CHECK(!obc_read_request(4,0,1,reply) && !obc_read_request(0,0,0,reply));
    CHECK(!obc_read_request(0,0,65537,reply));
    puts("C codec: 10 independent golden exchanges and invalid cases passed");
    return 0;
}
