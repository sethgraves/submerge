/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Seth Graves; built on fm1-base by Charles Vestal */
/* SUBMERGED's engine (sub.h). Every figure in seconds, hertz and levels is the sketch's (submerged-sketch.html,
 * class Engine), so the two sound alike; the sketch's names are kept where they help to compare (nE, fe, lg, ...).
 * The glitch keys are AMBI-DUB's (sethgraves/fm1-fog app/dsp/fog.c), moved to where they fit here.
 *
 * How a block runs: the block is cut into pieces at every 32nd sample (where the sketch glides its settings and
 * works out the slow filters) and at every clock event (a 16th, a swung hit). Between pieces, in the flash, the
 * events happen and the coefficients are worked out (tan, exp: things the RAM code may not call); the piece itself
 * runs sample by sample in RAM (sb_run()). */
#include "sub.h"
#include "fastmath.h"
#include "plat.h"                        /* PLAT_RAM_CODE, PLAT_FAR */

#if defined PLAT_HOST
#define SB_POOL
#else
#define SB_POOL __attribute__((section(".pool")))
#endif

volatile sb_cfg_t sb_cfg = {
    45.0f, 40.0f, 45.0f, 55.0f,          /* filter, water, echo, pressure */
    55.0f, 45.0f, 55.0f,                 /* res, len, lfilter */
    70.0f, 60.0f,                        /* noise, nsend */
    80.0f, 35.0f, 40.0f, 10.0f,          /* kick, tail, kdrive, ksend */
    40.0f, 55.0f, 40.0f,                 /* dark, wow, motion */
    35.0f, 30.0f, 35.0f, 70.0f,          /* hats, pings, hiss, master */
    20.0f, 100.0f,                       /* swing, tempo */
    20.0f, 60.0f, 100.0f, 100.0f,        /* grit; the sirens' level, into the echo, grit */
    50.0f, 75.0f,                        /* their speed, pitch (the sketch's 50) */
    5, SB_SHAPE_MIN7, 1, 0, 1, 0, 1, {0, 0, 0}, 1, SB_CLAP_EVERY_OTHER,
    100.0f, 60.0f, 65.0f, 40.0f, 80.0f}; /* density; the clap's level, muffle, tail, into the echo */
volatile uint8_t sb_step, sb_ping_step, sb_siren_on;
volatile uint32_t sb_kicks, sb_pings, sb_hits, sb_chords, sb_claps, sb_limited, sb_bad, sb_busy_us;
volatile float sb_peak, sb_echo_peak, sb_layer_lvl[3];
static volatile uint8_t prof_reset;
void sb_prof_reset(void) { prof_reset = 1; }

/* ------------------------------------------------------------- helpers --- */
/* What the RAM code uses is always inlined and calls nothing in the flash (plat.h PLAT_RAM_CODE) */
#define FDI static inline __attribute__((always_inline))
#define SB_RAM static PLAT_RAM_CODE __attribute__((noinline))
#define TAU 6.2831853f
FDI float f_abs(float x) { return x < 0.0f ? -x : x; }
FDI float f_max(float a, float b) { return a > b ? a : b; }
FDI float f_min(float a, float b) { return a < b ? a : b; }
FDI float f_clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
/* a real number, and not a runaway one (AMBI-DUB's guard, by the bits so no compiler setting takes it away) */
FDI int f_ok(float x)
{
    union {
        float f;
        uint32_t u;
    } b;
    b.f = x;
    return (b.u & 0x7F800000u) != 0x7F800000u && f_abs(x) < 64.0f;
}
static uint32_t rng = 0x2468ACEu;        /* (the sketch's seed) */
FDI uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
FDI float rndf(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }   /* 0..1: the sketch's r01() */
FDI float rnds(void) { return rndf() * 2.0f - 1.0f; }                         /* -1..1: its rnd() */
/* tanh, a 7/6 Pade: within 2e-5 up to 5 (past it tanh is 1 to 1e-4); clamped so it never passes 1 */
FDI float f_tanh(float x)
{
    float z, y;
    x = f_clamp(x, -5.0f, 5.0f);
    z = x * x;
    y = x * (135135.0f + z * (17325.0f + z * (378.0f + z))) / (135135.0f + z * (62370.0f + z * (3150.0f + z * 28.0f)));
    return f_clamp(y, -1.0f, 1.0f);
}
/* sin(2 pi ph) for a phase in [0, 1): fastmath.h's degree-13 polynomial, inlined */
FDI float sin2pi(float ph)
{
    float x = (ph < 0.5f ? ph : ph - 1.0f) * TAU, x2 = x * x, p;
    p = 1.345176048e-10f;
    p = p * x2 - 2.467706523e-08f;
    p = p * x2 + 2.752946668e-06f;
    p = p * x2 - 1.984015614e-04f;
    p = p * x2 + 8.333310417e-03f;
    p = p * x2 - 1.666666459e-01f;
    p = p * x2 + 9.999999946e-01f;
    return p * x;
}
FDI float wrap1(float p) { return p >= 1.0f ? p - 1.0f : p; }
FDI float f_exp2(float x)                /* 2^x for -20..20, to 1e-6 */
{
    union {
        float f;
        uint32_t u;
    } b;
    int32_t i;
    float f, p;
    x = f_clamp(x, -20.0f, 20.0f);
    i = (int32_t)x;
    if ((float)i > x)
        i--;
    f = x - (float)i;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.05550411f + f * (0.009618129f + f * 0.001333355f))));
    b.u = (uint32_t)(i + 127) << 23;
    return p * b.f;
}
/* the sketch's crush: held for `hold` samples, rounded to 1/lev */
typedef struct { float c, h; } crush_t;
FDI float crush(crush_t *z, float x, float hold, float lev)
{
    if (hold <= 1.0001f && lev > 16000.0f)
        return x;
    z->c += 1.0f;
    if (z->c >= hold) {
        float v = x * lev;
        z->c -= hold;
        z->h = (float)(int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f)) / lev;
    }
    return z->h;
}
FDI float f_sqrt(float x)                /* fastmath.h's, inlined */
{
    union {
        float f;
        uint32_t u;
    } b;
    float y;
    if (x <= 0.0f)
        return 0.0f;
    b.f = x;
    b.u = 0x5F375A86u - (b.u >> 1);
    y = b.f;
    y = y * (1.5f - 0.5f * x * y * y);
    y = y * (1.5f - 0.5f * x * y * y);
    y = y * (1.5f - 0.5f * x * y * y);
    return x * y;
}
FDI float blep(float t, float dt)        /* polyBLEP: a saw's step, rounded (the sketch's saws are bare; these alias
                                          * less on the FM-1's 44.1 kHz) */
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
/* the sketch's state-variable filter (Simper's): g = tan(pi fc / sr), k = 1/Q; low and band out */
typedef struct { float a, b; } svf_t;
FDI void svf(svf_t *s, float x, float g, float k, float *lo, float *bp)
{
    float a1 = 1.0f / (1.0f + g * (g + k)), v3 = x - s->b, v1 = a1 * s->a + g * a1 * v3, v2 = s->b + g * v1;
    s->a = 2.0f * v1 - s->a;
    s->b = 2.0f * v2 - s->b;
    *lo = v2;
    *bp = v1;
}
#define K1 1.12f                         /* the sketch's K1: the echo's filters, the bed */

/* in the flash only */
static float tanw(float hz)              /* the sketch's tanw: clamped 10 Hz .. 0.45 sr */
{
    float w = 3.1415927f * fm_clampf(hz, 10.0f, SB_SR * 0.45f) / SB_SR;
    return fm_sinf(w) / fm_cosf(w);
}
static float kexp(float s) { return fm_expf(-1.0f / (s * SB_SR)); }   /* Math.exp(-1/(s*sr)) */
static float powk(float k, uint32_t m) { return m ? fm_exp2f((float)m * fm_log2f(k)) : 1.0f; }   /* k^m, 0 < k < 1 */
static int32_t ceil_i(float x)
{
    int32_t i = (int32_t)x;
    if ((float)i < x)
        i++;
    return i;
}

/* ---------------------------------------------------------- the queue --- */
enum { EV_FX = 1, EV_SIREN, EV_CLAP };
typedef struct { uint8_t type, arg; } ev_t;
#define NQ 16u
static ev_t q[NQ];
static volatile uint32_t q_w, q_r;
void sb_fx(int fx, int on)
{
    if (fx < 0 || fx >= FX_N || q_w - q_r >= NQ)
        return;
    q[q_w % NQ].type = EV_FX;
    q[q_w % NQ].arg = (uint8_t)(fx | (on ? 0x80 : 0));
    q_w++;
}

