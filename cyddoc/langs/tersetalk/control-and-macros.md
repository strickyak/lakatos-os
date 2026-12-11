# Control & Block Macros

TerseTalk compiles uppercase macro forms (`NAME(...)`) directly into fast jump bytecode without heap-allocating closure blocks on every loop step.

## Conditionals (`IF`, `CASE`, `AND`, `OR`, `MAYBE`)
```
absX = IF(x < 0) THEN(x neg) ELSE(x).

IF(score >= 100) THEN(
 Win banner: 'High Score!'.
 me reset).
```
Multi-way `CASE(...) OF(key, expr; ...)`:
```
label = CASE(mode) OF(
 0, 'Idle';
 1, 'Running';
 2, 'Paused').
```
Short-circuit boolean logic & nil-coalescing (`0`, `nil`, `false` are falsy):
```
IF(AND(i >= 0; i < (xs len))) THEN(xs at: i).
IF(OR(done; tries > 5)) THEN(me stop).
name = MAYBE(docName) NULL('untitled').
```

## Loops & Comprehensions (`WHILE`, `FOR ... DO`, `FOR ... MAP`)
- `WHILE(cond) DO(body)`:
```
i = 1.
WHILE(i <= 5) DO(sum = sum + i. i = i + 1).
```
- `FOR(i: countOrList) DO(body)` (passing an integer `N` iterates `0 .. N-1`; passing a `List` iterates its elements):
```
FOR(i: 10) DO(Transcript show: '[i] ').
FOR(item: myList) DO(total = total + item).
```
- `FOR(x: list) MAP(expr)` builds and returns a new `List`:
```
squares = FOR(n: 1 to: 6) MAP(n * n).
```
- `FOR(k: v: myDict) DO(body)` iterates key-value pairs of a `Dict`.

## First-Class Functions / Closures (`FN`)
Create lexical closures with `FN(arg1: arg2: body)`:
```
addK = FN(k: FN(x: x + k)).
plus10 = addK value: 10.
plus10 value: 32   "-> 42"
```

Next: [Numbers, Lists, Dicts & Files](collections.md)
