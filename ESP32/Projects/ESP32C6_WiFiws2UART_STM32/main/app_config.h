#if WIFI_USE_STA
// Настройки подключения к роутеру (WIFI_MODE_STA)
#define WIFI_SSID       "ASUP"
#define WIFI_PASS       "asuna2020"
#define MDNS_HOSTNAME   "esp32c6"   // Будет доступно по http://esp32c6.local/
#else
// Настройки Wi-Fi SoftAP
#define WiFi_mode  WIFI_MODE_AP
#define WIFI_SSID      "ESP32C6_LocalNet"
#define WIFI_PASS      "27111974"
#define WIFI_CHANNEL   6
#define MAX_STA_CONN   2
#endif

#define MAX_WS_CLIENTS 2

extern const char *TAG;