void sb_siren(int mode, int on)
{
    if (mode < 0 || mode >= SN_N || q_w - q_r >= NQ)
        return;
    q[q_w % NQ].type = EV_SIREN;
    q[q_w % NQ].arg = (uint8_t)(mode | (on ? 0x80 : 0));
    q_w++;
}

void sb_clap_hit(void)
{
    if (q_w - q_r >= NQ)
        return;
    q[q_w % NQ].type = EV_CLAP;
    q[q_w % NQ].arg = 0;
    q_w++;
}

/* ------------------------------------------------------- the sketch's tables --- */
/* the loop's patterns: an accent per 16th, 0 is a rest */
static const float PAT[SB_NPAT][16] = {
    {0, 0, .6f, 0, 0, 0, .85f, .3f, 0, 0, .6f, 0, 0, .4f, .9f, 0},                     /* PRESSURE: chugs round the off-beat */
    {.3f, .2f, .9f, .2f, .3f, .2f, .9f, .4f, .3f, .2f, .9f, .2f, .3f, .5f, .9f, .3f},  /* BALLAST: every 16th */
    {0, .7f, 0, .5f, 0, 0, .8f, 0, .6f, 0, 0, .7f, 0, .5f, 0, .8f},                    /* BIOKINETIC: scattered */
    {0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, .5f}};                               /* SPARSE: two breaths a bar */
static const char *const PAT_NAME[SB_NPAT] = {"PRESSURE", "BALLAST", "BIOKINETIC", "SPARSE"};
/* the ticks: a chance per 16th (the off-beat almost always) */
static const float HP[16] = {.1f, .25f, .92f, .3f, .1f, .3f, .92f, .45f, .1f, .25f, .92f, .3f, .15f, .4f, .92f, .5f};
#define G1 0.085f                        /* METAL's level */
#define G2 0.18f                         /* BUBBLES' */
#define G3 0.4f                          /* the chord's */
/* the chord shapes (semitones) */
static const uint8_t SH_N[SB_NSHAPE] = {4, 5, 4, 3};
static const uint8_t SH[SB_NSHAPE][5] = {{0, 3, 7, 10}, {0, 3, 7, 10, 14}, {0, 5, 10, 15}, {0, 7, 12}};
static const char *const SH_NAME[SB_NSHAPE] = {"MINOR 7", "MINOR 9", "FOURTHS", "FIFTH"};
/* METAL: four modes of a struck bar */
static const float MR[4] = {1.0f, 2.756f, 5.404f, 8.933f}, MA[4] = {1.0f, 0.7f, 0.5f, 0.35f};
const char *sb_pat_name(int p) { return PAT_NAME[p < 0 || p >= SB_NPAT ? 0 : p]; }
const char *sb_shape_name(int s) { return SH_NAME[s < 0 || s >= SB_NSHAPE ? 0 : s]; }
float sb_pat_acc(int p, int st) { return PAT[p < 0 || p >= SB_NPAT ? 0 : p][st & 15]; }

/* ------------------------------------------------------------ the state --- */
/* the settings glided as the sketch's (every 32 samples, 50 ms): t the targets, c where they are */
enum { T_CUT, T_LCUT, T_Q, T_WATER, T_WQ, T_PM, T_ELV, T_FB, T_DRV, T_SUB, T_NLV, T_NSEND, T_KLV, T_KSEND, T_HATS,
       T_ELP, T_WOW, T_MOTION, T_HISS, T_MST, T_EIN, NT };
static float t[NT], c[NT];
/* the sketch's other settings, used as they are (set()) */
static struct {
    float root, beat, stepLen, swingS, pump, kDecay, kDrv, kDn, nDec, fenv, pingRate, ed_to, len, res;
    float chInc[10], chGain;
    int nc;
    uint8_t pattern, kickOn, layer[3], sburst, cplace;
    float density;
} s;
/* the kick */
static struct {
    float ph, pe, ae, ce, kp, ka, kc, lka;   /* lka: log2(ka) */
    svf_t f;
    uint8_t on;
} kk;
static float pumpE, duck = 1.0f;
static float ph1, ph2;                   /* the sub drone */
static float nE, nPeak, fe, nl, nsrc, bubV;
static uint8_t nAtk;
static float cE, cPeak;                  /* the chord's own envelope: only the hits DENSITY lets through */
static uint8_t cAtk;
static int32_t bar = -1;                 /* bars since PLAY (the clap's every other and every fourth) */
static struct {                          /* the clap */
    uint32_t t, t1, t2, toff;
    float amp, eb, et;
    svf_t bp, lp;
    uint8_t on;
} cl;
static float lg[3];                      /* the layers' fades */
static svf_t cf, nf, mr[4], hf, ehp, elp, hsL, hsR, wL, wR;
static float mg[4], chPh[10];
typedef struct {
    float ph, f, e, a, amp, dec, rk;
    uint32_t wait;
    uint8_t on;
} bub_t;
static bub_t bub[8];
static float hE, hDec, hG = 0.5f;
static struct {
    float ph, f, e, a, gl, dec;
    uint8_t on;
} pg;
static int pingStep = -1;
static float apL[8], apR[8], pfL, pfR, aL, aR;
static float wowPh, fltPh, elEnv, elG = 1.0f, lfoW, lfoP, br;
static float gL, kw = 1.0f, gW;
/* the siren, and GRIT (the sketch's crushes) */
static struct {
    float env, ph, lph, burst, hn;
    int32_t gn;
    uint8_t held, mode, mute;
} sn;
static crush_t crL, crR, crS;
static struct {
    float base[SN_N], spd[SN_N], lv, send, drv, dn_inv, hold, lev, brk, crHold, crLev, kSa, kSr;
    float clLv, clSend, clG, clGb, clKb, clKt;   /* the clap */
} sp;
/* the clock */
static float clk;
static uint8_t step = 15, pend, playing;
static uint32_t gs, fire_at;             /* the sample count; when the swung hit is due */
/* the echo: AMBI-DUB's 16-bit memory, longer: a dotted quarter at 80 bpm (1.125 s) with the wow on top */
#define EN 50176u                        /* 1.138 s */
#define ES 8192.0f                       /* 16-bit, room to +-4 */
static int16_t eb[EN] SB_POOL;
static uint32_t ew;
static float ed;

/* what a piece needs, worked out in the flash */
static struct {
    float kg, dkg, gM, dgM, gLy, dgLy;   /* the kick's, the chord's and the layers' filters, glided */
    float kq, kq08, km, nbk;             /* from the resonance */
    float kinc, sinc, kdn_inv, gEhp, gH, pmn, bth;
    float eg, deg, dvg, ddvg;            /* the echo leveler's gain; Filter dive's filter */
    float kLin, kLout, kAtk, kPump, kDuck, feDec, edK, k100, sd, gk, gkf;
    float gain;
    uint8_t pre;                         /* a glitch before the echo playing */
    uint8_t slicer;
} sg;

/* ------------------------------------------------- the glitches, before the echo --- */
/* AMBI-DUB's first glitch unit, on the loop (the chord and the layers) before the echo, so its tails smear what it
 * does. Each fades in while its key is held and back out when let go, and they stack.
 *   Slow stutter: the beat from the last kick on at half speed (an octave down, twice as long)
 *   Lossy: a starved low-bitrate stream (a 512-point FFT every 256 samples, the quiet bins and the top dropped)
 *   Dropout: soft, ragged gaps, an eighth at a time */
static uint8_t gfx[FX_N];
#define PN 32768u                        /* the beat's memory: a beat at 80 bpm is 33075 samples (the loop: a little
                                          * less there) */
#define PS 8192.0f
static int16_t pring[PN] SB_POOL;
static uint32_t pw;
static struct {
    uint32_t len, fade;
    float pos, rate;
    uint8_t on;
} ploop;
static uint8_t ploop_on;
static float plm;
#define FN 512u
#define HOP 256u
static float l_hist[FN] SB_POOL, l_acc[2u * FN] SB_POOL, l_re[FN] SB_POOL, l_im[FN] SB_POOL;
static float l_win[FN] SB_POOL, l_cos[FN / 2u] SB_POOL, l_sin[FN / 2u] SB_POOL;
static uint32_t l_fi, l_cnt, l_ap, l_cut;
static float l_cm;
static float d_gate = 1.0f, d_gt = 1.0f;
static int32_t d_gn;

