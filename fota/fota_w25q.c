/*
 * stm32-fota - external SPI NOR flash (W25Qxx and compatibles).
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Uses only the JEDEC standard commands, so GD25Q, MX25L, IS25LP, BY25Q,
 * XM25QH and friends work as well. Chips above 16 MB switch to the 4-byte
 * address opcodes automatically.
 */
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_storage.h"

#define CMD_WREN        0x06u
#define CMD_RDSR1       0x05u
#define CMD_READ        0x03u
#define CMD_READ4       0x13u
#define CMD_PP          0x02u
#define CMD_PP4         0x12u
#define CMD_SE          0x20u
#define CMD_SE4         0x21u
#define CMD_JEDEC       0x9Fu
#define CMD_WAKE        0xABu
#define CMD_RST_EN      0x66u
#define CMD_RST         0x99u

#define PAGE            256u
#define SECTOR          4096u

static uint32_t s_size;
static int      s_addr4;

static void sel(int on)
{
    fota_port_pin(FOTA_PIN_W25Q_CS, on ? 0 : 1);
}

static int spi(const uint8_t *tx, uint8_t *rx, uint32_t n)
{
    return fota_port_spi(FOTA_SPI_W25Q, tx, rx, n);
}

static int simple(uint8_t cmd)
{
    int r;
    sel(1);
    r = spi(&cmd, NULL, 1);
    sel(0);
    return r;
}

static int cmd_addr(uint8_t cmd, uint32_t addr)
{
    uint8_t b[5];
    uint32_t n = 0;

    b[n++] = cmd;
    if (s_addr4)
        b[n++] = (uint8_t)(addr >> 24);
    b[n++] = (uint8_t)(addr >> 16);
    b[n++] = (uint8_t)(addr >> 8);
    b[n++] = (uint8_t)addr;
    return spi(b, NULL, n);
}

static int wait_ready(uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    uint8_t cmd = CMD_RDSR1, sr;

    for (;;) {
        sel(1);
        spi(&cmd, NULL, 1);
        spi(NULL, &sr, 1);
        sel(0);
        if ((sr & 0x01u) == 0u)
            return FOTA_OK;
        if (fota_port_millis() - t0 > timeout_ms)
            return FOTA_E_TIMEOUT;
        fota_port_idle();
    }
}

static int w_init(void)
{
    uint8_t cmd = CMD_JEDEC, id[3];

    sel(0);
    simple(CMD_WAKE);
    fota_port_delay(1);
    simple(CMD_RST_EN);
    simple(CMD_RST);
    fota_port_delay(1);

    sel(1);
    spi(&cmd, NULL, 1);
    spi(NULL, id, 3);
    sel(0);

    if (id[0] == 0x00u || id[0] == 0xFFu)
        return FOTA_E_FLASH;            /* nothing answering on the bus */
    if (FOTA_W25Q_SIZE)
        s_size = FOTA_W25Q_SIZE;
    else if (id[2] >= 0x10u && id[2] <= 0x22u)
        s_size = 1u << id[2];           /* 0x16 = 4 MB, 0x18 = 16 MB, 0x19 = 32 MB */
    else
        return FOTA_E_FLASH;
    s_addr4 = s_size > (16u * 1024u * 1024u);
    FOTA_LOG("w25q: id %02X %02X %02X, %lu KB\r\n", id[0], id[1], id[2],
             (unsigned long)(s_size / 1024u));
    return wait_ready(100);
}

static int w_read(uint32_t addr, void *dst, uint32_t len)
{
    int r;

    if (addr >= s_size || len > s_size - addr)
        return FOTA_E_PARAM;
    sel(1);
    r = cmd_addr(s_addr4 ? CMD_READ4 : CMD_READ, addr);
    if (r == FOTA_OK)
        r = spi(NULL, dst, len);
    sel(0);
    return r;
}

static int w_write(uint32_t addr, const void *src, uint32_t len)
{
    const uint8_t *p = src;

    if (addr >= s_size || len > s_size - addr)
        return FOTA_E_PARAM;
    while (len) {
        uint32_t n = PAGE - (addr % PAGE);
        int r;
        if (n > len)
            n = len;
        simple(CMD_WREN);
        sel(1);
        r = cmd_addr(s_addr4 ? CMD_PP4 : CMD_PP, addr);
        if (r == FOTA_OK)
            r = spi(p, NULL, n);
        sel(0);
        if (r == FOTA_OK)
            r = wait_ready(10);
        if (r != FOTA_OK)
            return FOTA_E_FLASH;
        addr += n;
        p += n;
        len -= n;
    }
    return FOTA_OK;
}

static int w_erase(uint32_t addr)
{
    int r;

    if (addr >= s_size)
        return FOTA_E_PARAM;
    simple(CMD_WREN);
    sel(1);
    r = cmd_addr(s_addr4 ? CMD_SE4 : CMD_SE, addr & ~(SECTOR - 1u));
    sel(0);
    if (r == FOTA_OK)
        r = wait_ready(1000);
    return r == FOTA_OK ? FOTA_OK : FOTA_E_FLASH;
}

static uint32_t w_unit(uint32_t addr, uint32_t *start)
{
    if (addr >= s_size)
        return 0;
    *start = addr & ~(SECTOR - 1u);
    return SECTOR;
}

const fota_storage_t fota_w25q_flash = {
    "w25q",
    w_init,
    w_read,
    w_write,
    w_erase,
    w_unit,
    1,
    0xFFu
};
