#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace net {

enum class EventType : uint16_t {
  LOGIN = 1,
  AUTHORIZATION = 2,
  PING = 3,
  VTT_JOIN = 10,
  VTT_WELCOME = 11,
  VTT_ROSTER = 12,
  VTT_CHAT_SUBMIT = 13,
  VTT_CHAT_MESSAGE = 14,
  VTT_REJECT = 15,
  VTT_ASSET_SYNC = 16,
  VTT_SCENE_SYNC = 17,
  VTT_CHAT_HISTORY = 18,
  VTT_CHARACTERS = 19,
  VTT_CHARACTER_VALUE = 20,
  VTT_CHARACTER_SAVE = 21,
  VTT_CHARACTER_SAVED = 22,
  VTT_TOKENS = 23,
  VTT_TOKEN_SELECT = 24,
  VTT_TOKEN_MOVE = 25,
  VTT_MUSIC = 26,
  VTT_ROLL_REQUEST = 27,
  VTT_MEASUREMENTS = 28,
  VTT_ITEMS = 29,
  VTT_ITEM_REQUEST = 30
};

// Wire format: big-endian version:u16, type:u16, payload length:u32, payload.
// Typical datagrams should stay below ~1200 bytes; ENet fragments larger reliable packets.
class Packet {
public:
  static constexpr uint16_t protocolVersion = 1;
  static constexpr size_t headerSize = 8;
  static constexpr size_t maxPayloadSize = 65535;

  explicit Packet(EventType type) {
    owned_.reserve(1024);
    owned_.resize(headerSize);
    owned_[0] = 0;
    owned_[1] = static_cast<uint8_t>(protocolVersion);
    owned_[2] = static_cast<uint8_t>(static_cast<uint16_t>(type) >> 8);
    owned_[3] = static_cast<uint8_t>(static_cast<uint16_t>(type));
  }

  // Owns a copy, so the returned packet can outlive the source bytes.
  static std::optional<Packet> fromBytes(std::span<const uint8_t> bytes) {
    if (!valid(bytes)) return std::nullopt;
    Packet packet(bytes, Borrowed{});
    packet.owned_.assign(bytes.begin(), bytes.end());
    packet.borrowed_ = {};
    return packet;
  }

  // Borrows the source; use only while the source bytes remain alive.
  static std::optional<Packet> view(std::span<const uint8_t> bytes) {
    if (!valid(bytes)) return std::nullopt;
    return Packet(bytes, Borrowed{});
  }

  std::span<const uint8_t> bytes() const {
    return borrowed_.empty() ? std::span<const uint8_t>(owned_) : borrowed_;
  }
  size_t size() const { return bytes().size(); }
  size_t capacity() const { return owned_.capacity(); }
  EventType type() const {
    auto data = bytes();
    return static_cast<EventType>((uint16_t(data[2]) << 8) | data[3]);
  }
  size_t remaining() const { return size() - readOffset_; }
  void resetRead() { readOffset_ = headerSize; }

  bool writeU8(uint8_t value) { return writeBytes(std::span(&value, 1)); }
  bool writeU16(uint16_t value) {
    const uint8_t data[2]{uint8_t(value >> 8), uint8_t(value)};
    return writeBytes(data);
  }
  bool writeU32(uint32_t value) {
    const uint8_t data[4]{uint8_t(value >> 24), uint8_t(value >> 16),
                          uint8_t(value >> 8), uint8_t(value)};
    return writeBytes(data);
  }
  bool writeU64(uint64_t value) {
    const uint8_t data[8]{uint8_t(value >> 56), uint8_t(value >> 48),
                          uint8_t(value >> 40), uint8_t(value >> 32),
                          uint8_t(value >> 24), uint8_t(value >> 16),
                          uint8_t(value >> 8), uint8_t(value)};
    return writeBytes(data);
  }
  bool writeBytes(std::span<const uint8_t> data) {
    if (!borrowed_.empty() || data.size() > maxPayloadSize - (size() - headerSize))
      return false;
    owned_.insert(owned_.end(), data.begin(), data.end());
    const uint32_t length = static_cast<uint32_t>(owned_.size() - headerSize);
    owned_[4] = uint8_t(length >> 24);
    owned_[5] = uint8_t(length >> 16);
    owned_[6] = uint8_t(length >> 8);
    owned_[7] = uint8_t(length);
    return true;
  }

  bool readU8(uint8_t &value) {
    if (remaining() < 1) return false;
    value = bytes()[readOffset_++];
    return true;
  }
  bool readU16(uint16_t &value) {
    if (remaining() < 2) return false;
    auto data = bytes();
    value = (uint16_t(data[readOffset_]) << 8) | data[readOffset_ + 1];
    readOffset_ += 2;
    return true;
  }
  bool readU32(uint32_t &value) {
    if (remaining() < 4) return false;
    value = 0;
    for (int i = 0; i < 4; ++i) value = (value << 8) | bytes()[readOffset_++];
    return true;
  }
  bool readU64(uint64_t &value) {
    if (remaining() < 8) return false;
    value = 0;
    for (int i = 0; i < 8; ++i) value = (value << 8) | bytes()[readOffset_++];
    return true;
  }
  bool readBytes(std::span<uint8_t> destination) {
    if (remaining() < destination.size()) return false;
    std::copy_n(bytes().data() + readOffset_, destination.size(), destination.data());
    readOffset_ += destination.size();
    return true;
  }

private:
  struct Borrowed {};
  Packet(std::span<const uint8_t> data, Borrowed) : borrowed_(data) {}
  static bool valid(std::span<const uint8_t> data) {
    if (data.size() < headerSize || data.size() > headerSize + maxPayloadSize)
      return false;
    const uint16_t version = (uint16_t(data[0]) << 8) | data[1];
    const uint32_t length = (uint32_t(data[4]) << 24) |
                            (uint32_t(data[5]) << 16) |
                            (uint32_t(data[6]) << 8) | data[7];
    return version == protocolVersion && length == data.size() - headerSize;
  }
  std::vector<uint8_t> owned_;
  std::span<const uint8_t> borrowed_;
  size_t readOffset_ = headerSize;
};
} // namespace net
