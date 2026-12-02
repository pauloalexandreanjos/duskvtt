#pragma once

#include "dice_types.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>

namespace vtt {
struct ChatCommandResult {
  bool success;
  std::string text;
  std::vector<DiceTerm> dice;
  std::vector<uint16_t> results;
};

// Commands use the same chat submission path as ordinary messages. Only the
// host executes them; clients can validate syntax without generating results.
class ChatCommands {
public:
  ChatCommands() : random_(std::random_device{}()) {}
  explicit ChatCommands(uint32_t seed) : random_(seed) {}
  static std::optional<std::string> validate(std::string_view text);
  ChatCommandResult execute(std::string_view text);

private:
  std::mt19937 random_;
};
} // namespace vtt
