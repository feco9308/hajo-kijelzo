/* Native unit checks for the decoder; no CAN or MCU simulation. */
#include "nmea2000.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t id(uint32_t pgn,unsigned sa) {return (2U<<26)|(pgn<<8)|sa;}
static void put32(uint8_t *p,uint32_t v) {for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(i*8));}
static void nav(Nmea2000 *s,uint8_t source,uint8_t sequence,uint32_t now)
{
    uint8_t bytes[34];memset(bytes,255,sizeof(bytes));bytes[0]=1;
    put32(bytes+1,444480); /* 4444.8 m = 2.4 NM */
    put32(bytes+20,1234567);
    for(unsigned frame=0;frame<5;frame++) {
        uint8_t p[8];memset(p,255,8);p[0]=(uint8_t)((sequence<<5)|frame);
        if(!frame) {p[1]=34;memcpy(p+2,bytes,6);}
        else memcpy(p+1,bytes+6+7*(frame-1),7);
        nmea_receive(s,id(129284,source),p,now+frame*10);
    }
}
int main(void)
{
    Nmea2000 s;nmea_init(&s);
    uint8_t wind[8]={1,0xDB,0x02,0xAE,0x1E,0xFA,255,255}; /* 7.31 m/s, 45 deg, apparent */
    nmea_receive(&s,id(130306,42),wind,100);
    assert(s.values.awa==45 && s.values.aws==142 && s.valid==3);
    wind[5]=0xFB;nmea_receive(&s,id(130306,42),wind,110);
    assert(s.values.tws==142 && s.values.aws==142 && s.valid==7);
    uint8_t cog[8]={1,0xFC,0x66,0xA8,0x20,0x01,255,255}; /* 247 deg, 2.88 m/s */
    nmea_receive(&s,id(129026,43),cog,120);
    assert(s.values.cog==247 && s.values.sog==56 && s.cog_reference==0);
    cog[1]=0xFD;nmea_receive(&s,id(129026,43),cog,130);assert(s.cog_reference==1);
    uint8_t xte[8]={1,0x30,0,0,0,0,255,255};put32(xte+2,(uint32_t)(int32_t)-9260);
    nmea_receive(&s,id(129283,44),xte,140);assert(s.values.xte==-5 && (s.valid&(1U<<N_XTE)));
    nav(&s,45,2,150);assert(s.values.distance==24 && s.values.waypoint==1234567 && s.valid==255);
    /* A different source cannot overwrite a currently selected live source. */
    wind[5]=0xFA;wind[1]=0;wind[2]=0;nmea_receive(&s,id(130306,50),wind,200);assert(s.values.aws==142);
    memset(wind+1,255,4);nmea_receive(&s,id(130306,42),wind,210);assert(!(s.valid&3));
    xte[1]=0x70;nmea_receive(&s,id(129283,44),xte,220);assert(!(s.valid&(1U<<N_XTE)));
    nmea_expire(&s,6000);assert(s.valid==0);
    nmea_init(&s);
    uint8_t bad[8]={0x41,0,0,0,0,0,0,0};nmea_receive(&s,id(129284,45),bad,0);assert(s.rejected==1 && !s.valid);
    bad[0]=0x40;bad[1]=35;nmea_receive(&s,id(129284,45),bad,1);assert(s.rejected==2);
    bad[1]=34;nmea_receive(&s,id(129284,45),bad,2);bad[0]=0x42;nmea_receive(&s,id(129284,45),bad,3);
    assert(s.rejected==3 && !s.valid);
    nmea_init(&s);nav(&s,45,7,0xFFFFFF00U);nmea_expire(&s,100);assert(s.valid);
    nmea_expire(&s,6000);assert(!s.valid);
    nmea_init(&s);wind[1]=0xDB;wind[2]=2;wind[3]=(uint8_t)54978;wind[4]=(uint8_t)(54978>>8);wind[5]=0xFA;
    nmea_receive(&s,id(130306,42),wind,10);assert(s.values.awa==-45);
    wind[3]=0;wind[4]=0;nmea_receive(&s,id(130306,42),wind,20);assert(s.values.awa==0 && (s.valid&1));
    wind[3]=0xFF;wind[4]=0xFF;nmea_receive(&s,id(130306,42),wind,30);assert(!(s.valid&1) && (s.valid&2));
    cog[1]=0xFF;nmea_receive(&s,id(129026,43),cog,40);assert(!(s.valid&(1U<<N_COG)) && (s.valid&(1U<<N_SOG)));
    bad[0]=0x40;bad[1]=34;nmea_receive(&s,id(129284,45),bad,50);
    bad[0]=0x41;nmea_receive(&s,id(129284,45),bad,900);assert(s.rejected==1);
    nmea_receive(&s,id(130306,254),wind,910);assert(s.rejected==2);
    puts("NMEA units/references/NA/source/fast-packet/expiry/wrap checks PASS");
}
