/* SPDX-License-Identifier: MPL-2.0
 * The engine alone, on the computer: cc -O2 -DPLAT_HOST -I base/include -I app/dsp app/tests/sub_test.c -lm
 * Checks the echo (decays under 85, runs away over it, settles when pulled back, never a bad value), the echo's
 * memory at its longest, the glitches, the layers, the kick and the swing; and writes WAVs to listen to.
 * (The sound against the sketch's own engine: app/sketch/compare.py.) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "sub.c"
uint32_t plat_ticks24(void) { return 0; }

static int32_t buf[2 * 256];
static FILE *wav_open(const char *p)
{
    FILE *f = fopen(p, "wb");
    unsigned char h[44] = {0};
    fwrite(h, 1, 44, f);
    return f;
}
static void wav_close(FILE *f)
{
    long n = ftell(f) - 44;
    uint32_t v;
    uint16_t s;
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f); v = (uint32_t)(n + 36); fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    s = 1; fwrite(&s, 2, 1, f); s = 2; fwrite(&s, 2, 1, f);
    v = 44100; fwrite(&v, 4, 1, f); v = 44100 * 4; fwrite(&v, 4, 1, f);
    s = 4; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f);
    fwrite("data", 1, 4, f); v = (uint32_t)n; fwrite(&v, 4, 1, f);
    fclose(f);
}
/* render seconds; returns the RMS; writes to f if given */
static double run(double secs, FILE *f, double *peak)
{
    long blocks = (long)(secs * 44100 / 256), b;
    double acc = 0;
    int i;
    for (b = 0; b < blocks; b++) {
        sb_render(buf, 256, 1.0f);
        for (i = 0; i < 512; i++) {
            double x = buf[i] / 8388000.0;
            int16_t s = (int16_t)(x * 32767);
            acc += x * x;
            if (peak && fabs(x) > *peak) *peak = fabs(x);
            if (f) fwrite(&s, 2, 1, f);
        }
    }
    return blocks ? sqrt(acc / (blocks * 512.0)) : 0.0;
}
static const sb_cfg_t DEF = {45, 40, 45, 55, 55, 45, 55, 70, 60, 80, 35, 40, 10, 40, 55, 40, 35, 30, 35, 70, 20, 100,
                             20, 60, 100, 100, 50, 75,
                             5, 0, 1, 0, 1, 0, 1, {0, 0, 0}, 1, SB_CLAP_EVERY_OTHER, 100, 60, 65, 40, 80};
static void fresh(void)                  /* the power-on settings, everything silent */
{
    memcpy((void *)&sb_cfg, &DEF, sizeof DEF);
    sb_init();
    memset(pring, 0, sizeof pring);
    memset(qring, 0, sizeof qring);
}

