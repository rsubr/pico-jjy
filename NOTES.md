# JJY notes

## Reference implementations (skimmed, not run)

geerlingguy/Pico-WWVB and carter-oswald-dev/Pi-pico-time-signal-generator- (both MicroPython). Differences here:

- WWVB sends reduced power first. **JJY sends full power first.**
- carter-oswald's `encode_jjy` is wrong: day-of-year starts at second 20 instead of 22.

## JJY time code (60 kHz, Haganeyama station)

Source: NICT https://jjy.nict.go.jp/jjy/trans/index-e.html, diagrams `timecode1-e.png` / `timecode2-e.png`.

- JST = UTC+9, no DST. 1 bit per second, 60 s frame.
- Each second **starts with the rise to 100% amplitude**, stays there for the pulse width, then drops to 10%.
  Widths (+-5 ms): marker M/P = 0.2 s, binary 1 = 0.5 s, binary 0 = 0.8 s. The 55% point is the second tick.
- The frame encodes **the minute that begins at its own M (second 0)**, i.e. the current minute. Do not add one.

### Normal frame (all minutes except 15 and 45)

| s | meaning | s | meaning | s | meaning |
|---|---|---|---|---|---|
|0|M|20|0|40|SU2 = 0|
|1|min 40|21|0|41|year 80|
|2|min 20|22|doy 200|42|year 40|
|3|min 10|23|doy 100|43|year 20|
|4|0|24|0|44|year 10|
|5|min 8|25|doy 80|45|year 8|
|6|min 4|26|doy 40|46|year 4|
|7|min 2|27|doy 20|47|year 2|
|8|min 1|28|doy 10|48|year 1|
|9|P1|29|P3|49|P5|
|10|0|30|doy 8|50|weekday 4|
|11|0|31|doy 4|51|weekday 2|
|12|hour 20|32|doy 2|52|weekday 1|
|13|hour 10|33|doy 1|53|LS1|
|14|0|34|0|54|LS2|
|15|hour 8|35|0|55|0|
|16|hour 4|36|PA1|56|0|
|17|hour 2|37|PA2|57|0|
|18|hour 1|38|SU1 = 0|58|0|
|19|P2|39|P4|59|P0|

- BCD per decimal digit. Day of year: Jan 1 = 1 (max 366). Year: last two digits. Weekday: Sunday=0 .. Saturday=6.
- PA1 = even parity of the hour bits (s12,13,15-18): their sum mod 2. PA2 = same for minute bits (s1-3,5-8).
- LS1,LS2: 00 no leap second within a month; 11 insertion; 10 deletion. Announced from 09:00 JST on day 2 of the
  previous month to 08:59 JST on day 1; leap second is just before 09:00 JST on the 1st. On insertion the frame has
  61 s (s59 = binary 0, P0 at s60); on deletion P0 is at s58. NTP cannot express the announcement: send 00.

### Minutes 15 and 45 (call sign frame)

- s0-37 as normal (parity included), s38 = 0, s39 = P4.
- s40-48: call sign in Morse (replaces SU2 and year); carrier keyed **0-100%** there. s49 = P5.
- s50-55: ST1-ST6 transmission-interruption notice (replaces weekday and LS); all 0 = no notice. s56-58 = 0, s59 = P0.
- NICT's pages give no Morse timing (commonly "JJY JJY"; unverified). The firmware keys "JJY JJY" at 90 ms per unit.

### Test vector (NICT diagram)

2004-04-01 17:25 JST, Thursday, day 92, no leap second. Binary ones at s = 2, 6, 8 (min), 13, 16, 17, 18 (hour),
25, 28, 32 (doy), 37 (PA2), 46 (year 04), 50 (weekday 4). Markers at 0, 9, 19, 29, 39, 49, 59. All others binary 0.
PA1 = 0.

## Output levels

`src/carrier.c` plays the waveform with PIO and DMA on two configurable GPIOs (default GP0/GP1); it writes a
full GPIO bit mask per segment and therefore keeps all of pio0 for itself. Full level is antiphase square waves. The 10% level
keeps both pins driven with differential pulses 80 of 2500 cycles wide (derived, not checked on a scope).
Antenna current also depends on its tuning; whether the antenna has a resonating capacitor is unknown.

## Legal

Japan and other countries restrict radio emission; keep power and range minimal (antenna next to the clock).
Not checked for the user's jurisdiction.

## Config drive

128 KB FAT12 at flash offset 0x3D0000, mirrored in RAM. USB callbacks touch only RAM; the core 0 loop writes changed
4 KB sectors with `flash_safe_execute` (core 1 is parked for a few tens of ms per sector, so a keying edge can be late
while a user edit is being saved). The PIO/DMA carrier keeps running because its wave table is in RAM, not flash.
The firmware parses the file at boot; a later host write only triggers a reboot if the parsed settings differ, so
host housekeeping files cause nothing. The top 64 KB of flash is left free (the UF2 workaround block for RP2350-E10
addresses the last sector).
