#include "scenes.hpp"
#include "campaign_assets.hpp"
#include "event_parser.hpp"
#include "json_reader.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>

namespace vtt {
namespace fs = std::filesystem;
namespace {
bool fail(std::string &error, std::string message) {
  error = std::move(message);
  return false;
}
std::string trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  return first == text.npos
             ? ""
             : std::string(text.substr(first, text.find_last_not_of(" \t\r\n") -
                                                  first + 1));
}
std::string folded(std::string text) {
  for (auto &c : text)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return text;
}
bool validScene(const Scene &scene) {
  return scene.id &&
         net::validField(scene.name, MaxSceneNameBytes,
                         net::TextEncoding::Utf8) &&
         scene.name == trim(scene.name) && validAssetPath(scene.image) &&
         scene.image.starts_with("scenes/") && std::isfinite(scene.tileSize) &&
         scene.tileSize >= 0 && validTileDistance(scene.distancePerTile, scene.distanceUnit) &&
         validLighting(scene.lighting);
}
bool readScenes(std::string_view text, std::vector<Scene> &scenes) {
  detail::JsonReader reader(text);
  if (!reader.consume('{'))
    return false;
  std::set<std::string> fields, names;
  std::set<uint32_t> ids;
  unsigned mainScenes = 0;
  do {
    auto key = reader.string();
    if (!key || !fields.insert(*key).second || !reader.consume(':'))
      return false;
    if (*key == "version") {
      auto version = reader.integer();
      if (!version || *version != 1)
        return false;
    } else if (*key == "scenes") {
      if (!reader.consume('['))
        return false;
      if (!reader.consume(']')) {
        do {
          if (!reader.consume('{') || scenes.size() >= MaxScenes)
            return false;
          Scene scene;
          std::set<std::string> members;
          do {
            auto member = reader.string();
            if (!member || !members.insert(*member).second ||
                !reader.consume(':'))
              return false;
            if (*member == "id") {
              auto id = reader.integer();
              if (!id)
                return false;
              scene.id = *id;
            } else if (*member == "name" || *member == "image") {
              auto value = reader.string();
              if (!value)
                return false;
              (*member == "name" ? scene.name : scene.image) =
                  std::move(*value);
            } else if (*member == "tileSize") {
              auto size = reader.number();
              if (!size)
                return false;
              scene.tileSize = *size;
            } else if (*member == "gridless" || *member == "mainScene") {
              auto value = reader.boolean();
              if (!value)
                return false;
              (*member == "gridless" ? scene.gridless : scene.mainScene) =
                  *value;
            } else if (*member == "distancePerTile") {
              auto value = reader.number();
              if (!value) return false;
              scene.distancePerTile = *value;
            } else if (*member == "lighting") {
              if (!readLighting(reader, scene.lighting)) return false;
            } else if (*member == "distanceUnit") {
              auto value = reader.string();
              if (!value || (*value != "mt" && *value != "cm" && *value != "inch")) return false;
              // Accept the previous label without changing configured tile amounts.
              scene.distanceUnit = *value == "inch" ? DistanceUnit::Inch : DistanceUnit::Mt;
            } else
              return false;
            if (reader.consume('}'))
              break;
            if (!reader.consume(','))
              return false;
          } while (true);
          if (!members.contains("id") || !members.contains("name") ||
              !members.contains("image") || !members.contains("tileSize") ||
              (scene.mainScene && ++mainScenes > 1) || !validScene(scene) ||
              !ids.insert(scene.id).second ||
              !names.insert(folded(scene.name)).second)
            return false;
          scenes.push_back(std::move(scene));
          if (reader.consume(']'))
            break;
          if (!reader.consume(','))
            return false;
        } while (true);
      }
    } else
      return false;
    if (reader.consume('}'))
      break;
    if (!reader.consume(','))
      return false;
  } while (true);
  return fields.size() == 2 && reader.end();
}
} // namespace

