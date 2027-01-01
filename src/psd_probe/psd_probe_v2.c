/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 progist1 */

#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define HOOK_OFF     0x106c0u
#define EXPECT_WORD0 0xe92d4070u /* push {r4, r5, r6, lr} */
#define EXPECT_WORD1 0xe3a02000u /* mov r2, #0 */

/*
 * Single-file command interface (in /tmp so reboot always reverts to stock):
 *   echo "60" > /tmp/psd_cmd
 *   echo "60 ovb=1" > /tmp/psd_cmd
 *   echo "120 wet=1 ttl=10" > /tmp/psd_cmd
 *   echo "0" > /tmp/psd_cmd   (or rm /tmp/psd_cmd -> immediate stock pass-through)
 *
 * Supported optional key=value tokens:
 *   ovb=0..3   PSD_Ges_Ueberholverbot (1=all, 2=trailer, 3=truck)
 *   wet=0..3   PSD_Ges_Geschwindigkeit_Witter (1=rain, 2=ice, 3=fog)
 *   gesp=0..3  PSD_Ges_Geschwindigkeit_Gespann (1=trailer, 2=truck)
 *   vms=0..7   PSD_Ges_Wechselverkehrszeichen
 *   vmst=0..3  PSD_Wechselverkehrszeichen_Typ
 *   ctry=0..255, cat=0..7, beb=0..1, spd=0..23, typ=0..1, src=0..3, gkat=0..7
 *   off=0..127 (offset raw, scale 2m; default 5 = 10m)
 *   attrs=0..1 (default 1 = stock-like PSD_05 a1=(2,5) a2=(10,3))
 *   ttl=0..600 (file mtime freshness timeout in seconds; 0 = disabled)
 */
#define CMD_PATH "/tmp/psd_cmd"
#define LOG_PATH "/tmp/psd_v1.log"

#define SEG_LEN_RAW   125u /* 250 m (scale 2 m) */
#define SEG_ENTER_RAW 123u /* 246 m remaining */

typedef struct {
    uint16_t kmh;
    uint8_t ctry;
    uint8_t cat;
    uint8_t beb;
    uint8_t spd;
} speed_preset_t;

/* Verified on-car via TSDSign1 + VZF_Params.bin (2026-12-30) */
static const speed_preset_t k_presets[] = {
    { 30u, 230u, 2u, 1u,  7u},
    { 40u,   2u, 2u, 1u,  9u},
    { 50u,  14u, 2u, 1u, 11u},
    { 60u,  27u, 2u, 1u, 12u},
    { 70u, 184u, 5u, 0u, 13u},
    { 80u,  99u, 5u, 0u, 14u},
    { 90u,   5u, 5u, 0u, 15u},
    {100u,  14u, 4u, 0u, 16u},
    {110u, 205u, 5u, 0u, 17u},
    {120u,  21u, 5u, 0u, 18u},
    {130u,  14u, 5u, 0u, 19u},
    {140u, 172u, 5u, 0u, 19u},
};

typedef struct {
    uint8_t active;
    uint16_t kmh;
    uint8_t ctry;
    uint8_t cat;
    uint8_t beb;
    uint8_t spd;
    uint8_t typ;
    uint8_t src;
    uint8_t gkat;
    uint8_t off_raw;
    uint8_t ovb;
    uint8_t wet;
    uint8_t gesp;
    uint8_t vms;
    uint8_t vmst;
    uint8_t attrs;
    uint8_t a1id;
    uint8_t a1val;
    uint8_t a1off;
    uint8_t a2id;
    uint8_t a2val;
    uint8_t a2off;
    uint8_t segk;
    uint8_t gzus;
    uint16_t ttl_s;
} psd_cmd_t;

typedef enum {
    ST_OFF = 0,
    ST_RESET_0,
    ST_RESET_1,
    ST_RESET_2,
    ST_BOOT_0,
    ST_BOOT_1,
    ST_BOOT_2,
    ST_STEADY
} synth_state_t;

