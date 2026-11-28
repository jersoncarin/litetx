/* Deterministic mutational fuzzer for the MSP and CRSF RX paths: no sanitizer error, hang or bad reply allowed.
 * Usage: test_fuzz [seed] [iterations] */
#include "litetx_core.h"
#include "test_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#define MAXCAT 32 /* findings table size */
/* avoid_wrap(): byte i of the MSP RX buffer followed by the new chunk */
#define AT(i)  ((i) < bl ? &c->msp_rx_buf[(i)] : &chunk[(i) - bl])
/* for the recovery checks after fuzzing */
#define CHECK(cond, msg)                \
    do {                                \
        if (cond)                       \
            g_pass++;                   \
        else {                          \
            printf("  FAIL %s\n", msg); \
            g_fail++;                   \
        }                               \
    } while (0)

extern void __sanitizer_set_death_callback(void (*cb)(void)) __attribute__((weak));

/* Random numbers */
static uint64_t g_rng;
static uint64_t rnd(void)
{
    g_rng ^= g_rng >> 12;
    g_rng ^= g_rng << 25;
    g_rng ^= g_rng >> 27;
    return g_rng * 2685821657736338717ULL;
}
static uint32_t rn(uint32_t n)
{
    return n ? (uint32_t)(rnd() % n) : 0;
}

/* Crash context */
static uint8_t g_cur[8192];
static uint32_t g_cur_len;
static const char *g_cur_what = "init";
static uint64_t g_iter;
static void dump_cur(void)
{
    fprintf(stderr, "\n=== CRASH CONTEXT iter=%llu what=%s len=%u\nHEX: ", (unsigned long long)g_iter, g_cur_what,
            g_cur_len);
    for (uint32_t i = 0; i < g_cur_len && i < 600; i++) fprintf(stderr, "%02x", g_cur[i]);
    fprintf(stderr, "%s\n", g_cur_len > 600 ? "..." : "");
}
static void on_alarm(int s)
{
    (void)s;
    fprintf(stderr, "\n*** HANG (>5s in one call) ***\n");
    dump_cur();
    _exit(77);
}
static void set_cur(const char *what, const uint8_t *b, uint32_t n)
{
    g_cur_what = what;
    if (n > sizeof(g_cur)) n = sizeof(g_cur);
    memcpy(g_cur, b, n);
    g_cur_len = n;
}

/* Findings */
static struct {
    const char *name;
    uint64_t count;
    uint8_t ex[300];
    uint32_t exlen;
} g_cat[MAXCAT];
static int g_ncat;
static void finding(const char *name, const uint8_t *ex, uint32_t exlen)
{
    int i;
    for (i = 0; i < g_ncat; i++)
        if (strcmp(g_cat[i].name, name) == 0) break;
    if (i == g_ncat) {
        if (g_ncat == MAXCAT) return;
        g_cat[i].name = name;
        g_ncat++;
        if (exlen > sizeof(g_cat[i].ex)) exlen = sizeof(g_cat[i].ex);
        memcpy(g_cat[i].ex, ex, exlen);
        g_cat[i].exlen = exlen;
    }
    g_cat[i].count++;
}

/* Frame builders */
static uint16_t v2(uint8_t *o, uint16_t cmd, const uint8_t *p, uint16_t n)
{
    return ltx_msp2_build_frame('<', cmd, p, n, o);
}
static uint16_t v1(uint8_t *o, uint8_t cmd, const uint8_t *p, uint8_t n)
{
    o[0] = '$';
    o[1] = 'M';
    o[2] = '<';
    o[3] = n;
    o[4] = cmd;
    uint8_t x = n ^ cmd;
    for (uint8_t i = 0; i < n; i++) {
        o[5 + i] = p[i];
        x ^= p[i];
    }
    o[5 + n] = x;
    return (uint16_t)(6 + n);
}
static uint16_t crsf(uint8_t *o, uint8_t type, const uint8_t *p, uint8_t n)
{
    o[0] = 0xEA;
    o[1] = (uint8_t)(n + 2);
    o[2] = type;
    memcpy(&o[3], p, n);
    o[3 + n] = ltx_crc8_d5(&o[2], (uint32_t)(n + 1));
    return (uint16_t)(n + 4);
}
/* recompute MSP checksum / CRSF crc in place according to (possibly mutated) header */
static void fix_msp(uint8_t *b, uint32_t n)
{
    if (n >= 9 && b[0] == '$' && b[1] == 'X') {
        uint32_t pl = b[6] | (b[7] << 8);
        if (9 + pl <= n) b[8 + pl] = ltx_crc8_d5(&b[3], 5 + pl);
    } else if (n >= 6 && b[0] == '$' && b[1] == 'M') {
        uint32_t pl = b[3];
        if (6 + pl <= n) {
            uint8_t x = b[3] ^ b[4];
            for (uint32_t i = 0; i < pl; i++) x ^= b[5 + i];
            b[5 + pl] = x;
        }
    }
}
static void fix_crsf(uint8_t *b, uint32_t n)
{
    if (n >= 4) {
        uint32_t fl = b[1];
        if (fl >= 2 && fl + 2 <= n) b[fl + 1] = ltx_crc8_d5(&b[2], fl - 1);
    }
}

