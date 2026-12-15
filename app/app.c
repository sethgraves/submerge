/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Seth Graves; built on fm1-base by Charles Vestal */
/* SUBMERGED for the FM-1: the app. The browser sketch (Submerged sketch) is the reference for the sound; the panel
 * is AMBI-DUB's way of playing (sethgraves/fm1-fog): ride a few knobs like a dub engineer, nothing rides them for you.
 *
 *   K1 FILTER  K2 WATER  K3 ECHO  K4 LENGTH (the chord's hit length)   the main knobs; SELECT resonance
 *   The page buttons, held: K1..K4 play that page while the button is held (let go: the main knobs)
 *     ENV   LOOP    density (the chance a hit plays the chord), layer filter, the sub drone, the tape bed
 *     EDIT  MIX     the loop's level, the loop into the echo, ticks, the clap's level
 *     SEL   KICK    level, tail, saturation, into the echo
 *     HOME  CLAP    where it lands, muffle, tail, into the echo (HOME tapped with no knob turned: the meter)
 *     FX    ECHO    time (1/8, dotted 1/8, 1/4, dotted 1/4), darkness, wow, the water's drift
 *     REC   TOP     a siren tap's burst length, the sirens' level, sonar pings, GRIT (the top crushed)
 *     GLO   ALL     tempo, swing, wobble speed, output (the soft clip's drive)
 *   LFO held + a knob: that knob's wobble depth instead of its value (FILTER, WATER, ECHO, LENGTH, resonance on
 *     SELECT, density, layer filter and the sub drone wobble; 0: still)
 *   F3 NOISE  G3 METAL  A3 BUBBLES: the layers, while held; a layer key held + K1: the layer filter
 *   F#3 WAIL  G#3 ZAP  A#3 ALARM  B3 RISE: the sirens, a burst on a tap, on while held. A siren key held: K1 the
 *     sirens' speed, K2 their pitch, K3 their grit, K4 into the echo
 *   D#4 a clap, played by hand  F#4 the clap on its own (where CLAP says) on / off (lit while on)
 *   Middle C and up: AMBI-DUB's glitch keys, held: C Stutter, D Slow stutter, E Reverse, F Lossy, G Dropout, A Echo
 *     throw, B Filter dive, C# Slicer (every octave)
 *   SELECT resonance  PRESET the chord's shape  OCT- / OCT+ its octave  SEQ the pattern  ALGORITHM the root
 *   ARP the kick on / off  PLAY the pattern on / off (the echo rings on)  SAVE the power-on sound
 *
 * The keys: their analog readings at the stock depth, and a key back down within 50 ms of letting go is the same
 * press (a bounce): JAZZBIENT's, found with KEYTEST on the FM-1.
 * Part of the unity build (device/unity.c, host/plat_host.c), after lib/touch.c. */
#include "fastmath.h"
#include "sub.h"

/* ------------------------------------------------------------ the knobs --- */
enum {
    P_FILTER, P_WATER, P_ECHO, P_DENSITY, P_PRESSURE, P_RES, P_LEN, P_LFILTER,   /* the ones that wobble */
    P_HISS, P_KICK, P_TAIL, P_KDRIVE, P_KSEND, P_NOISE, P_NSEND, P_HATS, P_PINGS,
    P_ETIME, P_DARK, P_WOW, P_MOTION, P_TEMPO, P_SWING, P_WSPEED, P_MASTER,
    P_SBURST, P_SLEVEL, P_SSEND, P_GRIT, P_SGRIT, P_SSPEED, P_SPITCH,
    P_CPLACE, P_CLAP, P_CFILTER, P_CTAIL, P_CSEND, NP
};
#define NWOB 8
static int wob_ok(int p) { return p < NWOB; }
/* short names (the knob row) and long ones (the messages) */
static const char *const P_NAME[NP] = {"FILTER", "WATER", "ECHO", "DENSITY", "SUB", "RES", "LENGTH", "LAYER",
                                       "BED", "LEVEL", "TAIL", "DRIVE", "SEND", "LOOP", "SEND", "TICKS", "PINGS",
                                       "TIME", "DARK", "WOW", "DRIFT", "TEMPO", "SWING", "WOBBLE", "OUTPUT",
                                       "BURST", "SIREN", "SEND", "GRIT", "GRIT", "SPEED", "PITCH",
                                       "LANDS", "CLAP", "MUFFLE", "TAIL", "SEND"};
static const char *const P_LONG[NP] = {"FILTER", "WATER", "ECHO", "DENSITY", "SUB DRONE", "RESONANCE", "HIT LENGTH",
                                       "LAYER FILTER", "TAPE BED", "KICK LEVEL", "KICK TAIL", "KICK SATURATION",
                                       "KICK INTO ECHO", "LOOP LEVEL", "LOOP INTO ECHO", "TICKS", "SONAR PINGS",
                                       "ECHO TIME", "ECHO DARKNESS", "ECHO WOW", "WATER DRIFT", "TEMPO", "SWING",
                                       "WOBBLE SPEED", "OUTPUT", "SIREN BURST", "SIREN LEVEL", "SIREN INTO ECHO",
                                       "GRIT", "SIREN GRIT", "SIREN SPEED", "SIREN PITCH", "CLAP LANDS ON",
                                       "CLAP LEVEL", "CLAP MUFFLE", "CLAP TAIL", "CLAP INTO ECHO"};
