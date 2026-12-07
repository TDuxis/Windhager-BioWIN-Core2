#pragma once
#include "BioWin.h"
// Confirm actual wiring before enabling TX. GPIO27 was proposed, not confirmed.
constexpr int RX_PIN=13, TX_PIN=14, DIR_PIN=27;
constexpr bool ENABLE_TX=false;
constexpr bool AUTO_CLOCK=false; // group-wide clock update, opt in only after testing
constexpr unsigned BOILER_NODE=60, BOILER_SUBNET=1, SOURCE_NODE=126, DOMAIN=0x54;
// Select a model here only after confirming its program ID (see docs/lon-mappings.md).
constexpr biowin::Profile BOILER_PROFILE=biowin::Profile::Auto;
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