typedef struct {
    uint8_t b[2300];
    uint16_t n;
} seed_t;
static seed_t g_msp_seeds[160];
static int g_nmsp;
static seed_t g_crsf_seeds[64];
static int g_ncrsf;
static uint32_t g_cmd_seen[0x10000 / 32];

static void add_msp(uint8_t *b, uint16_t n)
{
    if (g_nmsp < 160) {
        memcpy(g_msp_seeds[g_nmsp].b, b, n);
        g_msp_seeds[g_nmsp++].n = n;
    }
}
static void add_crsf(uint8_t *b, uint16_t n)
{
    if (g_ncrsf < 64) {
        memcpy(g_crsf_seeds[g_ncrsf].b, b, n);
        g_crsf_seeds[g_ncrsf++].n = n;
    }
}

static uint16_t sel_param(uint8_t *p, uint8_t orig, uint8_t fid, uint8_t chunks, const char *name, const char *opts,
                          uint8_t val, const char *unit)
{
    uint16_t i = 0;
    p[i++] = 0xEA;
    p[i++] = orig;
    p[i++] = fid;
    p[i++] = chunks;
    p[i++] = 0;
    p[i++] = CRSF_PARAM_SELECTION;
    size_t l = strlen(name) + 1;
    memcpy(&p[i], name, l);
    i += l;
    l = strlen(opts) + 1;
    memcpy(&p[i], opts, l);
    i += l;
    p[i++] = val;
    p[i++] = 0;
    p[i++] = 9;
    p[i++] = 0;
    l = strlen(unit) + 1;
    memcpy(&p[i], unit, l);
    i += l;
    return i;
}

