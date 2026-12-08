/* Receive-only subset, field layouts checked against CANboat commit
 * 7ef4f9a569c1ae9aca9f457478963d9c3526fae3. No network-management TX.
 * Units: wind/SOG 0.1 knot, angle degrees, XTE 0.01 NM, distance 0.1 NM.
 * This is not a certified NMEA 2000 network stack. */
#include "nmea2000.h"
#include <string.h>
static uint16_t u16(const uint8_t *p) {return (uint16_t)p[0]|((uint16_t)p[1]<<8);}
static uint32_t u32(const uint8_t *p) {return (uint32_t)u16(p)|((uint32_t)u16(p+2)<<16);}
static int32_t i32(const uint8_t *p) {uint32_t v=u32(p); int32_t r; memcpy(&r,&v,4); return r;}
static uint32_t speed(uint16_t raw) {return ((uint32_t)raw*360U+926U)/1852U;}
static uint32_t degrees(uint16_t raw) {return (uint32_t)(((uint64_t)raw*572958U+50000000U)/100000000U)%360U;}
static bool owner(Nmea2000 *s,unsigned group,uint8_t source,uint32_t now)
{
    if(s->owner[group]!=255 && s->owner[group]!=source && now-s->owner_tick[group]<=NMEA_STALE_MS) return false;
    s->owner[group]=source; s->owner_tick[group]=now; return true;
}
static void field(Nmea2000 *s,unsigned index,bool valid,uint8_t source,uint32_t now)
{
    if(valid) {s->valid|=1U<<index; s->tick[index]=now; s->source[index]=source;}
    else s->valid&=~(1U<<index);
}
void nmea_init(Nmea2000 *s)
{
    memset(s,0,sizeof(*s)); memset(s->owner,255,sizeof(s->owner)); memset(s->source,255,sizeof(s->source));
}
void nmea_expire(Nmea2000 *s,uint32_t now)
{
    for(unsigned i=0;i<N_FIELDS;i++) if(now-s->tick[i]>NMEA_STALE_MS) s->valid&=~(1U<<i);
    for(unsigned i=0;i<4;i++) if(s->fast[i].active && now-s->fast[i].tick>750U) s->fast[i].active=0;
}
static void navigation(Nmea2000 *s,const uint8_t *p,uint8_t source,uint32_t now)
{
    if(!owner(s,4,source,now)) return;
    uint32_t raw=u32(p+1),wp=u32(p+20);
    uint32_t distance=(uint32_t)(((uint64_t)raw+9260U)/18520U);
    bool ok=raw<=0xFFFFFFFCU && distance<=999;
    if(ok) s->values.distance=distance;
    field(s,N_DISTANCE,ok,source,now);
    ok=wp<=0xFFFFFFFCU;
    if(ok) s->values.waypoint=wp;
    field(s,N_WAYPOINT,ok,source,now); s->messages++;
}
static void fast_packet(Nmea2000 *s,const uint8_t *p,uint8_t source,uint32_t now)
{
    uint8_t index=p[0]&31U,sequence=p[0]>>5;
    NmeaFast *f=NULL;
    for(unsigned i=0;i<4;i++) if(s->fast[i].active && s->fast[i].source==source && s->fast[i].sequence==sequence) {f=&s->fast[i];break;}
    if(!index) {
        if(p[1]!=34) {if(f) f->active=0; s->rejected++; return;}
        if(!f) for(unsigned i=0;i<4;i++) if(!s->fast[i].active) {f=&s->fast[i];break;}
        if(!f) {s->rejected++;return;}
        f->active=1; f->source=source; f->sequence=sequence; f->next=1; f->tick=now;
        memcpy(f->bytes,p+2,6); return;
    }
    if(!f || index!=f->next || index>4) {if(f) f->active=0; s->rejected++;return;}
    memcpy(f->bytes+6U+7U*(index-1U),p+1,7); f->next++; f->tick=now;
    if(index==4) {navigation(s,f->bytes,source,now); f->active=0;}
}
void nmea_receive(Nmea2000 *s,uint32_t id,const uint8_t p[8],uint32_t now)
{
    nmea_expire(s,now);
    if(id>0x1FFFFFFFU || (uint8_t)id>=254) {s->rejected++;return;}
    uint32_t pgn=(id>>8)&0x3FFFFU;
    if(((id>>16)&255U)<240U) pgn&=~255U;
    uint8_t source=(uint8_t)id;
    s->frames++; s->last_pgn=pgn;
    if(pgn==130306U) {
        uint8_t ref=p[5]&7U;
        uint16_t raw=u16(p+1),angle=u16(p+3); uint32_t knots=speed(raw);
        if(ref==2 && owner(s,0,source,now)) {
            bool ok=raw<=65532 && knots<=999;
            if(ok) s->values.aws=knots;
            field(s,N_AWS,ok,source,now);
            ok=angle<=62832;
            if(ok) {uint32_t deg=degrees(angle);s->values.awa=deg>180?(int32_t)deg-360:(int32_t)deg;}
            field(s,N_AWA,ok,source,now); s->messages++;
        } else if((ref==0 || ref==1 || ref==3 || ref==4) && owner(s,1,source,now)) {
            bool ok=raw<=65532 && knots<=999;
            if(ok) s->values.tws=knots;
            field(s,N_TWS,ok,source,now); s->wind_reference=ref; s->messages++;
        }
    } else if(pgn==129026U && owner(s,2,source,now)) {
        uint16_t angle=u16(p+2),raw=u16(p+4); uint8_t ref=p[1]&3U; uint32_t knots=speed(raw);
        bool ok=angle<=62832 && ref<2;
        if(ok) {s->values.cog=degrees(angle);s->cog_reference=ref;}
        field(s,N_COG,ok,source,now);
        ok=raw<=65532 && knots<=999;
        if(ok) s->values.sog=knots;
        field(s,N_SOG,ok,source,now); s->messages++;
    } else if(pgn==129283U && owner(s,3,source,now)) {
        int32_t raw=i32(p+2); int64_t value=raw;
        value=value<0?-((-value+926)/1852):(value+926)/1852;
        bool ok=raw<=INT32_MAX-3 && ((p[1]>>6)&3U)==0 && value>=-999 && value<=999;
        if(ok) s->values.xte=(int32_t)value;
        field(s,N_XTE,ok,source,now); s->messages++;
    } else if(pgn==129284U) fast_packet(s,p,source,now);
}