static void lossy_init(void)
{
    uint32_t k;
    for (k = 0; k < FN; k++)
        l_win[k] = fm_sqrtf(0.5f - 0.5f * fm_cosf(TAU * (float)k / (float)FN));
    for (k = 0; k < FN / 2u; k++) {
        l_cos[k] = fm_cosf(TAU * (float)k / (float)FN);
        l_sin[k] = fm_sinf(TAU * (float)k / (float)FN);
    }
    l_cut = (uint32_t)(4200.0f / (SB_SR / (float)FN));
}

SB_RAM void fft(float *re, float *im, int inv)   /* radix 2, in place; the inverse scaled by 1/N */
{
    uint32_t i, j = 0, len, k, b;
    for (i = 1; i < FN; i++) {
        for (b = FN >> 1; j & b; b >>= 1)
            j ^= b;
        j ^= b;
        if (i < j) {
            float x = re[i];
            re[i] = re[j];
            re[j] = x;
            x = im[i];
            im[i] = im[j];
            im[j] = x;
        }
    }
    for (len = 2; len <= FN; len <<= 1) {
        uint32_t half = len >> 1, st = FN / len;
        for (i = 0; i < FN; i += len)
            for (k = 0; k < half; k++) {
                float wr = l_cos[k * st], wi = inv ? l_sin[k * st] : -l_sin[k * st];
                uint32_t a = i + k, cc = a + half;
                float vr = re[cc] * wr - im[cc] * wi, vi = re[cc] * wi + im[cc] * wr;
                re[cc] = re[a] - vr;
                im[cc] = im[a] - vi;
                re[a] += vr;
                im[a] += vi;
            }
    }
    if (inv)
        for (i = 0; i < FN; i++) {
            re[i] *= 1.0f / (float)FN;
            im[i] *= 1.0f / (float)FN;
        }
}

SB_RAM void lossy_frame(void)
{
    uint32_t k, half = FN / 2u;
    float mx = 0.0f, st;
    for (k = 0; k < FN; k++) {
        l_re[k] = l_hist[(l_fi + k) & (FN - 1u)] * l_win[k];
        l_im[k] = 0.0f;
    }
    fft(l_re, l_im, 0);
    for (k = 0; k <= half; k++) {
        float m = l_re[k] * l_re[k] + l_im[k] * l_im[k];
        if (m > mx)
            mx = m;
    }
    mx = f_sqrt(mx);
    if (!(mx >= 1e-7f))                  /* a silent frame (or a bad one): nothing added */
        return;
    st = mx * 0.14f;
    for (k = 0; k <= half; k++) {
        float m = f_sqrt(l_re[k] * l_re[k] + l_im[k] * l_im[k]);
        if (k > l_cut || m < mx * 0.07f || rndf() < 0.12f) {
            l_re[k] = l_im[k] = 0.0f;
        } else {
            float qm = (float)(int32_t)(m / st + 0.5f) * st, g;
            if (qm < st)
                qm = st;
            g = qm / (m > 0.0f ? m : 1.0f);
            l_re[k] *= g;
            l_im[k] *= g;
        }
        if (k > 0 && k < half) {
            l_re[FN - k] = l_re[k];
            l_im[FN - k] = -l_im[k];
        }
    }
    fft(l_re, l_im, 1);
    for (k = 0; k < FN; k++)
        l_acc[(l_ap + k) & (2u * FN - 1u)] += l_re[k] * l_win[k];
}

static void ploop_pick(float sd)         /* Slow stutter pressed or let go */
{
    if (gfx[FX_SLOW]) {
        uint32_t len = (uint32_t)(sd * 4.0f);
        if (len > PN - 8u)
            len = PN - 8u;
        ploop.len = len;
        ploop.pos = 0.0f;
        ploop.rate = 0.5f;
        ploop.fade = 3000u;
        ploop.on = 1;
    }
    ploop_on = gfx[FX_SLOW];
}

#define PRE_FIN (1.0f / (0.03f * SB_SR))
#define PRE_FOUT (1.0f / (0.6f * SB_SR))
#define PRE_CIN (1.0f / (0.05f * SB_SR))
#define PRE_COUT (1.0f / (0.2f * SB_SR))
#define PRE_GK (1.0f / (0.02f * SB_SR))
FDI float pre_one(float v)               /* one sample of the loop, before the echo */
{
    float lt;
    if (!sg.pre) {                       /* nothing playing: keep the memories filled */
        if (pw < PN)
            pring[pw++] = (int16_t)(f_clamp(v, -3.99f, 3.99f) * PS);
        l_hist[l_fi] = v;
        l_fi = (l_fi + 1u) & (FN - 1u);
        l_acc[l_ap] = 0.0f;
        l_ap = (l_ap + 1u) & (2u * FN - 1u);
        return v;
    }
    if (!f_ok(v))
        v = 0.0f;
    if (pw < PN && (!ploop.on || pw < ploop.len))
        pring[pw++] = (int16_t)(f_clamp(v, -3.99f, 3.99f) * PS);
    /* Slow stutter */
    lt = ploop_on ? 1.0f : 0.0f;
    plm += lt > plm ? f_min(PRE_FIN, lt - plm) : -f_min(PRE_FOUT, plm - lt);
    if (ploop.on && plm > 0.0f) {
        float p = ploop.pos, w, a, b, fr, r;
        uint32_t ip = (uint32_t)p;
        w = f_min(1.0f, f_min(p / (float)ploop.fade, ((float)ploop.len - p) / (float)ploop.fade));
        fr = p - (float)ip;
        a = (float)pring[ip & (PN - 1u)];
        b = (float)pring[(ip + 1u) & (PN - 1u)];
        r = (a + (b - a) * fr) * (1.0f / PS);
        v = v * (1.0f - plm) + r * w * plm;
        ploop.pos += ploop.rate;
        if (ploop.pos >= (float)ploop.len)
            ploop.pos -= (float)ploop.len;
    } else if (!ploop_on) {
        ploop.on = 0;
    }
    /* Lossy */
    lt = gfx[FX_LOSSY] ? 1.0f : 0.0f;
    l_cm += lt > l_cm ? f_min(PRE_CIN, lt - l_cm) : -f_min(PRE_COUT, l_cm - lt);
    l_hist[l_fi] = v;
    l_fi = (l_fi + 1u) & (FN - 1u);
    if (l_cm > 0.0f) {
        float wl;
        if (++l_cnt >= HOP) {
            l_cnt = 0;
            lossy_frame();
        }
        wl = (float)(int32_t)(l_acc[l_ap] * 20.0f + (l_acc[l_ap] >= 0.0f ? 0.5f : -0.5f)) * 0.05f;
        v = v * (1.0f - l_cm) + wl * 1.25f * l_cm;
    }
    l_acc[l_ap] = 0.0f;
    l_ap = (l_ap + 1u) & (2u * FN - 1u);
    /* Dropout */
    if (gfx[FX_DROP]) {
        if (d_gn-- <= 0) {
            d_gn = (int32_t)(sg.sd * 2.0f);
            d_gt = rndf() < 0.55f ? 1.0f : 0.05f;
        }
    } else {
        d_gt = 1.0f;
    }
    d_gate += (d_gt - d_gate) * PRE_GK;
    v *= d_gate;
    if (!f_ok(v)) {
        v = 0.0f;
        sb_bad++;
    }
    return v;
}

/* -------------------------------------------------- the glitches, after the echo --- */
/* AMBI-DUB's second unit, on the whole mix after the water, before the soft clip.
 *   Stutter: the last 16th again and again. Reverse: the last beat backwards (held with Stutter, it wins)
 *   Slicer: straight 16ths on the tempo, each open for its first 55 %; each press the next of six patterns
 *   Echo throw (in the echo's settings): instant overkill while held
 *   Filter dive: a resonant low-pass down to 170 Hz while held (0.4 s), back up slowly (1.1 s) */
