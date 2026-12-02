#pragma once
#include "event_parser.hpp"
#include "tokens.hpp"
#include <bit>
namespace vtt {
struct TokensSync {
  uint64_t revision = 0;
  std::vector<Token> tokens;
  uint8_t dmIcon = 0;
  TokenVisibility visibility;
};
struct TokenSelect {
  uint32_t token = 0;
};
struct TokenMove {
  uint32_t token = 0, scene = 0;
  double x = 0, y = 0;
};
inline bool validTokenMove(const TokenMove &move) {
  return move.token && move.scene && std::isfinite(move.x) &&
         std::isfinite(move.y) && move.x >= 0 && move.y >= 0 &&
         move.x <= MaxTokenCoordinate && move.y <= MaxTokenCoordinate;
}
} // namespace vtt
namespace net {
template <> struct EventCodec<vtt::TokensSync> {
  static constexpr EventType type = EventType::VTT_TOKENS;
  static bool serialize(Packet &p, const vtt::TokensSync &event) {
    if (!event.revision || !vtt::validTokens(event.tokens) ||
        event.dmIcon >= vtt::DmPortraits.size() ||
        !p.writeU64(event.revision) || !p.writeU8(7) ||
        !p.writeU16(uint16_t(event.tokens.size())) ||
        !p.writeU8(event.dmIcon) ||
        !p.writeU8((event.visibility.names ? 1 : 0) |
                   (event.visibility.health ? 2 : 0)))
      return false;
    for (const auto &t : event.tokens)
      if (!p.writeU32(t.id) || !p.writeU32(t.scene) || !p.writeU8(t.portrait) ||
          !p.writeU64(std::bit_cast<uint64_t>(t.x)) ||
          !p.writeU64(std::bit_cast<uint64_t>(t.y)) ||
          !p.writeU8(uint8_t(t.owner.size())) ||
          !p.writeBytes(
              std::span(reinterpret_cast<const uint8_t *>(t.owner.data()),
                        t.owner.size())) ||
          !p.writeU8(t.selected ? 1 : 0) ||
          !p.writeU8(uint8_t(t.name.size())) ||
          !p.writeBytes(
              std::span(reinterpret_cast<const uint8_t *>(t.name.data()),
                        t.name.size())) ||
          (event.visibility.health &&
           (!p.writeU32(t.maxHealth) || !p.writeU32(t.health))) ||
          !p.writeU8(uint8_t(t.kind)) || !p.writeU8(t.characterLinked ? 1 : 0) ||
          !p.writeU64(std::bit_cast<uint64_t>(t.lightRange)))
        return false;
    return true;
  }
  static std::optional<vtt::TokensSync> deserialize(Packet &p) {
    vtt::TokensSync event;
    uint16_t count;
    uint8_t format;
    if (!p.readU64(event.revision) || !event.revision || !p.readU8(format) ||
        (format < 2 || format > 7) || !p.readU16(count) ||
        count > vtt::MaxTokens ||
        (format >= 3 && (!p.readU8(event.dmIcon) ||
                         event.dmIcon >= vtt::DmPortraits.size())) ||
        p.remaining() < size_t(count) * 27)
      return {};
    if (format >= 6) {
      uint8_t visibility;
      if (!p.readU8(visibility) || visibility > 3)
        return {};
      event.visibility = {bool(visibility & 1), bool(visibility & 2)};
    }
    for (unsigned i = 0; i < count; ++i) {
      vtt::Token t;
      uint64_t x, y;
      if (!p.readU32(t.id) || !p.readU32(t.scene) || !p.readU8(t.portrait) ||
          !p.readU64(x) || !p.readU64(y))
        return {};
      t.x = std::bit_cast<double>(x);
      t.y = std::bit_cast<double>(y);
      uint8_t length, selected;
      if (!p.readU8(length) || length > 32)
        return {};
      t.owner.resize(length);
      if (!p.readBytes(
              std::span(reinterpret_cast<uint8_t *>(t.owner.data()), length)) ||
          !p.readU8(selected) || selected > 1)
        return {};
      t.selected = selected;
      if (format >= 4) {
        uint8_t length, kind;
        if (!p.readU8(length) || length > vtt::MaxEntityNameBytes)
          return {};
        t.name.resize(length);
        if (!p.readBytes(std::span(reinterpret_cast<uint8_t *>(t.name.data()),
                                   length)) ||
            (event.visibility.health &&
             (!p.readU32(t.maxHealth) || !p.readU32(t.health))) ||
            !p.readU8(kind) || kind > uint8_t(vtt::EntityKind::Monster))
          return {};
        t.kind = vtt::EntityKind(kind);
      }
      if (format >= 5) {
        uint8_t linked;
        if (!p.readU8(linked) || linked > 1)
          return {};
        t.characterLinked = linked;
      }
      if (format >= 7) {
        uint64_t range;
        if (!p.readU64(range)) return {};
        t.lightRange = std::bit_cast<double>(range);
      }
      event.tokens.push_back(t);
    }
    if (p.remaining() || !vtt::validTokens(event.tokens))
      return {};
    return event;
  }
};
template <> struct EventCodec<vtt::TokenSelect> {
  static constexpr EventType type = EventType::VTT_TOKEN_SELECT;
  static bool serialize(Packet &p, const vtt::TokenSelect &e) {
    return e.token && p.writeU32(e.token);
  }
  static std::optional<vtt::TokenSelect> deserialize(Packet &p) {
    vtt::TokenSelect e;
    if (!p.readU32(e.token) || !e.token || p.remaining())
      return {};
    return e;
  }
};
template <> struct EventCodec<vtt::TokenMove> {
  static constexpr EventType type = EventType::VTT_TOKEN_MOVE;
  static bool serialize(Packet &p, const vtt::TokenMove &e) {
    return vtt::validTokenMove(e) && p.writeU32(e.token) &&
           p.writeU32(e.scene) && p.writeU64(std::bit_cast<uint64_t>(e.x)) &&
           p.writeU64(std::bit_cast<uint64_t>(e.y));
  }
  static std::optional<vtt::TokenMove> deserialize(Packet &p) {
    vtt::TokenMove e;
    uint64_t x, y;
    if (!p.readU32(e.token) || !p.readU32(e.scene) || !p.readU64(x) ||
        !p.readU64(y) || p.remaining())
      return {};
    e.x = std::bit_cast<double>(x);
    e.y = std::bit_cast<double>(y);
    return vtt::validTokenMove(e) ? std::optional{e} : std::nullopt;
  }
};
} // namespace net