static uintptr_t g_base = 0;
static synth_state_t g_st = ST_OFF;
static psd_cmd_t g_active_cmd;
static psd_cmd_t g_trip_cmd;
static synth_state_t g_trip_st = ST_OFF;
static uint8_t g_trip_active = 0u;
static time_t g_last_poll_sec = 0;
static time_t g_last_mtime = 0;
static off_t g_last_size = -1;
static psd_cmd_t g_cached_cmd;
static uint8_t g_has_cached = 0u;
static uint8_t g_last_m3[8];
static uint8_t g_has_m3 = 0u;
static uint32_t g_steady_div = 0u;
static uint8_t g_seg_id = 2u;
static uint8_t g_prev_seg_id = 2u;
static uint8_t g_rem_raw = SEG_ENTER_RAW;
static time_t g_seg_start_sec = 0;

static void advance_seg(time_t now_rt) {
    g_prev_seg_id = g_seg_id;
    g_seg_id = (g_seg_id >= 14u) ? 2u : (uint8_t)(g_seg_id + 1u);
    g_rem_raw = SEG_ENTER_RAW;
    g_seg_start_sec = now_rt;
}

static void log_msg(const char *msg) {
    struct timespec mt;
    memset(&mt, 0, sizeof(mt));
    (void)clock_gettime(CLOCK_MONOTONIC, &mt);
    char line[256];
    int n = snprintf(line, sizeof(line), "[%lu.%03lu] %s\n",
                     (unsigned long)mt.tv_sec, (unsigned long)(mt.tv_nsec / 1000000L), msg);
    if (n <= 0) {
        return;
    }
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        (void)write(fd, line, (size_t)n);
        close(fd);
    }
}

static int cmd_equal(const psd_cmd_t *a, const psd_cmd_t *b) {
    return a->active == b->active && a->kmh == b->kmh && a->ctry == b->ctry &&
           a->cat == b->cat && a->beb == b->beb && a->spd == b->spd &&
           a->typ == b->typ && a->src == b->src && a->gkat == b->gkat &&
           a->off_raw == b->off_raw && a->ovb == b->ovb && a->wet == b->wet &&
           a->gesp == b->gesp && a->vms == b->vms && a->vmst == b->vmst &&
           a->attrs == b->attrs && a->a1id == b->a1id && a->a1val == b->a1val &&
           a->a1off == b->a1off && a->a2id == b->a2id && a->a2val == b->a2val &&
           a->a2off == b->a2off && a->segk == b->segk && a->gzus == b->gzus;
}

static const speed_preset_t *find_preset(uint16_t kmh) {
    for (size_t i = 0; i < sizeof(k_presets) / sizeof(k_presets[0]); i++) {
        if (k_presets[i].kmh == kmh) {
            return &k_presets[i];
        }
    }
    return NULL;
}

static uint32_t clamp_u32(unsigned long v, uint32_t maxv) {
    return (v > maxv) ? maxv : (uint32_t)v;
}