#define QN 32768u
static int16_t qring[2][QN] SB_POOL;
static uint32_t qw;
static struct {
    uint32_t len, start, fade;
    float pos;
    uint8_t on, rev;
} qloop;
static uint8_t qloop_on;
static float qlm;
static const float SL[6][16] = {
    {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
    {1, .5f, 1, .5f, 1, .5f, 1, .5f, 1, .5f, 1, .5f, 1, .5f, 1, .5f},
    {1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0},
    {1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 1, 1},
    {1, .4f, .7f, 1, .4f, .7f, 1, .4f, .7f, 1, .4f, .7f, 1, .6f, 1, .6f},
    {1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 1, 0}};
static int sl_idx = -1;
static float sl_rem = 1.0f, sl_g = 1.0f;
static uint32_t sl_st;
static float dv_hz = 20000.0f;
static svf_t dv[2];

static void qloop_pick(float sd)
{
    uint32_t len = 0;
    uint8_t rev = 0;
    if (gfx[FX_REVERSE]) {
        len = (uint32_t)(sd * 4.0f);
        rev = 1;
    } else if (gfx[FX_STUTTER]) {
        len = (uint32_t)sd;
    }
    if (len) {
        if (len > QN - 8u)
            len = QN - 8u;
        qloop.len = len;
        qloop.start = (qw - len) & (QN - 1u);
        qloop.pos = 0.0f;
        qloop.rev = rev;
        qloop.fade = rev ? 480u : 360u;
        qloop.on = 1;
    }
    qloop_on = len != 0;
}

#define Q_FI (1.0f / (0.03f * SB_SR))
#define Q_FO (1.0f / (0.12f * SB_SR))
FDI void post_one(float *pl, float *pr, float dvg)
{
    float l = *pl, r = *pr, lo, tg, ph;
    /* Filter dive (open, it passes all but a little bump near 18 kHz) */
    svf(&dv[0], l, dvg, 0.631f, &l, &lo);
    svf(&dv[1], r, dvg, 0.631f, &r, &lo);
    /* Stutter and Reverse: the mix's memory stops while a loop plays */
    if (!qloop.on) {
        qring[0][qw] = (int16_t)(f_clamp(l, -3.99f, 3.99f) * 8192.0f);
        qring[1][qw] = (int16_t)(f_clamp(r, -3.99f, 3.99f) * 8192.0f);
        qw = (qw + 1u) & (QN - 1u);
    }
    tg = qloop_on ? 1.0f : 0.0f;
    qlm += tg > qlm ? f_min(Q_FI, tg - qlm) : -f_min(Q_FO, qlm - tg);
    if (qloop.on && qlm > 0.0f) {
        uint32_t ip = (uint32_t)qloop.pos, ia;
        float p = qloop.rev ? (float)(qloop.len - 1u - ip) : (float)ip, w = (float)ip / (float)qloop.fade,
              w2 = (float)(qloop.len - ip) / (float)qloop.fade;
        w = f_min(f_min(w, w2), 1.0f);
        ia = (qloop.start + (uint32_t)p) & (QN - 1u);
        l = l * (1.0f - qlm) + (float)qring[0][ia] * (1.0f / 8192.0f) * w * qlm;
        r = r * (1.0f - qlm) + (float)qring[1][ia] * (1.0f / 8192.0f) * w * qlm;
        qloop.pos += 1.0f;
        if (qloop.pos >= (float)qloop.len)
            qloop.pos -= (float)qloop.len;
    } else if (!qloop_on) {
        qloop.on = 0;
    }
    /* Slicer: its clock always runs (in step with the pattern's while it plays) */
    tg = 1.0f;
    sl_rem -= 1.0f;
    if (sl_rem <= 0.0f) {
        sl_rem += sg.sd;
        sl_st++;
    }
    ph = 1.0f - sl_rem / sg.sd;
    if (sg.slicer && sl_idx >= 0) {
        tg = SL[sl_idx][sl_st & 15u];
        if (ph > 0.55f)
            tg = 0.0f;
    }
    sl_g += (tg - sl_g) * (tg < sl_g ? 1.0f / (0.004f * SB_SR) : 1.0f / (0.002f * SB_SR));
    *pl = l * sl_g;
    *pr = r * sl_g;
}

/* ----------------------------------------------------------- the render --- */
/* The sketch's render(), one piece of m samples at a time, the coefficients in sg */
#define LIM_T 0.89f                      /* the limiter after MASTER: nothing past -1 dB */
static float gain_now, lim_env;
static uint32_t r_limited, r_bad;
static float r_pk, r_epk;
static int32_t *r_out;

SB_RAM void sb_run(uint32_t m)
{
    uint32_t i, j;
    int32_t *out = r_out;
    float kg = sg.kg, gM = sg.gM, gLy = sg.gLy, eg = sg.eg, dvg = sg.dvg, pk = r_pk, epk = r_epk;
    for (i = 0; i < m; i++) {
        float W0, W1, W2, ko = 0.0f, sb, lp = 0.0f, no, ho = 0.0f, po = 0.0f, so = 0.0f, co = 0.0f, ein, y, eo, top, l, r, lo, bp, nb = 0.0f;
        /* the layers fade in (0.4 s) and out (0.8 s) */
        for (j = 0; j < 3; j++) {
            float g = lg[j], h = s.layer[j] ? 1.0f : 0.0f;
            lg[j] = g + (h - g) * (h > g ? sg.kLin : sg.kLout);
        }
        W0 = lg[0];
        W1 = lg[1];
        W2 = lg[2];
        /* the kick: a sine falling onto the root, driven, through a low-pass that closes as it dies */
        if (kk.on) {
            float x;
            kk.ph += sg.kinc * (1.0f + 2.3f * kk.pe);
            kk.ph = wrap1(kk.ph);
            x = f_tanh(s.kDrv * sin2pi(kk.ph)) * sg.kdn_inv * kk.ae + rnds() * 0.25f * kk.ce;
            svf(&kk.f, x, kg, 0.6f, &lo, &bp);
            ko = lo * c[T_KLV];
            kk.pe *= kk.kp;
            kk.ae *= kk.ka;
            kk.ce *= kk.kc;
            if (kk.ae < 3e-4f)
                kk.on = 0;
        }
        kg += sg.dkg;
        /* the pump */
        pumpE *= sg.kPump;
        duck += ((1.0f - s.pump * pumpE) - duck) * sg.kDuck;
        /* the sub drone: two sines on the root a little apart, plus the octave so small speakers hear it */
        ph1 = wrap1(ph1 + sg.sinc);
        ph2 = wrap1(ph2 + sg.sinc * 1.0035f);
        {
            float o = ph1 + ph1;
            o = wrap1(o);
            sb = f_tanh(1.4f * (sin2pi(ph1) * 0.65f + sin2pi(ph2) * 0.35f + 0.25f * sin2pi(o))) * c[T_SUB] * duck;
        }
        /* the hits' envelope: up in 3 ms, then down as LENGTH says */
        if (nAtk) {
            nE += (nPeak * 1.1f - nE) * sg.kAtk;
            if (nE >= nPeak) {
                nE = nPeak;
                nAtk = 0;
            }
        } else {
            nE *= s.nDec;
        }
        if (cAtk) {                      /* the chord's: the same shape */
            cE += (cPeak * 1.1f - cE) * sg.kAtk;
            if (cE >= cPeak) {
                cE = cPeak;
                cAtk = 0;
            }
        } else {
            cE *= s.nDec;
        }
        /* the layers' sources */
        if (W0 > 1e-3f || W1 > 1e-3f) {
            float w = rnds();
            nl += 0.25f * (w - nl);
            nsrc = 0.45f * w + 1.1f * nl;
        }
        if (W2 > 1e-3f) {                /* BUBBLES: short rising chirps scattered through each hit's 16th */
            float bb = 0.0f;
            for (j = 0; j < 8; j++) {
                bub_t *u = &bub[j];
                if (!u->on)
                    continue;
                if (u->wait) {
                    u->wait--;
                    continue;
                }
                u->ph += u->f * (1.0f / SB_SR);
                u->ph -= (float)(int32_t)u->ph;
                u->f *= u->rk;
                u->a = f_min(1.0f, u->a + 1.0f / (0.001f * SB_SR));
                bb += sin2pi(u->ph) * u->e * u->a * u->amp;
                u->e *= u->dec;
                if (u->e < 1e-4f)
                    u->on = 0;
            }
            bubV = bb * G2;
        }
        /* GHOST CHORD: detuned saw pairs */
        {
            float x = 0.0f;
            for (j = 0; j < (uint32_t)s.nc; j++) {
                float p = chPh[j], d = s.chInc[j];
                x += p + p - 1.0f - blep(p, d);
                chPh[j] = wrap1(p + d);
            }
            x *= s.chGain;
            /* the loop: the chord through FILTER, the layers through LAYER FILTER */
            if (W0 > 1e-3f || W1 > 1e-3f) {
                svf(&nf, nsrc, gLy, sg.kq, &lo, &bp);
                nb = bp * sg.nbk * nE;
            }
            if (W0 > 1e-3f)
                lp += nb * W0;
            if (W1 > 1e-3f) {            /* METAL: the hit rings four tuned modes of a struck bar */
                float mm = 0.0f;
                for (j = 0; j < 4; j++) {
                    svf(&mr[j], nb, mg[j], sg.km, &lo, &bp);
                    mm += bp * MA[j];
                }
                lp += mm * G1 * W1;
            }
            if (W2 > 1e-3f)
                lp += bubV * W2;
            svf(&cf, x, gM, sg.kq08, &lo, &bp);
            lp += lo * cE * G3;
        }
        gM += sg.dgM;
        gLy += sg.dgLy;
        no = lp * c[T_NLV] * (1.0f - 0.5f * s.pump * pumpE);
        no = pre_one(no);
        /* the ticks */
        hE *= hDec;
        if (hE > 1e-4f) {
            svf(&hf, rnds(), hG, 0.7f, &lo, &bp);
            ho = bp * 0.7f * hE * c[T_HATS] * 0.42f;
        }
        /* the sonar ping */
        if (pg.on) {
            pg.ph = wrap1(pg.ph + pg.f * (1.0f / SB_SR));
            pg.f *= pg.gl;
            pg.a = f_min(1.0f, pg.a + 1.0f / (0.002f * SB_SR));
            po = sin2pi(pg.ph) * pg.a * pg.e * 0.28f;
            pg.e *= pg.dec;
            if (pg.e < 1e-4f)
                pg.on = 0;
        }
        /* the siren: WAIL (a triangle sweep), ZAP (a falling zap every 16th), ALARM (two tones), RISE (rising
         * sweeps) */
        if (sn.burst > 0.0f)
            sn.burst -= 1.0f;
        {
            float gt = (sn.held || sn.burst > 0.0f) ? 1.0f : 0.0f;
            sn.env += (gt - sn.env) * (gt > sn.env ? sp.kSa : sp.kSr);
        }
        if (sn.env > 1e-4f) {
            uint32_t m = sn.mode;
            float b = sp.base[m], rate, L, f, x;
            rate = m == SN_WAIL ? 5.5f * sp.spd[m] : m == SN_ZAP ? SB_SR / sg.sd : m == SN_ALARM ? 3.5f * sp.spd[m]
                                                                                                : 1.6f * sp.spd[m];
            sn.lph = wrap1(sn.lph + rate * (1.0f / SB_SR));
            L = sn.lph;
            if (m == SN_WAIL)
                f = b * f_exp2((1.0f - 4.0f * f_abs(L - 0.5f)) * (7.0f / 12.0f));
            else if (m == SN_ZAP)
                f = b * 2.0f * f_exp2(-L * 3.5f);
            else if (m == SN_ALARM)
                f = b * (L < 0.5f ? 1.0f : 1.335f);
            else
                f = b * 0.5f * f_exp2(L * 2.0f);
            sn.ph += f * (1.0f / SB_SR);
            sn.ph -= (float)(int32_t)sn.ph;
            x = f_tanh(sp.drv * sin2pi(sn.ph)) * sp.dn_inv;
            /* the siren's crush; past 100 its steps come at ragged lengths and it breaks into pieces (chunks of
             * 10 to 50 ms, more of them silent the higher it goes: at 150 about a fifth) */
            crS.c += 1.0f;
            if (crS.c >= sn.hn) {
                float v = x * sp.lev;
                crS.c -= sn.hn;
                sn.hn = f_max(1.0f, sp.hold * (1.0f + sp.brk * 1.5f * (rndf() * 2.0f - 1.0f)));
                crS.h = (float)(int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f)) / sp.lev;
            }
            if (--sn.gn <= 0) {
                sn.gn = (int32_t)((0.01f + 0.04f * rndf()) * SB_SR);
                sn.mute = (uint8_t)(sp.brk > 0.0f && rndf() < sp.brk * 0.4f);
            }
            so = (sn.mute ? 0.0f : crS.h) * sn.env * sp.lv;
        }
        /* the clap: three quick bursts 10 ms apart, then a tail, through a band-pass and the muffling low-pass */
        if (cl.on) {
            float e;
            cl.t++;
            if (cl.t == cl.t1 || cl.t == cl.t2)
                cl.eb = 1.0f;
            e = f_max(cl.eb, cl.t >= cl.t2 ? cl.et : 0.0f);
            cl.eb *= sp.clKb;
            cl.et *= sp.clKt;
            svf(&cl.bp, rnds(), sp.clGb, 0.7f, &lo, &bp);
            svf(&cl.lp, bp, sp.clG, 1.2f, &lo, &bp);
            co = lo * e * cl.amp * sp.clLv * 3.5f;
            if (cl.t > cl.toff && cl.et < 1e-4f)
                cl.on = 0;
        }
        /* the tape echo: AMBI-DUB's loop and curve, darker filters and more wow */
        ein = (no * c[T_NSEND] + po * 0.85f + ko * c[T_KSEND] + ho * 0.3f + so * sp.send + co * sp.clSend) * c[T_EIN];
        if (!f_ok(ein)) {
            ein = 0.0f;
            r_bad++;
        }
        {
            float d, p, fr, a, b;
            uint32_t k, k1;
            ed += (s.ed_to - ed) * sg.edK;
            wowPh = wrap1(wowPh + 0.35f / SB_SR);
            fltPh = wrap1(fltPh + 6.3f / SB_SR);
            d = ed + c[T_WOW] * sin2pi(wowPh) + 0.00025f * SB_SR * sin2pi(fltPh);
            p = (float)ew - f_clamp(d, 64.0f, (float)EN - 4.0f);
            if (p < 0.0f)
                p += (float)EN;
            k = (uint32_t)p;
            fr = p - (float)k;
            if (k >= EN)
                k = 0;
            k1 = k + 1u >= EN ? 0u : k + 1u;
            a = (float)eb[k];
            b = (float)eb[k1];
            y = (a + (b - a) * fr) * (1.0f / ES);
            svf(&ehp, y, sg.gEhp, K1, &lo, &bp);
            y = y - K1 * bp - lo;
            svf(&elp, y, gL, K1, &lo, &bp);
            y = lo * c[T_DRV];
            y = f_clamp(y, -1.0f, 1.0f);
            y = f_tanh(1.6f * y) * 0.625f;
            if (!f_ok(y)) {              /* a bad value in the loop: the loop starts clean */
                y = 0.0f;
                ehp.a = ehp.b = elp.a = elp.b = 0.0f;
                r_bad++;
            }
            eb[ew] = (int16_t)(f_clamp(ein + y * c[T_FB], -3.99f, 3.99f) * ES);
            if (++ew >= EN)
                ew = 0;
            epk = f_abs(y) > epk ? f_abs(y) : epk;
        }
        eo = y * c[T_ELV] * 1.1f;
        /* the echo's leveler: on what comes out, not in the loop (its gain worked out a piece at a time) */
        elEnv += (eo * eo - elEnv) * sg.k100;
        eo *= eg;
        eg += sg.deg;
        /* the top through the phaser, the bed, then everything under water */
        top = no + ho + po * 0.35f + eo + so + co;
        {
            float x = top + 0.3f * pfL, xr = top + 0.3f * pfR, hl, hr;
            for (j = 0; j < 4; j++) {
                float yy = aL * x + apL[2 * j] - aL * apL[2 * j + 1];
                apL[2 * j] = x;
                apL[2 * j + 1] = yy;
                x = yy;
                yy = aR * xr + apR[2 * j] - aR * apR[2 * j + 1];
                apR[2 * j] = xr;
                apR[2 * j + 1] = yy;
                xr = yy;
            }
            pfL = x;
            pfR = xr;
            svf(&hsL, rnds(), sg.gH, K1, &hl, &bp);
            svf(&hsR, rnds(), sg.gH, K1, &hr, &bp);
            /* GRIT: the top crushed; the kick and the sub stay deep */
            l = ko + sb + crush(&crL, (top + c[T_PM] * pfL) * sg.pmn, sp.crHold, sp.crLev) + hl * sg.bth;
            r = ko + sb + crush(&crR, (top + c[T_PM] * pfR) * sg.pmn, sp.crHold, sp.crLev) + hr * sg.bth;
        }
        svf(&wL, l, gW, kw, &l, &bp);
        svf(&wR, r, gW, kw, &r, &bp);
        if (!f_ok(l) || !f_ok(r)) {
            l = r = 0.0f;
            wL.a = wL.b = wR.a = wR.b = 0.0f;
            r_bad++;
        }
        post_one(&l, &r, dvg);
        dvg += sg.ddvg;
        if (!f_ok(l) || !f_ok(r)) {
            l = r = 0.0f;
            dv[0].a = dv[0].b = dv[1].a = dv[1].b = 0.0f;
            r_bad++;
        }
        /* the soft clip (the sketch's master), then MASTER and the limiter */
        l = f_tanh(l * c[T_MST]);
        r = f_tanh(r * c[T_MST]);
        gain_now += (sg.gain - gain_now) * 0.004f;
        l *= gain_now;
        r *= gain_now;
        {
            float a = f_max(f_abs(l), f_abs(r));
            lim_env = a > lim_env ? a : lim_env + (a - lim_env) * 0.00009f;
            if (lim_env > LIM_T) {
                float g = LIM_T / lim_env;
                l *= g;
                r *= g;
                r_limited = 1;
            }
            a = f_max(f_abs(l), f_abs(r));
            pk = a > pk ? a : pk;
        }
        out[2 * i] = (int32_t)(f_clamp(l, -1.0f, 1.0f) * 8388000.0f);
        out[2 * i + 1] = (int32_t)(f_clamp(r, -1.0f, 1.0f) * 8388000.0f);
    }
    sg.kg = kg;
    sg.gM = gM;
    sg.gLy = gLy;
    sg.eg = eg;
    sg.dvg = dvg;
    r_pk = pk;
    r_epk = epk;
    r_out = out + 2u * m;
}

