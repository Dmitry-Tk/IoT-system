#ifndef __HW_PERIPHERAL_H__
#define __HW_PERIPHERAL_H__

#include "stdint.h"

// Настройки UART2 для обмена данными с STM32F405
#define UART_PORT      UART_NUM_1
#define TXD            GPIO_NUM_4
#define RXD            GPIO_NUM_5
#define RTS            UART_PIN_NO_CHANGE
#define CTS            UART_PIN_NO_CHANGE
#define UART_BAUD_RATE 115200
#define BUF_SIZE       256

// Настройки светодиода WS2812B на плате WeAct ESP32C6
#define RGB_LED_PIN    GPIO_NUM_8

void init_uart(void);
void init_rgb_led(void);
void set_rgb_led(uint8_t r, uint8_t g, uint8_t b);

#endif // __HW_PERIPHERAL_H__