static void build_seeds(ltx_core_t *c)
{
    uint8_t f[2300], p[2300];
    static const uint16_t v2cmds[] = { MSP_API_VERSION,
                                       MSP_FC_VARIANT,
                                       MSP_FC_VERSION,
                                       MSP_BOARD_INFO,
                                       MSP_NAME,
                                       MSP_RC,
                                       MSP_ANALOG,
                                       MSP2_LTX_STATUS,
                                       MSP2_LTX_GET_GLOBAL,
                                       MSP2_LTX_GET_MODEL_LIST,
                                       MSP2_LTX_ELRS_LUA_READ,
                                       MSP2_LTX_SAVE_FLASH,
                                       MSP2_LTX_SIM_CONTROL,
                                       0x0000,
                                       0xFFFF,
                                       0x4C00,
                                       0x4C12,
                                       0x1001 };
    for (unsigned i = 0; i < sizeof(v2cmds) / 2; i++) add_msp(f, v2(f, v2cmds[i], NULL, 0));
    const char nm[] = "FUZZNAME_16CHARS"; /* 16 chars, no NUL */
    add_msp(f, v2(f, MSP_SET_NAME, (const uint8_t *)nm, 16));
    add_msp(f, v2(f, MSP_SET_NAME, (const uint8_t *)"ab", 2));
    add_msp(f, v2(f, MSP_SET_REBOOT, NULL, 0));
    add_msp(f, v2(f, MSP2_LTX_ENTER_DFU, NULL, 0));
    memcpy(p, &c->store.global, sizeof(ltx_global_t));
    add_msp(f, v2(f, MSP2_LTX_SET_GLOBAL, p, sizeof(ltx_global_t)));
    add_msp(f, v2(f, MSP2_LTX_SET_GLOBAL, p, sizeof(ltx_global_t) - 1));
    for (int idx = 0; idx < 4; idx++) {
        static const uint8_t ids[4] = { 0, 9, 10, 255 };
        memcpy(p, &c->store.models[idx], sizeof(ltx_model_t));
        ((ltx_model_t *)p)->model_id = ids[idx];
        add_msp(f, v2(f, MSP2_LTX_SET_MODEL, p, sizeof(ltx_model_t)));
        p[0] = ids[idx];
        add_msp(f, v2(f, MSP2_LTX_GET_MODEL, p, 1));
        add_msp(f, v2(f, MSP2_LTX_SELECT_MODEL, p, 1));
        add_msp(f, v2(f, MSP2_LTX_RESET_MODEL, p, 1));
    }
    memcpy(p, &c->store.models[1], sizeof(ltx_model_t));
    add_msp(f, v2(f, MSP2_LTX_SET_MODEL, p, sizeof(ltx_model_t) - 1));
    add_msp(f, v2(f, MSP2_LTX_GET_MODEL, NULL, 0));
    add_msp(f, v2(f, MSP2_LTX_SELECT_MODEL, NULL, 0));
    for (uint8_t k = 0; k < 6; k++) {
        p[0] = k;
        add_msp(f, v2(f, MSP2_LTX_CALIBRATE, p, 1));
    }
    for (uint8_t k = 0; k < 4; k++) {
        p[0] = k;
        add_msp(f, v2(f, MSP2_LTX_ELRS_CMD, p, 1));
    }
    p[0] = 1;
    p[1] = 0;
    add_msp(f, v2(f, MSP2_LTX_PASSTHROUGH, p, 2));
    p[0] = 1;
    p[1] = 1;
    add_msp(f, v2(f, MSP2_LTX_PASSTHROUGH, p, 2));
    p[0] = 0;
    add_msp(f, v2(f, MSP2_LTX_PASSTHROUGH, p, 1));
    p[0] = 0xEE;
    add_msp(f, v2(f, MSP2_LTX_ELRS_LUA_RELOAD, p, 1));
    p[0] = 0xEC;
    add_msp(f, v2(f, MSP2_LTX_ELRS_LUA_RELOAD, p, 1));
    p[0] = 0xEE;
    p[1] = 1;
    p[2] = 5;
    add_msp(f, v2(f, MSP2_LTX_ELRS_LUA_WRITE, p, 3));
    add_msp(f, v2(f, MSP2_LTX_ELRS_LUA_WRITE, p, 2));
    /* MSPv1 */
    static const uint8_t v1cmds[] = {
        MSP_API_VERSION, MSP_FC_VARIANT, MSP_FC_VERSION, MSP_BOARD_INFO, MSP_NAME, MSP_RC, MSP_ANALOG, 0, 0xFF, 0x01
    };
    for (unsigned i = 0; i < sizeof(v1cmds); i++) add_msp(f, v1(f, v1cmds[i], NULL, 0));
    add_msp(f, v1(f, MSP_SET_NAME, (const uint8_t *)nm, 16));
    add_msp(f, v1(f, MSP_SET_REBOOT, NULL, 0));
    memset(p, 0x41, 255);
    add_msp(f, v1(f, MSP_SET_NAME, p, 255));
    /* length extremes */
    f[0] = '$';
    f[1] = 'X';
    f[2] = '<';
    f[3] = 0xFF;
    f[4] = 1;
    f[5] = 0;
    f[6] = 0xF7;
    f[7] = 0x07;
    f[8] = 0;
    add_msp(f, 9); /* 2039: max fit */
    f[6] = 0xF8;
    add_msp(f, 9); /* 2040: rejected */

    /* CRSF */
    p[0] = 52;
    p[1] = 52;
    p[2] = 100;
    p[3] = 9;
    p[4] = 0;
    p[5] = 3;
    p[6] = 3;
    p[7] = 52;
    p[8] = 100;
    p[9] = 9;
    add_crsf(f, crsf(f, 0x14, p, 10));
    add_crsf(f, crsf(f, 0x14, p, 9));
    memset(p, 0, 8);
    p[0] = 0;
    p[1] = 74;
    p[7] = 80;
    add_crsf(f, crsf(f, 0x08, p, 8));
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        memcpy(&p[i], "RM T8L Int 2.4G", 16);
        i += 16;
        memcpy(&p[i], "ELRS\x00\x01\x00\x00\x03\x04\x03\x00", 12);
        i += 12;
        p[i++] = 12;
        p[i++] = 1;
        add_crsf(f, crsf(f, 0x29, p, (uint8_t)i));
        p[1] = 0xEC;
        add_crsf(f, crsf(f, 0x29, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        memset(&p[i], 'N', 30);
        i += 30; /* name without NUL */
        add_crsf(f, crsf(f, 0x29, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        memset(&p[i], 'N', 16);
        i += 16;
        add_crsf(f, crsf(f, 0x29, p, (uint8_t)i));
    }
    add_crsf(f,
             crsf(f, 0x2B, p, (uint8_t)sel_param(p, 0xEE, 1, 0, "Packet Rate", "50Hz;100Hz Full;150Hz;250Hz", 3, "")));
    add_crsf(f, crsf(f, 0x2B, p, (uint8_t)sel_param(p, 0xEE, 6, 0, "Max Power", "10;25;50;100;250", 3, "mW")));
    /* chunked: chunk 0 of 2, name+part of options only */
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 1;
        p[i++] = 1;
        p[i++] = 0;
        p[i++] = CRSF_PARAM_SELECTION;
        memcpy(&p[i], "Packet Rate", 12);
        i += 12;
        memcpy(&p[i], "50Hz;100Hz Full;150Hz;2", 23);
        i += 23;
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i));
        i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 1;
        p[i++] = 0;
        memcpy(&p[i], "50Hz;333Hz", 11);
        i += 11;
        p[i++] = 3;
        p[i++] = 0;
        p[i++] = 9;
        p[i++] = 3;
        p[i++] = 0;
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 12;
        p[i++] = 0;
        p[i++] = 0;
        p[i++] = CRSF_PARAM_INFO;
        memcpy(&p[i], "3.4.3 ISM2G4", 13);
        i += 13;
        memcpy(&p[i], "0/250  Good", 12);
        i += 12;
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 11;
        p[i++] = 0;
        p[i++] = 0;
        p[i++] = CRSF_PARAM_COMMAND;
        memcpy(&p[i], "Bind", 5);
        i += 5;
        p[i++] = 0;
        p[i++] = 100;
        memcpy(&p[i], "Enter Bind", 11);
        i += 11;
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 5;
        p[i++] = 0;
        p[i++] = 0;
        p[i++] = CRSF_PARAM_FOLDER;
        memcpy(&p[i], "TX Power", 9);
        i += 9;
        p[i++] = 0xFF;
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i));
    }
    {
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 2;
        p[i++] = 0;
        p[i++] = 0;
        p[i++] = CRSF_PARAM_SELECTION;
        p[i++] = 'X';
        add_crsf(f, crsf(f, 0x2B, p, (uint8_t)i)); /* plen 7, name w/o NUL */
    }
    { /* 0x3A RADIO_ID (extended): timing correction */
        uint16_t i = 0;
        p[i++] = 0xEA;
        p[i++] = 0xEE;
        p[i++] = 0x10;
        memset(&p[i], 0x11, 8);
        i += 8;
        add_crsf(f, crsf(f, 0x3A, p, (uint8_t)i));
    }
    memset(p, 0, 22);
    add_crsf(f, crsf(f, 0x16, p, 22));
}

