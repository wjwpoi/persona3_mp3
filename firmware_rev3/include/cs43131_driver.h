#pragma once
#include <Arduino.h>
#include <Wire.h>

// =============================================================================
// Cirrus Logic CS43131-CNZR (MasterHIFI 130 dB DNR DAC + Class-H Headphone Amp)
// Minimal, zero-pop I2C control driver for STM32L496 Rev 3.0
// Register map verified against Linux kernel sound/soc/codecs/cs43130.h
// =============================================================================

class CS43131Driver {
public:
    static constexpr uint8_t I2C_ADDR_7BIT = 0x48; // AD0=GND -> 0x48 (8-bit 0x90)

    // Key 24-bit register addresses (MSB..LSB sent over I2C before 1 data byte)
    static constexpr uint32_t REG_DEVID_AB       = 0x010000; // Expected 0x43
    static constexpr uint32_t REG_DEVID_CD       = 0x010001; // Expected 0x13
    static constexpr uint32_t REG_DEVID_E        = 0x010002; // Expected 0x10 (CS43131)
    static constexpr uint32_t REG_SYS_CLK_CTL_1  = 0x010006; // MCLK_SRC & MCLK_INT config
    static constexpr uint32_t REG_SP_SRATE       = 0x01000B; // Sample rate (44.1 / 48 / 96 / 192 kHz)
    static constexpr uint32_t REG_PWDN_CTL       = 0x020000; // PDN_HP, PDN_XTAL, PDN_PLL, PDN_ASP
    static constexpr uint32_t REG_ASP_NUM_1      = 0x040000; // ASP I2S slave mode / bit width
    static constexpr uint32_t REG_ASP_FRAME_CONF = 0x040006; // I2S 32-bit slot / 16-bit or 24-bit data
    static constexpr uint32_t REG_HP_OUT_CTL_1   = 0x080000; // Headphone output stage enable
    static constexpr uint32_t REG_PCM_VOL_A      = 0x090001; // Left channel hardware volume (0.5dB/step, 0x00=0dB, 0xFF=-127.5dB)
    static constexpr uint32_t REG_PCM_VOL_B      = 0x090002; // Right channel hardware volume
    static constexpr uint32_t REG_PCM_PATH_CTL_1 = 0x090003; // Soft ramp & AMUTE / MUTE_A / MUTE_B
    static constexpr uint32_t REG_PCM_FILT_OPT   = 0x090004; // NOS / Fast / Slow / Minimum-phase filter select

    bool begin(TwoWire& wire, uint32_t audioPwrEnPin, uint32_t resetNPin);
    void powerDownZeroLeakage();

    bool configureSampleRate(uint32_t sampleRateHz, uint8_t bitsPerSample = 16);
    bool setVolumeStep(uint8_t step0to21); // Maps 0..21 ergonomically to -90dB..0dB hardware attenuation
    bool setMuted(bool mute);
    bool isPresent() const { return _detected; }
    uint32_t deviceId() const { return _devId; }

    bool writeReg(uint32_t reg24, uint8_t val);
    bool readReg(uint32_t reg24, uint8_t& val);

private:
    TwoWire* _wire = nullptr;
    uint32_t _pwrPin = 0;
    uint32_t _rstPin = 0;
    bool _detected = false;
    bool _muted = true;
    uint32_t _devId = 0;
};
