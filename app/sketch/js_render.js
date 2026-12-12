// SPDX-License-Identifier: MPL-2.0
// The sketch's own engine (submerged-sketch.html, between its ENGINE and END marks), offline, at 44.1 kHz:
//   node js_render.js OUT.f32 SECONDS '{"filter":60, "holds":[0,1]}'
// Writes interleaved stereo float32. The settings are the sketch's names; holds: the layers held (0 NOISE ..).
const fs = require('fs'), path = require('path');
const html = fs.readFileSync(path.join(__dirname, 'submerged-sketch.html'), 'utf8');
const src = html.slice(html.indexOf('/*ENGINE*/'), html.indexOf('/*END*/'));
const Engine = new Function(src + '\nreturn Engine;')();
const [, , out, secs, js] = process.argv;
const o = JSON.parse(js || '{}');
const e = new Engine(44100);
const sirenMode = o.siren; delete o.siren;
e.set(Object.assign({voice: 3, fenv: 40}, o));
for (const k in e.t) e.c[k] = e.t[k];
e.ed = e.ed_to;
(o.holds || []).forEach(h => e.set({hold: [h, 1]}));
e.set({playing: true});
if (sirenMode !== undefined) e.set({siren: [sirenMode, 1]});
const N = Math.floor(secs * 44100), L = new Float32Array(N), R = new Float32Array(N);
for (let i = 0; i < N; i += 128) { const n = Math.min(128, N - i); e.render(L.subarray(i, i + n), R.subarray(i, i + n), n); }
const b = Buffer.alloc(N * 8);
for (let i = 0; i < N; i++) { b.writeFloatLE(L[i], 8 * i); b.writeFloatLE(R[i], 8 * i + 4); }
fs.writeFileSync(out, b);
