#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The port against the sketch's own engine, setting by setting: level, peak, correlation and the spectrum by band.
Run from the repository's root (needs node and numpy):
    cc -O2 -DPLAT_HOST -I base/include -I app/dsp app/sketch/c_render.c -lm -o build/c_render
    python3 app/sketch/compare.py
Where the sound is the same samples (the kick, the sub, the chord) the correlation is near 1; the ticks, pings, noise
and bubbles roll different dice, so there only the level and the bands should agree."""
import json, os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
TMP = os.path.join('build', 'compare'); os.makedirs(TMP, exist_ok=True)
C_RENDER = os.path.join('build', 'c_render')

def js(secs, o):
    out = os.path.join(TMP, 'sketch.f32')
    subprocess.run(['node', os.path.join(HERE, 'js_render.js'), out, str(secs), json.dumps(o)], check=True)
    return np.fromfile(out, dtype='<f4').reshape(-1, 2)

def port(secs, o):
    out = os.path.join(TMP, 'port.f32')
    if 'spitch' in o: o = dict(o, spitch=50 + o['spitch'] / 2)   # the port's pitch reaches lower: the sketch's 0 is 50
    if o.get('clapOn') is False: o = dict(o, clapoff=1)
    args = [f'{k}={v}' for k, v in o.items() if k not in ('holds', 'clapOn')] + [f'L{h}=1' for h in o.get('holds', [])]
    subprocess.run([C_RENDER, out, str(secs)] + args, check=True, stderr=subprocess.DEVNULL)
    return np.fromfile(out, dtype='<f4').reshape(-1, 2)

EDGES = [20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000]
def bands(x):
    X = np.abs(np.fft.rfft(x[:, 0] * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / 44100)
    return [10 * np.log10(X[(f >= a) & (f < b)].sum() + 1e-20) for a, b in zip(EDGES[:-1], EDGES[1:])]

def report(tag, o, secs=12):
    a, b = js(secs, o), port(secs, o)
    n = min(len(a), len(b)); s = 2 * 44100
    a, b = a[s:n], b[s:n]
    ra, rb = np.sqrt((a ** 2).mean()), np.sqrt((b ** 2).mean())
    corr = np.corrcoef(a[:, 0], b[:, 0])[0, 1]
    print(f'{tag}: level sketch {20*np.log10(ra):.2f} dB, port {20*np.log10(rb):.2f} dB; '
          f'peak {np.abs(a).max():.3f} / {np.abs(b).max():.3f}; correlation {corr:.3f}')
    print('   port - sketch by band (dB, 20 Hz .. 16 kHz):', ' '.join(f'{y - x:+.1f}' for x, y in zip(bands(a), bands(b))))

QUIET = dict(hats=0, pings=0, hiss=0)
report('kick and sub', dict(QUIET, noise=0, echo=0))
report('the chord, dry', dict(QUIET, echo=0, kick=0, pressure=0))
report('power-on, no ticks, pings or bed', QUIET)
report('power-on', {})
report('snapshot 2 (ghost chord jam)', dict(filter=71, water=48, echo=67, pressure=65, res=32, len=20, pattern=2, noise=46,
       nsend=100, kick=73, tail=26, kdrive=23, ksend=48, hats=30, pings=56, wow=31, dark=100, etime=1, motion=30, hiss=35,
       tempo=94, swing=16, root=11, master=41))
for h, nm in enumerate(['NOISE', 'METAL', 'BUBBLES']):
    report(nm, dict(QUIET, echo=0, kick=0, pressure=0, holds=[h]), secs=30)
for m, nm in enumerate(['WAIL', 'ZAP', 'ALARM', 'RISE']):
    report('siren ' + nm + ', held, crushed (sketch pitch 0, grit 100)', dict(QUIET, noise=0, kick=0, pressure=0, echo=0, siren=m,
           spitch=0, sgrit=100, sspeed=44), secs=6)
report('siren WAIL, clean, into the echo, GRIT 60', dict(QUIET, noise=0, kick=0, pressure=0, siren=0, sgrit=0, grit=60), secs=8)
report('chord density 35 (BALLAST)', dict(QUIET, echo=0, kick=0, pressure=0, density=35, pattern=1, clapOn=False), secs=30)
for pl in range(5):
    report(f'the clap, placement {pl}', dict(QUIET, noise=0, kick=0, pressure=0, echo=0, cplace=pl), secs=20)
report('the clap muffled, long tail, into the echo', dict(QUIET, noise=0, kick=0, pressure=0, cfilter=90, ctail=100, csend=150), secs=20)
report('your settings (12 Dec, evening)', dict(filter=72, water=59, echo=58, pressure=30, res=53, len=54, pattern=3, noise=46, nsend=80,
       kick=37, tail=9, kdrive=23, ksend=100, hats=73, pings=13, wow=31, dark=100, etime=1, motion=30, hiss=42, tempo=94, swing=16,
       root=11, master=41, lfilter=100, shape=1, oct=1, density=35, clap=60, cplace=4, cfilter=56, ctail=100, csend=127), secs=30)
for g in (100, 150):
    report(f'siren WAIL held, grit {g}', dict(QUIET, noise=0, kick=0, pressure=0, echo=0, siren=0, sgrit=g, clapOn=False), secs=6)
