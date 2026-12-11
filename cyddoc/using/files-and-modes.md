# File Browser & Idle Modes

## Unified Storage Trees
Open **FILES** from the Home menu to browse all three mounted storage trees:

- `/sd` - MicroSD card (primary storage for apps, docs, music, photos, and workspaces).
- `/net` - Remote Wi-Fi Superhighway server (or PC folder via `lakat tether -pc=dir`).
- `/flash` - Internal ESP32 LittleFS flash (`~1.7 MB`, great for offline favorites).

Tapping an `.lapp` launches it. Tapping an image (`.png` / `.jpg`) or text file previews it and offers **COPY -> /flash** or **DELETE**. For batch file operations with wildcards, use the [UNIX Shell](/langs/shell/).

## Activity Modes (Active, Ambient, Demo)
Open **MODE** from the Home menu to choose what Lakatos does when idle:

- **Active**: Stays on the Home screen until an idle timeout switches to Ambient.
- **Ambient**: Runs the configured ambient app (default [ambient](/tools/ambient.md) or [gallery](/tools/gallery.md)), cycling clocks, generative art, and photos until you touch the screen.
- **Demo**: Shuffles and showcases self-playing demos ([rubik](/games/rubik.md), [puzzle15](/games/puzzle15.md), [life](/games/life.md), [croquet](/tools/croquet.md), [wind](/audio/wind.md), and more).
