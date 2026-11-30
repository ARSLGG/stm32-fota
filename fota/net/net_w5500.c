/*
 * stm32-fota - WIZnet W5500 Ethernet over SPI.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 *
 * Self-contained: register access, TCP client on socket 0, and small DHCP
 * and DNS clients on socket 1. No WIZnet ioLibrary needed.
 */
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_net.h"

#if FOTA_NET == FOTA_NET_W5500

#if !defined(FOTA_W5500_MAC)
#error "fota_config.h: FOTA_W5500_MAC is required for the W5500"
#endif
#if !FOTA_W5500_DHCP && (!defined(FOTA_W5500_IP) || !defined(FOTA_W5500_MASK) || \
                         !defined(FOTA_W5500_GW) || !defined(FOTA_W5500_DNS))
#error "fota_config.h: static IP needs FOTA_W5500_IP, _MASK, _GW and _DNS"
#endif

/* common registers */
#define MR          0x0000u
#define GAR         0x0001u
#define SUBR        0x0005u
#define SHAR        0x0009u
#define SIPR        0x000Fu
#define RTR         0x0019u
#define RCR         0x001Bu
#define PHYCFGR     0x002Eu
#define VERSIONR    0x0039u

/* socket registers */
#define Sn_MR       0x0000u
#define Sn_CR       0x0001u
#define Sn_IR       0x0002u
#define Sn_SR       0x0003u
#define Sn_PORT     0x0004u
#define Sn_DIPR     0x000Cu
#define Sn_DPORT    0x0010u
#define Sn_TX_FSR   0x0020u
#define Sn_TX_WR    0x0024u
#define Sn_RX_RSR   0x0026u
#define Sn_RX_RD    0x0028u

#define CR_OPEN     0x01u
#define CR_CONNECT  0x04u
#define CR_DISCON   0x08u
#define CR_CLOSE    0x10u
#define CR_SEND     0x20u
#define CR_RECV     0x40u

#define IR_CON      0x01u
#define IR_DISCON   0x02u
#define IR_TIMEOUT  0x08u
#define IR_SENDOK   0x10u

#define SR_CLOSED   0x00u
#define SR_INIT     0x13u
#define SR_ESTAB    0x17u
#define SR_CLOSE_WAIT 0x1Cu
#define SR_UDP      0x22u

#define TCP_SOCK    0u
#define UDP_SOCK    1u

#define BSB_COMMON  0x00u
#define BSB_REG(s)  ((uint8_t)((s) * 4u + 1u))
#define BSB_TX(s)   ((uint8_t)((s) * 4u + 2u))
#define BSB_RX(s)   ((uint8_t)((s) * 4u + 3u))

static uint8_t  s_ip[4], s_mask[4], s_gw[4], s_dns[4];
static uint16_t s_local_port = 49152u;

/* ---- SPI frames ------------------------------------------------------------ */

static void sel(int on)
{
    fota_port_pin(FOTA_PIN_W5500_CS, on ? 0 : 1);
}

static void wr(uint16_t addr, uint8_t bsb, const uint8_t *d, uint16_t n)
{
    uint8_t h[3] = { (uint8_t)(addr >> 8), (uint8_t)addr, (uint8_t)((bsb << 3) | 0x04u) };
    sel(1);
    fota_port_spi(FOTA_SPI_W5500, h, NULL, 3);
    fota_port_spi(FOTA_SPI_W5500, d, NULL, n);
    sel(0);
}

static void rd(uint16_t addr, uint8_t bsb, uint8_t *d, uint16_t n)
{
    uint8_t h[3] = { (uint8_t)(addr >> 8), (uint8_t)addr, (uint8_t)(bsb << 3) };
    sel(1);
    fota_port_spi(FOTA_SPI_W5500, h, NULL, 3);
    fota_port_spi(FOTA_SPI_W5500, NULL, d, n);
    sel(0);
}

static void wr8(uint16_t a, uint8_t bsb, uint8_t v) { wr(a, bsb, &v, 1); }

static uint8_t rd8(uint16_t a, uint8_t bsb)
{
    uint8_t v;
    rd(a, bsb, &v, 1);
    return v;
}

static void wr16(uint16_t a, uint8_t bsb, uint16_t v)
{
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    wr(a, bsb, b, 2);
}

/* 16 bit counters can change between the two byte reads: read until stable */
static uint16_t rd16(uint16_t a, uint8_t bsb)
{
    uint16_t v1, v2 = 0;
    uint8_t b[2];
    int i;

    for (i = 0; i < 4; i++) {
        rd(a, bsb, b, 2);
        v1 = (uint16_t)((b[0] << 8) | b[1]);
        if (i && v1 == v2)
            break;
        v2 = v1;
    }
    return v2;
}

