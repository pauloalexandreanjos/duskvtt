#pragma once
#include "event_parser.hpp"
#include "scenes.hpp"
#include <bit>
#include <set>

namespace vtt {
inline constexpr size_t MaxMeasureCircles = 64;
inline constexpr int MaxMeasureTiles = 4096;
struct MeasureCircle {
  uint32_t id = 0, scene = 0;
  double x = 0, y = 0;
  uint16_t tiles = 1; // Diameter, in whole tiles.
  bool operator==(const MeasureCircle &) const = default;
};
struct MeasureLine {
  uint32_t scene = 0;
  double x = 0, y = 0, endX = 0, endY = 0;
  bool operator==(const MeasureLine &) const = default;
};
struct Measurements {
  uint64_t revision = 1;
  std::vector<MeasureCircle> circles;
  std::optional<MeasureLine> line;
};
inline bool validMeasureLine(const MeasureLine &line) {
  return line.scene && std::isfinite(line.x) && std::isfinite(line.y) &&
         std::isfinite(line.endX) && std::isfinite(line.endY) && line.x >= 0 &&
         line.y >= 0 && line.endX >= 0 && line.endY >= 0 && line.x <= 1000000 &&
         line.y <= 1000000 && line.endX <= 1000000 && line.endY <= 1000000;
}
inline std::optional<double> measureLineDistance(const MeasureLine &line,
                                                 const Scene &scene) {
  if (!validMeasureLine(line) || line.scene != scene.id ||
      !scene.allowsTokens() || !std::isfinite(scene.tileSize) ||
      !validTileDistance(scene.distancePerTile, scene.distanceUnit))
    return {};
  const double distance = std::hypot(line.endX - line.x, line.endY - line.y) /
                          scene.tileSize * scene.distancePerTile;
  return std::isfinite(distance) ? std::optional{distance} : std::nullopt;
}
inline bool validCircle(const MeasureCircle &circle) {
  return circle.id && circle.scene && std::isfinite(circle.x) &&
         std::isfinite(circle.y) && circle.x >= 0 && circle.y >= 0 &&
         circle.x <= 1000000 && circle.y <= 1000000 && circle.tiles >= 1 &&
         circle.tiles <= MaxMeasureTiles;
}
inline bool validMeasurements(const Measurements &state) {
  if (!state.revision || state.circles.size() > MaxMeasureCircles ||
      (state.line && !validMeasureLine(*state.line)))
    return false;
  std::set<uint32_t> ids;
  for (const auto &circle : state.circles)
    if (!validCircle(circle) || !ids.insert(circle.id).second)
      return false;
  return true;
}
inline bool circleContains(const MeasureCircle &circle, const Scene &scene,
                           Point point) {
  return circle.scene == scene.id && scene.allowsTokens() &&
         std::isfinite(scene.tileSize) && std::isfinite(point.x) &&
         std::isfinite(point.y) &&
         std::hypot((double(point.x) - circle.x) / scene.tileSize,
                    (double(point.y) - circle.y) / scene.tileSize) <=
             circle.tiles / 2.;
}
} // namespace vtt

namespace net {
template <> struct EventCodec<vtt::Measurements> {
  static constexpr EventType type = EventType::VTT_MEASUREMENTS;
  static bool serialize(Packet &p, const vtt::Measurements &e) {
    if (!vtt::validMeasurements(e) || !p.writeU64(e.revision) ||
        !p.writeU16(uint16_t(e.circles.size())))
      return false;
    for (const auto &circle : e.circles)
      if (!p.writeU32(circle.id) || !p.writeU32(circle.scene) ||
          !p.writeU64(std::bit_cast<uint64_t>(circle.x)) ||
          !p.writeU64(std::bit_cast<uint64_t>(circle.y)) ||
          !p.writeU16(circle.tiles))
        return false;
    if (!p.writeU8(e.line ? 1 : 0))
      return false;
    if (e.line && (!p.writeU32(e.line->scene) ||
                   !p.writeU64(std::bit_cast<uint64_t>(e.line->x)) ||
                   !p.writeU64(std::bit_cast<uint64_t>(e.line->y)) ||
                   !p.writeU64(std::bit_cast<uint64_t>(e.line->endX)) ||
                   !p.writeU64(std::bit_cast<uint64_t>(e.line->endY))))
      return false;
    return true;
  }
  static std::optional<vtt::Measurements> deserialize(Packet &p) {
    vtt::Measurements result;
    uint16_t count;
    if (!p.readU64(result.revision) || !p.readU16(count) ||
        count > vtt::MaxMeasureCircles)
      return {};
    for (unsigned i = 0; i < count; ++i) {
      vtt::MeasureCircle circle;
      uint64_t x, y;
      if (!p.readU32(circle.id) || !p.readU32(circle.scene) || !p.readU64(x) ||
          !p.readU64(y) || !p.readU16(circle.tiles))
        return {};
      circle.x = std::bit_cast<double>(x);
      circle.y = std::bit_cast<double>(y);
      result.circles.push_back(circle);
    }
    // Older snapshots end after their circles.
    if (p.remaining()) {
      uint8_t present;
      if (!p.readU8(present) || present > 1)
        return {};
      if (present) {
        vtt::MeasureLine line;
        uint64_t x, y, endX, endY;
        if (!p.readU32(line.scene) || !p.readU64(x) || !p.readU64(y) ||
            !p.readU64(endX) || !p.readU64(endY))
          return {};
        line.x = std::bit_cast<double>(x);
        line.y = std::bit_cast<double>(y);
        line.endX = std::bit_cast<double>(endX);
        line.endY = std::bit_cast<double>(endY);
        result.line = line;
      }
    }
    if (p.remaining())
      return {};
    return vtt::validMeasurements(result) ? std::optional{result}
                                          : std::nullopt;
  }
};
} // namespace net
