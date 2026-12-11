# `lakat` CLI & Linux FUSE Tether

Clone the repository from `https://github.com/strickyak/lakatos-os` and build `./build/lakat` (`make lakat`) to compile, emulate, push, and mount the CYD:

- `lakat compile -title "my" -o my.lapp my.lgolf`: Compiles LGolf source to a signed `.lapp`.
- `lakat push SRC... /sd/dest/`: Pushes files or entire directory trees (like `cyddoc/ /sd/doc/`) over USB `@FUSE`, automatically pausing background tasks on the CYD for fast transfers.
- `lakat run -vfs ./dir --tap x,y app.lapp`: Runs any `.lapp` headlessly at `320×240` on your PC.
- `lakat imagine ./src ./dst`: Resizes photos into CYD-ready `320×240` JPEGs.

## Live Linux FUSE Mount (`/tmp/lakatos`)
Running `./build/lakat tether` connects to `/dev/ttyUSB0`, streams serial logs, accepts interactive device commands (`info`, `df`, `ls /sd/apps`, `run /sd/apps/doc.lapp`, `dev on`, `bye`), and mounts the CYD live at:
```
/tmp/lakatos/flash
/tmp/lakatos/sd
/tmp/lakatos/net
```
While tethered, standard Linux tools (`ls`, `cp`, `vim`, `lakat push`) can read and write the CYD filesystem directly!
