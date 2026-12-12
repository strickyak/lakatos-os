# Lakatos OS for ESP32 Cheap Yellow Displays

Repository: [https://github.com/strickyak/lakatos-os](https://github.com/strickyak/lakatos-os)

This is a project to make toys for friends and family.
*  When ambient, it's a picture gallery.
*  But if you pick it up, it has games and demos and even programming languages to play with.
*  And if you plug it into your computer and tell Gemini what it is, Gemini can write more apps or even whole new firmware for you.

We are standardizing on this ELEGOO version of the Cheap Yellow Display:

ELEGOO 2-Pack ESP32 2.8-Inch Touch Displays, 240x320 ILI9341, USB-C WiFi
[ https://www.amazon.com/dp/B0FJQ6RK39 ]
Currently that's 2 devices for $28.

Also you'll need a USB-C cable and a power source (draws under 1 Watt).

Optional, but highly recommended, a tiny 8-ohm or 4-ohm speaker
[ such as https://www.amazon.com/dp/B0GTTWH8PC or https://www.amazon.com/dp/B0F3X3G31L ]
with Micro JST 1.25 mm 2-Pin interface.

Optional, if you are going to write more apps, a Micro SD card, 32GB or less (16GB is a good price point).

## Quick Start (`Makefile` Targets)

```bash
make push           # Build all .lapp apps + native.bin, flash Lakatos OS, and push apps to /sd/apps/
make lakatos        # Build .lapp apps + native.bin, compile & upload Lakatos OS firmware
make apps           # Compile LGolf (.lgolf) apps, .sapp subapps, and 8-headed native.bin into build/
make lakat          # Build ./build/lakat (compiler, assembler, disassembler, emulator, pusher, tether)
make web-installer  # Build self-contained WebSerial installer bundle in build/web-installer/
make monitor        # Open 115200-baud serial monitor
```

---

AI summary of the contents of this repo:
Firmware, **Lakatos OS / LCode** 32-bit bytecode runtime, **LGolf** compiler toolchain, and multi-head native app suite for the **ESP32-2432S028R** ("Cheap Yellow Display" / **ELEGOO 2.8" ESP32 Display**).

## 1. `lakatos` (`src/lakatos/`, `cmd/lakat/`, `pkg/lakat/`) — Lakatos OS & LCode Runtime

### Core OS Modules (`src/lakatos/`)
- [`src/lakatos/lakatos_main.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_main.cpp) — Lakatos OS graphical shell, file browser across `/flash`, `/sd`, and `/net`, Storage & About screens, Core 0 5 ms XPT2046 touchscreen scanner with top-left corner exit, and serial `@FUSE` protocol handler.
- [`src/lakatos/lakatos_config.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_config.cpp) — Persistent NVS configuration (`cyd_cfg` & `cyd_cal`): 3-tap touch calibration, Wi-Fi scanner, stylus keyboard, airport/timezone/NTP, device name + serial number, and Superhighway URL/password.
- [`src/lakatos/lakatos_vfs.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_vfs.cpp) — Unified VFS mounting `/flash` (`LittleFS`), `/sd` (`MicroSD`), and `/net` (Wi-Fi HTTP Superhighway client + HTTP/WebSocket bidirectional stream API and Core 0 background file prefetcher).
- [`src/lakatos/lakatos_loader.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_loader.cpp) — Fixed-address native `app_slot` loader (verifying SHA-256 against the `app_slot` partition to avoid redundant flash writes), transparent `.zip` deflate stream reader, and Core 0 audio engine on GPIO 26 (16-voice `15,625 Hz` wavetable/PCM mixer plus `16,000 Hz` 10-bit PWM `uint16` voltage-queue streaming).
- [`src/lakatos/lakatos_lcode_vm.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_lcode_vm.cpp) — Resident 32-bit **LCode** bytecode virtual machine with IEEE-754 `float32` support, coalescing `malloc`/`free` heap, nested `.sapp` subapp execution + `4 KB` Common Buffer IPC, and `OpSYSCALL` bridge, executing `.lapp` binaries directly in RAM with zero Flash wear.
- [`src/lakatos/lakatos_png.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_png.cpp) & [`src/lakatos/lakatos_jpg.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/lakatos/lakatos_jpg.cpp) — Streaming PNG and ROM `tjpgd` JPEG decoders/renderers plus 4-bit indexed palette rendering and PNG saving.

### Go Toolchain (`cmd/lakat/`, `pkg/lakat/`)
- [`cmd/lakat/main.go`](file:///home/strick/github.com/strickyak/yak-cyd/cmd/lakat/main.go) & [`pkg/lakat/`](file:///home/strick/github.com/strickyak/yak-cyd/pkg/lakat/compiler.go) — Go CLI (`./build/lakat`) providing:
  - `lakat compile` — Compiles **LGolf** (`.lgolf`) source files into signed `.lapp` bytecode packages.
  - `lakat asm` / `lakat dis` — LCode (`.lasm`) assembler and disassembler.
  - `lakat run` — Headless `320×240` `RGB565` LCode emulator with touch injection and framebuffer dump.
  - `lakat push` / `lakat ls` — Direct USB serial file transfer to `/flash` or `/sd` via the `@FUSE` protocol.
  - `lakat tether` — Mounts the device's live `/flash`, `/sd`, and `/net` VFS at `/tmp/lakatos/` via Linux FUSE.
- [`doc/writing-lakatos-apps.md`](file:///home/strick/github.com/strickyak/yak-cyd/doc/writing-lakatos-apps.md) — Guide to writing, compiling, emulating, and publishing `.lgolf` apps and games for Lakatos OS.

---

## 2. LGolf Bytecode Apps (`apps/*/*.lgolf` $\rightarrow$ `build/apps/*.lapp`)

RAM-resident `.lapp` apps compiled from **LGolf** (a Go-like language targeting the 32-bit LCode VM):

- [`apps/synth/synth.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/synth/synth.lgolf) — **Modular Synth**: 1960s-style 12-gate analog modular synthesizer streaming `uint16` control/audio voltages to the `16,000 Hz` 10-bit PWM speaker queue, with `A`/`B` inputs (`0%`/`50%`/`100%` rails), `F`/`L` outputs, `K` slider, 15 gate types (VCO/VFO `SIN`/`TRI`/`RAMP`/`PULS`, `NOIS`, 2× oversampled Chamberlin SVF `VCF`/`BPF`, `VCA`, `RING`, `ENV`, `SLEW`, `HOLD`, `ECHO`, `SEQ`, `MIX`), multi-output averaging, cyclic feedback nets, and lazy evaluation from `[LISTEN]`.
- [`apps/wind/wind.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/wind/wind.lgolf) — **Wind Chimes**: Polyphonic sine-wave wind chimes with selectable **E Min Pentatonic (Just)** (`E3..E6`), **G Maj Pentatonic (Just)** (`G3..G6`), and **Diminished** (`G3..G6` even-tempered) scales, 5.2s ADSR envelopes, Poisson arrival timing, interactive chime tubes, and `PACE` / `VOL` (`0..11`) sliders.
- [`apps/doc/doc.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/doc/doc.lgolf) — **Documentation Viewer**: On-device hypertext Markdown browser for [`cyddoc/`](file:///home/strick/github.com/strickyak/yak-cyd/cyddoc/README.md) with hard/soft links, breadcrumbs, 16-deep Back history, scrollbar, and color themes.
- [`apps/apl/apl.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/apl/apl.lgolf), [`apps/basic/basic.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/basic/basic.lgolf), [`apps/logo/logo.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/logo/logo.lgolf), & [`apps/shell/shell.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/shell/shell.lgolf) — **On-Device Languages & Shell**: IBM-style 0-origin integer APL with custom glyph keypad & workspaces, Dartmouth/micro BASIC, Turtle Graphics Logo, and Unix-like shell with globbing and `.sapp` subcommands (`ls`, `cp`, `mv`, `rm`).
- [`apps/calc/calc.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/calc/calc.lgolf), [`apps/graph/graph.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/graph/graph.lgolf), [`apps/sunclock/sunclock.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/sunclock/sunclock.lgolf), [`apps/chat/chat.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/chat/chat.lgolf), [`apps/croquet/croquet.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/croquet/croquet.lgolf), & [`apps/dice-3d/dice-3d.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/dice-3d/dice-3d.lgolf) — **Tools & Network Worlds**: Scientific/RPN calculator, function plotter, World Sun Clock, Superhighway WebSocket chat, multiplayer 3D Croquet world, and 3D physics dice roller.
- [`apps/life/life.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/life/life.lgolf) — **Conway's Life**: Toroidal cellular automaton (`2,382` bytes compiled `.lapp`, also embedded in ROM seed).
- [`apps/gallery/gallery.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/gallery/gallery.lgolf) — **Gallery Viewer**: Full-screen PNG/JPEG slideshow viewer across `/sd`, `/flash`, and `/net` with Core 0 background prefetching.
- [`apps/weather/weather.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/weather/weather.lgolf) — **NOAA Weather**: Live NOAA Aviation Weather METAR viewer with local caching.
- [`apps/paint/paint.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/paint/paint.lgolf) — **Paint**: 16-color 4-bit indexed palette drawing canvas with PNG export to `/sd` or `/flash`.
- [`apps/mandelbrot/mandelbrot.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/mandelbrot/mandelbrot.lgolf) — **Mandelbrot**: Interactive tap-to-zoom Mandelbrot set explorer.
- [`apps/ising/ising.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/ising/ising.lgolf) — **Ising Spin**: 2D ferromagnetic Ising model Monte Carlo simulation around $T_c \approx 2.27$.
- [`apps/dendrite/dendrite.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/dendrite/dendrite.lgolf) — **Dendrite DLA**: Diffusion-Limited Aggregation crystal growth simulation.
- [`apps/bounce/bounce.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/bounce/bounce.lgolf) — **Bouncing Ball**: Checkered 3D bouncing sphere animation.
- [`apps/rubik/rubik.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/rubik/rubik.lgolf) — **Rubik's Cube**: Interactive 3D projected Rubik's Cube.
- [`apps/puzzle15/puzzle15.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/puzzle15/puzzle15.lgolf) — **15-Puzzle**: Classic sliding tile puzzle.
- **Arcade Games**:
  - [`apps/breakout/breakout.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/breakout/breakout.lgolf) — **Breakout**
  - [`apps/invaders/invaders.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/invaders/invaders.lgolf) — **Space Invaders**
  - [`apps/tetris/tetris.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/tetris/tetris.lgolf) — **Tetris**
  - [`apps/galaga/galaga.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/galaga/galaga.lgolf) — **Galaga**
  - [`apps/defender/defender.lgolf`](file:///home/strick/github.com/strickyak/yak-cyd/apps/defender/defender.lgolf) — **Defender**

---

## 3. 8-Headed Native App Bundle (`build/apps/native.bin`)

Built by [`tools/build_lapp.py`](file:///home/strick/github.com/strickyak/yak-cyd/tools/build_lapp.py) and linked with [`ld/lakatos_app.ld`](file:///home/strick/github.com/strickyak/yak-cyd/ld/lakatos_app.ld) into a single `native.bin` (`~186 KB` in the `192 KB` `app_slot` partition) with overlaid per-app `.bss` sections in the `32 KB` `app_ram` arena. Tiny ~210-byte `.lapp` launcher stubs call `join_native("native.bin", "<app>")`, so switching between any of the 8 native apps verifies the existing SHA-256 in `app_slot` and launches instantaneously with **zero flash wear**:

1. [`apps/piano/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/piano/piano.cpp) (`piano.lapp`) — **Piano**: Polyphonic touch keyboard with selectable instrument waveforms and envelopes.
2. [`apps/modtrack/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/modtrack/modtrack.cpp) (`modtrack.lapp`) — **MOD Tracker**: 4-channel Amiga ProTracker (`.mod` / `.mod.zip`) player and live pattern view.
3. [`apps/midiplay/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/midiplay/midiplay.cpp) (`midiplay.lapp`) — **MIDI Player**: Standard MIDI file (`.mid` / `.mid.zip`) synthesizer and 16-channel note waterfall visualizer.
4. [`apps/radio/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/radio/radio.cpp) (`radio.lapp`) — **Radio**: Internet MP3 streaming radio player (`minimp3` decoder) with real-time spectrum and waveform scope.
5. [`apps/ham/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/ham/ham.cpp) (`ham.lapp`) — **Ham SDR**: KiwiSDR HF receiver (`sybil.yak.net:8073`) over WebSocket with 4:1 IMA-ADPCM audio decompression, **75m / 40m / 20m** band buttons (`LSB` / `USB` / `AM`), `1 kHz` frequency slider + `±1 kHz` step buttons, and live dBm S-Meter.
6. [`apps/smallertalk/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/smallertalk/app_main.cpp) (`smallertalk.lapp`) — **SmallerTalk-80**: Smalltalk-80 bytecode VM, compiler, `ST80` image snapshot loader/saver, and windowed Class Browser + Workspace + Transcript GUI.
7. [`apps/tersetalk/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/tersetalk/tersetalk_cyd.cpp) (`tersetalk.lapp`) — **TerseTalk**: Single-precision `float32` Smalltalk-inspired live object environment and canvas scripting system with `/sd/tersetalk/prelude.tt`.
8. [`apps/ambient/`](file:///home/strick/github.com/strickyak/yak-cyd/apps/ambient/ambient_cyd.cpp) (`ambient.lapp`) — **Ambient Frame**: Idle photo gallery & `.sapp` visual subapp host.

---

## 4. WebSerial Browser Installer (`web-installer/`)

Run `make web-installer` to assemble a self-contained static site in `build/web-installer/` (using [`web-installer/index.html`](file:///home/strick/github.com/strickyak/yak-cyd/web-installer/index.html)) that flashes the bootloader, partitions, Lakatos OS firmware, and pre-populated LittleFS image (`/flash/apps/*.lapp` and `/flash/apps/native.bin`) directly from Chrome/Edge over WebSerial.

---

## 5. Standalone Demo Firmwares (`demo1`, `demo2`)

### `demo1` (`src/demo1/`) — Multi-App Launcher Suite
Build & flash with `make demo1`:
- [`src/demo1/cyd_shell.h`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/cyd_shell.h) & [`src/demo1/launcher.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/launcher.cpp) — Shared hardware API, main launcher menu, and 3-tap NVS touch calibration.
- [`src/demo1/demo_whack.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_whack.cpp) — **Whack-a-Mole**: 30s arcade target tap & reflex test.
- [`src/demo1/demo_life.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_life.cpp) — **Conway's Life**: White-on-black cellular automaton (`80x54` toroidal grid) with stylus line drawing.
- [`src/demo1/demo_rainbow.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_rainbow.cpp) — **65K Rainbow**: Interactive `RGB565` HSV spectrum picker, plasma waves, and rainbow brush.
- [`src/demo1/demo_taz.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_taz.cpp) — **TAZ.TXT Reader**: Fetches random paragraphs from `http://yak.net/taz.txt` via HTTP `Range` requests (`HTTP 206 Partial Content`).
- [`src/demo1/demo_thumb.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_thumb.cpp) — **YAK THUMBS**: Fetches random JPEG thumbnails from `http://yak.net/strick/thumb/` and decodes them via ESP32 ROM `tjpgd` (`2X ZOOM`, `1X`, `4-UP`).
- [`src/demo1/demo_weather.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_weather.cpp) — **NOAA WEATHER**: Live NOAA METAR & NWS station observations for **NYC, LAX, ATL, ORD, SFO, Denver, and Seattle**.
- [`src/demo1/demo_settings.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_settings.cpp) & [`src/demo1/demo_wifi.cpp`](file:///home/strick/github.com/strickyak/yak-cyd/src/demo1/demo_wifi.cpp) — Brightness, Home Airport & Timezone, Wi-Fi scanner, and touch calibration.

### `demo2` (`src/demo2/`) — Second Standalone Firmware
Build & flash with `make demo2`.
