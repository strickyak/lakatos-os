# Logo Turtle Movement & Shapes

The turtle starts at the center of the `320×216` canvas (`(0, 0)`, heading `0` degrees straight up) with its pen down.

## Movement & Heading
- `FD dist` / `BK dist`: Move forward or backward by `dist` pixels.
- `RT deg` / `LT deg`: Turn clockwise (right) or counter-clockwise (left) by `deg` degrees.
- `HOME`: Return to `(0, 0)` with heading `0`.
- `SETXY x y` / `SETX x` / `SETY y`: Move directly to coordinates `(x, y)` (drawing if pen is down).
- `SETH deg`: Set absolute compass heading (`0`=North, `90`=East).

## Pen, Colors & Shapes
- `PU` / `PD`: Pen Up (move without drawing) and Pen Down.
- `CS`: Clear screen **and** reset turtle to `HOME`.
- `CLEAN`: Clear drawing canvas without moving the turtle.
- `PC c` / `BG c`: Set Pen Color (`0..15`) or clear Background to color `c` (`0..15`).
- `HT` / `ST` / `STAMP`: Hide turtle, Show turtle, or stamp the turtle triangle onto the canvas.
- `DOT` / `CIRCLE r` / `FCIRCLE r`: Plot a dot, circle outline, or filled circle at the turtle's position.
- `WAIT ms`: Pause `ms` milliseconds so you can watch animations unfold!

Next: [Procedures (`TO`), Loops & Math](procedures.md)
