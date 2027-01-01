/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 progist1 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

#ifndef HOST_TEST
#include <screen/screen.h>
#endif

#include "digit_templates.h"

#define STRIP_W   1280
#define STRIP_H   96
#define FULL_H    480
#define CROP_HALF_W 28
#define CROP_HALF_H 18
#define CROP_W    (CROP_HALF_W * 2)
#define CROP_H    (CROP_HALF_H * 2)

#define CMD_PATH  "/tmp/psd_cmd"
#define CMD_TMP   "/tmp/psd_cmd.tmp"
#define LOG_PATH  "/tmp/yandex_ocr.log"
#define PID_PATH  "/tmp/yandex_ocr.pid"

static int is_sat_rb(uint8_t r, uint8_t g, uint8_t b) {
    int mgb = (g > b) ? g : b;
    int mrg = (r > g) ? r : g;
    return (r >= 145 && (int)r - mgb >= 45) || (b >= 145 && (int)b - mrg >= 45);
}

static void get_rgb(const uint8_t *rgb, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b) {
    const uint8_t *p = rgb + (y * STRIP_W + x) * 3;
    *r = p[0];
    *g = p[1];
    *b = p[2];
}

static int is_valid_speed(int v) {
    return v >= 30 && v <= 140 && (v % 10) == 0;
}

static int match_digit(const uint8_t mask[CROP_H][CROP_W], int sx, int ex, int *best_score_pct) {
    int sy = CROP_H, ey = 0;
    for (int y = 0; y < CROP_H; y++) {
        for (int x = sx; x < ex; x++) {
            if (mask[y][x]) {
                if (y < sy) sy = y;
                if (y + 1 > ey) ey = y + 1;
            }
        }
    }
    if (ey <= sy || (ex - sx) < 3) {
        *best_score_pct = 0;
        return -1;
    }
    int gh = ey - sy;
    int gw = ex - sx;
    uint8_t norm[DIGIT_H][DIGIT_W];
    for (int y = 0; y < DIGIT_H; y++) {
        int y0 = sy + (y * gh) / DIGIT_H;
        int y1 = sy + ((y + 1) * gh) / DIGIT_H;
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > ey) y1 = ey;
        for (int x = 0; x < DIGIT_W; x++) {
            int x0 = sx + (x * gw) / DIGIT_W;
            int x1 = sx + ((x + 1) * gw) / DIGIT_W;
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > ex) x1 = ex;
            int sum = 0, cnt = 0;
            for (int yy = y0; yy < y1; yy++) {
                for (int xx = x0; xx < x1; xx++) {
                    sum += mask[yy][xx];
                    cnt++;
                }
            }
            norm[y][x] = (cnt > 0 && sum * 2 >= cnt) ? 1 : 0;
        }
    }

    int best_d = -1;
    int best_pct = -1;
    for (int d = 0; d < 10; d++) {
        int inter = 0, uni = 0;
        for (int y = 0; y < DIGIT_H; y++) {
            for (int x = 0; x < DIGIT_W; x++) {
                int a = norm[y][x];
                int b = k_digit_tpl[d][y][x];
                if (a && b) inter++;
                if (a || b) uni++;
            }
        }
        int pct = uni > 0 ? (inter * 100) / uni : 0;
        if (pct > best_pct) {
            best_pct = pct;
            best_d = d;
        }
    }
    *best_score_pct = best_pct;
    return best_d;
}

