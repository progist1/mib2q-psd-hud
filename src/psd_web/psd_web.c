/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 progist1 */

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define CMD_PATH      "/tmp/psd_cmd"
#define CMD_TMP_PATH  "/tmp/psd_cmd.tmp"
#define V1_LOG_PATH   "/tmp/psd_v1.log"
#define NOTES_PATH    "/tmp/psd_notes.log"
#define OCR_LOG_PATH  "/tmp/yandex_ocr.log"
#define SWEEP_LOG_PATH "/tmp/psd_sweep20.log"
#define OCR_PID_PATH  "/tmp/yandex_ocr.pid"
#define JAVA_LOG_PATH "/tmp/carplay_java.log"
#define DEFAULT_PORT  6032

static const char k_html[] =
    "<!doctype html><html lang=ru><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no\">"
    "<title>HUD Sign Lab</title>"
    "<style>"
    ":root{color-scheme:dark;font-family:-apple-system,BlinkMacSystemFont,sans-serif}"
    "*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}"
    "body{margin:0;padding:10px 12px 24px;background:#0d0d0f;color:#f2f2f7}"
    ".top{position:sticky;top:0;z-index:10;background:rgba(13,13,15,.94);backdrop-filter:blur(8px);"
    "margin:-10px -12px 10px;padding:10px 12px;border-bottom:1px solid #26262a;"
    "display:flex;justify-content:space-between;align-items:center;gap:8px}"
    "h1{font-size:18px;font-weight:700;margin:0;white-space:nowrap}"
    ".badge{font-size:15px;font-weight:700;padding:6px 12px;border-radius:99px;background:#26262a;"
    "color:#9df;font-family:ui-monospace,monospace;max-width:62%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}"
    ".badge.live{background:#0b3d24;color:#4ef29a}"
    ".grid{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;margin-bottom:10px}"
    ".sign{aspect-ratio:1;border-radius:50%;border:7px solid #e52020;background:#fff;color:#111;"
    "font-size:27px;font-weight:900;letter-spacing:-1px;display:flex;align-items:center;justify-content:center;"
    "padding:0;cursor:pointer;box-shadow:0 2px 6px rgba(0,0,0,.45)}"
    ".sign.on{box-shadow:0 0 0 4px #38a9ff,0 0 18px rgba(56,169,255,.65);transform:scale(1.04)}"
    ".offbar{width:100%;height:50px;border-radius:14px;border:2px solid #444;background:#1e1e22;"
    "color:#fff;font-size:17px;font-weight:700;letter-spacing:.3px;margin-bottom:12px;cursor:pointer}"
    ".offbar.on{background:#303036;border-color:#666;color:#d0d0d8}"
    ".mods{transition:opacity .15s}.mods.dim{opacity:.5}"
    ".row{margin:11px 0}"
    ".lbl{font-size:14px;font-weight:600;color:#a0a0aa;margin-bottom:6px;letter-spacing:.2px}"
    ".pills{display:grid;grid-template-columns:repeat(4,1fr);gap:7px}"
    ".pills.c3{grid-template-columns:repeat(3,1fr)}"
    ".pills.c2{grid-template-columns:repeat(2,1fr)}"
    ".pills.c6{grid-template-columns:repeat(6,1fr)}"
    ".pill{min-height:46px;padding:6px 4px;border-radius:12px;border:1.5px solid #34343a;"
    "background:#1b1b1f;color:#eee;font-size:15px;font-weight:600;cursor:pointer;line-height:1.1}"
    ".pill.on{background:#1260ad;border-color:#4ab3ff;color:#fff}"
    ".pill.exp{background:#24202e;border-color:#4d3f6b;color:#e8dcff;font-size:14px}"
    ".pill.ok{background:#123822;border-color:#2c7a4b;color:#c7f7d8}"
    ".pill.warn{background:#3b2d12;border-color:#8a6420;color:#ffe6ad}"
    ".pill.err{background:#4d1616;border-color:#b83232;color:#ffd0d0;font-weight:700}"
    ".errbar{width:100%;min-height:48px;border-radius:12px;border:2px solid #c93838;"
    "background:#471414;color:#ffd6d6;font-size:16px;font-weight:700;margin-top:7px;cursor:pointer}"
    ".btn{min-height:46px;width:100%;padding:10px 14px;border-radius:12px;border:1.5px solid #444;"
    "background:#26262b;color:#fff;font-size:16px;font-weight:600;cursor:pointer}"
    "input[type=text]{width:100%;padding:12px;border-radius:10px;border:1.5px solid #444;"
    "background:#18181c;color:#fff;font-family:ui-monospace,monospace;font-size:16px}"
    "pre{background:#16161a;border:1px solid #2c2c32;border-radius:12px;padding:10px;font-size:13px;"
    "line-height:1.35;overflow:auto;max-height:190px;white-space:pre-wrap;word-break:break-word;margin:6px 0;"
    "font-family:ui-monospace,monospace}"
    "details{margin-top:14px;border-top:1px solid #26262a;padding-top:10px}"
    "summary{font-size:15px;font-weight:600;color:#bbb;padding:8px 0;cursor:pointer}"
    "</style></head><body>"
    "<div class=top><h1>HUD Sign Lab</h1><span class=badge id=cur>OFF</span></div>"
    "<div class=grid id=signs></div>"
    "<button class=offbar id=offbtn onclick=\"setOff()\">OFF — штатный режим</button>"
    "<div class=row><button class=btn id=ocrbtn onclick=\"toggleOcr()\">Яндекс OCR → HUD: …</button></div>"
    "<div class=row><button class=btn id=swbtn onclick=\"toggleSweep()\">Поиск 20 / 5 / addSign (авто)</button></div>"
    "<div class=row><div class=lbl id=fbstatus>Что видно? (пишется в psd_notes.log)</div>"
    "<div class=\"pills c3\">"
    "<button class=\"pill ok\" onclick=\"note('BOTH_OK')\">Везде ОК</button>"
    "<button class=\"pill warn\" onclick=\"note('HUD_ONLY')\">Только HUD</button>"
    "<button class=\"pill warn\" onclick=\"note('VC_ONLY')\">Только VC</button>"
    "<button class=\"pill warn\" onclick=\"note('MISMATCH')\">Другое</button>"
    "<button class=\"pill\" onclick=\"note('NO_SIGN')\">Нет знака</button>"
    "<button class=\"pill\" onclick=\"note('STUCK')\">Зависло</button>"
    "</div>"
    "<button class=errbar onclick=\"note('CLUSTER_ERROR')\">Ошибка на приборке</button>"
    "</div>"
    "<div class=mods id=mods>"
    "<div class=row><div class=lbl>Обгон запрещён (ovb)</div><div class=pills id=ovb></div></div>"
    "<div class=row><div class=lbl>Погода (wet)</div><div class=pills id=wet></div></div>"
    "<div class=row><div class=lbl>Ограничение для ТС (gesp)</div><div class=\"pills c3\" id=gesp></div></div>"
    "<div class=row><div class=lbl>Быстрые тесты</div><div class=\"pills c2\">"
    "<button class=\"pill exp\" onclick=\"quick('ctry=14 cat=0 beb=0 spd=1 typ=1')\">5? AT жилая</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=172 cat=0 beb=0 spd=4 typ=1')\">20? PL жилая</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=172 cat=0 beb=1 spd=12 typ=1')\">Часики PL?</button>"
    "<button class=\"pill exp\" onclick=\"preset(60,1)\">60 + Обгон</button>"
    "</div></div>"
    "<div class=row><div class=lbl>Скриншот для OCR (/tmp/psd_shots)</div>"
    "<button class=btn id=shotbtn onclick=\"takeShot()\">Скрин дисплеев (0 + 1)</button>"
    "<a class=btn href=\"/api/logs\" download=\"hud_logs.txt\" style=\"display:block;text-align:center;text-decoration:none;margin-top:8px\">Скачать логи (.txt)</a>"
    "</div>"
    "<details><summary>VMS / TTL / addSign / своя команда</summary>"
    "<div class=row><div class=lbl>VMS (vms)</div><div class=\"pills c6\" id=vms></div></div>"
    "<div class=row><div class=lbl>VMS тип (vmst)</div><div class=pills id=vmst></div></div>"
    "<div class=row><div class=lbl>TTL (сек)</div><div class=pills id=ttl></div></div>"
    "<div class=row><div class=lbl>Поиск addSign (cat / beb / ctry)</div><div class=\"pills c3\">"
    "<button class=\"pill exp\" onclick=\"quick('ctry=172 cat=0 beb=1 spd=12 typ=1')\">PL cat0 beb1</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=172 cat=1 beb=1 spd=12 typ=1')\">PL cat1 beb1</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=172 cat=2 beb=1 spd=12 typ=1')\">PL cat2 beb1</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=14 cat=0 beb=0 spd=1 typ=1')\">AT cat0 5?</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=14 cat=0 beb=1 spd=11 typ=1')\">AT cat0 beb1</button>"
    "<button class=\"pill exp\" onclick=\"quick('ctry=82 cat=2 beb=1 spd=12 typ=1')\">DE cat2 beb1</button>"
    "</div></div>"
    "<div class=row><div class=lbl>Своя команда (/tmp/psd_cmd)</div>"
    "<input type=text id=rawcmd placeholder=\"напр. 60 ovb=1 wet=1\"></div>"
    "<button class=btn onclick=\"quick(document.getElementById('rawcmd').value)\">Отправить</button>"
    "</details>"
    "</div>"
    "<details open><summary>Логи (обновляются сами)</summary>"
    "<div class=lbl>psd_sweep20.log</div><pre id=swlog></pre>"
    "<div class=lbl>yandex_ocr.log</div><pre id=ocrlog></pre>"
    "<div class=lbl>psd_notes.log</div><pre id=noteslog></pre>"
    "<div class=lbl>psd_v1.log</div><pre id=v1log></pre>"
    "<div class=lbl>TSDSign (carplay_java.log)</div><pre id=tsdlog></pre>"
    "</details>"
    "<script>"
    "const SPEEDS=[30,40,50,60,70,80,90,100,110,120,130,140];"
    "let S={kmh:0,ovb:0,wet:0,gesp:0,vms:0,vmst:0,ttl:0};"
    "function mkPills(id,key,opts){const el=document.getElementById(id);el.innerHTML='';"
    "opts.forEach(([v,t])=>{const b=document.createElement('button');"
    "b.className='pill'+(S[key]===v?' on':'');b.textContent=t;"
    "b.onclick=()=>{S[key]=v;if(S.kmh)send();else render();};el.appendChild(b);});}"
    "function render(){"
    "const g=document.getElementById('signs');g.innerHTML='';"
    "SPEEDS.forEach(s=>{const b=document.createElement('button');"
    "b.className='sign'+(S.kmh===s?' on':'');b.textContent=s;"
    "b.onclick=()=>{S.kmh=s;send();};g.appendChild(b);});"
    "document.getElementById('offbtn').className='offbar'+(S.kmh===0?' on':'');"
    "document.getElementById('mods').className='mods'+(S.kmh===0?' dim':'');"
    "mkPills('ovb','ovb',[[0,'нет'],[1,'все'],[2,'прицеп'],[3,'груз']]);"
    "mkPills('wet','wet',[[0,'нет'],[1,'дождь'],[2,'лёд'],[3,'туман']]);"
    "mkPills('gesp','gesp',[[0,'нет'],[1,'прицеп'],[2,'груз']]);"
    "mkPills('vms','vms',[[0,'0'],[1,'1'],[2,'2'],[3,'3'],[4,'4'],[5,'5']]);"
    "mkPills('vmst','vmst',[[0,'0'],[1,'1'],[2,'2'],[3,'3']]);"
    "mkPills('ttl','ttl',[[0,'выкл'],[10,'10'],[30,'30'],[60,'60']]);}"
    "function build(){if(!S.kmh)return '0';let c=String(S.kmh);"
    "['ovb','wet','gesp','vms','vmst','ttl'].forEach(k=>{if(S[k])c+=' '+k+'='+S[k];});return c;}"
    "function setOff(){S.kmh=0;send();}"
    "function preset(k,ovb){S.kmh=k;S.ovb=ovb;S.wet=0;S.gesp=0;send();}"
    "async function send(){render();await raw(build());}"
    "async function quick(cmd){S.kmh=-1;render();await raw(cmd);}"
    "async function raw(cmd){document.getElementById('rawcmd').value=cmd;"
    "try{await fetch('/api/set?cmd='+encodeURIComponent(cmd));}catch(e){}"
    "setTimeout(poll,150);}"
    "let ocrOn=false,swOn=false;"
    "async function toggleSweep(){try{const r=await fetch('/api/sweep?on='+(swOn?0:1));"
    "const j=await r.json();swOn=!!j.running;renderSweep();}catch(e){}"
    "setTimeout(poll,250);}"
    "function renderSweep(){const b=document.getElementById('swbtn');"
    "b.textContent='Поиск 20 / 5 / addSign: '+(swOn?'ИДЁТ… (стоп)':'СТАРТ');"
    "b.style.background=swOn?'#5c3a0f':'#26262b';"
    "b.style.borderColor=swOn?'#f5b041':'#444';}"
    "async function toggleOcr(){try{const r=await fetch('/api/ocr?on='+(ocrOn?0:1));"
    "const j=await r.json();ocrOn=!!j.running;renderOcr();}catch(e){}"
    "setTimeout(poll,200);}"
    "function renderOcr(){const b=document.getElementById('ocrbtn');"
    "b.textContent='Яндекс OCR → HUD: '+(ocrOn?'ВКЛ':'ВЫКЛ');"
    "b.style.background=ocrOn?'#0f4d2c':'#26262b';"
    "b.style.borderColor=ocrOn?'#3be083':'#444';}"
    "async function note(tag){const st=document.getElementById('fbstatus');"
    "st.textContent='Пишу '+tag+'…';"
    "try{const r=await fetch('/api/note?tag='+encodeURIComponent(tag));"
    "const j=await r.json();st.textContent=j.ok?'Записано: '+tag:'Ошибка записи';}"
    "catch(e){st.textContent='Ошибка связи';}"
    "setTimeout(poll,120);"
    "setTimeout(()=>{st.textContent='Что видно? (пишется в psd_notes.log)';},2000);}"
    "async function takeShot(){const b=document.getElementById('shotbtn');b.textContent='Снимаю…';"
    "try{const r=await fetch('/api/shot');const j=await r.json();"
    "b.textContent=j.ok?'Сохранено: '+j.msg:'Ошибка: '+(j.msg||'нет grab_crop');}"
    "catch(e){b.textContent='Ошибка связи';}"
    "setTimeout(()=>{b.textContent='Скрин дисплеев (0 + 1)';},2500);}"
    "async function poll(){try{const r=await fetch('/api/status');const j=await r.json();"
    "const cur=document.getElementById('cur');"
    "cur.textContent=j.cmd||'OFF';cur.className='badge'+(j.cmd?' live':'');"
    "ocrOn=!!j.ocr_on;renderOcr();"
    "swOn=!!j.sw_on;renderSweep();"
    "document.getElementById('swlog').textContent=j.sw||'—';"
    "document.getElementById('ocrlog').textContent=j.ocr||'—';"
    "document.getElementById('noteslog').textContent=j.notes||'—';"
    "document.getElementById('v1log').textContent=j.v1||'—';"
    "document.getElementById('tsdlog').textContent=j.tsd||'—';}catch(e){"
    "const cur=document.getElementById('cur');cur.textContent='offline';cur.className='badge';}}"
    "render();poll();setInterval(poll,1500);"
    "</script></body></html>";

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, char *dst, size_t dst_sz) {
    size_t i = 0;
    while (*src && i + 1 < dst_sz) {
        if (*src == '%' && src[1] && src[2]) {
            int a = hex_val(src[1]);
            int b = hex_val(src[2]);
            if (a >= 0 && b >= 0) {
                dst[i++] = (char)((a << 4) | b);
                src += 3;
                continue;
            }
        }
        dst[i++] = (*src == '+') ? ' ' : *src;
        src++;
    }
    dst[i] = '\0';
}

