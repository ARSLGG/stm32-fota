/*
 * stm32-fota - AT command engine shared by the cellular and ESP-AT drivers.
 * Copyright (c) 2026 Muharrem Arslan. MIT License.
 */
#ifndef FOTA_AT_H
#define FOTA_AT_H

#include <stdint.h>

#define AT_LINE_MAX     160u

/* results of at_wait() style calls */
#define AT_OK           0
#define AT_ERROR       (-1)
#define AT_TIMEOUT     (-2)

typedef void (*at_urc_t)(const char *line);

void at_init(at_urc_t urc);         /* clears the buffer, starts UART reception */
void at_flush(void);
void at_write(const void *data, uint32_t len);
void at_puts(const char *s);
/* formats a command, appends CR and sends it without waiting for an answer */
void at_sendf(const char *fmt, ...);

/* Sends the formatted command plus CR and waits for OK / ERROR.
 * If prefix is given, the first line starting with it is copied to resp. */
int  at_cmd(uint32_t timeout, const char *fmt, ...);
int  at_query(char *resp, uint32_t resp_len, const char *prefix,
              uint32_t timeout, const char *fmt, ...);

/* Waits for a line that starts with one of the given strings. Returns its
 * index (0..n-1), AT_ERROR if the module reports ERROR, AT_TIMEOUT.
 * The matching line is copied to line if not NULL. */
int  at_wait(char *line, uint32_t line_len, uint32_t timeout, int n, ...);

/* Waits for the '>' send prompt. */
int  at_prompt(uint32_t timeout);

/* Consumes input until `prefix` has been read at the start of a line and
 * stops right after it (used when binary data follows on the same line). */
int  at_expect(const char *prefix, uint32_t timeout);

int  at_getc(uint32_t timeout);
int  at_read(uint8_t *dst, uint32_t len, uint32_t timeout);
int  at_readline(char *line, uint32_t max, uint32_t timeout);

/* Copies s into dst with " and \ escaped, for SSIDs and passwords. */
void at_escape(char *dst, uint32_t dst_len, const char *s);

/* ---- helpers for cellular modules ---------------------------------------- */

/* Talks to the module, pulsing PWRKEY if it does not answer.
 * pulse_ms: PWRKEY low time, boot_ms: how long it may take to answer. */
int  modem_power_on(uint32_t pulse_ms, uint32_t boot_ms);
int  modem_sync(uint32_t timeout);
int  modem_sim_ready(void);
/* waits for CREG/CGREG/CEREG home or roaming */
int  modem_registered(uint32_t timeout);

#endif /* FOTA_AT_H */
