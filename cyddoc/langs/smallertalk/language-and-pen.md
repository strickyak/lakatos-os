# Smalltalk-80 Language & Pen

SmallerTalk-80 follows standard Blue Book Smalltalk-80 syntax:

- **Temporaries & Assignment**: `| total i |` declares locals; `:=` assigns (`total := 0.`).
- **Precedence**: Unary messages bind tightest (`7 factorial`), then binary messages left-to-right (`2 + 3 * 4` is `20`), then keyword messages (`arr at: 1 put: 99`).
- **Cascades (`;`)**: Send multiple messages to the same receiver:
```
Transcript show: '7! = '; print: 7 factorial; cr.
```
- **Blocks & Non-Local Return (`^`)**:
```
| primes |
primes := #(2 3 4 5 6 7 8 9 10 11) select: [ :n | n isPrime ].
1 to: 5 do: [ :i | Transcript print: i; cr ].
```
`^ expr` inside a block performs a true Smalltalk-80 **non-local return** from the enclosing method!

## Subclassing, `Pen` & `File`
- **Live Class Creation**:
```
Object subclass: #Counter instanceVariableNames: 'val'.
Counter compile: 'init val := 0'.
Counter compile: 'add: d val := val + d. ^ val'.
```
- **Turtle `Pen`**:
```
| p |
p := Pen new.
p place: 210 y: 125; color: 65504.
1 to: 15 do: [ :i | p go: (i * 3); turn: 144 ].
```
- **VFS `File` I/O**: `File write: '/flash/demo.st' contents: '10 factorial'` and `File read: '/flash/demo.st'`.

Compare with: [TerseTalk Syntax](/langs/tersetalk/syntax.md)  [Logo Turtle](/langs/logo/turtle.md)