static int sock_cmd(uint8_t s, uint8_t cmd)
{
    uint32_t t0 = fota_port_millis();

    wr8(Sn_CR, BSB_REG(s), cmd);
    while (rd8(Sn_CR, BSB_REG(s)) != 0u) {
        if (fota_port_millis() - t0 > 500u)
            return FOTA_E_TIMEOUT;
    }
    return FOTA_OK;
}

static int sock_open(uint8_t s, uint8_t mode, uint16_t port, uint8_t want_sr)
{
    uint32_t t0;

    sock_cmd(s, CR_CLOSE);
    wr8(Sn_IR, BSB_REG(s), 0xFFu);
    wr8(Sn_MR, BSB_REG(s), mode);
    wr16(Sn_PORT, BSB_REG(s), port);
    sock_cmd(s, CR_OPEN);
    t0 = fota_port_millis();
    while (rd8(Sn_SR, BSB_REG(s)) != want_sr) {
        if (fota_port_millis() - t0 > 500u)
            return FOTA_E_LINK;
    }
    return FOTA_OK;
}

static uint16_t next_port(void)
{
    if (++s_local_port < 49152u)
        s_local_port = 49152u;
    return s_local_port;
}

/* copy into the socket TX buffer and send */
static int sock_send(uint8_t s, const uint8_t *d, uint16_t n)
{
    uint32_t t0 = fota_port_millis();
    uint16_t ptr;
    uint8_t ir;

    while (rd16(Sn_TX_FSR, BSB_REG(s)) < n) {
        if (fota_port_millis() - t0 > 5000u)
            return FOTA_E_TIMEOUT;
    }
    ptr = rd16(Sn_TX_WR, BSB_REG(s));
    wr(ptr, BSB_TX(s), d, n);
    wr16(Sn_TX_WR, BSB_REG(s), (uint16_t)(ptr + n));
    sock_cmd(s, CR_SEND);

    for (;;) {
        ir = rd8(Sn_IR, BSB_REG(s));
        if (ir & IR_SENDOK) {
            wr8(Sn_IR, BSB_REG(s), IR_SENDOK);
            return FOTA_OK;
        }
        if (ir & IR_TIMEOUT) {
            wr8(Sn_IR, BSB_REG(s), IR_TIMEOUT);
            return FOTA_E_CONNECT;
        }
        if (fota_port_millis() - t0 > 10000u)
            return FOTA_E_TIMEOUT;
    }
}

static void sock_consume(uint8_t s, uint8_t *dst, uint16_t n, uint16_t *ptr)
{
    if (dst)
        rd(*ptr, BSB_RX(s), dst, n);
    *ptr = (uint16_t)(*ptr + n);
}

/* ---- UDP for DHCP and DNS ----------------------------------------------------- */

static int udp_send(const uint8_t ip[4], uint16_t port, const uint8_t *d, uint16_t n)
{
    wr(Sn_DIPR, BSB_REG(UDP_SOCK), ip, 4);
    wr16(Sn_DPORT, BSB_REG(UDP_SOCK), port);
    return sock_send(UDP_SOCK, d, n);
}

/* one datagram into buf, returns its length or < 0 */
static int udp_recv(uint8_t *buf, uint16_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();
    uint8_t h[8];
    uint16_t ptr, len, take;

    while (rd16(Sn_RX_RSR, BSB_REG(UDP_SOCK)) < 8u) {
        if (fota_port_millis() - t0 > timeout_ms)
            return FOTA_E_TIMEOUT;
        fota_port_idle();
    }
    ptr = rd16(Sn_RX_RD, BSB_REG(UDP_SOCK));
    sock_consume(UDP_SOCK, h, 8, &ptr);         /* ip[4] port[2] len[2] */
    len = (uint16_t)((h[6] << 8) | h[7]);
    take = len < max ? len : max;
    sock_consume(UDP_SOCK, buf, take, &ptr);
    if (len > take)
        sock_consume(UDP_SOCK, NULL, (uint16_t)(len - take), &ptr);
    wr16(Sn_RX_RD, BSB_REG(UDP_SOCK), ptr);
    sock_cmd(UDP_SOCK, CR_RECV);
    return take;
}

/* ---- DHCP ---------------------------------------------------------------------- */

static uint8_t s_pkt[548];

#if FOTA_W5500_DHCP

#define DHCP_DISCOVER 1u
#define DHCP_OFFER    2u
#define DHCP_REQUEST  3u
#define DHCP_ACK      5u

