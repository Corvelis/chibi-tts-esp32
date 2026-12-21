#include "../../../examples/keshin2d/stage.cpp"
#include "display.h"

// Use the shared ailog rig and Japanese glyph atlas, with a native 320x240 layout.
namespace s3 {
using namespace stage;
namespace {
uint16_t *pixels;
void rect(int x, int y, int w, int h, uint16_t color, int radius = 5) {
    for (int i = 0; i < h; i++) {
        int dy = std::max(0, radius - 1 - std::min(i, h - 1 - i));
        int d = dy ? radius - int(sqrtf(radius * radius - dy * dy)) : 0;
        std::fill_n(pixels + (y + i) * 320 + x + d, w - 2 * d, color);
    }
}
// Area average the mask, preserving the thin strokes of the kana.
void text(art::Mask m, int cx, int cy, int w, int h, uint16_t color) {
    auto src = stage::bank + m.offset;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int x = cx - w / 2 + i, y = cy - h / 2 + j;
            unsigned a = 0, n = 0;
            for (int v = j * m.h / h; v < (j + 1) * m.h / h; v++)
                for (int u = i * m.w / w; u < (i + 1) * m.w / w; u++) {
                    a += src[v * m.w + u];
                    n++;
                }
            if (!n)
                a = src[(j * m.h / h) * m.w + i * m.w / w];
            else
                a /= n;
            a = (a + 4) >> 3;
            auto &p = pixels[y * 320 + x];
            p = ((((color & 0xf81f) * a + (p & 0xf81f) * (32 - a)) >> 5) & 0xf81f) |
                ((((color & 0x7e0) * a + (p & 0x7e0) * (32 - a)) >> 5) & 0x7e0);
        }
}
void mask(art::Mask m, int x, int y, int percent, uint16_t c) {
    text(m, x, y, (m.w * percent + 50) / 100, (m.h * percent + 50) / 100, c);
}
void metric(art::Mask title, int y, int milli, bool seconds) {
    mask(title, 201, y, 78, quiet);
    char digits[12] = "-.---";
    if (milli >= 0)
        snprintf(digits, sizeof digits, "%d.%03d", std::min(milli / 1000, 99), milli % 1000);
    int x = strlen(digits) > 5 ? 239 : 248;
    for (auto c : digits) {
        if (!c)
            break;
        int k = c == '.' ? 10 : c == '-' ? 11 : c - '0';
        mask(art::digits[k], x, y + (k == 10 ? 5 : 0), 55, seconds ? white : turquoise);
        x += k == 10 ? 8 : 12;
    }
    if (seconds)
        mask(art::seconds, 310, y, 72, quiet);
}
} // namespace
Action hit(int x, int y) {
    if (x < 0 || x >= 320 || y < 0 || y >= 240)
        return Action::None;
    if (y < 36 && x >= 163)
        return x < 249 ? Action::Mode : Action::Neck;
    if (y >= 108 && y < 145 && x >= 163)
        return x < 211 ? Action::Minus : x >= 270 ? Action::Plus : Action::None;
    if (y >= 145) {
        if (x >= 241)
            return y < 189 ? Action::Edit : Action::All;
        if (x > 3 && x < 239)
            return Action(int(Action::Greet) + std::min(2, (y - 145) / 32));
    }
    return Action::None;
}
void draw(uint16_t *screen, const View &v, bool neck) {
    pixels = screen;
    std::fill_n(pixels, 320 * 240, night);
    rect(166, 2, 80, 32, turquoise);
    mask(v.distilled ? art::distilled : v.fast ? art::fast : art::full,
         199, 18, 100, night);
    for (int i = 0; i < 5; i++)
        rect(232 + i, 14 + i, 2, 9 - 2 * i, night, 0);
    // Head and switch. The chassis only moves after explicit opt-in.
    rect(250, 2, 67, 32, card);
    rect(256, 11, 18, 13, quiet, 3);
    rect(261, 25, 8, 2, quiet, 0);
    for (int x : {260, 268})
        rect(x, 15, 2, 4, night, 0);
    rect(281, 10, 30, 16, neck ? turquoise : quiet, 8);
    rect(neck ? 297 : 283, 12, 12, 12, night, 6);
    int ms = v.samples ? (v.samples + 12) / 24 : -1;
    metric(art::length, 48, ms, true);
    metric(art::elapsed, 71, v.samples ? (v.elapsed + 500) / 1000 : -1, true);
    metric(art::rtf, 94, v.samples ? (v.elapsed * 24 + v.samples / 2) / v.samples : -1, false);
    for (int x : {166, 273}) {
        rect(x, 110, 44, 32, card);
        rect(x + 13, 125, 18, 3, turquoise, 0);
        if (x > 166)
            rect(x + 20, 118, 3, 17, turquoise, 0);
    }
    int x = 241 - (v.volume == 100 ? 15 : v.volume >= 10 ? 10 : 5);
    char vol[5];
    snprintf(vol, sizeof vol, "%d", v.volume);
    for (char c : vol) {
        if (!c)
            break;
        mask(art::levels[c - '0'], x, 126, 84, white);
        x += 10;
    }
    mask(art::levels[10], x + 3, 126, 84, white);
    art::Mask lines[] = {art::hello, art::morning, art::weather};
    for (int i = 0; i < 3; i++) {
        int y = 146 + 32 * i;
        bool selected = v.selected == i;
        rect(3, y, 235, 28, selected ? turquoise : card);
        for (int j = 0; j < 7; j++)
            rect(13 + j, y + 8 + j, 1, 13 - 2 * j, selected ? night : turquoise, 0);
        mask(lines[i], 128, y + 14, 65, selected ? night : white);
    }
    bool busy = v.phase == Thinking || v.phase == Speaking;
    rect(242, 146, 75, 40, card);
    mask(art::edit, 279, 166, 76, busy ? quiet : turquoise);
    rect(242, 190, 75, 48, busy ? coral : turquoise);
    mask(busy ? art::stop : art::all, 279, 214, 85, night);
}
void keyboard(uint16_t *screen, const Editor &e) {
    pixels = screen;
    std::fill_n(pixels, 320 * 240, night);
    if (!e.n)
        mask(art::prompt, 160, 19, 85, quiet);
    for (int i = 0; i < e.n; i++) {
        int k = 0;
        while (art::keys[k] && art::keys[k] != e.text[i])
            k++;
        if (art::keys[k])
            mask(art::keyboard[k], 10 + (i % 16) * 20, 10 + (i / 16) * 18, 72, white);
    }
    for (int i = 0; i < 50; i++) {
        int x = i % 10 * 32, y = 38 + i / 10 * 27;
        rect(x + 1, y, 30, 25, card, 4);
        mask(art::keyboard[i], x + 16, y + 12, 86, white);
    }
    art::Mask mods[] = {art::voice, art::half, art::small, art::erase, art::clear};
    for (int i = 0; i < 5; i++) {
        rect(i * 64 + 1, 174, 62, 29, card);
        mask(mods[i], i * 64 + 32, 188, 80, i < 3 ? turquoise : coral);
    }
    rect(1, 206, 91, 32, card);
    rect(95, 206, 224, 32, e.n ? turquoise : card);
    mask(art::back, 46, 222, 88, white);
    mask(art::speak, 207, 222, 86, e.n ? night : quiet);
}
int key(Editor &e, int x, int y) {
    if (x < 0 || x >= 320 || y < 38 || y >= 240)
        return 0;
    if (y < 173)
        return e.key(28 + x / 32 * 47, 110 + (y - 38) / 27 * 50);
    if (y < 205)
        return e.key(50 + x / 64 * 94, 367);
    return e.key(x < 94 ? 72 : 310, 436);
}
} // namespace s3
namespace s3 {
void status(uint16_t *face, uint16_t *scratch, const stage::View &v) {
    if (v.phase != Thinking && v.phase != Error && !v.preparing && !(v.continuous && v.phase == Finished))
        return;
    pixels = scratch;
    rect(24, 119, 114, 22, night);
    mask(v.phase == Error      ? art::err
         : v.preparing         ? art::next
         : v.phase == Thinking ? art::thinking
                               : art::total,
         81, 130, 78, coral);
    for (int y = 119; y < 141; y++)
        memcpy(face + y * width + 24, pixels + y * 320 + 24, 114 * 2);
}
} // namespace s3
