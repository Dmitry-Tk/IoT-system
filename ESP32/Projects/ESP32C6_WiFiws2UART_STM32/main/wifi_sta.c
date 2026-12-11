#include "wifi_sta.h"
#include "app_config.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "hw_peripheral.h"
#include "mdns.h"

#if !WIFI_USE_STA
#include "web_server.h"
#endif

static bool mdns_started = false;
static esp_timer_handle_t reconnect_timer = NULL;

extern const char *TAG;
extern int client_fds[MAX_WS_CLIENTS];

// Колбэк таймера для безопасного переподключения без блокировки sys_evt
static void reconnect_timer_cb(void *arg) {
    ESP_LOGI(TAG, "Попытка повторного подключения к %s...", WIFI_SSID);
    set_rgb_led(40, 25, 0); // Желтый: идет подключение
    esp_wifi_connect();
}

// Запуск службы mDNS (esp32c6.local)
static void start_mdns_service(void) {
    if (mdns_started) return;

    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка инициализации mDNS: %s", esp_err_to_name(err));
        return;
    }

    mdns_hostname_set(MDNS_HOSTNAME);
    mdns_instance_name_set("ESP32-C6 STM32 Telemetry");
    mdns_service_add("ESP32-C6 WebServer", "_http", "_tcp", 80, NULL, 0);

    mdns_started = true;
    ESP_LOGI(TAG, "mDNS запущен: http://%s.local/", MDNS_HOSTNAME);
}

// Расшифровка основных кодов отключения Wi-Fi
static const char* get_wifi_reason_str(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_BEACON_TIMEOUT:         return "Потерян сигнал роутера (BEACON_TIMEOUT)";
        case WIFI_REASON_NO_AP_FOUND:            return "Точка доступа не найдена (NO_AP_FOUND)";
        case WIFI_REASON_AUTH_FAIL:              return "Ошибка аутентификации / неверный пароль (AUTH_FAIL)";
        case WIFI_REASON_ASSOC_FAIL:             return "Ошибка подключения к AP (ASSOC_FAIL)";
        case WIFI_REASON_HANDSHAKE_TIMEOUT:      return "Таймаут рукопожатия WPA2 (HANDSHAKE_TIMEOUT)";
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: return "Неверный пароль или тип шифрования (4WAY_TIMEOUT)";
        default:                                 return "Другая причина";
    }
}

// Обработчик системных событий Wi-Fi и IP
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT) {
        switch (event_id) {
            case WIFI_EVENT_STA_START:
                ESP_LOGI(TAG, "Wi-Fi STA запущен, подключаемся к %s...", WIFI_SSID);
                set_rgb_led(40, 25, 0); // Желтый: поиск сети
                esp_wifi_connect();
                break;

            case WIFI_EVENT_STA_CONNECTED:
                ESP_LOGI(TAG, "Подключено к роутеру %s, ожидание IP-адреса...", WIFI_SSID);
                break;

            case WIFI_EVENT_STA_DISCONNECTED: {
                wifi_event_sta_disconnected_t *disc = (wifi_event_sta_disconnected_t *)event_data;
                ESP_LOGW(TAG, "Отключено от Wi-Fi. Код reason=%d (%s)",
                         disc->reason, get_wifi_reason_str(disc->reason));

                set_rgb_led(40, 0, 0);  // Красный: нет связи с роутером
                reset_all_ws_clients(); // Очищаем зависшие дескрипторы WebSocket

                // Запускаем переподключение через 2 секунды (2 000 000 мкс)
                if (reconnect_timer == NULL) {
                    const esp_timer_create_args_t timer_args = {
                        .callback = &reconnect_timer_cb,
                        .name = "wifi_reconnect"
                    };
                    esp_timer_create(&timer_args, &reconnect_timer);
                }
                esp_timer_stop(reconnect_timer);
                esp_timer_start_once(reconnect_timer, 2000000);
                break;
            }

            default:
                break;
        }
    } else if (event_base == IP_EVENT) {
        if (event_id == IP_EVENT_STA_GOT_IP) {
            ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
            ESP_LOGI(TAG, "Сеть готова! IP-адрес: " IPSTR, IP2STR(&event->ip_info.ip));

            set_rgb_led(0, 40, 0); // Зеленый: IP получен, сервер доступен
            start_mdns_service();
        } else if (event_id == IP_EVENT_STA_LOST_IP) {
            ESP_LOGW(TAG, "IP-адрес потерян (истекла аренда DHCP)");
            set_rgb_led(40, 0, 0); // Красный: потеря IP
            reset_all_ws_clients();
        }
    }
}

// Инициализация Wi-Fi в режиме точки доступа (STA)
void init_wifi_sta(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // Регистрируем обработчики событий Wi-Fi и получения IP
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    // Заполняем конфигурацию через strncpy (совместимо и с C, и с C++)
    wifi_config_t wifi_config = {};
    strncpy((char *)wifi_config.sta.ssid, WIFI_SSID, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, WIFI_PASS, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    // Выводим STA MAC-адрес в лог для резервного поиска в сети
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    ESP_LOGI(TAG, "STA MAC-адрес: %02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
