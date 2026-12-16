# Duo design notes

## How the dual listen works

| Network | Settings | Preamble |
| --- | --- | --- |
| Meshtastic LongFast (US) | 906.875 MHz, SF11, BW250, CR 4/5, sync 0x2B | 16 symbols, 131 ms |
| MeshCore USA/Canada | 910.525 MHz, SF7, BW62.5, CR 4/5, sync 0x12 | 32 symbols (66 ms) on current firmware, shorter on older senders |

Home is MeshCore in continuous receive. Every 33 ms the radio retunes to Meshtastic, runs a 2 symbol CAD, and returns home on a miss or listens on a hit. A MeshCore frame already in progress (preamble or header flag set) is never interrupted.

After a CAD hit the radio gives up in 80 ms unless a preamble is detected, and in 300 ms unless a header is valid. Without that, false hits (about 6.5 percent of looks) left the radio deaf to MeshCore for a large part of every minute. With it, 9 of 9 MeshCore test messages arrived.

One glance away from MeshCore costs about 36 ms in total.

## T-Deck Plus hardware notes

- GPIO10 must be HIGH before anything else; park SD CS 39, LoRa CS 9 and TFT CS 12 high first.
- Display ST7789 320x240: MOSI 41, MISO 38, SCLK 40, CS 12, DC 11, no reset pin. Display and SX1262 share one SPIClass (FSPI), radio at 8 MHz. Rotation 3, no panel inversion.
- TFT_eSPI draws a blank screen on Arduino core 3.3.3, so Duo uses Adafruit_GFX with Adafruit_ST7789.
- Backlight GPIO42 is a 16 step pulse counting driver, not PWM.
- Keyboard: I2C 0x55 on SDA 18, SCL 8. Trackball: click GPIO0, directions 1, 2, 3, 15. Battery: GPIO4 behind a 1:2 divider.
- GPS (stage 3a, untested): UART RX 44, TX 43, starts at 38400 and cycles 9600 / 38400 / 115200.
- SX1262: CS 9, DIO1 45, BUSY 13, RST 17, TCXO 1.8 V via DIO3, DIO2 as RF switch, boosted RX gain on.

## Roadmap

1. Stage 1, hardware bring-up: done.
2. Stage 2, dual receive: MeshCore verified, Meshtastic still needs a test with a real LongFast sender.
3. Stage 3a, node table, GPS, Nodes and Map screens (receive only): in `experimental/stage3a`, compiles, not yet flashed.
4. Stage 3b, send, DMs and contacts on both networks: not started.
5. Later: energy work (light sleep, GPS power down, radio duty cycling), custom channel keys, node names.
