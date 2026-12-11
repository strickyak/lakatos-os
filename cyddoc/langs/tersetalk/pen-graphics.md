# Pen & Bitmap Graphics

Inside `onPaint:`, argument `a` is a `Pen` bound to your window's viewport (you can also draw off-screen into a `Bmp`).

## Colors & Clearing
- **3-Digit Octal-like RGB Shorthand (`000` .. `888`)**: e.g. `p clear: 000` (black), `p clear: 001` (deep navy), `p color: 068` (sky blue), `p color: 840` (orange).
- **Named Color Messages**: `p white`, `p red`, `p green`, `p blue`, `p yellow`, `p cyan`, `p magenta`, `p gray`.
- **HSV Rainbow**: `p hue: deg` (`0..360`) sets bright saturated rainbow hues!

## Pixel Drawing (`x @ y`)
```
p clear: 000.
p yellow $ line: 10 @ 10 to: 120 @ 80.
p cyan $ text: 'Hello CYD' at: 8 @ 8.
```
Query viewport dimensions with `p wid`, `p hei`, and `p fontH`.

## World Coordinates & Function Plotting
Map mathematical world coordinates `(wx0 @ wy0)` .. `(wx1 @ wy1)` onto the window so `plot:` and drawing commands scale automatically:
```
p clear: 001 $ world: -6.28 @ -2 to: 6.28 @ 2 $ axes.
p yellow plot: FN(x: (x * 3) sin / x).
```
Compare standalone graphing app: [Function Graph](/tools/graph.md)
