# Vibez: design notes

A lamp-and-photocell phase modulator of the late 1960s. No code, text or artwork was copied; no GPL source was opened.

## Sources

1. Darabundit, Wedelich and Bischoff, DAFx-19 paper on a digital grey-box model of this circuit (CC BY 3.0),
   https://ccrma.stanford.edu/~champ/files/DAFx2019_paper_31.pdf. Used: four series phase-splitter stages, one lamp and
   four CdS cells; chorus = even mix of dry and wet, vibrato = wet; Intensity scales the lamp's LFO; speed up to about
   7.6 Hz; the stage transfer function H(s) = a*ke*w0/(s+w0) - b*(kc*w0+s)/(s+w0); and its measured table:

   | Stage | Cap | alpha | beta | LDR average | minimum | maximum |
   |---|---|---|---|---|---|---|
   | 1 | 15 nF | 1.01 | 1.11 | 405 k | 12.7 k | 2.79 M |
   | 2 | 220 nF | 0.98 | 1.09 | 233 k | 6.86 k | 2.59 M |
   | 3 | 470 pF | 0.97 | 1.10 | 290 k | 7.69 k | 3.32 M |
   | 4 | 4.7 nF | 0.95 | 1.09 | 240 k | 6.22 k | 4.16 M |

2. Web search (DIY forum posts): 1 uF emitter capacitor and 4.7 k in series with each cell. **Our reading** (some
   sources say a factory drawing shows 47 k).

## Model

- Stage: y = (alpha+beta)*ke*LP(x) - beta*x, one trapezoidal one-pole per stage and side, prewarped, its coefficient
  recomputed every 16 samples and ramped every sample. Frequencies are clamped under 0.45 fs.
- Lamp (**our reading**, all of it): drive v = bias + swing*sin, bias = 0.80 - 0.34*Throb, swing = 0.56*Intensity;
  filament temperature follows v^2 with 16 ms up / 26 ms down; light = (T/1.45)^3.
- Cells (**our reading**): follow the light with 7 ms up / 45 ms down (each cell a little different in speed and
  light); resistance 1/(1/Rmax + x^0.85/Rmin) with the paper's limits.
- LFO: a sine, 0.5 to 7.6 Hz (**our reading** of the bottom end), treadle inertia as a one-pole on log frequency.
- Preamp (**our reading**): u/sqrt(1+u^2) with a bias, first-order antiderivative anti-aliasing, 8 Hz DC blocker.
- Output: tilt at 900 Hz, soft ceiling at -1 dBFS. Engage crossfades over 8 ms; off is the input bit for bit.

## Measurements (tests/dsp_test.cpp, 44.1 kHz, Windows PC)

| What | Result |
|---|---|
| Rendered stages against the circuit's transfer function | worst 0.48 dB (8 tones) |
| Main notch sweep at Intensity 25 / 50 / 100 % (2 Hz) | 244-1443 / 136-3053 / 128-8618 Hz |
| Low notch at the same settings | 20-25 / 20-52 / 20-152 Hz |
| Cell 1 resistance, mean at 25 / 50 / 100 % | 301 k / 322 k / 235 k (paper: 405 k) |
| Sweep rise / fall (10 to 90 %) at 1, 3, 7 Hz | 207/306, 56/150, 21/69 ms |
| Vibrato peak deviation on 1 kHz, Intensity 50 / 100 % | 5/10, 14/24, 18/29 cents at 1, 3, 7 Hz |
| Mono sum, Stereo 0 / 50 / 100 % | 0.00 / -1.12 / -1.67 dB |
| THD at -12 dBFS, 1 kHz, Drive 0 / 25 / 100 % | 1.95 / 3.66 / 30.2 % |
| Switching and knob jumps | largest second difference 2.8 x a clean sine's |
| 40 s of random settings, bends on | peak 0.883 |
| Tempo lock, 60 s at 93 BPM | no drift |
| CPU | 0.42 % one lamp, 0.57 % two lamps bent |

Against the published analyses: one strong notch at a time moving over several octaves with a second, low one;
faster rise than fall, growing with speed; depth shrinking as the lamp can no longer keep up at 7 Hz. The paper's own
measured sweep figures were not reproduced point for point, and no recording of a unit was compared.

## Page

Treadle, console and our deck on the desk, one Blender scene (tools/stomp3d). Local additions to the kit copy: a
two-colour rocker switch, a toggle that moves up and down, standing parts (tread plate, rubber strips, jacks, DIN
socket), and a toggle patch size. The script name is our own lettering (tools/wordmark.py).
No fuse knob and no side knob on the treadle.