bool validTileDistance(double value, DistanceUnit unit) {
  return std::isfinite(value) && value > 0 &&
         (unit == DistanceUnit::Mt || unit == DistanceUnit::Inch);
}
std::string_view distanceUnitName(DistanceUnit unit) {
  return unit == DistanceUnit::Inch ? "inch" : "mt";
}
std::optional<double> movementDistance(const Scene &scene, Point from,
                                       Point to) {
  if (!scene.allowsTokens() || !std::isfinite(scene.tileSize) ||
      !validTileDistance(scene.distancePerTile, scene.distanceUnit) ||
      !std::isfinite(from.x) || !std::isfinite(from.y) ||
      !std::isfinite(to.x) || !std::isfinite(to.y))
    return {};
  const double columns = std::abs(std::floor(double(to.x) / scene.tileSize) -
                                  std::floor(double(from.x) / scene.tileSize));
  const double rows = std::abs(std::floor(double(to.y) / scene.tileSize) -
                               std::floor(double(from.y) / scene.tileSize));
  const double distance = std::max(columns, rows) * scene.distancePerTile;
  return std::isfinite(distance) ? std::optional{distance} : std::nullopt;
}
std::string formatMovementDistance(double value, DistanceUnit unit) {
  if (!std::isfinite(value) || value < 0)
    return {};
  char bytes[std::numeric_limits<double>::max_exponent10 + 8];
  const auto result = std::to_chars(bytes, bytes + sizeof(bytes), value,
                                    std::chars_format::fixed, 2);
  return result.ec == std::errc{} ? std::string(bytes, result.ptr) + " " +
                                        std::string(distanceUnitName(unit))
                                  : "";
}

std::optional<double> parseTileSize(std::string_view text) {
  const auto value = trim(text);
  if (value.empty())
    return {};
  double size = 0;
  const auto parsed =
      std::from_chars(value.data(), value.data() + value.size(), size);
  if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
      !std::isfinite(size) || size <= 0)
    return {};
  return size;
}
std::string formatTileSize(double size) {
  if (!std::isfinite(size) || size <= 0)
    return "";
  char bytes[64];
  const auto result = std::to_chars(bytes, bytes + sizeof(bytes), size);
  return result.ec == std::errc{} ? std::string(bytes, result.ptr) : "";
}
SquareGrid squareGrid(Bounds board, Bounds clip, double scale,
                      double tileSize) {
  SquareGrid grid;
  const double spacing = scale * tileSize;
  if (!std::isfinite(spacing) || spacing <= 0 || board.width <= 0 ||
      board.height <= 0 || clip.width <= 0 || clip.height <= 0)
    return grid;
  // Sampling is always an integer number of tiles from the image origin.
  const double step = spacing < 4 ? spacing * std::ceil(4 / spacing) : spacing;
  if (!std::isfinite(step) || step <= 0)
    return grid;
  auto axis = [step](double start, double length, double low, double extent,
                     std::vector<float> &lines) {
    const double first = std::max(start, low),
                 last = std::min(start + length, low + extent);
    if (!std::isfinite(first) || !std::isfinite(last) || last < first)
      return;
    const double origin = start + std::ceil((first - start) / step) * step;
    for (size_t i = 0; i < 2048; ++i) {
      const double line = origin + double(i) * step;
      if (line > last)
        break;
      lines.push_back(static_cast<float>(line));
    }
  };
  axis(board.x, board.width, clip.x, clip.width, grid.vertical);
  axis(board.y, board.height, clip.y, clip.height, grid.horizontal);
  return grid;
}

bool SceneLibrary::open(const Campaign &campaign, std::string &error) {
  const auto index = campaign.directory / "scenes.json";
  std::error_code ec;
  const auto status = fs::symlink_status(index, ec);
  if (ec && ec != std::errc::no_such_file_or_directory)
    return fail(error, "Could not inspect scenes.json.");
  std::vector<Scene> loaded;
  if (fs::exists(status)) {
    if (!fs::is_regular_file(status) || fs::is_symlink(status))
      return fail(error, "scenes.json must be a regular file, not a link.");
    constexpr size_t MaxSceneFileBytes = 16 * 1024 * 1024;
    const auto size = fs::file_size(index, ec);
    if (ec || !size || size > MaxSceneFileBytes)
      return fail(error, "Invalid scenes.json size.");
    std::ifstream file(index, std::ios::binary);
    std::string text(MaxSceneFileBytes + 1, '\0');
    file.read(text.data(), text.size());
    text.resize(static_cast<size_t>(file.gcount()));
    if (!file.eof() || file.bad() || text.size() > MaxSceneFileBytes ||
        !readScenes(text, loaded))
      return fail(error,
                  "Invalid scenes.json. Could not load the saved scenes.");
  }
  if (!loaded.empty() &&
      std::none_of(loaded.begin(), loaded.end(),
                   [](const auto &s) { return s.mainScene; }))
    loaded.front().mainScene = true;
  campaign_ = campaign;
  scenes_ = std::move(loaded);
  error.clear();
  return true;
}