/* Mutation */
static const uint16_t k_len_extremes[] = { 0,    1,    2,      7,      255,    256,    680,    681,    2039,  2040,
                                           2041, 4096, 0x7FFF, 0x8000, 0xFFF6, 0xFFF7, 0xFFF8, 0xFFFE, 0xFFFF };
static uint32_t mutate(uint8_t *b, uint32_t n, uint32_t cap, int is_crsf)
{
    int ops = 1 + (int)rn(6);
    for (int k = 0; k < ops; k++) {
        switch (rn(11)) {
        case 0:
            if (n) b[rn(n)] ^= (uint8_t)(1u << rn(8));
            break;
        case 1:
            if (n) b[rn(n)] = (uint8_t)rnd();
            break;
        case 2:
            if (n) {
                static const uint8_t iv[] = { 0, 1, 0x7F, 0x80, 0xFF, 9, 10, 14, 15, 0xEE, 0xEC, '$' };
                b[rn(n)] = iv[rn(sizeof(iv))];
            }
            break;
        case 3:
            if (n < cap) {
                uint32_t at = rn(n + 1), cnt = 1 + rn(16);
                if (n + cnt > cap) cnt = cap - n;
                memmove(&b[at + cnt], &b[at], n - at);
                for (uint32_t i = 0; i < cnt; i++) b[at + i] = (uint8_t)rnd();
                n += cnt;
            }
            break;
        case 4:
            if (n) {
                uint32_t at = rn(n), cnt = 1 + rn(16);
                if (at + cnt > n) cnt = n - at;
                memmove(&b[at], &b[at + cnt], n - at - cnt);
                n -= cnt;
            }
            break;
        case 5:
            if (n) n = rn(n + 1);
            break; /* truncate */
        case 6:
            if (!is_crsf && n >= 8 && b[1] == 'X') {
                uint16_t L = k_len_extremes[rn(sizeof(k_len_extremes) / 2)];
                b[6] = (uint8_t)L;
                b[7] = (uint8_t)(L >> 8);
            } else if (!is_crsf && n >= 4 && b[1] == 'M')
                b[3] = (uint8_t)rnd();
            else if (is_crsf && n >= 2) {
                static const uint8_t fl[] = { 0, 1, 2, 3, 11, 12, 20, 62, 64, 200, 254, 255 };
                b[1] = fl[rn(sizeof(fl))];
            }
            break;
        case 7:
            if (!is_crsf && n >= 4 && b[1] == 'X')
                b[3] = (uint8_t)(rn(2) ? 0xFF : rnd()); /* flags */
            else if (is_crsf && n > 3)
                b[3 + rn(n - 3)] = 0;
            break;
        case 8: { /* splice another seed */
            const seed_t *s = is_crsf ? &g_crsf_seeds[rn(g_ncrsf)] : &g_msp_seeds[rn(g_nmsp)];
            uint32_t at = rn(n + 1), take = rn(s->n + 1);
            if (at + take > cap) take = cap - at;
            memcpy(&b[at], s->b, take);
            if (at + take > n) n = at + take;
        } break;
        case 9:
            if (!is_crsf && n >= 6) {
                uint16_t c = (uint16_t)(rn(2) ? (0x4C00 + rn(0x20)) : rnd());
                if (b[1] == 'X') {
                    b[4] = (uint8_t)c;
                    b[5] = (uint8_t)(c >> 8);
                } else
                    b[4] = (uint8_t)c;
            } else if (is_crsf && n >= 3) {
                static const uint8_t ft[] = { 0x14, 0x08, 0x29, 0x2B, 0x3A, 0x16, 0x28, 0x2C, 0x2D };
                b[2] = ft[rn(sizeof(ft))];
            }
            break;
        case 10:
            if (n && n + 32 < cap) {
                memset(&b[n], rn(2) ? 0 : 'A', 32);
                n += 32;
            }
            break;
        }
    }
    return n;
}