/* ------------------------------------------------------- the settings --- */
/* the sketch's set(): the targets and the settings used as they are */
static float echo_fb(float x)            /* AMBI-DUB's curve, kept exactly */
{
    return x <= 50.0f ? 0.3f + x / 50.0f * 0.4f : x <= 85.0f ? 0.7f + (x - 50.0f) / 35.0f * 0.25f
                                                             : 0.95f + (x - 85.0f) / 15.0f * 0.15f;
}
static float echo_drive(float x)
{
    float d;
    if (x <= 85.0f)
        return 1.0f;
    d = (x - 85.0f) / 15.0f;
    return 1.0f + d * fm_sqrtf(d) * 4.0f;
}
static uint8_t c_root = 255, c_shape = 255, c_oct = 255;
static void prep(const sb_cfg_t *p)
{
    float x, h;
    s.root = 440.0f * fm_exp2f((24.0f + (float)(p->root % 12u) - 69.0f) * (1.0f / 12.0f));
    s.beat = 60.0f / fm_clampf(p->tempo, 40.0f, 240.0f) * SB_SR;
    s.stepLen = s.beat * 0.25f;
    s.swingS = fm_clampf(p->swing, 0.0f, 100.0f) * 0.01f * 0.33f * s.stepLen;
    if (p->root != c_root || p->shape != c_shape || p->oct != c_oct) {   /* the chord: its saws' steps */
        static const float OM[3] = {2.0f, 4.0f, 8.0f}, OG[3] = {1.1f, 1.0f, 0.72f};
        int sh = p->shape < SB_NSHAPE ? p->shape : 0, o = p->oct < 3 ? p->oct : 1, j;
        c_root = p->root;
        c_shape = p->shape;
        c_oct = p->oct;
        s.nc = SH_N[sh] * 2;
        for (j = 0; j < s.nc; j++)
            s.chInc[j] = s.root * OM[o] * fm_exp2f((float)SH[sh][j >> 1] * (1.0f / 12.0f)) * ((j & 1) ? 1.004f : 0.996f)
                         / SB_SR;
        s.chGain = OG[o] / fm_sqrtf((float)s.nc * 8.0f);
    }
    t[T_CUT] = 120.0f * fm_powf(4200.0f / 120.0f, p->filter * 0.01f);
    t[T_LCUT] = 120.0f * fm_powf(4200.0f / 120.0f, p->lfilter * 0.01f);
    t[T_Q] = 1.5f + p->res * 0.01f * 16.0f;
    t[T_WATER] = 9000.0f * fm_powf(260.0f / 9000.0f, p->water * 0.01f);
    t[T_WQ] = 0.8f + p->water * 0.01f * 2.2f;
    t[T_PM] = 0.12f + 0.55f * p->water * 0.01f;
    x = fm_clampf(p->echo, 0.0f, 100.0f);
    t[T_ELV] = fm_minf(1.0f, x / 50.0f);
    t[T_FB] = echo_fb(x);
    t[T_DRV] = echo_drive(x);
    t[T_EIN] = 1.0f;
    if (gfx[FX_THROW]) {                 /* Echo throw (AMBI-DUB's): past the knob's top at once, 2 x in, out at 0.5 */
        t[T_ELV] = 0.5f;
        t[T_FB] = fm_maxf(t[T_FB], 1.15f);
        t[T_DRV] = 6.0f;
        t[T_EIN] = 2.0f;
    }
    t[T_SUB] = p->pressure * 0.01f * 0.42f;
    s.pump = 0.2f + 0.7f * p->pressure * 0.01f;
    t[T_NLV] = p->noise * 0.01f * 6.5f;
    t[T_NSEND] = p->nsend * 0.01f;
    t[T_KLV] = p->kick * 0.01f * 0.85f;
    t[T_KSEND] = p->ksend * 0.01f * 0.5f;
    t[T_HATS] = p->hats * 0.01f;
    t[T_ELP] = 3000.0f * fm_powf(0.2f, p->dark * 0.01f);
    t[T_WOW] = p->wow * 0.01f * 0.008f * SB_SR;
    t[T_MOTION] = p->motion * 0.01f * 0.7f;
    h = p->hiss * 0.01f;
    t[T_HISS] = h * h * 0.08f;
    t[T_MST] = p->master * 0.01f * 1.25f;
    {
        static const float ET[SB_NETIME] = {0.5f, 0.75f, 1.0f, 1.5f};
        s.ed_to = ET[p->etime < SB_NETIME ? p->etime : 1] * s.beat;
    }
    s.kDecay = 0.08f + p->tail * 0.01f * 0.5f;
    s.kDrv = 1.0f + p->kdrive * 0.01f * 5.0f;
    s.kDn = fm_tanhf(s.kDrv);
    s.nDec = fm_expf(-3.0f / ((0.1f + p->len * 0.01f * 1.5f) * s.stepLen));
    s.fenv = 0.4f * 2.0f;                /* the hits opening the filter: fixed at the sketch's 40 */
    s.pingRate = p->pings * 0.01f;
    s.len = p->len;
    s.res = p->res;
    {                                    /* the sirens, and GRIT */
        int m;
        float g = fm_clampf(p->sgrit, 0.0f, 150.0f) * 0.01f, gr = fm_clampf(p->grit, 0.0f, 100.0f) * 0.01f;
        float b = s.root * fm_exp2f(1.0f + fm_clampf(p->spitch, 0.0f, 125.0f) * 0.04f),
              v = fm_exp2f((fm_clampf(p->sspeed, 0.0f, 125.0f) - 50.0f) / 25.0f);
        for (m = 0; m < SN_N; m++) {
            sp.base[m] = b;
            sp.spd[m] = v;
        }
        sp.lv = p->slevel * 0.01f * 0.25f;
        sp.send = p->ssend * 0.01f;
        sp.drv = 1.0f + g * 9.0f;
        sp.dn_inv = 1.0f / fm_tanhf(sp.drv);
        sp.hold = 1.0f + g * g * 7.0f;
        sp.lev = fm_maxf(1.0f, fm_exp2f(13.0f - g * 8.0f));
        sp.brk = fm_maxf(0.0f, g - 1.0f);
        sp.crHold = 1.0f + gr * gr * 10.0f;
        sp.crLev = fm_exp2f(15.0f - gr * 10.0f);
        s.sburst = p->sburst < 4 ? p->sburst : 1;
        /* the clap (the sketch's): muffle 0 bright (8 kHz), 100 dull (250 Hz); the tail from 30 ms */
        sp.clLv = p->clap * 0.01f * 0.9f;
        sp.clSend = p->csend * 0.01f;
        sp.clG = tanw(250.0f * fm_powf(32.0f, (100.0f - fm_clampf(p->cfilter, 0.0f, 100.0f)) * 0.01f));
        sp.clKt = kexp(0.03f + p->ctail * 0.01f * 0.3f);
        s.cplace = p->cplace < SB_NCLAP ? p->cplace : 0;
        s.density = p->density;
    }
    s.pattern = p->pattern < SB_NPAT ? p->pattern : 0;
    s.kickOn = p->kick_on;
    s.layer[0] = p->layer[0];
    s.layer[1] = p->layer[1];
    s.layer[2] = p->layer[2];
}

