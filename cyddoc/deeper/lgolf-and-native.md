# LGolf `.lapp`, Subapps & `native.bin`

Lakatos uses two zero-flash-wear app architectures on the ESP32 (`320×240` ILI9341 + Core 0 XPT2046 touch, 16-voice `15,625 Hz` mixer & `16,000 Hz` 10-bit PWM voltage queue):

## 1. LGolf / LCode Bytecode Apps (`.lapp`)
Most Lakatos apps (including `doc`, `apl`, `basic`, `logo`, `shell`, `synth`, `croquet`, and arcade games) are written in **LGolf** — a statically-typed Go subset with `int`, hardware-FPU `float32`, packed `byte`/`uint16` arrays, structs, and direct display/VFS/audio/WebSocket syscalls.
- `.lapp` binaries `<= 32 KB` execute zero-copy in-place inside `gLakatosAppRamArena`, leaving maximum heap for app data and Wi-Fi.

## 2. Nested `.sapp` Subapps & Common Buffer IPC
An LGolf app (like [shell](/langs/shell/)) can invoke lightweight `.sapp` child programs via `os_run_subapp(path, arg)` and exchange structured arguments and output through a persistent `4 KB` session **Common Buffer** (`os_common_read` / `os_common_write`).

## 3. Multi-Head Native C++ Bundle (`native.bin`)
Compute-heavy C++ apps ([tersetalk](/langs/tersetalk/), [smallertalk](/langs/smallertalk/), [piano](/audio/piano.md), [modtrack](/audio/modtrack.md), [midiplay](/audio/midiplay.md), [radio](/audio/radio.md), [ham](/audio/ham.md), `ambient`) link into one shared `native.bin` cached in the `192 KB` `app_slot` flash partition with overlaid `.bss` segments. Tiny `.lapp` stubs (`join_native("native.bin", "tersetalk")`) verify the SHA-256 and jump in with **zero flash erases** when switching heads!