/* Reply validation */
static uint64_t g_reply_frames, g_reply_nack;
static int validate(const uint8_t *o, uint32_t n, const char **why)
{
    uint32_t i = 0;
    while (i < n) {
        if (n - i < 6 || o[i] != '$') {
            *why = "reply: garbage / truncated frame";
            return 0;
        }
        if (o[i + 1] == 'X') {
            if (n - i < 9) {
                *why = "reply: truncated v2";
                return 0;
            }
            if (o[i + 2] != '>' && o[i + 2] != '!') {
                *why = "reply: bad v2 direction";
                return 0;
            }
            uint32_t pl = o[i + 6] | (o[i + 7] << 8);
            if (n - i < 9 + pl) {
                *why = "reply: v2 payload beyond out_len";
                return 0;
            }
            if (ltx_crc8_d5(&o[i + 3], 5 + pl) != o[i + 8 + pl]) {
                *why = "reply: v2 bad crc";
                return 0;
            }
            if (o[i + 2] == '!' && pl) {
                *why = "reply: v2 NACK with payload";
                return 0;
            }
            if (o[i + 2] == '!') g_reply_nack++;
            uint16_t cmd = o[i + 4] | (o[i + 5] << 8);
            if (cmd == MSP_NAME && pl > 16) {
                *why = "reply: MSP_NAME > 16 bytes (strlen past name[16])";
                return 0;
            }
            i += 9 + pl;
        } else if (o[i + 1] == 'M') {
            if (o[i + 2] != '>' && o[i + 2] != '!') {
                *why = "reply: bad v1 direction";
                return 0;
            }
            uint32_t pl = o[i + 3];
            if (n - i < 6 + pl) {
                *why = "reply: v1 payload beyond out_len";
                return 0;
            }
            uint8_t x = o[i + 3] ^ o[i + 4];
            for (uint32_t k = 0; k < pl; k++) x ^= o[i + 5 + k];
            if (x != o[i + 5 + pl]) {
                *why = "reply: v1 bad xor";
                return 0;
            }
            if (o[i + 4] == MSP_NAME && pl > 16) {
                *why = "reply: MSP_NAME > 16 bytes (strlen past name[16])";
                return 0;
            }
            if (o[i + 2] == '!') g_reply_nack++;
            i += 6 + pl;
        } else {
            *why = "reply: unknown frame type";
            return 0;
        }
        g_reply_frames++;
    }
    return 1;
}