/* ------------------------------------------------------- the events --- */
static void kick_start(void)
{
    kk.on = 1;
    kk.ph = 0.0f;
    kk.pe = kk.ae = kk.ce = 1.0f;
    kk.kp = kexp(0.035f);
    kk.ka = kexp(s.kDecay);
    kk.lka = fm_log2f(kk.ka);
    kk.kc = kexp(0.0015f);
    pumpE = 1.0f;
    sb_kicks++;
}

static int layer_on(int v) { return s.layer[v] || lg[v] > 0.001f; }

static void fire(int st)                 /* the sketch's fire(): a 16th's hits */
{
    float a = PAT[s.pattern][st];
    int j;
    if (a > 0.0f) {
        nPeak = fm_maxf(a, nE);
        nAtk = 1;
        fe = a;
        sb_hits++;
        if (rndf() * 100.0f < s.density) {   /* DENSITY: the chance the chord plays this hit */
            cPeak = fm_maxf(a, cE);
            cAtk = 1;
            sb_chords++;
        }
        if (layer_on(1)) {
            static const float B[4] = {4, 6, 8, 6};
            float b = s.root * B[(int)(rndf() * 4.0f) & 3];
            for (j = 0; j < 4; j++)
                mg[j] = tanw(b * MR[j]);
        }
        if (layer_on(2)) {
            int nb = 1 + (a > 0.5f) + (a > 0.8f && rndf() < 0.5f), m;
            for (m = 0; m < nb; m++) {
                bub_t *u = 0;
                float tau = 0.008f + s.len * 0.01f * 0.06f, oc = 0.15f + s.res * 0.01f * 1.2f;
                for (j = 0; j < 8; j++)
                    if (!bub[j].on) {
                        u = &bub[j];
                        break;
                    }
                if (!u)
                    break;
                u->on = 1;
                u->ph = 0.0f;
                u->a = 0.0f;
                u->e = 1.0f;
                u->amp = a * (0.6f + 0.4f * rndf());
                u->wait = (uint32_t)(rndf() * s.stepLen * 0.9f);
                u->f = fm_minf(5000.0f, fm_maxf(150.0f, c[T_LCUT] * fm_exp2f((rndf() - 0.5f) * 1.4f)));
                u->dec = kexp(tau);
                u->rk = fm_exp2f(oc / (tau * 3.0f * SB_SR));
            }
        }
    }
    if (rndf() < HP[st]) {
        int acc = (st & 3) == 2;
        hE = acc ? 1.0f : 0.35f + 0.3f * rndf();
        hDec = kexp(acc ? 0.045f : 0.016f);
        hG = tanw(5000.0f + 2800.0f * rndf());
    }
    {                                    /* the clap: where it lands in the bar */
        float ca = 0.0f;
        switch (s.cplace) {
        case SB_CLAP_EVERY_OTHER: ca = st == 8 && (bar & 1) ? 1.0f : 0.0f; break;
        case SB_CLAP_EVERY: ca = st == 8 ? 1.0f : 0.0f; break;
        case SB_CLAP_2_4: ca = st == 4 || st == 12 ? 1.0f : 0.0f; break;
        case SB_CLAP_GHOST: ca = st == 8 ? 1.0f : st == 11 ? 0.4f : 0.0f; break;
        case SB_CLAP_FOURTH: ca = st == 8 && (bar & 3) == 3 ? 1.0f : 0.0f; break;
        default: break;
        }
        if (ca > 0.0f) {
            cl.on = 1;
            cl.t = 0;
            cl.amp = ca;
            cl.eb = 1.0f;
            cl.et = 0.7f;
            sb_claps++;
        }
    }
    if (st == 0) {
        static const int8_t PS_[6] = {2, 6, 7, 10, 11, 14};
        pingStep = rndf() < s.pingRate ? PS_[(int)(rndf() * 6.0f) % 6] : -1;
    }
    if (st == pingStep) {
        static const float PF[4] = {12, 16, 24, 32};
        pg.on = 1;
        pg.ph = 0.0f;
        pg.a = 0.0f;
        pg.e = 1.0f;
        pg.f = s.root * PF[(int)(rndf() * 4.0f) & 3];
        pg.gl = fm_powf(0.97f, 1.0f / (0.25f * SB_SR));
        pg.dec = kexp(0.18f);
        sb_pings++;
        sb_ping_step = (uint8_t)st;
    }
}

