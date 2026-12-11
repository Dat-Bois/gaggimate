# Barista Lights

An ESP32-C3 accessory that follows the machine by passively listening to a BLE advertisement ("state beacon") from the
display. It never connects to the display or the controller and cannot influence the machine. Do not use the beacon for
anything safety related: advertisements are unauthenticated.

```
display (ESP32-S3)  --BLE advertisement, ~100 ms-->  barista lights (ESP32-C3)  -->  WS2812B LEDs
  BeaconPlugin                                         src/barrista_lights/main.cpp
```

## Broadcast format

Defined once in `lib/StateBeacon/src/StateBeacon.h` (shared by the display and the C3, covered by
`test/test_state_beacon`). It is a non-connectable advertisement carrying one manufacturer-specific data field of 18
bytes. Multi-byte fields are little endian; the company id comes first, as the BLE spec lays it out.

| Offset | Size | Field        | Notes                                                              |
|--------|------|--------------|--------------------------------------------------------------------|
| 0      | 2    | company id   | `0xFFFF` (reserved for testing / unregistered use)                 |
| 2      | 2    | magic        | `"GM"`                                                             |
| 4      | 1    | version      | `1`; receivers reject other versions                               |
| 5      | 1    | seq          | bumped by the sender whenever the content changes                  |
| 6      | 1    | mode         | display mode: 0 standby, 1 brew, 2 steam, 3 water, 4 grind         |
| 7      | 1    | flags        | bit 0 = brewing, bit 1 = preview                                                  |
| 8      | 5    | tank light   | `r, g, b, brightness, effect`                                      |
| 13     | 5    | barista lights | `r, g, b, brightness, effect`                                    |

- `effect` 0 is solid. Receivers treat unknown effect ids as solid, so effects can be added without a version bump.
- A receiver accepts longer payloads with the same version, so fields can be appended later.
- With the 3 byte flags field and the 2 byte manufacturer-data header the advertisement is 23 of 31 bytes.

Sender (display): `src/display/plugins/BeaconPlugin.{h,cpp}`. It polls every 100 ms, advertises at about a 100 ms
interval and only rewrites the advertisement when the content changes. It is off by default; enable it in the web UI
under Settings > Plugins > Barista Lights, where the color and brightness of the tank light and the group head lights are
set. Settings keys: `bc_en`, `bc_tc`, `bc_tb`, `bc_bc`, `bc_bb` (`src/display/core/Settings.h`).

## Files on the C3 that read the beacon

| File                                | Role                                                                 |
|-------------------------------------|----------------------------------------------------------------------|
| `src/barrista_lights/main.cpp`      | Passive BLE scan, decodes each packet, drives the LEDs               |
| `lib/StateBeacon/src/StateBeacon.h` | `decode()` and the packet layout, shared with the display            |
| `platformio.ini` (`[env:barrista-lights]`) | Board, libraries, LED pins and count (build flags)            |

Behavior in `main.cpp`:

- Before the first beacon is heard, both outputs show the default warm orange (`StateBeacon.h` `defaultLight()`, `#FF5000`
  at full brightness).
- In steam mode the group head lights are white at their configured brightness. The tank light always uses its own
  configured color and brightness.
- During an active brew the group head lights breathe together between the set brightness and 50% of it, once every 3.5 s
  (`BREATHE_PERIOD_MS`, `BREATHE_FLOOR`); the tank light stays solid.
- Build flag `BOOT_BREATHE=1` (off by default) runs the breathing before the first beacon, to preview it without a display.
- Once a beacon has been heard, it decides: while the machine is awake the lights show the configured color and
  brightness. In standby both outputs keep their configured color at a fixed 20% of full output
  (`STANDBY_BRIGHTNESS`), regardless of the brightness setting.
- If no packet arrives for 1 s (`BEACON_TIMEOUT_MS`) after one was heard, the lights turn off.
- **Live preview:** while colors or brightness are edited in the web UI (before Save), the beacon carries the unsaved values
  with flags bit 1 set. The lights show them as picked, even in standby or steam, following within 0.12 s. Leaving the page,
  or 3 s without a heartbeat from it, returns to the saved settings with the normal blend.
- Every change of state or setting (mode, brewing, color, brightness, beacon lost) blends over 0.8 s (`FADE_MS`).
- Brightness is applied per light in code; FastLED's global brightness stays at 255.

## LED wiring and build flags

Set in `platformio.ini` under `[env:barrista-lights]`:

| Flag                   | Current | Meaning                                                  |
|------------------------|---------|----------------------------------------------------------|
| `TANK_LED_PIN`         | 7       | data pin, 1 pixel (tank light)                           |
| `BARISTA_LED_PIN`      | 6       | data pin, group head lights (all the same color)         |
| `BARISTA_LED_COUNT`    | 4       | number of pixels on the barista pin                      |
| `LED_COLOR_ORDER`      | `GRB`   | optional, defaults to GRB (WS2812B)                      |
| `BARISTA_ACTIVE_PIXELS`| unset   | optional, e.g. `55,59`: with a long test strip, light only these indices |

LEDs are driven as `WS2812B` with FastLED, pinned to **3.9.20**: FastLED 3.10.x does not link on this repo's pinned
platform (`espressif32@6.12.0`, Arduino core 2.x, ESP-IDF 4.4). WS2812B wants 5 V power and ideally a 5 V data line; if the
LEDs flicker from the C3's 3.3 V data pin, add a level shifter and a series resistor on each data line.

## Flashing the C3

The `barrista-lights` env is not in `default_envs`, so CI and releases leave it alone.

The commands below use `pio`. If your shell says `command not found: pio`, PlatformIO's own copy is at
`~/.platformio/penv/bin/pio`: either call it by that path, or add it to your PATH once with
`export PATH="$HOME/.platformio/penv/bin:$PATH"` (put it in `~/.zshrc` to keep it).

1. Plug the C3 into the computer with a data-capable USB cable. It appears as `/dev/cu.usbmodem*` (it enumerates as an
   Espressif USB JTAG/serial device, VID:PID `303A:1001`). If it does not appear, hold BOOT while plugging it in.
2. Find the port. If the display is also connected, tell them apart by the serial number:

   ```bash
   pio device list
   ```

3. Build and flash:

   ```bash
   pio run -e barrista-lights -t upload --upload-port /dev/cu.usbmodemXXXX
   ```

4. Watch the log (115200 baud). A line prints whenever the machine state changes:

   ```bash
   pio device monitor -e barrista-lights --port /dev/cu.usbmodemXXXX
   ```

   ```
   Barista lights listening for the GaggiMate state beacon
   seen=0 live=0 mode=0 brewing=0 tank=ff5000 barista=ff5000   <- no beacon heard yet: default color
   seen=1 live=1 mode=0 brewing=0 tank=331000 barista=331000   <- beacon heard, machine in standby: 20%
   ```

Build only, without flashing: `pio run -e barrista-lights`. Run the format tests with
`pio test -e native -f test_state_beacon`.