static int sanitize_cmd(char *s) {
    size_t len = strlen(s);
    if (len > 200) {
        s[200] = '\0';
        len = 200;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == ' ' || c == '=' || c == '_' || c == '-')) {
            return 0;
        }
    }
    return 1;
}

static int write_cmd_atomic(const char *cmd) {
    int fd = open(CMD_TMP_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        size_t n = strlen(cmd);
        int ok = (n == 0 || write(fd, cmd, n) == (ssize_t)n) && write(fd, "\n", 1) == 1;
        close(fd);
        if (ok) {
            if (rename(CMD_TMP_PATH, CMD_PATH) == 0) return 0;
            (void)unlink(CMD_PATH);
            if (rename(CMD_TMP_PATH, CMD_PATH) == 0) return 0;
        }
        (void)unlink(CMD_TMP_PATH);
    }
    /* QNX /tmp fallback: direct truncate+write */
    fd = open(CMD_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return -1;
    size_t n = strlen(cmd);
    int ok = (n == 0 || write(fd, cmd, n) == (ssize_t)n) && write(fd, "\n", 1) == 1;
    close(fd);
    return ok ? 0 : -1;
}

static void json_escape(const char *src, char *dst, size_t dst_sz) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 2 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            if (j + 3 >= dst_sz) break;
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c == '\n') {
            if (j + 3 >= dst_sz) break;
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\r') {
            continue;
        } else if (c < 0x20) {
            dst[j++] = ' ';
        } else {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

static void read_file_tail(const char *path, char *out, size_t out_sz, const char *filter) {
    out[0] = '\0';
    int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    struct stat st;
    if (fstat(fd, &st) != 0) {
        close(fd);
        return;
    }
    off_t want = filter ? 65536 : 4096;
    off_t off = (st.st_size > want) ? (st.st_size - want) : 0;
    if (off > 0) (void)lseek(fd, off, SEEK_SET);
    char buf[65537];
    ssize_t rd = read(fd, buf, (size_t)(want < (off_t)sizeof(buf) - 1 ? want : (off_t)sizeof(buf) - 1));
    close(fd);
    if (rd <= 0) return;
    buf[rd] = '\0';

    if (!filter) {
        /* Copy up to last 10 lines */
        const char *lines[10];
        int nl = 0;
        char *p = buf;
        if (off > 0) {
            char *nlc = strchr(p, '\n');
            if (nlc) p = nlc + 1;
        }
        while (*p) {
            lines[nl % 10] = p;
            nl++;
            char *nlc = strchr(p, '\n');
            if (!nlc) break;
            *nlc = '\0';
            p = nlc + 1;
        }
        int start = nl > 10 ? nl - 10 : 0;
        size_t pos = 0;
        for (int i = start; i < nl; i++) {
            const char *ln = lines[i % 10];
            if (!ln[0]) continue;
            int w = snprintf(out + pos, out_sz - pos, "%s%s", pos ? "\n" : "", ln);
            if (w <= 0 || (size_t)w >= out_sz - pos) break;
            pos += (size_t)w;
        }
        return;
    }

    /* Filter mode: keep last 12 matching lines */
    const char *matches[12];
    int nm = 0;
    char *p = buf;
    if (off > 0) {
        char *nlc = strchr(p, '\n');
        if (nlc) p = nlc + 1;
    }
    while (*p) {
        char *nlc = strchr(p, '\n');
        if (nlc) *nlc = '\0';
        if (strstr(p, filter)) {
            matches[nm % 12] = p;
            nm++;
        }
        if (!nlc) break;
        p = nlc + 1;
    }
    int start = nm > 12 ? nm - 12 : 0;
    size_t pos = 0;
    for (int i = start; i < nm; i++) {
        int w = snprintf(out + pos, out_sz - pos, "%s%s", pos ? "\n" : "", matches[i % 12]);
        if (w <= 0 || (size_t)w >= out_sz - pos) break;
        pos += (size_t)w;
    }
}

static void send_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, buf, len, 0);
        if (n <= 0) break;
        buf += n;
        len -= (size_t)n;
    }
}