/* Invariants */
static int str_term(const char *s, size_t n)
{
    return memchr(s, 0, n) != NULL;
}
static void check_invariants(ltx_core_t *c, const uint8_t *ex, uint32_t exlen)
{
    if (c->msp_rx_len > sizeof(c->msp_rx_buf)) finding("msp_rx_len > buffer", ex, exlen);
    if (c->store.global.active_model_idx >= LTX_MAX_MODELS) finding("active_model_idx >= 10", ex, exlen);
    if ((unsigned)c->power_state > LTX_PWR_PASSTHROUGH) finding("power_state out of enum", ex, exlen);
    if (!str_term(c->elrs_lua.device_name, 24)) finding("elrs device_name not NUL-terminated", ex, exlen);
    for (int i = 0; i < LTX_ELRS_MAX_FIELDS; i++) {
        ltx_elrs_field_t *f = &c->elrs_lua.fields[i];
        if (!str_term(f->name, 24) || !str_term(f->options, 112) || !str_term(f->unit, 8))
            finding("elrs field string not NUL-terminated", ex, exlen);
    }
    if (!str_term(c->telem.tx_module_name, 20) || !str_term(c->telem.rx_name, 20))
        finding("telem name not NUL-terminated", ex, exlen);
    if (c->elrs_lua.total_fields > LTX_ELRS_MAX_FIELDS) finding("total_fields > 14", ex, exlen);
    if (c->elrs_lua.loaded_fields > c->elrs_lua.total_fields) finding("loaded_fields > total_fields", ex, exlen);
    if (c->elrs_lua.scan_state > 3) finding("scan_state > 3", ex, exlen);
    for (int m = 0; m < LTX_MAX_MODELS; m++) {
        if (!str_term(c->store.models[m].name, 16)) {
            finding("model name[16] not NUL-terminated (via SET_MODEL)", ex, exlen);
            break;
        }
        if (c->store.models[m].model_id != m) {
            finding("models[i].model_id != i", ex, exlen);
            break;
        }
    }
}

/* AVOID_PLEN_WRAP: neutralise headers whose plen makes 9+plen wrap in uint16 */
static void avoid_wrap(ltx_core_t *c, uint8_t *chunk, uint32_t n)
{
#ifdef AVOID_PLEN_WRAP
    uint32_t bl = c->msp_rx_len, tot = bl + n;
    for (uint32_t s = 0; s + 7 < tot; s++) {
        if (*AT(s) == '$' && *AT(s + 1) == 'X' && *AT(s + 2) == '<' && *AT(s + 7) == 0xFF && *AT(s + 6) >= 0xF7)
            *AT(s + 7) = 0x00;
    }
#else
    (void)c;
    (void)chunk;
    (void)n;
#endif
}

static uint64_t g_calls, g_bytes_in, g_max_rx_len;
static uint16_t feed(ltx_core_t *c, uint8_t *chunk, uint32_t n, uint16_t tx_max)
{
    avoid_wrap(c, chunk, n);
    uint8_t *out = (uint8_t *)malloc(tx_max ? tx_max : 1);
    uint8_t *outp = tx_max ? out : out + 1; /* zero-size: any write is OOB for ASan */
    set_cur("ltx_msp_process_bytes chunk (prefix = pending rx_buf)", c->msp_rx_buf, c->msp_rx_len);
    if (g_cur_len + n < sizeof(g_cur)) {
        memcpy(&g_cur[g_cur_len], chunk, n);
        g_cur_len += n;
    }
    alarm(5);
    uint16_t r = ltx_msp_process_bytes(c, chunk, (uint16_t)n, outp, tx_max);
    alarm(0);
    g_calls++;
    g_bytes_in += n;
    if (c->msp_rx_len > g_max_rx_len) g_max_rx_len = c->msp_rx_len;
    if (r > tx_max)
        finding("out_len > tx_max", g_cur, g_cur_len);
    else {
        const char *why;
        if (!validate(outp, r, &why)) finding(why, g_cur, g_cur_len);
    }
    free(out);
    check_invariants(c, g_cur, g_cur_len);
    return r;
}

