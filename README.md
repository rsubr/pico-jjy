# pico-jjy

JJY 60 kHz time-signal transmitter for the Raspberry Pi Pico 2 W. It gets the time over Wi-Fi (NTP) and sends the JJY
time code (JST, plus an optional offset) so that a radio-controlled watch or clock can sync to it.

## Wiring

    GP0 (pin 1) -- 220 ohm -- 60 kHz ferrite antenna -- GP1 (pin 2)

GP0 and GP1 drive the antenna differentially. Other pins can be set with `antenna_gpio1` / `antenna_gpio2` in
`JJY.INI`. These are GP numbers, not physical pin numbers (GP0 = pin 1, GP1 = pin 2, GP15 = pin 20). Any two
different pins of GP0-GP22 and GP26-GP28 work, adjacent or not; GP23-25 and GP29 are used by the board itself. A bad
or identical pair falls back to GP0/GP1 with a serial message. Put the antenna next to the watch, parallel to its ferrite rod.

## Build

Needs `arm-none-eabi-gcc`, CMake, Python 3 and the pico-sdk (`PICO_SDK_PATH`, default `~/pico/pico-sdk`).

    cmake -S . -B build
    cmake --build build -j"$(nproc)"

The firmware holds no credentials; they live in `JJY.INI` on the Pico.

## Flash

    scripts/flash.sh        # build/pico_jjy.uf2, or pass another .uf2

Needs `picotool`. If the board does not respond, hold BOOTSEL while plugging in USB and run the script again.

The firmware logs to USB serial (115200). Transmission starts after the first NTP sync.

## LED

The onboard LED is single-colour green, so states are told apart by pattern:

| Pattern | Meaning |
|---|---|
| fast blink (`connect_blink` per second, default 10) | connecting to Wi-Fi or waiting for NTP |
| triple flash, pause | Wi-Fi or NTP attempt failed (retries follow), or `JJY.INI` unusable |
| two 50 ms flashes every 5 s | transmitting (`led_mode=heartbeat`, the default) |
| one flash per second, 0.8 / 0.5 / 0.2 s long | transmitting with `led_mode=sync`: on during the full-power part of each JJY second |
| off | transmitting with `led_mode=off`, asleep, or unpowered |
| one short flash every `sleep_blink` s | asleep with `sleep_blink` set (default `0` = stays off) |

## Power saving (`sleep=on`)

`sleep=off` (the default) transmits all the time. With `sleep=on`:

1. After power-up (or a reset) it connects, syncs and transmits for `tx_minutes` (15).
2. It then powers down: cores, SRAM, radio and USB off (RP2350 powman).
3. It wakes `wake_before` (5) minutes ahead of each hour in `sync_hours` (`0,1,2,3,4`), resyncs NTP and transmits for
   `tx_minutes`. With the defaults: 23:55, 00:55, 01:55, 02:55 and 03:55, each until 10 minutes past.

The hours are in the **transmitted** time (JST + `offset`), which is what the watch shows.

While asleep the LED stays off by default. With `sleep_blink` set it flashes once every that many seconds. The
LED is on the radio chip, so each flash is a short wake: the Pico boots, starts the radio chip without joining
Wi-Fi, flashes for 50 ms and powers down again, without starting the USB drive or serial port. That costs some
battery; the next wake that does start serial logs how many flashes there were and how long each kept the Pico
awake. If a flash wake hangs, the watchdog restarts into a normal awake period.

**While asleep there is no USB drive and no serial port, and `picotool` cannot reach the board. Unplug it and plug it
in again**: you get a `tx_minutes` awake window to edit `JJY.INI` (e.g. set `sleep=off`) or to flash. Holding BOOTSEL
while plugging in always works.

The sleep timer runs from the low-power oscillator, which is inaccurate. A long gap is therefore slept in stages of at
most 7/8 of the time left: after each the Pico wakes, resyncs, measures the drift and corrects the next stage. It never
transmits without an NTP sync since the last wake. If there is no sync 10 minutes after a wake and there is time to
spare, it sleeps again on its own estimate and retries later. If powering down itself ever hangs, a
watchdog restarts the Pico into a normal awake period and the log says so.

## Settings (`JJY.INI`)

The Pico shows up as a small USB drive (`JJY CONFIG`) holding `JJY.INI`; see `jjy.ini.example`. To change a setting,
**edit `JJY.INI`, save it, then eject the drive**. The Pico saves it and reboots if a setting changed (without an
eject it does so after 10 s of no writes). After an eject with no change, replug to see the drive again.

| Key | Default | Meaning |
|---|---|---|
| `ssid`, `password` | empty | Wi-Fi network (2.4 GHz); empty password = open network |
| `ssid2`, `password2` | empty | fallback network; may stay empty |
| `antenna_gpio1`, `antenna_gpio2` | `0`, `1` | antenna pins as GP numbers (physical pins 1, 2), see Wiring |
| `offset` | `+00:00` | transmitted time minus JST, `+HH:MM` / `-HH:MM` |
| `sleep` | `off` | power saving, see above |
| `sync_hours` | `0,1,2,3,4` | hours (0-23) of the transmitted time when the watch syncs |
| `wake_before` | `5` | minutes to wake ahead of each of those hours (0-59) |
| `tx_minutes` | `15` | length of each transmission with `sleep=on` (1-180) |
| `connect_blink` | `10` | LED flashes per second while connecting (1-10; other numbers are clamped) |
| `led_mode` | `heartbeat` | LED while transmitting: `heartbeat`, `sync` or `off` (see LED) |
| `sleep_blink` | `0` | seconds between LED flashes while asleep (5-3600), `0` = none |

`offset` is added to Japan time: `-03:30` makes a watch
set to Tokyo show India time (the frames carry that time's date, day of year and weekday too). Errors are
reported on the serial log by line number; the SSID and password are never logged. The file must be plain text
(UTF-8), at most 4 KB.

The older `led_sync` key is ignored; use `led_mode`.

`ssid2`/`password2` name a fallback network (for example a phone hotspot). The Pico tries `ssid`, then `ssid2`, and
alternates until one connects; after a lost connection it starts with `ssid` again. Both may stay empty, and a file
without these keys keeps working.

Reflashing the firmware keeps the drive (it is at flash offset `0x3D0000`). `picotool erase` removes it, and the
next boot writes an empty template.

To fill in the file the first time without typing on the drive, create `wifi-details.txt` in the project root (it is
git-ignored) with `SSID=<name>` and `PASS=<password>` lines, then run (needs a host C compiler and `picotool`):

    scripts/seed_config.py --offset=-03:30      # --force replaces an existing config

Anyone with the Pico in hand can read the password from the drive or the flash.

## Test

Host unit tests for the frame encoder, config parser, FAT code and sleep schedule (needs a host C compiler):

    tests/run.sh

Hardware test builds (never for normal use): `cmake -S . -B build-test -DJJY_TEST_SLEEP=ON` gives a sleep cycle of a few
minutes, `-DJJY_TEST_FALLBACK=ON` a bogus primary network.

## Troubleshooting

Watch placement: with the watch very close to the antenna rod it reported ERROR (probably receiver overload). Keep a
little distance, with the dial's 3-9 o'clock line parallel to the rod. Syncs have taken up to 16 minutes.

## Serial log tools

`scripts/capture.py SECONDS LOGFILE` records the serial log from `/dev/ttyACM0`, prefixing each line with host time;
`scripts/analyze.py LOGFILE` checks such a log's timing, frames and carrier.

## Legal

Radio emission is restricted in many countries. Keep power and range minimal and check your local rules.
