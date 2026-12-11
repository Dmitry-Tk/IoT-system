#ifndef __PARSER_H__
#define __PARSER_H__

#include <stddef.h>//size_t
#include <stdint.h>//uint8_t, uint16_t
#include "driver/uart.h"//uart_port_t

#define PROTO_SYNC1     0xAA
#define PROTO_SYNC2     0x55
#define MAX_PAYLOAD     128

// список команд
enum {
    CMD_TELEMETRY       = 0x01, // STM32 -> ESP32
    CMD_START_TELEMETRY = 0x02, // ESP32 -> STM32
    CMD_STOP_TELEMETRY  = 0x03, // ESP32 -> STM32
    CMD_ACK             = 0x7F  // Подтверждение
};

// структура полезной нагрузки (упакована без выравнивания)
// учтено, что в ESP-IDF float = float32_t
typedef struct __attribute__((packed)) {
    float voltage[3];
    float current[3];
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

void init_parser(proto_parser_t *p);
int parse_byte(proto_parser_t *p, uint8_t byte);
void send_packet2STM32(uart_port_t port, uint8_t cmd, const void *payload, uint8_t len);

#endif // __PARSER_H__