static void step_event(void)             /* a 16th: the clock's step, the kick on the beats */
{
    clk -= s.stepLen;
    step = (uint8_t)((step + 1u) & 15u);
    if (step == 0)
        bar++;
    {
        float late = (step & 1u) ? s.swingS : 0.0f;
        pend = 1;
        fire_at = gs + (late <= 0.0f ? 0u : (uint32_t)ceil_i(late));
    }
    if ((step & 3u) == 0) {
        if (s.kickOn)
            kick_start();
        if (!ploop.on)                   /* Slow stutter's memory: from each beat */
            pw = 0;
    }
    sl_rem = s.stepLen;                  /* the slicer in step */
    sl_st = step;
    sb_step = step;
}

static void grid(void)                   /* every 32nd sample: the settings glide, the slow filters */
{
    float fl, fr, u;
    int q;
    for (q = 0; q < NT; q++) {
        float k = sg.gk;
        if (gfx[FX_THROW] && (q == T_ELV || q == T_FB || q == T_DRV || q == T_EIN))
            k = sg.gkf;                  /* Echo throw: in 5 ms */
        c[q] += (t[q] - c[q]) * k;
    }
    gL = tanw(c[T_ELP]);
    kw = 1.0f / c[T_WQ];
    gW = tanw(c[T_WATER] * fm_exp2f(c[T_MOTION] * fm_sinf(TAU * lfoW)));
    fl = 350.0f * fm_powf(6.0f, (fm_sinf(TAU * lfoP) + 1.0f) * 0.5f);
    fr = 350.0f * fm_powf(6.0f, (fm_cosf(TAU * lfoP) + 1.0f) * 0.5f);
    u = tanw(fl);
    aL = (u - 1.0f) / (u + 1.0f);
    u = tanw(fr);
    aR = (u - 1.0f) / (u + 1.0f);
}

/* the coefficients for the next m samples */
static void piece(uint32_t m)
{
    float g0, g1, fe0, fe1, mm = (float)(m > 1u ? m - 1u : 1u);
    /* the kick's filter closes as it dies: tanw(150 + 1100 ae^3), sample by sample in the sketch, glided here */
    if (kk.on) {
        float a0 = kk.ae, a1 = a0 * (m > 1u ? fm_exp2f((float)(m - 1u) * kk.lka) : 1.0f);
        g0 = tanw(150.0f + 1100.0f * a0 * a0 * a0);
        g1 = tanw(150.0f + 1100.0f * a1 * a1 * a1);
        sg.kg = g0;
        sg.dkg = m > 1u ? (g1 - g0) / mm : 0.0f;
    } else {
        sg.dkg = 0.0f;
    }
    /* each hit opens the filters a little (fe), sample by sample in the sketch, glided here */
    fe0 = fe * sg.feDec;
    fe1 = fe * powk(sg.feDec, m);
    g0 = fm_exp2f(s.fenv * fe0);
    g1 = fm_exp2f(s.fenv * fe1);
    sg.gM = tanw(c[T_CUT] * g0);
    sg.dgM = m > 1u ? (tanw(c[T_CUT] * g1) - sg.gM) / mm : 0.0f;
    sg.gLy = tanw(c[T_LCUT] * g0);
    sg.dgLy = m > 1u ? (tanw(c[T_LCUT] * g1) - sg.gLy) / mm : 0.0f;
    fe = fe1;
    sg.kq = 1.0f / c[T_Q];
    sg.kq08 = fm_maxf(sg.kq, 0.08f);
    sg.km = 1.0f / (20.0f + c[T_Q] * 15.0f);
    sg.nbk = sg.kq * (1.3f + 0.09f * c[T_Q]);
    sg.kinc = s.root / SB_SR;
    sg.sinc = s.root / SB_SR;
    sg.kdn_inv = 1.0f / s.kDn;
    sg.pmn = 1.1f / (1.0f + c[T_PM]);
    sg.bth = c[T_HISS] * (0.75f + 0.25f * fm_sinf(TAU * br));
    sg.sd = s.stepLen;
    /* the echo's leveler (the sketch's: -17 dB, 6 : 1, down in 20 ms, up in 300; Echo throw: 1.5 dB more room and
     * down in 4 ms, as AMBI-DUB's) */
    {
        float lv = 3.0103f * fm_log2f(elEnv + 1e-12f), T = -17.0f + (gfx[FX_THROW] ? 1.5f : 0.0f), tg = 1.0f, k, e;
        if (lv > T)
            tg = fm_db2lin(T + (lv - T) / 6.0f - lv);
        k = 1.0f / ((tg < elG ? (gfx[FX_THROW] ? 0.004f : 0.02f) : 0.3f) * SB_SR);
        e = tg + (elG - tg) * powk(1.0f - k, m);
        sg.eg = elG;
        sg.deg = (e - elG) / (float)m;
        elG = e;
    }
    /* Filter dive: 170 Hz in 0.4 s held, 20 kHz in 1.1 s let go */
    {
        float to = gfx[FX_DIVE] ? 170.0f : 20000.0f, k = 1.0f / ((gfx[FX_DIVE] ? 0.4f : 1.1f) * SB_SR), h0 = dv_hz;
        dv_hz += (to - dv_hz) * fm_minf(k * (float)m, 1.0f);
        sg.dvg = tanw(h0);
        sg.ddvg = (tanw(dv_hz) - sg.dvg) / (float)m;
    }
    sg.pre = (uint8_t)(ploop.on || gfx[FX_LOSSY] || l_cm > 0.0f || gfx[FX_DROP] || d_gate < 0.9999f);
    sg.slicer = gfx[FX_SLICER];
}

