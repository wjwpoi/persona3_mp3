#include "cs43131_driver.h"

// Ergonomic 22-step volume curve (0 = mute, 1..21 = -52.5 dB .. 0.0 dB in CS43131 0.5 dB hardware steps)
// Note: CS43131 hardware volume attenuates inside the 32-bit modulator + Class-H rail scaling,
// so noise floor stays < 0.6 uVrms even at low ASMR listening volumes!
static const uint8_t CS43131_VOL_ATTEN_HALF_DB[22] = {
    0xFF, // 0:  -127.5 dB (hardware mute)
    105,  // 1:  -52.5 dB (whisper-quiet ASMR night level)
    95,   // 2:  -47.5 dB
    86,   // 3:  -43.0 dB
    78,   // 4:  -39.0 dB
    70,   // 5:  -35.0 dB
    63,   // 6:  -31.5 dB
    57,   // 7:  -28.5 dB
    51,   // 8:  -25.5 dB
    46,   // 9:  -23.0 dB
    41,   // 10: -20.5 dB (default comfortable IEM level)
    36,   // 11: -18.0 dB
    32,   // 12: -16.0 dB
    28,   // 13: -14.0 dB
    24,   // 14: -12.0 dB
    20,   // 15: -10.0 dB
    16,   // 16:  -8.0 dB
    12,   // 17:  -6.0 dB
    9,    // 18:  -4.5 dB
    6,    // 19:  -3.0 dB
    3,    // 20:  -1.5 dB
    0     // 21:   0.0 dB (full scale, 2.0 Vrms into high-Z / 30mW into 32R)
};

bool CS43131Driver::writeReg(uint32_t reg24, uint8_t val) {
    if (!_wire) return false;
    _wire->beginTransmission(I2C_ADDR_7BIT);
    _wire->write((uint8_t)((reg24 >> 16) & 0xFF));
    _wire->write((uint8_t)((reg24 >> 8) & 0xFF));
    _wire->write((uint8_t)(reg24 & 0xFF));
    _wire->write(val);
    return (_wire->endTransmission() == 0);
}

bool CS43131Driver::readReg(uint32_t reg24, uint8_t& val) {
    if (!_wire) return false;
    _wire->beginTransmission(I2C_ADDR_7BIT);
    _wire->write((uint8_t)((reg24 >> 16) & 0xFF));
    _wire->write((uint8_t)((reg24 >> 8) & 0xFF));
    _wire->write((uint8_t)(reg24 & 0xFF));
    if (_wire->endTransmission(false) != 0) return false;
    if (_wire->requestFrom((int)I2C_ADDR_7BIT, 1) != 1) return false;
    val = _wire->read();
    return true;
}

bool CS43131Driver::begin(TwoWire& wire, uint32_t audioPwrEnPin, uint32_t resetNPin) {
    _wire = &wire;
    _pwrPin = audioPwrEnPin;
    _rstPin = resetNPin;
    _detected = false;
    _muted = true;

    pinMode(_pwrPin, OUTPUT);
    pinMode(_rstPin, OUTPUT);

    // Zero-pop power-up sequence:
    // 1. Hold RESET# LOW while enabling isolated TPS7A2018 1V8_AVDD (U5) & 1V8_DVDD (U6)
    digitalWrite(_rstPin, LOW);
    digitalWrite(_pwrPin, HIGH);
    delay(15); // Wait for 22uF bulk caps & TPS7A2018 soft-start to settle cleanly

    // 2. Release RESET# HIGH and allow internal OTP trim load
    digitalWrite(_rstPin, HIGH);
    delay(5);

    // 3. Probe Cirrus Logic Device ID (0x43, 0x13, 0x10)
    uint8_t idA = 0, idB = 0, idC = 0;
    if (!readReg(REG_DEVID_AB, idA) || !readReg(REG_DEVID_CD, idB) || !readReg(REG_DEVID_E, idC)) {
        return false;
    }
    _devId = ((uint32_t)idA << 16) | ((uint32_t)idB << 8) | idC;
    _detected = (idA == 0x43 && idB == 0x13);
    if (!_detected) return false;

    // 4. Mute PCM path & configure fast-rolloff linear-phase filter (default)
    writeReg(REG_PCM_PATH_CTL_1, 0x0F); // Soft-ramp + Left/Right Muted
    writeReg(REG_PCM_VOL_A, 0xFF);
    writeReg(REG_PCM_VOL_B, 0xFF);
    writeReg(REG_PCM_FILT_OPT, 0x00);

    // 5. Default 44.1 kHz 16-bit I2S slave setup
    configureSampleRate(44100, 16);

    // 6. Enable ASP & Class-H Headphone Output Stage (pop-free internal ramp)
    writeReg(REG_PWDN_CTL, 0x00);       // Wake HP + ASP (PLL bypassed when direct MCLK fed from STM32 PLLSAI1)
    writeReg(REG_HP_OUT_CTL_1, 0x08);   // Enable HP_IN_EN
    delay(10);
    return true;
}

