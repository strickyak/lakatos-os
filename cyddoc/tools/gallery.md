# Photo Gallery (`gallery`)

Full-screen `320×240` JPEG and PNG slideshow viewer across `/sd`, `/net`, and `/flash`.

- **Core 0 Background Prefetch**: While displaying the current photo on Core 1, Core 0 prefetches the next image over MicroSD or Wi-Fi `/net` so transitions feel snappy.
- **Controls**: Tap to advance or pause, or let **Ambient / Demo Mode** cycle random photos automatically.
- **Preparing Photos on PC**: Run `./build/lakat imagine ./my_photos /tmp/cyd_photos` to batch-resize images to `320×240` baseline JPEGs, then push them to `/sd/` or `/net/`.

See also: [Ambient Subapps](ambient.md)  [Paint](paint.md)