/* the sketch's 0..100, but: tempo 80..140; the echo time, the burst and where the clap lands their steps; more
 * room where Seth's settings hit the sketch's top, on the same scale: hit length, the loop and the kick into the
 * echo, the echo's darkness, the clap's tail and into the echo to 150, the layer filter to 125, the sirens into
 * the echo to 200, their grit to 150, their speed and pitch to 125 (siren pitch: the sketch's 0 is 50 here) */
static const uint8_t P_MIN[NP] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 80, 0, 1, 0,
                                  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t P_MAX[NP] = {100, 100, 100, 100, 100, 100, 150, 125, 100, 100, 100, 100, 150, 100, 150, 100,
                                  100, 3, 150, 100, 100, 140, 100, 100, 100, 3, 100, 200, 100, 150, 125, 125,
                                  SB_NCLAP - 2, 100, 100, 150, 150};
static const uint8_t P_STEP[NP] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 1, 2, 2, 2,
                                   1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2};
static const uint8_t MAIN[4] = {P_FILTER, P_WATER, P_ECHO, P_LEN};
#define NPAGE 7
enum { PG_LOOP, PG_MIX, PG_KICK, PG_CLAP, PG_ECHO, PG_TOP, PG_GLOBAL };
static const char *const PAGE_NAME[NPAGE] = {"LOOP", "MIX", "KICK", "CLAP", "ECHO", "TOP", "ALL"};
static const uint8_t PAGE[NPAGE][4] = {{P_DENSITY, P_LFILTER, P_PRESSURE, P_HISS},
                                       {P_NOISE, P_NSEND, P_HATS, P_CLAP},
                                       {P_KICK, P_TAIL, P_KDRIVE, P_KSEND},
                                       {P_CPLACE, P_CFILTER, P_CTAIL, P_CSEND},
                                       {P_ETIME, P_DARK, P_WOW, P_MOTION},
                                       {P_SBURST, P_SLEVEL, P_PINGS, P_GRIT},
                                       {P_TEMPO, P_SWING, P_WSPEED, P_MASTER}};
static const uint8_t PAGE_BTN[NPAGE] = {B_ENV, B_EDIT, B_SEL, B_HOME, B_FX, B_REC, B_GLO};   /* each page's button */
static const uint8_t SIREN_KNOBS[4] = {P_SSPEED, P_SPITCH, P_SGRIT, P_SSEND};   /* a siren key held */
static const char *const SN_NAME[SN_N] = {"WAIL", "ZAP", "ALARM", "RISE"};
static const char *const ET_NAME[SB_NETIME] = {"1/8", "DOTTED 1/8", "1/4", "DOTTED 1/4"};
static const char *const ET_SHORT[SB_NETIME] = {"1/8", "1/8.", "1/4", "1/4."};
static const char *const BURST_NAME[4] = {"1/16", "1/8", "DOTTED 1/8", "1/4"};
static const char *const CP_NAME[SB_NCLAP - 1] = {"EVERY OTHER 3", "EVERY 3", "2 AND 4", "3 AND A GHOST",
                                                  "EVERY FOURTH 3"};
static const char *const CP_SHORT[SB_NCLAP - 1] = {"OTHER", "EVERY", "2+4", "GHOST", "FOURTH"};
static const char *const OCT_NAME[3] = {"LOW", "MID", "HIGH"};
static const char *const L_NAME[3] = {"NOISE", "METAL", "BUBBLES"};

/* -------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x53554234u            /* "SUB4" */
typedef struct {
    uint32_t magic;
    uint8_t key;                         /* the root, 0..11, C..B */
    uint8_t run;                         /* the pattern on at power-on */
    uint8_t v[NP];
    uint8_t wob[NP];                     /* 0..100 (the ones wob_ok says) */
    uint8_t shape, oct, pattern, kick;
    uint8_t clap;                        /* the clap on its own (where CLAP says it lands) */
    uint8_t rsv[3];
} settings_t;
static settings_t set;
static uint8_t set_dirty;
static float live[NP];                   /* the values with their wobble, as the engine hears them */

static void settings_defaults(void)
{
    /* the sketch's power-on sound */
    static const uint8_t D[NP] = {45, 40, 45, 100, 55, 55, 45, 55, 35, 80, 35, 40, 10, 70, 60, 35, 30,
                                  1, 40, 55, 40, 100, 20, 35, 70, 1, 60, 100, 20, 100, 50, 75,
                                  0, 60, 65, 40, 80};
    int i;
    set.magic = SET_MAGIC;
    set.key = 5;                         /* F */
    set.run = 1;
    for (i = 0; i < NP; i++) {
        set.v[i] = D[i];
        set.wob[i] = 0;
    }
    set.wob[P_FILTER] = 25;              /* the sketch's: FILTER wobbles a little from power-on */
    set.shape = SB_SHAPE_MIN7;
    set.oct = 1;
    set.pattern = 0;
    set.kick = 1;
    set.clap = 1;
}

static int settings_ok(void)
{
    int i;
    if (set.magic != SET_MAGIC || set.key > 11 || set.run > 1 || set.shape >= SB_NSHAPE || set.oct > 2
        || set.pattern >= SB_NPAT || set.kick > 1 || set.clap > 1)
        return 0;
    for (i = 0; i < NP; i++)
        if (set.v[i] < P_MIN[i] || set.v[i] > P_MAX[i] || set.wob[i] > 100 || (set.wob[i] && !wob_ok(i)))
            return 0;
    return 1;
}

static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

/* the layers: on while their keys are held */
static uint8_t dn[3];

