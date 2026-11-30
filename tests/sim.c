/*
 * Host simulation: STM32F4-like internal flash, a SPI NOR chip behind the
 * W25Q driver, the port hooks and a POSIX TCP transport.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "fota.h"
#include "fota_port.h"
#include "fota_storage.h"
#include "net/fota_net.h"
#include "sim.h"

jmp_buf       sim_reset_jmp;
int           sim_reset_reason;
sim_shared_t *sim_shared;
long          sim_cut_after;
long          sim_flash_ops;

static void power_cut_point(void)
{
    sim_flash_ops++;
    if (sim_cut_after && sim_flash_ops >= sim_cut_after) {
        sim_cut_after = 0;
        sim_reset_reason = 1;
        longjmp(sim_reset_jmp, 1);
    }
}

/* ---- internal flash: 0x08000000, 1 MB, F4 sector map ------------------------ */

#define FLASH_BASE_ 0x08000000u
#define FLASH_SIZE_ (1024u * 1024u)
#define EXT_SIZE    (2u * 1024u * 1024u)

/* flash lives in shared memory so it survives the forked "boots" */
static uint8_t *s_flash;
static uint8_t *s_ext;
static const uint32_t s_sector_kb[12] = { 16, 16, 16, 16, 64, 128, 128, 128, 128, 128, 128, 128 };

void sim_init(void)
{
    uint8_t *p = mmap(NULL, FLASH_SIZE_ + EXT_SIZE + 4096u, PROT_READ | PROT_WRITE,
                      MAP_SHARED | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        exit(1);
    }
    s_flash = p;
    s_ext = p + FLASH_SIZE_;
    sim_shared = (sim_shared_t *)(p + FLASH_SIZE_ + EXT_SIZE);
    memset(s_flash, 0xFF, FLASH_SIZE_);
    memset(s_ext, 0xFF, EXT_SIZE);
}

uint8_t *sim_flash_ptr(uint32_t addr) { return &s_flash[addr - FLASH_BASE_]; }

void sim_flash_erase_all(void)
{
    memset(s_flash, 0xFF, FLASH_SIZE_);
}

static uint32_t f_unit(uint32_t addr, uint32_t *start)
{
    uint32_t off, acc = 0, i;

    if (addr < FLASH_BASE_ || addr >= FLASH_BASE_ + FLASH_SIZE_)
        return 0;
    off = addr - FLASH_BASE_;
    for (i = 0; i < 12; i++) {
        uint32_t size = s_sector_kb[i] * 1024u;
        if (off < acc + size) {
            *start = FLASH_BASE_ + acc;
            return size;
        }
        acc += size;
    }
    return 0;
}

static int f_init(void) { return FOTA_OK; }

static int f_read(uint32_t addr, void *dst, uint32_t len)
{
    if (addr < FLASH_BASE_ || addr + len > FLASH_BASE_ + FLASH_SIZE_)
        return FOTA_E_PARAM;
    memcpy(dst, sim_flash_ptr(addr), len);
    return FOTA_OK;
}

static int f_write(uint32_t addr, const void *src, uint32_t len)
{
    const uint8_t *p = src;
    uint32_t i;

    if ((addr % 4u) || (len % 4u) || addr < FLASH_BASE_ || addr + len > FLASH_BASE_ + FLASH_SIZE_) {
        fprintf(stderr, "sim: misaligned or out of range write at %08X len %u\n", addr, len);
        return FOTA_E_PARAM;
    }
    for (i = 0; i < len; i += 4) {
        uint8_t *d = sim_flash_ptr(addr + i);
        if (d[0] != 0xFF || d[1] != 0xFF || d[2] != 0xFF || d[3] != 0xFF) {
            fprintf(stderr, "sim: programming a word that is not erased at %08X\n", addr + i);
            return FOTA_E_FLASH;
        }
        /* even cut counts land in the middle of a write and leave the first
         * half of the block programmed, odd ones fall between two writes */
        if (sim_cut_after && (sim_cut_after % 2) == 0 &&
            sim_flash_ops + 1 >= sim_cut_after && i >= len / 2u)
            power_cut_point();
        memcpy(d, p + i, 4);
    }
    power_cut_point();
    return FOTA_OK;
}

static int f_erase(uint32_t addr)
{
    uint32_t start, size = f_unit(addr, &start);

    if (size == 0u || start != addr)
        return FOTA_E_PARAM;
    power_cut_point();
    memset(sim_flash_ptr(start), 0xFF, size);
    return FOTA_OK;
}

const fota_storage_t fota_internal_flash = {
    "sim-internal", f_init, f_read, f_write, f_erase, f_unit, 4, 0xFF
};

/* ---- SPI NOR chip (2 MB, W25Q16 id) on the W25Q bus --------------------------- */

static int      s_cs_low;
static uint8_t  s_cmd;
static uint32_t s_addr, s_hdr;
static int      s_wel;

uint8_t *sim_ext_ptr(uint32_t addr) { return &s_ext[addr]; }
void sim_ext_erase_all(void) { memset(s_ext, 0xFF, EXT_SIZE); }

static void ext_frame_end(void)
{
    if (s_cmd == 0x20 && s_hdr >= 4 && s_wel) {
        power_cut_point();
        memset(&s_ext[s_addr & ~0xFFFu & (EXT_SIZE - 1u)], 0xFF, 4096);
    }
    if (s_cmd == 0x02)
        power_cut_point();
    if (s_cmd == 0x02 || s_cmd == 0x20)
        s_wel = 0;
}