static void send_resp(int fd, const char *status, const char *ctype, const char *body, size_t blen) {
    char hdr[256];
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\n"
                        "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                        status, ctype, (unsigned long)blen);
    if (hlen > 0) send_all(fd, hdr, (size_t)hlen);
    if (blen > 0) send_all(fd, body, blen);
}

static void handle_client(int cfd) {
    char req[2048];
    ssize_t n = recv(cfd, req, sizeof(req) - 1, 0);
    if (n <= 0) return;
    req[n] = '\0';

    if (strncmp(req, "GET /api/set?", 13) == 0) {
        const char *q = strstr(req + 13, "cmd=");
        char decoded[256];
        decoded[0] = '\0';
        if (q) {
            q += 4;
            char raw[512];
            size_t i = 0;
            while (q[i] && q[i] != '&' && q[i] != ' ' && i + 1 < sizeof(raw)) {
                raw[i] = q[i];
                i++;
            }
            raw[i] = '\0';
            url_decode(raw, decoded, sizeof(decoded));
        }
        if (!sanitize_cmd(decoded)) {
            send_resp(cfd, "400 Bad Request", "application/json", "{\"ok\":false}", 12);
            return;
        }
        if (strcmp(decoded, "0") == 0 || decoded[0] == '\0') {
            (void)unlink(CMD_PATH);
        } else if (write_cmd_atomic(decoded) != 0) {
            send_resp(cfd, "500 Internal Server Error", "application/json", "{\"ok\":false}", 12);
            return;
        }
        char esc[512], body[600];
        json_escape(decoded, esc, sizeof(esc));
        int bl = snprintf(body, sizeof(body), "{\"ok\":true,\"cmd\":\"%s\"}", esc);
        send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        return;
    }

    if (strncmp(req, "GET /api/note?", 14) == 0) {
        const char *q = strstr(req + 14, "tag=");
        char tag[64];
        tag[0] = '\0';
        if (q) {
            q += 4;
            char raw[128];
            size_t i = 0;
            while (q[i] && q[i] != '&' && q[i] != ' ' && i + 1 < sizeof(raw)) {
                raw[i] = q[i];
                i++;
            }
            raw[i] = '\0';
            url_decode(raw, tag, sizeof(tag));
        }
        if (!tag[0] || !sanitize_cmd(tag)) {
            send_resp(cfd, "400 Bad Request", "application/json", "{\"ok\":false}", 12);
            return;
        }
        char cur_cmd[128];
        cur_cmd[0] = '\0';
        int cfd_in = open(CMD_PATH, O_RDONLY);
        if (cfd_in >= 0) {
            ssize_t r = read(cfd_in, cur_cmd, sizeof(cur_cmd) - 1);
            close(cfd_in);
            if (r > 0) {
                cur_cmd[r] = '\0';
                while (r > 0 && (cur_cmd[r - 1] == '\n' || cur_cmd[r - 1] == '\r' || cur_cmd[r - 1] == ' ')) {
                    cur_cmd[--r] = '\0';
                }
            }
        }
        struct timespec mt;
        memset(&mt, 0, sizeof(mt));
        (void)clock_gettime(CLOCK_MONOTONIC, &mt);
        char line[256];
        int ln = snprintf(line, sizeof(line), "[%lu.%03lu] tag=%s cmd=%s\n",
                          (unsigned long)mt.tv_sec, (unsigned long)(mt.tv_nsec / 1000000L),
                          tag, cur_cmd[0] ? cur_cmd : "OFF");
        int nfd = open(NOTES_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
        int ok = 0;
        if (nfd >= 0 && ln > 0) {
            ok = (write(nfd, line, (size_t)ln) == ln);
            close(nfd);
        }
        if (ok) {
            send_resp(cfd, "200 OK", "application/json", "{\"ok\":true}", 11);
        } else {
            send_resp(cfd, "500 Internal Server Error", "application/json", "{\"ok\":false}", 12);
        }
        return;
    }

    if (strncmp(req, "GET /api/sweep?", 15) == 0) {
        int want_on = strstr(req + 15, "on=1") != NULL;
        int running = 0;
        if (want_on) {
            system("slay -f psd_sweep20_v3.sh 2>/dev/null; slay -f psd_sweep20.sh 2>/dev/null; "
                   "S=/mnt/app/root/hooks/psd_sweep20_v3.sh; "
                   "[ -f \"$S\" ] || S=/mnt/app/root/hooks/psd_sweep20.sh; "
                   "[ -f \"$S\" ] || S=/tmp/psd_sweep20_v3.sh; "
                   "[ -f \"$S\" ] || S=/tmp/psd_sweep20.sh; "
                   "if [ -f \"$S\" ]; then on -d /bin/sh \"$S\"; fi");
            running = 1;
        } else {
            system("slay -f psd_sweep20_v3.sh 2>/dev/null; slay -f psd_sweep20.sh 2>/dev/null; true");
            running = 0;
        }
        char body[64];
        int bl = snprintf(body, sizeof(body), "{\"ok\":true,\"running\":%d}", running);
        send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        return;
    }

    if (strncmp(req, "GET /api/ocr?", 13) == 0) {
        int want_on = strstr(req + 13, "on=1") != NULL;
        int running = 0;
        if (want_on) {
            system("slay yandex_ocr 2>/dev/null; "
                   "B=/mnt/app/root/hooks/yandex_ocr; [ -x \"$B\" ] || B=/tmp/yandex_ocr; "
                   "if [ -x \"$B\" ]; then "
                   "LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH on -d \"$B\"; "
                   "fi");
            running = (system("pidin -P yandex_ocr 2>/dev/null | grep -q yandex_ocr") == 0);
        } else {
            system("slay yandex_ocr 2>/dev/null; true");
            running = 0;
        }
        char body[64];
        int bl = snprintf(body, sizeof(body), "{\"ok\":true,\"running\":%d}", running);
        send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        return;
    }

    if (strncmp(req, "GET /api/status", 15) == 0) {
        char cmd[256], sw[2048], ocr[2048], notes[2048], v1[4096], tsd[4096];
        int ocr_on = (system("pidin -P yandex_ocr 2>/dev/null | grep -q yandex_ocr") == 0);
        int sw_on = (system("pidin args 2>/dev/null | grep -q psd_sweep20.sh") == 0);
        cmd[0] = '\0';
        int cfd_in = open(CMD_PATH, O_RDONLY);
        if (cfd_in >= 0) {
            ssize_t r = read(cfd_in, cmd, sizeof(cmd) - 1);
            close(cfd_in);
            if (r > 0) {
                cmd[r] = '\0';
                while (r > 0 && (cmd[r - 1] == '\n' || cmd[r - 1] == '\r' || cmd[r - 1] == ' ')) {
                    cmd[--r] = '\0';
                }
            }
        }
        read_file_tail(SWEEP_LOG_PATH, sw, sizeof(sw), NULL);
        read_file_tail(OCR_LOG_PATH, ocr, sizeof(ocr), NULL);
        read_file_tail(NOTES_PATH, notes, sizeof(notes), NULL);
        read_file_tail(V1_LOG_PATH, v1, sizeof(v1), NULL);
        read_file_tail(JAVA_LOG_PATH, tsd, sizeof(tsd), "TSDSign");

        char e_cmd[512], e_sw[4096], e_ocr[4096], e_notes[4096], e_v1[8192], e_tsd[8192];
        json_escape(cmd, e_cmd, sizeof(e_cmd));
        json_escape(sw, e_sw, sizeof(e_sw));
        json_escape(ocr, e_ocr, sizeof(e_ocr));
        json_escape(notes, e_notes, sizeof(e_notes));
        json_escape(v1, e_v1, sizeof(e_v1));
        json_escape(tsd, e_tsd, sizeof(e_tsd));
        char body[30000];
        int bl = snprintf(body, sizeof(body),
                          "{\"cmd\":\"%s\",\"ocr_on\":%d,\"sw_on\":%d,\"sw\":\"%s\",\"ocr\":\"%s\",\"notes\":\"%s\",\"v1\":\"%s\",\"tsd\":\"%s\"}",
                          e_cmd, ocr_on, sw_on, e_sw, e_ocr, e_notes, e_v1, e_tsd);
        send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        return;
    }

    if (strncmp(req, "GET /api/logs", 13) == 0) {
        static const char *const k_bundle = "/tmp/psd_logs_bundle.txt";
        (void)system(
            "{ "
            "echo '=== rc.local.log ==='; [ -f /tmp/rc.local.log ] && cat /tmp/rc.local.log; "
            "echo; echo '=== psd_notes.log ==='; [ -f /tmp/psd_notes.log ] && cat /tmp/psd_notes.log; "
            "echo; echo '=== psd_v1.log ==='; [ -f /tmp/psd_v1.log ] && cat /tmp/psd_v1.log; "
            "echo; echo '=== yandex_ocr.log ==='; [ -f /tmp/yandex_ocr.log ] && cat /tmp/yandex_ocr.log; "
            "echo; echo '=== psd_sweep20.log ==='; [ -f /tmp/psd_sweep20.log ] && cat /tmp/psd_sweep20.log; "
            "echo; echo '=== psd_sweep20_v2.log ==='; [ -f /tmp/psd_sweep20_v2.log ] && cat /tmp/psd_sweep20_v2.log; "
            "echo; echo '=== psd_sweep20_v3.log ==='; [ -f /tmp/psd_sweep20_v3.log ] && cat /tmp/psd_sweep20_v3.log; "
            "echo; echo '=== TSD (carplay_java.log) ==='; "
            "[ -f /tmp/carplay_java.log ] && grep 'TSD' /tmp/carplay_java.log; "
            "} > /tmp/psd_logs_bundle.txt 2>&1");
        int fd = open(k_bundle, O_RDONLY);
        if (fd < 0) {
            const char *err = "failed to build logs\n";
            send_resp(cfd, "500 Internal Server Error", "text/plain; charset=utf-8", err, strlen(err));
            return;
        }
        struct stat st;
        size_t fsz = (fstat(fd, &st) == 0 && st.st_size > 0) ? (size_t)st.st_size : 0;
        char hdr[256];
        int hl = snprintf(hdr, sizeof(hdr),
                          "HTTP/1.1 200 OK\r\n"
                          "Content-Type: text/plain; charset=utf-8\r\n"
                          "Content-Disposition: attachment; filename=\"hud_logs.txt\"\r\n"
                          "Content-Length: %lu\r\n"
                          "Connection: close\r\n"
                          "Cache-Control: no-store\r\n\r\n",
                          (unsigned long)fsz);
        if (hl > 0) {
            (void)send(cfd, hdr, (size_t)hl, 0);
        }
        char fbuf[4096];
        ssize_t n;
        while ((n = read(fd, fbuf, sizeof(fbuf))) > 0) {
            (void)send(cfd, fbuf, (size_t)n, 0);
        }
        close(fd);
        return;
    }

    if (strncmp(req, "GET /api/shot", 13) == 0) {
        static unsigned int shot_seq = 0;
        shot_seq++;
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "G=/mnt/app/root/hooks/grab_crop; [ -x \"$G\" ] || G=/tmp/grab_crop; "
                 "[ -x \"$G\" ] || exit 127; "
                 "mkdir -p /tmp/psd_shots; "
                 "LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH "
                 "\"$G\" 0 /tmp/psd_shots/shot_%u_d0.ppm >/dev/null 2>&1; "
                 "LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH "
                 "\"$G\" 1 /tmp/psd_shots/shot_%u_d1.ppm >/dev/null 2>&1",
                 shot_seq, shot_seq);
        int rc = system(cmd);
        char body[160];
        if (rc == 0) {
            int bl = snprintf(body, sizeof(body), "{\"ok\":true,\"msg\":\"shot_%u\"}", shot_seq);
            send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        } else {
            int bl = snprintf(body, sizeof(body), "{\"ok\":false,\"msg\":\"rc=%d\"}", rc);
            send_resp(cfd, "200 OK", "application/json", body, (size_t)(bl > 0 ? bl : 0));
        }
        return;
    }

    if (strncmp(req, "GET / ", 6) == 0 || strncmp(req, "GET /index.html", 15) == 0) {
        send_resp(cfd, "200 OK", "text/html; charset=utf-8", k_html, sizeof(k_html) - 1);
        return;
    }

    send_resp(cfd, "404 Not Found", "text/plain", "not found", 9);
}

int main(int argc, char **argv) {
    int port = DEFAULT_PORT;
    if (argc > 1) {
        int p = atoi(argv[1]);
        if (p > 0 && p < 65536) port = p;
    }
    signal(SIGPIPE, SIG_IGN);

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        perror("socket");
        return 1;
    }
    int opt = 1;
    (void)setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("bind");
        close(lfd);
        return 1;
    }
    if (listen(lfd, 8) != 0) {
        perror("listen");
        close(lfd);
        return 1;
    }
    fprintf(stderr, "psd_web listening on 0.0.0.0:%d\n", port);
    for (;;) {
        int cfd = accept(lfd, NULL, NULL);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        handle_client(cfd);
        close(cfd);
    }
    close(lfd);
    return 0;
}
