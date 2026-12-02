/**
 * Цель программы: обмен данными между ESP32C6 и STM32F405 через UART2,
 * управлением которым осуществляется посредством веб-сервера (HTTP/WebSocket), развернутого на ESP32C6.
 * Команды управления ESP32C6/LED и запросы телеметрии для STM32/ADC приходят от клиента (html-страница 
 * http://192.168.4.1/ (SoftAP) или http://esp32c6.local/ (STA)) через WebSocket подключенного через Wi-Fi к ESP32C6. 
 * Запросы телеметрии для STM32/ADC и данные отправляются через UART2 (TXD=GPIO4, RXD=GPIO5) обратно
 * на ESP32C6.
 * 
 * Переключение между режимами SoftAP и STA осуществляется через макрос WIFI_USE_STA в файле main/CMakeLists.txt. После переключения необходимо полностью очистить проект и пересобрать его.
 * option(WIFI_USE_STA "Build with Wi-Fi station mode" ON)  # Wi-Fi = WIFI_MODE_STA
 * option(WIFI_USE_STA "Build with Wi-Fi station mode" OFF) # Wi-Fi = WIFI_MODE_AP
 * после переключения: очистить проект полностью и пересобрать его.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "app_config.h"
#include "hw_peripheral.h"
#include "parser.h"
#include "web_server.h"

#if WIFI_USE_STA
#include "wifi_sta.h"
#endif

extern int client_fds[MAX_WS_CLIENTS];
const char *TAG = "ESP32C6";

// Задача опроса АЦП и рассылки с частотой 1.0 Гц 
static void adc_telemetry_task(void *pvParameters) {
    char payload[128];
    int raw_val = 0;
    float voltage = 0, dV = 3.3f / 4095.0f;

    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(1000);

    while (1) {
        vTaskDelayUntil(&xLastWakeTime, xFrequency);

        // Генерация случайного значения АЦП в диапазоне 0..4095
        float x = (float) esp_random() / UINT32_MAX;
        raw_val = (uint32_t) (4095 * x);
        voltage = raw_val * dV;

        ESP_LOGI(TAG, "adc raw: %d, adc[V]: %.3f | target fd=%d", raw_val, voltage, client_fds[0]);

        if (server == NULL || client_fds[0] == -1) continue;

        snprintf(payload, sizeof(payload), "{\"adc_raw\": %d, \"voltage\": %.3f}", raw_val, voltage);

        httpd_ws_frame_t ws_pkt = {
            .final = true,
            .fragmented = false,
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = (uint8_t *)payload,
            .len = strlen(payload)
        };

        // Пробуем синхронную отправку по живому дескриптору
        esp_err_t ret = httpd_ws_send_data(server, client_fds[0], &ws_pkt);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Сбой отправки WS (fd=%d): %s", client_fds[0], esp_err_to_name(ret));
        }
    }
}

#if !WIFI_USE_STA
// Инициализация Wi-Fi в режиме точки доступа (SoftAP)
static void init_wifi_softap(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = WIFI_SSID,
            .ssid_len = strlen(WIFI_SSID),
            .channel = WIFI_CHANNEL,
            .password = WIFI_PASS,
            .max_connection = MAX_STA_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = { .required = false },
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
}
#endif

// Задача FreeRTOS для приема данных от STM32
void uart_rx_task(void *arg) {
    proto_parser_t parser;
    parser_init(&parser);
    uint8_t rx_chunk[64];
    char payload4WSclient[256];
    while (1) {
        int n = uart_read_bytes(UART_NUM_1, rx_chunk, sizeof(rx_chunk), pdMS_TO_TICKS(50));
        for (int i = 0; i < n; i++) {
            if (parse_byte(&parser, rx_chunk[i])) {
                if (parser.cmd == CMD_TELEMETRY && parser.len == sizeof(telemetry_payload_t)) {
                    telemetry_payload_t telemetry;
                    memcpy(&telemetry, &parser.buf[2], sizeof(telemetry));
                    ESP_LOGI("STM32F405", "U = %2.3f | %2.3f | %2.3f [V], I = %2.3f | %2.3f | %2.3f [A]", 
                            telemetry.voltage[0], telemetry.voltage[1], telemetry.voltage[2], 
                            telemetry.current[0], telemetry.current[1], telemetry.current[2]);
                    /// отправка телеметрии на подключенные WebSocket клиенты
                    if (server == NULL || client_fds[0] == -1) continue;
                    // snprintf(payload4WSclient, sizeof(payload4WSclient), "{\"voltage\": %3.0f, \"current\": %.3f}", telemetry.voltage, telemetry.current);
                    snprintf(payload4WSclient, sizeof(payload4WSclient),
                                 "{\"U\": [%.3f, %.3f, %.3f], \"I\": [%.3f, %.3f, %.3f]}",
                                telemetry.voltage[0], telemetry.voltage[1], telemetry.voltage[2],
                                telemetry.current[0], telemetry.current[1], telemetry.current[2]);
                    httpd_ws_frame_t ws_pkt = {
                        .final = true,
                        .fragmented = false,
                        .type = HTTPD_WS_TYPE_TEXT,
                        .payload = (uint8_t *)payload4WSclient,
                        .len = strlen(payload4WSclient)
                    };
                    // Пробуем синхронную отправку по живому дескриптору
                    esp_err_t ret = httpd_ws_send_data(server, client_fds[0], &ws_pkt);
                    if (ret != ESP_OK) {
                        ESP_LOGE(TAG, "Сбой отправки WS (fd=%d): %s", client_fds[0], esp_err_to_name(ret));
                    }
                }
            }
        }
    }
}

void app_main(void) {
    // Инициализация памяти NVS (нужна для хранения настроек Wi-Fi стека)
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    init_rgb_led();
    init_uart();
#if WIFI_USE_STA
    init_wifi_sta();
#else
    init_wifi_softap();
#endif
    start_webserver();

    // xTaskCreate(adc_telemetry_task, "adc_telemetry_task", 4096, NULL, 5, NULL);
    xTaskCreate(uart_rx_task, "uart_rx_task", 4096, NULL, 5, NULL);
}