static void parse_cmd_buf(char *buf, psd_cmd_t *out) {
    memset(out, 0, sizeof(*out));
    out->typ = 1u;
    out->off_raw = 5u;
    out->attrs = 1u;
    out->a1id = 2u;
    out->a1val = 5u;
    out->a2id = 10u;
    out->a2val = 3u;

    int has_kmh = 0;
    int has_manual = 0;
    char *p = buf;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (!*p) {
            break;
        }
        char *tok = p;
        while (*p && !isspace((unsigned char)*p)) {
            p++;
        }
        if (*p) {
            *p++ = '\0';
        }
        char *eq = strchr(tok, '=');
        if (!eq) {
            char *end = NULL;
            unsigned long v = strtoul(tok, &end, 10);
            if (end && *end == '\0') {
                out->kmh = (uint16_t)clamp_u32(v, 300u);
                has_kmh = 1;
            }
            continue;
        }
        *eq++ = '\0';
        unsigned long v = strtoul(eq, NULL, 10);
        if (strcmp(tok, "kmh") == 0) {
            out->kmh = (uint16_t)clamp_u32(v, 300u);
            has_kmh = 1;
        } else if (strcmp(tok, "ctry") == 0) {
            out->ctry = (uint8_t)clamp_u32(v, 255u);
            has_manual = 1;
        } else if (strcmp(tok, "cat") == 0) {
            out->cat = (uint8_t)clamp_u32(v, 7u);
            has_manual = 1;
        } else if (strcmp(tok, "beb") == 0) {
            out->beb = (uint8_t)clamp_u32(v, 1u);
            has_manual = 1;
        } else if (strcmp(tok, "spd") == 0) {
            out->spd = (uint8_t)clamp_u32(v, 23u);
            has_manual = 1;
        } else if (strcmp(tok, "typ") == 0) {
            out->typ = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "src") == 0) {
            out->src = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "gkat") == 0) {
            out->gkat = (uint8_t)clamp_u32(v, 7u);
        } else if (strcmp(tok, "off") == 0) {
            out->off_raw = (uint8_t)clamp_u32(v, 127u);
        } else if (strcmp(tok, "ovb") == 0) {
            out->ovb = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "wet") == 0) {
            out->wet = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "gesp") == 0) {
            out->gesp = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "vms") == 0) {
            out->vms = (uint8_t)clamp_u32(v, 7u);
        } else if (strcmp(tok, "vmst") == 0) {
            out->vmst = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "attrs") == 0) {
            out->attrs = (uint8_t)clamp_u32(v, 1u);
        } else if (strcmp(tok, "a1id") == 0) {
            out->a1id = (uint8_t)clamp_u32(v, 31u);
        } else if (strcmp(tok, "a1val") == 0) {
            out->a1val = (uint8_t)clamp_u32(v, 15u);
        } else if (strcmp(tok, "a1off") == 0) {
            out->a1off = (uint8_t)clamp_u32(v, 127u);
        } else if (strcmp(tok, "a2id") == 0) {
            out->a2id = (uint8_t)clamp_u32(v, 31u);
        } else if (strcmp(tok, "a2val") == 0) {
            out->a2val = (uint8_t)clamp_u32(v, 15u);
        } else if (strcmp(tok, "a2off") == 0) {
            out->a2off = (uint8_t)clamp_u32(v, 127u);
        } else if (strcmp(tok, "segk") == 0) {
            out->segk = (uint8_t)clamp_u32(v, 1u);
        } else if (strcmp(tok, "gzus") == 0) {
            out->gzus = (uint8_t)clamp_u32(v, 3u);
        } else if (strcmp(tok, "ttl") == 0) {
            out->ttl_s = (uint16_t)clamp_u32(v, 600u);
        }
    }

    if (has_kmh && out->kmh == 0u) {
        out->active = 0u;
        return;
    }

    if (has_kmh) {
        const speed_preset_t *pr = find_preset(out->kmh);
        if (pr) {
            if (!has_manual) {
                out->ctry = pr->ctry;
                out->cat = pr->cat;
                out->beb = pr->beb;
                out->spd = pr->spd;
            }
            out->active = 1u;
        } else if (has_manual) {
            out->active = 1u;
        } else {
            out->active = 0u;
        }
    } else if (has_manual) {
        out->active = 1u;
    }
}

