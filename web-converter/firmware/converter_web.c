/* SPDX-License-Identifier: MPL-2.0 */
/* The firmware for the converter page: fm1-base's browser build (base/web/emu/emu_web.c, unchanged) and three things more,
 * so the page converts a song with the firmware's own code and plays it in the same instance:
 *   conv_cmd     one line of a host script (app/host.c's commands: mtclear, param, mtpat, cardload, projsave ...)
 *   conv_take    a sample file into a slot, noted in the open project's table (cardload alone leaves it out, and the
 *                project saved then opens with its drums silent)
 *   conv_file    a file of the card in memory, to read back what the firmware wrote on it
 * What the commands print goes out through WASI's fd_write, which the page collects. Built by build.sh here. */
#include "emu_web.c"

#define CONV __attribute__((used, visibility("default")))

static char conv_line[4096];
CONV char *conv_buf(void) { return conv_line; }
CONV uint32_t conv_buf_max(void) { return sizeof conv_line; }

/* the line in conv_buf: 1 run, 0 no such command (as host/plat_host.c's script loop splits it) */
CONV int conv_cmd(void)
{
    char cmd[32] = {0}, a[256] = {0}, b[256] = {0}, c[64] = {0}, d[64] = {0};
    int r;
    conv_line[sizeof conv_line - 1u] = 0;
    if (conv_line[0] == '#' || sscanf(conv_line, "%31s %255s %255s %63s %63s", cmd, a, b, c, d) < 1)
        return 1;
    plat_host_line = conv_line;
    if (!strcmp(cmd, "wait")) {
        run_ms((uint32_t)atoi(a));
        r = 1;
    } else if (!strcmp(cmd, "expect")) {           /* (its line: "  ok ..." or "FAIL ...") */
        expect(a, b);
        r = 1;
    } else
        r = app_host_cmd(cmd, a, b, c, d);
    fflush(stdout);
    ring_r = ring_w;                               /* (the sound made meanwhile is not for the page) */
    return r;
}

/* the file at path (whole, /samples/...) into slot j (from 0): 0, or CS_E_* / CSE_E_* (cards.h: -8 no room for its
 * start). Its table entry as clib_take writes it for a sample picked on the FM-1 */
CONV int conv_take(int j, const char *path)
{
    static clib_rec_t r;
    FILINFO fi;
    if (j < 0 || j >= CS_NTAB || strlen(path) >= CLIB_PATH || f_stat(path, &fi) != FR_OK)
        return CS_E_IO;
    const int rc = cse_load(j, path, 0);
    if (rc)
        return rc;
    memset(&r, 0, sizeof r);
    strcpy(r.path, path);
    r.size = (uint32_t)fi.fsize;
    r.date = (uint32_t)fi.fdate << 16 | fi.ftime;
    return tab(CLIB_CUR, j, &r, 1) ? CS_E_IO : 0;
}
CONV int conv_free_sectors(void) { return cse_free_sectors(); }   /* (4 KB each, for the samples' starts) */

/* what plays: the slots that hold a sample (bits), and the drum tracks left silent (bits: engine.c NDL kits at once) */
CONV uint32_t conv_loaded(void)
{
    uint32_t m = 0;
    for (int j = 0; j < CS_NTAB && j < 32; j++)
        m |= cse_slot[j] ? 1u << j : 0u;
    return m;
}
CONV uint32_t conv_kits_silent(void) { return eng_kit_silent; }

/* a file of the card into a new buffer (web_free frees it): its address, its length in conv_file_len; 0 not there */
static uint32_t conv_len;
CONV uint32_t conv_file_len(void) { return conv_len; }
CONV uint8_t *conv_file(const char *path)
{
    FIL f;
    UINT got = 0;
    uint8_t *p;
    conv_len = 0;
    if (f_open(&f, path, FA_READ) != FR_OK)
        return 0;
    conv_len = (uint32_t)f_size(&f);
    p = malloc(conv_len ? conv_len : 1u);
    if (p && (f_read(&f, p, conv_len, &got) != FR_OK || got != conv_len)) {
        free(p);
        p = 0;
    }
    f_close(&f);
    return p;
}
/* the names in a folder, one a line (a folder's with a / after it), in conv_buf: how many */
CONV int conv_dir(const char *path)
{
    DIR dir;
    FILINFO fi;
    uint32_t n = 0;
    int k = 0;
    if (f_opendir(&dir, path) != FR_OK) {
        conv_line[0] = 0;
        return -1;
    }
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        const uint32_t l = (uint32_t)strlen(fi.fname);
        if (n + l + 3u > sizeof conv_line)
            break;
        memcpy(conv_line + n, fi.fname, l);
        n += l;
        if (fi.fattrib & AM_DIR)
            conv_line[n++] = '/';
        conv_line[n++] = '\n';
        k++;
    }
    conv_line[n] = 0;
    f_closedir(&dir);
    return k;
}
