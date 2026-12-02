#include "roll_animation.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <numbers>

using namespace vtt;

TEST(RollAnimation, MovesInTheChosenDirectionAndSlowsToAStopInsideTheBoard) {
  for (const float direction :
       {0.f, std::numbers::pi_v<float> / 2, std::numbers::pi_v<float>,
        -std::numbers::pi_v<float> / 2, .7f}) {
    RollAnimation animation({1000, 800}, direction, 2000);
    auto previous = animation.bounds();
    EXPECT_FLOAT_EQ(previous.x + previous.width / 2, 500);
    EXPECT_FLOAT_EQ(previous.y + previous.height / 2, 400);
    float previousDistance = std::numeric_limits<float>::max();
    for (int i = 0; i < 8; ++i) {
      EXPECT_TRUE(animation.active());
      animation.update(200);
      const auto bounds = animation.bounds();
      EXPECT_GE(bounds.x, 0);
      EXPECT_GE(bounds.y, 0);
      EXPECT_LE(bounds.x + bounds.width, 1000);
      EXPECT_LE(bounds.y + bounds.height, 800);
      const auto distance =
          std::hypot(bounds.x - previous.x, bounds.y - previous.y);
      EXPECT_GT(distance, 0);
      EXPECT_LE(distance, previousDistance + .001f);
      EXPECT_GE((bounds.x - previous.x) * std::cos(direction), -.001f);
      EXPECT_GE((bounds.y - previous.y) * std::sin(direction), -.001f);
      previousDistance = distance;
      previous = bounds;
    }
    animation.update(200);
    EXPECT_TRUE(animation.active());
    EXPECT_FLOAT_EQ(animation.bounds().x, previous.x);
    EXPECT_FLOAT_EQ(animation.bounds().y, previous.y);
    animation.update(200);
    EXPECT_FALSE(animation.active());
  }
}

TEST(RollAnimation, TimeStepSizeDoesNotChangePathAndLargeDeltasSaturate) {
  RollAnimation stepped({1000, 800}, .7f, 2000);
  RollAnimation single({1000, 800}, .7f, 2000);
  for (int i = 0; i < 10; ++i)
    stepped.update(100);
  single.update(1000);
  EXPECT_FLOAT_EQ(stepped.bounds().x, single.bounds().x);
  EXPECT_FLOAT_EQ(stepped.bounds().y, single.bounds().y);
  single.update(UINT64_MAX);
  const auto final = single.bounds();
  single.update(UINT64_MAX);
  EXPECT_FALSE(single.active());
  EXPECT_FLOAT_EQ(single.bounds().x, final.x);
  EXPECT_FLOAT_EQ(single.bounds().y, final.y);
  for (const auto size : {Point{32, 24}, Point{1, 1}}) {
    RollAnimation small(size, 1.f, 2000);
    for (int i = 0; i < 20; ++i) {
      small.update(100);
      const auto bounds = small.bounds();
      EXPECT_GE(bounds.x, -.001f);
      EXPECT_GE(bounds.y, -.001f);
      EXPECT_LE(bounds.x + bounds.width, size.x + .001f);
      EXPECT_LE(bounds.y + bounds.height, size.y + .001f);
    }
  }
}

TEST(RollAnimation, PreservesSelectedSpriteAspectRatio) {
  for (const auto aspect : {1.f, 16.f / 15}) {
    RollAnimation animation({1000, 800}, .7f, 2000, aspect);
    const auto bounds = animation.bounds();
    EXPECT_FLOAT_EQ(bounds.width, 128);
    EXPECT_FLOAT_EQ(bounds.height / bounds.width, aspect);
    RollAnimation small({32, 24}, .7f, 2000, aspect);
    small.update(1500);
    const auto fitted = small.bounds();
    EXPECT_NEAR(fitted.height / fitted.width, aspect, .0001f);
    EXPECT_LE(fitted.x + fitted.width, 32);
    EXPECT_LE(fitted.y + fitted.height, 24);
  }
}