static void poll_cmd(time_t now_rt) {
    struct stat st;
    if (stat(CMD_PATH, &st) != 0) {
        if (g_st != ST_OFF) {
            log_msg("CMD removed -> stock pass-through");
            g_st = ST_OFF;
            memset(&g_active_cmd, 0, sizeof(g_active_cmd));
        }
        g_has_cached = 0u;
        g_last_size = -1;
        return;
    }

    if (!g_has_cached || st.st_mtime != g_last_mtime || st.st_size != g_last_size) {
        int fd = open(CMD_PATH, O_RDONLY);
        if (fd >= 0) {
            char buf[256];
            ssize_t n = read(fd, buf, sizeof(buf) - 1);
            close(fd);
            if (n > 0) {
                buf[n] = '\0';
                parse_cmd_buf(buf, &g_cached_cmd);
                g_has_cached = 1u;
                g_last_mtime = st.st_mtime;
                g_last_size = st.st_size;
            }
        }
    }

    if (!g_has_cached || !g_cached_cmd.active) {
        if (g_st != ST_OFF) {
            log_msg("CMD inactive -> stock pass-through");
            g_st = ST_OFF;
            memset(&g_active_cmd, 0, sizeof(g_active_cmd));
        }
        return;
    }

    if (g_cached_cmd.ttl_s > 0u && now_rt > st.st_mtime &&
        (now_rt - st.st_mtime) > (time_t)g_cached_cmd.ttl_s) {
        if (g_st != ST_OFF) {
            log_msg("CMD expired (ttl) -> stock pass-through");
            g_st = ST_OFF;
            memset(&g_active_cmd, 0, sizeof(g_active_cmd));
        }
        return;
    }

    if (g_st == ST_OFF || !cmd_equal(&g_cached_cmd, &g_active_cmd)) {
        g_active_cmd = g_cached_cmd;
        g_st = ST_RESET_0;
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "BOOT kmh=%u ctry=%u cat=%u beb=%u spd=%u typ=%u gkat=%u gzus=%u segk=%u "
                 "a1=%u/%u/%u a2=%u/%u/%u ovb=%u wet=%u gesp=%u vms=%u/%u src=%u",
                 (unsigned)g_active_cmd.kmh, (unsigned)g_active_cmd.ctry,
                 (unsigned)g_active_cmd.cat, (unsigned)g_active_cmd.beb,
                 (unsigned)g_active_cmd.spd, (unsigned)g_active_cmd.typ,
                 (unsigned)g_active_cmd.gkat, (unsigned)g_active_cmd.gzus,
                 (unsigned)g_active_cmd.segk, (unsigned)g_active_cmd.a1id,
                 (unsigned)g_active_cmd.a1val, (unsigned)g_active_cmd.a1off,
                 (unsigned)g_active_cmd.a2id, (unsigned)g_active_cmd.a2val,
                 (unsigned)g_active_cmd.a2off, (unsigned)g_active_cmd.ovb,
                 (unsigned)g_active_cmd.wet, (unsigned)g_active_cmd.gesp,
                 (unsigned)g_active_cmd.vms, (unsigned)g_active_cmd.vmst,
                 (unsigned)g_active_cmd.src);
        log_msg(msg);
    }
}

static void encode_psd04_idle(uint8_t *out) {
    out[0] = 0x00u;
    out[1] = 0x00u;
    out[2] = 0x38u;
    out[3] = 0x00u;
    out[4] = 0x00u;
    out[5] = 0x01u;
    out[6] = 0x00u;
    out[7] = 0x00u;
}