static uint16_t dhcp_build(uint8_t type, uint32_t xid, const uint8_t mac[6],
                           const uint8_t *req_ip, const uint8_t *server)
{
    uint8_t *p = s_pkt, *o;

    memset(s_pkt, 0, sizeof s_pkt);
    p[0] = 1; p[1] = 1; p[2] = 6;
    p[4] = (uint8_t)(xid >> 24); p[5] = (uint8_t)(xid >> 16);
    p[6] = (uint8_t)(xid >> 8);  p[7] = (uint8_t)xid;
    p[10] = 0x80;                                   /* broadcast reply */
    memcpy(p + 28, mac, 6);
    p[236] = 0x63; p[237] = 0x82; p[238] = 0x53; p[239] = 0x63;

    o = p + 240;
    *o++ = 53; *o++ = 1; *o++ = type;
    *o++ = 61; *o++ = 7; *o++ = 1; memcpy(o, mac, 6); o += 6;
    if (req_ip) { *o++ = 50; *o++ = 4; memcpy(o, req_ip, 4); o += 4; }
    if (server) { *o++ = 54; *o++ = 4; memcpy(o, server, 4); o += 4; }
    *o++ = 55; *o++ = 3; *o++ = 1; *o++ = 3; *o++ = 6;
    *o++ = 255;
    return (uint16_t)(o - p);
}

/* returns the DHCP message type, fills yiaddr and options */
static int dhcp_parse(const uint8_t *p, int len, uint32_t xid, uint8_t yi[4], uint8_t server[4])
{
    const uint8_t *o = p + 240, *end = p + len;
    uint32_t rx_xid;
    int type = -1;

    if (len < 244 || p[0] != 2)
        return -1;
    rx_xid = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7];
    if (rx_xid != xid || p[236] != 0x63 || p[237] != 0x82 || p[238] != 0x53 || p[239] != 0x63)
        return -1;
    memcpy(yi, p + 16, 4);

    while (o < end && *o != 255) {
        uint8_t code = *o++, l;
        if (code == 0)
            continue;
        if (o >= end)
            break;
        l = *o++;
        if (o + l > end)
            break;
        switch (code) {
        case 53: type = o[0]; break;
        case 54: if (l >= 4) memcpy(server, o, 4); break;
        case 1:  if (l >= 4) memcpy(s_mask, o, 4); break;
        case 3:  if (l >= 4) memcpy(s_gw, o, 4); break;
        case 6:  if (l >= 4) memcpy(s_dns, o, 4); break;
        default: break;
        }
        o += l;
    }
    return type;
}

static int dhcp(const uint8_t mac[6])
{
    static const uint8_t bcast[4] = { 255, 255, 255, 255 };
    uint8_t yi[4], server[4] = { 0 };
    int attempt;

    for (attempt = 0; attempt < 4; attempt++) {
        uint32_t xid = 0x46415400u ^ fota_port_millis() ^ ((uint32_t)attempt << 16);
        uint32_t t0;
        int len, type = -1;

        if (sock_open(UDP_SOCK, 0x02u, 68, SR_UDP) != FOTA_OK)
            return FOTA_E_LINK;
        udp_send(bcast, 67, s_pkt, dhcp_build(DHCP_DISCOVER, xid, mac, NULL, NULL));

        t0 = fota_port_millis();
        while (type != DHCP_OFFER && fota_port_millis() - t0 < 4000u) {
            len = udp_recv(s_pkt, sizeof s_pkt, 4000);
            if (len > 0)
                type = dhcp_parse(s_pkt, len, xid, yi, server);
        }
        if (type != DHCP_OFFER)
            continue;

        udp_send(bcast, 67, s_pkt, dhcp_build(DHCP_REQUEST, xid, mac, yi, server));
        t0 = fota_port_millis();
        type = -1;
        while (type != DHCP_ACK && fota_port_millis() - t0 < 4000u) {
            len = udp_recv(s_pkt, sizeof s_pkt, 4000);
            if (len > 0)
                type = dhcp_parse(s_pkt, len, xid, yi, server);
        }
        if (type == DHCP_ACK) {
            memcpy(s_ip, yi, 4);
            sock_cmd(UDP_SOCK, CR_CLOSE);
            return FOTA_OK;
        }
    }
    sock_cmd(UDP_SOCK, CR_CLOSE);
    return FOTA_E_LINK;
}

#endif /* FOTA_W5500_DHCP */

/* ---- DNS ---------------------------------------------------------------------- */

static int parse_ip(const char *s, uint8_t ip[4])
{
    int i;

    for (i = 0; i < 4; i++) {
        uint32_t v = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10u + (uint32_t)(*s++ - '0');
            digits++;
        }
        if (digits == 0u || v > 255u)
            return 0;
        ip[i] = (uint8_t)v;
        if (i < 3 && *s++ != '.')
            return 0;
    }
    return *s == '\0';
}

