#pragma once

#include "dice_types.hpp"
#include <algorithm>
#include <string>
#include <utility>

namespace vtt {
class DiceSelection {
public:
  static constexpr unsigned MaxPerDie = 20;
  const auto &counts() const { return counts_; }
  bool empty() const {
    return std::all_of(counts_.begin(), counts_.end(),
                       [](unsigned count) { return count == 0; });
  }
  bool adjust(size_t index, int delta) {
    if (index >= counts_.size()) return false;
    const auto count = static_cast<uint8_t>(
        std::clamp<int64_t>(int64_t(counts_[index]) + delta, 0, MaxPerDie));
    if (count == counts_[index]) return false;
    counts_[index] = count;
    return true;
  }
  void clear() { counts_.fill(0); }
  // Keep each request within the existing chat command and wire limits.
  std::vector<std::string> commands() const {
    std::vector<std::string> result;
    std::string batch;
    unsigned total = 0;
    for (size_t i = 0; i < counts_.size(); ++i) {
      unsigned remaining = counts_[i];
      while (remaining) {
        const unsigned count = std::min(remaining, MaxRollDice - total);
        batch += total ? " + " : "/roll ";
        batch += std::to_string(count) + "d" + std::to_string(AnimatedDiceSides[i]);
        total += count;
        remaining -= count;
        if (total == MaxRollDice) {
          result.push_back(std::move(batch));
          batch.clear();
          total = 0;
        }
      }
    }
    if (total) result.push_back(std::move(batch));
    return result;
  }

private:
  std::array<uint8_t, AnimatedDiceSides.size()> counts_{};
};
} // namespace vtt
