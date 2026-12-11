# Classes & Windowed Apps

## Defining Classes & Methods
In `.tt` files (`prelude.tt`) or the **Class Browser**, directive lines begin at column 0 and method bodies are indented by **1 space**:
```
cls Counter Object

vars Counter
 count step

meth Counter init
 count = 0.
 step = 1.
 me

meth Counter bump
 count = count + step.
 count
```
Use `clsmeth Counter newReady` to define a class-side method (`Counter new init`).

## Writing an Interactive Windowed `App`
Subclass `App` and open it with `MyApp open`! `App` hooks into the TerseTalk Window Manager automatically:

- `title`: Window title string.
- `init`: Initialize instance variables and return `me`.
- `onPaint:` (`a` is a `Pen`): Draw into the window's viewport (`a wid` by `a hei`).
- `onTouch:at:` (`a` is `'down'`, `'move'`, or `'up'`; `b` is `x @ y`): Handle touch!
- `onTick`: Periodic animation callback (enable with `myWin every: 75` for 75 ms frames; stop with `myWin every: 0`).
- `me dirty`: Marks the window for repaint.
- `appMenu`: Return `LIST('Action Label' @ 'selectorName'; ...)` to populate the top desktop menu when your window is active!

## Document Persistence (`/sd/docs/*.doc`)
Every `App` inherits automatic JSON state serialization (`saveDoc`, `saveDocPrompt`, `fileOut:`):
- Instance variables (excluding `transientVars`) and even `Bmp` bitmaps pack into `/sd/docs/<name>.doc` and reload cleanly via `loadDocState:`.

See built-in examples in `/sd/tersetalk/prelude.tt`: `GraphApp`, `SpiroApp`.
Next: [Pen & Bitmap Graphics](pen-graphics.md)
