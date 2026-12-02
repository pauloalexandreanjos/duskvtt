#include "chat_commands.hpp"

#include <charconv>

namespace vtt {
namespace {
constexpr std::string_view RollUsage =
    "Usage: /roll NdM [+ NdM ...] (1-20 dice total, 2-1000 sides). Example: "
    "/roll 2d4 + 1d6.";
enum class Command { Message, Roll, Invalid };
struct ParsedCommand {
  Command command = Command::Message;
  std::vector<DiceTerm> dice;
  std::string_view error;
};
std::string_view trimSpaces(std::string_view text) {
  const auto start = text.find_first_not_of(' ');
  if (start == std::string_view::npos)
    return {};
  return text.substr(start, text.find_last_not_of(' ') - start + 1);
}
bool parseNumber(std::string_view text, unsigned &value) {
  if (text.empty())
    return false;
  const auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc{} && end == text.data() + text.size();
}
ParsedCommand parse(std::string_view text) {
  text = trimSpaces(text);
  if (!text.starts_with('/'))
    return {};
  const auto separator = text.find(' ');
  const auto name = text.substr(0, separator);
  // Add new command names and argument parsers here. UI and networking keep
  // using ChatSubmit regardless of the command being executed.
  if (name != "/roll")
    return {Command::Invalid,
            {},
            "Unknown chat command. Available command: /roll NdM [+ NdM ...]."};
  if (separator == std::string_view::npos)
    return {Command::Invalid, {}, RollUsage};
  auto expression = text.substr(separator + 1);
  std::vector<DiceTerm> dice;
  unsigned total = 0;
  for (;;) {
    const auto plus = expression.find('+');
    const auto term = trimSpaces(expression.substr(0, plus));
    const auto d = term.find_first_of("dD");
    unsigned count = 0, sides = 0;
    if (d == std::string_view::npos || !parseNumber(term.substr(0, d), count) ||
        !parseNumber(term.substr(d + 1), sides) || count < 1 ||
        count > MaxRollDice || total + count > MaxRollDice || sides < 2 ||
        sides > 1000)
      return {Command::Invalid, {}, RollUsage};
    total += count;
    dice.push_back({static_cast<uint8_t>(count), static_cast<uint16_t>(sides)});
    if (plus == std::string_view::npos)
      break;
    expression.remove_prefix(plus + 1);
  }
  return {Command::Roll, std::move(dice), {}};
}
} // namespace

std::optional<std::string> ChatCommands::validate(std::string_view text) {
  const auto command = parse(text);
  if (command.command == Command::Invalid)
    return std::string(command.error);
  return {};
}

ChatCommandResult ChatCommands::execute(std::string_view text) {
  const auto command = parse(text);
  if (command.command == Command::Invalid)
    return {false, std::string(command.error)};
  if (command.command == Command::Message)
    return {true, std::string(text)};
  unsigned total = 0;
  std::string expression;
  std::vector<uint16_t> results;
  for (const auto &term : command.dice) {
    std::uniform_int_distribution<unsigned> die(1, term.sides);
    for (unsigned i = 0; i < term.count; ++i) {
      const auto value = die(random_);
      results.push_back(static_cast<uint16_t>(value));
      total += value;
    }
    if (!expression.empty())
      expression += " + ";
    expression += std::to_string(term.count) + "D" + std::to_string(term.sides);
  }
  return {true, "rolled " + std::to_string(total) + " (" + expression + ")",
          command.dice, std::move(results)};
}
} // namespace vtt
