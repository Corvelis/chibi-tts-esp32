#pragma once
#include "AssetPack.h"

namespace p4display {
inline constexpr int side = 480;
inline constexpr int headerEnd = 60, footerStart = 416;
inline constexpr keshin2d::Rect full{0, 0, side, side};

// The ST7102 is mounted upside down. Walk the destination forward to
// keep PSRAM writes contiguous. Only the control strips need compositing.
// The renderer and UI supply clipped rectangles with even x and width.
inline void rotateInto(uint32_t* dst, const uint32_t* panel, const uint32_t* face,
                       keshin2d::Rect area) {
  constexpr int stride = side / 2;
  const int end = (area.x + area.w) / 2;
  for (int y = area.y + area.h - 1; y >= area.y; --y) {
    const auto* line = face && y >= headerEnd && y < footerStart ? face : panel;
    const auto* in = line + y * stride + end;
    auto* out = dst + (side - y) * stride - end;
    for (int i = 0; i < area.w / 2; ++i) {
      const uint32_t pair = *--in;
      out[i] = (pair >> 16) | (pair << 16);
    }
  }
}
}  // namespace p4display
