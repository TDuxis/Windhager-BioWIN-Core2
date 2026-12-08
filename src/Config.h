#pragma once
#include "BioWin.h"
// Matches the tested M5 Commu Modified wiring and direction polarity.
constexpr int RX_PIN=13, TX_PIN=19, DIR_PIN=14;
// Core2 Grove Port A, UART1. The sensor TX connects to TF_LUNA_RX_PIN.
constexpr int TF_LUNA_RX_PIN=32, TF_LUNA_TX_PIN=33;
static_assert(TF_LUNA_RX_PIN != RX_PIN && TF_LUNA_RX_PIN != TX_PIN && TF_LUNA_RX_PIN != DIR_PIN &&
              TF_LUNA_TX_PIN != RX_PIN && TF_LUNA_TX_PIN != TX_PIN && TF_LUNA_TX_PIN != DIR_PIN,
              "TF-Luna and LON must use separate GPIOs");
constexpr bool DIR_TX_HIGH=false;
constexpr bool ENABLE_TX=true;
constexpr bool AUTO_CLOCK=true;
constexpr unsigned BOILER_NODE=60, BOILER_SUBNET=1, SOURCE_NODE=126, DOMAIN=0x54;
// Firing controller firmware. The separate InfoWIN display runs 2.50.
constexpr biowin::Profile BOILER_PROFILE=biowin::Profile::BioWin322;
// Define WIFI_SSID and WIFI_PASSWORD in the local include/WiFiCredentials.h.
#if __has_include("WiFiCredentials.h")
#include "WiFiCredentials.h"
#else
constexpr char WIFI_SSID[]="", WIFI_PASSWORD[]="";
#endif
constexpr char MQTT_HOST[]="", MQTT_USER[]="", MQTT_PASSWORD[]="";
constexpr int MQTT_PORT=1883;
constexpr char MQTT_BASE[]="biowin";
constexpr char TZ_RULE[]="CET-1CEST,M3.5.0,M10.5.0/3";
