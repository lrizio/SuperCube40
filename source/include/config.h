// SuperSpot pin map and constants (see DESIGN.md section 2). SuperCube40: original MagLoop v2.7 board (ESP32-S3 N16R8, 480x320 ST7796 SPI TFT) + MMDVM hat.
#pragma once

#define FW_VERSION      "0.38.0"          // shown on screen; bump on every change

// Modem UART on the board's 4-pin UART connector (GPIO43/GPIO44; console is native USB so UART0 is free). Verified 2026-12-22: TX = GPIO44, RX = GPIO43 with the duplex hat on 5 V (hat pin 2). 3.3 V logic.
#define PIN_MODEM_TX    44               // ESP32 TX  -> hat pin 8 (the hat's RX input)
#define PIN_MODEM_RX    43               // ESP32 RX  <- hat pin 10 (the hat's TX output)
#define PIN_MODEM_RST   -1               // not wired
#define MODEM_BAUD      115200
// Modem firmware update needs BOOT0 and reset wires, which are not fitted on this unit.
#define MODEM_BOOT_WIRES 0
#define PIN_MODEM_BOOT0 -1
#define PIN_MODEM_NRST  -1

// RF defaults (phase 1: receive + echo only). Copied from the existing WPSD hotspots' mmdvmhost configs: simplex, RX/TX level 50,
// TXInvert=1, TXDelay 100 ms. 434.800 MHz and module D by default.
#define RF_RX_HZ        434900000UL
#define RF_TX_HZ        434900000UL
#define RF_POWER_PCT    50               // their hotspots use 100; kept lower for bench work
#define DSTAR_MODULE    'D'

// Default DMR identity: shown as the callsign when this ID is heard.
#define DMR_OWN_ID      1234567UL        // <-- default DMR ID; set yours on the web page (System tab)
#define DMR_OWN_CALL    "N0CALL"         // <-- default callsign; set yours on the web page (System tab, "Your station")

// Station details sent to a DMR network in the login configuration (defaults).
#define DMR_LATITUDE    (0.0)            // <-- default position, decimal degrees, south and west negative (web page "Your station")
#define DMR_LONGITUDE   (0.0)
#define DMR_LOCATION    "Your town, grid"
#define DMR_DESCRIPTION "Your country"
#define DMR_URL         "https://www.qrz.com/db/N0CALL"
#define FCS_LOCATOR     "AA00AA"         // <-- default 6-character Maidenhead locator (web page "Your station")
