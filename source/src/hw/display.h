// Original MagLoop v2.7 board (Lonely Binary ESP32-S3-N16R8): 4.0" 480x320 ST7796 SPI TFT (TFT_eSPI, landscape) + XPT2046 touch on
// its own HSPI pins, LVGL 9 glue. Same public interface as the VIEWE RGB-panel version in SuperSpot, so the rest of the firmware is shared.
#pragma once
#include <lvgl.h>

constexpr int LCD_W = 480, LCD_H = 320;
#define DISPLAY_GRAB_ROTATED 0       // displayGrabFrame() is already in reading orientation (the VIEWE panel is upside down: 1)

void displayInit();                  // panel, touch, LVGL display + indev + tick + LVGL task
void displayLock();                  // LVGL is not thread safe: bracket every lv_* call made outside lv_timer callbacks
void displayUnlock();
void displayBacklight(bool on);
void displayBrightness(int pct);         // 1..100 percent; a no-op unless TFT_BL_PIN is wired (the stock board ties the backlight to 3V3)
uint32_t displayInactiveMs();            // time since the last touch
uint16_t* displayGrabFrame();        // copy of the screen (RGB565, LCD_W*LCD_H, reading orientation) taken with lv_snapshot; caller frees
void displayInjectTap(int x, int y, int ms = 150); // test aid: a press at LVGL coordinates (as the user sees the screen), held for ms
bool displayTouchOk();
int  displayBatteryRawMv();              // no battery pin on this board: always 0 (the INA219 supplies the voltage)
// Optional INA219 in the battery's + lead (0.1 ohm, address 0x40, on the touch I2C bus, IO16/IO15). False if none answers.
// mv = voltage on the board side, ma = battery current: + discharging, - charging.
bool displayPowerMeter(int& mv, float& ma);
void displayI2cScan();                   // logs every address that answers on the touch/sensor I2C bus
