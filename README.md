# Duo

Meshtastic and MeshCore on one radio. Duo is lean firmware for the LilyGo T-Deck Plus (915 MHz, US) that listens to both networks by flipping the SX1262 between them fast enough to catch traffic on each. Plain text screen, no animations, built to last a full day on battery.

## Status

| Stage | What | State |
| --- | --- | --- |
| 1 | Hardware bring-up | Done |
| 2 | Dual receive, public channels (`src/`) | MeshCore verified (9 of 9 test messages). Meshtastic not yet tested against a real LongFast sender |
| 3a | Node table, GPS, Nodes and Map screens, receive only (`experimental/stage3a/`) | Compiles, not flashed yet |
| 3b | Send, DMs, contacts on both networks | Not started |

Duo is early. Expect rough edges.

## Flash it

A prebuilt full image for stage 2 is in [firmware/duo-stage2c-full.bin](firmware/duo-stage2c-full.bin). Flash it at address 0x0.

1. Power switch off, hold the trackball, power switch on (download mode).
2. `pip install esptool`, then `esptool --chip esp32s3 write-flash 0x0 duo-stage2c-full.bin`, or use a browser flasher such as esptool-js.

## Build it

Needs PlatformIO.

```
pio run -e duo-tdeck-plus
```

The platform is pioarduino 55.03.33 (Arduino core 3.3.3). RadioLib 7.7.1 is pulled from git. The Adafruit GFX, BusIO and ST7735/ST7789 libraries are vendored in `lib/`.

## How it works

Home is MeshCore in continuous receive, with a short channel activity check on Meshtastic LongFast every 33 ms. Details and hardware notes are in [docs/design.md](docs/design.md).

## Credits and license

The packet decoders and crypto (`lora_*`) come from [SquachWatch-CYD](https://github.com/skizzophrenic/SquachWatch-CYD) and are used as is. The display, scheduler and radio driver are Duo's own. Everything here is GPLv3, see [LICENSE](LICENSE). The vendored Adafruit libraries keep their own licenses in their folders.
