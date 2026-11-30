/*
 * stm32-fota - STM32 HAL port.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Maps the hooks in fota_port.h onto the HAL handles and pins named in
 * fota_config.h. Peripheral init (clocks, GPIO modes, UART/SPI setup) stays
 * in your CubeMX generated code.
 */
#include "fota.h"

#if defined(USE_HAL_DRIVER)

#include <string.h>
#include "fota_port.h"

uint32_t fota_port_millis(void)
{
    return HAL_GetTick();
}

/* weak: with an RTOS, override it with osDelay() or vTaskDelay() */
__attribute__((weak)) void fota_port_delay(uint32_t ms)
{
    HAL_Delay(ms);
}

__attribute__((weak)) void fota_port_idle(void)
{
}

void fota_port_reset(void)
{
    NVIC_SystemReset();
}

/* ---- GPIO ---------------------------------------------------------------------- */

typedef struct {
    GPIO_TypeDef *port;
    uint16_t      pin;
} pin_t;

/* one spare entry keeps the initializer valid when no pin is configured */
static const pin_t s_pins[FOTA_PIN_COUNT + 1] = {
    [FOTA_PIN_COUNT] = { NULL, 0 },
#if defined(FOTA_MODEM_PWRKEY_PORT)
    [FOTA_PIN_MODEM_PWRKEY] = { FOTA_MODEM_PWRKEY_PORT, FOTA_MODEM_PWRKEY_PIN },
#endif
#if defined(FOTA_MODEM_RESET_PORT)
    [FOTA_PIN_MODEM_RESET]  = { FOTA_MODEM_RESET_PORT, FOTA_MODEM_RESET_PIN },
#endif
#if defined(FOTA_WIFI_EN_PORT)
    [FOTA_PIN_WIFI_EN]      = { FOTA_WIFI_EN_PORT, FOTA_WIFI_EN_PIN },
#endif
#if defined(FOTA_WIFI_RST_PORT)
    [FOTA_PIN_WIFI_RST]     = { FOTA_WIFI_RST_PORT, FOTA_WIFI_RST_PIN },
#endif
#if defined(FOTA_W5500_CS_PORT)
    [FOTA_PIN_W5500_CS]     = { FOTA_W5500_CS_PORT, FOTA_W5500_CS_PIN },
#endif
#if defined(FOTA_W5500_RST_PORT)
    [FOTA_PIN_W5500_RST]    = { FOTA_W5500_RST_PORT, FOTA_W5500_RST_PIN },
#endif
#if defined(FOTA_W25Q_CS_PORT)
    [FOTA_PIN_W25Q_CS]      = { FOTA_W25Q_CS_PORT, FOTA_W25Q_CS_PIN },
#endif
};

int fota_port_has_pin(int pin)
{
    return pin >= 0 && pin < FOTA_PIN_COUNT && s_pins[pin].port != NULL;
}