static void crsf_one(ltx_core_t *c, const uint8_t *b, uint32_t n)
{
    if (n > 255) n = 255;
#ifdef PAD_CRSF
    uint8_t *buf = (uint8_t *)calloc(1, 512);
#else
    uint8_t *buf = (uint8_t *)malloc(n ? n : 1);
#endif
    memcpy(buf, b, n);
    set_cur("ltx_crsf_parse_frame (exact-size heap buffer)", b, n);
    alarm(5);
    ltx_crsf_parse_frame(c, buf, (uint8_t)n);
    alarm(0);
    free(buf);
    check_invariants(c, b, n);
}

static void power_on_vcp(ltx_core_t *c)
{
    c->store.global.buttons.power_hold_ms = 3000;
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(c, 50, 10);
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(c, 3200, 50);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(c, 50, 10);
}

static int g_fail, g_pass;
/* after fuzzing, a fresh core must still answer MSP after a burst of junk */
static void recovery(ltx_core_t *c)
{
    ltx_virtual_hw_t *vhw = ltx_virtual_get_hw();
    uint8_t req[64], junk[4096], resp[3072];
    ltx_virt_service_reset(c);
    ltx_virt_exit_dfu(c);
    ltx_core_init(c, ltx_target_virtual_t8l_get_hal());
    power_on_vcp(c);
    CHECK(c->power_state == LTX_PWR_RUNNING && c->usb_mode == LTX_USB_MODE_VCP, "fresh core boots to VCP");
    for (uint32_t i = 0; i < sizeof junk; i++) junk[i] = (uint8_t)rnd();
    for (int k = 0; k < 16; k++) ltx_msp_process_bytes(c, junk, sizeof junk, resp, sizeof resp);
    vhw->sim_time_ms += 150; /* > inter-byte timeout, like a host retrying */
    uint16_t ql = v2(req, MSP_API_VERSION, NULL, 0);
    uint16_t r = ltx_msp_process_bytes(c, req, ql, resp, sizeof resp);
    CHECK(r == 12 && resp[2] == '>' && resp[4] == 1, "after junk + 150 ms gap the next request gets exactly one reply");
    r = ltx_msp_process_bytes(c, req, ql, resp, sizeof resp);
    CHECK(r == 12 && resp[2] == '>' && resp[4] == 1, "next request -> exactly one reply");
}

