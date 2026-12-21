// SPDX-License-Identifier: Apache-2.0
// The round screen and its input share one coordinate space. Use the same
// Japanese glyph atlas as the synthesizer, at native resolution where possible.
#include "round.h"
#include "../../../examples/keshin2d/stage.cpp"
namespace roundui {
using namespace stage;

namespace {
struct Box {
    int x, y, w, h;
    int cx() const { return x + w / 2; }
    int cy() const { return y + h / 2; }
    bool has(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
constexpr Box mode{157, 24, 154, 44}, minus{240, 179, 48, 44}, plus{362, 179, 48, 44};
constexpr Box faceBox{64, 78, width, height};
constexpr Box phrases[] = {{46, 234, 376, 45}, {56, 285, 356, 45}, {78, 336, 312, 44}};
constexpr Box edit{124, 388, 119, 42}, all{251, 388, 93, 42};
constexpr Box back{122, 382, 92, 44}, speak{222, 382, 124, 44};
constexpr Box kana(int i) { return {45 + i % 10 * 38, 139 + i / 10 * 39, 36, 36}; }
constexpr Box modify(int i) { return {76 + i * 64, 336, 60, 36}; }
uint16_t *buf;
int inset(int row, int height, int radius) {
    int dy = std::max(0, radius - 1 - std::min(row, height - 1 - row));
    return dy ? radius - int(sqrtf(float(radius * radius - dy * dy))) : 0;
}
void tile(Box b, uint16_t color, int r = 12) {
    for (int j = 0; j < b.h; ++j) {
        int d = inset(j, b.h, r);
        std::fill_n(buf + (b.y + j) * side + b.x + d, b.w - 2 * d, color);
    }
}
void glyph(art::Mask m, int x, int y, uint16_t color, int scale = 100) {
    const int w = (m.w * scale + 50) / 100, h = (m.h * scale + 50) / 100;
    auto src = stage::bank + m.offset;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int xx = x - w / 2 + i, yy = y - h / 2 + j;
            unsigned a = 0, n = 0;
            for (int v = j * m.h / h; v < (j + 1) * m.h / h; ++v)
                for (int u = i * m.w / w; u < (i + 1) * m.w / w; ++u) {
                    a += src[v * m.w + u];
                    ++n;
                }
            a = ((n ? a / n : src[(j * m.h / h) * m.w + i * m.w / w]) + 4) >> 3;
            auto &p = buf[yy * side + xx];
            p = ((((color & 0xf81f) * a + (p & 0xf81f) * (32 - a)) >> 5) & 0xf81f) |
                ((((color & 0x7e0) * a + (p & 0x7e0) * (32 - a)) >> 5) & 0x7e0);
        }
}
void metric(art::Mask title, int y, int value, bool seconds) {
    glyph(title, 271, y, quiet, 86);
    char digits[12] = "-.---";
    if (value >= 0)
        snprintf(digits, sizeof digits, "%d.%03d", std::min(99, value / 1000), value % 1000);
    int x = strlen(digits) > 5 ? 313 : 326;
    for (const char *p = digits; *p; ++p) {
        int k = *p == '.' ? 10 : *p == '-' ? 11 : *p - '0';
        glyph(art::digits[k], x, y + (k == 10 ? 5 : 0), seconds ? white : turquoise, 64);
        x += k == 10 ? 8 : 14;
    }
    if (seconds)
        glyph(art::seconds, 394, y, quiet, 80);
}
} // namespace
Action hit(int x, int y) {
    if (mode.has(x, y))
        return Action::Mode;
    if (plus.has(x, y))
        return Action::Plus;
    if (minus.has(x, y))
        return Action::Minus;
    if (edit.has(x, y))
        return Action::Edit;
    if (all.has(x, y))
        return Action::All;
    for (int i = 0; i < 3; i++)
        if (phrases[i].has(x, y))
            return Action(int(Action::Greet) + i);
    return Action::None;
}
void home(uint16_t *dst, const View &v) {
    buf = dst;
    std::fill_n(buf, count, night);
    tile(mode, turquoise, 22);
    glyph(v.distilled ? art::distilled
          : v.fast    ? art::fast
                      : art::full,
          mode.cx() - 8, mode.cy(), night, v.fast && !v.distilled ? 155 : 135);
    for (int i = 0; i < 6; i++)
        tile({277 + i, mode.cy() - 6 + i, 2, 13 - i * 2}, night, 0);
    metric(art::length, 98, v.samples ? (v.samples + 12) / 24 : -1, true);
    metric(art::elapsed, 128, v.samples ? (v.elapsed + 500) / 1000 : -1, true);
    metric(art::rtf, 158, v.samples ? (v.elapsed * 24 + v.samples / 2) / v.samples : -1, false);
    for (auto b : {minus, plus}) {
        tile(b, card);
        tile({b.cx() - 10, b.cy() - 2, 20, 4}, turquoise, 1);
    }
    tile({plus.cx() - 2, plus.cy() - 10, 4, 20}, turquoise, 1);
    char num[5];
    snprintf(num, sizeof num, "%d", v.volume);
    int x = 325 - int(strlen(num)) * 6 - 3;
    for (auto p = num; *p; p++, x += 12)
        glyph(art::levels[*p - '0'], x, 201, white, 110);
    glyph(art::levels[10], x + 4, 201, quiet);
    const art::Mask labels[] = {art::hello, art::morning, art::weather};
    for (int i = 0; i < 3; i++) {
        auto b = phrases[i];
        bool active = v.selected == i;
        tile(b, active ? turquoise : card, 17);
        for (int j = 0; j < 9; j++)
            tile({b.x + 19 + j, b.cy() - 8 + j, 1, 17 - j * 2}, active ? night : turquoise, 0);
        glyph(labels[i], b.cx() + 10, b.cy(), active ? night : white, 94);
    }
    bool busy = v.phase == Thinking || v.phase == Speaking;
    tile(edit, card, 20);
    tile(all, busy ? coral : turquoise, 20);
    glyph(art::edit, edit.cx(), edit.cy(), busy ? quiet : white, 91);
    glyph(busy ? art::stop : art::all, all.cx(), all.cy(), night, 93);
}
void avatar(uint16_t *dst, const uint16_t *src, const View &v) {
    buf = dst;
    for (int y = 0; y < height; y++) {
        int d = inset(y, height, 21);
        memcpy(dst + (faceBox.y + y) * side + faceBox.x + d, src + y * width + d, 2 * (width - 2 * d));
    }
    if (v.phase == Thinking || v.phase == Error || v.preparing || (v.continuous && v.phase == Finished)) {
        tile({faceBox.cx() - 62, 190, 124, 26}, night);
        glyph(v.phase == Error      ? art::err
              : v.preparing         ? art::next
              : v.phase == Thinking ? art::thinking
                                    : art::total,
              faceBox.cx(), 203, coral, 89);
    }
}
void keyboard(uint16_t *dst, const Editor &e) {
    buf = dst;
    std::fill_n(buf, count, night);
    glyph(art::edit, 234, 49, turquoise, 107);
    if (!e.n)
        glyph(art::prompt, 234, 101, quiet);
    for (int i = 0; i < e.n; i++) {
        int k = 0;
        while (art::keys[k] && art::keys[k] != e.text[i])
            ++k;
        if (art::keys[k])
            glyph(art::keyboard[k], 84 + (i % 16) * 20, 90 + (i / 16) * 23, white, 81);
    }
    for (int i = 0; i < 50; i++) {
        auto b = kana(i);
        tile(b, card, 7);
        glyph(art::keyboard[i], b.cx(), b.cy(), white);
    }
    const art::Mask mods[] = {art::voice, art::half, art::small, art::erase, art::clear};
    for (int i = 0; i < 5; i++) {
        auto b = modify(i);
        tile(b, card, 8);
        glyph(mods[i], b.cx(), b.cy(), i < 3 ? turquoise : coral, 77);
    }
    tile(back, card, 18);
    tile(speak, e.n ? turquoise : card, 18);
    glyph(art::back, back.cx(), back.cy(), white);
    glyph(art::speak, speak.cx(), speak.cy(), e.n ? night : quiet);
}
int key(Editor &e, int x, int y) {
    for (int i = 0; i < 50; i++)
        if (kana(i).has(x, y))
            return e.key(28 + i % 10 * 47, 110 + i / 10 * 50);
    for (int i = 0; i < 5; i++)
        if (modify(i).has(x, y))
            return e.key(50 + i * 94, 367);
    if (back.has(x, y))
        return e.key(72, 436);
    if (speak.has(x, y))
        return e.key(310, 436);
    return 0;
}
} // namespace roundui
