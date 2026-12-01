#include <stddef.h>
#include "driver/uart.h"

#define PROTO_SYNC1     0xAA
#define PROTO_SYNC2     0x55
#define MAX_PAYLOAD     128

// списоккоманд
enum {
    CMD_TELEMETRY       = 0x01, // STM32 -> ESP32
    CMD_START_TELEMETRY = 0x02, // ESP32 -> STM32
    CMD_STOP_TELEMETRY  = 0x03, // ESP32 -> STM32
    CMD_ACK             = 0x7F  // Подтверждение
};

// структура полезной нагрузки (упакована без выравнивания)
// учтено, что в ESP-IDF float = float32_t
typedef struct __attribute__((packed)) {
    float voltage;
    float current;
} telemetry_payload_t;

typedef enum {
    ST_SYNC1,
    ST_SYNC2,
    ST_CMD,
    ST_LEN,
    ST_PAYLOAD,
    ST_CRC_L,
    ST_CRC_H
} proto_state_t;

typedef struct {
    proto_state_t state;
    uint8_t cmd;
    uint8_t len;
    uint8_t idx;
    uint8_t buf[2 + MAX_PAYLOAD]; // [0]=cmd, [1]=len, [2..]=payload
    uint16_t rx_crc;
} proto_parser_t;

// Стандартный CRC16-Modbus (полином 0xA001, начальное значение 0xFFFF)
static inline uint16_t get_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 1) crc = (crc >> 1) ^ 0xA001;
            else         crc >>= 1;
        }
    }
    return crc;
}

static inline void proto_parser_init(proto_parser_t *p) {
    p->state = ST_SYNC1;
}

// Возвращает 1, когда принят и проверен по CRC целый пакет
static inline int proto_parse_byte(proto_parser_t *p, uint8_t byte) {
    switch (p->state) {
        case ST_SYNC1:
            if (byte == PROTO_SYNC1) p->state = ST_SYNC2;
            break;

        case ST_SYNC2:
            if (byte == PROTO_SYNC2) p->state = ST_CMD;
            else if (byte != PROTO_SYNC1) p->state = ST_SYNC1;
            break;

        case ST_CMD:
            p->cmd = byte;
            p->buf[0] = byte;
            p->state = ST_LEN;
            break;

        case ST_LEN:
            if (byte > MAX_PAYLOAD) {
                p->state = ST_SYNC1; // Защита от переполнения буфера
            } else {
                p->len = byte;
                p->buf[1] = byte;
                p->idx = 0;
                p->state = (p->len > 0) ? ST_PAYLOAD : ST_CRC_L;
            }
            break;

        case ST_PAYLOAD:
            p->buf[2 + p->idx++] = byte;
            if (p->idx >= p->len) p->state = ST_CRC_L;
            break;

        case ST_CRC_L:
            p->rx_crc = byte;
            p->state = ST_CRC_H;
            break;

        case ST_CRC_H:
            p->rx_crc |= ((uint16_t)byte << 8);
            p->state = ST_SYNC1;
            uint16_t calc_crc = get_crc16(p->buf, 2 + p->len);
            if (calc_crc == p->rx_crc) {
                return 1; // Валидный пакет готов в p->cmd, p->len, &p->buf[2]
            }
            break;
    }
    return 0;
}

// Отправка пакета данных на STM32 через UART2
static inline void send_packet2STM32(uart_port_t port, uint8_t cmd, const void *payload, uint8_t len) {
    uint8_t frame[6 + MAX_PAYLOAD];
    frame[0] = PROTO_SYNC1;
    frame[1] = PROTO_SYNC2;
    frame[2] = cmd;
    frame[3] = len;
    if (len > 0 && payload != NULL) {
        memcpy(&frame[4], payload, len);
    }
    uint16_t crc = get_crc16(&frame[2], 2 + len);
    frame[4 + len] = crc & 0xFF;
    frame[5 + len] = (crc >> 8) & 0xFF;

    uart_write_bytes(port, (const char *)frame, 6 + len);
    ESP_LOGI("UART", "Отправлен пакет: cmd=0x%02X, len=%d, crc=0x%04X", cmd, len, crc);
}