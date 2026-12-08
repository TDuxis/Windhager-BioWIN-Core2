#pragma once
#include <Arduino.h>
#include <driver/rmt.h>
#include <driver/gpio.h>
#include <freertos/ringbuf.h>
#include "Config.h"
#include "Protocol.h"
// ESP32 legacy RMT driver (Arduino 2.x). Short LON frames only; CRC rejects corrupted captures.
class Bus {
 RingbufHandle_t rb=nullptr; bool ready=false, txReady=false; volatile uint32_t lastEdge=0;
 static Bus* instance;
 static void edge();
 static void endTransmit(rmt_channel_t channel, void*) {
    if(channel==RMT_CHANNEL_4) gpio_set_level(gpio_num_t(DIR_PIN), !DIR_TX_HIGH);
 }
public:
 uint32_t good=0,bad=0,txCount=0;
 bool canTransmit()const{return txReady;}
 bool begin(){pinMode(RX_PIN,INPUT);if(ENABLE_TX){digitalWrite(DIR_PIN,!DIR_TX_HIGH);pinMode(DIR_PIN,OUTPUT);digitalWrite(DIR_PIN,!DIR_TX_HIGH);}
 rmt_config_t rx={};rx.rmt_mode=RMT_MODE_RX;rx.channel=RMT_CHANNEL_0;rx.gpio_num=(gpio_num_t)RX_PIN;rx.clk_div=4;rx.mem_block_num=4;rx.rx_config.filter_en=true;rx.rx_config.filter_ticks_thresh=20;rx.rx_config.idle_threshold=2000;
 if(rmt_config(&rx)!=ESP_OK||rmt_driver_install(rx.channel,8192,0)!=ESP_OK||rmt_get_ringbuf_handle(rx.channel,&rb)!=ESP_OK)return false;
 instance=this;attachInterrupt(digitalPinToInterrupt(RX_PIN),edge,CHANGE);ready=rmt_rx_start(RMT_CHANNEL_0,true)==ESP_OK;
 if(ready&&ENABLE_TX){rmt_config_t tx={};tx.rmt_mode=RMT_MODE_TX;tx.channel=RMT_CHANNEL_4;tx.gpio_num=(gpio_num_t)TX_PIN;tx.clk_div=10;tx.mem_block_num=4;tx.tx_config.idle_output_en=true;tx.tx_config.idle_level=RMT_IDLE_LEVEL_LOW;txReady=rmt_config(&tx)==ESP_OK&&rmt_driver_install(tx.channel,0,0)==ESP_OK;if(txReady)rmt_register_tx_end_callback(endTransmit,nullptr);}
 return ready;}
 bool send(const uint8_t*p,size_t n){if(!txReady||n>27||uint32_t(micros()-lastEdge)<2000)return false;uint8_t b[32]={0xff,0xfe};memcpy(b+2,p,n);uint16_t c=lon::crc(p,n);b[n+2]=c>>8;b[n+3]=c;n+=4;rmt_item32_t items[256]={};bool level=true;size_t k=0;for(size_t i=0;i<n*8;i++){bool bit=b[i/8]&(0x80>>(i%8));items[k].level0=!level;items[k].duration0=104;if(bit)level=!level;items[k].level1=level;items[k++].duration1=104;}items[k].level0=level;items[k].level1=level;items[k].duration0=208;items[k++].duration1=208;
 // Blocking only for one short frame; release driver even on error.
 if(uint32_t(micros()-lastEdge)<2000)return false;
 digitalWrite(DIR_PIN,DIR_TX_HIGH);esp_err_t rc=rmt_write_items(RMT_CHANNEL_4,items,k,false);if(rc==ESP_OK)rc=rmt_wait_tx_done(RMT_CHANNEL_4,pdMS_TO_TICKS(40));if(rc!=ESP_OK)rmt_tx_stop(RMT_CHANNEL_4);digitalWrite(DIR_PIN,!DIR_TX_HIGH);if(rc==ESP_OK)txCount++;return rc==ESP_OK;}
 // Differential Manchester: long pulse = one; pair of short pulses = zero.
 // Last bit may merge with the code violation. Accept only CRC-valid candidate.
 template<class F> void poll(F callback){if(!ready||!rb)return;size_t bytes=0;auto *items=(rmt_item32_t*)xRingbufferReceive(rb,&bytes,0);if(!items)return;uint8_t data[128]={};size_t bits=0;int ones=0;bool half=false,sync=false,invalid=false,ended=false;
 auto append=[&](bool bit){if(bits>=sizeof(data)*8){invalid=true;return;}if(bit)data[bits/8]|=0x80>>(bits%8);bits++;};
 auto pulse=[&](unsigned d){if(ended||invalid)return;if(d==0||d>800){if(sync||d==0)ended=true;else{ones=0;half=false;}return;}if(d<60){invalid=true;return;}bool bit=d>360;if(!bit){if(!half){half=true;return;}half=false;}else if(half){invalid=true;return;}if(!sync){if(bit)ones++;else{sync=ones>=5;ones=0;}return;}append(bit);};
 for(size_t i=0;i<bytes/sizeof(*items);i++){pulse(items[i].duration0);pulse(items[i].duration1);}vRingbufferReturnItem(rb,items);
 if(!sync||invalid)return;size_t n=bits/8;bool ok=bits%8==0&&lon::valid(data,n);if(!ok&&bits%8==7){size_t idx=bits/8;data[idx]&=0xfe;if(lon::valid(data,n+1)){n++;ok=true;}else{data[idx]|=1;if(lon::valid(data,n+1)){n++;ok=true;}}}if(ok){good++;callback(data,n);}else bad++;}
};

// Out-of-line ISR avoids Xtensa COMDAT literal relocation in IRAM.
void IRAM_ATTR Bus::edge(){instance->lastEdge=micros();}