static void cfg_push(void)               /* the values (with wobble) to the engine */
{
    int i;
    sb_cfg.filter = live[P_FILTER];
    sb_cfg.water = live[P_WATER];
    sb_cfg.echo = live[P_ECHO];
    sb_cfg.pressure = live[P_PRESSURE];
    sb_cfg.res = live[P_RES];
    sb_cfg.len = live[P_LEN];
    sb_cfg.lfilter = live[P_LFILTER];
    sb_cfg.hiss = live[P_HISS];
    sb_cfg.kick = live[P_KICK];
    sb_cfg.tail = live[P_TAIL];
    sb_cfg.kdrive = live[P_KDRIVE];
    sb_cfg.ksend = live[P_KSEND];
    sb_cfg.noise = live[P_NOISE];
    sb_cfg.nsend = live[P_NSEND];
    sb_cfg.hats = live[P_HATS];
    sb_cfg.pings = live[P_PINGS];
    sb_cfg.dark = live[P_DARK];
    sb_cfg.wow = live[P_WOW];
    sb_cfg.motion = live[P_MOTION];
    sb_cfg.swing = live[P_SWING];
    sb_cfg.master = live[P_MASTER];
    sb_cfg.tempo = (float)set.v[P_TEMPO];
    sb_cfg.etime = set.v[P_ETIME];
    sb_cfg.root = set.key;
    sb_cfg.shape = set.shape;
    sb_cfg.oct = set.oct;
    sb_cfg.pattern = set.pattern;
    sb_cfg.run = set.run;
    sb_cfg.kick_on = set.kick;
    sb_cfg.density = live[P_DENSITY];
    sb_cfg.cplace = (uint8_t)(set.clap ? set.v[P_CPLACE] + 1u : 0u);
    sb_cfg.clap = live[P_CLAP];
    sb_cfg.cfilter = live[P_CFILTER];
    sb_cfg.ctail = live[P_CTAIL];
    sb_cfg.csend = live[P_CSEND];
    sb_cfg.grit = live[P_GRIT];
    sb_cfg.slevel = live[P_SLEVEL];
    sb_cfg.ssend = live[P_SSEND];
    sb_cfg.sgrit = live[P_SGRIT];
    sb_cfg.sburst = set.v[P_SBURST];
    sb_cfg.sspeed = live[P_SSPEED];
    sb_cfg.spitch = live[P_SPITCH];
    for (i = 0; i < 3; i++)
        sb_cfg.layer[i] = dn[i];
}

/* the wobble: AMBI-DUB's, one shared LFO, each knob riding it by its own depth, each a little out of step */
static float wob_ph;
static uint32_t wob_ms;
static void wobble(void)
{
    uint32_t now = plat_ms(), i;
    float dt = (float)(now - wob_ms) * 0.001f, sp = (float)set.v[P_WSPEED] * 0.01f;
    wob_ms = now;
    if (dt > 0.2f)
        dt = 0.2f;
    wob_ph += dt * (0.02f + sp * sp * 1.2f) * 6.2831853f;
    if (wob_ph > 6.2831853f * 64.0f)
        wob_ph -= 6.2831853f * 64.0f;
    for (i = 0; i < NP; i++) {
        float v = (float)set.v[i];
        if (wob_ok((int)i) && set.wob[i])
            v = fm_clampf(v + (float)set.wob[i] * 0.5f * fm_sinf(wob_ph + (float)i * 1.7f), (float)P_MIN[i],
                          (float)P_MAX[i]);
        live[i] = v;
    }
    cfg_push();
}

/* the engine in the audio interrupt. MASTER comes already squared (APP_GAIN's default) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    sb_render(lr, n, (float)master_q12 * (1.2f / 4096.0f));
}
void app_overload(void) { sb_shed(); }
void app_panic(void) { sb_panic(); }

void app_init(void)
{
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set);
    if (got != (int)sizeof set || !settings_ok())
        settings_defaults();
    wob_ms = plat_ms();
    wobble();
    sb_init();
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][28];
    uint32_t msg_until;
    uint32_t held, btn;                  /* keys down (after the bounce filter); buttons held */
    uint32_t pend_off[NKEYS];            /* a sensed key let go then, not yet passed on (0: none) */
    int8_t page;                         /* the page whose button is held (-1: the main knobs) */
    uint8_t turned;                      /* a knob turned since that button went down */
    uint32_t page_ms;
    uint8_t lfo, redraw, redraw_ring, redraw_keys, redraw_tabs;
    uint32_t xruns_at, kick_ms, kicks_seen, ping_ms, pings_seen;
} ui;

