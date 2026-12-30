# pico-jjy

JJY 60 kHz time-signal transmitter for the Raspberry Pi Pico 2 W. It gets the time over Wi-Fi (NTP) and sends the JJY
time code (JST, plus an optional offset) so that a radio-controlled watch or clock can sync to it.

**Keep the range short.** Radio emission is restricted in many countries. This is meant to reach a watch lying next to
the antenna, nothing further: do not add amplifiers or large antennas, and check your local rules.

You need a Pico 2 W, a 60 kHz ferrite antenna, a 220 ohm resistor, a USB cable and a 2.4 GHz Wi-Fi network.

## 1. Download

Get the latest `pico-jjy-<version>.zip` from <https://github.com/rsubr/pico-jjy/releases> and unpack it:

| File | What it is |
|---|---|
| `pico-jjy-<version>.uf2` | the firmware |
| `JJY.INI` | a settings file with the default values and no Wi-Fi network |
| `README.md` | this file |

## 2. Flash

1. Hold the **BOOTSEL** button while plugging the Pico into USB, then release it. A drive named `RP2350` appears.
2. Drag the `.uf2` file onto that drive. The Pico reboots by itself.
3. A small drive named `JJY CONFIG` appears.

Flashing a newer version the same way **keeps your settings**: the settings drive sits in a part of the flash that the
firmware file does not write. It also means a new default does not change a setting already in your `JJY.INI`.
Erasing the whole flash (`picotool erase`, or a "nuke" UF2) removes the settings, and the next boot writes a new
default file.

## 3. Configure

The `JJY CONFIG` drive holds `JJY.INI`, which the Pico creates with default values on first boot.

1. Open `JJY.INI` on the drive in a text editor.
2. Fill in `ssid` and `password`, and change anything else you need.
3. Save, then **eject the drive**. The Pico stores the file and reboots if a setting changed.

You can also edit the `JJY.INI` from the zip and copy it onto the drive, replacing the one there, then eject. The name
must stay `JJY.INI`. Fill in the Wi-Fi values **before** copying: the file as shipped has none, and it would replace the
ones already on the Pico.

Until a network is set, the LED shows a repeating triple flash. That is normal on first boot.

### Example: India

A watch with its home city set to Tokyo shows whatever time it receives, as if it were Japan time. To make it show
India time (3 hours 30 minutes behind Japan), transmit that instead:

    ssid=MyNetwork
    password=my-wifi-password
    offset=-03:30

`offset` is the time you want on the watch minus Japan time (UTC+9). The date, day of year and weekday follow it.

### All settings

