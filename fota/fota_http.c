/*
 * stm32-fota - minimal HTTP/1.1 client with Range support.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#include <stdio.h>
#include <string.h>
#include "fota.h"
#include "fota_port.h"
#include "fota_http.h"
#include "net/fota_net.h"

#if !defined(FOTA_BOOTLOADER)

#define RX_SIZE     512u
#define LINE_MAX    256u

typedef struct {
    const fota_net_t *net;
    uint8_t  rx[RX_SIZE];
    uint32_t len;
    uint32_t pos;
} conn_t;

static conn_t s_conn;
static char   s_redirect[sizeof(((fota_url_t *)0)->path) + 80u];

static int lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int prefix_ci(const char *s, const char *p)
{
    while (*p) {
        if (lower((unsigned char)*s++) != lower((unsigned char)*p++))
            return 0;
    }
    return 1;
}

static uint32_t parse_u32(const char *s, const char **end)
{
    uint32_t v = 0;

    while (*s == ' ')
        s++;
    while (*s >= '0' && *s <= '9')
        v = v * 10u + (uint32_t)(*s++ - '0');
    if (end)
        *end = s;
    return v;
}

int fota_url_parse(const char *url, fota_url_t *u)
{
    const char *p = url, *host, *host_end, *path;
    uint32_t n;

    memset(u, 0, sizeof *u);
    if (prefix_ci(p, "http://")) {
        p += 7;
        u->port = 80;
    } else if (prefix_ci(p, "https://")) {
        p += 8;
        u->port = 443;
        u->tls = 1;
    } else {
        return FOTA_E_PARAM;
    }

    host = p;
    while (*p && *p != '/' && *p != ':')
        p++;
    host_end = p;
    if (*p == ':') {
        u->port = (uint16_t)parse_u32(p + 1, &p);
        if (u->port == 0u)
            return FOTA_E_PARAM;
    }
    path = (*p == '/') ? p : "/";

    n = (uint32_t)(host_end - host);
    if (n == 0u || n >= sizeof u->host || strlen(path) >= sizeof u->path)
        return FOTA_E_PARAM;
    memcpy(u->host, host, n);
    strcpy(u->path, path);
    return FOTA_OK;
}

/* ---- buffered reading ------------------------------------------------------- */

static int fill(conn_t *c, uint32_t deadline)
{
    for (;;) {
        uint32_t now = fota_port_millis();
        int r;

        if ((int32_t)(deadline - now) <= 0)
            return FOTA_E_TIMEOUT;
        r = c->net->recv(c->rx, RX_SIZE, deadline - now);
        if (r > 0) {
            c->len = (uint32_t)r;
            c->pos = 0;
            return r;
        }
        if (r < 0)
            return FOTA_E_CLOSED;
    }
}

static int read_line(conn_t *c, char *line, uint32_t max)
{
    uint32_t n = 0, deadline = fota_port_millis() + FOTA_HTTP_TIMEOUT_MS;

    for (;;) {
        uint8_t ch;
        if (c->pos == c->len) {
            int r = fill(c, deadline);
            if (r < 0)
                return r;
        }
        ch = c->rx[c->pos++];
        if (ch == '\n') {
            if (n && line[n - 1u] == '\r')
                n--;
            line[n] = '\0';
            return (int)n;
        }
        if (n + 1u < max)
            line[n++] = (char)ch;     /* longer lines are cut, the rest is dropped */
    }
}

/* ---- request ------------------------------------------------------------------ */

static int send_all(const fota_net_t *net, const char *s, uint32_t n)
{
    return net->send((const uint8_t *)s, n) == FOTA_OK ? FOTA_OK : FOTA_E_CONNECT;
}

