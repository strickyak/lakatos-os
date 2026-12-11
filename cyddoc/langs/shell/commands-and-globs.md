# Shell Commands, Globs & Redirection

## External `/bin` Commands
The shell searches `/sd/bin`, `/net/bin`, and `/flash/bin` for `<cmd>.sapp` subapps and passes expanded arguments via the 4 KB Common Buffer:

- `ls [-l] [path...]`: Lists directory contents (`-l` shows file sizes and `<DIR>` tags).
- `cat file...`: Prints one or more text files to output.
- `cp src... dst`: Copies files (even across VFS mounts, such as `/net/doc/README.md` to `/sd/`!).
- `mv src... dst`: Moves or renames files.
- `rm file...`: Deletes one or more files.
- `mkdir [-p] dir...`: Creates directories (`-p` creates parents).
- `rmdir dir...`: Removes empty directories.
- `echo args...`: Prints arguments separated by spaces.

## Filename Globbing (`*`, `?`, `[...]`)
Before invoking a subcommand, `shell` expands unquoted wildcard patterns across directory segments:
- `*`: Matches zero or more characters (`ls /sd/apps/*.lapp`).
- `?`: Matches any single character (`ls /sd/apl/ws?.apl`).
- `[abc]` / `[a-z]` / `[!0-9]`: Character classes.
- Wrap arguments in `"double"` or `'single'` quotes to suppress globbing. If an expansion exceeds the argument buffer, `shell` reports `glob: arg list too long` instead of truncating silently.

## Output Redirection (`>` and `>>`)
Redirect command output to any VFS file:
```
echo hello world > /sd/greeting.txt
ls -l /sd/apps/*.lapp >> /sd/inventory.txt
cat /sd/greeting.txt
```
