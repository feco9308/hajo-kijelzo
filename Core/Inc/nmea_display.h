#pragma once
#include "nmea2000.h"
#include "stm32g4xx_hal.h"
extern Nmea2000 nmea_debug;
void nmea_display_init(void);
HAL_StatusTypeDef nmea_display_poll(void);
