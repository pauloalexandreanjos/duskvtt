#include "vtt_session.hpp"
#include <algorithm>

namespace vtt {
bool Session::setSharedMeasureLine(MeasureLine line) {
  if (mode_ != Mode::DM || !campaign_ || !canPlaceTokens())
    return fail("Only the GM can share a measurement on a scene with a grid.");
  if (line.scene != activeScene_ || !validMeasureLine(line))
    return fail("Choose valid measurement points on the active scene.");
  if (measurements_.line != line) {
    measurements_.line = line;
    publishMeasurements();
  }
  return true;
}
bool Session::clearSharedMeasureLine() {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can clear the shared measurement.");
  if (measurements_.line) {
    measurements_.line.reset();
    publishMeasurements();
  }
  return true;
}
void Session::publishMeasurements() {
  ++measurements_.revision;
  broadcast(measurements_);
  error_.clear();
  ++revision_;
}
bool Session::createMeasureCircle(Point world) {
  if (!canPlaceTokens() || !campaign_)
    return fail("Only the GM can create measurements on a scene with a grid.");
  if (!std::isfinite(world.x) || !std::isfinite(world.y) || world.x < 0 ||
      world.y < 0)
    return fail("Choose a tile inside the board.");
  if (measurements_.circles.size() >= MaxMeasureCircles || !nextMeasureId_)
    return fail("Remove a measurement mark before adding another.");
  const auto size = activeScene()->tileSize;
  MeasureCircle circle{nextMeasureId_, activeScene_,
                       (std::floor(world.x / size) + .5) * size,
                       (std::floor(world.y / size) + .5) * size, 1};
  if (!validCircle(circle))
    return fail("Choose a valid tile on the board.");
  ++nextMeasureId_;
  measurements_.circles.push_back(circle);
  publishMeasurements();
  return true;
}
bool Session::resizeMeasureCircle(uint32_t id, int steps) {
  if (!canPlaceTokens() || !campaign_)
    return fail("Only the GM can resize measurement marks.");
  auto circle = std::find_if(
      measurements_.circles.begin(), measurements_.circles.end(),
      [&](const auto &c) { return c.id == id && c.scene == activeScene_; });
  if (circle == measurements_.circles.end())
    return fail("Measurement mark is no longer available.");
  const auto tiles = std::clamp(int64_t(circle->tiles) + steps, int64_t(1),
                                int64_t(MaxMeasureTiles));
  if (tiles != circle->tiles) {
    circle->tiles = uint16_t(tiles);
    publishMeasurements();
  }
  return true;
}
bool Session::removeMeasureCircle(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can remove measurement marks.");
  const auto removed = std::erase_if(measurements_.circles, [&](const auto &c) {
    return c.id == id && c.scene == activeScene_;
  });
  if (!removed)
    return fail("Measurement mark is no longer available.");
  publishMeasurements();
  return true;
}
} // namespace vtt