static int read_badge_at(const uint8_t *rgb, int cx, int cy, int *min_conf) {
    uint8_t r, g, b;
    int rim_x[4] = {cx, cx, cx - 41, cx + 41};
    int rim_y[4] = {cy - 33, cy + 33, cy, cy};
    for (int i = 0; i < 4; i++) {
        if (rim_x[i] < 0 || rim_x[i] >= STRIP_W || rim_y[i] < 0 || rim_y[i] >= STRIP_H) return -1;
        get_rgb(rgb, rim_x[i], rim_y[i], &r, &g, &b);
        if (!is_sat_rb(r, g, b)) return -1;
    }
    int int_y[2] = {cy - 22, cy + 22};
    int all_white = 1, all_sat = 1;
    for (int i = 0; i < 2; i++) {
        get_rgb(rgb, cx, int_y[i], &r, &g, &b);
        int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
        if (mn < 185) all_white = 0;
        if (!is_sat_rb(r, g, b)) all_sat = 0;
    }
    if (!all_white && !all_sat) return -1;
    int inv = all_sat;

    uint8_t mask[CROP_H][CROP_W];
    int col_sum[CROP_W];
    memset(col_sum, 0, sizeof(col_sum));
    for (int y = 0; y < CROP_H; y++) {
        for (int x = 0; x < CROP_W; x++) {
            get_rgb(rgb, cx - CROP_HALF_W + x, cy - CROP_HALF_H + y, &r, &g, &b);
            int lum = (299 * r + 587 * g + 114 * b) / 1000;
            int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            uint8_t bit = 0;
            if (inv) {
                bit = (mn >= 150 || lum >= 185) ? 1 : 0;
            } else {
                bit = (lum < 120 && !is_sat_rb(r, g, b)) ? 1 : 0;
            }
            mask[y][x] = bit;
            col_sum[x] += bit;
        }
    }

    int spans_s[4], spans_e[4], nsp = 0;
    int in_s = 0, st = 0;
    for (int x = 0; x < CROP_W; x++) {
        if (col_sum[x] >= 2 && !in_s) {
            in_s = 1;
            st = x;
        } else if (col_sum[x] < 2 && in_s) {
            in_s = 0;
            if (x - st >= 3 && nsp < 4) {
                spans_s[nsp] = st;
                spans_e[nsp] = x;
                nsp++;
            }
        }
    }
    if (in_s && CROP_W - st >= 3 && nsp < 4) {
        spans_s[nsp] = st;
        spans_e[nsp] = CROP_W;
        nsp++;
    }
    if (nsp < 2 || nsp > 3) return -1;

    int val = 0;
    int mc = 100;
    for (int i = 0; i < nsp; i++) {
        int sc = 0;
        int d = match_digit(mask, spans_s[i], spans_e[i], &sc);
        if (d < 0 || sc < 45) return -1;
        if (sc < mc) mc = sc;
        val = val * 10 + d;
    }
    *min_conf = mc;
    return val;
}

static int detect_limit(const uint8_t *rgb, const char **where, int *conf) {
    /* Try Dashboard top-left first, then Fullscreen Yandex top-right */
    int c1 = 0;
    int v1 = read_badge_at(rgb, 262, 51, &c1);
    if (v1 > 0) {
        *where = "LEFT";
        *conf = c1;
        return v1;
    }
    int c2 = 0;
    int v2 = read_badge_at(rgb, 1209, 55, &c2);
    if (v2 > 0) {
        *where = "RIGHT";
        *conf = c2;
        return v2;
    }
    *where = "NONE";
    *conf = 0;
    return -1;
}

#ifndef HOST_TEST
static void log_line(const char *msg) {
    struct timespec mt;
    memset(&mt, 0, sizeof(mt));
    (void)clock_gettime(CLOCK_MONOTONIC, &mt);
    char line[256];
    int n = snprintf(line, sizeof(line), "[%lu.%03lu] %s\n",
                     (unsigned long)mt.tv_sec, (unsigned long)(mt.tv_nsec / 1000000L), msg);
    if (n <= 0) return;
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        (void)write(fd, line, (size_t)n);
        close(fd);
    }
}

static void write_cmd(int kmh) {
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%d\n", kmh);
    if (n <= 0) return;
    /* QNX /tmp rename() fails; never unlink CMD_PATH so libPSDProbe_v2 never sees a fake removal */
    int fd = open(CMD_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        (void)write(fd, buf, (size_t)n);
        close(fd);
    }
}
#endif

static int load_ppm_strip(const char *path, uint8_t *rgb) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char magic[4];
    int w = 0, h = 0, mx = 0;
    if (fscanf(f, "%2s %d %d %d", magic, &w, &h, &mx) != 4 || strcmp(magic, "P6") != 0 || w != STRIP_W || h < STRIP_H) {
        fclose(f);
        return -1;
    }
    fgetc(f);
    size_t want = (size_t)STRIP_W * STRIP_H * 3;
    int ok = fread(rgb, 1, want, f) == want;
    fclose(f);
    return ok ? 0 : -1;
}

