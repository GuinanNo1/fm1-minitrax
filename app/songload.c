/* SPDX-License-Identifier: MPL-2.0 */
/* MiniTraxFM: a song arriving over USB, on the whole screen: which project it goes to, what is there now, how far it
 * has come, and in plain words when it did not work. The frames are the backup's (fm1-base's backup.c: a restore, its
 * objects held back until SEL) and then the sample bank's (samples.c); nothing here asks the computer for anything, so
 * every page that sends them works as before. fm1-base calls the app_restore_* below (base-patches/restore-screens.patch).
 * Part of app.c, after ui.c. */
enum { LD_OFF, LD_IN, LD_ASK, LD_WAIT, LD_SMP, LD_DONE, LD_FAIL };
#define LD_WAIT_MS 6000u                             /* the samples follow the projects within this, or there are none */
#define LD_STALL_MS 10000u                           /* a sample bank begun and nothing more for this long: it stopped */
#define LD_DONE_MS 8000u
static struct {
    uint8_t on, have, had, chg, presets, dirty, slot;   /* have, had, chg: bit s, project s + 1 there after, before, changed */
    uint8_t rc, pct;
    uint16_t kb;
    uint32_t t;
    uint32_t sig;
    char now[NPLACE][NAME_LEN + 1], was[NPLACE][NAME_LEN + 1];
} ld;

