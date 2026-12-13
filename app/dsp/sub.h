/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Seth Graves; built on fm1-base by Charles Vestal */
/* SUBMERGED's engine: the browser sketch's sound (Submerged sketch, submerged-sketch.html, between its ENGINE and
 * END marks), ported figure for figure to the FM-1, with AMBI-DUB's glitch keys around it.
 *
 * A deep 4/4 kick (a sine falling onto the root, saturated, through a low-pass that closes as it dies), a sub drone
 * that pumps against it, and a ghost chord (detuned saw pairs through a resonant low-pass) gated by a 16-step
 * pattern. Three layers fade in and out over the chord on the same pattern through their own filter: NOISE, METAL
 * and BUBBLES. Ticks and sonar pings on top. All of it into AMBI-DUB's tape echo (its loop, ECHO curve, danger zone
 * and leveler), darker; then a phaser on everything but the kick and sub, a tape-noise bed, and WATER: a resonant
 * low-pass over everything that drifts slowly. A soft clip at the end.
 *
 * Threads: sb_render() runs in the audio interrupt and reads sb_cfg once a block; the main loop writes sb_cfg and
 * sends the glitch keys through a queue. Float only, no libm (fastmath.h). */
#pragma once
#include <stdint.h>

#define SB_SR 44100.0f

typedef struct {
    /* 0..100 as the sketch's (wobble already applied); nsend and dark go to 150 (more room than the sketch's) */
    float filter, water, echo, pressure;  /* the four main knobs */
    float res, len, lfilter;             /* the chord's resonance and hit length; the layers' filter */
    float noise, nsend;                  /* the loop's level and how much goes into the echo */
    float kick, tail, kdrive, ksend;     /* the kick */
    float dark, wow, motion;             /* the echo's darkness and wow; the water's drift */
    float hats, pings, hiss, master;     /* ticks, sonar pings, the tape bed, the soft clip's drive */
    float swing;                         /* 0..100: the off 16ths up to a third of a 16th late */
    float tempo;                         /* bpm, 80..140 */
    float grit;                          /* 0..100: the top crushed (fewer bits, a lower rate); not the kick, sub */
    float slevel, ssend, sgrit;          /* the sirens: level; into the echo (to 200); their own grit */
    float sspeed, spitch;                /* the sirens' speed and pitch, 0..100 (pitch: the sketch's 0 is 50 here,
                                          * from two octaves lower up to the sketch's top) */
    uint8_t root;                        /* 0..11, C..B: the root is that note in octave 1 (F1: 43.7 Hz) */
    uint8_t shape;                       /* the chord: SB_SHAPE_* */
    uint8_t oct;                         /* 0..2: LOW, MID, HIGH */
    uint8_t pattern;                     /* 0..SB_NPAT-1 */
    uint8_t etime;                       /* the echo's time: 1/8, dotted 1/8, 1/4, dotted 1/4 */
    uint8_t run;                         /* the pattern playing */
    uint8_t kick_on;
    uint8_t layer[3];                    /* NOISE, METAL, BUBBLES on (latched or held) */
    uint8_t sburst;                      /* a siren tap's length: 1/16, 1/8, dotted 1/8, 1/4 */
    uint8_t cplace;                      /* where the clap lands: SB_CLAP_* */
    float density;                       /* 0..100: the chance a hit plays the chord (the layers play every one) */
    float clap, cfilter, ctail, csend;   /* the clap: level, muffle, tail (to 150), into the echo (to 150) */
} sb_cfg_t;

enum { SB_CLAP_OFF, SB_CLAP_EVERY_OTHER, SB_CLAP_EVERY, SB_CLAP_2_4, SB_CLAP_GHOST, SB_CLAP_FOURTH, SB_NCLAP };
enum { SB_SHAPE_MIN7, SB_SHAPE_MIN9, SB_SHAPE_FOURTHS, SB_SHAPE_FIFTH, SB_NSHAPE };
#define SB_NPAT 4
#define SB_NETIME 4
const char *sb_pat_name(int p);
const char *sb_shape_name(int s);
float sb_pat_acc(int p, int step);       /* the pattern's accent on a 16th (0: a rest) */

extern volatile sb_cfg_t sb_cfg;

void sb_init(void);
void sb_render(int32_t *lr, uint32_t n, float gain);   /* n stereo frames, 24-bit; gain: MASTER */
void sb_panic(void);
void sb_shed(void);                      /* too much at once: the bubbles stop */

/* the glitch keys (AMBI-DUB's), held: before the echo Slow stutter, Lossy, Dropout; after it the rest */
enum { FX_STUTTER, FX_SLOW, FX_REVERSE, FX_LOSSY, FX_DROP, FX_THROW, FX_DIVE, FX_SLICER, FX_N };
void sb_fx(int fx, int on);
/* the sirens, held: down starts a burst (and keeps it going while held), up lets the burst finish */
enum { SN_WAIL, SN_ZAP, SN_ALARM, SN_RISE, SN_N };
void sb_siren(int mode, int on);
void sb_clap_hit(void);                  /* a clap now, by hand */
extern volatile uint8_t sb_siren_on;     /* a siren sounding */

/* for the screen and the tests */
extern volatile uint8_t sb_step;         /* the 16th playing, 0..15 */
extern volatile uint32_t sb_kicks, sb_pings, sb_hits, sb_chords, sb_claps;   /* kicks, pings, loop hits, chord hits, claps */
extern volatile uint8_t sb_ping_step;    /* where the last ping was */
extern volatile float sb_layer_lvl[3];   /* the layers' fades, 0..1 */
extern volatile float sb_peak;           /* the output's peak since last read */
extern volatile float sb_echo_peak;      /* the echo loop's peak since last read */
extern volatile uint32_t sb_limited, sb_bad;   /* blocks the limiter worked in; bad values caught */
extern volatile uint32_t sb_busy_us;     /* the busiest block since sb_prof_reset, microseconds (budget 5805) */
void sb_prof_reset(void);
