# Workspace, Browser & Images

## Views & Built-In Demos
SmallerTalk-80 provides three classic Smalltalk-80 views on the CYD:
- **Workspace**: Multi-line code buffer with built-in demo scripts (`1: Primes & Factorial`, `2: Closures & Non-Local ^`, `3: Subclass & Compile`, `4: Turtle Pen Star`, `5: VFS /flash File I/O`, `6: Open ClassBrowser`).
- **Transcript**: Output stream for `Transcript show: 'text'; print: val; cr.`.
- **ClassBrowser**: Browse classes and methods (`ClassBrowser openOn: Array`), edit source lines on the stylus keyboard, and compile methods directly into the live image.

## Evaluating Code
- **Do It / Print It**: Compiles and runs the Workspace code, displaying the returned object printString.
- **Line Editing**: Tap any line in the Workspace or Browser method pane to edit it via the quick-token + stylus keyboard modal.

## Image Snapshots
Save and reload your entire live object memory (including newly defined classes, compiled methods, and globals) to `/sd/` or `/flash/` as an `ST80` snapshot image.

Next: [Smalltalk-80 Language & Pen](language-and-pen.md)
