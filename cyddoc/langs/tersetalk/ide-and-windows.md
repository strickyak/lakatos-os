# TerseTalk IDE, Windows & Logs

## Desktop Bar & Window Controls
TerseTalk runs a multi-window GUI on the `320×240` screen:

- **Top Desktop Bar**: Opens **Workspace**, **Browser**, **Find Class**, **Transcript**, built-in apps (`GraphApp`, `SpiroApp`, etc.), **Max** (toggles full-screen maximized top window), **Reload Prelude**, **Wipe default.log**, and **Exit**.
- **Moving & Resizing**: Drag a window's title bar to move it or tap to bring it to front; drag the bottom-right corner handle to resize, or tap `[X]` on a window's title bar to close it.
- **App Menu**: When the front window is an `App` subclass (like `GraphApp` or `SpiroApp`), the top bar exposes its custom `appMenu` actions (presets, zoom, spin, save/load `.doc`).

## Workspace, Browser & Transcript
- **Workspace**: Type or edit TerseTalk expressions via the stylus keyboard and evaluate them; results display in the scrollable bottom pane.
- **Class Browser**: Inspect any built-in or user class, view its `vars` and instance/class methods, and recompile methods live into the running VM!
- **Transcript**: Shared log window (`Transcript show: 'hi'`) for trace output.

## Prelude & Live Change Log
- At startup, TerseTalk loads `/sd/tersetalk/prelude.tt` (or `/net/tersetalk/prelude.tt`) plus your saved class/method edits journaled in `default.log`.
- **Wipe default.log** resets live class/method edits cleanly back to `prelude.tt`.

Next: [Expressions, `$` & `!` Syntax](syntax.md)
