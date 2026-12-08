#include "nmea_display.h"
#include "boat_demo.h"
#include <string.h>
Nmea2000 nmea_debug;
static NmeaValues shown;
static uint32_t shown_valid,last_draw;
static uint8_t shown_reference;
static bool first;
void nmea_display_init(void) {nmea_init(&nmea_debug); first=true;}
HAL_StatusTypeDef nmea_display_poll(void)
{
    uint32_t now=HAL_GetTick();
    nmea_expire(&nmea_debug,now);
    if(!first && (now-last_draw<500U || (shown_valid==nmea_debug.valid &&
       shown_reference==nmea_debug.cog_reference && !memcmp(&shown,&nmea_debug.values,sizeof(shown))))) return HAL_OK;
    const NmeaValues *n=&nmea_debug.values;
    BoatDemoData d={n->awa,n->aws,n->tws,n->sog,n->cog,n->xte,n->distance,n->waypoint};
    HAL_StatusTypeDef result=boat_demo_show_live(&d,nmea_debug.valid,nmea_debug.cog_reference);
    if(result==HAL_OK) {shown=*n;shown_valid=nmea_debug.valid;shown_reference=nmea_debug.cog_reference;last_draw=now;first=false;}
    return result;
}
