# Config, Wi-Fi & Calibration

Open the Home screen's NE Menu Wedge and tap **CONFIG** to adjust persistent settings saved in NVS flash:

- **Wi-Fi**: Scan nearby 2.4 GHz networks and enter the password on the stylus keyboard.
- **Home Airport**: Set a 3-letter IATA airport code (such as `PDX`, `SFO`, `JFK`) used for local timezone clock offset and [NOAA Weather](/tools/weather.md).
- **Brightness**: Set backlight level (or auto-dimming with the on-board light sensor).
- **Touch Calibration**: Run the 3-crosshair resistive touchscreen calibration if taps drift from where your stylus touches.
- **Corner Size**: Adjust the NW `X` and NE Menu Wedge hit target (`12..24` px).
- **Superhighway URL & Password**: Configure the remote `/net` HTTP filesystem server.
- **Developer Mode**: Enables the touch-spot indicator, USB serial `[DEV]` telemetry, and the `/net to PC` USB tether mode.

## Kernel Auto-Upgrade
If a newly pushed app requires a newer Lakatos kernel, Lakatos offers to upgrade from `/sd/apps/lakatos.krn` or `/net/apps/lakatos.krn`. If offline, `[RUN ANYWAY]` lets you try running the app without persisting a bypass.

See also: [Lakat & USB Tether](/deeper/lakat-and-tether.md)
