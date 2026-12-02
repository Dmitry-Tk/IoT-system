#include "web_server.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "driver/uart.h"
#include "app_config.h"
#include "hw_peripheral.h"
#include "parser.h"

int client_fds[MAX_WS_CLIENTS] = {-1, -1};
httpd_handle_t server = NULL;

// Указатели на встроенный файл index.html во Flash-памяти
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

// --- Обработчики HTTP и WebSocket ---

// Пустой ответ для /favicon.ico, чтобы мобильный браузер не плодил лишние запросы
static esp_err_t favicon_get_handler(httpd_req_t *req) {
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

// Отдача главной HTML-страницы при заходе на http://192.168.4.1/
static esp_err_t index_get_handler(httpd_req_t *req) {
    size_t index_html_size = (index_html_end - index_html_start);
    if (index_html_size > 0 && index_html_start[index_html_size - 1] == '\0') {
        index_html_size--;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    // Сразу закрываем HTTP-сокет после отдачи HTML, освобождая место для WebSocket
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_send(req, (const char *)index_html_start, index_html_size);
    return ESP_OK;
}

// Обработчик WebSocket (/ws)
static esp_err_t ws_handler(httpd_req_t *req) {
    int fd = httpd_req_to_sockfd(req);

    if (req->method == HTTP_GET) {
        ESP_LOGI(TAG, "WS рукопожатие (GET), fd=%d", fd);
        // Перезаписываем слот 0 при каждом новом подключении одной вкладки
        client_fds[0] = fd;
        return ESP_OK;
    }

    // При получении любого сообщения от клиента гарантированно сохраняем его живой fd
    client_fds[0] = fd;

    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) return ret;

    if (ws_pkt.len) {
        uint8_t *buf = calloc(1, ws_pkt.len + 1);
        if (!buf) return ESP_ERR_NO_MEM;
        ws_pkt.payload = buf;

        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        if (ret == ESP_OK && ws_pkt.type == HTTPD_WS_TYPE_TEXT) {
            char ack_msg[64];
            char *pl = (char *)ws_pkt.payload;

            if (strcmp(pl, "start telemetry") == 0) {
                set_rgb_led(0, 40, 35);
                snprintf(ack_msg, sizeof(ack_msg), "{\"ack\": \"телеметрия включена\"}");
                send_packet2STM32(UART_PORT, CMD_START_TELEMETRY, NULL, 0);
            } else if (strcmp(pl, "stop telemetry") == 0) {
                set_rgb_led(0, 0, 0);
                snprintf(ack_msg, sizeof(ack_msg), "{\"ack\": \"телеметрия выключена\"}");
                send_packet2STM32(UART_PORT, CMD_STOP_TELEMETRY, NULL, 0);
            } else if (strcmp(pl, "start motor") == 0) {
                ESP_LOGI(TAG, "Получена команда: %s", pl);
                snprintf(ack_msg, sizeof(ack_msg), "{\"ack\": \"start motor\"}");
                uart_write_bytes(UART_PORT, pl, strlen(pl));
                uart_write_bytes(UART_PORT, "\r\n", 2);
            } else if (strcmp(pl, "stop motor") == 0) {
                ESP_LOGI(TAG, "Получена команда: %s", pl);
                snprintf(ack_msg, sizeof(ack_msg), "{\"ack\": \"stop motor\"}");
                uart_write_bytes(UART_PORT, pl, strlen(pl));
                uart_write_bytes(UART_PORT, "\r\n", 2);
            } else
            {
                ESP_LOGI(TAG, "Получена неизвестная команда: %s", pl);
                snprintf(ack_msg, sizeof(ack_msg), "{\"ack\": \"unknown command\"}");
            }

            httpd_ws_frame_t resp_pkt = {
                .payload = (uint8_t *)ack_msg,
                .len = strlen(ack_msg),
                .type = HTTPD_WS_TYPE_TEXT
            };
            httpd_ws_send_frame(req, &resp_pkt);
        }
        free(buf);
    }
    return ESP_OK;
}

// управление клиентами WebSocket

// static void add_ws_client(int fd) {
//     for (int i = 0; i < MAX_WS_CLIENTS; i++) {
//         if (client_fds[i] == -1) {
//             client_fds[i] = fd;
//             ESP_LOGI(TAG, "WS клиент добавлен (fd=%d)", fd);
//             return;
//         }
//     }
// }

static void remove_ws_client(int fd) {
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (client_fds[i] == fd) {
            client_fds[i] = -1;
            ESP_LOGI(TAG, "WS клиент отключен (fd=%d)", fd);
            return;
        }
    }
}

static void on_client_disconnect(httpd_handle_t hd, int sockfd) {
    remove_ws_client(sockfd);
}

#if WIFI_USE_STA
// Вспомогательная функция: сброс всех активных WebSocket-клиентов при обрыве Wi-Fi
void reset_all_ws_clients(void) {
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (client_fds[i] != -1) {
            ESP_LOGW(TAG, "Сброс WS-клиента (fd=%d) из-за отключения Wi-Fi", client_fds[i]);
            client_fds[i] = -1;
        }
    }
}
#endif

// Запуск веб-сервера и Wi-Fi
void start_webserver(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_open_sockets = 10;      // Оставляем запас от 16 сокетов lwIP
    config.lru_purge_enable = true;    // Принудительно закрывать самые старые сокеты
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    config.close_fn = on_client_disconnect;

    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t index_uri = {
            .uri       = "/",
            .method    = HTTP_GET,
            .handler   = index_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &index_uri);

        httpd_uri_t favicon_uri = {
            .uri       = "/favicon.ico",
            .method    = HTTP_GET,
            .handler   = favicon_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &favicon_uri);

        httpd_uri_t ws_uri = {
            .uri          = "/ws",
            .method       = HTTP_GET,
            .handler      = ws_handler,
            .user_ctx     = NULL,
            .is_websocket = true,
            .handle_ws_control_frames = true
        };
        httpd_register_uri_handler(server, &ws_uri);

        ESP_LOGI(TAG, "Сервер запущен: http://192.168.4.1");
    }
}
