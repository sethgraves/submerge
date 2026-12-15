# SUBMERGED

Submerged dub techno for the M-Vave FM-1, after Porter Ricks and Basic Channel. A deep 4/4 kick, a sub drone that
pumps against it, and a ghost chord buried under a slow resonant low-pass, all soaked in AMBI-DUB's tape echo. Noise,
metal and bubbles layer in and out on the keys, four crushed sirens fire bursts into the echo, and a muffled clap
echoes behind it all.

You play it like a dub engineer, by riding a few knobs. Nothing rides them for you, but each one can wobble on its
own if you ask it to.

Working name, in development: there's no release yet.

![SUBMERGED on the FM-1](app/docs/img/screen-playing.png)

## Install (development builds)

1. Open the latest run under [Actions](https://github.com/sethgraves/submerge/actions) and download its "packages"
   artifact. Unzip it to get `submerged.fwsc`.
2. Install it with M-Flasher, the same way as any other FM-1 firmware.

## Playing

| Main knobs | |
| --- | --- |
| K1 FILTER | the chord's low-pass, dark to bright |
| K2 WATER | how deep it sinks: a low-pass and phasing over everything |
| K3 ECHO | AMBI-DUB's echo knob: 0 to 50 brings it in, 50 to 85 longer tails, past 85 it spirals. Pull it back and it settles |
| K4 LENGTH | how long each chord hit rings |
| SELECT | the chord's resonance (shown by the chord on the screen) |

| Keys | |
| --- | --- |
| F3 NOISE, G3 METAL, A3 BUBBLES | the layers, while held. Hold a layer key and turn K1 for the layer filter |
| F#3 WAIL, G#3 ZAP, A#3 ALARM, B3 RISE | the sirens. Tap for a burst, hold to keep it going. Hold a siren key and turn K1 for their speed, K2 pitch, K3 grit, K4 how much goes into the echo |
| D#4 | a clap, played by hand |
| F#4 | the clap on its own (where the CLAP page says it lands) on and off; lit while on |
| Middle C and up | AMBI-DUB's glitch keys, held: C Stutter, D Slow stutter, E Reverse, F Lossy, G Dropout, A Echo throw, B Filter dive, C# Slicer. Every octave |

**Pages:** hold a page button and K1 to K4 play its page. Let go and they're the main knobs again.

| Hold | Page | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- | --- |
| ENV | LOOP | density: the chance each hit plays the chord (the layers keep every hit) | layer filter | sub drone (pressure) | tape bed |
| EDIT | MIX | loop level | loop into the echo | ticks | clap level |
| SEL | KICK | level | tail | saturation | into the echo |
| HOME | CLAP | where it lands: every other 3, every 3, 2 and 4, 3 and a ghost, every fourth 3 | muffle | tail | into the echo |
| FX | ECHO | time (1/8, dotted 1/8, 1/4, dotted 1/4) | darkness | wow | water drift |
| REC | TOP | a siren tap's length (1/16 to 1/4) | the sirens' level | sonar pings | GRIT: everything but the kick and sub crushed |
| GLO | ALL | tempo (80 to 140) | swing | wobble speed | output |

| Other controls | |
| --- | --- |
| PRESET | the chord: MINOR 7, MINOR 9, FOURTHS, FIFTH |
| OCT- / OCT+ | the chord's octave: LOW, MID, HIGH |
| SEQ | the pattern: PRESSURE, BALLAST, BIOKINETIC, SPARSE |
| ALGORITHM | the root |
| ARP | the kick on and off |
| PLAY | the pattern on and off. The echo rings on |
| MASTER | volume |
| SAVE | keeps everything as the power-on sound |
| HOME, tapped | a meter for testing: the busiest moment's CPU, dropouts and kicks |

**Wobble:** hold LFO and turn a knob to set how much it wobbles instead of its value. It works on FILTER, WATER, ECHO,
LENGTH, resonance (turn SELECT), and density, layer filter and the sub drone (with ENV held too). 0 is still.

Power-on sound: the sketch's. F, 100 bpm, MINOR 7, PRESSURE pattern, the kick on, the clap on every other 3, FILTER
wobbling a little.

## For developers

Built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and felucca-bsp, from Felucca by Leo
Kuroshita (Hugelton Instruments). Started from [AMBI-DUB](https://github.com/sethgraves/fm1-fog). Its sound was
sketched in a browser first (`app/sketch/submerged-sketch.html`) and ported figure for figure.

- `app/`: the firmware (`python3 base/tools/build.py app`, or `--host` for the simulator)
- `app/dsp/sub.c`: the sound engine
- `app/sketch/`: the sketch, and a tool that compares the port against it (`compare.py`)
- `base/`: fm1-base, vendored

Tests, run on every build:

    python3 base/tools/build.py app --host
    app/build/host/submerged_host app/tests/basic.txt build/run     # the panel
    cc -O2 -DPLAT_HOST -I base/include -I app/dsp app/tests/sub_test.c -lm -o build/sub_test
    build/sub_test build                                            # the engine

Every push builds a development package (the run's "packages" artifact). A tag `vX.Y` builds, signs and publishes a
release (`.github/workflows/release.yml`, notes in `.github/release-notes.md`).

MPL-2.0, as fm1-base.
