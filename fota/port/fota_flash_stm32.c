/*
 * stm32-fota - internal flash driver for STM32 (HAL based).
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Families:
 *   page erase    F0 F1 F3 (halfword)   L0 L1 (word, erased = 0x00)
 *                 G0 G4 L4 WB (doubleword)
 *   sector erase  F2 F4 F7 (word)       H7 (flash word, 256 or 128 bit)
 */
#include "fota.h"

#if defined(USE_HAL_DRIVER)

#include <string.h>
#include "fota_storage.h"

/* ---- geometry ---------------------------------------------------------------- */

#if defined(STM32F2) || defined(STM32F4) || defined(STM32F7)

#define PROG_SIZE   4u
#define BLANK       0xFFu
#if defined(STM32F7) && !(defined(STM32F722xx) || defined(STM32F723xx) || \
                           defined(STM32F730xx) || defined(STM32F732xx) || defined(STM32F733xx))
static const uint16_t sector_kb[12] = { 32, 32, 32, 32, 128, 256, 256, 256, 256, 256, 256, 256 };
#else
static const uint16_t sector_kb[12] = { 16, 16, 16, 16, 64, 128, 128, 128, 128, 128, 128, 128 };
#endif
#if defined(FLASH_SECTOR_23)
#define BANK2_OFFSET 0x00100000u    /* 2 MB parts: second bank at 0x08100000 */
#endif

/* sector number and start for addr, 0 size if outside the table */
static uint32_t sector_of(uint32_t addr, uint32_t *start, uint32_t *index)
{
    uint32_t off = addr - FLASH_BASE, base = FLASH_BASE, first = 0, i, acc = 0;

    if (addr < FLASH_BASE)
        return 0;
#if defined(BANK2_OFFSET)
    if (off >= BANK2_OFFSET) {
        off -= BANK2_OFFSET;
        base += BANK2_OFFSET;
        first = 12;
    }
#endif
    for (i = 0; i < 12u; i++) {
        uint32_t size = (uint32_t)sector_kb[i] * 1024u;
        if (off < acc + size) {
            *start = base + acc;
            *index = first + i;
            return size;
        }
        acc += size;
    }
    return 0;
}

static uint32_t flash_unit(uint32_t addr, uint32_t *start)
{
    uint32_t index;
    return sector_of(addr, start, &index);
}

static int erase_unit(uint32_t addr)
{
    FLASH_EraseInitTypeDef e;
    uint32_t start, index, err = 0;

    if (sector_of(addr, &start, &index) == 0u)
        return FOTA_E_PARAM;
    memset(&e, 0, sizeof e);
    e.TypeErase = FLASH_TYPEERASE_SECTORS;
    e.Sector = index;
    e.NbSectors = 1;
    e.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    return HAL_FLASHEx_Erase(&e, &err) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

static int program(uint32_t addr, const uint8_t *src)
{
    uint32_t w;
    memcpy(&w, src, 4);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, addr, w) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

#elif defined(STM32H7)

#define PROG_SIZE   (FLASH_NB_32BITWORD_IN_FLASHWORD * 4u)
#define BLANK       0xFFu

static uint32_t flash_unit(uint32_t addr, uint32_t *start)
{
    if (addr < FLASH_BASE)
        return 0;
    *start = addr - ((addr - FLASH_BASE) % FLASH_SECTOR_SIZE);
    return FLASH_SECTOR_SIZE;
}

static int erase_unit(uint32_t addr)
{
    FLASH_EraseInitTypeDef e;
    uint32_t err = 0;

    memset(&e, 0, sizeof e);
    e.TypeErase = FLASH_TYPEERASE_SECTORS;
    e.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    e.NbSectors = 1;
#if defined(DUAL_BANK)
    if (addr >= FLASH_BANK2_BASE) {
        e.Banks = FLASH_BANK_2;
        e.Sector = (addr - FLASH_BANK2_BASE) / FLASH_SECTOR_SIZE;
    } else
#endif
    {
        e.Banks = FLASH_BANK_1;
        e.Sector = (addr - FLASH_BANK1_BASE) / FLASH_SECTOR_SIZE;
    }
    return HAL_FLASHEx_Erase(&e, &err) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

static int program(uint32_t addr, const uint8_t *src)
{
    uint32_t w[FLASH_NB_32BITWORD_IN_FLASHWORD];
    memcpy(w, src, sizeof w);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, addr, (uint32_t)(uintptr_t)w) == HAL_OK
           ? FOTA_OK : FOTA_E_FLASH;
}

#elif defined(STM32F0) || defined(STM32F1) || defined(STM32F3) || \
      defined(STM32L0) || defined(STM32L1)

#if defined(STM32L0) || defined(STM32L1)
#define PROG_SIZE   4u
#define BLANK       0x00u
#else
#define PROG_SIZE   2u
#define BLANK       0xFFu
#endif

static uint32_t flash_unit(uint32_t addr, uint32_t *start)
{
    if (addr < FLASH_BASE)
        return 0;
    *start = addr - ((addr - FLASH_BASE) % FLASH_PAGE_SIZE);
    return FLASH_PAGE_SIZE;
}

static int erase_unit(uint32_t addr)
{
    FLASH_EraseInitTypeDef e;
    uint32_t err = 0;

    memset(&e, 0, sizeof e);
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.PageAddress = addr;
    e.NbPages = 1;
    return HAL_FLASHEx_Erase(&e, &err) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

static int program(uint32_t addr, const uint8_t *src)
{
#if PROG_SIZE == 4u
    uint32_t w;
    memcpy(&w, src, 4);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, addr, w) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
#else
    uint16_t hw;
    memcpy(&hw, src, 2);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, addr, hw) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
#endif
}

