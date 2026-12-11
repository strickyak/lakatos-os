# APL Keyboard & Symbols

The APL app uses a tall 4-row resistive-touch keyboard (`11` keys per row) with two planes toggled by the bottom-left `[APL]` / `[ABC]` key.

## Default Plane (`[ABC]`: Digits & Letters)
```
Row 1:  1  2  3  4  5  6  7  8  9  0  ¯
Row 2:  Q  W  E  R  T  Y  U  I  O  P  ←
Row 3:  A  S  D  F  G  H  J  K  L  )  ∇
Row 4: [APL] Z  X  C  V  B  N  M [SPC] [EXE]
```
Common keys (`¯`, `←`, `)`, `∇`) sit directly on the right edge of `[ABC]` so you rarely have to switch planes while typing variable names, numbers, assignments, or `)LOAD`.

## Symbol Plane (`[APL]`: Primitives & Punctuation)
```
Row 1:  +  -  ×  ÷  ∣  *  /  \  ←  →  ∇
Row 2:  ⍴  ⍳  ,  ⍉  ⌽  ⊖  ∘  .  ¯  ⍝  ;
Row 3:  =  ≠  <  ≤  >  ≥  (  )  [  ]  ⌫
Row 4: [   ABC   ] [     SPC     ] [  EXE  ]
```

## High Minus (`¯`) vs. Subtract (`-`)
- `¯` (high minus, top-right of `[ABC]`) is part of a **negative numeric literal**: `¯5`, `10 ¯20 30`.
- `-` (on `[APL]` Row 1) is an **operator**: monadic negate (`-A`) or dyadic subtract (`A - B`).
- Writing `- 1 2 3` negates the entire vector (`¯1 ¯2 ¯3`), whereas `¯1 2 3` is a 3-element vector whose first item is `-1`.

## Top Bar Controls
- `UP` / `DN`: Scroll through the output transcript history.
- `CLR` (turns red `BRK` while running): Clear transcript, or tap `BRK` to interrupt a long loop (`INTERRUPT`).
- `KB`: Hide or show the touch keyboard (`22` visible transcript lines when hidden).

Next: [Arrays, Shape & Indexing](arrays.md)
