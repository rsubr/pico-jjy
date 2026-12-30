# pico-jjy

JJY 60 kHz time-signal transmitter for the Raspberry Pi Pico 2 W. It gets the time over Wi-Fi (NTP) and sends the JJY
time code (JST, plus an optional offset) so that a radio-controlled watch or clock can sync to it.

## Wiring

    GP0 (pin 1) -- 220 ohm -- 60 kHz ferrite antenna -- GP1 (pin 2)

GP0 and GP1 drive the antenna differentially. Put the antenna next to the watch, parallel to its ferrite rod.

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
| fast blink (5 per second) | connecting to Wi-Fi or waiting for NTP |
| triple flash, pause | Wi-Fi or NTP attempt failed (retries follow), or `JJY.INI` unusable |
| one flash per second, 0.8 / 0.5 / 0.2 s long | transmitting: on during the full-power part of each JJY second |
| off | asleep (see power saving), or unpowered |

## Settings (`JJY.INI`)

The Pico shows up as a small USB drive (`JJY CONFIG`) holding `JJY.INI`; see `jjy.ini.example`. To change a setting,
edit the file, save it, and **eject the drive**. The Pico saves it and reboots if a setting changed (without an
eject it does so after 10 s of no writes). After an eject with no change, replug to see the drive again. Errors are
`offset` is added to Japan time: `-03:30` makes a watch
set to Tokyo show India time (the frames carry that time's date, day of year and weekday too). Errors are
reported on the serial log by line number; the SSID and password are never logged. The file must be plain text
(UTF-8), at most 4 KB.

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

Host unit tests for the frame encoder, config parser and FAT code (needs a host C compiler):

    tests/run.sh

## Legal

Radio emission is restricted in many countries. Keep power and range minimal and check your local rules.
