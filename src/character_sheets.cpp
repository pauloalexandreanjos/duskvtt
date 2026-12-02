#include "character_sheets.hpp"
#include "campaign_library.hpp"
#include "event_parser.hpp"
#include "json_reader.hpp"
#include "tokens.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <variant>

namespace vtt {
namespace {
bool fail(std::string &error, std::string message) {
  error = std::move(message);
  return false;
}
std::string folded(std::string s) {
  for (auto &c : s)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return s;
}
bool text(std::string_view s, size_t max, bool empty = false) {
  return (empty && s.empty()) ||
         net::validField(s, max, net::TextEncoding::Utf8);
}
struct Json {
  using Object = std::map<std::string, Json>;
  using Array = std::vector<Json>;
  std::variant<double, std::string, Object, Array> data;
  const Object &object() const { return std::get<Object>(data); }
  const Array &array() const { return std::get<Array>(data); }
  std::string string() const { return std::get<std::string>(data); }
  double number() const { return std::get<double>(data); }
  uint32_t id() const {
    const auto n = number();
    if (n < 0 || n > UINT32_MAX || std::floor(n) != n)
      throw std::runtime_error("id");
    return uint32_t(n);
  }
  const Json &at(const char *key) const { return object().at(key); }
  void keys(std::initializer_list<const char *> names) const {
    if (object().size() != names.size())
      throw std::runtime_error("keys");
    for (auto name : names)
      if (!object().contains(name))
        throw std::runtime_error("key");
  }
};
Json read(detail::JsonReader &r, unsigned depth, unsigned &nodes) {
  if (depth > 12 || ++nodes > 15000)
    throw std::runtime_error("size");
  if (r.consume('{')) {
    Json::Object out;
    if (!r.consume('}'))
      do {
        auto key = r.string();
        if (!key || !r.consume(':') || out.contains(*key))
          throw std::runtime_error("object");
        out.emplace(*key, read(r, depth + 1, nodes));
        if (r.consume('}'))
          break;
        if (!r.consume(','))
          throw std::runtime_error("comma");
      } while (true);
    return {out};
  }
  if (r.consume('[')) {
    Json::Array out;
    if (!r.consume(']'))
      do {
        out.push_back(read(r, depth + 1, nodes));
        if (r.consume(']'))
          break;
        if (!r.consume(','))
          throw std::runtime_error("comma");
      } while (true);
    return {out};
  }
  if (auto s = r.string())
    return {*s};
  if (auto n = r.number())
    return {*n};
  throw std::runtime_error("value");
}
bool valid(const PlayersData &data, bool legacy = false) {
  if (data.sheets.size() > (legacy ? 16u : 1u) || data.players.size() > 64)
    return false;
  std::set<uint32_t> ids;
  std::set<std::string> names;
  for (const auto &s : data.sheets) {
    if (!s.id || !ids.insert(s.id).second || !text(s.name, 128) ||
        !names.insert(folded(s.name)).second || !validAssetPath(s.pdf) ||
        !isPdfAsset(s.pdf) || s.attributes.size() > 64 || s.fields.size() > 128)
      return false;
    std::set<uint32_t> attributes, fields;
    std::set<CharacterAttributeRole> roles;
    std::set<std::string> attributeNames;
    for (const auto &a : s.attributes)
      if (!a.id || !attributes.insert(a.id).second || !text(a.name, 64) ||
          !attributeNames.insert(folded(a.name)).second ||
          !text(a.defaultValue, 256, true) ||
          uint8_t(a.role) > uint8_t(CharacterAttributeRole::MaxHealth) ||
          (a.role != CharacterAttributeRole::Generic &&
           (!roles.insert(a.role).second ||
            !validRequiredValue(a.role, a.defaultValue))))
        return false;
    if (!legacy && (!characterAttribute(s, CharacterAttributeRole::Name) ||
                    !characterAttribute(s, CharacterAttributeRole::MaxHealth)))
      return false;
    for (const auto &a : s.attributes)
      if (a.role != CharacterAttributeRole::Generic &&
          std::none_of(s.fields.begin(), s.fields.end(), [&](const auto &f) {
            return f.attribute == a.id && f.kind == CharacterFieldKind::Text;
          }))
        return false;
    for (const auto &f : s.fields)
      if (!f.id || !fields.insert(f.id).second || !text(f.name, 64) ||
          !f.page || f.page > 100000 || !text(f.defaultValue, 256, true) ||
          (f.kind == CharacterFieldKind::Checkbox && !f.defaultValue.empty() &&
           f.defaultValue != "true" && f.defaultValue != "false") ||
          (f.attribute && !attributes.contains(f.attribute)) ||
          (f.kind == CharacterFieldKind::Checkbox &&
           std::any_of(s.attributes.begin(), s.attributes.end(),
                       [&](const auto &a) {
                         return a.id == f.attribute &&
                                a.role != CharacterAttributeRole::Generic;
                       })) ||
          !std::isfinite(f.x + f.y + f.width + f.height) || f.x < 0 ||
          f.y < 0 || f.width <= 0 || f.height <= 0 ||
          f.x + f.width > 1.000001 || f.y + f.height > 1.000001 ||
          (f.kind != CharacterFieldKind::Text &&
           f.kind != CharacterFieldKind::Checkbox))
        return false;
  }
  names.clear();
  for (const auto &p : data.players) {
    const auto *s = findSheet(data, p.sheet);
    if (!s || !net::validField(p.name, 32) ||
        !names.insert(folded(p.name)).second)
      return false;
    for (const auto &[id, value] : p.attributes)
      if (!text(value, 256, true) ||
          std::none_of(s->attributes.begin(), s->attributes.end(),
                       [&](auto &a) { return a.id == id; }))
        return false;
    for (const auto &a : s->attributes)
      if (auto it = p.attributes.find(a.id);
          it != p.attributes.end() && !validRequiredValue(a.role, it->second))
        return false;
    for (const auto &[id, value] : p.fields)
      if (!text(value, 256, true) ||
          std::none_of(s->fields.begin(), s->fields.end(),
                       [&](auto &f) { return f.id == id && !f.attribute; }))
        return false;
  }
  return true;
}
void values(std::ostream &out, const std::map<uint32_t, std::string> &map) {
  out << '{';
  bool comma = false;
  for (const auto &[id, value] : map) {
    if (comma)
      out << ',';
    comma = true;
    out << std::quoted(std::to_string(id)) << ':' << std::quoted(value);
  }
  out << '}';
}
} // namespace
const CharacterSheet *findSheet(const PlayersData &data, uint32_t id) {
  for (const auto &sheet : data.sheets)
    if (sheet.id == id)
      return &sheet;
  return nullptr;
}
const CharacterPlayer *findCharacter(const PlayersData &data,
                                     std::string_view name) {
  for (const auto &player : data.players)
    if (folded(player.name) == folded(std::string(name)))
      return &player;
  return nullptr;
}
std::string characterValue(const CharacterSheet &sheet,
                           const CharacterPlayer *player,
                           const CharacterField &field) {
  if (player) {
    const auto &map = field.attribute ? player->attributes : player->fields;
    if (auto it = map.find(field.attribute ? field.attribute : field.id);
        it != map.end())
      return it->second;
  }
  for (const auto &a : sheet.attributes)
    if (a.id == field.attribute)
      return a.defaultValue;
  return !field.defaultValue.empty()                  ? field.defaultValue
         : field.kind == CharacterFieldKind::Checkbox ? "false"
                                                      : "";
}
std::string encodePlayers(const PlayersData &data) {
  std::ostringstream out;
  out << std::setprecision(17) << "{\"version\":1,\"sheets\":[";
  bool comma = false;
  for (const auto &s : data.sheets) {
    if (comma)
      out << ',';
    comma = true;
    out << "{\"id\":" << s.id << ",\"name\":" << std::quoted(s.name)
        << ",\"pdf\":" << std::quoted(s.pdf) << ",\"attributes\":[";
    bool sep = false;
    for (const auto &a : s.attributes) {
      if (sep)
        out << ',';
      sep = true;
      out << "{\"id\":" << a.id << ",\"name\":" << std::quoted(a.name)
          << ",\"default\":" << std::quoted(a.defaultValue)
          << ",\"role\":" << unsigned(a.role) << '}';
    }
    out << "],\"fields\":[";
    sep = false;
    for (const auto &f : s.fields) {
      if (sep)
        out << ',';
      sep = true;
      out << "{\"id\":" << f.id << ",\"name\":" << std::quoted(f.name)
          << ",\"page\":" << f.page << ",\"attribute\":" << f.attribute
          << ",\"kind\":\""
          << (f.kind == CharacterFieldKind::Text ? "text" : "checkbox")
          << "\",\"x\":" << f.x << ",\"y\":" << f.y << ",\"width\":" << f.width
          << ",\"height\":" << f.height
          << ",\"default\":" << std::quoted(f.defaultValue) << '}';
    }
    out << "]}";
  }
  out << "],\"players\":[";
  comma = false;
  for (const auto &p : data.players) {
    if (comma)
      out << ',';
    comma = true;
    out << "{\"name\":" << std::quoted(p.name) << ",\"sheet\":" << p.sheet
        << ",\"attributes\":";
    values(out, p.attributes);
    out << ",\"fields\":";
    values(out, p.fields);
    out << '}';
  }
  out << "]}\n";
  return out.str();
}
bool validRequiredValue(CharacterAttributeRole role, std::string_view value) {
  if (role == CharacterAttributeRole::Generic)
    return true;
  if (role == CharacterAttributeRole::Name)
    return net::validField(value, MaxEntityNameBytes,
                           net::TextEncoding::Utf8) &&
           value.find_first_not_of(' ') != std::string_view::npos;
  uint32_t health = 0;
  const auto parsed =
      std::from_chars(value.data(), value.data() + value.size(), health);
  return parsed.ec == std::errc{} &&
         parsed.ptr == value.data() + value.size() && health >= 1 &&
         health <= MaxEntityHealth;
}
const CharacterAttribute *characterAttribute(const CharacterSheet &sheet,
                                             CharacterAttributeRole role) {
  for (const auto &a : sheet.attributes)
    if (a.role == role)
      return &a;
  return nullptr;
}
bool ensureRequiredAttributes(CharacterSheet &sheet, std::string &error) {
  for (auto role :
       {CharacterAttributeRole::Name, CharacterAttributeRole::MaxHealth}) {
    if (characterAttribute(sheet, role))
      continue;
    auto candidate = std::find_if(
        sheet.attributes.begin(), sheet.attributes.end(), [&](const auto &a) {
          auto name = folded(a.name);
          return a.role == CharacterAttributeRole::Generic &&
                 (role == CharacterAttributeRole::Name
                      ? (name == "name" || name == "character name")
                      : (name == "max health" || name == "maximum health" ||
                         name == "health points" || name == "max hp"));
        });
    if (candidate != sheet.attributes.end()) {
      candidate->role = role;
      if (!validRequiredValue(role, candidate->defaultValue))
        candidate->defaultValue =
            role == CharacterAttributeRole::Name ? "Player" : "1";
    } else {
      uint32_t id = 0;
      for (const auto &a : sheet.attributes)
        id = std::max(id, a.id);
      if (id == UINT32_MAX || sheet.attributes.size() >= 64)
        return fail(
            error,
            "Make room for the mandatory Name and Max Health attributes.");
      sheet.attributes.push_back(
          {id + 1, role == CharacterAttributeRole::Name ? "Name" : "Max Health",
           role == CharacterAttributeRole::Name ? "Player" : "1", role});
    }
  }
  return true;
}
CharacterSheet newCharacterSheet(std::string pdf) {
  CharacterSheet sheet{
      0,
      "Character Sheet",
      std::move(pdf),
      {{1, "Name", "Player", CharacterAttributeRole::Name},
       {2, "Max Health", "1", CharacterAttributeRole::MaxHealth}}};
  std::string error;
  ensureAttributeFields(sheet, error);
  return sheet;
}
bool ensureAttributeFields(CharacterSheet &sheet, std::string &error) {
  auto fields = sheet.fields;
  uint32_t next = 0;
  for (const auto &field : fields)
    next = std::max(next, field.id);
  for (const auto &attribute : sheet.attributes) {
    if (std::any_of(fields.begin(), fields.end(), [&](const auto &field) {
          return field.attribute == attribute.id;
        }))
      continue;
    if (fields.size() >= 128 || next == UINT32_MAX)
      return fail(
          error,
          "No room for the attribute's linked field (maximum 128 fields).");
    const double top = .04 + .12 * (fields.size() % 8);
    fields.push_back({++next, 1, attribute.id, attribute.name,
                      CharacterFieldKind::Text, .02, top, .3, .045,
                      attribute.defaultValue});
  }
  sheet.fields = std::move(fields);
  error.clear();
  return true;
}
std::optional<PlayersData> decodePlayers(std::string_view input,
                                         std::string &error) {
  try {
    if (input.size() > MaxPlayersDataBytes)
      throw std::runtime_error("size");
    detail::JsonReader reader(input);
    unsigned nodes = 0;
    const auto root = read(reader, 0, nodes);
    if (!reader.end())
      throw std::runtime_error("trailing data");
    root.keys({"version", "sheets", "players"});
    if (root.at("version").id() != 1)
      throw std::runtime_error("version");
    PlayersData data;
    for (const auto &s : root.at("sheets").array()) {
      s.keys({"id", "name", "pdf", "attributes", "fields"});
      CharacterSheet sheet{s.at("id").id(), s.at("name").string(),
                           s.at("pdf").string()};
      for (const auto &a : s.at("attributes").array()) {
        if (a.object().contains("role"))
          a.keys({"id", "name", "default", "role"});
        else
          a.keys({"id", "name", "default"});
        if (a.object().contains("role") && a.at("role").id() > 2)
          throw std::runtime_error("role");
        sheet.attributes.push_back(
            {a.at("id").id(), a.at("name").string(), a.at("default").string(),
             a.object().contains("role")
                 ? CharacterAttributeRole(a.at("role").id())
                 : CharacterAttributeRole::Generic});
      }
      for (const auto &f : s.at("fields").array()) {
        if (f.object().contains("default"))
          f.keys({"id", "name", "page", "attribute", "kind", "x", "y", "width",
                  "height", "default"});
        else
          f.keys({"id", "name", "page", "attribute", "kind", "x", "y", "width",
                  "height"});
        const auto kind = f.at("kind").string();
        if (kind != "text" && kind != "checkbox")
          throw std::runtime_error("kind");
        sheet.fields.push_back(
            {f.at("id").id(), f.at("page").id(), f.at("attribute").id(),
             f.at("name").string(),
             kind == "text" ? CharacterFieldKind::Text
                            : CharacterFieldKind::Checkbox,
             f.at("x").number(), f.at("y").number(), f.at("width").number(),
             f.at("height").number(),
             f.object().contains("default") ? f.at("default").string() : ""});
      }
      data.sheets.push_back(std::move(sheet));
    }
    for (const auto &p : root.at("players").array()) {
      p.keys({"name", "sheet", "attributes", "fields"});
      CharacterPlayer player{p.at("name").string(), p.at("sheet").id()};
      for (const auto &key : {"attributes", "fields"})
        for (const auto &[id, value] : p.at(key).object()) {
          uint32_t number = 0;
          const auto parsed =
              std::from_chars(id.data(), id.data() + id.size(), number);
          if (!number || parsed.ec != std::errc{} ||
              parsed.ptr != id.data() + id.size() ||
              id != std::to_string(number))
            throw std::runtime_error("id");
          (std::string_view(key) == "attributes" ? player.attributes
                                                 : player.fields)[number] =
              value.string();
        }
      data.players.push_back(std::move(player));
    }
    if (!valid(data, true))
      throw std::runtime_error("schema");
    error.clear();
    return data;
  } catch (const std::exception &) {
    error = "Invalid players.json: check sheet fields, attributes and player "
            "assignments.";
    return {};
  }
}
bool CharacterSheets::open(const Campaign &campaign, std::string &error) {
  const auto path = campaign.directory / "players.json";
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && !std::filesystem::exists(status))) {
    CharacterSheets fresh;
    fresh.campaign_ = campaign;
    if (!fresh.commit({}, error))
      return false;
    *this = std::move(fresh);
    return true;
  }
  if (ec || !std::filesystem::is_regular_file(status) ||
      std::filesystem::is_symlink(status) ||
      std::filesystem::file_size(path, ec) > MaxPlayersDataBytes || ec)
    return fail(error,
                "players.json must be a regular file of at most 60 KiB.");
  std::ifstream input(path, std::ios::binary);
  std::string content((std::istreambuf_iterator<char>(input)), {});
  auto loaded = decodePlayers(content, error);
  if (!loaded)
    return false;
  if (loaded->sheets.size() > 1) {
    // Keep an exact copy before converting older multi-template campaigns.
    // The first layout becomes the campaign sheet; values with matching names
    // are carried across from the other layouts, whose IDs are independent.
    auto single = *loaded;
    single.sheets.resize(1);
    const auto &sheet = single.sheets.front();
    for (auto &player : single.players) {
      if (player.sheet == sheet.id)
        continue;
      const auto *source = findSheet(*loaded, player.sheet);
      CharacterPlayer converted{player.name, sheet.id};
      for (const auto &attribute : sheet.attributes)
        for (const auto &old : source->attributes)
          if (folded(old.name) == folded(attribute.name)) {
            const auto value = player.attributes.find(old.id);
            converted.attributes[attribute.id] =
                value == player.attributes.end() ? old.defaultValue
                                                 : value->second;
          }
      for (const auto &field : sheet.fields)
        if (!field.attribute)
          for (const auto &old : source->fields)
            if (old.kind == field.kind &&
                folded(old.name) == folded(field.name))
              converted.fields[field.id] =
                  characterValue(*source, &player, old);
      player = std::move(converted);
    }
    const auto backup =
        campaign.directory /
        ("players-multiple-sheets-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".json");
    if (!std::filesystem::copy_file(path, backup, ec) || ec)
      return fail(error,
                  "Could not back up the previous multi-sheet players.json.");
    CharacterSheets migrated;
    migrated.campaign_ = campaign;
    for (auto &layout : single.sheets)
      if (!ensureRequiredAttributes(layout, error) ||
          !ensureAttributeFields(layout, error))
        return false;
    if (!migrated.commit(std::move(single), error))
      return false;
    *this = std::move(migrated);
    return true;
  }
  auto migrated = *loaded;
  for (auto &sheet : migrated.sheets)
    if (!ensureRequiredAttributes(sheet, error) ||
        !ensureAttributeFields(sheet, error))
      return false;
  campaign_ = campaign;
  if (migrated != *loaded)
    return commit(std::move(migrated), error);
  data_ = std::move(*loaded);
  return true;
}
bool CharacterSheets::commit(PlayersData data, std::string &error) {
  if (!campaign_)
    return fail(error, "Open a stored campaign first.");
  if (!valid(data))
    return fail(
        error,
        "Invalid character sheet: check names, links and field positions.");
  const auto encoded = encodePlayers(data);
  if (encoded.size() > MaxPlayersDataBytes)
    return fail(error, "Character sheet data exceeds 60 KiB.");
  const auto path = campaign_->directory / "players.json";
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory)
    ec.clear();
  if (ec || (std::filesystem::exists(status) &&
             (!std::filesystem::is_regular_file(status) ||
              std::filesystem::is_symlink(status))))
    return fail(
        error,
        "Cannot replace players.json: destination is not a regular file.");
  static std::atomic_uint64_t sequence{0};
  const auto temporary =
      campaign_->directory /
      (".players-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(++sequence) + ".tmp");
  {
    std::ofstream output(temporary, std::ios::binary);
    output << encoded;
    output.close();
    if (!output) {
      std::filesystem::remove(temporary, ec);
      return fail(error, "Could not save players.json.");
    }
  }
  std::filesystem::rename(temporary, path, ec);
  if (ec) {
    std::filesystem::remove(temporary, ec);
    return fail(error, "Could not replace players.json.");
  }
  data_ = std::move(data);
  error.clear();
  return true;
}
bool CharacterSheets::saveSheet(CharacterSheet sheet, std::string &error) {
  auto data = data_;
  if (sheet.id && !data.sheets.empty())
    for (const auto &old : data.sheets.front().attributes)
      if (old.role != CharacterAttributeRole::Generic &&
          std::none_of(sheet.attributes.begin(), sheet.attributes.end(),
                       [&](const auto &a) {
                         return a.id == old.id && a.role == old.role;
                       }))
        return fail(error, "Name and Max Health attributes are mandatory.");
  if (!ensureRequiredAttributes(sheet, error) ||
      !ensureAttributeFields(sheet, error))
    return false;
  if (!sheet.id) {
    if (!data.sheets.empty())
      return fail(
          error,
          "A campaign supports one character sheet. Edit the existing sheet.");
    for (const auto &s : data.sheets) {
      if (s.id == UINT32_MAX)
        return fail(error, "No sheet IDs available.");
      sheet.id = std::max(sheet.id, s.id);
    }
    ++sheet.id;
    data.sheets.push_back(sheet);
  } else {
    auto it = std::find_if(data.sheets.begin(), data.sheets.end(),
                           [&](auto &s) { return s.id == sheet.id; });
    if (it == data.sheets.end())
      return fail(error, "Character sheet no longer exists.");
    *it = sheet;
  }
  for (auto &p : data.players)
    if (p.sheet == sheet.id) {
      std::erase_if(p.attributes, [&](auto &v) {
        return std::none_of(sheet.attributes.begin(), sheet.attributes.end(),
                            [&](auto &a) { return a.id == v.first; });
      });
      std::erase_if(p.fields, [&](auto &v) {
        return std::none_of(
            sheet.fields.begin(), sheet.fields.end(),
            [&](auto &f) { return f.id == v.first && !f.attribute; });
      });
    }
  return commit(std::move(data), error);
}
bool CharacterSheets::assign(std::string_view name, uint32_t sheet,
                             std::string &error) {
  const auto first = name.find_first_not_of(" ");
  if (first == std::string_view::npos)
    return fail(error, "Enter a player login name.");
  name = name.substr(first, name.find_last_not_of(" ") - first + 1);
  auto data = data_;
  auto found =
      std::find_if(data.players.begin(), data.players.end(), [&](auto &p) {
        return folded(p.name) == folded(std::string(name));
      });
  if (found == data.players.end())
    data.players.push_back({std::string(name), sheet});
  else if (found->sheet != sheet)
    *found = {found->name, sheet};
  return commit(std::move(data), error);
}
bool CharacterSheets::setValue(std::string_view name, uint32_t sheet,
                               uint32_t field, std::string value,
                               std::string &error) {
  return setValues(name, sheet, {{field, std::move(value)}}, error);
}
bool CharacterSheets::setValues(std::string_view name, uint32_t sheet,
                                const std::map<uint32_t, std::string> &values,
                                std::string &error) {
  if (values.size() > 128)
    return fail(error, "Too many character field values.");
  auto data = data_;
  const auto *s = findSheet(data, sheet);
  auto p = std::find_if(data.players.begin(), data.players.end(), [&](auto &p) {
    return folded(p.name) == folded(std::string(name));
  });
  if (!s || p == data.players.end() || p->sheet != sheet)
    return fail(error, "This player has no assigned sheet.");
  std::map<uint32_t, std::string> linked;
  for (const auto &[id, value] : values) {
    auto f = std::find_if(s->fields.begin(), s->fields.end(),
                          [&](auto &f) { return f.id == id; });
    if (f == s->fields.end() || !text(value, 256, true) ||
        (f->kind == CharacterFieldKind::Checkbox && value != "true" &&
         value != "false"))
      return fail(error, "Invalid character field value.");
    if (f->attribute) {
      auto [it, inserted] = linked.emplace(f->attribute, value);
      if (!inserted && it->second != value)
        return fail(error, "Linked fields must have the same value.");
    }
    (f->attribute ? p->attributes
                  : p->fields)[f->attribute ? f->attribute : id] = value;
  }
  // Every field sharing a checkbox attribute must remain a valid checkbox.
  for (const auto &f : s->fields)
    if (f.kind == CharacterFieldKind::Checkbox && f.attribute &&
        linked.contains(f.attribute) && linked.at(f.attribute) != "true" &&
        linked.at(f.attribute) != "false")
      return fail(error, "Checkbox attributes must be true or false.");
  for (const auto &a : s->attributes)
    if (auto it = p->attributes.find(a.id);
        it != p->attributes.end() && !validRequiredValue(a.role, it->second))
      return fail(error, "Name is required (1-48 UTF-8 bytes); Max Health must "
                         "be a whole number from 1 to 1000000.");
  return commit(std::move(data), error);
}
} // namespace vtt
