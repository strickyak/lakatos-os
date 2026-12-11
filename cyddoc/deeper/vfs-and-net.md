# Unified VFS & `/net` Superhighway

Every Lakatos app accesses files through one unified Virtual File System with three mount points:

- `/sd` - Hardware VSPI MicroSD card (`FAT32`, up to 32 GB).
- `/flash` - On-board `1.7 MB` LittleFS partition (survives power cycles without an SD card).
- `/net` - Remote filesystem over either Wi-Fi HTTP **Superhighway** or USB `/net to PC`.

## App & Resource Search Order
Lakatos searches `/sd`, then `/net`, then `/flash` for:
- Home apps (`/*/apps/*.lapp` and `native.bin`),
- Ambient visuals (`/*/subapps/*.sapp`),
- Shell commands (`/*/bin/*.sapp`),
- Documentation (`/*/doc/`), and TerseTalk's `prelude.tt`.

## `/net to PC` Offline USB Mode
When **Developer Mode** is enabled in **CONFIG**, you can toggle **`/net to PC`**. Instead of using Wi-Fi HTTP, all `/net` operations route over the 921600-baud USB cable to your PC running:
```
./build/lakat tether -pc=./my_net_dir
```