TEST(RollResultAnimation, RevealsOnlyAfterRollingHoldsThenFadesWithoutMoving) {
  RollResultAnimation animation({1000, 800}, .7f, 2000, 1);
  EXPECT_TRUE(animation.rolling());
  EXPECT_FLOAT_EQ(animation.resultOpacity(), 0);
  animation.update(1999);
  EXPECT_TRUE(animation.rolling());
  EXPECT_FLOAT_EQ(animation.resultOpacity(), 0);
  animation.update(1);
  EXPECT_FALSE(animation.rolling());
  EXPECT_TRUE(animation.active());
  EXPECT_FLOAT_EQ(animation.resultOpacity(), 1);
  const auto stopped = animation.bounds();
  animation.update(RollResultAnimation::HoldMs);
  EXPECT_FLOAT_EQ(animation.resultOpacity(), 1);
  animation.update(RollResultAnimation::FadeMs / 2);
  EXPECT_FLOAT_EQ(animation.resultOpacity(), .5f);
  EXPECT_FLOAT_EQ(animation.bounds().x, stopped.x);
  EXPECT_FLOAT_EQ(animation.bounds().y, stopped.y);
  EXPECT_FLOAT_EQ(animation.bounds().width, stopped.width);
  animation.update(RollResultAnimation::FadeMs / 2);
  EXPECT_FALSE(animation.active());
  EXPECT_FLOAT_EQ(animation.resultOpacity(), 0);
}

TEST(RollResultAnimation, ScreenSizeIsIndependentOfSceneResolutionAndCameraZoom) {
  for (const auto board : {Point{1, 1}, Point{64, 48}, Point{320, 240},
                           Point{1280, 960}, Point{8192, 6144}}) {
    for (const float aspect : {1.f, 16.f / 15}) {
      BoardCamera camera;
      camera.resize(1280, 800);
      camera.setBoard(board.x, board.y);
      RollResultAnimation animation(board, .7f, 2000, aspect);
      for (const auto elapsed : {uint64_t{0}, uint64_t{1000}, uint64_t{1000},
                                 RollResultAnimation::HoldMs +
                                     RollResultAnimation::FadeMs / 2}) {
        animation.update(elapsed);
        const auto world = animation.bounds();
        for (const float zoom : {-10.f, 0.f, 10.f}) {
          camera.reset();
          camera.zoomAt(zoom, {400, 300});
          camera.pan({75, -20});
          const auto screen = animation.screenBounds(camera);
          EXPECT_FLOAT_EQ(screen.width, 128);
          EXPECT_NEAR(screen.height, 128 * aspect, .001f);
          const auto center = camera.toScreen(
              {world.x + world.width / 2, world.y + world.height / 2});
          EXPECT_NEAR(screen.x + screen.width / 2, center.x, .001f);
          EXPECT_NEAR(screen.y + screen.height / 2, center.y, .001f);
        }
      }
    }
  }
}

TEST(RollResultAnimation, FrameDeltasCrossPhasesAndSaturateWithoutOverflow) {
  RollResultAnimation stepped({1000, 800}, .7f, 2000, 1);
  RollResultAnimation single({1000, 800}, .7f, 2000, 1);
  const auto elapsed = 2000 + RollResultAnimation::HoldMs + RollResultAnimation::FadeMs / 2;
  for (uint64_t ms = 0; ms < elapsed; ++ms)
    stepped.update(1);
  single.update(elapsed);
  EXPECT_FLOAT_EQ(single.resultOpacity(), stepped.resultOpacity());
  EXPECT_FLOAT_EQ(single.bounds().x, stepped.bounds().x);
  EXPECT_FLOAT_EQ(single.bounds().y, stepped.bounds().y);
  single.update(UINT64_MAX);
  single.update(UINT64_MAX);
  EXPECT_FALSE(single.active());
  EXPECT_FLOAT_EQ(single.resultOpacity(), 0);
  RollResultAnimation legacy({1000, 800}, 0, 2000, 1, false);
  legacy.update(2000);
  EXPECT_FALSE(legacy.active());
  EXPECT_FLOAT_EQ(legacy.resultOpacity(), 0);
}
