// Keshin2D stage shared by the CoreP4X and the host preview.
#include "stage.h"
#include "assets.h"
#include "RigRenderer.h"
#include "lzma/LzmaDec.h"
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdio>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif
namespace stage {
using namespace keshin2d;
namespace {
uint8_t *bank, *stencil;
RigScene models[1];
constexpr uint16_t rgb(unsigned c) { return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31); }
constexpr uint16_t night = rgb(0x101a30), card = rgb(0x22314b), turquoise = rgb(0x74edce),
                   white = rgb(0xf4f8ff), quiet = rgb(0xbacde6), coral = rgb(0xffae83);
uint16_t *fb;
constexpr int modeLeft = 294, modeWidth = 60;
constexpr Tap modes[] = {Distilled, Fast, Full};
void box(int x, int y, int w, int h, int radius, uint16_t c) {
    for (int j = 0; j < h; j++) {
        int d = std::max(0, radius - 1 - std::min(j, h - 1 - j));
        int inset = d ? radius - int(sqrtf(float(radius * radius - d * d))) : 0;
        std::fill_n(fb + 480 * (j + y) + x + inset, w - 2 * inset, c);
    }
}
void label(art::Mask m, int x, int cy, uint16_t c) {
    const uint8_t *a = bank + m.offset;
    for (int j = 0; j < m.h; j++) {
        auto line = fb + 480 * (cy - m.h / 2 + j) + x;
        for (int i = 0; i < m.w; i++) {
            int alpha = (*a++ + 4) >> 3;
            if (!alpha)
                continue;
            auto p = line[i];
            line[i] = ((((c & 0xf81f) * alpha + (p & 0xf81f) * (32 - alpha)) >> 5) & 0xf81f) |
                      ((((c & 0x7e0) * alpha + (p & 0x7e0) * (32 - alpha)) >> 5) & 0x7e0);
        }
    }
}
void center(art::Mask m, int x, int y, uint16_t color) { label(m, x - m.w / 2, y, color); }
void number(double value, int y, bool seconds, uint16_t color) {
    char text[16] = "--";
    if (value >= 0)
        snprintf(text, sizeof text, "%.3f", std::min(value, 99.999));
    int x = 311;
    for (char *p = text; *p; p++) {
        int i = *p == '.' ? 10 : *p == '-' ? 11 : *p - '0';
        label(art::digits[i], x, y + (i == 10 ? 9 : 0), color);
        x += i < 10 ? 22 : art::digits[i].w + 1;
    }
    if (seconds)
        label(art::seconds, x + 5, y + 3, quiet);
}
void playIcon(int x, int y, int size, uint16_t c) {
    for (int j = -size; j <= size; j++)
        std::fill_n(fb + (y + j) * 480 + x, 1 + (size - std::abs(j)) * 4 / 3, c);
}
} // namespace
Tap hit(int x, int y) {
    if (x < 0 || x >= 480 || y < 0 || y >= 480)
        return None;
    if (x >= 8 && x < 280 && y >= 262 && y < 306)
        return Edit;
    if (x >= modeLeft + (CHIBI_DISTILL ? 0 : modeWidth) && x < modeLeft + 3 * modeWidth && y >= 10 && y < 56)
        return modes[(x - modeLeft) / modeWidth];
    if (y >= 218 && y < 266) {
        if (x >= 300 && x < 350)
            return Quieter;
        if (x >= 418 && x < 468)
            return Louder;
    }
    if (y >= 314 && y < 472) {
        if (x >= 388 && x < 472)
            return All;
        if (x >= 8 && x < 380 && (y - 314) % 55 < 48)
            return Tap(Hello + (y - 314) / 55);
    }
    return None;
}
bool init(const uint8_t *lzma) {
#ifdef ESP_PLATFORM
    bank = static_cast<uint8_t *>(heap_caps_malloc(art::size, MALLOC_CAP_SPIRAM));
    stencil = static_cast<uint8_t *>(heap_caps_malloc(width * height, MALLOC_CAP_SPIRAM));
#else
    bank = new uint8_t[art::size];
    stencil = new uint8_t[width * height];
#endif
    if (!bank || !stencil)
        return false;
    const ISzAlloc alloc{[](ISzAllocPtr, size_t n) { return std::malloc(n); },
                         [](ISzAllocPtr, void *p) { free(p); }};
    SizeT size = art::size, compressed = art::packed - 13;
    ELzmaStatus status;
    int code = LzmaDecode(bank, &size, lzma + 13, &compressed, lzma, 5, LZMA_FINISH_END, &status, &alloc);
    if (code != SZ_OK || status != LZMA_STATUS_FINISHED_WITH_MARK || size != art::size)
        return false;
    for (int i = 0; i < 1; i++) {
        const auto &rig = art::rigs[i];
        if (!models[i].begin(bank + rig.offset, rig.size, 22) ||
            models[i].featureBytes() != size_t(rig.stride))
            return false;
    }
    return true;
}
void volumePanel(uint16_t *screen, int percent) {
    fb = screen;
    box(300, 218, 168, 48, 0, night);
    for (int x : {300, 418}) {
        box(x, 218, 50, 48, 12, card);
        auto color = (x == 300 ? percent == 0 : percent == 100) ? quiet : turquoise;
        box(x + 14, 240, 22, 4, 1, color);
        if (x == 418)
            box(x + 23, 231, 4, 22, 1, color);
    }
    center(art::volume, 384, 230, quiet);
    if (!percent) {
        center(art::mute, 384, 252, coral);
        return;
    }
    char value[5];
    snprintf(value, sizeof value, "%d", percent);
    int count = std::strlen(value);
    int x = 384 - (count * 12 + art::levels[10].w) / 2;
    for (int i = 0; i < count; i++)
        label(art::levels[value[i] - '0'], x + 12 * i, 252, white);
    label(art::levels[10], x + 12 * count, 252, white);
}
void panel(uint16_t *screen, const View &v) {
    fb = screen;
    box(288, 0, 192, 480, 0, night);
    box(0, 256, 288, 224, 0, night);
    box(8, 262, 272, 44, 12, card);
    center(art::edit, 144, 284, turquoise);
    playIcon(228, 284, 7, turquoise);
    box(modeLeft, 10, 3 * modeWidth, 46, 13, card);
    const Tap active = v.distilled ? Distilled : v.fast ? Fast : Full;
    constexpr art::Mask labels[] = {art::distilled, art::fast, art::full};
    for (int i = CHIBI_DISTILL ? 0 : 1; i < 3; ++i) {
        const int left = modeLeft + i * modeWidth;
        const bool selected = modes[i] == active;
        if (selected)
            box(left + 2, 13, modeWidth - 4, 40, 10, turquoise);
        center(labels[i], left + modeWidth / 2, 33, selected ? night : quiet);
    }
    label(art::length, 312, 71, quiet);
    label(art::elapsed, 312, 123, quiet);
    label(art::rtf, 312, 175, quiet);
    if (v.continuous && v.samples)
        label(art::total, 426, 71, coral);
    number(v.samples ? v.samples / 24000. : -1, 95, true, white);
    number(v.samples ? v.elapsed / 1e6 : -1, 147, true, white);
    number(v.samples ? v.elapsed * .024 / v.samples : -1, 199, false, turquoise);
    volumePanel(screen, v.volume);
    auto status = v.phase == Error      ? art::err
                  : v.phase == Finished ? art::done
                  : v.phase == Thinking ? art::thinking
                  : v.phase == Speaking ? (v.preparing ? art::next : art::talk)
                                        : art::ready;
    center(status, 384, 284, v.phase == Idle ? quiet : coral);
    art::Mask lines[] = {art::hello, art::morning, art::weather};
    for (int i = 0; i < 3; i++) {
        int y = 314 + i * 55;
        bool active = v.selected == i;
        box(8, y, 372, 48, 12, active ? turquoise : card);
        playIcon(26, y + 24, 9, active ? night : turquoise);
        label(lines[i], 56, y + 24, active ? night : white);
    }
    bool stop = v.phase == Speaking || v.phase == Thinking;
    box(388, 314, 84, 158, 13, stop ? coral : turquoise);
    if (stop)
        box(419, 357, 22, 22, 4, night);
    else {
        playIcon(413, 368, 12, night);
        playIcon(430, 368, 12, night);
    }
    center(stop ? art::stop : art::all, 430, 411, night);
}
unsigned lips(const chibi::Result &r, int ms) {
    if (ms < 0 || ms * 24 >= r.samples)
        return 0;
    return r.mouth[ms * 24 / chibi::Hop];
}
Patch portrait(uint16_t *dst, int who, Phase phase, int phrase, int ms, int duration, unsigned mouth,
               bool mouthOnly) {
    float t = ms * .001f;
    RigPose p;
    int blink = ms % 3410;
    unsigned expression = 0;
    p.yaw = int(38 * sinf(1.7f * t));
    p.pitch = int(18 * sinf(t * 2.6f));
    p.roll = .026f * sinf(1.65f * t);
    p.lift = -1.8f * sinf(2.6f * t);
    p.eyes = blink >= 2640 && blink < 2970 ? 8 : 7;
    if (blink >= 1780 && blink < 1940)
        p.eyes = 18 - std::min(3, abs(blink - 1860) / 21);
    if (phase == Thinking) {
        float a = sinf(3.14159265f * ms / (poses * 50));
        p.yaw = int(-102 * a);
        p.pitch = int(-74 * a);
        p.roll = -.095f * a;
        p.lift = -3 * a;
        p.eyes = ms < 100 ? 7 : ms < 540 ? 1 : 7;
        if (ms >= 200 && ms < 300)
            p.eyes = 18;
        expression = 1;
    } else if (phase == Speaking) {
        float end = std::clamp((duration - ms) * .005f, 0.f, 1.f);
        float strength = std::min(1.f, ms * .006f) * end;
        float b = sinf(t * 6.8f);
        p.yaw = int((phrase == 1 ? 84 : 57) * sinf(3.8f * t) * strength);
        p.pitch = int((47 * b - 23 * sinf(t * 10)) * strength);
        p.roll = (phrase == 2 ? -.09f : .08f) * sinf(3.4f * t) * strength;
        p.lift = -(phrase == 1 ? 6 : 3) * b * strength;
        p.mouth = mouth;
        p.eyes = (ms > 730 && ms < 850) ? 18 - std::min(3, abs(ms - 790) / 16) : 7;
        expression = phrase == 1 ? 3 : 1;
    } else if (phase == Finished && ms < 720) {
        expression = ms < 450 ? 2 : 1;
        p.pitch = int(75 * sinf(3.14159265f * ms / 720));
    }
    const auto &a = art::rigs[0];
    Rect area{0, 0, width, height};
    auto transform = RigTransform::fit({0, 0, 224, 208}, area);
    auto clip = mouthOnly ? featureDamage(models[0], area, p, false, true, transform) : area;
    drawRig(models[0], area, clip, dst, stencil, reinterpret_cast<uint16_t *>(bank + a.features[expression]),
            art::expressions[expression], 0, p, 0, rgb(0xffe6d2), transform, {}, {}, Rgb565Order::Native);
    return {clip.x, clip.y, clip.w, clip.h};
}
} // namespace stage

