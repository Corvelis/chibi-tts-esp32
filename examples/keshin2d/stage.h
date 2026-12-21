#pragma once
#include "tts.h"
#include <cstdint>
namespace stage {
#ifdef CHIBI_MAPPED
constexpr int width = 162, height = 144, poses = 14;
#else
constexpr int width = 288, height = 256, poses = 14;
#endif
// Only the first two lines of a sequence overlap with synthesis.
constexpr int steps = 16, stepMs = 65;
struct Patch {
    int x, y, w, h;
};
enum Phase { Idle, Thinking, Speaking, Finished, Error };
enum Tap { None, Edit, Distilled, Fast, Full, Quieter, Louder, All, Hello, Morning, Weather };
struct View {
    int who = 0;
    int volume = 41;
    bool distilled = false, fast = false, continuous = false, preparing = false;
    int selected = -1, samples = 0;
    int64_t elapsed = 0;
    Phase phase = Idle;
};
constexpr int rawVolume(int percent) { return (percent * 255 + 50) / 100; }
constexpr int stepVolume(int percent, Tap action) {
    if (action == Quieter)
        return percent <= 5 ? 0 : (percent - 1) / 5 * 5;
    if (action == Louder)
        return percent >= 95 ? 100 : (percent / 5 + 1) * 5;
    return percent;
}
void volumePanel(uint16_t *screen, int percent);
struct Editor {
    char32_t text[32]{};
    int n = 0;
    void draw(uint16_t *dst) const;
    int key(int x, int y);
    void utf8(char *dst) const;
};
Tap hit(int x, int y);
bool init(const uint8_t *lzma);
void panel(uint16_t *screen, const View &view);
Patch portrait(uint16_t *dst, int who, Phase phase, int phrase, int ms, int duration, unsigned mouth,
               bool mouthOnly = false);
unsigned lips(const chibi::Result &result, int ms);
} // namespace stage
