#ifndef __WEB_SERVER_H__
#define __WEB_SERVER_H__

#include "esp_http_server.h"

extern httpd_handle_t server;

void start_webserver(void);
#if WIFI_USE_STA
// сброс всех активных WebSocket-клиентов при обрыве Wi-Fi
void reset_all_ws_clients(void);
#endif

#endif // __WEB_SERVER_H__