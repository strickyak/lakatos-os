# BASIC 16-Color Graphics

When you tap **RUN**, BASIC draws into a `320×216` viewport (`x = 0..319`, `y = 0..215`) below the 24-pixel top bar using a 16-color palette (`0` = Black, `1` = White, `2..15` = bright arcade colors).

## Drawing Commands
All shape commands take optional trailing `[, color]`; otherwise they use the active `COLOR`:

- `CLS [color]`: Clears the viewport (default `0` Black) and resets the `PRINT` cursor.
- `COLOR c`: Sets active drawing color (`0..15`).
- `POINT x, y [, c]`: Plots a single pixel.
- `LINE x1, y1, x2, y2 [, c]`: Draws a line segment.
- `RECT x, y, w, h [, c]`: Draws a rectangle outline.
- `FRECT x, y, w, h [, c]`: Draws a filled rectangle.
- `CIRCLE x, y, r [, c]`: Draws a circle outline.
- `FCIRCLE x, y, r [, c]`: Draws a filled circle.

## Example Program
```
10 CLS 0
20 FOR I = 1 TO 14
30 CIRCLE 160, 108, I * 7, I + 1
40 SLEEP 40
50 NEXT I
60 END
```

Compare with: [Logo Turtle](/langs/logo/turtle.md)  [Paint App](/tools/paint.md)
