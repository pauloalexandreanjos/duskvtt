#pragma once

#include "board.hpp"
#include <array>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vtt {
namespace detail {
class JsonReader;
}
struct Scene;
inline constexpr size_t MaxSceneWalls = 128, MaxSceneLights = 64;
inline constexpr size_t MaxLightNameBytes = 48;
inline constexpr double MaxLightCoordinate = 1000000, MaxLightRange = 1000000;
struct SceneWall {
  uint32_t id = 0;
  double x = 0, y = 0, width = 0, height = 0;
  double rotation = 0; // Clockwise degrees around the rectangle's center.
  bool operator==(const SceneWall &) const = default;
};
struct SceneLight {
  uint32_t id = 0;
  std::string name;
  double x = 0, y = 0, range = 0; // Range is a radius in scene distance units.
  bool operator==(const SceneLight &) const = default;
};
struct SceneLighting {
  bool enabled = false;
  std::vector<SceneWall> walls;
  std::vector<SceneLight> lights;
  bool operator==(const SceneLighting &) const = default;
};
struct LightSource {
  Point center;
  double radius;
};
bool validLightRange(double);
double normalizeWallRotation(double degrees);
std::optional<double> parseWallRotation(std::string_view);
std::array<Point, 4>
wallCorners(const SceneWall &); // Clockwise, starting top-left.
Point wallLocalPoint(const SceneWall &, Point world);
bool wallContains(const SceneWall &, Point world, double tolerance = 0);
bool validLighting(const SceneLighting &);
std::optional<double> parseLightRange(std::string_view);
double lightRadiusPixels(const Scene &, double range);
// Ambient darkness does not count as illumination. Walls block each source.
bool pointIlluminated(const Scene &, Point, std::span<const LightSource>);
bool readLighting(detail::JsonReader &, SceneLighting &);
void writeLighting(std::ostream &, const SceneLighting &);
} // namespace vtt
