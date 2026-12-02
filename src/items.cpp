#include "items.hpp"
#include "event_parser.hpp"
#include "json_reader.hpp"
#include "tokens.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <set>
namespace vtt {
bool itemOwnedBy(const Item &item, std::string_view name) {
  if (name.empty() || name.size() != item.owner.size())
    return false;
  const auto lower = [](char c) {
    return c >= 'A' && c <= 'Z' ? char(c + 'a' - 'A') : c;
  };
  return std::equal(name.begin(), name.end(), item.owner.begin(),
                    [&](char a, char b) { return lower(a) == lower(b); });
}
bool validItems(const std::vector<Item> &items) {
  if (items.size() > MaxItems)
    return false;
  std::set<uint32_t> ids;
  for (const auto &i : items)
    if (!i.id || !ids.insert(i.id).second || i.sprite >= ItemSprites.size() ||
        !net::validField(i.name, 48, net::TextEncoding::Utf8) ||
        i.name.find_first_not_of(' ') == std::string::npos ||
        !validTokenOwner(i.owner) || (i.scene && !i.owner.empty()) ||
        !std::isfinite(i.x) || !std::isfinite(i.y) || i.x < 0 || i.y < 0 ||
        i.x > MaxTokenCoordinate || i.y > MaxTokenCoordinate ||
        !validLightRange(i.lightRange))
      return false;
  return true;
}
bool ItemLibrary::open(const Campaign &campaign, std::string &error) {
  ItemLibrary loaded;
  loaded.path_ = campaign.directory / "items.json";
  std::error_code ec;
  auto status = std::filesystem::symlink_status(loaded.path_, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && !std::filesystem::exists(status))) {
    if (!loaded.replace({}, error))
      return false;
  } else {
    if (ec || !std::filesystem::is_regular_file(status) ||
        std::filesystem::is_symlink(status) ||
        std::filesystem::file_size(loaded.path_, ec) > 256 * 1024 || ec) {
      error = "Cannot read items.json: expected a regular file under 256 KiB.";
      return false;
    }
    std::ifstream file(loaded.path_, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), {});
    detail::JsonReader r(text);
    auto key = [&](const char *name) {
      return r.string() == name && r.consume(':');
    };
    bool okay = !file.bad() && r.consume('{') && key("version") &&
                r.integer() == 1 && r.consume(',') && key("items") &&
                r.consume('[');
    if (okay && !r.consume(']')) {
      do {
        Item i;
        okay = r.consume('{');
        std::set<std::string> fields;
        while (okay) {
          auto k = r.string();
          if (!k || !fields.insert(*k).second || !r.consume(':')) {
            okay = false;
            break;
          }
          if (*k == "id" || *k == "scene" || *k == "sprite") {
            auto n = r.integer();
            if (!n || (*k == "sprite" && *n >= ItemSprites.size())) {
              okay = false;
              break;
            }
            if (*k == "id")
              i.id = *n;
            else if (*k == "scene")
              i.scene = *n;
            else
              i.sprite = uint8_t(*n);
          } else if (*k == "name" || *k == "owner") {
            auto s = r.string();
            if (!s) {
              okay = false;
              break;
            }
            (*k == "name" ? i.name : i.owner) = *s;
          } else if (*k == "x" || *k == "y" || *k == "lightRange") {
            auto n = r.number();
            if (!n) {
              okay = false;
              break;
            }
            (*k == "x" ? i.x : *k == "y" ? i.y : i.lightRange) = *n;
          } else if (*k == "pickable" || *k == "draggable") {
            auto b = r.boolean();
            if (!b) {
              okay = false;
              break;
            }
            (*k == "pickable" ? i.pickable : i.draggable) = *b;
          } else {
            okay = false;
            break;
          }
          if (!r.consume(','))
            break;
        }
        okay = okay && fields.size() == 10 && r.consume('}');
        if (!okay || loaded.items_.size() >= MaxItems) {
          okay = false;
          break;
        }
        loaded.items_.push_back(i);
      } while (r.consume(','));
      okay = okay && r.consume(']');
    }
    if (!okay || !r.consume('}') || !r.end() || !validItems(loaded.items_)) {
      error = "Invalid items.json.";
      return false;
    }
  }
  *this = std::move(loaded);
  error.clear();
  return true;
}
bool ItemLibrary::replace(std::vector<Item> next, std::string &error) {
  if (!validItems(next)) {
    error = "Invalid item settings or item limit reached.";
    return false;
  }
  if (!path_.empty()) {
    std::error_code ec;
    auto status = std::filesystem::symlink_status(path_, ec);
    if (ec == std::errc::no_such_file_or_directory)
      ec.clear();
    if (ec || (std::filesystem::exists(status) &&
               (!std::filesystem::is_regular_file(status) ||
                std::filesystem::is_symlink(status)))) {
      error = "Cannot replace items.json.";
      return false;
    }
    static std::atomic_uint64_t seq{0};
    auto tmp =
        path_.parent_path() /
        (".items-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()) +
         "-" + std::to_string(++seq) + ".tmp");
    std::ofstream out(tmp, std::ios::binary);
    out << "{\n\"version\":1,\n\"items\":[" << std::setprecision(17);
    for (size_t n = 0; n < next.size(); ++n) {
      auto &i = next[n];
      out << (n ? ",\n" : "\n") << "{\"id\":" << i.id
          << ",\"scene\":" << i.scene << ",\"sprite\":" << unsigned(i.sprite)
          << ",\"name\":" << std::quoted(i.name)
          << ",\"owner\":" << std::quoted(i.owner) << ",\"x\":" << i.x
          << ",\"y\":" << i.y << ",\"lightRange\":" << i.lightRange
          << ",\"pickable\":" << (i.pickable ? "true" : "false")
          << ",\"draggable\":" << (i.draggable ? "true" : "false") << "}";
    }
    out << "\n]}\n";
    out.close();
    if (!out) {
      std::filesystem::remove(tmp, ec);
      error = "Could not save items.json.";
      return false;
    }
    std::filesystem::rename(tmp, path_, ec);
    if (ec) {
      std::filesystem::remove(tmp, ec);
      error = "Could not replace items.json.";
      return false;
    }
  }
  items_ = std::move(next);
  error.clear();
  return true;
}
} // namespace vtt