static void ld_key(int32_t y, const char *key, const char *what)
{
    const int32_t x = pill_o(12, y, 0, key, K_TEXT, K_TEXT);
    ui_t(x + 10, y, what, FCAP(FT_S, AL_L, CK_TEXT, PILL_O_H));
}
static int ld_name(char *o, const uint8_t *h, uint32_t n)   /* a project's name from its first object; 0: not a project */
{
    if (!proj_head(h, n, o))
        return 0;
    if (!*o)
        s_cat(o, "a project");
    return 1;
}
static const char *ld_why(int rc)                    /* what went wrong, up to three lines (backup.c RS_E_*; 100 on: the samples') */
{
    switch (rc) {
    case 1: case 3: case 4: return "This isn't a MiniTraxFM project,|or it's for another version.";
    case 2: return "The computer stopped sending.|Check the cable,|then send it again.";
    case 5: case 6: return "The project arrived damaged.|Send it again.";
    case 13: return "Nobody answered in time.|Send it again when you're ready.";
    case 14: return "There's no room for it.|Send fewer projects at once.";
    case 100: return "The samples stopped arriving.|Some sounds will be missing:|send the project again.";
    case 101: return "The samples arrived damaged.|Some sounds will be missing:|send the project again.";
    default: return "The FM-1 couldn't store it.|Send it again.";
    }
}
static const char *ld_line(const char *s, int k, char *o)   /* line k of s (o[48]) */
{
    int n = 0;
    for (; k && *s; s++)
        k -= *s == '|';
    while (s[n] && s[n] != '|' && n < 47)
        o[n] = s[n], n++;
    o[n] = 0;
    return o;
}
static void ld_draw(void)
{
    static const char *const TITLE[] = {"", "Project arriving", "Load this project?", "Loaded", "Loading samples", "Ready to play", "Not loaded"};
    const uint32_t sig = hash_u(hash_u(hash_tag(0xF0u), (uint32_t)ld.on | (uint32_t)ld.pct << 8 | (uint32_t)ld.have << 16 | (uint32_t)ld.chg << 24),
                                (uint32_t)ld.kb | (uint32_t)ld.rc << 16);
    char t[48];
    int n = 0;
    if (sig == ld.sig)
        return;
    ld.sig = sig;
    for (int s = 0; s < NPLACE; s++)
        n += ld.chg >> s & ld.have >> s & 1;
    cv_begin(240, 40, K_BG);                         /* (bands of 40 lines: the canvas's room) */
    ui_t(12, 12, ld.on == LD_ASK && n > 1 ? "Load these projects?" : ld.on == LD_FAIL && ld.rc >= 100 ? "Samples missing" : TITLE[ld.on], FSPEC(FT_B, AL_L, ld.on == LD_FAIL ? CK_REC : CK_TEXT));
    cv_blit(0, 0);
    const int many = ld.on != LD_FAIL && (ld.have | ld.had) >> 3;
    for (int i = 0; many && i < 4; i++) {            /* a pack of more than three, or one there: two columns of four */
        cv_begin(240, 24, K_BG);
        for (int s = i; s < NPLACE; s += 4) {
            const int32_t x = s < 4 ? 12 : 126;
            const int have = ld.have >> s & 1, on = have && (ld.chg >> s & 1);
            ui_r(x, 2, 20, HRC(20, 4, on ? CK_NOW : CK_PANEL2));
            num_s((uint32_t)s + 1u, t);
            ui_t(x + 10, 2, t, FCAP(FT_S, AL_C, on ? CK_BG : CK_DIM, 20));
            ui_t(x + 26, 2, have ? ld.now[s] : ld.on == LD_IN ? "" : "empty", FCAP(FT_S, AL_L, on ? CK_TEXT : CK_DIM, 20));
        }
        cv_blit(0, 40 + i * 24);
    }
    for (int s = 0; !many && s < 3; s++) {           /* the first three: what each is after this, and what that does */
        const int have = ld.have >> s & 1, had = ld.had >> s & 1, chg = ld.chg >> s & 1;
        const uint32_t hot = chg && have ? CK_TEXT : CK_DIM;
        cv_begin(240, 32, K_BG);
        if (ld.on == LD_FAIL)
            ui_t(12, 6, ld_line(ld_why(ld.rc), s, t), FSPEC(FT_S, AL_L, CK_TEXT));
        else if (ld.have | ld.had) {
            const char *name = have ? ld.now[s] : ld.on == LD_IN ? "" : "empty";
            ui_r(12, 6, 20, HRC(20, 4, chg && have ? CK_NOW : CK_PANEL2));
            num_s((uint32_t)s + 1u, t);
            ui_t(22, 6, t, FCAP(FT_S, AL_C, chg && have ? CK_BG : CK_DIM, 20));
            ui_t(40, 6, name, FCAP(FT_S, AL_L, hot, 20));
            t[0] = 0;
            if (*name && chg && had)
                s_cat2(t, have ? "replaces " : "removes ", ld.was[s]);
            else if (*name && (have || chg))
                s_cat(t, chg ? "new" : "stays");
            if (40 + ui_tw(FT_S, name) + 8 + ui_tw(FT_XS, t) > 230)   /* (two long names: the old one's is left out) */
                s_cat2(t, have ? "replaced" : "removed", "");
            ui_t(230, 6, t, FCAP(FT_XS, AL_R, CK_DIM, 20));
        }
        cv_blit(0, 40 + s * 32);
    }
    cv_begin(240, 34, K_BG);                         /* what is happening */
    if (ld.on == LD_IN) {
        ui_r(12, 12, 216, HRC(10, 5, CK_PANEL2));
        ui_r(12, 12, ld.pct < 5 ? 10 : 216 * ld.pct / 100, HRC(10, 5, CK_NOW));
    } else if (ld.on == LD_SMP) {                    /* (how much is to come isn't told: a block moves along) */
        ui_r(12, 12, 216, HRC(10, 5, CK_PANEL2));
        ui_r(12 + (int32_t)(ld.kb / 4u % 9u) * 24, 12, 24, HRC(10, 5, CK_NOW));
    } else if (ld.on == LD_ASK)
        ui_t(12, 10, ld.presets && ld.dirty ? "Replaces your presets and unsaved changes" : ld.presets ? "Replaces your saved presets too"
                     : ld.dirty ? "Changes you haven't saved will be lost" : many && ld.had ? "Replaces the projects here now" : "", FSPEC(FT_XS, AL_L, CK_TEXT));
    else if (ld.on == LD_FAIL && ld.rc < 100)
        ui_t(12, 10, "What was on the FM-1 is still there.", FSPEC(FT_XS, AL_L, CK_DIM));
    else if (ld.on == LD_DONE && (ld.have >> ld.slot & 1u)) {
        s_num(s_cat(s_cat(t, ld.now[ld.slot]), " is open, project "), "", (uint32_t)ld.slot + 1u);
        ui_t(12, 10, t, FSPEC(FT_S, AL_L, CK_TEXT));
    }
    cv_blit(0, 136);
    cv_begin(240, 34, K_BG);
    if (ld.on == LD_SMP) {
        s_num_s(t, ld.kb, " KB of samples so far");
        ui_t(12, 4, t, FSPEC(FT_S, AL_L, CK_TEXT));
    } else if (ld.on == LD_WAIT)
        ui_t(12, 4, "Waiting for its samples", FSPEC(FT_S, AL_L, CK_DIM));
    else if (ld.on == LD_ASK)
        ld_key(4, "SEL", "load");
    else if (ld.on == LD_DONE)
        ld_key(4, "PLAY", "start");
    cv_blit(0, 170);
    cv_begin(240, 36, K_BG);
    if (ld.on == LD_ASK)
        ld_key(4, "HOME", "keep what's here");
    else if (ld.on == LD_FAIL)
        ld_key(4, "HOME", "back");
    else if (ld.on != LD_DONE)
        ui_t(12, 4, "Keep the cable plugged in", FSPEC(FT_S, AL_L, CK_DIM));
    cv_blit(0, 204);
}
static void ld_go(int on)
{
    ld.on = (uint8_t)on;
    ld.t = plat_ms();
    ld.sig = 0;
    if (on == LD_OFF) {
        ui_redraw_all();
        return;
    }
    if (on >= LD_DONE)                               /* (a screen reader hears how it went) */
    {
        char t[96], *e = s_cat(t, on == LD_DONE ? "Loaded. Press Play." : ld_why(ld.rc));
        while (e-- > t)
            if (*e == '|')
                *e = ' ';
        ann_say(t, 0, ANN_NOW | ANN_KEEP);
    }
    ld_draw();
}