int main(int argc, char **argv)
{
    int fails = 0, i;
    const char *dir = argc > 1 ? argv[1] : ".";
    char p[512];
    FILE *f;
    double pk;

    /* 1. the power-on sound, 40 s */
    fresh();
    sb_cfg.run = 1;
    snprintf(p, sizeof p, "%s/power_on.wav", dir);
    f = wav_open(p);
    pk = 0;
    printf("power-on: rms %.3f", run(40, f, &pk));
    printf(" peak %.3f, kicks %u, hits %u, limited %u, bad %u, echo peak %.3f\n", pk, sb_kicks, sb_hits, sb_limited,
           sb_bad, sb_echo_peak);
    wav_close(f);
    if (sb_bad || sb_kicks < (uint32_t)(40.0 * DEF.tempo / 60.0 * 0.98) || sb_hits < 60) fails++;

    /* 2. the echo's curve: a bar of pings and kicks into it, the pattern stopped: how long the tail rings */
    {
        static const float D[] = {25, 50, 70, 85, 92, 100};
        for (i = 0; i < 6; i++) {
            double r1, r2, r3;
            fresh();
            sb_cfg.hiss = 0; sb_cfg.hats = 0; sb_cfg.noise = 0; sb_cfg.pressure = 0; sb_cfg.ksend = 100;
            sb_cfg.echo = D[i];
            sb_cfg.run = 1;
            run(60.0 / DEF.tempo * 4, 0, 0);
            sb_cfg.run = 0;
            run(0.5, 0, 0);
            r1 = run(1, 0, 0);
            run(2, 0, 0);
            r2 = run(1, 0, 0);
            run(6, 0, 0);
            r3 = run(1, 0, 0);
            printf("echo %3.0f: rms at 1 s %.4f, 4 s %.4f, 11 s %.4f %s\n", D[i], r1, r2, r3,
                   r3 > r1 * 0.5 ? "(sustains / runs away)" : "(decays)");
            if (D[i] <= 50 && r3 > r1 * 0.5) fails++;
            if (D[i] >= 100 && r3 < 0.01) fails++;
        }
    }
    /* 3. the danger zone and back: ECHO 100 with the pattern, then 70: the loop slams the saturator, then settles */
    fresh();
    sb_cfg.run = 1;
    snprintf(p, sizeof p, "%s/echo_spiral.wav", dir);
    f = wav_open(p);
    pk = 0;
    {
        double a, b;
        float ep_in, ep_out;
        run(4, f, &pk);
        sb_cfg.echo = 100;
        run(6, f, &pk);
        sb_echo_peak = 0;
        a = run(4, f, &pk);
        ep_in = sb_echo_peak;
        sb_cfg.echo = 70;
        sb_cfg.run = 0;
        run(8, f, &pk);
        sb_echo_peak = 0;
        b = run(2, f, &pk);
        ep_out = sb_echo_peak;
        printf("spiral: rms in it %.3f, after pulling back %.4f; the loop's peak in it %.3f, after %.3f; bad %u\n", a,
               b, ep_in, ep_out, sb_bad);
        if (ep_in < 0.55f || ep_out > 0.5f || sb_bad) fails++;
    }
    wav_close(f);
    /* 4. the echo's memory at its longest: a dotted quarter at 80 bpm, with all the wow: the delay is what it
     *    should be, and an echo comes back that late */
    {
        long blk, first = -1, n0;
        fresh();
        sb_cfg.tempo = 80; sb_cfg.etime = 3; sb_cfg.wow = 100; sb_cfg.echo = 40;
        sb_cfg.hiss = 0; sb_cfg.hats = 0; sb_cfg.pings = 0; sb_cfg.noise = 0; sb_cfg.pressure = 0; sb_cfg.ksend = 100;
        sb_cfg.kick = 100; sb_cfg.tail = 0;   /* (a short kick: gone well before its echo) */
        sb_init();
        printf("echo memory: the delay %.0f samples (want %.0f), the memory %u\n", ed, 1.5 * 60.0 / 80 * 44100, EN);
        if (fabs(ed - 1.5 * 60.0 / 80 * 44100) > 2 || ed + 0.008 * 44100 + 12 > EN - 4) fails++;
        /* one kick (the pattern on for one 16th), then listen for its echo */
        sb_cfg.run = 1;
        sb_render(buf, 64, 1.0f);
        sb_cfg.run = 0;
        n0 = 64;
        for (blk = 0; blk < (long)(1.4 * 44100 / 64); blk++) {
            int k;
            sb_render(buf, 64, 1.0f);
            n0 += 64;
            if (n0 > 0.5 * 44100)
                for (k = 0; k < 64 && first < 0; k++)
                    if (abs(buf[2 * k]) > 8388 * 3) first = n0 - 64 + k;
        }
        printf("echo memory: the first echo at %.3f s (want about %.3f)\n", first / 44100.0, 1.125);
        if (first < 0 || fabs(first / 44100.0 - 1.125) > 0.03) fails++;
    }
    /* 5. the glitches before the echo. Lossy held through silence, then through hits; each held and let go; all
     *    three stacked; and they let go cleanly */
    {
        double a, b;
        uint32_t bad0;
        fresh();
        sb_cfg.hiss = 0;
        sb_cfg.run = 1;
        run(2, 0, 0);
        {                                /* Slow stutter loops the beat from the last kick: still the loop */
            double r;
            sb_fx(FX_SLOW, 1);
            run(0.2, 0, 0);
            r = run(2, 0, 0);
            sb_fx(FX_SLOW, 0);
            run(1, 0, 0);
            printf("slow stutter: rms %.4f\n", r);
            if (r < 0.005) fails++;
        }
        sb_cfg.run = 0;
        run(6, 0, 0);
        bad0 = sb_bad;
        sb_fx(FX_LOSSY, 1);
        run(2, 0, 0);                    /* silence through Lossy */
        sb_cfg.run = 1;
        a = run(2, 0, 0);
        sb_fx(FX_LOSSY, 0);
        printf("lossy through silence then the loop: rms %.4f, bad %u\n", a, sb_bad - bad0);
        if (sb_bad != bad0 || a < 0.001) fails++;
        sb_cfg.hiss = 35;
        snprintf(p, sizeof p, "%s/glitch_pre.wav", dir);
        f = wav_open(p);
        pk = 0;
        run(4, f, &pk);
        sb_fx(FX_SLOW, 1); run(4, f, &pk); sb_fx(FX_SLOW, 0); run(3, f, &pk);
        sb_fx(FX_LOSSY, 1); run(4, f, &pk); sb_fx(FX_LOSSY, 0); run(3, f, &pk);
        sb_fx(FX_DROP, 1); run(4, f, &pk); sb_fx(FX_DROP, 0); run(3, f, &pk);
        sb_fx(FX_SLOW, 1); sb_fx(FX_LOSSY, 1); sb_fx(FX_DROP, 1);
        b = run(5, f, &pk);
        sb_fx(FX_SLOW, 0); sb_fx(FX_LOSSY, 0); sb_fx(FX_DROP, 0);
        run(4, f, &pk);
        wav_close(f);
        printf("glitches: all three stacked rms %.3f, peak %.3f, bad %u\n", b, pk, sb_bad);
        if (sb_bad || b < 0.005) fails++;
        if (ploop.on || l_cm > 0.0f || d_gate < 0.999f) {
            printf("a glitch stuck on\n");
            fails++;
        }
    }
    /* 6. the glitches after the echo: Echo throw louder but held; Filter dive down and back; Slicer's presses; every
     *    glitch at once; nothing stuck after */
    {
        double a, b, c2;
        int pn;
        fresh();
        sb_cfg.run = 1;
        snprintf(p, sizeof p, "%s/glitch_post.wav", dir);
        f = wav_open(p);
        pk = 0;
        a = run(6, f, &pk);
        sb_fx(FX_STUTTER, 1); run(3, f, &pk); sb_fx(FX_STUTTER, 0); run(2, f, &pk);
        sb_fx(FX_REVERSE, 1); run(4, f, &pk); sb_fx(FX_REVERSE, 0); run(2, f, &pk);
        for (pn = 0; pn < 3; pn++) {
            sb_fx(FX_SLICER, 1); run(2.5, f, &pk); sb_fx(FX_SLICER, 0); run(0.5, f, &pk);
        }
        printf("slicer pattern now %d (want 2)\n", sl_idx);
        if (sl_idx != 2) fails++;
        run(2, f, &pk);
        sb_fx(FX_THROW, 1);
        b = run(4, f, &pk);
        sb_fx(FX_THROW, 0);
        run(4, f, &pk);
        printf("throw: rms %.3f against %.3f before\n", b, a);
        if (b < a * 1.05 || b > a * 2.5) fails++;
        sb_fx(FX_DIVE, 1);
        run(3, f, &pk);
        printf("dive: held %.0f Hz", dv_hz);
        if (dv_hz > 300) fails++;
        sb_fx(FX_DIVE, 0);
        run(4, f, &pk);
        printf(", 4 s after %.0f Hz\n", dv_hz);
        if (dv_hz < 15000) fails++;
        for (pn = 0; pn < FX_N; pn++) sb_fx(pn, 1);
        c2 = run(5, f, &pk);
        for (pn = 0; pn < FX_N; pn++) sb_fx(pn, 0);
        run(5, f, &pk);
        wav_close(f);
        printf("every glitch at once: rms %.3f, peak %.3f, bad %u\n", c2, pk, sb_bad);
        if (sb_bad) fails++;
        if (qloop.on || qlm > 0.0f || sl_g < 0.999f || ploop.on || l_cm > 0.0f || dv_hz < 15000.0f) {
            printf("a glitch stuck on\n");
            fails++;
        }
    }
    /* 7. the slicer's gate, read in blocks of 8 samples: closed about 37 % of the time */
    {
        int closed = 0, total = 0, bl;
        fresh();
        sb_cfg.run = 1;
        sl_idx = -1;
        for (bl = 0; bl < 44100 / 8; bl++) sb_render(buf, 8, 1.0f);
        sb_fx(FX_SLICER, 1);
        for (bl = 0; bl < 2 * 44100 / 8; bl++) {
            sb_render(buf, 8, 1.0f);
            if (bl > 100) { total++; if (sl_g < 0.05f) closed++; }
        }
        sb_fx(FX_SLICER, 0);
        printf("slicer: closed %.1f %% of the time (want about 37)\n", 100.0 * closed / total);
        if (closed * 100 < total * 30 || closed * 100 > total * 45) fails++;
    }
    /* 8. the layers: each on its own fades in, adds to the sound, fades out; then everything at its hottest: all the
     *    layers, the loop fully into the echo (150), the darkest echo (150), ECHO 100 and every glitch */
    {
        int v;
        double base, r;
        fresh();
        sb_cfg.run = 1; sb_cfg.hats = 0; sb_cfg.pings = 0; sb_cfg.hiss = 0; sb_cfg.kick = 0; sb_cfg.pressure = 0;
        sb_cfg.echo = 0;
        run(2, 0, 0);
        base = run(4, 0, 0);
        for (v = 0; v < 3; v++) {
            sb_cfg.layer[v] = 1;
            run(1, 0, 0);
            r = run(4, 0, 0);
            printf("layer %d: lg %.2f, rms %.4f against %.4f without", v, lg[v], r, base);
            if (lg[v] < 0.99f || r < base * 1.05) fails++;
            sb_cfg.layer[v] = 0;
            run(6, 0, 0);
            printf(", gone to %.4f\n", lg[v]);
            if (lg[v] > 0.001f) fails++;
        }
        fresh();
        sb_cfg.run = 1; sb_cfg.layer[0] = sb_cfg.layer[1] = sb_cfg.layer[2] = 1;
        sb_cfg.nsend = 150; sb_cfg.dark = 150; sb_cfg.echo = 100; sb_cfg.res = 100; sb_cfg.master = 100;
        sb_cfg.ksend = 100; sb_cfg.pings = 100; sb_cfg.hats = 100; sb_cfg.hiss = 100;
        snprintf(p, sizeof p, "%s/hottest.wav", dir);
        f = wav_open(p);
        pk = 0;
        run(6, f, &pk);
        for (v = 0; v < FX_N; v++) sb_fx(v, 1);
        run(4, f, &pk);
        for (v = 0; v < FX_N; v++) sb_fx(v, 0);
        sb_cfg.echo = 60;
        run(6, f, &pk);
        wav_close(f);
        printf("hottest: peak %.3f, limited %u, bad %u\n", pk, sb_limited, sb_bad);
        if (sb_bad || pk > 0.9) fails++;
        /* and the coldest: everything at 0, the tempo's ends, every shape and octave */
        fresh();
        memset((void *)&sb_cfg, 0, sizeof sb_cfg);
        sb_cfg.tempo = 80;
        sb_cfg.run = 1;
        run(3, 0, 0);
        for (v = 0; v < 12; v++) {
            sb_cfg.shape = (uint8_t)(v % SB_NSHAPE); sb_cfg.oct = (uint8_t)(v % 3); sb_cfg.root = (uint8_t)v;
            sb_cfg.tempo = v & 1 ? 140 : 80; sb_cfg.pattern = (uint8_t)(v % SB_NPAT); sb_cfg.etime = (uint8_t)(v & 3);
            sb_cfg.noise = 100; sb_cfg.filter = v * 9.0f; sb_cfg.layer[v % 3] = 1;
            run(1, 0, 0);
        }
        printf("every corner: bad %u\n", sb_bad);
        if (sb_bad) fails++;
    }
    /* 9. the kick: four a bar while the pattern plays, none with it off, quiet when stopped */
    {
        uint32_t k0;
        double bar;
        fresh();
        bar = 4 * 60.0 / sb_cfg.tempo;
        sb_cfg.run = 1;
        k0 = sb_kicks;
        run(4 * bar - 0.05, 0, 0);
        printf("kick: %u in 4 bars (want 16)", sb_kicks - k0);
        if (sb_kicks - k0 != 16) fails++;
        sb_cfg.kick_on = 0;
        k0 = sb_kicks;
        run(2 * bar, 0, 0);
        printf(", %u with it off", sb_kicks - k0);
        if (sb_kicks != k0) fails++;
        sb_cfg.kick_on = 1;
        sb_cfg.run = 0;
        run(2, 0, 0);
        printf(", stopped: %s\n", kk.on ? "still on" : "quiet");
        if (kk.on) fails++;
    }
    /* 10. swing: BIOKINETIC's first hit is on an off 16th (step 1): at SWING 100 it comes a third of a 16th later */
    {
        long at[2];
        int sw;
        for (sw = 0; sw < 2; sw++) {
            long n = 0;
            uint32_t h0;
            fresh();
            sb_cfg.pattern = 2;
            sb_cfg.swing = sw ? 100.0f : 0.0f;
            sb_cfg.run = 1;
            h0 = sb_hits;
            at[sw] = -1;
            while (n < 44100 && at[sw] < 0) {
                sb_render(buf, 1, 1.0f);
                if (sb_hits != h0) at[sw] = n;
                n++;
            }
        }
        {
            double sd = 15.0 / DEF.tempo * 44100.0, late = (at[1] - at[0]) / sd;
            printf("swing 100: the off 16th %.3f of a 16th late (want 0.33; at %ld, %ld)\n", late, at[0], at[1]);
            if (fabs(late - 0.33) > 0.01) fails++;
        }
    }
    /* 11. the sirens: a tap's burst ends on its own (as long as BURST says), held they go on; every siren at its
     *     nastiest, fully into the echo (200) with GRIT at 100: no bad values, held by the limiter */
    {
        int m;
        fresh();
        sb_cfg.run = 1;
        run(1, 0, 0);
        for (m = 0; m < SN_N; m++) {
            long n = 0;
            sb_siren(m, 1);
            sb_render(buf, 64, 1.0f);
            sb_siren(m, 0);
            while (sb_siren_on && n < 44100) {
                sb_render(buf, 64, 1.0f);
                n += 64;
            }
            /* (the burst, then its 15 ms fade to 1 %: 0.069 s) */
            printf("siren %d: a tap sounded %.3f s (BURST 1/8 and its fade: %.3f)\n", m, (n + 64) / 44100.0,
                   2 * 15.0 / DEF.tempo + 0.069);
            if (fabs((n + 64) / 44100.0 - (2 * 15.0 / DEF.tempo + 0.069)) > 0.01) fails++;
        }
        sb_siren(SN_RISE, 1);
        run(3, 0, 0);
        printf("siren held 3 s: %s\n", sb_siren_on ? "still on" : "stopped");
        if (!sb_siren_on) fails++;
        sb_siren(SN_RISE, 0);
        fresh();
        sb_cfg.run = 1; sb_cfg.ssend = 200; sb_cfg.sgrit = 100; sb_cfg.grit = 100; sb_cfg.slevel = 100; sb_cfg.echo = 95;
        sb_cfg.spitch = 0; sb_cfg.sspeed = 100;
        snprintf(p, sizeof p, "%s/sirens.wav", dir);
        f = wav_open(p);
        pk = 0;
        run(2, f, &pk);
        for (m = 0; m < 16; m++) {
            sb_siren(m & 3, 1);
            run(0.1, f, &pk);
            sb_siren(m & 3, 0);
            run(0.6, f, &pk);
            if (m == 8) { sb_cfg.spitch = 100; sb_cfg.sspeed = 0; sb_fx(FX_THROW, 1); }
        }
        sb_fx(FX_THROW, 0);
        sb_cfg.echo = 60;
        run(6, f, &pk);
        wav_close(f);
        printf("sirens at their nastiest: peak %.3f, bad %u\n", pk, sb_bad);
        if (sb_bad || pk > 0.9) fails++;
    }
    /* 12. the clap: how many land in 8 bars for each placement; DENSITY: the chord plays none, about half, all */
    {
        static const uint32_t WANT[SB_NCLAP] = {0, 4, 8, 16, 16, 2};   /* (the ghost: two a bar) */
        int pl;
        double bars8 = 8 * 4 * 60.0 / DEF.tempo;
        for (pl = 0; pl < SB_NCLAP; pl++) {
            uint32_t c0;
            fresh();
            sb_cfg.cplace = (uint8_t)pl;
            sb_cfg.run = 1;
            c0 = sb_claps;
            run(bars8 - 0.05, 0, 0);
            printf("clap placement %d: %u in 8 bars (want %u)\n", pl, sb_claps - c0, WANT[pl]);
            if (sb_claps - c0 != WANT[pl]) fails++;
        }
        for (pl = 0; pl <= 100; pl += 50) {
            uint32_t h0, c0;
            fresh();
            sb_cfg.pattern = 1;
            sb_cfg.density = (float)pl;
            sb_cfg.run = 1;
            h0 = sb_hits;
            c0 = sb_chords;
            run(20, 0, 0);
            printf("density %d: the chord on %u of %u hits\n", pl, sb_chords - c0, sb_hits - h0);
            if (pl == 0 && sb_chords != c0) fails++;
            if (pl == 100 && sb_chords - c0 != sb_hits - h0) fails++;
            if (pl == 50 && (sb_chords - c0 < (sb_hits - h0) * 35 / 100 || sb_chords - c0 > (sb_hits - h0) * 65 / 100)) fails++;
        }
    }
    printf(fails ? "FAILED %d\n" : "ok\n", fails);
    return fails != 0;
}
