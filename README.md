# Duo

Meshtastic and MeshCore on one radio. Duo is lean firmware for the LilyGo T-Deck Plus (915 MHz, US settings only) that listens to both networks by flipping the SX1262 between them, and talks on either one or both.

This is build 3h. It's early, so expect rough edges.

## What it does

- Public chat on Meshtastic LongFast and MeshCore Public, blended or one network at a time
- Send to Meshtastic, MeshCore or both
- Private messages on both networks
- MeshCore #channels
- Node list and a radar style map (no basemap), using GPS or the average of the nodes heard
- Keyboard, trackball and touch
- Nine themes

Duo does not transmit your location.

## Flash it

The full image is [firmware/duo-stage3h2-full.bin](firmware/duo-stage3h2-full.bin). Flash it at address 0x0.

1. Power switch off, hold the trackball, power switch on (download mode).
2. `pip install esptool`, then `esptool --chip esp32s3 write-flash 0x0 duo-stage3h2-full.bin`, or use a browser flasher such as esptool-js.

Heads up: writing the full image resets everything saved on the device, including your keys and contacts. Other Meshtastic nodes may hang on to your old key until they forget your node, and private messages can fail until then.

On first boot, tap the two targets to calibrate touch (any key skips). Press `a` to announce yourself so others can message you.

## Keys

| Key | Does |
| --- | --- |
| Enter | Write a message. On the Nodes screen, private message that node |
| p | Reply to the last private message |
| m | Switch view: all, MeshCore, Meshtastic |
| a | Announce this node |
| j / l | Join / leave a MeshCore #channel |
| c | Clear chat |
| r | Map: repeaters only |
| t | Next theme |
| f | Key strip on or off |
| [ ] | Brightness |
| k | Calibrate touch |
| g / n | Glance on or off / glance rate |
| d | Diagnostics |
| x | Restart and retry GPS and trackball after a safe mode boot |
| h | Help |

Trackball left and right change screens, up and down scroll or zoom, click picks.

## Limits

- One radio hears one network at a time, so some messages will be missed.
- US frequencies and presets only. Check what's legal where you are.
- Meshtastic is LongFast only, with a hop limit of 3. Transmit power is 20 dBm.
- A MeshCore private message only works if the other node has heard your advert.
- Chat history is lost on reboot.
- No real power saving yet.

## Build it

Needs PlatformIO and `python3` on the path.

```
pio run -e duo-tdeck-plus
```

The platform is pioarduino 55.03.33 (Arduino core 3.3.3). RadioLib 7.7.1 is pulled from git. The Adafruit GFX, BusIO and ST7735/ST7789 libraries are vendored in `lib/`.

How the dual listen works, plus hardware notes, is in [docs/design.md](docs/design.md).

## Credits and license

The packet, crypto and private message code (`lora_*`) comes from [SquachWatch-CYD](https://github.com/skizzophrenic/SquachWatch-CYD). The screens, scheduler and radio driver are Duo's own. Everything here is GPLv3, see [LICENSE](LICENSE). The vendored Adafruit libraries keep their own licenses in their folders.
