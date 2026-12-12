#pragma once
#include <Arduino.h>

// =============================================================================
// Persona 3 Reload (P3R) MP3 Player — Rev 3.0 Hardware Pinout (STM32L496RGT6 LQFP-64)
// 100% synced with docs/REV3_ARCHITECTURE_AND_PICKUP_GUIDE.md & hardware/rev30/
// =============================================================================

// --- 1. Power & Telemetry ---
constexpr uint32_t P3R_PIN_AUDIO_PWR_EN = PC0;  // Active HIGH -> U5 (1V8_AVDD) & U6 (1V8_DVDD) TPS7A2018 EN
constexpr uint32_t P3R_PIN_PERI_PWR_EN  = PC1;  // Active LOW  -> Q3 AO3401A gate (3V3_PERI for TFT + TF-01A)
constexpr uint32_t P3R_PIN_TFT_BL_PWM   = PA8;  // TIM1_CH1 Active LOW -> Q1 AO3401A gate (Backlight PWM)
constexpr uint32_t P3R_PIN_VBAT_ADC     = PA1;  // ADC1_IN6 -> 1:1 100k/100k VBAT divider + 100nF C12
constexpr uint32_t P3R_PIN_USB_SENSE    = PA9;  // USB_OTG_FS_VBUS detect (5V tolerant FT pin)

// --- 2. 4 Rear Buttons (Natural Untwisted Order: SW4 Top -> SW1 Bottom) ---
// PA0 is SYS_WKUP1 -> wakes STM32L496 from <2uA STANDBY/STOP2 on SW1 press!
constexpr uint32_t P3R_PIN_BTN_SW1_PLAY = PA0;  // Bottom key  (Z=38mm): Play/Pause, Long-2s Power Off/On (WKUP1)
constexpr uint32_t P3R_PIN_BTN_SW2_NEXT = PB0;  // Lower-mid   (Z=46mm): Next Track / Long Vol+
constexpr uint32_t P3R_PIN_BTN_SW3_PREV = PB1;  // Upper-mid   (Z=54mm): Prev Track / Long Vol-
constexpr uint32_t P3R_PIN_BTN_SW4_MODE = PB2;  // Top key     (Z=62mm): EQ / Theme / Long Folder / Boot USB-MSC

// --- 3. ST7789P3 284x76 TFT Display (SPI1, 16-24 MHz DMA, 8-Pin FPC J4) ---
constexpr uint32_t P3R_PIN_TFT_SCK      = PA5;  // SPI1_SCK  (Mode 3 idle HIGH w/ 10k pull-up to 3V3_PERI)
constexpr uint32_t P3R_PIN_TFT_MOSI     = PA7;  // SPI1_MOSI
constexpr uint32_t P3R_PIN_TFT_CS       = PA4;  // GPIO CS   (10k pull-up to 3V3_PERI)
constexpr uint32_t P3R_PIN_TFT_DC       = PA6;  // GPIO DC
constexpr uint32_t P3R_PIN_TFT_RST      = PC4;  // Optional GPIO RST (plus RC 10k+1uF POR)

// --- 4. MicroSD Card Slot J2 (Native Vertical TF-01A on Bottom -> SDMMC1 4-bit or SPI2 fallback) ---
// Wired to STM32L496 hardware SDMMC1 4-bit (PC8..PC12, PD2) for blazing-fast low-energy burst reads
// into our 128 KB SRAM ring buffer (SD card sleeps >95% of playback time!).
constexpr uint32_t P3R_PIN_SD_D0        = PC8;  // SDMMC1_D0 (also SPI fallback MISO)
constexpr uint32_t P3R_PIN_SD_D1        = PC9;  // SDMMC1_D1
constexpr uint32_t P3R_PIN_SD_D2        = PC10; // SDMMC1_D2
constexpr uint32_t P3R_PIN_SD_D3_CS     = PC11; // SDMMC1_D3 / SPI CS (10k pull-up)
constexpr uint32_t P3R_PIN_SD_CK        = PC12; // SDMMC1_CK
constexpr uint32_t P3R_PIN_SD_CMD       = PD2;  // SDMMC1_CMD

// --- 5. Cirrus Logic CS43131-CNZR HiFi DAC + Headphone Amp (via 3.3V<->1.8V Translators U7/U8) ---
// SAI1 Block A (Master TX, PLLSAI1 exact 11.2896MHz / 12.288MHz MCLK) -> U7 SN74AVC4T245 -> CS43131 ASP
constexpr uint32_t P3R_PIN_SAI1_MCLK    = PB8;  // AF13 SAI1_MCLK_A -> 33R -> U7 -> CS43131 MCLK
constexpr uint32_t P3R_PIN_SAI1_SCK     = PB10; // AF13 SAI1_SCK_A  -> 33R -> U7 -> CS43131 ASP_SCLK
constexpr uint32_t P3R_PIN_SAI1_FS      = PB9;  // AF13 SAI1_FS_A   -> 33R -> U7 -> CS43131 ASP_LRCK
constexpr uint32_t P3R_PIN_SAI1_SD      = PB15; // AF13 SAI1_SD_A   -> 33R -> U7 -> CS43131 ASP_SDIN

// I2C1 -> U8 PCA9306 (3.3V<->1.8V) -> CS43131 Control Port (7-bit addr 0x48)
constexpr uint32_t P3R_PIN_I2C1_SCL     = PB6;  // AF4 I2C1_SCL
constexpr uint32_t P3R_PIN_I2C1_SDA     = PB7;  // AF4 I2C1_SDA
constexpr uint32_t P3R_PIN_DAC_RESET_N  = PB5;  // Open-drain / 1.8V shifted -> CS43131 RESET#
constexpr uint32_t P3R_PIN_DAC_INT_N    = PB4;  // Optional CS43131 INT# (headphone plug/unplug sense)

// --- 6. USB OTG FS (Native Type-C J1: Charging + USB MSC + ROM USB DFU Flashing) ---
constexpr uint32_t P3R_PIN_USB_DM       = PA11; // AF10 USB_OTG_FS_DM
constexpr uint32_t P3R_PIN_USB_DP       = PA12; // AF10 USB_OTG_FS_DP

// --- 7. Electrical & Battery Constants ---
constexpr uint32_t P3R_AUDIO_RING_BYTES = 128 * 1024; // 128 KB SRAM prefetch ring buffer (320 KB total SRAM!)
constexpr uint8_t  P3R_VOLUME_STEPS     = 22;         // 0..21 matching Rev 2.7 UX, mapped to CS43131 0.5dB HW vol!
constexpr uint32_t P3R_TFT_SLEEP_MS     = 10000;      // 10s screen auto-off -> total draw drops to ~13-15mA!