bool SceneLibrary::save(std::span<const Scene> scenes,
                        std::string &error) const {
  if (!campaign_)
    return fail(error, "Open a campaign before creating scenes.");
  const auto index = campaign_->directory / "scenes.json";
  std::error_code ec;
  const auto status = fs::symlink_status(index, ec);
  if (ec == std::errc::no_such_file_or_directory)
    ec.clear();
  if (ec || (fs::exists(status) &&
             (!fs::is_regular_file(status) || fs::is_symlink(status))))
    return fail(
        error,
        "Could not save scenes.json: the destination is not a regular file.");
  static std::atomic<uint64_t> sequence{0};
  const auto name =
      ".scenes-" +
      std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()) +
      "-" + std::to_string(sequence.fetch_add(1)) + ".tmp";
  const auto temporary = campaign_->directory / name;
  if (fs::exists(fs::symlink_status(temporary, ec)))
    return fail(error, "Could not create a scene metadata file.");
  std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
  out << "{\n  \"version\": 1,\n  \"scenes\": [";
  for (size_t i = 0; i < scenes.size(); ++i) {
    const auto &scene = scenes[i];
    out << (i ? ",\n" : "\n") << "    {\"id\": " << scene.id
        << ", \"name\": " << std::quoted(scene.name)
        << ", \"image\": " << std::quoted(scene.image) << ", \"tileSize\": "
        << std::setprecision(std::numeric_limits<double>::max_digits10)
        << scene.tileSize
        << ", \"gridless\": " << (scene.gridless ? "true" : "false")
        << ", \"mainScene\": " << (scene.mainScene ? "true" : "false")
        << ", \"distancePerTile\": " << scene.distancePerTile
        << ", \"distanceUnit\": " << std::quoted(std::string(distanceUnitName(scene.distanceUnit)))
        << ", \"lighting\": ";
    writeLighting(out, scene.lighting);
    out << '}';
  }
  out << "\n  ]\n}\n";
  out.close();
  if (!out) {
    fs::remove(temporary, ec);
    return fail(error, "Could not save scene settings. Check folder "
                       "permissions and free space.");
  }
  fs::rename(temporary, index, ec);
  if (ec) {
    fs::remove(temporary, ec);
    return fail(error, "Could not replace scenes.json.");
  }
  return true;
}

bool SceneLibrary::add(std::string_view name, const fs::path &source,
                       std::string &error, SceneOptions options) {
  if (!campaign_)
    return fail(error, "Open a campaign before creating scenes.");
  const auto clean = trim(name);
  if (!validTileDistance(options.distancePerTile, options.distanceUnit))
    return fail(error, "Distance per tile must be greater than zero, in mt or inch.");
  if (!net::validField(clean, MaxSceneNameBytes, net::TextEncoding::Utf8))
    return fail(
        error,
        "Enter a scene name (1-128 UTF-8 bytes, without control characters).");
  if (scenes_.size() >= MaxScenes)
    return fail(error, "This campaign already has 128 scenes.");
  for (const auto &scene : scenes_)
    if (folded(scene.name) == folded(clean))
      return fail(error, "A scene with this name already exists.");
  std::error_code ec;
  const auto file = fs::canonical(source, ec);
  if (ec || !fs::is_regular_file(file, ec) || ec)
    return fail(error, "Choose an existing image file.");
  const auto extension = folded(file.extension().string());
  static const std::set<std::string> supported{
      ".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tga",
      ".gif", ".tif", ".tiff", ".avif", ".qoi"};
  if (!supported.contains(extension))
    return fail(error, "Choose a supported image file, such as PNG or JPEG.");
  const auto size = fs::file_size(file, ec);
  if (ec || !size || size > MaxAssetBytes)
    return fail(error,
                "Scene images must be nonempty files of at most 64 MiB.");
  auto catalog = scanCampaignAssets(*campaign_, error);
  if (!catalog)
    return false;
  uint64_t total = size;
  for (const auto &asset : catalog->files)
    total += asset.size;
  if (catalog->files.size() >= MaxCampaignAssets ||
      total > MaxCampaignAssetBytes)
    return fail(error, "This image would exceed the campaign asset limits.");
  uint32_t id = 1;
  for (const auto &scene : scenes_) {
    if (scene.id == std::numeric_limits<uint32_t>::max())
      return fail(error, "No scene IDs are available.");
    id = std::max(id, scene.id + 1);
  }
  std::optional<fs::path> destination;
  std::string relative;
  for (size_t attempt = 0; attempt <= MaxCampaignAssets; ++attempt) {
    relative = "scenes/scene-" + std::to_string(id) + extension;
    destination = checkedAssetPath(catalog->directory, relative, true, error);
    if (!destination)
      return false;
    if (!fs::exists(*destination, ec))
      break;
    if (ec || id == std::numeric_limits<uint32_t>::max())
      return fail(error, "Could not allocate a scene image filename.");
    ++id;
    destination.reset();
  }
  if (!destination)
    return fail(error,
                "Could not copy the image into the campaign assets folder.");
  if (!fs::copy_file(file, *destination, fs::copy_options::none, ec) || ec) {
    // copy_file can leave a partial file after an I/O failure. A destination
    // that appeared concurrently belongs to someone else and must be kept.
    if (ec != std::errc::file_exists) {
      std::error_code cleanup;
      fs::remove(*destination, cleanup);
    }
    return fail(error,
                "Could not copy the image into the campaign assets folder.");
  }
  if (fs::file_size(*destination, ec) != size || ec) {
    fs::remove(*destination, ec);
    return fail(
        error,
        "The image changed while copying. Try creating the scene again.");
  }
  auto updated = scenes_;
  const bool main = options.mainScene || updated.empty();
  if (main)
    for (auto &scene : updated)
      scene.mainScene = false;
  updated.push_back({id, clean, relative, 0, options.gridless, main,
                     options.distancePerTile, options.distanceUnit});
  if (!save(updated, error)) {
    fs::remove(*destination, ec);
    return false;
  }
  scenes_ = std::move(updated);
  error.clear();
  return true;
}