/* ------------------------------------------------------------ init, render --- */
void sb_init(void)
{
    sb_cfg_t p = sb_cfg;
    uint32_t i;
    for (i = 0; i < EN; i++)
        eb[i] = 0;
    ew = 0;
    for (i = 0; i < FX_N; i++)
        gfx[i] = 0;
    ploop.on = qloop.on = ploop_on = qloop_on = 0;
    plm = qlm = l_cm = 0.0f;
    d_gate = d_gt = sl_g = 1.0f;
    dv_hz = 20000.0f;
    dv[0].a = dv[0].b = dv[1].a = dv[1].b = 0.0f;
    lossy_init();
    kk.on = 0;
    pg.on = 0;
    for (i = 0; i < 8; i++)
        bub[i].on = 0;
    for (i = 0; i < 3; i++)
        lg[i] = 0.0f;
    nE = fe = 0.0f;
    nAtk = 0;
    pumpE = 0.0f;
    duck = 1.0f;
    elEnv = 0.0f;
    elG = 1.0f;
    lim_env = 0.0f;
    playing = pend = 0;
    step = 15;
    sg.kLin = 1.0f / (0.4f * SB_SR);
    sg.kLout = 1.0f / (0.8f * SB_SR);
    sg.kAtk = 1.0f / (0.003f * SB_SR);
    sg.feDec = kexp(0.09f);
    sg.kPump = kexp(0.14f);
    sg.kDuck = 1.0f / (0.004f * SB_SR);
    sg.edK = 1.0f / (0.15f * SB_SR);
    sg.k100 = 1.0f / (0.1f * SB_SR);
    sg.gk = 1.0f - fm_expf(-32.0f / (0.05f * SB_SR));   /* the sketch's glide: every 32 samples, 50 ms */
    sg.gkf = 1.0f - fm_expf(-32.0f / (0.005f * SB_SR));
    sp.clGb = tanw(1200.0f);
    sp.clKb = kexp(0.003f);
    cl.t1 = (uint32_t)(0.0105f * SB_SR + 0.5f);
    cl.t2 = (uint32_t)(0.021f * SB_SR + 0.5f);
    cl.toff = (uint32_t)(0.03f * SB_SR);
    cl.on = 0;
    cE = 0.0f;
    cAtk = 0;
    sn.hn = 1.0f;
    sn.gn = 0;
    sn.mute = 0;
    sp.kSa = 1.0f / (0.003f * SB_SR);
    sp.kSr = 1.0f / (0.015f * SB_SR);
    sn.env = sn.burst = 0.0f;
    sn.held = 0;
    crL.c = crL.h = crR.c = crR.h = crS.c = crS.h = 0.0f;
    sg.gEhp = tanw(180.0f);
    sg.gH = tanw(3000.0f);
    c_root = 255;
    prep(&p);
    for (i = 0; i < NT; i++)
        c[i] = t[i];
    ed = s.ed_to;
    grid();
}

void sb_panic(void) { gain_now = 0.0f; }
void sb_shed(void)
{
    int i;
    for (i = 0; i < 8; i++)
        bub[i].on = 0;
}

void sb_render(int32_t *lr, uint32_t n, float gain)
{
    const sb_cfg_t p = sb_cfg;
    uint32_t pos = 0, t0 = plat_ticks24(), i;
    if (n == 0)
        return;
    /* the glitch keys */
    while (q_r != q_w) {
        const ev_t *e = &q[q_r % NQ];
        if (e->type == EV_FX) {
            int fx = e->arg & 0x7F;
            gfx[fx] = (uint8_t)(e->arg >> 7);
            if (fx == FX_SLOW)
                ploop_pick(s.stepLen);
            if (fx == FX_STUTTER || fx == FX_REVERSE)
                qloop_pick(s.stepLen);
            if (fx == FX_SLICER && gfx[fx])
                sl_idx = (sl_idx + 1) % 6;
        } else if (e->type == EV_CLAP) {
            cl.on = 1;
            cl.t = 0;
            cl.amp = 1.0f;
            cl.eb = 1.0f;
            cl.et = 0.7f;
            sb_claps++;
        } else if (e->type == EV_SIREN) {
            int m = e->arg & 0x7F;
            if (e->arg & 0x80) {
                if (!sn.held || sn.mode != m)
                    sn.lph = 0.0f;
                sn.mode = (uint8_t)m;
                sn.held = 1;
                sn.burst = (float)(s.sburst + 1u) * s.stepLen;
            } else if (m == sn.mode) {
                sn.held = 0;
            }
        }
        q_r++;
    }
    prep(&p);
    /* the pattern: from its first 16th when it starts (the sketch's PLAY); stopped, the echo rings on */
    if (p.run && !playing) {
        step = 15;
        bar = -1;
        clk = s.stepLen;
        pend = 0;
    }
    playing = p.run;
    if (!playing)
        pend = 0;
    sg.gain = gain;
    r_out = lr;
    r_pk = r_epk = 0.0f;
    r_limited = 0;
    while (pos < n) {
        uint32_t m = 32u - (gs & 31u);
        if ((gs & 31u) == 0)
            grid();
        if (playing) {
            int32_t k = ceil_i(s.stepLen - clk) - 1;
            if (k <= 0) {
                step_event();
                k = ceil_i(s.stepLen - clk) - 1;
                if (k < 1)
                    k = 1;
            }
            if (pend && fire_at == gs) {
                pend = 0;
                fire(step);
            }
            if ((uint32_t)k < m)
                m = (uint32_t)k;
            if (pend && fire_at - gs < m)
                m = fire_at - gs;
        }
        if (m > n - pos)
            m = n - pos;
        piece(m);
        PLAT_FAR(sb_run)(m);
        if (playing)
            clk += (float)m;
        lfoP = wrap1(lfoP + (float)m * 0.11f / SB_SR);
        lfoW = wrap1(lfoW + (float)m * 0.05f / SB_SR);
        br = wrap1(br + (float)m * 0.09f / SB_SR);
        gs += m;
        pos += m;
    }
    if (r_bad) {
        sb_bad += r_bad;
        r_bad = 0;
    }
    sb_limited += r_limited;
    if (r_pk > sb_peak)
        sb_peak = r_pk;
    if (r_epk > sb_echo_peak)
        sb_echo_peak = r_epk;
    for (i = 0; i < 3; i++)
        sb_layer_lvl[i] = lg[i];
    sb_siren_on = (uint8_t)(sn.env > 0.01f);
    {
        uint32_t us = (plat_ticks24() - t0) / PLAT_TICKS_PER_US;
        if (prof_reset) {
            prof_reset = 0;
            sb_busy_us = 0;
        }
        if (us > sb_busy_us)
            sb_busy_us = us;
    }
}
