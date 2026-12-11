# Arrays, Shape & Indexing

All values in Lakatos APL are **32-bit signed integers** organized as scalars (rank `0`), vectors (rank `1`), matrices (rank `2`), or 3D/4D arrays (up to rank `4`). Index origin is **`0`** (`⎕IO = 0`).

## Vectors, `⍳` (Iota), and `⍴` (Rho)
Space-separated numbers form a vector literal. Monadic `⍳N` generates `0 .. N-1`:
```
      ⍳6
0 1 2 3 4 5
      ⍴ 10 20 30
3
```
Dyadic `S ⍴ A` reshapes `A` to shape `S` (cycling elements of `A` if needed):
```
      M ← 2 3 ⍴ ⍳6
      M
0 1 2
3 4 5
      ⍴M
2 3
      2 2 ⍴ 1 0
1 0
1 0
```
Dyadic `V ⍳ X` (**index-of**) finds the 0-based first position of each item of `X` in vector `V` (returning `⍴V` when not found):
```
      10 20 30 ⍳ 30 99 10
2 3 0
```

## Ravel & Catenate (`,`)
- Monadic `,A` flattens any array into a 1D vector in row-major order.
- Dyadic `A , B` joins scalars/vectors (or appends along the last axis, or `A ,[K] B` along axis `K`).

## Subscript Indexing & Indexed Assignment (`[...]`)
Index each axis with scalars or vectors separated by `;` (omit an index to select the full axis):
```
      V ← 10 20 30 40
      V[3 0]
40 10
      M[1;]
3 4 5
      M[;2 0]
2 0
5 3
      V[1 2] ← 99
      V
10 99 99 40
```

## Transpose (`⍉`) & Reverse / Rotate (`⌽`, `⊖`)
- Monadic `⍉M` reverses all axes (matrix transpose: rows become columns).
- Dyadic `P ⍉ A` permutes axes according to 0-origin axis vector `P` (diagonal slice when axes repeat, e.g. `0 0 ⍉ M`).
- Monadic `⌽A` reverses horizontally (last axis); monadic `⊖A` reverses vertically (first axis).
- Dyadic `K ⌽ A` and `K ⊖ A` cyclically rotate elements left/up by `K` (`K < 0` rotates right/down):
```
      2 ⌽ ⍳5
2 3 4 0 1
      ⍉ 2 3 ⍴ ⍳6
0 3
1 4
2 5
```

Next: [Operators, Reduce & Scan](operators.md)
