# Numbers, Lists, Dicts & Files

## `Num` (30-bit Ints & 32-bit Hardware Floats)
- Constants: `Num pi`, `Num tau`, `Num e`
- Unary math: `neg`, `abs`, `sq`, `sqrt`, `sin`, `cos`, `tan`, `exp`, `ln`, `int`, `floor`, `ceil`, `sgn`, `deg`, `rad`
- Ranges & formatting: `1 to: 5` (`[1,2,3,4,5]`), `5 range` (`[0,1,2,3,4]`), `x fmt: 2` (`'3.14'`), `clamp:to:`, `lerp:t:`

## `List` & Vector Arithmetic
Construct lists with `LIST(a; b; c)`, `List new`, or `@` (`10 @ 20`):
- Indexing (0-based): `xs at: 0`, `xs at: 0 put: 99`, `xs len`, `xs first`, `xs last`
- Mutation & slicing: `xs ap: v` (append), `xs ext: other`, `xs cut: 1 to: 4`, `xs copy`, `xs rev`, `xs clear`
- Search: `xs has: v`, `xs idx: v`, `xs count: v`
- Vector math (`prelude.tt` overloads `+ - * /` on `List`!):
```
a = 3 @ 4.
b = 1 @ 2.
a + b        "-> [4, 6]"
a * 10       "-> [30, 40]"
a dot: b     "-> 11"
a abs        "-> 5.0 (Euclidean norm)"
a unit       "-> [0.6, 0.8]"
```

## `Dict`, `Str`, `Json` & `File`
- **Dictionaries**:
```
d = DICT('cls', 'Point'; 'x', 10; 'y', 20).
d at: 'x'          "-> 10"
d at: 'z' put: 30.
```
- **Strings**: `s len`, `s trim`, `s low`, `s up`, `s words` (splits whitespace into `List`), `list join: ', '`, `s starts: '/sd/'`, `s ends: '.doc'`, `s cut: 0 to: 3`.
- **JSON & VFS Files** (`/sd`, `/flash`, `/net`):
```
txt = Json en: d.
File write: '/sd/test.json' value: txt.
d2 = Json de: (File read: '/sd/test.json').
```

Next: [Classes & Windowed Apps](classes-and-apps.md)
