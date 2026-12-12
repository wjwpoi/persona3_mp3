#pragma once
#include <Arduino.h>
#include <SPI.h>
#include "p3r_rev3_pins.h"

// =============================================================================
// Lightweight Native SPI1 Driver for 2.25" 284x76 ST7789P3 TFT (Zero Overhead)
// Preserves exact Rev 2.7/2.8 glitch-free RC POR & SPI Mode 3 init sequence!
// =============================================================================

class P3RDisplayRev3 {
public:
    static constexpr uint16_t WIDTH  = 284;
    static constexpr uint16_t HEIGHT = 76;
    static constexpr uint16_t X_OFF  = 18;  // 320 - 284 = 36 -> centered offset 18
    static constexpr uint16_t Y_OFF  = 82;  // 240 - 76 = 164 -> centered offset 82

    // RGB565 Themes matching Rev 2.7/2.8 P3R Anime Grey LCD & High-Contrast Dark
    static constexpr uint16_t COL_ANIME_BG   = 0xCE79; // #CCD0CA classic matte monochrome LCD grey
    static constexpr uint16_t COL_ANIME_INK  = 0x18E3; // #1A1C19 deep ink
    static constexpr uint16_t COL_ANIME_SUB  = 0x5AEB; // #5A5E58 secondary LCD segment
    static constexpr uint16_t COL_DARK_BG    = 0x0000;
    static constexpr uint16_t COL_DARK_INK   = 0x07FF; // P3R Tartarus Cyan

    void begin() {
        pinMode(P3R_PIN_TFT_CS, OUTPUT);
        pinMode(P3R_PIN_TFT_DC, OUTPUT);
        pinMode(P3R_PIN_TFT_RST, OUTPUT);
        pinMode(P3R_PIN_TFT_BL_PWM, OUTPUT);

        digitalWrite(P3R_PIN_TFT_CS, HIGH);
        digitalWrite(P3R_PIN_TFT_DC, HIGH);
        setBacklight(0);

        // Hardware reset pulse after 3V3_PERI settles
        digitalWrite(P3R_PIN_TFT_RST, LOW);
        delay(20);
        digitalWrite(P3R_PIN_TFT_RST, HIGH);
        delay(120);

        SPI.setMOSI(P3R_PIN_TFT_MOSI);
        SPI.setSCLK(P3R_PIN_TFT_SCK);
        SPI.begin();

        // Exact ST7789P3 initialization sequence verified on physical 284x76 panel
        sendCmd(0x11); // SLPOUT
        delay(120);
        sendCmd(0x36); sendData(0x60); // MADCTL: Landscape rotation 1
        sendCmd(0x3A); sendData(0x55); // COLMOD: 16-bit RGB565
        sendCmd(0x21);                 // INVON (panel requires display inversion)
        sendCmd(0x13);                 // NORON
        sendCmd(0x29);                 // DISPON
        delay(25);

        fillRect(0, 0, WIDTH, HEIGHT, COL_ANIME_BG);
    }

    // Active-LOW P-MOS Q1 backlight PWM (0 = OFF / 0 mA, 255 = full)
    void setBacklight(uint8_t level) {
        _brightness = level;
        if (level == 0) {
            digitalWrite(P3R_PIN_TFT_BL_PWM, HIGH); // Gate HIGH -> Q1 fully OFF (0uA)
        } else {
            analogWrite(P3R_PIN_TFT_BL_PWM, 255 - level);
        }
    }

    void sleepDisplay() {
        setBacklight(0);
        sendCmd(0x28); // DISPOFF
        sendCmd(0x10); // SLPIN (< 0.1 mA TFT quiescent)
        _sleeping = true;
    }

    void wakeDisplay(uint8_t level = 135) {
        if (_sleeping) {
            sendCmd(0x11); // SLPOUT
            delay(20);
            sendCmd(0x29); // DISPON
            _sleeping = false;
        }
        setBacklight(level);
    }

    bool isSleeping() const { return _sleeping; }

    void fillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t rgb565) {
        if (x >= WIDTH || y >= HEIGHT || w == 0 || h == 0) return;
        if (x + w > WIDTH) w = WIDTH - x;
        if (y + h > HEIGHT) h = HEIGHT - y;

        setAddrWindow(x, y, x + w - 1, y + h - 1);
        uint8_t hi = (uint8_t)(rgb565 >> 8);
        uint8_t lo = (uint8_t)(rgb565 & 0xFF);
        SPI.beginTransaction(SPISettings(24000000, MSBFIRST, SPI_MODE3));
        digitalWrite(P3R_PIN_TFT_DC, HIGH);
        digitalWrite(P3R_PIN_TFT_CS, LOW);
        uint32_t count = (uint32_t)w * (uint32_t)h;
        while (count--) {
            SPI.transfer(hi);
            SPI.transfer(lo);
        }
        digitalWrite(P3R_PIN_TFT_CS, HIGH);
        SPI.endTransaction();
    }

    // Compact 5x7 ASCII status renderer for boot/status bars (full CJK U8g2 renderer hooks directly to p3r_cjk_14_data)
    void drawProgressBar(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t pct, uint16_t fg, uint16_t bg) {
        if (pct > 100) pct = 100;
        uint16_t fillW = (uint16_t)((uint32_t)w * pct / 100U);
        fillRect(x, y, w, h, bg);
        if (fillW > 0) fillRect(x, y, fillW, h, fg);
    }

private:
    uint8_t _brightness = 0;
    bool _sleeping = false;

    void sendCmd(uint8_t cmd) {
        SPI.beginTransaction(SPISettings(24000000, MSBFIRST, SPI_MODE3));
        digitalWrite(P3R_PIN_TFT_DC, LOW);
        digitalWrite(P3R_PIN_TFT_CS, LOW);
        SPI.transfer(cmd);
        digitalWrite(P3R_PIN_TFT_CS, HIGH);
        SPI.endTransaction();
    }

    void sendData(uint8_t data) {
        SPI.beginTransaction(SPISettings(24000000, MSBFIRST, SPI_MODE3));
        digitalWrite(P3R_PIN_TFT_DC, HIGH);
        digitalWrite(P3R_PIN_TFT_CS, LOW);
        SPI.transfer(data);
        digitalWrite(P3R_PIN_TFT_CS, HIGH);
        SPI.endTransaction();
    }

    void setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
        x0 += X_OFF; x1 += X_OFF;
        y0 += Y_OFF; y1 += Y_OFF;
        sendCmd(0x2A);
        sendData(x0 >> 8); sendData(x0 & 0xFF);
        sendData(x1 >> 8); sendData(x1 & 0xFF);
        sendCmd(0x2B);
        sendData(y0 >> 8); sendData(y0 & 0xFF);
        sendData(y1 >> 8); sendData(y1 & 0xFF);
        sendCmd(0x2C);
    }
};