/* the projects (fm1-base's restore, the app's frame stopped meanwhile) */
void app_restore_begin(void)
{
    memset(&ld, 0, sizeof ld);
    ld.dirty = ui.dirty;
    for (int s = 0; s < NPLACE; s++) {
        uint8_t h[PROJ_HEAD];
        if (plat_store_head(OBJ_PROJ(s, 0), h, sizeof h) == (int)sizeof h && ld_name(ld.was[s], h, sizeof h))
            ld.had |= (uint8_t)(1u << s);
    }
    ld_go(LD_IN);
}
void app_restore_object(uint32_t obj, const uint8_t *p, uint32_t n, int changed)
{
    if (!OBJ_IS_PROJ(obj)) {
        ld.presets |= (uint8_t)(changed != 0);
        return;
    }
    const uint32_t s = OBJ_PLACE(obj);
    if (changed)
        ld.chg |= (uint8_t)(1u << s);
    if (OBJ_PART(obj) == 0u && ld_name(ld.now[s], p, n))
        ld.have |= (uint8_t)(1u << s);
}
int app_restore_show(int pct)                        /* 1: shown (0: not a restore's: the resources', its own screens) */
{
    if (ld.on != LD_IN && ld.on != LD_ASK)
        return 0;
    ld.on = LD_IN;
    ld.pct = (uint8_t)pct;
    ld_draw();
    return 1;
}
int app_restore_ask(void)
{
    ld_go(LD_ASK);
    return 1;
}
int app_restore_result(int rc)                       /* the last word, after app_ui_init (1: said) */
{
    if (ld.on == LD_OFF)                             /* (nothing came: playing, or not a song) */
        memset(&ld, 0, sizeof ld);
    if (rc == 11) {                                  /* (HOME) */
        ld_go(LD_OFF);
        ui_say("KEPT", "nothing changed");
        return 1;
    }
    if (rc == 10) {                                  /* (playing: the song's screens stay) */
        ld.on = LD_OFF;
        ui_say("STOP FIRST", "then send it again");
        return 1;
    }
    ld.rc = (uint8_t)rc;
    ld_go(rc ? LD_FAIL : LD_WAIT);
    return 1;
}
static int ld_open(int now)                          /* the project to open after a restore: the first that is new */
{
    for (int s = 0; s < NPLACE; s++)
        if (ld.chg >> s & ld.have >> s & 1u)
            return ld.slot = (uint8_t)s;
    if (now >= NPLACE || (ld.have >> now & 1u))
        return ld.slot = (uint8_t)now;
    for (int s = 0; s < NPLACE; s++)
        if (ld.have >> s & 1u)
            return ld.slot = (uint8_t)s;
    return ld.slot = 0;
}

/* the samples (samples.c) */
static void ld_smp_begin(void)
{
    if (ld.on != LD_WAIT)                            /* (the Samples page's: no projects with them) */
        memset(&ld, 0, sizeof ld);
    ld.kb = 0;
    ld.pct = 0;
    ld_go(LD_SMP);
}
static void ld_smp_page(uint32_t off)
{
    if (ld.on != LD_SMP)
        return;
    ld.t = plat_ms();
    ld.kb = (uint16_t)(off / 4096u * 4u);
}
static void ld_smp_end(uint32_t rc)
{
    if (ld.on != LD_SMP)
        return;
    ld.rc = 101;
    if (rc || !ld.have)
        ld_go(rc ? LD_FAIL : LD_OFF);
    else
        ld_go(LD_DONE);
}
/* each frame: 1, the screen is this one's */
static int ld_frame(void)
{
    static uint32_t b0, k0;
    const uint32_t b = plat_buttons(), k = tk_keys, in = (b & ~b0) | (k & ~k0), gone = plat_ms() - ld.t;
    b0 = b, k0 = k;
    if (ld.on == LD_OFF)
        return 0;
    if (ld.on == LD_WAIT && gone >= LD_WAIT_MS)
        ld_go(LD_DONE);
    else if (ld.on == LD_SMP && gone >= LD_STALL_MS) {
        ld.rc = 100;
        ld_go(LD_FAIL);
    } else if (ld.on == LD_FAIL && in) {             /* (that key only puts the message away) */
        ui.btn_used |= b;
        ld_go(LD_OFF);
        return 1;
    } else if ((ld.on == LD_DONE && gone >= LD_DONE_MS) || ((ld.on == LD_WAIT || ld.on == LD_DONE) && (in || seq.playing)))
        ld_go(LD_OFF);                               /* (any key or button: it does what it always does) */
    if (ld.on == LD_OFF)
        return 0;
    ld_draw();
    return 1;
}
