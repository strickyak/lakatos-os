# Functions & Del Editor (`∇`)

User functions are opened and closed with `∇` (`DEL`, on `[ABC]` Row 3 right or `[APL]` Row 1 right).

## Explicit Return (`Z ←`) vs. Void Procedures
In IBM APL\360, a function returns a value **only** if its header declares a result variable with `←`:
```
      ∇ Z ← II N
[1]   Z ← +/ 1 + ⍳N
[2]   ∇
      H ← II 18
      H
171
```
If you omit `Z ←` (`∇ II N`), the last line may print a value when run interactively, but the function itself returns **no value** (void), so `H ← II 18` raises `VALUE ERROR`.

`Z` is a normal mutable local variable throughout the call: assigning `Z` on line 1 does **not** return early. You can read, index-assign (`Z[I] ← ...`), and overwrite `Z` across lines; whatever `Z` holds when the function exits becomes the return value.

## Arity & Local Variables (`;A ;B`)
Headers support `0`, `1`, or `2` arguments plus up to **4** semicolon-declared local variables (`;` is on `[APL]` Row 2 right):
- Niladic: `∇ Z ← ROLL ;A`
- Monadic: `∇ Z ← FAC N ;I`
- Dyadic: `∇ Z ← X HYP Y ;DX ;DY`

Result `Z`, parameters `X`/`Y` (cloned on entry), and `;LOCAL` variables are **dynamically scoped**: they shadow any global of the same name during the call and restore the global on return. Unassigned locals start empty (`VALUE ERROR` if read before `←`).

## Editing Existing Functions
- `∇FN∇`: Lists all lines of `FN` without staying in editor mode.
- `∇FN`: Re-opens `FN` at `[N+1]` to append or edit lines.
- Inside `[n]` prompts: type `[2] NEW CODE` to replace line `2`, `[0]` to list the function, or `∇` (at the start or end of a line) to save and close.

## Branching (`→`) & Return Rules
Inside a function (`1 .. N` lines):
- `→K` jumps to line `K` (if `K` is a non-empty vector, it jumps to its first element `K[0]`).
- `→⍳0` (or any **empty** array) is a **no-op** and falls through to the next line!
- A function returns when:
  - Execution falls past the final line `N`,
  - `→0` (or `→X` where non-empty `X[0] < 1` or `X[0] > N`),
  - Bare `→` with no argument (returns immediately from the active function).

Idiomatic conditional return / loop:
```
      ∇ Z ← FAC N
[1]   Z ← 1
[2]   →(N ≤ 1) / 0
[3]   Z ← Z × N
[4]   N ← N - 1
[5]   →2
[6]   ∇
```
When `N ≤ 1` is `1`, `1/0` is `,0` so line 2 returns `Z`; when `0`, `0/0` is empty (`⍳0`) so execution continues to line 3.

See also: [Workspaces](workspaces.md)  [Logo TO Procedures](/langs/logo/procedures.md)
