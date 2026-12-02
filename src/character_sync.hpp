#pragma once
#include "character_sheets.hpp"
#include "event_parser.hpp"
namespace vtt {
struct CharactersSync {
  std::string json;
};
struct CharacterValueSubmit {
  uint32_t sheet = 0, field = 0;
  std::string value;
};
struct CharacterSaveSubmit {
  uint32_t request = 0, sheet = 0;
  std::map<uint32_t, std::string> values;
};
struct CharacterSaved {
  uint32_t request = 0;
  std::string error;
};
} // namespace vtt
namespace net {
template <> struct EventCodec<vtt::CharactersSync> {
  static constexpr EventType type = EventType::VTT_CHARACTERS;
  static bool serialize(Packet &p, const vtt::CharactersSync &e) {
    return !e.json.empty() && e.json.size() <= vtt::MaxPlayersDataBytes &&
           p.writeU32(uint32_t(e.json.size())) &&
           p.writeBytes({reinterpret_cast<const uint8_t *>(e.json.data()),
                         e.json.size()});
  }
  static std::optional<vtt::CharactersSync> deserialize(Packet &p) {
    uint32_t size;
    if (!p.readU32(size) || !size || size > vtt::MaxPlayersDataBytes ||
        size != p.remaining())
      return {};
    std::string json(size, '\0');
    if (!p.readBytes({reinterpret_cast<uint8_t *>(json.data()), size}))
      return {};
    return vtt::CharactersSync{std::move(json)};
  }
};
template <> struct EventCodec<vtt::CharacterValueSubmit> {
  static constexpr EventType type = EventType::VTT_CHARACTER_VALUE;
  static bool serialize(Packet &p, const vtt::CharacterValueSubmit &e) {
    return e.sheet && e.field && e.value.size() <= 256 &&
           (e.value.empty() || validField(e.value, 256, TextEncoding::Utf8)) &&
           p.writeU32(e.sheet) && p.writeU32(e.field) &&
           p.writeU16(uint16_t(e.value.size())) &&
           p.writeBytes({reinterpret_cast<const uint8_t *>(e.value.data()),
                         e.value.size()});
  }
  static std::optional<vtt::CharacterValueSubmit> deserialize(Packet &p) {
    vtt::CharacterValueSubmit e;
    uint16_t size;
    if (!p.readU32(e.sheet) || !p.readU32(e.field) || !e.sheet || !e.field ||
        !p.readU16(size) || size > 256 || size != p.remaining())
      return {};
    e.value.resize(size);
    if (!p.readBytes({reinterpret_cast<uint8_t *>(e.value.data()), size}) ||
        (!e.value.empty() && !validField(e.value, 256, TextEncoding::Utf8)))
      return {};
    return e;
  }
};
template <> struct EventCodec<vtt::CharacterSaveSubmit> {
  static constexpr EventType type = EventType::VTT_CHARACTER_SAVE;
  static bool serialize(Packet &p, const vtt::CharacterSaveSubmit &e) {
    if (!e.request || !e.sheet || e.values.size() > 128 ||
        !p.writeU32(e.request) || !p.writeU32(e.sheet) ||
        !p.writeU16(uint16_t(e.values.size())))
      return false;
    for (const auto &[id, value] : e.values)
      if (!id || value.size() > 256 ||
          (!value.empty() && !validField(value, 256, TextEncoding::Utf8)) ||
          !p.writeU32(id) || !p.writeU16(uint16_t(value.size())) ||
          !p.writeBytes(
              {reinterpret_cast<const uint8_t *>(value.data()), value.size()}))
        return false;
    return true;
  }
  static std::optional<vtt::CharacterSaveSubmit> deserialize(Packet &p) {
    vtt::CharacterSaveSubmit e;
    uint16_t count;
    if (!p.readU32(e.request) || !p.readU32(e.sheet) || !e.request ||
        !e.sheet || !p.readU16(count) || count > 128)
      return {};
    for (unsigned i = 0; i < count; ++i) {
      uint32_t id;
      uint16_t size;
      if (!p.readU32(id) || !id || e.values.contains(id) || !p.readU16(size) ||
          size > 256 || size > p.remaining())
        return {};
      std::string value(size, '\0');
      if (!p.readBytes({reinterpret_cast<uint8_t *>(value.data()), size}) ||
          (!value.empty() && !validField(value, 256, TextEncoding::Utf8)))
        return {};
      e.values.emplace(id, std::move(value));
    }
    if (p.remaining())
      return {};
    return e;
  }
};
template <> struct EventCodec<vtt::CharacterSaved> {
  static constexpr EventType type = EventType::VTT_CHARACTER_SAVED;
  static bool serialize(Packet &p, const vtt::CharacterSaved &e) {
    return e.request && e.error.size() <= 256 && p.writeU32(e.request) &&
           p.writeU16(uint16_t(e.error.size())) &&
           p.writeBytes({reinterpret_cast<const uint8_t *>(e.error.data()),
                         e.error.size()});
  }
  static std::optional<vtt::CharacterSaved> deserialize(Packet &p) {
    vtt::CharacterSaved e;
    uint16_t size;
    if (!p.readU32(e.request) || !e.request || !p.readU16(size) || size > 256 ||
        size != p.remaining())
      return {};
    e.error.resize(size);
    if (!p.readBytes({reinterpret_cast<uint8_t *>(e.error.data()), size}) ||
        (!e.error.empty() && !validField(e.error, 256, TextEncoding::Utf8)))
      return {};
    return e;
  }
};
} // namespace net
