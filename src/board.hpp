#pragma once

#include <algorithm>
#include <cmath>

namespace vtt {
struct Point {
  float x = 0, y = 0;
};
struct Bounds {
  float x, y, width, height;
};

// Client-local camera. No camera movement is sent to the campaign server.
class BoardCamera {
public:
  static constexpr float CellSize = 64;
  void resize(float width, float height) {
    viewport_ = {std::max(1.f, width), std::max(1.f, height)};
  }
  void setBoard(float width, float height) {
    board_ = {std::max(1.f, width), std::max(1.f, height)};
    reset();
  }
  void reset() {
    zoom_ = 1;
    pan_ = {};
  }
  float scale() const {
    return .85f * std::min(viewport_.x / board_.x, viewport_.y / board_.y) *
           zoom_;
  }
  Point toScreen(Point world) const {
    return {viewport_.x / 2 + pan_.x + (world.x - board_.x / 2) * scale(),
            viewport_.y / 2 + pan_.y + (world.y - board_.y / 2) * scale()};
  }
  Point toWorld(Point screen) const {
    return {(screen.x - viewport_.x / 2 - pan_.x) / scale() + board_.x / 2,
            (screen.y - viewport_.y / 2 - pan_.y) / scale() + board_.y / 2};
  }
  void zoomAt(float steps, Point anchor) {
    if (!std::isfinite(steps))
      return;
    const auto world = toWorld(anchor);
    zoom_ = std::clamp(zoom_ * std::pow(1.2f, std::clamp(steps, -50.f, 50.f)),
                       .15f, 8.f);
    const auto after = toScreen(world);
    pan({anchor.x - after.x, anchor.y - after.y});
  }
  void pan(Point delta) {
    pan_.x += delta.x;
    pan_.y += delta.y;
  }
  Bounds bounds() const {
    const auto origin = toScreen({});
    return {origin.x, origin.y, board_.x * scale(), board_.y * scale()};
  }
  static Point snap(Point world) {
    return {(std::floor(world.x / CellSize) + .5f) * CellSize,
            (std::floor(world.y / CellSize) + .5f) * CellSize};
  }

private:
  Point viewport_{1280, 800}, board_{1, 1}, pan_{};
  float zoom_ = 1;
};
} // namespace vtt
