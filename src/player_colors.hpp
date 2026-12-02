#pragma once

#include <array>
#include <cstdint>

namespace vtt {
struct PlayerColor {
  uint8_t red, green, blue;
  bool operator==(const PlayerColor &) const = default;
};

inline constexpr PlayerColor DMColor{190, 135, 245}; // Purple, reserved for ID 0.
inline constexpr std::array<PlayerColor, 8> PlayerColors{{
    {255, 140, 130}, // Coral
    {255, 180, 100}, // Orange
    {245, 225, 130}, // Yellow
    {185, 230, 125}, // Lime
    {125, 220, 165}, // Green
    {95, 205, 190},  // Teal
    {125, 200, 250}, // Sky blue
    {140, 170, 255}, // Blue
}};

// IDs are assigned by the server at login. Cycling the fixed palette avoids
// RNG and extra wire fields, and preserves departed players' chat colors.
constexpr PlayerColor colorForPlayer(uint64_t id) {
  return id == 0 ? DMColor : PlayerColors[(id - 1) % PlayerColors.size()];
}
} // namespace vtt
