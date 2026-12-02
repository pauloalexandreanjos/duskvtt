#pragma once

#include "campaign_assets.hpp"
#include "event_parser.hpp"
#include "scenes.hpp"
#include "lighting_codec.hpp"
#include <bit>
#include <cmath>

namespace vtt {
// A bounded stream allows the entire library to exceed one network packet.
// One event type keeps Begin/Entry/End in the same ordered typed queue.
enum class SceneSyncKind : uint8_t { Begin, Entry, End };
struct SceneSync {
  SceneSyncKind kind = SceneSyncKind::Begin;
  uint64_t revision = 0;
  uint32_t active = 0, count = 0;
  Scene scene;
};
struct SceneState {
  uint64_t revision = 0;
  uint32_t active = 0;
  std::vector<Scene> scenes;
};
class SceneStateReceiver {
public:
  bool receive(const SceneSync &event) {
    if (event.kind == SceneSyncKind::Begin) {
      if (building_ || event.revision <= completed_ || event.count > MaxScenes)
        return false;
      building_ = SceneState{event.revision, event.active, {}};
      expected_ = event.count;
      return true;
    }
    if (!building_ || building_->revision != event.revision)
      return false;
    if (event.kind == SceneSyncKind::Entry) {
      if (building_->scenes.size() >= expected_)
        return false;
      for (const auto &scene : building_->scenes)
        if (scene.id == event.scene.id)
          return false;
      building_->scenes.push_back(event.scene);
      return true;
    }
    if (event.kind != SceneSyncKind::End ||
        building_->scenes.size() != expected_)
      return false;
    unsigned mainScenes = 0;
    for (const auto &scene : building_->scenes)
      if (scene.mainScene && ++mainScenes > 1)
        return false;
    bool found = building_->active == 0 && building_->scenes.empty();
    for (const auto &scene : building_->scenes)
      found |= scene.id == building_->active;
    if (!found)
      return false;
    completed_ = building_->revision;
    ready_ = std::move(building_);
    building_.reset();
    return true;
  }
  std::optional<SceneState> take() {
    auto result = std::move(ready_);
    ready_.reset();
    return result;
  }

private:
  uint64_t completed_ = 0;
  size_t expected_ = 0;
  std::optional<SceneState> building_, ready_;
};
} // namespace vtt

namespace net {
template <> struct EventCodec<vtt::SceneSync> {
  static constexpr EventType type = EventType::VTT_SCENE_SYNC;
  static bool serialize(Packet &p, const vtt::SceneSync &e) {
    if (!e.revision || !p.writeU8(static_cast<uint8_t>(e.kind)) ||
        !p.writeU64(e.revision))
      return false;
    switch (e.kind) {
    case vtt::SceneSyncKind::Begin:
      return e.count <= vtt::MaxScenes && p.writeU32(e.active) &&
             p.writeU32(e.count);
    case vtt::SceneSyncKind::Entry:
      return e.scene.id && vtt::validAssetPath(e.scene.image) &&
             e.scene.image.starts_with("scenes/") &&
             std::isfinite(e.scene.tileSize) && e.scene.tileSize >= 0 &&
             vtt::validTileDistance(e.scene.distancePerTile, e.scene.distanceUnit) &&
             p.writeU32(e.scene.id) &&
             writeField(p, e.scene.name, vtt::MaxSceneNameBytes,
                        TextEncoding::Utf8) &&
             writeField(p, e.scene.image, vtt::MaxAssetPathBytes,
                        TextEncoding::Utf8) &&
             p.writeU64(std::bit_cast<uint64_t>(e.scene.tileSize)) &&
             p.writeU8((e.scene.gridless ? 1 : 0) |
                       (e.scene.mainScene ? 2 : 0)) &&
             p.writeU64(std::bit_cast<uint64_t>(e.scene.distancePerTile)) &&
             p.writeU8(uint8_t(e.scene.distanceUnit)) &&
             vtt::writeLighting(p, e.scene.lighting);
    case vtt::SceneSyncKind::End:
      return true;
    }
    return false;
  }
  static std::optional<vtt::SceneSync> deserialize(Packet &p) {
    vtt::SceneSync e;
    uint8_t kind;
    if (!p.readU8(kind) ||
        kind > static_cast<uint8_t>(vtt::SceneSyncKind::End) ||
        !p.readU64(e.revision) || !e.revision)
      return {};
    e.kind = static_cast<vtt::SceneSyncKind>(kind);
    if (e.kind == vtt::SceneSyncKind::Begin) {
      if (!p.readU32(e.active) || !p.readU32(e.count) ||
          e.count > vtt::MaxScenes)
        return {};
    } else if (e.kind == vtt::SceneSyncKind::Entry) {
      uint64_t tile;
      if (!p.readU32(e.scene.id) || !e.scene.id)
        return {};
      auto name = readField<vtt::MaxSceneNameBytes>(p, TextEncoding::Utf8);
      auto image = readField<vtt::MaxAssetPathBytes>(p, TextEncoding::Utf8);
      if (!name || !image || !vtt::validAssetPath(image->view()) ||
          !image->view().starts_with("scenes/") || !p.readU64(tile))
        return {};
      e.scene = {e.scene.id, std::string(name->view()),
                 std::string(image->view()), std::bit_cast<double>(tile)};
      if (!std::isfinite(e.scene.tileSize) || e.scene.tileSize < 0)
        return {};
      if (p.remaining()) {
        uint8_t flags;
        if (!p.readU8(flags) || flags > 3)
          return {};
        e.scene.gridless = flags & 1;
        e.scene.mainScene = flags & 2;
      }
      if (p.remaining()) {
        uint64_t distance;
        uint8_t unit;
        if (!p.readU64(distance) || !p.readU8(unit)) return {};
        e.scene.distancePerTile = std::bit_cast<double>(distance);
        e.scene.distanceUnit = vtt::DistanceUnit(unit);
        if (!vtt::validTileDistance(e.scene.distancePerTile, e.scene.distanceUnit)) return {};
      }
      if (p.remaining() && !vtt::readLighting(p, e.scene.lighting)) return {};
    }
    return e;
  }
};
} // namespace net
