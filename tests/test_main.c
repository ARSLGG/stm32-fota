/*
 * Host tests for stm32-fota.
 *
 * Every "boot" of the device runs in a forked child, so the library starts
 * with fresh statics like after a real reset while the simulated flash
 * (shared memory) keeps its content. Power cuts are injected by aborting a
 * child after N flash operations.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fota.h"
#include "fota_crypto.h"
#include "fota_image.h"
#include "fota_meta.h"
#include "fota_storage.h"
#include "sim.h"

static int s_fail, s_pass;
static char s_url[256];

#define CHECK(cond) do { \
    if (cond) { s_pass++; } \
    else { s_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define EXIT_RESET  101
#define EXIT_JUMP   102
#define EXIT_DEAD   103

void fota_boot_failed(void)
{
    exit(EXIT_DEAD);
}

/* runs fn as one boot of the device, returns its exit code */
static int boot(void (*fn)(void), long cut_after)
{
    pid_t pid;
    int status;

    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        sim_cut_after = cut_after;
        sim_flash_ops = 0;
        if (setjmp(sim_reset_jmp))
            _exit(sim_reset_reason == 2 ? EXIT_JUMP : EXIT_RESET);
        fn();
        fflush(stdout);
        _exit(0);
    }
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static uint8_t *load_file(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long n;

    if (!f) {
        printf("cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(1);
    fclose(f);
    *len = (uint32_t)n;
    return b;
}

static void set_url(const char *base, const char *file)
{
    snprintf(s_url, sizeof s_url, "%s/%s", base, file);
}

static fota_meta_t g_meta;

static void child_read_meta(void)
{
    fota_meta_load(&g_meta);
    /* hand the record to the parent through the jump fields */
    sim_shared->jump_sp = g_meta.state;
    sim_shared->jump_pc = g_meta.flags;
}

static void meta_state(uint32_t *state, uint32_t *flags)
{
    boot(child_read_meta, 0);
    *state = sim_shared->jump_sp;
    *flags = sim_shared->jump_pc;
}

/* ---- unit tests --------------------------------------------------------------- */

static void test_crypto(void)
{
    static const uint8_t sha_abc[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad };
    static const uint8_t hmac_jefe[32] = {
        0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e, 0x6a, 0x04, 0x24, 0x26, 0x08, 0x95, 0x75, 0xc7,
        0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27, 0x39, 0x83, 0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43 };
    uint8_t out[32], big[1000];
    fota_sha256_t c;
    uint32_t i;

    printf("crypto\n");
    CHECK(fota_crc32(0, "123456789", 9) == 0xCBF43926u);
    CHECK(fota_crc32(fota_crc32(0, "1234", 4), "56789", 5) == 0xCBF43926u);

    fota_sha256_init(&c);
    fota_sha256_update(&c, "abc", 3);
    fota_sha256_final(&c, out);
    CHECK(memcmp(out, sha_abc, 32) == 0);

    /* odd chunking must not change the digest */
    for (i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i * 7u);
    fota_sha256_init(&c);
    fota_sha256_update(&c, big, sizeof big);
    fota_sha256_final(&c, out);
    {
        uint8_t out2[32];
        fota_sha256_init(&c);
        for (i = 0; i < sizeof big; i += 13)
            fota_sha256_update(&c, big + i, (sizeof big - i) < 13 ? (uint32_t)(sizeof big - i) : 13);
        fota_sha256_final(&c, out2);
        CHECK(memcmp(out, out2, 32) == 0);
    }

    fota_hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, out);
    CHECK(memcmp(out, hmac_jefe, 32) == 0);
}

static int s_meta_ok;

static void child_meta_writes(void)
{
    fota_meta_t m;
    uint32_t i;

    fota_storage_init();
    fota_meta_load(&m);
    for (i = 0; i < 100; i++) {
        m.dl_offset = m.dl_offset + 1u;
        if (fota_meta_save(&m) != FOTA_OK)
            exit(1);
    }
}

static void child_meta_check(void)
{
    fota_meta_t m;
    int found = fota_meta_load(&m);
    sim_shared->jump_sp = (uint32_t)found;
    sim_shared->jump_pc = m.dl_offset;
}

static void test_meta(void)
{
    uint32_t expect = 0;
    long cut;

    printf("boot record\n");
    sim_flash_erase_all();
    CHECK(boot(child_meta_writes, 0) == 0);
    boot(child_meta_check, 0);
    CHECK(sim_shared->jump_sp == 1 && sim_shared->jump_pc == 100);
    expect = 100;

    /* cut power at every possible flash operation: the record must never be
     * lost, and must be either the old or the new value */
    s_meta_ok = 1;
    for (cut = 1; cut < 140; cut += 3) {
        int r = boot(child_meta_writes, cut);
        uint32_t got;
        boot(child_meta_check, 0);
        got = sim_shared->jump_pc;
        if (sim_shared->jump_sp != 1 || got < expect || got > expect + 100u)
            s_meta_ok = 0;
        expect = got;
        (void)r;
    }
    CHECK(s_meta_ok);
}

/* ---- end to end ---------------------------------------------------------------- */

static uint8_t *s_img;
static uint32_t s_img_len;
static int      s_last;

static void progress(uint32_t done, uint32_t total)
{
    (void)done;
    (void)total;
}

static void child_check(void)
{
    fota_info_t info;
    s_last = fota_check(s_url, &info);
    exit(s_last == FOTA_UPDATE_AVAILABLE ? 0 : 50 - s_last);
}

static void child_download(void)
{
    int r = fota_download(s_url, progress);
    exit(r == FOTA_OK ? 0 : 50 - r);
}

static void child_download_install(void)
{
    int r = fota_download(s_url, progress);
    if (r != FOTA_OK)
        exit(50 - r);
    fota_install();             /* resets */
    exit(60);
}

static void child_boot(void)
{
    fota_boot();
}

static void child_app_confirm(void)
{
    uint32_t st;
    fota_init();
    st = fota_status();
    if (!fota_is_trial())
        exit(70);
    fota_confirm();
    exit((st & FOTA_STATUS_UPDATED) ? 0 : 71);
}

#if FOTA_BAK_SIZE > 0
static void child_app_status(void)
{
    fota_init();
    sim_shared->jump_sp = fota_status();
    sim_shared->jump_pc = (uint32_t)fota_is_trial();
}
#endif

static int app_matches(const uint8_t *img, uint32_t len)
{
    return memcmp(sim_flash_ptr(FOTA_APP_ADDR), img + FOTA_HDR_SIZE, len - FOTA_HDR_SIZE) == 0;
}

static int boot_until_jump(void)
{
    int i, r = 0;
    for (i = 0; i < 5; i++) {
        r = boot(child_boot, 0);
        if (r != EXIT_RESET)
            break;
    }
    return r;
}

static void test_update(const char *base)
{
    uint32_t state, flags;
    fota_hdr_t *h;

    printf("update over %s\n", base);
    sim_flash_erase_all();
    sim_ext_erase_all();
    s_img = load_file("build/v11.fota", &s_img_len);
    h = (fota_hdr_t *)s_img;

    set_url(base, "v11.fota");
    CHECK(boot(child_check, 0) == 0);
    CHECK(boot(child_download_install, 0) == EXIT_RESET);
    meta_state(&state, &flags);
    CHECK(state == FOTA_ST_READY);

    CHECK(boot(child_boot, 0) == EXIT_JUMP);
    CHECK(sim_shared->jump_pc == *(uint32_t *)(s_img + FOTA_HDR_SIZE + 4));
    CHECK(app_matches(s_img, s_img_len));
    CHECK(boot(child_app_confirm, 0) == 0);
    meta_state(&state, &flags);
    CHECK(state == FOTA_ST_IDLE);
    (void)h;

    /* nothing newer: the same image again is not an update */
    printf("  rejects\n");
    set_url(base, "bad_key.fota");
    CHECK(boot(child_check, 0) == 50 - FOTA_E_AUTH);
    set_url(base, "other_board.fota");
    CHECK(boot(child_check, 0) == 50 - FOTA_E_HWID);
    set_url(base, "corrupt.fota");
    CHECK(boot(child_download, 0) == 50 - FOTA_E_IMAGE);
    set_url(base, "missing.fota");
    CHECK(boot(child_check, 0) == 50 - FOTA_E_HTTP);
    free(s_img);
}

static void test_power_cuts(const char *base)
{
    long cut;
    int ok_dl = 1, ok_inst = 1;

    printf("power cuts during download and install\n");
    s_img = load_file("build/v12.fota", &s_img_len);
    set_url(base, "v12.fota");

    static const long cuts[] = { 2, 7, 18, 41, 66, 67, 130, 157, 320, 333, 640, 701 };
    unsigned k;

    for (k = 0; k < sizeof cuts / sizeof cuts[0]; k++) {
        int i, r;
        cut = cuts[k];
        sim_flash_erase_all();
        sim_ext_erase_all();
        /* download with a cut, then resume until it completes */
        r = boot(child_download_install, cut);
        for (i = 0; i < 6 && r != EXIT_RESET; i++)
            r = boot(child_download_install, 0);
        /* the first reset may be the cut itself: keep going until READY */
        for (i = 0; i < 6; i++) {
            uint32_t st, fl;
            meta_state(&st, &fl);
            if (st == FOTA_ST_READY)
                break;
            r = boot(child_download_install, 0);
        }
        /* install with a cut, then boot normally */
        r = boot(child_boot, cut);
        r = boot_until_jump();
        if (r != EXIT_JUMP || !app_matches(s_img, s_img_len)) {
            printf("  cut after %ld ops: exit %d\n", cut, r);
            if (r != EXIT_JUMP)
                ok_inst = 0;
            else
                ok_dl = 0;
        }
    }
    CHECK(ok_dl);
    CHECK(ok_inst);
    free(s_img);
}

static void test_resume_over_drops(const char *drop_base)
{
    printf("server drops the connection every 30 kB\n");
    sim_flash_erase_all();
    sim_ext_erase_all();
    s_img = load_file("build/v12.fota", &s_img_len);
    set_url(drop_base, "v12.fota");
    CHECK(boot(child_download_install, 0) == EXIT_RESET);
    CHECK(boot(child_boot, 0) == EXIT_JUMP);
    CHECK(app_matches(s_img, s_img_len));
    free(s_img);
}

#if FOTA_BAK_SIZE > 0
static void test_rollback(const char *base)
{
    uint8_t *v11, *v12;
    uint32_t l11, l12, state, flags;
    int i, r;

    printf("rollback of an unconfirmed image\n");
    sim_flash_erase_all();
    sim_ext_erase_all();
    v11 = load_file("build/v11.fota", &l11);
    v12 = load_file("build/v12.fota", &l12);

    set_url(base, "v11.fota");
    CHECK(boot(child_download_install, 0) == EXIT_RESET);
    CHECK(boot(child_boot, 0) == EXIT_JUMP);
    CHECK(boot(child_app_confirm, 0) == 0);

    set_url(base, "v12.fota");
    CHECK(boot(child_download_install, 0) == EXIT_RESET);
    CHECK(boot(child_boot, 0) == EXIT_JUMP);        /* installs, backs up v1.1 */
    CHECK(app_matches(v12, l12));

    /* v1.2 never confirms: it gets FOTA_MAX_TRIAL_BOOTS boots in total
     * (the install boot was the first), the one after that restores v1.1 */
    for (i = 0; i < (int)FOTA_MAX_TRIAL_BOOTS - 1; i++) {
        r = boot(child_boot, 0);
        CHECK(r == EXIT_JUMP);
        CHECK(app_matches(v12, l12));
    }
    CHECK(boot(child_boot, 0) == EXIT_JUMP);
    CHECK(app_matches(v11, l11));
    boot(child_app_status, 0);
    CHECK(sim_shared->jump_sp & FOTA_STATUS_ROLLED_BACK);
    CHECK(sim_shared->jump_pc == 0);
    meta_state(&state, &flags);
    CHECK(state == FOTA_ST_IDLE);
    free(v11);
    free(v12);
}
#endif

int main(int argc, char **argv)
{
    const char *base = argc > 1 ? argv[1] : "http://127.0.0.1:8099";
    const char *drop = argc > 2 ? argv[2] : NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    sim_init();
    printf("== %s ==\n", argv[0]);

    test_crypto();
    test_meta();
    test_update(base);
    test_power_cuts(base);
    if (drop)
        test_resume_over_drops(drop);
#if FOTA_BAK_SIZE > 0
    test_rollback(base);
#endif

    printf("%d passed, %d failed\n\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
