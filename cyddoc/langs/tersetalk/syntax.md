# TerseTalk Syntax, `$` & `!`

TerseTalk keeps Smalltalk's everything-is-an-object message model while fixing verbose punctuation for small-screen typing.

## Core Differences from Smalltalk-80
- **Assignment uses `=`** (not `:=`), and statements separate with `.`:
```
x = 10.
y = x * 2 + 5.
```
- **Implicit Receiver & Parameters**: Inside any method, the receiver is `me` (not `self`), and arguments are automatically named `a`, `b`, `c`, `d` in keyword order (no header parameter names needed!):
```
meth Num clamp:to:
 (me max: a) min: b
```
- **Local Variables**: Assigning to a new name (`tmp = a + 1`) automatically creates a local variable (unless the name is one of the class's `vars`).
- **Comments**: Double-quoted `"comment text"` inside expressions, or `#` at column 0 in `.tt` world files.

## Standard Math Precedence & `@` Tuples
Unlike Smalltalk-80's strict left-to-right binary ops, TerseTalk uses familiar precedence:
1. **Unary messages** (highest, left-to-right): `x abs sqrt`, `list len`
2. **Multiplicative / Bitwise**: `*`, `/`, `%`, `&`, `<<`, `>>`
3. **Additive / Bitwise**: `+`, `-`, `|`, `^`
4. **List / Point Builder `@`**: `10 @ 20` builds `[10, 20]`; `1 @ 2 @ 3` builds `[1, 2, 3]`!
5. **Comparisons**: `==`, `!=`, `<`, `<=`, `>`, `>=`
6. **Keyword messages** (lowest): `list cut: 1 to: 4`

## Pipe / Chain (`$`) vs. Cascade (`!`)
Two operators eliminate deeply nested parentheses:
- **`$` (Chain / Pipe)** sends the next message to the **result** of the left expression:
```
"Equivalent to: ((p clear: 001) world: -6 @ -4 to: 6 @ 4) axes"
p clear: 001 $ world: -6 @ -4 to: 6 @ 4 $ axes
```
- **`!` (Cascade)** sends the next message to the **same receiver** as the previous message (like `;` in Smalltalk-80):
```
z = List new ! ap: 10 ! ap: 20 ! ap: 30.
```

## String Interpolation (`'...[expr]...'`)
Single-quoted strings evaluate embedded `[expr]` expressions automatically (`[[` and `]]` escape literal brackets):
```
msg = 'Point is ([x], [y fmt: 2])'
```

Next: [Control & Block Macros](control-and-macros.md)
