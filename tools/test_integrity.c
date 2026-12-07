/* Host-native algorithm checks only. Not a CAN/MCU simulator. */
#include "vega.h"
#include <stdio.h>
#include <string.h>
#include <tinycrypt/sha256.h>
static int failed;
#define CHECK(expr) do {if(!(expr)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr);failed++;}} while(0)
int main(void)
{
    /* SHA256("abc"), FIPS 180-4; HMAC test case 1, RFC 4231.
     * Zero padding its 20-byte key to 32 bytes leaves HMAC unchanged. */
    const uint8_t expected_sha[32]={0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
    const uint8_t expected_hmac[32]={0xb0,0x34,0x4c,0x61,0xd8,0xdb,0x38,0x53,0x5c,0xa8,0xaf,0xce,0xaf,0x0b,0xf1,0x2b,
        0x88,0x1d,0xc2,0x00,0xc9,0x83,0x3d,0xa7,0x26,0xe9,0x37,0x6c,0x2e,0x32,0xcf,0xf7};
    uint8_t key[32]={0},digest[32]; memset(key,0x0b,20);
    struct tc_sha256_state_struct s;
    CHECK(tc_sha256_init(&s)); CHECK(tc_sha256_update(&s,(const uint8_t *)"abc",3)); CHECK(tc_sha256_final(digest,&s));
    CHECK(vega_equal(digest,expected_sha,32));
    vega_mac(key,"Hi ",3,"There",5,digest); CHECK(vega_equal(digest,expected_hmac,32));
    CHECK(vega_crc("123456789",9)==0xCBF43926U); CHECK(vega_crc("",0)==0);
    VegaManifest m={.address=VEGA_APP_BASE,.size=VEGA_APP_MAX}; CHECK(vega_manifest_valid(&m));
    m.size++; CHECK(!vega_manifest_valid(&m)); m.size=0; CHECK(!vega_manifest_valid(&m));
    m.size=1024; m.address=0x08000000; CHECK(!vega_manifest_valid(&m));
    m.address=VEGA_META_BASE; CHECK(!vega_manifest_valid(&m));
    VegaConfig c={.magic=VEGA_CONFIG_MAGIC,.id=1}; memset(c.key,0x12,32); c.crc=vega_crc(&c,40);
    CHECK(vega_config_valid(&c)); c.id=64; c.crc=vega_crc(&c,40); CHECK(!vega_config_valid(&c));
    c.id=1; c.crc=vega_crc(&c,40); c.key[0]^=1; CHECK(!vega_config_valid(&c));
    puts(failed?"INTEGRITY CHECKS FAILED":"SHA256/HMAC/CRC/bounds/config checks PASS"); return failed?1:0;
}