bool SceneLibrary::setLighting(uint32_t id, SceneLighting lighting, std::string &error) {
  if (!validLighting(lighting)) return fail(error, "Invalid walls or light sources.");
  auto updated = scenes_;
  auto scene = std::find_if(updated.begin(), updated.end(),
                            [id](const auto &s) { return s.id == id; });
  if (scene == updated.end() || !scene->allowsTokens())
    return fail(error, "Lighting requires a scene with a configured grid.");
  scene->lighting = std::move(lighting);
  if (!save(updated, error)) return false;
  scenes_ = std::move(updated);
  error.clear();
  return true;
}

bool SceneLibrary::setTileDistance(uint32_t id, double value, DistanceUnit unit,
                                   std::string &error) {
  if (!validTileDistance(value, unit))
    return fail(error,
                "Distance per tile must be greater than zero, in mt or inch.");
  auto updated = scenes_;
  auto scene = std::find_if(updated.begin(), updated.end(),
                            [id](const auto &s) { return s.id == id; });
  if (scene == updated.end())
    return fail(error, "Select an existing scene.");
  scene->distancePerTile = value;
  scene->distanceUnit = unit;
  if (!save(updated, error))
    return false;
  scenes_ = std::move(updated);
  error.clear();
  return true;
}

bool SceneLibrary::setTileSize(uint32_t id, double size, std::string &error) {
  if (!std::isfinite(size) || size <= 0)
    return fail(error, "Tile size must be a finite value greater than zero.");
  auto updated = scenes_;
  auto scene = std::find_if(updated.begin(), updated.end(),
                            [id](const auto &scene) { return scene.id == id; });
  if (scene == updated.end())
    return fail(error, "Select an existing scene.");
  if (scene->tileSize == size)
    return true;
  scene->tileSize = size;
  if (!save(updated, error))
    return false;
  scenes_ = std::move(updated);
  error.clear();
  return true;
}
uint32_t SceneLibrary::mainSceneId() const {
  for (const auto &scene : scenes_)
    if (scene.mainScene)
      return scene.id;
  return scenes_.empty() ? 0 : scenes_.front().id;
}

bool SceneLibrary::setGridless(uint32_t id, bool gridless, std::string &error) {
  auto updated = scenes_;
  auto scene = std::find_if(updated.begin(), updated.end(),
                            [id](const auto &s) { return s.id == id; });
  if (scene == updated.end())
    return fail(error, "Select an existing scene.");
  scene->gridless = gridless;
  if (!save(updated, error))
    return false;
  scenes_ = std::move(updated);
  error.clear();
  return true;
}

bool SceneLibrary::setMainScene(uint32_t id, std::string &error) {
  auto updated = scenes_;
  if (std::none_of(updated.begin(), updated.end(),
                   [id](const auto &s) { return s.id == id; }))
    return fail(error, "Select an existing scene.");
  for (auto &scene : updated)
    scene.mainScene = scene.id == id;
  if (!save(updated, error))
    return false;
  scenes_ = std::move(updated);
  error.clear();
  return true;
}
} // namespace vtt
