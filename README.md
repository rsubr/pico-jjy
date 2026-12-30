# pico-jjy

JJY 60 kHz time-signal transmitter for the Raspberry Pi Pico 2 W. It gets the time over Wi-Fi (NTP) and sends the JJY
time code so that a radio-controlled watch or clock can sync to it.

## Wiring

    GP0 (pin 1) -- 220 ohm -- 60 kHz ferrite antenna -- GP1 (pin 2)

GP0 and GP1 drive the antenna differentially. Put the antenna next to the watch, parallel to its ferrite rod.

## Build

Needs `arm-none-eabi-gcc`, CMake, Python 3 and the pico-sdk (`PICO_SDK_PATH`, default `~/pico/pico-sdk`).

Create `wifi-details.txt` in the project root. It is git-ignored.

    WIFI=<network name>
    PASS=<password>

Then:

    cmake -S . -B build
    cmake --build build -j"$(nproc)"

The credentials are compiled into the firmware, so do not share `build/` or the `.uf2`.

## Flash

    scripts/flash.sh        # build/pico_jjy.uf2, or pass another .uf2

Needs `picotool`. If the board does not respond, hold BOOTSEL while plugging in USB and run the script again.

The firmware logs to USB serial (115200). Transmission starts after the first NTP sync.

## Test

Host unit tests for the frame encoder (needs a host C compiler):

    tests/run.sh

## Legal

Radio emission is restricted in many countries. Keep power and range minimal and check your local rules.
