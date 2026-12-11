# Function Grapher (`graph`)

Plots algebraic and scientific functions `y = f(x)` across all 320 horizontal pixel columns using a compiled RPN expression evaluator.

## Expression Syntax
Tap the `f(x)` bar to enter an expression on the stylus keyboard:
- Operators: `+`, `-`, `*`, `/`, `^` (power), parentheses, and **implicit multiplication** (`2x^2 - 3x + 1`, `2 sin(3x)`).
- Constants: `pi`, `e`.
- Functions: `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `ln`, `exp`, `log`, `sqrt`, `abs`, `floor`, `ceil`.

## Viewport Controls & Trace
- **Zoom & Pan**: Bottom bar buttons `+` (Zoom In), `-` (Zoom Out), `<`, `>`, `^`, `v`.
- **Exact Bounds (`XY`)**: Opens a modal dialog to set exact `X Min`, `X Max`, `Y Min`, and `Y Max` corner coordinates.
- **Trace**: Tap directly on the plot area to place a crosshair and read exact `(x, f(x))` coordinates.

See also: [Scientific Calc](calc.md)  [TerseTalk GraphApp](/langs/tersetalk/pen-graphics.md)
