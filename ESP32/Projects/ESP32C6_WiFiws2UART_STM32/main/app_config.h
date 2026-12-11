#ifndef _APP_CONFIG_H
#define _APP_CONFIG_H

#if WIFI_USE_STA
// доступно по http://esp32c6.local/
// Настройки подключения к роутеру (WIFI_MODE_STA)
#define WIFI_SSID       "ASUP"
#define WIFI_PASS       "asuna2020"
// #define WIFI_SSID       "CXNK00128FA3"
// #define WIFI_PASS       "6b2a861a65767fd8"
#define MDNS_HOSTNAME   "esp32c6"
#else
// доступно по http://192.168.4.1/
// Настройки Wi-Fi (WIFI_MODE_AP)
#define WIFI_SSID       "ESP32C6_LocalNet"
#define WIFI_PASS       "27111974"
#define WIFI_CHANNEL    6
#define MAX_STA_CONN    2
#endif

#define MAX_WS_CLIENTS 2

extern const char *TAG;
#endif // _APP_CONFIG_H