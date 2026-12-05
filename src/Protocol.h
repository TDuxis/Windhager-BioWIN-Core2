#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace lon {
inline uint16_t crc(const uint8_t* p,size_t n){uint16_t c=0xffff;while(n--){c^=uint16_t(*p++)<<8;for(int i=0;i<8;i++)c=(c&0x8000)?(c<<1)^0x1021:c<<1;}return c^0xffff;}
inline uint16_t be(const uint8_t*p){return uint16_t(p[0])<<8|p[1];}
inline bool valid(const uint8_t*p,size_t n){return n>=8&&crc(p,n-2)==be(p+n-2);}
inline size_t fetch(uint8_t*p,uint8_t node,uint8_t source,uint8_t domain,uint8_t index,uint8_t transaction){const uint8_t v[]={1,0x19,1,uint8_t(0x80|source),1,uint8_t(0x80|node),domain,uint8_t(transaction&15),0x73,index};memcpy(p,v,sizeof v);return sizeof v;}
inline size_t clock(uint8_t*p,uint8_t source,uint8_t domain,uint8_t group,int year,int month,int day,int hour,int minute,int sec){const uint8_t v[]={1,0x35,1,uint8_t(0x80|source),group,domain,0x81,0,uint8_t(year>>8),uint8_t(year),uint8_t(month),uint8_t(day),uint8_t(hour),uint8_t(minute),uint8_t(sec)};memcpy(p,v,sizeof v);return sizeof v;}
struct Message {uint8_t source=0, destination=0, transaction=0, domain=0;uint16_t key=0;bool broadcast=false;const uint8_t* data=nullptr;size_t len=0;};
inline bool parse(const uint8_t*p,size_t n,Message& m){if(!valid(p,n))return false;n-=2;if(n<6)return false;unsigned f=(p[1]>>4)&3,a=(p[1]>>2)&3,d=p[1]&3;if(d!=1)return false;const unsigned al[]={3,3,4,9};size_t pos=2+al[a];if(a==2&&!(p[3]&128))pos+=2;if(pos>=n)return false;m.source=p[3]&127;m.destination=(a==2)?p[5]&127:0;m.domain=p[pos++];if(f==1){if(a!=2||pos+3>n||(p[pos]>>4&7)!=2||p[pos+1]!=0x33)return false;m.transaction=p[pos]&15;m.key=p[pos+2];pos+=3;}else if(f==3){if(pos+2>n||(p[pos]&0xc0)!=0x80)return false;m.broadcast=true;m.key=be(p+pos)&0x3fff;pos+=2;}else return false;m.data=p+pos;m.len=n-pos;return true;}
}
