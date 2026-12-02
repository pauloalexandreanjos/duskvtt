#pragma once
#include "event_parser.hpp"
#include "items.hpp"
#include <bit>
namespace vtt {
struct ItemsSync {
  uint64_t revision = 1;
  std::vector<Item> items;
};
enum class ItemOperation : uint8_t { Move, Pickup, Drop };
struct ItemRequest {
  uint32_t item = 0, scene = 0;
  ItemOperation operation = ItemOperation::Move;
  double x = 0, y = 0;
};
inline bool validItemRequest(const ItemRequest &e) {
  return e.item && e.scene && uint8_t(e.operation) <= 2 && std::isfinite(e.x) &&
         std::isfinite(e.y) && e.x >= 0 && e.y >= 0 && e.x <= 1000000 &&
         e.y <= 1000000;
}
} // namespace vtt
namespace net {
template <> struct EventCodec<vtt::ItemsSync> {
  static constexpr EventType type = EventType::VTT_ITEMS;
  static bool serialize(Packet &p, const vtt::ItemsSync &e) {
    if (!e.revision || !vtt::validItems(e.items) || !p.writeU64(e.revision) ||
        !p.writeU8(1) || !p.writeU16(uint16_t(e.items.size())))
      return false;
    for (auto &i : e.items) {
      if (!p.writeU32(i.id) || !p.writeU32(i.scene) || !p.writeU8(i.sprite) ||
          !p.writeU8((i.pickable ? 1 : 0) | (i.draggable ? 2 : 0)))
        return false;
      for (double d : {i.x, i.y, i.lightRange})
        if (!p.writeU64(std::bit_cast<uint64_t>(d)))
          return false;
      for (const auto *s : {&i.name, &i.owner})
        if (!p.writeU8(uint8_t(s->size())) ||
            !p.writeBytes(std::span(
                reinterpret_cast<const uint8_t *>(s->data()), s->size())))
          return false;
    }
    return true;
  }
  static std::optional<vtt::ItemsSync> deserialize(Packet &p) {
    vtt::ItemsSync e;
    uint8_t version;
    uint16_t count;
    if (!p.readU64(e.revision) || !e.revision || !p.readU8(version) ||
        version != 1 || !p.readU16(count) || count > vtt::MaxItems)
      return {};
    for (unsigned n = 0; n < count; ++n) {
      vtt::Item i;
      uint8_t flags;
      if (!p.readU32(i.id) || !p.readU32(i.scene) || !p.readU8(i.sprite) ||
          !p.readU8(flags) || flags > 3)
        return {};
      i.pickable = flags & 1;
      i.draggable = flags & 2;
      for (double *d : {&i.x, &i.y, &i.lightRange}) {
        uint64_t b;
        if (!p.readU64(b))
          return {};
        *d = std::bit_cast<double>(b);
      }
      for (auto *s : {&i.name, &i.owner}) {
        uint8_t len;
        if (!p.readU8(len) || len > (s == &i.name ? 48 : 32))
          return {};
        s->resize(len);
        if (!p.readBytes(
                std::span(reinterpret_cast<uint8_t *>(s->data()), len)))
          return {};
      }
      e.items.push_back(i);
    }
    if (p.remaining() || !vtt::validItems(e.items))
      return {};
    return e;
  }
};
template <> struct EventCodec<vtt::ItemRequest> {
  static constexpr EventType type = EventType::VTT_ITEM_REQUEST;
  static bool serialize(Packet &p, const vtt::ItemRequest &e) {
    return vtt::validItemRequest(e) && p.writeU32(e.item) &&
           p.writeU32(e.scene) && p.writeU8(uint8_t(e.operation)) &&
           p.writeU64(std::bit_cast<uint64_t>(e.x)) &&
           p.writeU64(std::bit_cast<uint64_t>(e.y));
  }
  static std::optional<vtt::ItemRequest> deserialize(Packet &p) {
    vtt::ItemRequest e;
    uint8_t op;
    uint64_t x, y;
    if (!p.readU32(e.item) || !p.readU32(e.scene) || !p.readU8(op) ||
        !p.readU64(x) || !p.readU64(y) || p.remaining())
      return {};
    e.operation = vtt::ItemOperation(op);
    e.x = std::bit_cast<double>(x);
    e.y = std::bit_cast<double>(y);
    return vtt::validItemRequest(e) ? std::optional{e} : std::nullopt;
  }
};
} // namespace net
