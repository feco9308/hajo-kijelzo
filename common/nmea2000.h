#ifndef NMEA2000_H
#define NMEA2000_H
#include <stdbool.h>
#include <stdint.h>
enum {N_AWA,N_AWS,N_TWS,N_SOG,N_COG,N_XTE,N_DISTANCE,N_WAYPOINT,N_FIELDS};
#define NMEA_STALE_MS 5000U
typedef struct {
    int32_t awa;
    uint32_t aws,tws,sog,cog;
    int32_t xte;
    uint32_t distance,waypoint;
} NmeaValues;
typedef struct {
    uint8_t active,source,sequence,next;
    uint32_t tick;
    uint8_t bytes[34];
} NmeaFast;
typedef struct {
    NmeaValues values;
    uint32_t valid,frames,messages,rejected,last_pgn;
    uint32_t tick[N_FIELDS],owner_tick[5];
    uint8_t owner[5],source[N_FIELDS],cog_reference,wind_reference;
    NmeaFast fast[4];
} Nmea2000;
void nmea_init(Nmea2000 *s);
void nmea_receive(Nmea2000 *s,uint32_t identifier,const uint8_t data[8],uint32_t now);
void nmea_expire(Nmea2000 *s,uint32_t now);
#endif