static uint8_t ext_byte(uint8_t in)
{
    uint8_t out = 0xFF;

    if (s_hdr == 0) {
        s_cmd = in;
        s_hdr = 1;
        if (in == 0x06)
            s_wel = 1;
        return out;
    }
    switch (s_cmd) {
    case 0x9F: {
        static const uint8_t id[3] = { 0xEF, 0x40, 0x15 };
        out = s_hdr <= 3 ? id[s_hdr - 1] : 0xFF;
        s_hdr++;
        return out;
    }
    case 0x05:
        return 0x00;            /* never busy */
    case 0x03:
    case 0x02:
    case 0x20:
        if (s_hdr < 4) {
            s_addr = (s_addr << 8) | in;
            s_hdr++;
            return out;
        }
        if (s_cmd == 0x03) {
            out = s_ext[s_addr % EXT_SIZE];
            s_addr++;
        } else if (s_cmd == 0x02 && s_wel) {
            /* page program wraps inside the 256 byte page */
            uint32_t a = (s_addr & ~0xFFu) | ((s_addr + (s_hdr - 4)) & 0xFFu);
            s_ext[a % EXT_SIZE] &= in;
            s_hdr++;
        }
        return out;
    default:
        return out;
    }
}

int fota_port_spi(int bus, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    uint32_t i;

    if (bus != FOTA_SPI_W25Q || !s_cs_low)
        return FOTA_E_PARAM;
    for (i = 0; i < len; i++) {
        uint8_t o = ext_byte(tx ? tx[i] : 0xFF);
        if (rx)
            rx[i] = o;
    }
    return FOTA_OK;
}

/* ---- port hooks ------------------------------------------------------------------ */

uint32_t fota_port_millis(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

void fota_port_delay(uint32_t ms)
{
    /* bench runs do not need the real wait times of a modem */
    usleep((useconds_t)(ms > 20u ? 20u : ms) * 1000u);
}

void fota_port_idle(void)
{
    usleep(200);
}

void fota_port_reset(void)
{
    sim_reset_reason = 1;
    longjmp(sim_reset_jmp, 1);
}

int fota_port_has_pin(int pin)
{
    return pin == FOTA_PIN_W25Q_CS;
}

void fota_port_pin(int pin, int level)
{
    if (pin != FOTA_PIN_W25Q_CS)
        return;
    if (!level && !s_cs_low) {
        s_cs_low = 1;
        s_hdr = 0;
        s_addr = 0;
    } else if (level && s_cs_low) {
        s_cs_low = 0;
        ext_frame_end();
    }
}

void fota_port_uart_start(void)
{
    fake_modem_reset();
}

void fota_port_uart_write(const uint8_t *data, uint32_t len)
{
    fake_modem_rx(data, len);
}

void fota_port_iwdg_start(uint32_t timeout_ms)
{
    (void)timeout_ms;
}

void fota_port_jump(uint32_t sp, uint32_t pc)
{
    sim_shared->jump_sp = sp;
    sim_shared->jump_pc = pc;
    sim_reset_reason = 2;
    longjmp(sim_reset_jmp, 1);
}

/* ---- TCP ---------------------------------------------------------------------------- */

int sim_tcp_connect(const char *host, uint16_t port)
{
    struct addrinfo hints, *res;
    char p[8];
    int fd;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(p, sizeof p, "%u", port);
    if (getaddrinfo(host, p, &hints, &res) != 0)
        return -1;
    fd = socket(res->ai_family, res->ai_socktype, 0);
    if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

#if FOTA_NET == FOTA_NET_NONE

static int s_fd = -1;

static int px_up(void) { return FOTA_OK; }

static int px_open(const char *host, uint16_t port, int tls)
{
    if (tls)
        return FOTA_E_UNSUPPORTED;
    s_fd = sim_tcp_connect(host, port);
    return s_fd >= 0 ? FOTA_OK : FOTA_E_CONNECT;
}

static int px_send(const uint8_t *d, uint32_t n)
{
    while (n) {
        ssize_t r = send(s_fd, d, n, 0);
        if (r <= 0)
            return FOTA_E_CONNECT;
        d += r;
        n -= (uint32_t)r;
    }
    return FOTA_OK;
}

static int px_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    struct pollfd pfd = { s_fd, POLLIN, 0 };
    ssize_t r;
    int pr = poll(&pfd, 1, (int)timeout_ms);

    if (pr == 0)
        return 0;
    if (pr < 0)
        return FOTA_E_CLOSED;
    /* small reads on purpose: exercise the HTTP parser across chunk borders */
    r = recv(s_fd, buf, max > 333u ? 333u : max, 0);
    return r > 0 ? (int)r : FOTA_E_CLOSED;
}

static void px_close(void)
{
    if (s_fd >= 0)
        close(s_fd);
    s_fd = -1;
}

static void px_down(void) { }

static const fota_net_t s_posix = { "posix", px_up, px_open, px_send, px_recv, px_close, px_down };

const fota_net_t *fota_net(void) { return &s_posix; }

void fake_modem_rx(const uint8_t *data, uint32_t len) { (void)data; (void)len; }
void fake_modem_reset(void) { }

#endif
