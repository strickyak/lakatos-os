# BASIC Statements & Math

## Variables & Expressions
- **Variables**: Single-letter numeric variables `A` .. `Z`, plus a 256-element indexed array `A(0)` .. `A(255)`.
- **Operators**: `+`, `-`, `*`, `/`, `%` (mod), `=`, `<>` / `!=`, `<`, `<=`, `>`, `>=`, `AND`, `OR`, `NOT`.
- **Math Functions**: `SIN(x)`, `COS(x)`, `TAN(x)`, `ATN(x)`, `SQR(x)`, `ABS(x)`, `INT(x)`, `SGN(x)`, `RND(n)`.

## Control Flow & I/O Statements
- `[LET] X = expr`: Assigns a variable or `A(I) = expr`.
- `PRINT expr; "text", ...`: Prints text/numbers onto the graphics/text viewport (`;` suppresses newline).
- `INPUT "Prompt"; X`: Opens the stylus keyboard to read a numeric value into `X`.
- `IF cond THEN stmt [ELSE stmt]`: Conditional execution or line jump (`IF X > 10 THEN 200`).
- `FOR V = start TO limit [STEP s]` ... `NEXT V`: Counted loop (up to 16 nested loops).
- `GOTO line` / `GOSUB line` ... `RETURN`: Unconditional jump and 32-deep subroutine call stack.
- `SLEEP ms` (or `PAUSE ms`): Pauses execution while checking `STOP`.
- `REM comment` / `END` / `STOP`.

## Saving & Loading
Tap **SAVE** or **LOAD** on the top bar to store or pick BASIC programs in `/sd/basic/`.

Next: [16-Color Graphics Commands](graphics.md)
