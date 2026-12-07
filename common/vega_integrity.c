#include "vega.h"
#include <string.h>
#include <tinycrypt/hmac.h>
volatile bool vega_flash_ecc_fault;

uint32_t vega_crc(const void *data,size_t n)
{
    const uint8_t *p=data;
    uint32_t crc=0xFFFFFFFFU;
    while(n--) { crc^=*p++; for(unsigned j=0;j<8;j++) crc=(crc>>1)^((0U-(crc&1U))&0xEDB88320U); }
    return ~crc;
}
bool vega_equal(const void *a,const void *b,size_t n)
{
    const uint8_t *x=a,*y=b; uint8_t diff=0;
    while(n--) diff|=*x++ ^ *y++;
    return diff==0;
}
bool vega_manifest_valid(const VegaManifest *m)
{
    return m->address==VEGA_APP_BASE && m->size>=8 && m->size<=VEGA_APP_MAX;
}
bool vega_config_valid(const VegaConfig *c)
{
    uint8_t all0=0,all1=0;
    for(unsigned i=0;i<32;i++) {all0|=c->key[i]; all1|=(uint8_t)~c->key[i];}
    return c->magic==VEGA_CONFIG_MAGIC && c->id>=1 && c->id<=63 && all0 && all1 &&
           c->crc==vega_crc(c,40);
}
void vega_mac(const uint8_t key[32],const void *a,size_t an,const void *b,size_t bn,uint8_t out[32])
{
    struct tc_hmac_state_struct h;
    tc_hmac_set_key(&h,key,32); tc_hmac_init(&h);
    if(an) tc_hmac_update(&h,a,an);
    if(bn) tc_hmac_update(&h,b,bn);
    tc_hmac_final(out,32,&h);
}
bool vega_image_valid(const VegaManifest *m,const uint8_t key[32])
{
    if(!vega_manifest_valid(m)) return false;
    const uint32_t *vectors=(const uint32_t *)(uintptr_t)m->address;
    if((vectors[0]&7U) || vectors[0]<0x20000008U || vectors[0]>0x20005700U ||
       !(vectors[1]&1U) || (vectors[1]&~1U)<m->address || (vectors[1]&~1U)>=m->address+m->size) return false;
    const void *image=(const void *)(uintptr_t)m->address;
    if(m->size<520U || vectors[128]!=VEGA_INFO_MAGIC || vectors[129]!=m->version) return false;
    if(vega_crc(image,m->size)!=m->crc) return false;
    uint8_t prefix[24],digest[32];
    memcpy(prefix,"VEGAIMG1",8); memcpy(prefix+8,m,16);
    vega_mac(key,prefix,sizeof(prefix),image,m->size,digest);
    return !vega_flash_ecc_fault && vega_equal(digest,m->tag,32);
}