int main(int argc, char **argv)
{
    uint64_t seed = argc > 1 ? strtoull(argv[1], 0, 0) : 1;
    uint64_t iters = argc > 2 ? strtoull(argv[2], 0, 0) : 200000;
    g_rng = seed * 0x9E3779B97F4A7C15ULL + 1;
    if (__sanitizer_set_death_callback) __sanitizer_set_death_callback(dump_cur);
    signal(SIGALRM, on_alarm);

    ltx_core_t *c = (ltx_core_t *)malloc(sizeof(ltx_core_t)); /* exact-size heap object: OOB past core is detected */
    ltx_virtual_hw_t *vhw = ltx_virtual_get_hw();
    ltx_virt_set_flash_path(NULL);
    ltx_core_init(c, ltx_target_virtual_t8l_get_hal());
    power_on_vcp(c);
    build_seeds(c);
    printf("seeds: msp=%d crsf=%d sizeof(core)=%zu model=%zu global=%zu lua=%zu\n", g_nmsp, g_ncrsf, sizeof(*c),
           sizeof(ltx_model_t), sizeof(ltx_global_t), sizeof(ltx_elrs_lua_state_t));

    static uint8_t stream[16384];
    static const uint16_t txs[] = { 0, 1, 8, 64, 264, 265, 266, 700, 2165, 2166, 2167, 3072, 4096 };
    uint64_t crsf_calls = 0, ticks = 0;
    for (g_iter = 0; g_iter < iters; g_iter++) {
        /* build a stream of 1..8 mutated frames + junk */
        uint32_t n = 0;
        int frames = 1 + (int)rn(8);
        for (int k = 0; k < frames && n < sizeof(stream) - 2400; k++) {
            const seed_t *s = &g_msp_seeds[rn(g_nmsp)];
            uint8_t *dst = &stream[n];
            memcpy(dst, s->b, s->n);
            uint32_t m = s->n;
            if (rn(3)) m = mutate(dst, m, 2399, 0);
            if (rn(10) < 6) fix_msp(dst, m);
            n += m;
            {
                uint8_t cmdlo = dst[4], cmdhi = (m > 5 && dst[1] == 'X') ? dst[5] : 0;
                uint16_t cmd = (uint16_t)(cmdlo | (cmdhi << 8));
                g_cmd_seen[cmd / 32] |= 1u << (cmd % 32);
            }
            if (!rn(6)) {
                uint32_t j = rn(24);
                for (uint32_t q = 0; q < j; q++) stream[n++] = (uint8_t)rnd();
            }
        }
        /* split at random boundaries, random tx_max */
        uint32_t off = 0;
        while (off < n) {
            uint32_t len = (rn(4) == 0) ? 1 + rn(4) : 1 + rn(n - off);
            if (off + len > n) len = n - off;
            uint16_t tx = rn(4) ? 3072 : (rn(5) ? txs[rn(sizeof(txs) / 2)] : (uint16_t)rn(5000));
            feed(c, &stream[off], len, tx);
            off += len;
        }
        /* CRSF: 1..3 frames, sometimes prime discovery state */
        int cf = 1 + (int)rn(3);
        for (int k = 0; k < cf; k++) {
            uint8_t cb[600];
            const seed_t *s = &g_crsf_seeds[rn(g_ncrsf)];
            memcpy(cb, s->b, s->n);
            uint32_t m = s->n;
            if (rn(4)) m = mutate(cb, m, 300, 1);
            if (rn(10) < 7) fix_crsf(cb, m);
            if (!rn(3)) {
                c->elrs_lua.target_addr = rn(2) ? 0xEE : 0xEC;
                c->elrs_lua.scan_state = (uint8_t)rn(4);
                if (!rn(2)) {
                    c->elrs_lua.total_fields = (uint8_t)rn(15);
                    c->elrs_lua.loaded_fields = (uint8_t)rn(c->elrs_lua.total_fields + 1u);
                }
            }
            crsf_one(c, cb, m);
            crsf_calls++;
        }
        /* run the tick loop now and then so the mixer sees the fuzzed settings */
        if (!rn(64)) {
            uint32_t m = rn(256) + 1;
            if (m > n) m = n;
            avoid_wrap(c, stream, m);
            if (vhw->vcp_rx_len + m <= sizeof(vhw->vcp_rx_buf)) {
                memcpy(&vhw->vcp_rx_buf[vhw->vcp_rx_len], stream, m);
                vhw->vcp_rx_len += (uint16_t)m;
            }
            set_cur("tick with VCP bytes", stream, m);
            alarm(5);
            ltx_virt_step_ms(c, 40, 10);
            alarm(0);
            ticks += 4;
            vhw->vcp_tx_len = 0;
            check_invariants(c, stream, m);
            if (c->power_state == LTX_PWR_OFF && !rn(4)) power_on_vcp(c);
            if (c->power_state == LTX_PWR_PASSTHROUGH && !rn(2))
                ltx_core_exit_passthrough(c); /* only an MSP exit frame leaves passthrough (by design) */
        }
        if (!rn(5000)) { /* occasionally reset to defaults to explore again */
            ltx_core_init(c, ltx_target_virtual_t8l_get_hal());
            power_on_vcp(c);
        }
        if ((g_iter & 0x3FFFF) == 0) {
            fprintf(stderr, "iter %llu calls %llu\n", (unsigned long long)g_iter, (unsigned long long)g_calls);
        }
    }
    printf("iterations=%llu msp_calls=%llu bytes=%llu crsf_calls=%llu ticks=%llu reply_frames=%llu nacks=%llu "
           "max_rx_len=%llu\n",
           (unsigned long long)iters, (unsigned long long)g_calls, (unsigned long long)g_bytes_in,
           (unsigned long long)crsf_calls, (unsigned long long)ticks, (unsigned long long)g_reply_frames,
           (unsigned long long)g_reply_nack, (unsigned long long)g_max_rx_len);
    int ncmd = 0;
    for (int i = 0; i < 0x10000; i++)
        if (g_cmd_seen[i / 32] & (1u << (i % 32))) ncmd++;
    printf("distinct cmd ids sent: %d\n", ncmd);
    printf("FINDINGS (%d categories):\n", g_ncat);
    for (int i = 0; i < g_ncat; i++) {
        printf("  [%llu] %s\n     ex: ", (unsigned long long)g_cat[i].count, g_cat[i].name);
        for (uint32_t k = 0; k < g_cat[i].exlen && k < 120; k++) printf("%02x", g_cat[i].ex[k]);
        printf("\n");
    }
    CHECK(g_ncat == 0, "no invariant / reply-format findings");
    recovery(c);
    free(c);
    printf("RESULT: %d pass, %d fail\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
