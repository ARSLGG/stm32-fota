/*
 * stm32-fota - platform hooks.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * port/fota_port_stm32.c implements these with the STM32 HAL using the
 * handles and pins from fota_config.h. A different platform (or a unit
 * test on a PC) only has to provide this file's functions.
 */
#ifndef FOTA_PORT_H
#define FOTA_PORT_H

#include <stdint.h>

enum {
    FOTA_PIN_MODEM_PWRKEY,
    FOTA_PIN_MODEM_RESET,
    FOTA_PIN_WIFI_EN,
    FOTA_PIN_WIFI_RST,
    FOTA_PIN_W5500_CS,
    FOTA_PIN_W5500_RST,
    FOTA_PIN_W25Q_CS,
    FOTA_PIN_COUNT
};

enum {
    FOTA_SPI_W25Q,
    FOTA_SPI_W5500
};

uint32_t fota_port_millis(void);
void     fota_port_delay(uint32_t ms);
void     fota_port_idle(void);          /* called while waiting; may be empty */
void     fota_port_reset(void);

/* GPIO: level is the electrical level, 1 = high. Unwired pins are ignored. */
int      fota_port_has_pin(int pin);
void     fota_port_pin(int pin, int level);

/* UART of the AT module */
void     fota_port_uart_start(void);    /* start feeding fota_at_rx() */
void     fota_port_uart_write(const uint8_t *data, uint32_t len);

/* SPI transfer, either buffer may be NULL. Chip select is handled by the caller. */
int      fota_port_spi(int bus, const uint8_t *tx, uint8_t *rx, uint32_t len);

/* Bootloader only */
void     fota_port_iwdg_start(uint32_t timeout_ms);
void     fota_port_jump(uint32_t sp, uint32_t pc);   /* does not return */

#endif /* FOTA_PORT_H */
