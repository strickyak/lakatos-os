# Logo Procedures, Loops & Math

## `REPEAT` & Conditionals
Inside `REPEAT`, `REPCOUNT` reports the 1-based iteration number:
```
CS
REPEAT 36 [
  PC (REPCOUNT % 14) + 2
  FD REPCOUNT * 3
  RT 91
]
```
Conditionals use `[ ... ]` command lists:
- `IF cond [ commands ]`
- `IFELSE cond [ trueCommands ] [ falseCommands ]`

## Defining Procedures (`TO ... END`)
Define recursive or parameterized procedures (up to 4 `:params` per procedure):
```
TO TREE :LEN
  IF :LEN < 5 [ STOP ]
  FD :LEN
  LT 30 TREE :LEN * 0.72
  RT 60 TREE :LEN * 0.72
  LT 30 BK :LEN
END

CS PU SETY -90 PD
TREE 55
```

## Variables (`MAKE` & `:VAR`) & Reporters
- Assign a variable with a quoted name: `MAKE "SIDE 40`
- Read a variable with a colon prefix: `FD :SIDE`
- Built-in reporters: `SIN`, `COS`, `SQRT`, `ABS`, `INT`, `RANDOM n`, `XCOR`, `YCOR`, `HEADING`, `REPCOUNT`.

Compare recursion in: [APL Functions](/langs/apl/functions.md)