| Key | Default | Meaning |
|---|---|---|
| `ssid`, `password` | empty | Wi-Fi network (2.4 GHz, WPA2 or open); empty password = open network |
| `ssid2`, `password2` | empty | fallback network, for example a phone hotspot; may stay empty |
| `offset` | `+00:00` | transmitted time minus JST, `+HH:MM` / `-HH:MM` |
| `sleep` | `off` | `off`: transmit all the time. `on`: power saving, see [Sleep](#sleep-sleepon) |
| `sync_hours` | `0,1,2,3,4` | with `sleep=on`: hours (0-23) of the transmitted time when the watch syncs |
| `wake_before` | `5` | with `sleep=on`: minutes to wake ahead of each of those hours (0-59) |
| `tx_minutes` | `25` | with `sleep=on`: length of each transmission in minutes (1-180) |
| `connect_blink` | `10` | LED flashes per second while connecting (1-10; other numbers are clamped) |
| `led_mode` | `heartbeat` | LED while transmitting: `heartbeat`, `sync` or `off` |
| `sleep_blink` | `0` | seconds between LED flashes while asleep (5-3600), `0` = none |
| `antenna_gpio1`, `antenna_gpio2` | `0`, `1` | antenna pins as GP numbers, see [Wiring](#4-wiring) |

- Lines starting with `;` or `#` are comments.
- `ssid` and `password` lines are read to the end of the line, so do not put a comment after the value. Put quotes
  around a value that starts or ends with a space.
- The file must be plain text (UTF-8), at most 4 KB. A password is 8 to 64 characters.
- The Pico tries `ssid`, then `ssid2`, and alternates until one connects. After a lost connection it starts with `ssid`.
- A mistake in `JJY.INI` is reported on the USB serial port by line number. The network name and password are never
  logged. If the file cannot be used, the Pico keeps the settings it booted with.
- To get the default file back, delete `JJY.INI`, eject, and unplug and replug the Pico.
- After an eject with no change, replug to see the drive again.
- The older `led_sync` key is ignored; use `led_mode`.

Anyone with the Pico in hand can read the Wi-Fi password from the drive or the flash.

## 4. Wiring

    GP0 (pin 1) -- 220 ohm -- 60 kHz ferrite antenna -- GP1 (pin 2)

GP0 and GP1 drive the antenna differentially. Other pins can be set with `antenna_gpio1` / `antenna_gpio2`. These are
GP numbers, not physical pin numbers (GP0 = pin 1, GP1 = pin 2, GP15 = pin 20). Any two different pins of GP0-GP22 and
GP26-GP28 work, adjacent or not; GP23-25 and GP29 are used by the board itself. A bad or identical pair falls back to
GP0/GP1.

## LED patterns

The onboard LED is single-colour green, so states are told apart by pattern:

| Pattern | Meaning |
|---|---|
| fast blink (`connect_blink` per second, default 10) | connecting to Wi-Fi or waiting for NTP |
| triple flash, pause | Wi-Fi or NTP attempt failed (retries follow), or `JJY.INI` unusable |
| two short flashes every 5 s | transmitting (`led_mode=heartbeat`, the default) |
| one flash per second, 0.8 / 0.5 / 0.2 s long | transmitting with `led_mode=sync`: follows the JJY signal |
| off | transmitting with `led_mode=off`, asleep, or unpowered |
| one short flash every `sleep_blink` s | asleep with `sleep_blink` set |

Transmission starts after the first successful time sync.

## Syncing a watch

- Set the watch's home city to **Tokyo**, so that it listens for the Japanese signal.
- Put the watch next to the antenna with the dial's 3 o'clock - 9 o'clock line parallel to the ferrite rod.
- Do not press it against the rod. With the watch very close it reported an error (probably receiver overload); leave a
  little distance.
- Keep both still until the watch finishes. A sync has taken up to 16 minutes.
- Start a manual receive on the watch (see its manual), or leave it there overnight for its automatic sync.
- If it fails, try other distances and angles, and move away from chargers, monitors and other electronics.

## Sleep (`sleep=on`)

`sleep=off` (the default) transmits all the time. With `sleep=on`:

1. After power-up (or a reset) the Pico connects, syncs and transmits for `tx_minutes` (25).
2. It then powers down: cores, SRAM, radio and USB off.
3. It wakes `wake_before` (5) minutes ahead of each hour in `sync_hours` (`0,1,2,3,4`), resyncs and transmits for
   `tx_minutes`. With the defaults: 23:55, 00:55, 01:55, 02:55 and 03:55, each until 20 minutes past the hour.

The hours are in the **transmitted** time (JST + `offset`), which is what the watch shows.

**While asleep there is no USB drive and no serial port, and `picotool` cannot reach the board. Unplug it and plug it
in again**: you get a `tx_minutes` awake window to edit `JJY.INI` (for example to set `sleep=off`) or to flash. Holding
BOOTSEL while plugging in always works.

While asleep the LED stays off unless `sleep_blink` is set. Each flash is a short wake of the Pico and its radio chip,
so it costs some battery.

The sleep timer is inaccurate. A long gap is therefore slept in stages: after each the Pico wakes, resyncs, measures
the drift and corrects the next stage. It never transmits without a time sync since the last wake. If there is no sync
10 minutes after a wake and there is time to spare, it sleeps again on its own estimate and retries later. If powering
down itself hangs, a watchdog restarts the Pico into a normal awake period.

## Credits

Projects looked at while writing this one (both MicroPython, both MIT licensed):

- [geerlingguy/Pico-WWVB](https://github.com/geerlingguy/Pico-WWVB)
- [carter-oswald-dev/Pi-pico-time-signal-generator-](https://github.com/carter-oswald-dev/Pi-pico-time-signal-generator-)

The time code follows NICT's [JJY description](https://jjy.nict.go.jp/jjy/trans/index-e.html). Built on the
[Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk); `src/usb_descriptors.c` is based on the SDK's and
keeps its licence notice.

## Build from source

Needs `arm-none-eabi-gcc` with newlib, CMake, Python 3 and pico-sdk 2.3.1 with its `lib/tinyusb`, `lib/cyw43-driver`
and `lib/lwip` submodules (`PICO_SDK_PATH`, default `~/pico/pico-sdk`).

    git clone --depth 1 --branch 2.3.1 https://github.com/raspberrypi/pico-sdk ~/pico/pico-sdk
    git -C ~/pico/pico-sdk submodule update --init --depth 1 lib/tinyusb lib/cyw43-driver lib/lwip
    cmake -S . -B build
    cmake --build build -j"$(nproc)"

The firmware holds no credentials; they live in `JJY.INI` on the Pico.

### Flash from the command line

    scripts/flash.sh        # build/pico_jjy.uf2, or pass another .uf2

Needs `picotool`. If the board does not respond, hold BOOTSEL while plugging in USB and run the script again. The
firmware logs to USB serial (115200).

### Fill in the settings without typing on the drive

Create `wifi-details.txt` in the project root (it is git-ignored) with `SSID=<name>` and `PASS=<password>` lines, then
run (needs a host C compiler and `picotool`):

    scripts/seed_config.py --offset=-03:30      # --force replaces an existing config

### Tests

Host unit tests for the frame encoder, config parser, FAT code and sleep schedule (needs a host C compiler):

    tests/run.sh

Hardware test builds (never for normal use): `cmake -S . -B build-test -DJJY_TEST_SLEEP=ON` gives a sleep cycle of a few
minutes, `-DJJY_TEST_FALLBACK=ON` a bogus primary network.

### Serial log tools

`scripts/capture.py SECONDS LOGFILE` records the serial log from `/dev/ttyACM0`, prefixing each line with host time;
`scripts/analyze.py LOGFILE` checks such a log's timing, frames and carrier.

### Releases

Pushing a tag named `v*` makes GitHub Actions run the tests, build the firmware and publish the release zip. The
`JJY.INI` in the zip is generated from `jjy.ini.example`.

Design notes are in `NOTES.md`.
