#pragma once

#include "event_parser.hpp"

namespace net {
// New event example: only this type, its codec, and the EventManager type list
// are needed. LoginEvent and AuthorizationEvent do not change.
struct PingEvent { uint32_t sequence = 0; };

template <> struct EventCodec<PingEvent> {
  static constexpr EventType type = EventType::PING;
  static bool serialize(Packet &packet, const PingEvent &event) {
    return packet.writeU32(event.sequence);
  }
  static std::optional<PingEvent> deserialize(Packet &packet) {
    uint32_t sequence = 0;
    if (!packet.readU32(sequence)) return std::nullopt;
    return PingEvent{sequence};
  }
};
} // namespace net
