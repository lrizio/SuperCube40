# SuperCube40

A standalone digital-voice hotspot with no Raspberry Pi: a **Freenove FNK0104S** (ESP32-S3, 4 inch 480x320 capacitive touch screen)
drives an **MMDVM_HS_Dual_Hat** radio modem, used simplex, over Wi-Fi. D-STAR, YSF/FCS, DMR, P25, NXDN and M17, one mode at a time, with a
caller map on the HOME screen and a browser page for full control. It runs the same firmware features as the 3.5 inch SuperCube35, and is
part of the SuperSpot family (see also [SuperCube](https://github.com/lrizio/SuperCube) and [SuperSpotX](https://github.com/lrizio/SuperSpotX)).

Firmware version 0.38.0.

## What is here

| File | What it is |
|---|---|
| [`SuperCube40 User Guide.pdf`](SuperCube40%20User%20Guide.pdf) | every screen, the wiring, the caller map, your station settings, the browser page, troubleshooting |
| `source/` | the firmware (PlatformIO project, env `cube40`) |
| [Releases](https://github.com/lrizio/SuperCube40/releases) | ready-built firmware: a full image and an app-only image |

## Wiring

The two data wires go to the board's 4-pin UART connector.

| Freenove board | Modem (Raspberry Pi pin numbers) | What it is |
|---|---|---|
| GPIO44 (the ESP32 transmits) | pin 8 (the modem's RX) | data to the modem |
| GPIO43 (the ESP32 receives) | pin 10 (the modem's TX) | data from the modem |
| GND | pin 6 (GND) | ground |
| 5 V supply | pin 2 (5 V) | power for the modem |

The data wires are the other way round from the TX and RX marks printed on the board: follow the GPIO numbers. The dual hat did not
work from 3.3 V on pin 1. Duplex operation is not supported.

Optional, and not yet tried with a battery: an INA219 current sensor on the I2C pins (GPIO16 SDA, GPIO15 SCL, address 0x40) in the
battery's + lead, for the power page.

## Install a ready-built firmware

From the [latest release](https://github.com/lrizio/SuperCube40/releases/latest), with Python and esptool (`python -m pip install esptool`):

```
python -m esptool --chip esp32s3 --port COMn write_flash 0x0 SuperCube40-v0.38.0-full.bin
```

The full image starts the unit with factory settings. To update a unit that already runs SuperCube40, write the app image at `0x10000`
instead, or upload it on the web page (System tab, Firmware update): your settings are kept.

## Build from source (Windows)

1. Install Python, then run `python -m pip install platformio`
2. Copy `source` to a short path, for example `C:\SuperCube40`
3. In `include`: copy `secrets.example.h` to `secrets.h` (needed to build; your Wi-Fi can also be added on the touch screen later).
   For DMR, copy `dmr_secrets.example.h` to `dmr_secrets.h` and fill in your network's server, port and hotspot password.
   Optional: `web_secrets.example.h` to `web_secrets.h`.
4. Plug in the board's USB-C and run `pio run -e cube40 -t upload --upload-port COMn`
5. Optional, for DMR callsigns: download `DMRIds.dat` (radioid.net) into `tools/data`, run `python tools/build_dmrdb.py`, then
   `python -m esptool --chip esp32s3 --port COMn write_flash 0x610000 tools/data/dmrdb.bin`

## First set-up

Join your Wi-Fi on the touch screen (WIFI tab), open `http://supercube40.local/` and on the **System** tab:
**enter your callsign, locator, position, DMR ID and ESSID** ("Your station" and the name card), and **change the web login**
(it starts as admin / admin). Until you save your callsign the unit identifies as `N0CALL`: **set it before you transmit.**
Then set your frequency (RADIO, FREQ) and link a reflector.

## Disclaimer

A personal project shared as it is, with **no warranty** of any kind. You use it at your own risk: that includes damage to
boards, modems, batteries or radios. Lithium batteries can catch fire if wired wrongly or short-circuited. You need an amateur
radio licence to transmit, and you are responsible for the frequency and mode you use. Reflector lists come from third-party
sources (the Pi-Star host files) and this project is not affiliated with them. Never publish your `secrets.h` or `dmr_secrets.h`.

## Licence

GNU GPL version 2 (see `LICENSE`). Parts derive from GPL code (G4KLX MMDVM, MMDVM_HS, P25 code by N2PLL). Map data: Natural Earth
(public domain); country prefixes: AD1C's country file (see `source/tools/data/cty_copyright.txt`).

73 de VK3EI
