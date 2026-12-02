#include "vtt_session.hpp"
#include <algorithm>
#include <cctype>
#include <set>

namespace vtt {
std::vector<std::string> rollRequestOptions(const PlayersData &data) {
  std::vector<std::string> result{"Initiative", "Perception"};
  const auto folded = [](std::string text) {
    for (auto &c : text)
      c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
  };
  std::set<std::string> names{"initiative", "perception"};
  for (const auto &sheet : data.sheets)
    for (const auto &attribute : sheet.attributes)
      if (names.insert(folded(attribute.name)).second)
        result.push_back(attribute.name);
  return result;
}

bool Session::requestRoll(std::string_view label,
                          std::span<const uint64_t> recipients) {
  if (mode_ != Mode::DM || connection_ != Connection::Hosting)
    return fail("Only the hosting GM can request rolls.");
  const auto options = rollRequestOptions(characters());
  if (std::find(options.begin(), options.end(), label) == options.end())
    return fail(
        "Choose initiative, perception or a character sheet attribute.");
  if (recipients.empty())
    return fail("Select at least one player.");
  std::set<uint64_t> ids(recipients.begin(), recipients.end());
  for (const auto id : ids)
    if (!id || !peers_.contains(id) ||
        std::none_of(players_.begin(), players_.end(),
                     [id](const auto &player) { return player.id == id; }))
      return fail("A selected player is no longer online.");
  const RollRequest request{++sentRollRequest_, std::string(label)};
  for (const auto id : ids)
    if (!send(peers_.at(id), request))
      return fail("Could not send the roll request. Try again.");
  error_.clear();
  ++revision_;
  return true;
}

bool Session::cancelRollRequests() {
  if (mode_ != Mode::DM || connection_ != Connection::Hosting)
    return fail("Only the hosting GM can cancel roll requests.");
  const RollRequest cancel{++sentRollRequest_, {}};
  bool sent = true;
  for (const auto &player : players_)
    if (player.id && peers_.contains(player.id))
      sent = send(peers_.at(player.id), cancel) && sent;
  if (!sent)
    return fail("Could not cancel all roll requests. Try again.");
  error_.clear();
  ++revision_;
  return true;
}
} // namespace vtt
