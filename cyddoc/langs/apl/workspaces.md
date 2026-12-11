# Workspaces & System Commands

System commands begin with `)` (`)` is on `[ABC]` Row 3, second from right). Any unique prefix — including 1-letter abbreviations — is accepted!

- `)DIR` (or `)D`, `)LIB`): Lists saved workspaces in `/sd/apl/` (or `/flash/apl/` if no SD card).
- `)SAVE NAME` (or `)S NAME`): Saves all global variables and `∇` functions to `NAME.apl` (uses active `WSID` if `NAME` is omitted).
- `)LOAD NAME` (or `)L NAME`): Replaces the active workspace with `NAME.apl`.
- `)VARS` (or `)V`): Lists all defined global variables.
- `)FNS` (or `)F`): Lists all defined `∇` user functions.
- `)ERASE A B` (or `)E A B`): Deletes named variables or functions from memory.
- `)CLEAR` (or `)C`): Resets to an empty `CLEAR WS`.
- `)WSID [NAME]` (or `)W`): Shows or renames the current workspace ID.

If you type an unknown or ambiguous command, APL prints `INCORRECT COMMAND` followed by the full command list.

Manage raw `.apl` files with: [UNIX Shell](/langs/shell/)
