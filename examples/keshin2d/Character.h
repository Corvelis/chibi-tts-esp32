#pragma once
#include <cstdint>

namespace keshin2d {
// The demo retains the original rig's numeric ID.
enum class Character : uint8_t { ailog = 1 };
struct CharacterInfo {
    const char *id, *label;
    uint16_t background;
};
inline constexpr Character kDefaultCharacter = Character::ailog;
inline constexpr CharacterInfo characterInfo(Character) {
    return {"ailog", "あいろぐちゃん", 0xff9d};
}
} // namespace keshin2d