int main(int argc, char **argv) {
    static uint8_t rgb[STRIP_W * STRIP_H * 3];

    if (argc == 3 && strcmp(argv[1], "--test") == 0) {
        if (load_ppm_strip(argv[2], rgb) != 0) {
            fprintf(stderr, "failed to load %s\n", argv[2]);
            return 2;
        }
        const char *where = "";
        int conf = 0;
        int val = detect_limit(rgb, &where, &conf);
        printf("val=%d where=%s conf=%d valid30_140=%d\n", val, where, conf, is_valid_speed(val));
        return val > 0 ? 0 : 1;
    }

#ifdef HOST_TEST
    fprintf(stderr, "host build supports --test <ppm> only\n");
    return 2;
#else
    screen_context_t ctx = NULL;
    screen_pixmap_t pix = NULL;
    screen_display_t displays[8];
    screen_buffer_t buffer;
    unsigned char *pixels = NULL;
    int count = 0, stride = 0;
    const int size[2] = {STRIP_W, FULL_H};

    if (screen_create_context(&ctx, SCREEN_DISPLAY_MANAGER_CONTEXT) != 0) {
        log_line("ERROR: screen_create_context failed");
        return 1;
    }
    if (screen_get_context_property_iv(ctx, SCREEN_PROPERTY_DISPLAY_COUNT, &count) != 0 || count < 1) {
        log_line("ERROR: no displays");
        screen_destroy_context(ctx);
        return 1;
    }
    if (screen_get_context_property_pv(ctx, SCREEN_PROPERTY_DISPLAYS, (void **)displays) != 0) {
        log_line("ERROR: get displays failed");
        screen_destroy_context(ctx);
        return 1;
    }
    screen_create_pixmap(&pix, ctx);
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_USAGE, (int[]){SCREEN_USAGE_NATIVE | SCREEN_USAGE_READ});
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_FORMAT, (int[]){SCREEN_FORMAT_RGBA8888});
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_create_pixmap_buffer(pix);
    screen_get_pixmap_property_pv(pix, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buffer);
    screen_get_buffer_property_iv(buffer, SCREEN_PROPERTY_STRIDE, &stride);
    screen_get_buffer_property_pv(buffer, SCREEN_PROPERTY_POINTER, (void **)&pixels);
    if (!pixels || stride < STRIP_W * 4) {
        log_line("ERROR: invalid screen buffer");
        return 1;
    }

    log_line("yandex_ocr started (on-5F autonomous mode)");
    int last_raw = -1, streak = 0, active = -1;
    time_t last_refresh = 0;

    for (;;) {
        if (screen_read_display(displays[0], buffer, 0, NULL, 0) == 0) {
            for (int y = 0; y < STRIP_H; y++) {
                const uint8_t *src = pixels + y * stride;
                uint8_t *dst = rgb + y * STRIP_W * 3;
                for (int x = 0; x < STRIP_W; x++) {
                    dst[3 * x]     = src[4 * x];
                    dst[3 * x + 1] = src[4 * x + 1];
                    dst[3 * x + 2] = src[4 * x + 2];
                }
            }
            const char *where = "";
            int conf = 0;
            int val = detect_limit(rgb, &where, &conf);
            if (is_valid_speed(val)) {
                if (val == last_raw) {
                    streak++;
                } else {
                    last_raw = val;
                    streak = 1;
                }
                time_t now = time(NULL);
                if (streak >= 2 && (val != active || now - last_refresh >= 3)) {
                    write_cmd(val);
                    if (val != active) {
                        char msg[128];
                        snprintf(msg, sizeof(msg), "DETECT %d (%s conf=%d) -> /tmp/psd_cmd '%d'",
                                 val, where, conf, val);
                        log_line(msg);
                        active = val;
                    }
                    last_refresh = now;
                }
            } else {
                streak = 0;
                last_raw = -1;
                if (val > 0) {
                    char msg[128];
                    snprintf(msg, sizeof(msg), "IGNORED %d (%s conf=%d)", val, where, conf);
                    log_line(msg);
                }
                /* Keep active unchanged across IGNORED 10/20 or blank pauses */
            }
        }
        usleep(700000); /* ~0.7 s */
    }
    return 0;
#endif
}
