/* Host simulation of the hardware under stm32-fota. */
#ifndef SIM_H
#define SIM_H

#include <setjmp.h>
#include <stdint.h>

extern jmp_buf  sim_reset_jmp;      /* longjmp target for resets and jumps */
extern int      sim_reset_reason;   /* 1 = reset, 2 = jumped to the application */

/* shared between the test runner and the forked "boots" */
typedef struct {
    uint32_t jump_sp, jump_pc;
} sim_shared_t;
extern sim_shared_t *sim_shared;

/* power cut after this many flash operations (0 = never) */
extern long     sim_cut_after;
extern long     sim_flash_ops;

void     sim_init(void);
void     sim_flash_erase_all(void);
uint8_t *sim_flash_ptr(uint32_t addr);
uint8_t *sim_ext_ptr(uint32_t addr);
void     sim_ext_erase_all(void);

/* used by the posix transport and the fake modems */
int      sim_tcp_connect(const char *host, uint16_t port);

/* fake modem selection at run time is fixed by FOTA_NET at build time */
void     fake_modem_rx(const uint8_t *data, uint32_t len);
void     fake_modem_reset(void);

#endif
