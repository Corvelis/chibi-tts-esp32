// SPDX-License-Identifier: Apache-2.0
#include "round.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace roundui;
using namespace stage;

static void checkCircle(const std::vector<uint16_t> &frame) {
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            int dx = x - side / 2, dy = y - side / 2;
            if (dx * dx + dy * dy > 233 * 233)
                assert(frame[y * side + x] == frame[0]);
        }
}

int main() {
    std::ifstream source("work/stage.lzma", std::ios::binary);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(source), {}};
    assert(!data.empty() && stage::init(data.data()));
    std::vector<uint16_t> frame(roundui::count), face(width * height);
    View v;
    for (int mode = 0; mode < 3; ++mode) {
        v.distilled = mode == 0;
        v.fast = mode != 2;
        v.volume = mode * 50;
        for (auto phase : {Idle, Thinking, Speaking, Finished, Error}) {
            v.phase = phase;
            v.selected = phase == Idle ? -1 : mode;
            v.samples = phase == Idle ? 0 : 56064;
            v.elapsed = v.samples ? 700220 : 0;
            v.continuous = phase == Finished;
            v.preparing = phase == Speaking;
            home(frame.data(), v);
            portrait(face.data(), 0, phase, v.selected, 0, 0, 0);
            avatar(frame.data(), face.data(), v);
            checkCircle(frame);
        }
    }
    for (int k = 0; k < 3; ++k)
        assert(roundui::hit(234, 254 + 51 * k) == Action(int(Action::Greet) + k));
    assert(roundui::hit(156, 402) == Action::Edit && roundui::hit(308, 405) == Action::All);
    assert(roundui::hit(234, 47) == Action::Mode);
    assert(roundui::hit(255, 200) == Action::Minus && roundui::hit(394, 200) == Action::Plus);
    assert(roundui::hit(0, 0) == Action::None);
    Editor e;
    keyboard(frame.data(), e);
    checkCircle(frame);
    for (int i = 0; i < 50; i++) {
        e.n = 0;
        key(e, 63 + i % 10 * 38, 157 + i / 10 * 39);
        assert(e.n == 1);
    }
    assert(key(e, 285, 404) == 1 && key(e, 170, 402) == -1);
    for (int i = 0; i < 33; ++i)
        key(e, 63, 157);
    assert(e.n == 31);
    keyboard(frame.data(), e);
    checkCircle(frame);
    key(e, 285, 351);
    assert(e.n == 30);
    key(e, 350, 351);
    assert(e.n == 0);
    puts("StopWatch layout and touch OK");
}