static void encode_psd04_seg(uint8_t *out, uint8_t seg, uint8_t parent,
                             uint8_t len_raw, uint8_t cat, uint8_t beb, uint8_t segk) {
    uint64_t v = 0ull;
    uint8_t ident = (uint8_t)(seg & 0x3Fu);
    if (ident < 2u) {
        ident = 2u;
    }
    v |= (uint64_t)(seg & 0x3Fu) << 0;
    v |= (uint64_t)(parent & 0x3Fu) << 6;
    v |= (uint64_t)(len_raw & 0x7Fu) << 12;
    v |= (uint64_t)(cat & 0x07u) << 19;
    v |= (uint64_t)0xFFu << 22;
    v |= (uint64_t)(ident & 0x3Fu) << 31;
    v |= (uint64_t)1u << 37;
    v |= (uint64_t)1u << 38;
    v |= (uint64_t)1u << 39;
    v |= (uint64_t)1u << 40;
    v |= (uint64_t)(beb & 0x01u) << 43;
    v |= (uint64_t)(segk & 0x01u) << 44;
    v |= (uint64_t)0xFFu << 47;
    for (int i = 0; i < 8; i++) {
        out[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static void encode_psd05(uint8_t *out, uint8_t pos_seg, uint8_t pos_rem_raw,
                         uint8_t attr_seg, uint8_t attr_komp, uint8_t with_attrs,
                         const psd_cmd_t *c) {
    uint64_t v = 0ull;
    v |= (uint64_t)(pos_seg & 0x3Fu) << 0;
    v |= (uint64_t)(pos_rem_raw & 0x7Fu) << 6;
    v |= (uint64_t)1u << 18;
    v |= (uint64_t)1u << 19;
    v |= (uint64_t)(attr_seg & 0x3Fu) << 25;
    if (attr_komp && with_attrs && c) {
        v |= (uint64_t)(c->a1id & 0x1Fu) << 31;
        v |= (uint64_t)(c->a1val & 0x0Fu) << 36;
        v |= (uint64_t)(c->a1off & 0x7Fu) << 40;
        v |= (uint64_t)(c->a2id & 0x1Fu) << 47;
        v |= (uint64_t)(c->a2val & 0x0Fu) << 52;
        v |= (uint64_t)(c->a2off & 0x7Fu) << 56;
    }
    v |= (uint64_t)(attr_komp & 0x01u) << 63;
    for (int i = 0; i < 8; i++) {
        out[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static void encode_psd06_m0(uint8_t *out, uint8_t seg, uint8_t ctry) {
    uint64_t v = 0ull;
    v |= (uint64_t)(seg & 0x3Fu) << 3;
    v |= (uint64_t)ctry << 9;
    v |= (uint64_t)3u << 19;
    v |= (uint64_t)3u << 21;
    for (int i = 0; i < 8; i++) {
        out[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static void encode_psd06_m2(uint8_t *out, uint8_t seg, const psd_cmd_t *c, uint8_t komplett) {
    out[0] = (uint8_t)(2u | ((seg & 0x1Fu) << 3));
    out[1] = (uint8_t)(((seg >> 5) & 0x01u) | ((c->off_raw & 0x7Fu) << 1));
    out[2] = (uint8_t)(((c->typ & 0x03u) << 5) | (c->spd & 0x1Fu));
    out[3] = (uint8_t)(((c->gesp & 0x03u) << 5) | ((c->wet & 0x01u) << 7));
    out[4] = (uint8_t)(0x80u | ((c->wet >> 1) & 0x01u));
    out[5] = 0x9cu;
    out[6] = (uint8_t)(0x01u | ((c->ovb & 0x03u) << 1) |
                       ((c->vms & 0x07u) << 3) | ((c->vmst & 0x03u) << 6));
    out[7] = (uint8_t)(((komplett & 0x01u) << 7) | ((c->src & 0x03u) << 5) |
                       ((c->gzus & 0x03u) << 3) | (c->gkat & 0x07u));
}

static void encode_psd06_m4(uint8_t *out, uint8_t seg1, uint8_t s1_komp) {
    uint64_t v = 0ull;
    v |= (uint64_t)4u << 0;
    v |= (uint64_t)(seg1 & 0x3Fu) << 3;
    v |= (uint64_t)(s1_komp & 0x01u) << 39;
    for (int i = 0; i < 8; i++) {
        out[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static void plan_triplet(time_t now_rt) {
    if (now_rt != g_last_poll_sec) {
        g_last_poll_sec = now_rt;
        poll_cmd(now_rt);
    }
    if (g_st == ST_OFF) {
        g_trip_active = 0u;
        g_trip_st = ST_OFF;
        return;
    }
    g_trip_active = 1u;
    g_trip_st = g_st;
    g_trip_cmd = g_active_cmd;

    switch (g_st) {
        case ST_RESET_0: g_st = ST_RESET_1; break;
        case ST_RESET_1: g_st = ST_RESET_2; break;
        case ST_RESET_2:
            g_st = ST_BOOT_0;
            g_rem_raw = SEG_ENTER_RAW;
            g_seg_start_sec = now_rt;
            break;
        case ST_BOOT_0:  g_st = ST_BOOT_1;  break;
        case ST_BOOT_1:  g_st = ST_BOOT_2;  break;
        case ST_BOOT_2:  g_st = ST_STEADY;  break;
        case ST_STEADY:
            if (g_seg_start_sec == 0) {
                g_seg_start_sec = now_rt;
            }
            if ((g_steady_div & 3u) == 0u && g_rem_raw > 25u) {
                g_rem_raw--;
            }
            if (g_rem_raw <= 25u || (now_rt - g_seg_start_sec) >= 30) {
                advance_seg(now_rt);
                g_st = ST_BOOT_0;
                char msg[96];
                snprintf(msg, sizeof(msg), "ADV seg=%u prev=%u kmh=%u",
                         (unsigned)g_seg_id, (unsigned)g_prev_seg_id, (unsigned)g_active_cmd.kmh);
                log_msg(msg);
            }
            break;
        default: break;
    }
}

static void hook_serialize_u64_le(const uint32_t *in_words, uint8_t *out) {
    uint32_t lo = in_words[0];
    uint32_t hi = in_words[1];
    out[0] = (uint8_t)(lo & 0xFFu);
    out[1] = (uint8_t)((lo >> 8) & 0xFFu);
    out[2] = (uint8_t)((lo >> 16) & 0xFFu);
    out[3] = (uint8_t)((lo >> 24) & 0xFFu);
    out[4] = (uint8_t)(hi & 0xFFu);
    out[5] = (uint8_t)((hi >> 8) & 0xFFu);
    out[6] = (uint8_t)((hi >> 16) & 0xFFu);
    out[7] = (uint8_t)((hi >> 24) & 0xFFu);

    uintptr_t ret = (uintptr_t)__builtin_return_address(0);
    uintptr_t off = (g_base != 0) ? (ret - g_base) : ret;

    int id = 0;
    if (off == 0x59e0u || off == 0x2c2f4u) {
        id = 0x462;
    } else if (off == 0x59ecu || off == 0x2c300u) {
        id = 0x463;
    } else if (off == 0x59f8u || off == 0x2c30cu) {
        id = 0x464;
    }
    if (id == 0) {
        return;
    }

    if (id == 0x462) {
        struct timespec rt;
        memset(&rt, 0, sizeof(rt));
        (void)clock_gettime(CLOCK_REALTIME, &rt);
        plan_triplet(rt.tv_sec);
        if (!g_trip_active) {
            return;
        }
        switch (g_trip_st) {
            case ST_RESET_0:
                encode_psd04_idle(out);
                out[0] = 0x01u;
                break;
            case ST_RESET_1:
            case ST_RESET_2:
                encode_psd04_idle(out);
                break;
            case ST_BOOT_0:
                encode_psd04_seg(out, g_seg_id, g_prev_seg_id, SEG_LEN_RAW,
                                 g_trip_cmd.cat, g_trip_cmd.beb, g_trip_cmd.segk);
                break;
            default:
                encode_psd04_idle(out);
                break;
        }
    } else if (id == 0x463) {
        if (!g_trip_active) {
            return;
        }
        switch (g_trip_st) {
            case ST_RESET_0:
                memset(out, 0, 8);
                break;
            case ST_RESET_1:
            case ST_RESET_2:
                encode_psd05(out, 0u, 0u, 15u, 0u, 0u, NULL);
                break;
            case ST_BOOT_1:
                encode_psd05(out, g_seg_id, SEG_ENTER_RAW, g_seg_id, 1u,
                             g_trip_cmd.attrs, &g_trip_cmd);
                break;
            default:
                encode_psd05(out, g_seg_id, g_rem_raw, 0u, 0u, 0u, NULL);
                break;
        }
    } else if (id == 0x464) {
        if ((out[0] & 0x07u) == 3u) {
            memcpy(g_last_m3, out, 8);
            g_has_m3 = 1u;
        }
        if (!g_trip_active) {
            return;
        }
        switch (g_trip_st) {
            case ST_RESET_0:
                encode_psd06_m0(out, 0u, g_trip_cmd.ctry);
                out[2] &= 0x01u;
                break;
            case ST_RESET_1:
            case ST_RESET_2:
                encode_psd06_m0(out, 1u, g_trip_cmd.ctry);
                out[2] &= 0x01u;
                break;
            case ST_BOOT_0:
                encode_psd06_m0(out, g_seg_id, g_trip_cmd.ctry);
                break;
            case ST_BOOT_1:
                encode_psd06_m2(out, g_seg_id, &g_trip_cmd, 1u);
                break;
            case ST_BOOT_2:
                encode_psd06_m4(out, g_seg_id, 1u);
                break;
            default:
                if (g_has_m3 && (((++g_steady_div) & 3u) == 0u)) {
                    memcpy(out, g_last_m3, 8);
                } else {
                    encode_psd06_m0(out, g_seg_id, g_trip_cmd.ctry);
                }
                break;
        }
    }
}

static void install_hook(void) {
    void *h = dlopen("libATFPSDAdapter15.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) {
        h = dlopen("libATFPSDAdapter15.so", RTLD_LAZY);
    }
    if (!h) {
        log_msg("[psd_v1] dlopen(libATFPSDAdapter15.so) failed");
        return;
    }
    void *sym = dlsym(h, "hmi_createModule");
    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (!sym || !dladdr(sym, &info) || !info.dli_fbase) {
        log_msg("[psd_v1] dladdr failed");
        return;
    }
    g_base = (uintptr_t)info.dli_fbase;
    uintptr_t target = g_base + HOOK_OFF;
    uint32_t *code = (uint32_t *)target;
    if (code[0] != EXPECT_WORD0 || code[1] != EXPECT_WORD1) {
        log_msg("[psd_v1] signature mismatch, aborting hook");
        return;
    }

    uintptr_t page = target & ~(uintptr_t)0xFFFu;
    uint32_t patch[2];
    patch[0] = 0xe51ff004u; /* ldr pc, [pc, #-4] */
    patch[1] = (uint32_t)(uintptr_t)&hook_serialize_u64_le;

    if (mprotect((void *)page, 4096, PROT_READ | PROT_WRITE | PROT_EXEC) == 0) {
        code[0] = patch[0];
        code[1] = patch[1];
        msync((void *)page, 4096, MS_INVALIDATE_ICACHE);
        (void)mprotect((void *)page, 4096, PROT_READ | PROT_EXEC);
        log_msg("[psd_v1] HOOK INSTALLED OK (mprotect)");
        return;
    }

    int fd = open("/tmp/.psd_hook_page", O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        log_msg("[psd_v1] open tmp page failed");
        return;
    }
    uint8_t pagebuf[4096];
    memcpy(pagebuf, (const void *)page, 4096);
    memcpy(pagebuf + (size_t)(target - page), patch, sizeof(patch));
    if (write(fd, pagebuf, 4096) != 4096) {
        close(fd);
        unlink("/tmp/.psd_hook_page");
        log_msg("[psd_v1] write tmp page failed");
        return;
    }
    void *mapped = mmap((void *)page, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, fd, 0);
    close(fd);
    unlink("/tmp/.psd_hook_page");
    if (mapped == MAP_FAILED) {
        log_msg("[psd_v1] atomic mmap failed");
        return;
    }
    msync((void *)page, 4096, MS_INVALIDATE_ICACHE);
    log_msg("[psd_v1] HOOK INSTALLED OK (atomic mmap)");
}

__attribute__((constructor)) static void psd_v1_init(void) {
    install_hook();
}

int hmi_createModule(void) {
    return 0;
}
int hmi_destroyModule(void) {
    return 0;
}
int hmi_setInterface(void) {
    return 0;
}