static const uint8_t *skip_name(const uint8_t *p, const uint8_t *end)
{
    while (p < end) {
        if (*p == 0)
            return p + 1;
        if ((*p & 0xC0u) == 0xC0u)
            return p + 2;
        p += *p + 1;
    }
    return end;
}

static int dns_lookup(const char *host, uint8_t ip[4])
{
    static uint8_t query[280];
    uint8_t *p = query, *q;
    const uint8_t *r, *end;
    const char *h = host;
    uint16_t id = (uint16_t)fota_port_millis(), an;
    int len, attempt;

    memset(query, 0, 12);
    p[0] = (uint8_t)(id >> 8); p[1] = (uint8_t)id;
    p[2] = 0x01;                                    /* recursion desired */
    p[5] = 1;                                       /* one question */
    q = p + 12;
    while (*h) {
        const char *dot = strchr(h, '.');
        uint32_t n = dot ? (uint32_t)(dot - h) : (uint32_t)strlen(h);
        if (n == 0u || n > 63u || (uint32_t)(q - p) + n + 6u > sizeof query)
            return FOTA_E_DNS;
        *q++ = (uint8_t)n;
        memcpy(q, h, n);
        q += n;
        h += n;
        if (*h == '.')
            h++;
    }
    *q++ = 0;
    *q++ = 0; *q++ = 1;                             /* type A */
    *q++ = 0; *q++ = 1;                             /* class IN */

    for (attempt = 0; attempt < 3; attempt++) {
        if (sock_open(UDP_SOCK, 0x02u, next_port(), SR_UDP) != FOTA_OK)
            return FOTA_E_LINK;
        udp_send(s_dns, 53, query, (uint16_t)(q - p));
        len = udp_recv(s_pkt, sizeof s_pkt, 3000);
        sock_cmd(UDP_SOCK, CR_CLOSE);
        if (len < 12 || s_pkt[0] != (uint8_t)(id >> 8) || s_pkt[1] != (uint8_t)id)
            continue;               /* lost or a stale answer, ask again */
        if ((s_pkt[3] & 0x0Fu) != 0u)
            return FOTA_E_DNS;
        an = (uint16_t)((s_pkt[6] << 8) | s_pkt[7]);
        end = s_pkt + len;
        r = skip_name(s_pkt + 12, end) + 4;
        while (an-- && r + 10 <= end) {
            uint16_t type, rdlen;
            r = skip_name(r, end);
            if (r + 10 > end)
                break;
            type = (uint16_t)((r[0] << 8) | r[1]);
            rdlen = (uint16_t)((r[8] << 8) | r[9]);
            r += 10;
            if (type == 1u && rdlen == 4u && r + 4 <= end) {
                memcpy(ip, r, 4);
                return FOTA_OK;
            }
            r += rdlen;
        }
        return FOTA_E_DNS;
    }
    return FOTA_E_DNS;
}

/* ---- fota_net_t ------------------------------------------------------------------ */

static int w5500_up(void)
{
    static const uint8_t mac[6] = FOTA_W5500_MAC;
    uint32_t t0;
    uint8_t v;

    fota_port_pin(FOTA_PIN_W5500_CS, 1);
    if (fota_port_has_pin(FOTA_PIN_W5500_RST)) {
        fota_port_pin(FOTA_PIN_W5500_RST, 0);
        fota_port_delay(2);
        fota_port_pin(FOTA_PIN_W5500_RST, 1);
        fota_port_delay(60);
    } else {
        wr8(MR, BSB_COMMON, 0x80u);
        fota_port_delay(10);
    }

    v = rd8(VERSIONR, BSB_COMMON);
    if (v != 0x04u) {
        FOTA_LOG("w5500: version reads 0x%02X, expected 0x04. Check SPI wiring/mode\r\n", v);
        return FOTA_E_LINK;
    }
    wr(SHAR, BSB_COMMON, mac, 6);
    wr16(RTR, BSB_COMMON, 2000);                    /* 200 ms retry time */
    wr8(RCR, BSB_COMMON, 8);

    t0 = fota_port_millis();
    while ((rd8(PHYCFGR, BSB_COMMON) & 0x01u) == 0u) {
        if (fota_port_millis() - t0 > 5000u) {
            FOTA_LOG("w5500: no Ethernet link (cable?)\r\n");
            return FOTA_E_LINK;
        }
        fota_port_delay(50);
    }

#if FOTA_W5500_DHCP
    {
        static const uint8_t zero[4] = { 0, 0, 0, 0 };
        wr(SIPR, BSB_COMMON, zero, 4);
        wr(GAR, BSB_COMMON, zero, 4);
        wr(SUBR, BSB_COMMON, zero, 4);
        if (dhcp(mac) != FOTA_OK) {
            FOTA_LOG("w5500: DHCP failed\r\n");
            return FOTA_E_LINK;
        }
    }
#else
    {
        static const uint8_t ip[4] = FOTA_W5500_IP, mask[4] = FOTA_W5500_MASK;
        static const uint8_t gw[4] = FOTA_W5500_GW, dns[4] = FOTA_W5500_DNS;
        memcpy(s_ip, ip, 4);
        memcpy(s_mask, mask, 4);
        memcpy(s_gw, gw, 4);
        memcpy(s_dns, dns, 4);
    }
#endif
    wr(SIPR, BSB_COMMON, s_ip, 4);
    wr(SUBR, BSB_COMMON, s_mask, 4);
    wr(GAR, BSB_COMMON, s_gw, 4);
    FOTA_LOG("w5500: %u.%u.%u.%u\r\n", s_ip[0], s_ip[1], s_ip[2], s_ip[3]);
    return FOTA_OK;
}