#elif defined(STM32G0) || defined(STM32G4) || defined(STM32L4) || defined(STM32WB)

#define PROG_SIZE   8u
#define BLANK       0xFFu

static uint32_t flash_unit(uint32_t addr, uint32_t *start)
{
    if (addr < FLASH_BASE)
        return 0;
    *start = addr - ((addr - FLASH_BASE) % FLASH_PAGE_SIZE);
    return FLASH_PAGE_SIZE;
}

static int erase_unit(uint32_t addr)
{
    FLASH_EraseInitTypeDef e;
    uint32_t err = 0, off = addr - FLASH_BASE;

    memset(&e, 0, sizeof e);
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.NbPages = 1;
#if defined(FLASH_BANK_2) && defined(FLASH_BANK_SIZE)
    if (off >= FLASH_BANK_SIZE) {
        e.Banks = FLASH_BANK_2;
        off -= FLASH_BANK_SIZE;
    } else {
        e.Banks = FLASH_BANK_1;
    }
#elif defined(STM32L4) || defined(STM32G4)
    e.Banks = FLASH_BANK_1;
#endif
    e.Page = off / FLASH_PAGE_SIZE;
    return HAL_FLASHEx_Erase(&e, &err) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

static int program(uint32_t addr, const uint8_t *src)
{
    uint64_t dw;
    memcpy(&dw, src, 8);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr, dw) == HAL_OK ? FOTA_OK : FOTA_E_FLASH;
}

#else
#error "stm32-fota: this STM32 family is not supported yet (see docs/porting.md)"
#endif

/* ---- common ------------------------------------------------------------------- */

static void clear_errors(void)
{
#if defined(FLASH_FLAG_ALL_ERRORS)
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
#elif defined(FLASH_FLAG_ALL_ERRORS_BANK1)
    __HAL_FLASH_CLEAR_FLAG_BANK1(FLASH_FLAG_ALL_ERRORS_BANK1);
#if defined(DUAL_BANK)
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);
#endif
#elif defined(FLASH_FLAG_PGSERR)
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                           FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);
#elif defined(FLASH_FLAG_PGERR)
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);
#endif
}

static void cache_sync(uint32_t addr, uint32_t len)
{
#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    if (SCB->CCR & SCB_CCR_DC_Msk)
        SCB_InvalidateDCache_by_Addr((void *)(addr & ~31u), (int32_t)(len + 64u));
#else
    (void)addr;
    (void)len;
#endif
}

static int st_init(void)
{
    return FOTA_OK;
}

static int st_read(uint32_t addr, void *dst, uint32_t len)
{
    memcpy(dst, (const void *)(uintptr_t)addr, len);
    return FOTA_OK;
}

static int st_write(uint32_t addr, const void *src, uint32_t len)
{
    const uint8_t *p = src;
    uint32_t off;
    int r = FOTA_OK;

    if ((addr % PROG_SIZE) || (len % PROG_SIZE))
        return FOTA_E_PARAM;
    HAL_FLASH_Unlock();
    clear_errors();
    for (off = 0; off < len && r == FOTA_OK; off += PROG_SIZE)
        r = program(addr + off, p + off);
    HAL_FLASH_Lock();
    cache_sync(addr, len);
    return r;
}

static int st_erase(uint32_t addr)
{
    uint32_t start, size = flash_unit(addr, &start);
    int r;

    if (size == 0u)
        return FOTA_E_PARAM;
    HAL_FLASH_Unlock();
    clear_errors();
    r = erase_unit(start);
    HAL_FLASH_Lock();
    cache_sync(start, size);
    return r;
}

const fota_storage_t fota_internal_flash = {
    "internal",
    st_init,
    st_read,
    st_write,
    st_erase,
    flash_unit,
    PROG_SIZE,
    BLANK
};

#endif /* USE_HAL_DRIVER */
