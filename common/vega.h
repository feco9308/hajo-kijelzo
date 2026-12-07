#ifndef VEGA_H
#define VEGA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define VEGA_APP_BASE 0x08008000U
#define VEGA_APP_LIMIT 0x0801F000U
#define VEGA_META_BASE 0x0801F000U
#define VEGA_CONFIG_BASE 0x0801F800U
#define VEGA_APP_MAX (VEGA_APP_LIMIT-VEGA_APP_BASE)
#ifndef VEGA_VERSION
#define VEGA_VERSION 0x00010000U
#endif
#define VEGA_INFO_MAGIC 0x31494656U
#define VEGA_CONFIG_MAGIC 0x31474656U
#define VEGA_META_MAGIC 0x314D4656U
#define VEGA_RETAIN_MAGIC 0x31524656U
enum { V_DISCOVERY=1,V_STATUS,V_VERSION,V_CHALLENGE,V_ENTER,V_START,V_DATA,
       V_VERIFY,V_FINISH,V_REBOOT,V_ACK=112,V_NACK=113 };
enum { V_OK=0,V_BAD_PACKET=1,V_AUTH=2,V_STATE=3,V_RANGE=4,V_FLASH=5,
       V_INTEGRITY=6,V_SEQUENCE=7,V_TIMEOUT=8,V_NOT_PROVISIONED=9 };
typedef struct { uint32_t magic,id; uint8_t key[32]; uint32_t crc,reserved; } VegaConfig;
typedef struct { uint32_t address,size,crc,version; uint8_t tag[32]; } VegaManifest;
typedef struct { uint32_t magic,reserved; VegaManifest image; uint32_t crc,pad; } VegaMetadata;
typedef struct { uint32_t magic,enter,failures,pending,check; } VegaRetained;
_Static_assert(sizeof(VegaConfig)==48,"Config wire layout");
_Static_assert(sizeof(VegaManifest)==48,"Manifest wire layout");
_Static_assert(sizeof(VegaMetadata)==64,"Metadata wire layout");
extern volatile VegaRetained vega_retained;
extern volatile bool vega_flash_ecc_fault;
uint32_t vega_crc(const void *p,size_t n);
bool vega_equal(const void *a,const void *b,size_t n);
bool vega_manifest_valid(const VegaManifest *m);
bool vega_config_valid(const VegaConfig *c);
void vega_mac(const uint8_t key[32],const void *a,size_t an,const void *b,size_t bn,uint8_t out[32]);
bool vega_image_valid(const VegaManifest *m,const uint8_t key[32]);
void vega_retain_save(void);
void vega_retain_load(uint32_t reset_flags);
void vega_app_healthy(void);
bool vega_can_init(bool bootloader);
void vega_can_poll(void);
bool vega_can_stay(void);
void vega_can_set_app_valid(bool valid);
bool vega_boot_app_valid(void);
bool vega_flash_start(const VegaManifest *m);
bool vega_flash_data(uint32_t offset,const uint8_t data[4]);
bool vega_flash_verify(const VegaManifest *m);
bool vega_flash_finish(const VegaManifest *m);
#endif