void fota_port_pin(int pin, int level)
{
    if (fota_port_has_pin(pin))
        HAL_GPIO_WritePin(s_pins[pin].port, s_pins[pin].pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* ---- UART (AT modules) --------------------------------------------------------- */

/* not in the bootloader: it has no modem and usually no UART HAL */
#if defined(FOTA_AT_UART) && !defined(FOTA_BOOTLOADER)

extern UART_HandleTypeDef FOTA_AT_UART;
static uint8_t s_rx;

void fota_port_uart_start(void)
{
    HAL_UART_AbortReceive(&FOTA_AT_UART);
    HAL_UART_Receive_IT(&FOTA_AT_UART, &s_rx, 1);
}

void fota_port_uart_write(const uint8_t *data, uint32_t len)
{
    while (len) {
        uint16_t n = len > 0x8000u ? 0x8000u : (uint16_t)len;
        HAL_UART_Transmit(&FOTA_AT_UART, (uint8_t *)data, n, 100u + n);
        data += n;
        len -= n;
    }
}

void fota_uart_rx_cplt(UART_HandleTypeDef *huart)
{
    if (huart == &FOTA_AT_UART) {
        fota_at_rx(s_rx);
        HAL_UART_Receive_IT(huart, &s_rx, 1);
    }
}

void fota_uart_error(UART_HandleTypeDef *huart)
{
    if (huart == &FOTA_AT_UART) {
        /* an overrun stops reception in the HAL: clear it and listen again */
        __HAL_UART_CLEAR_OREFLAG(huart);
        HAL_UART_Receive_IT(huart, &s_rx, 1);
    }
}

#if FOTA_UART_CALLBACKS
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    fota_uart_rx_cplt(huart);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    fota_uart_error(huart);
}
#endif

#else

void fota_port_uart_start(void)
{
}

void fota_port_uart_write(const uint8_t *data, uint32_t len)
{
    (void)data;
    (void)len;
}

#endif /* FOTA_AT_UART */

/* ---- SPI ---------------------------------------------------------------------- */

#if defined(FOTA_W25Q_SPI) || (defined(FOTA_W5500_SPI) && !defined(FOTA_BOOTLOADER))

#if defined(FOTA_W25Q_SPI)
extern SPI_HandleTypeDef FOTA_W25Q_SPI;
#endif
#if defined(FOTA_W5500_SPI) && !defined(FOTA_BOOTLOADER)
extern SPI_HandleTypeDef FOTA_W5500_SPI;
#endif

int fota_port_spi(int bus, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    SPI_HandleTypeDef *h = NULL;

#if defined(FOTA_W25Q_SPI)
    if (bus == FOTA_SPI_W25Q)
        h = &FOTA_W25Q_SPI;
#endif
#if defined(FOTA_W5500_SPI) && !defined(FOTA_BOOTLOADER)
    if (bus == FOTA_SPI_W5500)
        h = &FOTA_W5500_SPI;
#endif
    if (h == NULL)
        return FOTA_E_PARAM;

    while (len) {
        uint16_t n = len > 0xFFFFu ? 0xFFFFu : (uint16_t)len;
        HAL_StatusTypeDef st;
        if (tx && rx)
            st = HAL_SPI_TransmitReceive(h, (uint8_t *)tx, rx, n, 1000);
        else if (tx)
            st = HAL_SPI_Transmit(h, (uint8_t *)tx, n, 1000);
        else
            st = HAL_SPI_Receive(h, rx, n, 1000);
        if (st != HAL_OK)
            return FOTA_E_FLASH;
        if (tx)
            tx += n;
        if (rx)
            rx += n;
        len -= n;
    }
    return FOTA_OK;
}

#else

/* no SPI device configured in this build (e.g. a bootloader with both slots
 * in internal flash): the SPI HAL module may not even be enabled */
int fota_port_spi(int bus, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    (void)bus;
    (void)tx;
    (void)rx;
    (void)len;
    return FOTA_E_PARAM;
}

#endif

/* ---- bootloader ---------------------------------------------------------------- */

void fota_port_iwdg_start(uint32_t timeout_ms)
{
#if defined(IWDG1) && !defined(IWDG)
#define IWDG IWDG1
#endif
#if defined(IWDG)
    /* LSI / 256, 12 bit reload: up to ~32 s at 32 kHz */
    uint32_t reload = (timeout_ms * (FOTA_LSI_HZ / 256u)) / 1000u;
    if (reload < 1u)
        reload = 1u;
    if (reload > 0xFFFu)
        reload = 0xFFFu;
    IWDG->KR = 0xCCCCu;
    IWDG->KR = 0x5555u;
    IWDG->PR = 6u;
    IWDG->RLR = reload;
    while (IWDG->SR != 0u) {
    }
    IWDG->KR = 0xAAAAu;
#else
    (void)timeout_ms;
#endif
}

void fota_port_jump(uint32_t sp, uint32_t pc)
{
    uint32_t i;

    HAL_RCC_DeInit();
    HAL_DeInit();

    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL = 0;

    __disable_irq();
    for (i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }

#if (__CORTEX_M != 0U) || (defined(__VTOR_PRESENT) && (__VTOR_PRESENT == 1U))
    SCB->VTOR = FOTA_APP_ADDR;
#endif
    /* Cortex-M0 (STM32F0) has no VTOR: the application copies its vector
     * table to SRAM and remaps it, see docs/porting.md */

    __set_MSP(sp);
    __DSB();
    __ISB();
    __enable_irq();
    ((void (*)(void))pc)();

    for (;;) {
    }
}

#endif /* USE_HAL_DRIVER */