static int get_once(const char *url, uint32_t from, uint32_t to,
                    fota_sink_t sink, void *arg, int *redirected)
{
    conn_t *c = &s_conn;
    fota_url_t u;
    char line[LINE_MAX];
    int r, status;
    uint32_t content_len = 0xFFFFFFFFu, range_start = 0xFFFFFFFFu;
    uint32_t want, skip = 0, delivered = 0, deadline;
    int chunked = 0, have_location = 0;

    *redirected = 0;
    r = fota_url_parse(url, &u);
    if (r != FOTA_OK)
        return r;

    c->net = fota_net();
    if (c->net == NULL)
        return FOTA_E_UNSUPPORTED;
    c->len = c->pos = 0;

    r = c->net->open(u.host, u.port, u.tls);
    if (r != FOTA_OK)
        return r == FOTA_E_UNSUPPORTED ? r : FOTA_E_CONNECT;

    {
        static char req[sizeof u.path + sizeof u.host + 200u];
        char port[8] = "";
        int n;

        if (u.port != (u.tls ? 443u : 80u))
            snprintf(port, sizeof port, ":%u", (unsigned)u.port);
        n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\n"
                     "Host: %s%s\r\n"
                     "Range: bytes=%lu-%lu\r\n"
                     "User-Agent: stm32-fota/" FOTA_LIB_VERSION "\r\n"
                     "Accept-Encoding: identity\r\n"
                     "Connection: keep-alive\r\n"
                     "\r\n",
                     u.path, u.host, port, (unsigned long)from, (unsigned long)to);
        if (n <= 0 || (uint32_t)n >= sizeof req) {
            c->net->close();
            return FOTA_E_PARAM;
        }
        r = send_all(c->net, req, (uint32_t)n);
        if (r != FOTA_OK)
            goto out;
    }

    /* status line */
    r = read_line(c, line, sizeof line);
    if (r < 0)
        goto out;
    if (!prefix_ci(line, "HTTP/1.")) {
        r = FOTA_E_HTTP;
        goto out;
    }
    status = (int)parse_u32(line + 8, NULL);

    /* headers */
    for (;;) {
        r = read_line(c, line, sizeof line);
        if (r < 0)
            goto out;
        if (r == 0)
            break;
        if (prefix_ci(line, "content-length:")) {
            content_len = parse_u32(line + 15, NULL);
        } else if (prefix_ci(line, "content-range:")) {
            const char *p = strstr(line, "bytes");
            if (p)
                range_start = parse_u32(p + 5, NULL);
        } else if (prefix_ci(line, "transfer-encoding:")) {
            if (strstr(line, "chunked") || strstr(line, "Chunked"))
                chunked = 1;
        } else if (prefix_ci(line, "location:")) {
            const char *p = line + 9;
            while (*p == ' ')
                p++;
            if (strlen(p) < sizeof s_redirect) {
                strcpy(s_redirect, p);
                have_location = 1;
            }
        }
    }

    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
        r = have_location ? FOTA_OK : FOTA_E_HTTP;
        *redirected = have_location;
        goto out;
    }

    want = to - from + 1u;
    if (status == 206) {
        if (range_start != from) {
            r = FOTA_E_HTTP;
            goto out;
        }
        if (content_len != 0xFFFFFFFFu && content_len < want)
            want = content_len;
    } else if (status == 200) {
        /* server ignored Range: skip what we already have */
        skip = from;
        if (content_len != 0xFFFFFFFFu) {
            if (content_len <= from) {
                r = FOTA_E_HTTP;
                goto out;
            }
            if (content_len - from < want)
                want = content_len - from;
        }
    } else {
        FOTA_LOG("http: status %d\r\n", status);
        r = FOTA_E_HTTP;
        goto out;
    }
    if (chunked) {
        FOTA_LOG("http: chunked transfer not supported, serve the file statically\r\n");
        r = FOTA_E_HTTP;
        goto out;
    }

    /* body */
    deadline = fota_port_millis() + FOTA_HTTP_TIMEOUT_MS;
    while (delivered < want) {
        uint32_t avail;

        if (c->pos == c->len) {
            r = fill(c, deadline);
            if (r < 0)
                goto out;
            deadline = fota_port_millis() + FOTA_HTTP_TIMEOUT_MS;
        }
        avail = c->len - c->pos;
        if (skip) {
            uint32_t n = avail < skip ? avail : skip;
            c->pos += n;
            skip -= n;
            continue;
        }
        if (avail > want - delivered)
            avail = want - delivered;
        r = sink(arg, c->rx + c->pos, avail);
        if (r != FOTA_OK)
            goto out;
        c->pos += avail;
        delivered += avail;
    }
    r = FOTA_OK;

out:
    c->net->close();
    if (r < 0)
        return r;
    return (int)delivered;
}

int fota_http_get(const char *url, uint32_t from, uint32_t to,
                  fota_sink_t sink, void *arg)
{
    static char target[sizeof s_redirect];
    int hops, redirected, r;

    if (url == NULL || to < from || strlen(url) >= sizeof target)
        return FOTA_E_PARAM;
    strcpy(target, url);

    for (hops = 0; hops < 3; hops++) {
        r = get_once(target, from, to, sink, arg, &redirected);
        if (!redirected)
            return r;
        if (s_redirect[0] == '/') {
            /* relative: keep scheme and host of the current target */
            fota_url_t u;
            char base[sizeof target];
            if (fota_url_parse(target, &u) != FOTA_OK)
                return FOTA_E_HTTP;
            snprintf(base, sizeof base, "%s://%s:%u", u.tls ? "https" : "http",
                     u.host, (unsigned)u.port);
            if (strlen(base) + strlen(s_redirect) >= sizeof target)
                return FOTA_E_HTTP;
            strcpy(target, base);
            strcat(target, s_redirect);
        } else {
            strcpy(target, s_redirect);
        }
        FOTA_LOG("http: redirected to %s\r\n", target);
    }
    return FOTA_E_HTTP;
}

#endif /* !FOTA_BOOTLOADER */
