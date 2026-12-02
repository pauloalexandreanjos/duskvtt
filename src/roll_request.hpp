#pragma once
#include "character_sheets.hpp"
#include "event_parser.hpp"

namespace vtt {
// Empty label clears an outstanding request. Both operations share one ordered
// reliable event stream so a cancellation cannot overtake a newer request.
struct RollRequest {
  uint64_t revision = 0;
  std::string label;
};
std::vector<std::string> rollRequestOptions(const PlayersData &);
} // namespace vtt

namespace net {
template <> struct EventCodec<vtt::RollRequest> {
  static constexpr EventType type = EventType::VTT_ROLL_REQUEST;
  static bool serialize(Packet &p, const vtt::RollRequest &e) {
    return e.revision && p.writeU64(e.revision) &&
           p.writeU8(e.label.empty() ? 0 : 1) &&
           (e.label.empty() || writeField(p, e.label, 64, TextEncoding::Utf8));
  }
  static std::optional<vtt::RollRequest> deserialize(Packet &p) {
    vtt::RollRequest e;
    uint8_t present;
    if (!p.readU64(e.revision) || !e.revision || !p.readU8(present) ||
        present > 1)
      return {};
    if (present) {
      auto label = readField<64>(p, TextEncoding::Utf8);
      if (!label)
        return {};
      e.label = label->view();
    }
    return e;
  }
};
} // namespace net
