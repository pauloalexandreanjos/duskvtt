#pragma once

#include "packet.hpp"

#include <array>
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace net {

template <size_t Maximum> struct FixedText {
  std::array<char, Maximum> data{};
  uint16_t length = 0;
  FixedText() = default;
  FixedText(std::string_view value) {
    length = static_cast<uint16_t>(std::min(value.size(), size_t(UINT16_MAX)));
    std::copy_n(value.data(), std::min(value.size(), Maximum), data.data());
  }
  FixedText(const char *value) : FixedText(std::string_view(value)) {}
  FixedText(const std::string &value) : FixedText(std::string_view(value)) {}
  std::string_view view() const {
    return {data.data(), std::min(size_t(length), Maximum)};
  }
  bool operator==(const FixedText &other) const {
    return length == other.length && view() == other.view();
  }
};

struct LoginEvent {
  FixedText<32> username;
  FixedText<128> password;
  bool operator==(const LoginEvent &) const = default;
};

struct AuthorizationEvent {
  FixedText<256> token;
  bool operator==(const AuthorizationEvent &) const = default;
};

// Specialize this for each new event. No existing codec needs to change.
template <typename T> struct EventCodec;

enum class TextEncoding { PrintableAscii, Utf8 };

inline bool validField(std::string_view value, size_t maximum,
                       TextEncoding encoding = TextEncoding::PrintableAscii) {
  if (value.empty() || value.size() > maximum)
    return false;
  for (size_t i = 0; i < value.size();) {
    const auto first = static_cast<unsigned char>(value[i++]);
    if (encoding == TextEncoding::PrintableAscii) {
      if (first < 0x20 || first > 0x7e)
        return false;
      continue;
    }
    uint32_t codepoint = first;
    size_t trailing = 0;
    uint32_t minimum = 0;
    if (first >= 0xc2 && first <= 0xdf) {
      codepoint = first & 0x1f;
      trailing = 1;
      minimum = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
      codepoint = first & 0x0f;
      trailing = 2;
      minimum = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
      codepoint = first & 0x07;
      trailing = 3;
      minimum = 0x10000;
    } else if (first >= 0x80) {
      return false;
    }
    if (value.size() - i < trailing)
      return false;
    for (size_t n = 0; n < trailing; ++n) {
      const auto byte = static_cast<unsigned char>(value[i++]);
      if ((byte & 0xc0) != 0x80)
        return false;
      codepoint = (codepoint << 6) | (byte & 0x3f);
    }
    // Reject overlong sequences, surrogates, out-of-range scalars and controls.
    if (codepoint < minimum || codepoint > 0x10ffff ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) || codepoint < 0x20 ||
        (codepoint >= 0x7f && codepoint <= 0x9f))
      return false;
  }
  return true;
}

inline bool writeField(Packet &packet, std::string_view value, size_t maximum,
                       TextEncoding encoding = TextEncoding::PrintableAscii) {
  if (!validField(value, maximum, encoding))
    return false;
  return packet.writeU16(static_cast<uint16_t>(value.size())) &&
         packet.writeBytes(std::span(
             reinterpret_cast<const uint8_t *>(value.data()), value.size()));
}

template <size_t Maximum>
bool writeField(Packet &packet, const FixedText<Maximum> &field,
                TextEncoding encoding = TextEncoding::PrintableAscii) {
  return field.length <= Maximum &&
         writeField(packet, field.view(), Maximum, encoding);
}

template <size_t Maximum>
std::optional<FixedText<Maximum>>
readField(Packet &packet,
          TextEncoding encoding = TextEncoding::PrintableAscii) {
  uint16_t size = 0;
  if (!packet.readU16(size) || size == 0 || size > Maximum ||
      packet.remaining() < size)
    return std::nullopt;
  FixedText<Maximum> value;
  value.length = size;
  if (!packet.readBytes(
          std::span(reinterpret_cast<uint8_t *>(value.data.data()), size)) ||
      !validField(value.view(), Maximum, encoding))
    return std::nullopt;
  return value;
}

template <> struct EventCodec<LoginEvent> {
  static constexpr EventType type = EventType::LOGIN;
  static bool serialize(Packet &packet, const LoginEvent &event) {
    return writeField(packet, event.username) &&
           writeField(packet, event.password);
  }
  static std::optional<LoginEvent> deserialize(Packet &packet) {
    auto username = readField<32>(packet);
    if (!username)
      return std::nullopt;
    auto password = readField<128>(packet);
    if (!password)
      return std::nullopt;
    return LoginEvent{std::move(*username), std::move(*password)};
  }
};

template <> struct EventCodec<AuthorizationEvent> {
  static constexpr EventType type = EventType::AUTHORIZATION;
  static bool serialize(Packet &packet, const AuthorizationEvent &event) {
    return writeField(packet, event.token);
  }
  static std::optional<AuthorizationEvent> deserialize(Packet &packet) {
    auto token = readField<256>(packet);
    if (!token) return std::nullopt;
    return AuthorizationEvent{std::move(*token)};
  }
};

class EventParser {
public:
  template <typename T> std::optional<Packet> serialize(const T &event) const {
    Packet packet(EventCodec<T>::type);
    if (!EventCodec<T>::serialize(packet, event)) return std::nullopt;
    return packet;
  }

  template <typename T> std::optional<T> parse(Packet &packet) const {
    if (packet.type() != EventCodec<T>::type) return std::nullopt;
    packet.resetRead();
    auto event = EventCodec<T>::deserialize(packet);
    if (!event || packet.remaining() != 0) return std::nullopt;
    return event;
  }
};
} // namespace net