bool CS43131Driver::configureSampleRate(uint32_t sampleRateHz, uint8_t bitsPerSample) {
    if (!_detected) return false;

    // Map standard PCM rates to CS43131 SP_SRATE encoding
    uint8_t srateCode = 0x02; // 44.1 kHz default
    uint8_t sysClkCfg = 0x00; // MCLK_INT = 22.5792 / 11.2896 MHz family
    if (sampleRateHz == 48000) {
        srateCode = 0x03;
        sysClkCfg = 0x01; // 24.576 / 12.288 MHz family
    } else if (sampleRateHz == 88200) {
        srateCode = 0x04;
        sysClkCfg = 0x00;
    } else if (sampleRateHz == 96000) {
        srateCode = 0x05;
        sysClkCfg = 0x01;
    } else if (sampleRateHz == 192000) {
        srateCode = 0x07;
        sysClkCfg = 0x01;
    }

    uint8_t frameCfg = (bitsPerSample >= 24) ? 0x02 : 0x00; // I2S standard, 16-bit or 24-bit
    bool ok = true;
    ok &= writeReg(REG_SYS_CLK_CTL_1, sysClkCfg);
    ok &= writeReg(REG_SP_SRATE, srateCode);
    ok &= writeReg(REG_ASP_FRAME_CONF, frameCfg);
    return ok;
}

bool CS43131Driver::setVolumeStep(uint8_t step0to21) {
    if (!_detected) return false;
    if (step0to21 > 21) step0to21 = 21;
    uint8_t atten = CS43131_VOL_ATTEN_HALF_DB[step0to21];
    bool ok = writeReg(REG_PCM_VOL_A, atten) && writeReg(REG_PCM_VOL_B, atten);
    if (step0to21 == 0) {
        setMuted(true);
    }
    return ok;
}

bool CS43131Driver::setMuted(bool mute) {
    if (!_detected) return false;
    _muted = mute;
    // Bit 3..2: MUTE_A / MUTE_B, Bit 1..0: Soft-ramp enabled for click-free transitions
    return writeReg(REG_PCM_PATH_CTL_1, mute ? 0x0F : 0x03);
}

void CS43131Driver::powerDownZeroLeakage() {
    if (_detected) {
        setMuted(true);
        delay(12); // Allow CS43131 soft-ramp to reach -127.5dB cleanly (zero pop!)
        writeReg(REG_HP_OUT_CTL_1, 0x00);
        writeReg(REG_PWDN_CTL, 0xFF);
        delay(5);
    }
    digitalWrite(_rstPin, LOW);
    digitalWrite(_pwrPin, LOW); // Cuts U5 & U6 TPS7A2018 EN -> 0.0 uA audio rail current!
    _detected = false;
}