static int w5500_open(const char *host, uint16_t port, int tls)
{
    uint8_t ip[4], sr = SR_CLOSED;
    uint32_t t0;

    if (tls)
        return FOTA_E_UNSUPPORTED;
    if (!parse_ip(host, ip) && dns_lookup(host, ip) != FOTA_OK)
        return FOTA_E_DNS;

    if (sock_open(TCP_SOCK, 0x01u, next_port(), SR_INIT) != FOTA_OK)
        return FOTA_E_CONNECT;
    wr(Sn_DIPR, BSB_REG(TCP_SOCK), ip, 4);
    wr16(Sn_DPORT, BSB_REG(TCP_SOCK), port);
    sock_cmd(TCP_SOCK, CR_CONNECT);

    t0 = fota_port_millis();
    while (fota_port_millis() - t0 < 10000u) {
        sr = rd8(Sn_SR, BSB_REG(TCP_SOCK));
        if (sr == SR_ESTAB)
            return FOTA_OK;
        if (sr == SR_CLOSED || (rd8(Sn_IR, BSB_REG(TCP_SOCK)) & IR_TIMEOUT))
            break;
        fota_port_idle();
    }
    sock_cmd(TCP_SOCK, CR_CLOSE);
    return FOTA_E_CONNECT;
}

static int w5500_send(const uint8_t *data, uint32_t len)
{
    while (len) {
        uint16_t n = len > 1460u ? 1460u : (uint16_t)len;
        int r = sock_send(TCP_SOCK, data, n);
        if (r != FOTA_OK)
            return r;
        data += n;
        len -= n;
    }
    return FOTA_OK;
}

static int w5500_recv(uint8_t *buf, uint32_t max, uint32_t timeout_ms)
{
    uint32_t t0 = fota_port_millis();

    for (;;) {
        uint16_t avail = rd16(Sn_RX_RSR, BSB_REG(TCP_SOCK));
        if (avail) {
            uint16_t n = avail < max ? avail : (uint16_t)max;
            uint16_t ptr = rd16(Sn_RX_RD, BSB_REG(TCP_SOCK));
            sock_consume(TCP_SOCK, buf, n, &ptr);
            wr16(Sn_RX_RD, BSB_REG(TCP_SOCK), ptr);
            sock_cmd(TCP_SOCK, CR_RECV);
            return n;
        }
        {
            uint8_t sr = rd8(Sn_SR, BSB_REG(TCP_SOCK));
            if (sr != SR_ESTAB)
                return FOTA_E_CLOSED;   /* CLOSE_WAIT with an empty buffer, or gone */
        }
        if (fota_port_millis() - t0 >= timeout_ms)
            return 0;
        fota_port_idle();
    }
}

static void w5500_close(void)
{
    uint32_t t0 = fota_port_millis();

    sock_cmd(TCP_SOCK, CR_DISCON);
    while (rd8(Sn_SR, BSB_REG(TCP_SOCK)) != SR_CLOSED && fota_port_millis() - t0 < 1000u)
        fota_port_idle();
    sock_cmd(TCP_SOCK, CR_CLOSE);
}

static void w5500_down(void)
{
}

static const fota_net_t s_net = {
    "w5500", w5500_up, w5500_open, w5500_send, w5500_recv, w5500_close, w5500_down
};

const fota_net_t *fota_net(void)
{
    return &s_net;
}

#endif
