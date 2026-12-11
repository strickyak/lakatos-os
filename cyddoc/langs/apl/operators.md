# Operators, Reduce & Scan

## Right-to-Left Evaluation
Like classic IBM APL\360, all primitive and user functions have **equal precedence** and associate strictly right-to-left:
```
      3 × 4 + 2
18
      10 - 3 - 1
8
```
Use parentheses `(3 × 4) + 2` whenever you want left-first grouping. Comments start with `⍝`.

## Scalar Primitives (Element-by-Element)
Scalar functions apply automatically across matching shapes or broadcast a scalar against any array:

- `+`: Monadic `+Y` (identity); Dyadic `X + Y` (add).
- `-`: Monadic `-Y` (negate); Dyadic `X - Y` (subtract).
- `×`: Monadic `×Y` (signum: `¯1`, `0`, `1`); Dyadic `X × Y` (multiply).
- `÷`: Dyadic `X ÷ Y` (truncating integer division).
- `∣`: Monadic `∣Y` (absolute value); Dyadic `D ∣ N` (**residue** `N mod D` — note divisor `D` is on the **left**, e.g. `3 ∣ 10` is `1`!).
- `*`: Dyadic `X * Y` (integer power, `Y ≥ 0`).
- Comparisons `= ≠ < ≤ > ≥`: Return `1` for true and `0` for false:
```
      0 = 2 ∣ ⍳6
1 0 1 0 1 0
```

## Reduction (`f/`) & Scan (`f\`)
- `f/ A` folds `f` right-to-left along the last axis (`f/[K] A` folds along 0-based axis `K`).
- `f\ A` computes running prefixes along the last axis (`f\[K] A` along axis `K`).
```
      +/ 1 2 3 4 5
15
      +\ 1 2 3 4 5
1 3 6 10 15
      ×/ 1 + ⍳5
120
```

## Compress / Replicate (`B / A`) & Expand (`B \ A`)
When the left side of `/` or `\` is a boolean/integer vector `B` instead of a function:
- `B / A` selects (or repeats `B[i]` times) elements along the last axis (`B /[K] A` along axis `K`).
- `B \ A` expands `A` using `1`s in `B`, filling `0` positions with `0` (`B \[K] A` along axis `K`).
```
      P ← 2 + ⍳9
      (0 ≠ 2 ∣ P) / P
3 5 7 9
      1 0 1 0 1 \ 10 20 30
10 0 20 0 30
```

## Outer Product (`∘.f`) & Inner Product (`f.g`)
- `X ∘.f Y` applies `f` to all pairs `(x, y)` (shape `(⍴X), ⍴Y`).
- `X f.g Y` generalizes matrix multiplication (e.g. `A +.× B`):
```
      (1 + ⍳3) ∘.× (1 + ⍳3)
1 2 3
2 4 6
3 6 9
```

Next: [Functions & Del Editor](functions.md)
