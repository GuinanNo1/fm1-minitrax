/* SPDX-License-Identifier: MPL-2.0 */
/* The firmware for the converter page: fm1-base's browser build (base/web/emu/emu_web.c, unchanged) and two things more,
 * so the page converts a song with the firmware's own code and plays it in the same instance:
 *   conv_cmd     one line of a host script (app/host.c's commands: mtclear, param, mtpat, cardname, projsave ...)
 *   conv_file    a file of the card in memory, to read back what the firmware wrote on it
 *                It adds one command of its own, mtkitadd: another key on a drum step that has one (Circuit Rhythm, two
 *                of whose tracks share a drum track), and mtkitat: a drum kit on a track that has a synth (a Rhythm song on
 *                firmware with eight kits)
 * The standard build (no card) has no conv_file: its samples go in its data area (web_data) before web_boot, its songs
 * come out as a backup (web_backup_make). What the commands print goes out through WASI's fd_write, which the page collects. Built by build.sh here. */
#include "emu_web.c"

#define CONV __attribute__((used, visibility("default")))

static char conv_line[4096];
CONV char *conv_buf(void) { return conv_line; }
CONV uint32_t conv_buf_max(void) { return sizeof conv_line; }

/* mtkitadd T PAT S KEY VEL: key KEY (1..11) on step S beside those there, its velocity its own where it differs from the
 * step's (pattern.h LANE_VEL0). What it could not do is said: "no lane" when the project's lanes are all taken (the hit then
 * plays at the step's velocity) */
static int conv_kitadd(const char *l)
{
    int t, pt, s, key, vel;
    if (sscanf(l, "%*s %d %d %d %d %d", &t, &pt, &s, &key, &vel) < 5 || t < 1 || t > NTRK || pt < 1 || pt > NPATT ||
        s < 1 || s > NSTEP || key < 1 || key > NDRUM || proj.trk[t - 1].par[TP_ENGINE] != EG_DRUMLINE) {
        printf("FAIL mtkitadd T PAT S KEY VEL: %s\n", l);
        return 1;
    }
    step_t *st = pat_stw(&pats, &pats.pat[t - 1][pt - 1], s - 1);
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    if (!kit_mask(st))
        st->vel = (uint8_t)vel;
    kit_set(st, kit_mask(st) | 1u << (key - 1));
    if (st->vel != vel && !step_val_put(t - 1, pt - 1, LANE_VEL0 + (unsigned)(key - 1), s - 1, vel))
        printf("no lane\n");
    return 1;
}

/* mtkitat T: track T a drum kit, as track 5 of a fresh project is (right after mtclear) */
static int conv_kitat(const char *l)
{
    int t;
    if (sscanf(l, "%*s %d", &t) < 1 || t < 1 || t > 4) {
        printf("FAIL mtkitat T: %s\n", l);
        return 1;
    }
    memcpy(proj.trk[t - 1].par, proj.trk[4].par, sizeof proj.trk[0].par);
    engine_set_all(t - 1);
    return 1;
}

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
    } else if (!strcmp(cmd, "mtkitadd"))
        r = conv_kitadd(conv_line);
    else if (!strcmp(cmd, "mtkitat"))
        r = conv_kitat(conv_line);
    else
        r = app_host_cmd(cmd, a, b, c, d);
    fflush(stdout);
    ring_r = ring_w;                               /* (the sound made meanwhile is not for the page) */
    return r;
}

/* what plays: the slots that hold a sample (bits), and the drum tracks left silent (bits: engine.c NDL kits at once) */
CONV uint32_t conv_loaded(void)
{
#if !FM1B_SD
    const int n = smp_user_slots();                /* (the bank's, in order) */
    return n >= 32 ? ~0u : (1u << n) - 1u;
#else
    uint32_t m = 0;
    for (int j = 0; j < CS_NTAB && j < 32; j++)
        m |= cse_slot[j] ? 1u << j : 0u;
    return m;
#endif
}
CONV uint32_t conv_kits_silent(void) { return eng_kit_silent; }

#if FM1B_SD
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
#endif

#if !FM1B_SD
/* the user samples (bits) the open project plays, for a song put beside others: its engines, its kits' keys, and with a
 * lock on a sample number (its values not followed) every one */
enum { WT_BUILTIN = 9 };                       /* (synth.c WT_NTABLE: the tables after them are the user's) */
static uint32_t conv_bit(int v) { return v >= SMP_NFROWS && v < SMP_NFROWS + 32 ? 1u << (v - SMP_NFROWS) : 0u; }
CONV uint32_t conv_refs(void)
{
    uint32_t m = 0;
    for (int t = 0; t < NTRK; t++) {
        const uint8_t *p = proj.trk[t].par;
        if (p[TP_ENGINE] == EG_SAMPLE || p[TP_ENGINE] == EG_SLICE)
            m |= conv_bit(p[TP_E1]);
        else if ((p[TP_ENGINE] == EG_JACQUARD && p[TP_E1] >= WT_BUILTIN) || p[TP_ENGINE] == EG_TULLE || p[TP_ENGINE] == EG_MULTI)
            m = ~0u;                               /* (a user table; engines whose samples are not followed) */
        for (int k = 0; p[TP_ENGINE] == EG_DRUMLINE && k < NDRUM; k++)
            if (p[TP_DRUM(k, DP_MODEL)] == DM_SAMPLE)
                m |= conv_bit(p[TP_DRUM(k, DP_K1)]);
    }
    for (int i = 0; i < NLANE; i++) {
        const lane_t *l = &pats.lane[i];
        const uint32_t p = l->param;
        if (l->used && l->trk < NTRK && (p == TP_E1 || (p >= TP_DRUM0 && p < TP_DRUM(NDRUM, 0) && (p - TP_DRUM0) % DP_N == DP_K1)))
            m = ~0u;
    }
    return m;
}
/* the same for what is kept beside the projects: every one, if a user kit or a sampler's preset is there */
CONV uint32_t conv_refs_kept(void)
{
    for (int k = 0; k < NUSER_KITS; k++)
        if (user_kit_name[k][0])
            return ~0u;
    for (int k = 0; k < NUSER_PRESETS; k++)
        if (user_name[k][0] && (user_engine[k] == EG_SAMPLE || user_engine[k] == EG_SLICE || user_engine[k] == EG_JACQUARD ||
                                user_engine[k] == EG_TULLE || user_engine[k] == EG_MULTI))
            return ~0u;
    return 0;
}
/* project slot k (from 1): its name into conv_buf, 1; 0 when it is empty */
CONV int conv_project(int k)
{
    if (k < 1 || k > NPROJ || !project_exists(k - 1))
        return 0;
    _Static_assert(offsetof(settings_t, name) + NAME_LEN <= SLOT_HEAD, "a slot's head holds its name");
    if (plat_store_load(OBJ_SLOT(k - 1, 0), io_buf, SLOT_HEAD) < (int)SLOT_HEAD)
        return 0;
    memcpy(conv_line, io_buf + offsetof(settings_t, name), NAME_LEN);
    conv_line[NAME_LEN] = 0;
    return 1;
}
#endif