namespace stage {
void Editor::draw(uint16_t *dst) const {
    fb = dst;
    box(0, 0, 480, 480, 0, night);
    box(6, 6, 468, 78, 12, card);
    if (!n)
        center(art::prompt, 240, 45, quiet);
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (art::keys[k] && art::keys[k] != text[i])
            k++;
        if (art::keys[k])
            center(art::keyboard[k], 25 + i % 16 * 28, 27 + i / 16 * 35, white);
    }
    for (int i = 0; i < 50; i++) {
        int x = i % 10 * 47 + 5, y = i / 10 * 50 + 90;
        box(x, y, 44, 46, 8, card);
        center(art::keyboard[i], x + 22, y + 23, white);
    }
    art::Mask mods[] = {art::voice, art::half, art::small, art::erase, art::clear};
    for (int i = 0; i < 5; i++) {
        box(5 + i * 94, 342, 91, 51, 10, card);
        center(mods[i], 50 + i * 94, 367, i < 3 ? turquoise : coral);
    }
    box(5, 401, 135, 71, 13, card);
    center(art::back, 72, 436, white);
    box(147, 401, 325, 71, 13, n ? turquoise : card);
    center(art::speak, 310, 436, n ? night : quiet);
    playIcon(250, 436, 9, n ? night : quiet);
}
int Editor::key(int x, int y) {
    if (x < 5 || x >= 475 || y < 90 || y >= 472)
        return 0;
    if (y < 340) {
        if (n < 31)
            text[n++] = art::keys[((y - 90) / 50) * 10 + (x - 5) / 47];
    } else if (y >= 342 && y < 393 && n) {
        int i = (x - 5) / 94;
        if (i == 3)
            --n;
        else if (i == 4)
            n = 0;
        else {
            const char32_t *a[] = {U"かきくけこさしすせそたちつてとはひふへほう？", U"はひふへほ",
                                   U"あいうえおつやゆよ"};
            const char32_t *b[] = {U"がぎぐげござじずぜぞだぢづでどばびぶべぼゔ！", U"ぱぴぷぺぽ",
                                   U"ぁぃぅぇぉっゃゅょ"};
            for (int j = 0; a[i][j]; j++) {
                auto &c = text[n - 1];
                if (c == a[i][j]) {
                    c = b[i][j];
                    break;
                }
                if (c == b[i][j]) {
                    c = a[i][j];
                    break;
                }
            }
        }
    } else if (y >= 401) {
        if (x < 140)
            return -1;
        if (x >= 147 && n)
            return 1;
    }
    return 0;
}
void Editor::utf8(char *dst) const {
    for (int i = 0; i < n; i++) {
        auto c = text[i];
        *dst++ = 0xe0 | (c >> 12);
        *dst++ = 0x80 | ((c >> 6) & 63);
        *dst++ = 0x80 | (c & 63);
    }
    *dst = 0;
}
} // namespace stage
