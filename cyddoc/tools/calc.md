# Scientific Calculator (`calc`)

Dual-mode **RPN** and algebraic **EQUALS** scientific calculator (`32-bit float`). Mode choices persist automatically in `/flash/etc/calc.cfg`.

## RPN vs. EQUALS & Angle Modes
- Tap **RPN / EQ** in the header to switch between a classic 4-level HP-style RPN stack (`X`, `Y`, `Z`, `T` with `ENT`, `DROP`, `SWAP`) and standard infix `=` evaluation.
- Tap **DEG / RAD** to toggle degrees vs. radians for trigonometric functions.

## `[FN]` Scientific Shift Prefix
Tap `[FN]` before a key to access its shifted scientific operation:
- Trig: `SIN`, `COS`, `TAN`, `ASIN`, `ACOS`, `ATAN`
- Logs & Powers: `LN`, `EXP`, `LOG`, `10^x`, `SQRT`, `x^2`, `y^x`, `1/x`
- Constants & Sign: `PI`, `e`, `ABS`, `+/-`, plus memory register `STO` / `RCL`

See also: [Function Graph](graph.md)  [APL Array Math](/langs/apl/)
