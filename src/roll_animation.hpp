#pragma once

#include "board.hpp"
#include <cstdint>

namespace vtt {
// Local visual effect in board coordinates. It never changes a roll result.
class RollAnimation {
public:
  static constexpr float DisplayWidth = 128;
  RollAnimation(Point boardSize, float direction, uint64_t durationMs,
                float frameAspect = 16.f / 15)
      : duration_(std::max(uint64_t{1}, durationMs)) {
    boardSize.x = std::max(1.f, boardSize.x);
    boardSize.y = std::max(1.f, boardSize.y);
    frameAspect =
        std::isfinite(frameAspect) && frameAspect > 0 ? frameAspect : 1;
    // Preserve the selected sheet's cell aspect ratio at a common die width.
    const float scale =
        std::min({1.f, boardSize.x / 128, boardSize.y / (128 * frameAspect)});
    size_ = {128 * scale, 128 * frameAspect * scale};
    start_ = {boardSize.x / 2, boardSize.y / 2};
    direction = std::isfinite(direction) ? direction : 0;
    travel_ = {.42f * (boardSize.x - size_.x) * std::cos(direction),
               .42f * (boardSize.y - size_.y) * std::sin(direction)};
  }
  void update(uint64_t elapsedMs) {
    elapsed_ += std::min(elapsedMs, duration_ - elapsed_);
  }
  bool active() const { return elapsed_ < duration_; }
  Bounds bounds() const {
    // Ease out over the first 80%; let the settled final frames finish in
    // place.
    const float progress =
        std::min(1.f, float(elapsed_) / (float(duration_) * .8f));
    const float eased = 1 - std::pow(1 - progress, 3);
    return {start_.x + travel_.x * eased - size_.x / 2,
            start_.y + travel_.y * eased - size_.y / 2, size_.x, size_.y};
  }
  Bounds screenBounds(const BoardCamera &camera) const {
    const auto board = bounds();
    const auto center = camera.toScreen(
        {board.x + board.width / 2, board.y + board.height / 2});
    const float height = DisplayWidth * size_.y / size_.x;
    return {center.x - DisplayWidth / 2, center.y - height / 2,
            DisplayWidth, height};
  }

private:
  Point start_, travel_, size_;
  uint64_t duration_, elapsed_ = 0;
};
// Keeps the settled die in place while its actual result appears and fades.
class RollResultAnimation {
public:
  static constexpr uint64_t HoldMs = 350, FadeMs = 1200;
  RollResultAnimation(Point boardSize, float direction, uint64_t durationMs,
                      float frameAspect, bool hasResult = true)
      : rollDuration_(
            std::clamp(durationMs, uint64_t{1}, UINT64_MAX - HoldMs - FadeMs)),
        duration_(rollDuration_ + (hasResult ? HoldMs + FadeMs : 0)),
        motion_(boardSize, direction, rollDuration_, frameAspect) {}
  void update(uint64_t elapsedMs) {
    motion_.update(elapsedMs);
    elapsed_ += std::min(elapsedMs, duration_ - elapsed_);
  }
  bool active() const { return elapsed_ < duration_; }
  bool rolling() const { return elapsed_ < rollDuration_; }
  float resultOpacity() const {
    if (rolling() || !active())
      return 0;
    const auto age = elapsed_ - rollDuration_;
    return age <= HoldMs ? 1.f : 1.f - float(age - HoldMs) / float(FadeMs);
  }
  Bounds bounds() const { return motion_.bounds(); }
  Bounds screenBounds(const BoardCamera &camera) const {
    return motion_.screenBounds(camera);
  }

private:
  uint64_t rollDuration_, duration_, elapsed_ = 0;
  RollAnimation motion_;
};
} // namespace vtt
