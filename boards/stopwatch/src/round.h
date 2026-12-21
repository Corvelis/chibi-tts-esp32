// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "stage.h"

namespace roundui {
constexpr int side = 468;
constexpr int count = side * side;
enum class Action { None, Mode, Minus, Plus, Edit, All, Greet, Morning, Weather };
void home(uint16_t *dst, const stage::View &v);
void avatar(uint16_t *dst, const uint16_t *face, const stage::View &v);
void keyboard(uint16_t *dst, const stage::Editor &e);
Action hit(int x, int y);
int key(stage::Editor &e, int x, int y);
} // namespace roundui
