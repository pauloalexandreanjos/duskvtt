#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vtt {
inline constexpr unsigned MaxRollDice = 20;
struct DiceTerm {
  uint8_t count = 0;
  uint16_t sides = 0;
  bool operator==(const DiceTerm &) const = default;
};
inline bool validDiceTerms(std::span<const DiceTerm> dice) {
  if (dice.empty() || dice.size() > MaxRollDice)
    return false;
  unsigned total = 0;
  for (const auto &term : dice) {
    total += term.count;
    if (!term.count || total > MaxRollDice || term.sides < 2 ||
        term.sides > 1000)
      return false;
  }
  return true;
}
// Values follow expression order: each term contributes count consecutive dice.
inline bool validDiceResults(std::span<const DiceTerm> dice,
                             std::span<const uint16_t> results) {
  if (!validDiceTerms(dice))
    return false;
  size_t index = 0;
  for (const auto &term : dice)
    for (unsigned i = 0; i < term.count; ++i) {
      if (index == results.size() || !results[index] ||
          results[index] > term.sides)
        return false;
      ++index;
    }
  return index == results.size();
}
struct DieRoll {
  uint64_t sequence = 0;
  uint16_t sides = 0,
           value = 0; // Zero only for legacy messages without values.
  bool operator==(const DieRoll &) const = default;
};
inline constexpr std::array<uint16_t, 6> AnimatedDiceSides{4, 6, 8, 10, 12, 20};
inline constexpr size_t MaxRecentDice = MaxRollDice * AnimatedDiceSides.size();
inline std::optional<size_t> animatedDiceIndex(uint16_t sides) {
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i)
    if (AnimatedDiceSides[i] == sides)
      return i;
  return {};
}
} // namespace vtt
