#include "lighting.hpp"
#include "event_parser.hpp"
#include "json_reader.hpp"
#include "scenes.hpp"
#include <charconv>
#include <iomanip>
#include <numbers>
#include <set>

namespace vtt {
bool validLightRange(double range) {
  return std::isfinite(range) && range >= 0 && range <= MaxLightRange;
}
double normalizeWallRotation(double degrees) {
  const double wrapped = std::fmod(degrees, 360.);
  return wrapped < 0 ? wrapped + 360 : wrapped;
}
std::optional<double> parseWallRotation(std::string_view text) {
  double result;
  const auto parsed =
      std::from_chars(text.data(), text.data() + text.size(), result);
  if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
      !std::isfinite(result))
    return {};
  return normalizeWallRotation(result);
}
std::array<Point, 4> wallCorners(const SceneWall &wall) {
  const double radians = wall.rotation * std::numbers::pi / 180;
  const double c = std::cos(radians), s = std::sin(radians);
  const double cx = wall.x + wall.width / 2, cy = wall.y + wall.height / 2;
  const auto corner = [&](double x, double y) {
    return Point{float(cx + x * c - y * s), float(cy + x * s + y * c)};
  };
  return {corner(-wall.width / 2, -wall.height / 2),
          corner(wall.width / 2, -wall.height / 2),
          corner(wall.width / 2, wall.height / 2),
          corner(-wall.width / 2, wall.height / 2)};
}
Point wallLocalPoint(const SceneWall &wall, Point world) {
  const double radians = wall.rotation * std::numbers::pi / 180;
  const double c = std::cos(radians), s = std::sin(radians);
  const double dx = world.x - (wall.x + wall.width / 2),
               dy = world.y - (wall.y + wall.height / 2);
  return {float(dx * c + dy * s + wall.width / 2),
          float(-dx * s + dy * c + wall.height / 2)};
}
bool wallContains(const SceneWall &wall, Point world, double tolerance) {
  const auto local = wallLocalPoint(wall, world);
  return local.x >= -tolerance && local.y >= -tolerance &&
         local.x <= wall.width + tolerance &&
         local.y <= wall.height + tolerance;
}
bool validLighting(const SceneLighting &lighting) {
  if (lighting.walls.size() > MaxSceneWalls ||
      lighting.lights.size() > MaxSceneLights)
    return false;
  auto coordinate = [](double v) {
    return std::isfinite(v) && v >= 0 && v <= MaxLightCoordinate;
  };
  std::set<uint32_t> walls, lights;
  for (const auto &w : lighting.walls)
    if (!w.id || !walls.insert(w.id).second || !coordinate(w.x) ||
        !coordinate(w.y) || !std::isfinite(w.width) ||
        !std::isfinite(w.height) || w.width <= 0 || w.height <= 0 ||
        !coordinate(w.x + w.width) || !coordinate(w.y + w.height) ||
        !std::isfinite(w.rotation) || w.rotation < 0 || w.rotation >= 360)
      return false;
  for (const auto &l : lighting.lights)
    if (!l.id || !lights.insert(l.id).second || !coordinate(l.x) ||
        !coordinate(l.y) || !validLightRange(l.range) ||
        !net::validField(l.name, MaxLightNameBytes, net::TextEncoding::Utf8) ||
        l.name.find_first_not_of(' ') == std::string::npos)
      return false;
  return true;
}
std::optional<double> parseLightRange(std::string_view text) {
  double result;
  const auto parsed =
      std::from_chars(text.data(), text.data() + text.size(), result);
  return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                 validLightRange(result)
             ? std::optional{result}
             : std::nullopt;
}
double lightRadiusPixels(const Scene &scene, double range) {
  if (!scene.allowsTokens() || !validLightRange(range) ||
      !std::isfinite(scene.tileSize) ||
      !validTileDistance(scene.distancePerTile, scene.distanceUnit))
    return 0;
  const double pixels = range / scene.distancePerTile * scene.tileSize;
  return std::isfinite(pixels) ? pixels : 0;
}
bool pointIlluminated(const Scene &scene, Point point,
                      std::span<const LightSource> sources) {
  if (!scene.allowsTokens() || !scene.lighting.enabled)
    return true;
  if (!std::isfinite(point.x) || !std::isfinite(point.y))
    return false;
  const auto blocked = [&](const SceneWall &wall, Point source) {
    // Clip the source-to-token segment against the wall's unrotated rectangle.
    // This also blocks lights embedded in a wall, matching the rendered mask.
    const auto from = wallLocalPoint(wall, source);
    const auto to = wallLocalPoint(wall, point);
    double enter = 0, exit = 1;
    const auto slab = [&](double origin, double delta, double extent) {
      if (delta == 0)
        return origin >= 0 && origin <= extent;
      double a = -origin / delta, b = (extent - origin) / delta;
      if (a > b)
        std::swap(a, b);
      enter = std::max(enter, a);
      exit = std::min(exit, b);
      return enter <= exit;
    };
    return slab(from.x, double(to.x) - from.x, wall.width) &&
           slab(from.y, double(to.y) - from.y, wall.height);
  };
  for (const auto &source : sources) {
    if (!std::isfinite(source.radius) || source.radius <= 0 ||
        !std::isfinite(source.center.x) || !std::isfinite(source.center.y) ||
        std::hypot(double(point.x) - source.center.x,
                   double(point.y) - source.center.y) >= source.radius)
      continue;
    if (std::none_of(
            scene.lighting.walls.begin(), scene.lighting.walls.end(),
            [&](const auto &wall) { return blocked(wall, source.center); }))
      return true;
  }
  return false;
}
bool readLighting(detail::JsonReader &r, SceneLighting &lighting) {
  if (!r.consume('{'))
    return false;
  std::set<std::string> fields;
  if (!r.consume('}'))
    do {
      auto key = r.string();
      if (!key || !fields.insert(*key).second || !r.consume(':'))
        return false;
      if (*key == "enabled") {
        const auto enabled = r.boolean();
        if (!enabled)
          return false;
        lighting.enabled = *enabled;
      } else if (*key == "walls" || *key == "lights") {
        const bool walls = *key == "walls";
        if (!r.consume('['))
          return false;
        if (!r.consume(']'))
          do {
            if ((walls ? lighting.walls.size() : lighting.lights.size()) >=
                    (walls ? MaxSceneWalls : MaxSceneLights) ||
                !r.consume('{'))
              return false;
            SceneWall wall;
            SceneLight light;
            std::set<std::string> members;
            do {
              auto member = r.string();
              if (!member || !members.insert(*member).second || !r.consume(':'))
                return false;
              if (*member == "id") {
                auto id = r.integer();
                if (!id)
                  return false;
                wall.id = light.id = *id;
              } else if (!walls && *member == "name") {
                auto name = r.string();
                if (!name)
                  return false;
                light.name = *name;
              } else {
                auto value = r.number();
                if (!value)
                  return false;
                if (*member == "x")
                  wall.x = light.x = *value;
                else if (*member == "y")
                  wall.y = light.y = *value;
                else if (walls && *member == "width")
                  wall.width = *value;
                else if (walls && *member == "height")
                  wall.height = *value;
                else if (walls && *member == "rotation")
                  wall.rotation = *value;
                else if (!walls && *member == "range")
                  light.range = *value;
                else
                  return false;
              }
              if (r.consume('}'))
                break;
              if (!r.consume(','))
                return false;
            } while (true);
            if (members.size() != 5 &&
                !(walls && members.size() == 6 && members.contains("rotation")))
              return false;
            if (walls &&
                (!members.contains("id") || !members.contains("x") ||
                 !members.contains("y") || !members.contains("width") ||
                 !members.contains("height")))
              return false;
            if (walls)
              lighting.walls.push_back(wall);
            else
              lighting.lights.push_back(std::move(light));
            if (r.consume(']'))
              break;
            if (!r.consume(','))
              return false;
          } while (true);
      } else
        return false;
      if (r.consume('}'))
        break;
      if (!r.consume(','))
        return false;
    } while (true);
  return fields.size() == 3 && validLighting(lighting);
}
void writeLighting(std::ostream &out, const SceneLighting &lighting) {
  out << "{\"enabled\":" << (lighting.enabled ? "true" : "false")
      << ",\"walls\":[";
  for (size_t i = 0; i < lighting.walls.size(); ++i) {
    const auto &w = lighting.walls[i];
    out << (i ? "," : "") << "{\"id\":" << w.id << ",\"x\":" << w.x
        << ",\"y\":" << w.y << ",\"width\":" << w.width
        << ",\"height\":" << w.height << ",\"rotation\":" << w.rotation << '}';
  }
  out << "],\"lights\":[";
  for (size_t i = 0; i < lighting.lights.size(); ++i) {
    const auto &l = lighting.lights[i];
    out << (i ? "," : "") << "{\"id\":" << l.id
        << ",\"name\":" << std::quoted(l.name) << ",\"x\":" << l.x
        << ",\"y\":" << l.y << ",\"range\":" << l.range << '}';
  }
  out << "]}";
}
} // namespace vtt
