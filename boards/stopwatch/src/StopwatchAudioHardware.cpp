// SPDX-License-Identifier: Apache-2.0
#include "StopwatchAudioHardware.h"

#include <M5Unified.h>

namespace {
constexpr uint8_t kIoe = 0x4f;
constexpr uint8_t kCodec = 0x18;
constexpr uint32_t kI2cHz = 100000;
constexpr uint8_t kAudioPower = 0b00000100;
constexpr uint8_t kAmplifier = 0b00000010;

bool writeChecked(uint8_t address, uint8_t reg, uint8_t value) {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        if (M5.In_I2C.writeRegister8(address, reg, value, kI2cHz) &&
            M5.In_I2C.readRegister8(address, reg, kI2cHz) == value)
            return true;
        delay(1);
    }
    return false;
}

bool bitChecked(uint8_t reg, uint8_t mask, bool enabled) {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        const bool written =
            enabled ? M5.In_I2C.bitOn(kIoe, reg, mask, kI2cHz) : M5.In_I2C.bitOff(kIoe, reg, mask, kI2cHz);
        const uint8_t value = M5.In_I2C.readRegister8(kIoe, reg, kI2cHz);
        if (written && ((value & mask) != 0) == enabled)
            return true;
        delay(1);
    }
    return false;
}
} // namespace

bool setStopwatchSpeakerHardware(bool enabled) {
    // The display/touch bus shares GPIO47/48. This switches I2C to the codec
    // and IO expander only for the register transaction, then restores it.
    m5gfx::i2c::i2c_temporary_switcher_t bus(1, GPIO_NUM_47, GPIO_NUM_48);
    bool ok = true;
    ok &= writeChecked(kIoe, 0x23, 0x00);
    ok &= bitChecked(0x13, kAudioPower, false);
    ok &= bitChecked(0x14, kAmplifier, false);
    ok &= bitChecked(0x03, kAudioPower, true);
    ok &= bitChecked(0x04, kAmplifier, true);
    if (enabled) {
        ok &= bitChecked(0x05, kAudioPower, true);
        delay(20);
        static constexpr uint8_t registers[][2] = {
            {0x00, 0x80}, {0x01, 0xb5}, {0x02, 0x18}, {0x0d, 0x01},
            {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xdf}, {0x37, 0x08},
        };
        for (const auto &reg : registers)
            ok &= writeChecked(kCodec, reg[0], reg[1]);
        ok &= bitChecked(0x06, kAmplifier, true);
    } else {
        ok &= bitChecked(0x06, kAmplifier, false);
        ok &= bitChecked(0x05, kAudioPower, false);
    }
    bus.restore();
    return ok;
}