static void int_text(int32_t v, char *b)
{
    char tt[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        tt[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = tt[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char tt[64];
    for (i = 0; i < 27u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 27u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 2000u;
    ui.redraw = 1;
    if (ann_on()) {
        tt[0] = 0;
        text_cat(tt, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(tt, " ");
            text_cat(tt, ui.msg[1]);
        }
        ann_say(tt, 0, ANN_NOW);
    }
}

static void speak(void)
{
    char tt[64];
    if (ann_on() && ann_where()) {
        tt[0] = 0;
        text_cat(tt, NN[set.key]);
        text_cat(tt, ". ");
        text_cat(tt, sb_shape_name(set.shape));
        text_cat(tt, ". ");
        text_cat(tt, sb_pat_name(set.pattern));
        ann_say(tt, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

/* the layer keys: F3, G3, A3 (keys 0, 2, 4) */
static int layer_of(int note) { return note == 53 ? 0 : note == 55 ? 1 : note == 57 ? 2 : -1; }
static void layer_press(int v)
{
    dn[v] = 1;
    cfg_push();
    ui.redraw_keys = 1;
}
static void layer_release(int v)
{
    dn[v] = 0;
    cfg_push();
    ui.redraw_keys = 1;
}
static int layer_held(void) { return dn[0] || dn[1] || dn[2]; }

/* the sirens: F#3, G#3, A#3, B3 (keys 1, 3, 5, 6). The last one pressed and still held takes the knobs */
static int siren_of(int note) { return note == 54 ? 0 : note == 56 ? 1 : note == 58 ? 2 : note == 59 ? 3 : -1; }
static uint8_t sn_down[SN_N], sn_shown;
static int sn_knobs = -1;                /* the siren the knobs set (-1: none held) */
static void siren_press(int v)
{
    sn_down[v] = 1;
    sn_knobs = v;
    sn_shown = (uint8_t)v;
    sb_siren(v, 1);
    ui.redraw = 1;
}
static void siren_release(int v)
{
    int i;
    sn_down[v] = 0;
    sb_siren(v, 0);
    if (sn_knobs == v) {
        sn_knobs = -1;
        for (i = 0; i < SN_N; i++)
            if (sn_down[i])
                sn_knobs = i;
    }
    ui.redraw = 1;
}

/* middle C and up: the glitch keys, by note in every octave (AMBI-DUB's) */
static const int8_t GLITCH[12] = {FX_STUTTER, FX_SLICER, FX_SLOW, -1, FX_REVERSE, FX_LOSSY, -1, FX_DROP, -1, FX_THROW, -1,
                                  FX_DIVE};
static const char *const FX_NAME[FX_N] = {"STUTTER", "SLOW STUTTER", "REVERSE", "LOSSY", "DROPOUT", "ECHO THROW",
                                          "FILTER DIVE", "SLICER"};
static uint8_t fx_held[FX_N];            /* how many of its keys are down */
static uint8_t sl_shown = 5;             /* the slicer's pattern, as the engine counts it (the first press: 1) */

static void key_down(uint32_t k)
{
    int n = 53 + (int)k, fx;
    if (n < 60) {
        int v = layer_of(n);
        if (v >= 0)
            layer_press(v);
        else if ((v = siren_of(n)) >= 0)
            siren_press(v);
        return;
    }
    if (n == 63) {                       /* D#4: a clap, by hand */
        sb_clap_hit();
        return;
    }
    if (n == 66) {                       /* F#4: the clap on its own, on / off */
        set.clap = (uint8_t)!set.clap;
        set_dirty = 1;
        cfg_push();
        app_say(set.clap ? "CLAP ON" : "CLAP OFF", set.clap ? CP_NAME[set.v[P_CPLACE]] : "");
        return;
    }
    fx = GLITCH[n % 12];
    if (fx < 0)
        return;
    if (fx_held[fx]++ == 0) {
        sb_fx(fx, 1);
        if (fx == FX_SLICER)
            sl_shown = (uint8_t)((sl_shown + 1u) % 6u);
    }
    if (fx == FX_SLICER) {
        char tt[12] = "PATTERN ";
        tt[8] = (char)('1' + sl_shown);
        tt[9] = 0;
        app_say(FX_NAME[fx], tt);
    } else {
        app_say(FX_NAME[fx], "");
    }
}
static void key_up(uint32_t k)
{
    int n = 53 + (int)k, fx;
    if (n < 60) {
        int v = layer_of(n);
        if (v >= 0)
            layer_release(v);
        else if ((v = siren_of(n)) >= 0)
            siren_release(v);
        return;
    }
    if ((fx = GLITCH[n % 12]) < 0)
        return;
    if (fx_held[fx] && --fx_held[fx] == 0)
        sb_fx(fx, 0);
}

static void value_text(int p, int32_t v, char *tt)
{
    if (p == P_ETIME) {
        tt[0] = 0;
        text_cat(tt, ET_NAME[v < 0 ? 0 : v > 3 ? 3 : v]);
        return;
    }
    if (p == P_CPLACE) {
        tt[0] = 0;
        text_cat(tt, CP_NAME[v < 0 ? 0 : v >= SB_NCLAP - 1 ? SB_NCLAP - 2 : v]);
        return;
    }
    if (p == P_SBURST) {
        tt[0] = 0;
        text_cat(tt, BURST_NAME[v < 0 ? 0 : v > 3 ? 3 : v]);
        return;
    }
    int_text(v, tt);
    if (p == P_TEMPO)
        text_cat(tt, " BPM");
    else if (p == P_ECHO && v > 85)
        text_cat(tt, " DANGER");
}

static void knob_turn(int p, int32_t d)
{
    char tt[32];                         /* "LAYER FILTER WOBBLE" and the like */
    if (p == P_RES)
        ui.redraw_ring = 1;              /* (its readout by the chord) */
    if (ui.lfo) {                        /* LFO held: the knob's wobble depth */
        int32_t w;
        if (!wob_ok(p)) {
            app_say(P_LONG[p], "NO WOBBLE");
            return;
        }
        w = clamp((int32_t)set.wob[p] + 2 * d, 0, 100);
        if (w != set.wob[p]) {
            set.wob[p] = (uint8_t)w;
            set_dirty = 1;
        }
        tt[0] = 0;
        text_cat(tt, P_LONG[p]);
        text_cat(tt, " WOBBLE");
        {
            char v[8];
            int_text(w, v);
            app_say(tt, v);
        }
        return;
    }
    {
        int32_t v = clamp((int32_t)set.v[p] + (int32_t)P_STEP[p] * d, P_MIN[p], P_MAX[p]);
        if (v != set.v[p]) {
            set.v[p] = (uint8_t)v;
            set_dirty = 1;
        }
        value_text(p, v, tt);
        app_say(P_LONG[p], tt);
    }
}

/* what K1..K4 play: a held siren's controls, else the layer filter on K1 while a layer key is held, else the
 * latched page, else the main knobs */
static int knob_param(int k)
{
    if (sn_knobs >= 0)
        return SIREN_KNOBS[k];
    if (k == 0 && layer_held())
        return P_LFILTER;
    return ui.page >= 0 ? PAGE[ui.page][k] : MAIN[k];
}

static void meter(void)                  /* for testing: the busiest block since the last look */
{
    char a[32], b[32], v[12];
    a[0] = b[0] = 0;
    text_cat(a, "CPU PEAK ");
    int_text((int32_t)(sb_busy_us * 100u / 5805u), v);
    text_cat(a, v);
    text_cat(a, "%");
    text_cat(b, "DROPOUTS ");
    int_text((int32_t)(plat_xruns() - ui.xruns_at), v);
    text_cat(b, v);
    text_cat(b, " KICKS ");
    int_text((int32_t)sb_kicks, v);
    text_cat(b, v);
    ui.xruns_at = plat_xruns();
    sb_prof_reset();
    app_say(a, b);
}

static void input(void)
{
    uint32_t k, btn = plat_buttons(), now = plat_ms(), raw;
    sense_ev_t e;
    int32_t d;
    while (sense_take(&e)) {             /* the 20 sensed keys */
        k = e.key;
        if (k >= NKEYS)
            continue;
        if (e.type == EV_ON) {
            if (ui.pend_off[k]) {        /* back down within 50 ms: a bounce, the same press */
                ui.pend_off[k] = 0;
            } else if (!(ui.held >> k & 1u)) {
                ui.held |= 1u << k;
                key_down(k);
            }
        } else if (e.type == EV_OFF && (ui.held >> k & 1u)) {
            ui.pend_off[k] = now ? now : 1u;
        }
    }
    for (k = 0; k < NKEYS; k++)
        if (ui.pend_off[k] && now - ui.pend_off[k] >= 50u) {
            ui.pend_off[k] = 0;
            ui.held &= ~(1u << k);
            key_up(k);
        }
    raw = plat_keys();                   /* the top row: on / off only */
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if (sense_is_analog(k))
            continue;
        if ((raw & bit) && !(ui.held & bit)) {
            ui.held |= bit;
            key_down(k);
        } else if (!(raw & bit) && (ui.held & bit)) {
            ui.held &= ~bit;
            key_up(k);
        }
    }
    /* buttons */
    ui.lfo = (uint8_t)((btn >> B_LFO) & 1u);
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        {                                /* a page button held: its page */
            int pg;
            for (pg = 0; pg < NPAGE; pg++)
                if (PAGE_BTN[pg] == k)
                    break;
            if (pg < NPAGE) {
                ui.page = (int8_t)pg;
                ui.page_ms = plat_ms();
                ui.turned = 0;
                ui.redraw = ui.redraw_tabs = 1;
                continue;
            }
        }
        switch (k) {
        case B_OCTDN:                    /* the chord's octave */
        case B_OCTUP:
            if (k == B_OCTDN ? set.oct > 0 : set.oct < 2) {
                set.oct = (uint8_t)(set.oct + (k == B_OCTUP ? 1 : -1));
                set_dirty = 1;
                cfg_push();
            }
            app_say("OCTAVE", OCT_NAME[set.oct]);
            ui.redraw_ring = 1;
            break;
        case B_PLAY:                     /* the pattern on and off; the echo rings on */
            set.run = (uint8_t)!set.run;
            set_dirty = 1;
            cfg_push();
            app_say(set.run ? "PLAYING" : "STOPPED", "");
            ui.redraw_ring = 1;
            break;
        case B_ARP:                      /* the kick on and off */
            set.kick = (uint8_t)!set.kick;
            set_dirty = 1;
            cfg_push();
            app_say(set.kick ? "KICK ON" : "KICK OFF", "");
            break;
        case B_SEQ:                      /* the next pattern */
            set.pattern = (uint8_t)((set.pattern + 1u) % SB_NPAT);
            set_dirty = 1;
            cfg_push();
            app_say("PATTERN", sb_pat_name(set.pattern));
            ui.redraw_ring = 1;
            break;
        case B_SAVE:
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "POWER-ON SOUND");
            } else {
                app_say("SAVE", "FAILED");
            }
            break;
        default:
            break;
        }
        ui.redraw = 1;
    }
    /* a page button let go: back to the main knobs (or to another page button still held). HOME tapped with no knob
     * turned: the meter */
    for (k = 0; k < NPAGE; k++) {
        uint32_t bit = 1u << PAGE_BTN[k];
        if ((ui.btn & bit) && !(btn & bit) && ui.page == (int8_t)k) {
            int o;
            if (k == PG_CLAP && !ui.turned && plat_ms() - ui.page_ms < 400u)
                meter();
            ui.page = -1;
            for (o = 0; o < NPAGE; o++)
                if (btn & (1u << PAGE_BTN[o]))
                    ui.page = (int8_t)o;
        }
    }
    if (btn != ui.btn)
        ui.redraw = ui.redraw_tabs = 1;
    ui.btn = btn;
    /* the encoders */
    if ((d = plat_enc(EN_SELECT)) != 0)   /* the chord's resonance (LFO held: its wobble) */
        knob_turn(P_RES, d);
    if ((d = plat_enc(EN_PRESET)) != 0) {   /* the chord's shape */
        set.shape = (uint8_t)(((int32_t)set.shape + d % SB_NSHAPE + SB_NSHAPE) % SB_NSHAPE);
        set_dirty = 1;
        cfg_push();
        app_say("CHORD", sb_shape_name(set.shape));
    }
    if ((d = plat_enc(EN_ALGO)) != 0) {
        set.key = (uint8_t)(((int32_t)set.key + d % 12 + 12) % 12);
        set_dirty = 1;
        cfg_push();
        app_say("ROOT", NN[set.key]);
    }
    for (k = 0; k < 4; k++)
        if ((d = plat_enc((int)(EN_K1 + k))) != 0) {
            int p = knob_param((int)k);
            ui.turned = 1;
            knob_turn(p, d);
        }
    /* the lights: the latched layers' keys, the held keys; PLAY while the pattern runs, ARP with the kick on, GLO
     * and LFO while held, SAVE when there's something to save */
    {
        uint32_t keys = ui.held | (set.clap ? 1u << (66 - 53) : 0u), b;
        b = (set.run ? 1u << B_PLAY : 0u) | (set.kick ? 1u << B_ARP : 0u) | (ui.page >= 0 ? 1u << PAGE_BTN[ui.page] : 0u)
            | (ui.lfo ? 1u << B_LFO : 0u) | (set_dirty ? 1u << B_SAVE : 0u);
        plat_glow(1);
        plat_leds(b, keys);
    }
}

void app_input_only(void) { input(); }

/* -------------------------------------------------------------- the screen --- */
/* the sketch's colours: abyss teal ground, bone ink, aqua, coral only for the echo's danger zone (and the pings) */
#define C_SBG RGB(6, 21, 25)
#define C_SPANEL RGB(11, 35, 41)
#define C_SLINE RGB(23, 65, 74)
#define C_SINK RGB(230, 239, 233)
#define C_SDIM RGB(143, 176, 173)
#define C_SAQUA RGB(127, 214, 207)
#define C_SCORAL RGB(255, 122, 92)

static void draw_top(void)
{
    char tt[64], n[12];
    uint32_t now = plat_ms(), k;
    /* the header: the name, the root and the tempo */
    cv_begin(240, 30, C_SPANEL);
    cv_text(8, 7, &FONT_B, "SUBMERGED", C_SINK);
    tt[0] = 0;
    text_cat(tt, NN[set.key]);
    text_cat(tt, "  ");
    int_text(set.v[P_TEMPO], n);
    text_cat(tt, n);
    cv_text(232 - text_w(&FONT_B, tt), 7, &FONT_B, tt, C_SDIM);
    cv_blit(0, 0);
    /* the knobs: the main four, or with GLO held the page's; with LFO held their wobble depths. A tick where the
     * knob really is */
    cv_begin(240, 30, C_SBG);
    for (k = 0; k < 4; k++) {
        int p = knob_param((int)k);
        int32_t kx = 8 + (int32_t)k * 58, w, val = set.v[p];
        uint16_t c = ui.page >= 0 ? C_SINK : C_SAQUA;
        if (p == P_ECHO && set.v[p] > 85)
            c = C_SCORAL;
        if (sn_knobs >= 0)
            c = C_SCORAL;
        if (p == P_CPLACE) {
            cv_text(kx, 0, &FONT_XS, CP_SHORT[set.v[p] < SB_NCLAP - 1 ? set.v[p] : 0], ui.lfo ? C_SAQUA : C_SDIM);
        } else if (p == P_ETIME) {
            cv_text(kx, 0, &FONT_XS, ET_SHORT[set.v[p] & 3], ui.lfo ? C_SAQUA : C_SDIM);
        } else {
            cv_text(kx, 0, &FONT_XS, P_NAME[p], ui.lfo ? C_SAQUA : C_SDIM);
        }
        cv_rect(kx, 18, 50, 4, C_SLINE);
        if (ui.lfo) {
            w = wob_ok(p) ? set.wob[p] / 2 : 0;
            cv_rect(kx, 18, w, 4, C_SINK);
        } else {
            w = (val - P_MIN[p]) * 50 / (P_MAX[p] - P_MIN[p]);
            cv_rect(kx, 18, w, 4, c);
            if (wob_ok(p) && set.wob[p])
                cv_rect(kx + (int32_t)((live[p] - P_MIN[p]) * 49.0f / (float)(P_MAX[p] - P_MIN[p])), 15, 2, 10,
                        C_SINK);
        }
    }
    cv_blit(0, 150);
    /* the message: what just changed (over the bottom of the scope) */
    if (now < ui.msg_until) {
        cv_begin(240, 20, C_SLINE);
        tt[0] = 0;
        text_cat(tt, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(tt, "  ");
            text_cat(tt, ui.msg[1]);
        }
        cv_text((240 - text_w(&FONT_XS, tt)) / 2, 2, &FONT_XS, tt, C_SINK);
        cv_blit(0, 126);
    }
}

/* the sonar scope: the 16 steps round a circle, bigger where the pattern hits harder, the sweep on the one playing,
 * the kick pulsing in the middle, a ping a coral contact */
static void draw_ring(void)
{
    uint32_t now = plat_ms(), st;
    int32_t cx = 66, cy = 48, R = 40, h = ui.msg_until > now ? 96 : 116;
    char tt[32];
    cv_begin(240, (uint32_t)h, C_SBG);
    {                                    /* the rings */
        int i, r;
        for (r = 1; r <= 3; r++)
            for (i = 0; i < 48; i++) {
                float a = (float)i * (6.2831853f / 48.0f);
                cv_rect(cx + (int32_t)(fm_cosf(a) * (float)(R * r / 3)), cy + (int32_t)(fm_sinf(a) * (float)(R * r / 3)), 1, 1,
                        C_SLINE);
            }
    }
    if (set.run) {                       /* the sweep */
        float a = (float)sb_step * (6.2831853f / 16.0f) - 1.5707963f;
        cv_line(cx, cy, cx + (int32_t)(fm_cosf(a) * (float)R), cy + (int32_t)(fm_sinf(a) * (float)R), C_SAQUA);
    }
    for (st = 0; st < 16; st++) {        /* the contacts */
        float a = (float)st * (6.2831853f / 16.0f) - 1.5707963f, acc = sb_pat_acc(set.pattern, (int)st);
        int32_t sz = acc > 0.0f ? 3 + (int32_t)(acc * 5.0f) : 2, x = cx + (int32_t)(fm_cosf(a) * (float)R),
                y = cy + (int32_t)(fm_sinf(a) * (float)R);
        uint16_t c = acc > 0.0f ? (acc > 0.7f ? C_SAQUA : C_SDIM) : C_SLINE;
        if (set.run && st == sb_step)
            c = C_SINK;
        cv_rect(x - sz / 2, y - sz / 2, sz, sz, c);
    }
    if (ui.pings_seen && now - ui.ping_ms < 1200u) {   /* a ping: a coral contact half way out */
        float a = (float)sb_ping_step * (6.2831853f / 16.0f) - 1.5707963f;
        int32_t x = cx + (int32_t)(fm_cosf(a) * (float)R * 0.55f), y = cy + (int32_t)(fm_sinf(a) * (float)R * 0.55f);
        int32_t sz = 4 + (int32_t)((now - ui.ping_ms) / 150u);
        cv_rect(x - sz / 2, y - sz / 2, sz, 1, C_SCORAL);
        cv_rect(x - sz / 2, y + sz / 2, sz, 1, C_SCORAL);
        cv_rect(x - sz / 2, y - sz / 2, 1, sz, C_SCORAL);
        cv_rect(x + sz / 2, y - sz / 2, 1, sz + 1, C_SCORAL);
    }
    {                                    /* the kick: the middle, bright for a moment on each */
        uint32_t ago = now - ui.kick_ms;
        int32_t sz = set.kick && ago < 160u ? 10 : 6;
        cv_rect(cx - sz / 2, cy - sz / 2, sz, sz, set.kick && ago < 160u ? C_SINK : C_SLINE);
    }
    /* the chord and the pattern, to the right */
    cv_text(130, 10, &FONT_XS, "CHORD", C_SDIM);
    tt[0] = 0;
    text_cat(tt, sb_shape_name(set.shape));
    cv_text(130, 26, &FONT_B, tt, C_SAQUA);
    tt[0] = 0;
    text_cat(tt, OCT_NAME[set.oct]);
    text_cat(tt, "  RES ");              /* resonance (on SELECT), where it is with its wobble */
    {
        char v[8];
        int_text((int32_t)(live[P_RES] + 0.5f), v);
        text_cat(tt, v);
    }
    if (!sb_siren_on)
        cv_text(130, 46, &FONT_XS, tt, C_SDIM);
    if (sb_siren_on)
        cv_text(130, 46, &FONT_XS, SN_NAME[sn_shown], C_SCORAL);
    cv_text(130, 66, &FONT_XS, "PATTERN", C_SDIM);
    cv_text(130, 80, &FONT_XS, set.run ? sb_pat_name(set.pattern) : "STOPPED", set.run ? C_SINK : C_SCORAL);
    cv_blit(0, 30);
}

static const char *const TAB_NAME[NPAGE] = {"LOOP", "MIX", "KICK", "CLAP", "ECHO", "TOP", "ALL"};
static void draw_tabs(void)              /* the GLO pages, the one SELECT picked lit (bright while GLO is held) */
{
    int i;
    cv_begin(240, 20, C_SBG);
    for (i = 0; i < NPAGE; i++) {
        int32_t x = 1 + i * 34;
        int on = i == ui.page;
        cv_rect(x, 2, 32, 16, on ? C_SAQUA : C_SPANEL);
        cv_text(x + (32 - text_w(&FONT_XS, TAB_NAME[i])) / 2, 2, &FONT_XS, TAB_NAME[i],
                on ? C_SBG : C_SDIM);
    }
    cv_blit(0, 182);
}

static void draw_keys(void)              /* the layer keys, lit while on, with their fade */
{
    int i;
    cv_begin(240, 36, C_SBG);
    for (i = 0; i < 3; i++) {
        static const char *const KN[3] = {"F", "G", "A"};
        int32_t x = 4 + i * 79, w = (int32_t)(sb_layer_lvl[i] * 74.0f);
        int on = dn[i];
        cv_rect(x, 2, 76, 32, C_SPANEL);
        cv_rect(x + 1, 30, w, 3, C_SAQUA);
        cv_text(x + 6, 8, &FONT_XS, KN[i], C_SDIM);
        cv_text(x + 20, 8, &FONT_XS, L_NAME[i], on ? C_SAQUA : C_SDIM);
    }
    cv_blit(0, 204);
}

void app_ui_init(void)
{
    touch_on(1);
    sn_cfg.wait = 0;                     /* the keys as KEYTEST found them (see the top) */
    sn_cfg.drive = 0;
    lcd_fill(0, 0, 240, 240, C_SBG);
    ui.redraw = ui.redraw_ring = ui.redraw_keys = ui.redraw_tabs = 1;
    ui.page = -1;
}

void app_frame(void)
{
    static uint32_t last_msg, last_step = 99, last_lfo, last_wob, last_lvl, last_siren;
    uint32_t now = plat_ms(), lvl;
    input();
    wobble();
    speak();
    if (sb_kicks != ui.kicks_seen) {
        ui.kicks_seen = sb_kicks;
        ui.kick_ms = now;
        ui.redraw_ring = 1;
    }
    if (sb_pings != ui.pings_seen) {
        ui.pings_seen = sb_pings;
        ui.ping_ms = now;
        ui.redraw_ring = 1;
    }
    if ((ui.kicks_seen && now - ui.kick_ms < 320u) || (ui.pings_seen && now - ui.ping_ms < 1300u))
        ui.redraw_ring = 1;              /* (the kick goes out, the ping spreads) */
    if (sb_siren_on != last_siren) {     /* a siren's name by the chord while it sounds */
        last_siren = sb_siren_on;
        ui.redraw_ring = 1;
    }
    if (sb_step != last_step) {
        last_step = sb_step;
        ui.redraw_ring = 1;
    }
    if (ui.lfo != last_lfo) {
        last_lfo = ui.lfo;
        ui.redraw = ui.redraw_tabs = 1;
    }
    if (now - last_wob > 100u) {         /* the wobble's ticks move */
        int i;
        last_wob = now;
        for (i = 0; i < NP; i++)
            if (set.wob[i])
                ui.redraw = 1;
    }
    lvl = (uint32_t)(sb_layer_lvl[0] * 40.0f) + (uint32_t)(sb_layer_lvl[1] * 40.0f) * 41u
          + (uint32_t)(sb_layer_lvl[2] * 40.0f) * 1681u;
    if (lvl != last_lvl) {               /* the layers fading */
        last_lvl = lvl;
        ui.redraw_keys = 1;
    }
    if (ui.msg_until != last_msg && now >= ui.msg_until) {
        last_msg = ui.msg_until;
        ui.redraw = ui.redraw_ring = 1;
    }
    if (ui.redraw_ring) {
        ui.redraw_ring = 0;
        draw_ring();
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw_top();
    }
    if (ui.redraw_tabs) {
        ui.redraw_tabs = 0;
        draw_tabs();
    }
    if (ui.redraw_keys) {
        ui.redraw_keys = 0;
        draw_keys();
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    static const struct {
        const char *name;
        int p;
    } V[] = {{"filter", P_FILTER}, {"water", P_WATER}, {"echo", P_ECHO}, {"pressure", P_PRESSURE},
             {"res", P_RES}, {"len", P_LEN}, {"lfilter", P_LFILTER}, {"hiss", P_HISS}, {"kick_level", P_KICK},
             {"nsend", P_NSEND}, {"etime", P_ETIME}, {"dark", P_DARK}, {"tempo", P_TEMPO}, {"master", P_MASTER},
             {"sburst", P_SBURST}, {"ssend", P_SSEND}, {"grit", P_GRIT}, {"sgrit", P_SGRIT},
             {"sspeed", P_SSPEED}, {"spitch", P_SPITCH}, {"density", P_DENSITY}, {"pressure_sub", P_PRESSURE},
             {"cplace", P_CPLACE}, {"clap_level", P_CLAP}, {"cfilter", P_CFILTER}, {"ctail", P_CTAIL},
             {"csend", P_CSEND}, {"pings", P_PINGS}, {"swing", P_SWING}, {"lfilter_max", P_LFILTER}};
    unsigned i;
    for (i = 0; i < sizeof V / sizeof V[0]; i++) {
        if (!strcmp(what, V[i].name)) {
            *got = set.v[V[i].p];
            return 1;
        }
        if (!strncmp(what, "wob_", 4) && !strcmp(what + 4, V[i].name)) {
            *got = set.wob[V[i].p];
            return 1;
        }
    }
    if (!strcmp(what, "key"))
        *got = set.key;
    else if (!strcmp(what, "run"))
        *got = set.run;
    else if (!strcmp(what, "kick"))
        *got = set.kick;
    else if (!strcmp(what, "shape"))
        *got = set.shape;
    else if (!strcmp(what, "oct"))
        *got = set.oct;
    else if (!strcmp(what, "pattern"))
        *got = set.pattern;
    else if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "noise_on"))
        *got = sb_cfg.layer[0];
    else if (!strcmp(what, "metal_on"))
        *got = sb_cfg.layer[1];
    else if (!strcmp(what, "bubbles_on"))
        *got = sb_cfg.layer[2];
    else if (!strcmp(what, "kicks"))
        *got = (int)sb_kicks;
    else if (!strcmp(what, "hits"))
        *got = (int)sb_hits;
    else if (!strcmp(what, "bad"))
        *got = (int)sb_bad;
    else if (!strcmp(what, "limited"))
        *got = (int)sb_limited;
    else if (!strcmp(what, "slicer"))
        *got = sl_shown;
    else if (!strcmp(what, "clap"))
        *got = set.clap;
    else if (!strcmp(what, "claps"))
        *got = (int)sb_claps;
    else if (!strcmp(what, "siren_knobs"))
        *got = sn_knobs;
    else if (!strcmp(what, "siren_on"))
        *got = sb_siren_on;
    else if (!strcmp(what, "fx_slow"))
        *got = fx_held[FX_SLOW];
    else
        return 0;
    return 1;
}
#endif
