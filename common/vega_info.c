#include "vega.h"
const uint32_t vega_firmware_info[2] __attribute__((section(".vega_info"),used))={VEGA_INFO_MAGIC,VEGA_VERSION};
