#pragma once
#include "stage.h"
namespace s3 {
enum class Action { None, Mode, Neck, Minus, Plus, Edit, All, Greet, Morning, Weather };
Action hit(int x, int y);
void draw(uint16_t *screen, const stage::View &view, bool neck);
void keyboard(uint16_t *screen, const stage::Editor &editor);
int key(stage::Editor &editor, int x, int y);
} // namespace s3
namespace s3 {
void status(uint16_t *face, uint16_t *scratch, const stage::View &v);
}
