# 1960s Modular Synthesizer (`synth`)

Patch-cord analog-style modular synthesizer inspired by early 1960s synthesizers and the **Jerboa** ATtiny85 modular synth, streaming `uint16` control/audio voltages to the `16,000 Hz` 10-bit PWM speaker queue.

## 12 Logic-Gate Patchbay
All **12 gates** start undefined (`?`) and unconnected. Each gate has:
- **`A` & `B` (left)**: Input pins (float to **50%** when unpatched, or tie to **`0%`** / **`100%`** rails).
- **`F` (right)**: Analog voltage output (`0..100%`).
- **`L` (bottom)**: Logic / gate / LED output (`0%` or `100%`).
- **`K` (slider)**: Per-gate knob voltage (`0..100%`).

## Zooming, Wiring & Listening
Tap any gate to zoom in and edit its **type**, **`K` slider**, and **pins**:
1. Tap a pin pad (`A`, `B`, `F`, `L`), then **`FROM`** to start a wire; touch a target gate, pick a pin, and tap **`TO`** to connect.
2. Cyclic feedback loops are allowed, and **tying two or more outputs together produces their average**.
3. Tap **`LISTEN`** on any pin to route it to the speaker; lazy evaluation computes only gates reachable from `LISTEN`.

## Gate Types
- **Oscillators & Sources**: `SIN`, `TRI`, `RAMP` (15-octave 1V/oct VFO/VCO), `PULS` (PWM), `NOIS` (sampled noise), `SEQ` (Bach *Jesu* 1V/oct melody + `L` gate).
- **Filters & Amps**: `VCF` (resonant 2-pole low-pass), `BPF` (resonant wah/formant), `VCA` (2-quadrant), `RING` (4-quadrant ring mod).
- **Modulators & Delay**: `ENV` (ADSR), `SLEW` (portamento), `HOLD` (S&H / T&H), `ECHO` (512-stage BBD delay), `MIX` (attenuverter + `A>B` comparator).

Open the **NE Menu Wedge** on the 12-gate board for demo patches (`Jesu (VCF)`, `Jesu (NoVCF)`, `Sci-Fi Lab`, `Ring Bell`), `Save Patch`, `Load Patch`, and `Clear All`.

See also: [Polyphonic Piano](piano.md)  [MOD Tracker](modtrack.md)
