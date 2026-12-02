#pragma once

#include "board.hpp"
#include "campaign.hpp"
#include "lighting.hpp"
#include <span>
#include <vector>

namespace vtt {
inline constexpr size_t MaxScenes = 128, MaxSceneNameBytes = 128;
enum class DistanceUnit : uint8_t { Mt, Inch };
bool validTileDistance(double value, DistanceUnit unit);
std::string_view distanceUnitName(DistanceUnit unit);
struct Scene {
  uint32_t id = 0;
  std::string name;
  std::string image;   // Relative to the campaign's assets directory.
  double tileSize = 0; // Image pixels; zero means not configured.
  bool gridless = false;
  bool mainScene = false;
  double distancePerTile = 1;
  DistanceUnit distanceUnit = DistanceUnit::Mt;
  SceneLighting lighting;
  double gridSize() const { return gridless ? 0 : tileSize; }
  bool allowsTokens() const { return !gridless && tileSize > 0; }
  bool operator==(const Scene &) const = default;
};
struct SceneOptions {
  bool gridless = false, mainScene = false;
  double distancePerTile = 1;
  DistanceUnit distanceUnit = DistanceUnit::Mt;
};
std::optional<double> movementDistance(const Scene &, Point from, Point to);
std::string formatMovementDistance(double value, DistanceUnit unit);
std::optional<double> parseTileSize(std::string_view text);
std::string formatTileSize(double value);
struct SquareGrid {
  std::vector<float> vertical, horizontal;
};
// Clipped screen-space coordinates. Dense grids sample actual tile boundaries
// at a minimum pixel spacing, keeping fractional tile sizes bounded and usable.
SquareGrid squareGrid(Bounds board, Bounds clip, double scale, double tileSize);

class SceneLibrary {
public:
  bool open(const Campaign &campaign, std::string &error);
  void clear() {
    campaign_.reset();
    scenes_.clear();
  }
  const std::vector<Scene> &scenes() const { return scenes_; }
  bool add(std::string_view name, const std::filesystem::path &source,
           std::string &error, SceneOptions options = {});
  bool setTileSize(uint32_t id, double size, std::string &error);
  bool setTileDistance(uint32_t id, double value, DistanceUnit unit, std::string &error);
  bool setGridless(uint32_t id, bool gridless, std::string &error);
  bool setMainScene(uint32_t id, std::string &error);
  bool setLighting(uint32_t id, SceneLighting, std::string &error);
  uint32_t mainSceneId() const;

private:
  bool save(std::span<const Scene> scenes, std::string &error) const;
  std::optional<Campaign> campaign_;
  std::vector<Scene> scenes_;
};
} // namespace vtt
