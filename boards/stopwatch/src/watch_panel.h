// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "round.h"
#include <M5Unified.h>

namespace watchPanel {
constexpr int tePin = 38;
constexpr unsigned timeoutUs = 24000;

// Wait for the next rising edge, with one shared timeout for both phases.
// A missing TE signal must not block speech or touch processing.
inline void waitForRefresh() {
    const auto start = micros();
    while (lgfx::gpio_in(tePin) && micros() - start < timeoutUs)
        delayMicroseconds(5);
    while (!lgfx::gpio_in(tePin) && micros() - start < timeoutUs)
        delayMicroseconds(5);
}

inline void begin() {
    M5.Display.getPanel()->getBus()->wait();
    M5.Display.setAutoDisplay(false);
    M5.Display.setBrightness(120);
}

inline void present(const uint16_t *src) {
    // Compose the full RGB565 frame first. The framebuffer wrapper does not
    // acquire the physical QSPI bus or wait for its final DMA row.
    const auto *frame = reinterpret_cast<const lgfx::rgb565_t *>(src);
    M5.Display.pushImage(0, 0, roundui::side, roundui::side, frame);
    waitForRefresh();
    auto *bus = M5.Display.getPanel()->getBus();
    bus->beginTransaction();
    M5.Display.display();
    bus->wait();
    bus->endTransaction();
}
} // namespace watchPanel
