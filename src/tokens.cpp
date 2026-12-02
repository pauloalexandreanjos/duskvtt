#include "tokens.hpp"
#include "event_parser.hpp"
#include "json_reader.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

namespace vtt {
namespace {
bool fail(std::string &error, std::string message) {
  error = std::move(message);
  return false;
}
bool readTokens(std::string_view text, std::vector<Token> &tokens,
                uint8_t &dmIcon, TokenVisibility &visibility) {
  detail::JsonReader r(text);
  if (!r.consume('{'))
    return false;
  std::set<std::string> keys;
  do {
    auto key = r.string();
    if (!key || !keys.insert(*key).second || !r.consume(':'))
      return false;
    if (*key == "version") {
      if (r.integer() != 1)
        return false;
    } else if (*key == "dmIcon") {
      const auto value = r.integer();
      if (!value || *value >= DmPortraits.size())
        return false;
      dmIcon = uint8_t(*value);
    } else if (*key == "showTokenNames" || *key == "showTokenHealth") {
      const auto value = r.boolean();
      if (!value)
        return false;
      (*key == "showTokenNames" ? visibility.names : visibility.health) =
          *value;
    } else if (*key == "tokens") {
      if (!r.consume('['))
        return false;
      if (!r.consume(']')) {
        do {
          if (tokens.size() >= MaxTokens || !r.consume('{'))
            return false;
          Token token;
          std::set<std::string> fields;
          do {
            auto field = r.string();
            if (!field || !fields.insert(*field).second || !r.consume(':'))
              return false;
            if (*field == "id" || *field == "scene" || *field == "portrait") {
              auto value = r.integer();
              if (!value)
                return false;
              if (*field == "id")
                token.id = *value;
              else if (*field == "scene")
                token.scene = *value;
              else {
                if (*value >= TokenPortraits.size())
                  return false;
                token.portrait = uint8_t(*value);
              }
            } else if (*field == "x" || *field == "y") {
              auto value = r.number();
              if (!value)
                return false;
              (*field == "x" ? token.x : token.y) = *value;
            } else if (*field == "lightRange") {
              auto value = r.number();
              if (!value) return false;
              token.lightRange = *value;
            } else if (*field == "name") {
              const auto name = r.string();
              if (!name)
                return false;
              token.name = *name;
            } else if (*field == "maxHealth" || *field == "health" ||
                       *field == "kind") {
              const auto value = r.integer();
              if (!value)
                return false;
              if (*field == "maxHealth")
                token.maxHealth = *value;
              else if (*field == "health")
                token.health = *value;
              else {
                if (*value > uint32_t(EntityKind::Monster))
                  return false;
                token.kind = EntityKind(*value);
              }
            } else if (*field == "owner") {
              auto owner = r.string();
              if (!owner)
                return false;
              token.owner = *owner;
            } else if (*field == "characterLinked") {
              auto linked = r.boolean();
              if (!linked)
                return false;
              token.characterLinked = *linked;
            } else if (*field == "selected") {
              auto selected = r.boolean();
              if (!selected)
                return false;
              token.selected = *selected;
            } else
              return false;
            if (r.consume('}'))
              break;
            if (!r.consume(','))
              return false;
          } while (true);
          if (!fields.contains("id") || !fields.contains("scene") ||
              !fields.contains("portrait") || !fields.contains("x") ||
              !fields.contains("y"))
            return false;
          tokens.push_back(token);
          if (r.consume(']'))
            break;
          if (!r.consume(','))
            return false;
        } while (true);
      }
    } else
      return false;
    if (r.consume('}'))
      break;
    if (!r.consume(','))
      return false;
  } while (true);
  return keys.contains("version") && keys.contains("tokens") && r.end() &&
         validTokens(tokens);
}
} // namespace
bool validTokenOwner(std::string_view name) {
  return name.empty() || (net::validField(name, 32) && name.front() != ' ' &&
                          name.back() != ' ');
}
bool tokenOwnedBy(const Token &token, std::string_view player) {
  if (player.empty() || token.owner.size() != player.size())
    return false;
  const auto lower = [](char c) {
    return c >= 'A' && c <= 'Z' ? char(c + 'a' - 'A') : c;
  };
  return std::equal(token.owner.begin(), token.owner.end(), player.begin(),
                    [&](char a, char b) { return lower(a) == lower(b); });
}
const Token *rosterToken(std::span<const Token> tokens,
                         std::string_view player) {
  const Token *first = nullptr;
  for (const auto &token : tokens)
    if (tokenOwnedBy(token, player)) {
      if (token.selected)
        return &token;
      if (!first)
        first = &token;
    }
  return first;
}
namespace {
void ensureSelections(std::vector<Token> &tokens) {
  for (auto &token : tokens)
    if (!token.owner.empty()) {
      const auto *selected = rosterToken(tokens, token.owner);
      if (selected && !selected->selected)
        tokens[size_t(selected - tokens.data())].selected = true;
    }
}
} // namespace
bool validToken(const Token &t) {
  return (!t.characterLinked ||
          (!t.owner.empty() && t.kind == EntityKind::Player)) &&
         t.id && (t.scene || !t.name.empty()) &&
         t.portrait < TokenPortraits.size() && std::isfinite(t.x) &&
         std::isfinite(t.y) && t.x >= 0 && t.y >= 0 &&
         t.x <= MaxTokenCoordinate && t.y <= MaxTokenCoordinate &&
         validTokenOwner(t.owner) && (!t.selected || !t.owner.empty()) &&
         (t.name.empty() || net::validField(t.name, MaxEntityNameBytes,
                                            net::TextEncoding::Utf8)) &&
         t.maxHealth >= 1 && t.maxHealth <= MaxEntityHealth &&
         t.health <= t.maxHealth && validLightRange(t.lightRange) &&
         uint8_t(t.kind) <= uint8_t(EntityKind::Monster);
}
std::string_view entityName(const Token &token) {
  return token.name.empty() ? TokenPortraits[token.portrait].name
                            : std::string_view(token.name);
}
bool validTokens(std::span<const Token> tokens) {
  if (tokens.size() > MaxTokens)
    return false;
  std::set<uint32_t> ids;
  for (const auto &t : tokens)
    if (!validToken(t) || !ids.insert(t.id).second)
      return false;
  for (size_t i = 0; i < tokens.size(); ++i)
    if (tokens[i].selected || tokens[i].characterLinked)
      for (size_t j = i + 1; j < tokens.size(); ++j)
        if (((tokens[i].selected && tokens[j].selected) ||
             (tokens[i].characterLinked && tokens[j].characterLinked)) &&
            tokenOwnedBy(tokens[j], tokens[i].owner))
          return false;
  return true;
}
std::optional<Point> tokenDropPoint(Point world, Point image, double size) {
  if (!std::isfinite(size) || size <= 0 || !std::isfinite(world.x) ||
      !std::isfinite(world.y) || !std::isfinite(image.x) ||
      !std::isfinite(image.y) || world.x < 0 || world.y < 0 ||
      world.x >= image.x || world.y >= image.y)
    return {};
  const double x = std::floor(world.x / size) * size;
  const double y = std::floor(world.y / size) * size;
  if (x + size > image.x || y + size > image.y)
    return {};
  return Point{float(x + size / 2), float(y + size / 2)};
}
bool TokenLibrary::open(const Campaign &campaign, std::string &error) {
  const auto path = campaign.directory / "tokens.json";
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  TokenLibrary loaded;
  loaded.campaign_ = campaign;
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && !std::filesystem::exists(status))) {
    if (!loaded.commit({}, error))
      return false;
  } else {
    if (ec || !std::filesystem::is_regular_file(status) ||
        std::filesystem::is_symlink(status) ||
        std::filesystem::file_size(path, ec) > 256 * 1024 || ec)
      return fail(
          error,
          "Cannot read tokens.json: expected a regular file under 256 KiB.");
    std::ifstream input(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(input)), {});
    if (input.bad() ||
        !readTokens(text, loaded.tokens_, loaded.dmIcon_, loaded.visibility_))
      return fail(
          error,
          "Invalid tokens.json: check token IDs, portraits and positions.");
  }
  uint32_t largest = 0;
  for (const auto &t : loaded.tokens_)
    largest = std::max(largest, t.id);
  loaded.nextId_ = largest + 1;
  *this = std::move(loaded);
  error.clear();
  return true;
}
bool TokenLibrary::commit(std::vector<Token> tokens, std::string &error,
                          std::optional<uint8_t> dmIcon,
                          std::optional<TokenVisibility> visibility) {
  const auto icon = dmIcon.value_or(dmIcon_);
  const auto shown = visibility.value_or(visibility_);
  if (!campaign_ || !validTokens(tokens) || icon >= DmPortraits.size())
    return fail(error, "Invalid token settings.");
  const auto path = campaign_->directory / "tokens.json";
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory)
    ec.clear();
  if (ec || (std::filesystem::exists(status) &&
             (!std::filesystem::is_regular_file(status) ||
              std::filesystem::is_symlink(status))))
    return fail(
        error,
        "Cannot replace tokens.json: destination is not a regular file.");
  static std::atomic_uint64_t sequence{0};
  const auto temporary =
      campaign_->directory /
      (".tokens-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(++sequence) + ".tmp");
  {
    std::ofstream output(temporary, std::ios::binary);
    output << "{\n  \"version\": 1,\n  \"dmIcon\": " << unsigned(icon)
           << ",\n  \"showTokenNames\": " << (shown.names ? "true" : "false")
           << ",\n  \"showTokenHealth\": " << (shown.health ? "true" : "false")
           << ",\n  \"tokens\": [" << std::setprecision(17);
    for (size_t i = 0; i < tokens.size(); ++i) {
      const auto &t = tokens[i];
      output << (i ? ",\n" : "\n") << "    {\"id\": " << t.id
             << ", \"scene\": " << t.scene
             << ", \"portrait\": " << unsigned(t.portrait) << ", \"x\": " << t.x
             << ", \"y\": " << t.y << ", \"owner\": " << std::quoted(t.owner)
             << ", \"selected\": " << (t.selected ? "true" : "false")
             << ", \"name\": " << std::quoted(t.name)
             << ", \"maxHealth\": " << t.maxHealth
             << ", \"health\": " << t.health
             << ", \"kind\": " << unsigned(t.kind) << ", \"characterLinked\": "
             << (t.characterLinked ? "true" : "false")
             << ", \"lightRange\": " << t.lightRange << '}';
    }
    output << "\n  ]\n}\n";
    output.close();
    if (!output) {
      std::filesystem::remove(temporary, ec);
      return fail(error, "Could not save tokens.json.");
    }
  }
  std::filesystem::rename(temporary, path, ec);
  if (ec) {
    std::filesystem::remove(temporary, ec);
    return fail(error, "Could not replace tokens.json.");
  }
  tokens_ = std::move(tokens);
  dmIcon_ = icon;
  visibility_ = shown;
  error.clear();
  return true;
}
bool TokenLibrary::setVisibility(TokenVisibility visibility,
                                 std::string &error) {
  return commit(tokens_, error, {}, visibility);
}
bool TokenLibrary::selectDmIcon(uint8_t icon, std::string &error) {
  return commit(tokens_, error, icon);
}
bool TokenLibrary::add(uint32_t scene, uint8_t portrait, Point center,
                       std::string &error) {
  if (tokens_.size() >= MaxTokens)
    return fail(error, "This campaign already has 512 tokens.");
  if (!nextId_)
    return fail(error, "No token IDs remain.");
  auto updated = tokens_;
  updated.push_back({nextId_, scene, portrait, center.x, center.y});
  if (!commit(std::move(updated), error))
    return false;
  ++nextId_;
  return true;
}
bool TokenLibrary::move(uint32_t id, Point center, std::string &error) {
  auto updated = tokens_;
  for (auto &t : updated)
    if (t.id == id) {
      t.x = center.x;
      t.y = center.y;
      return commit(std::move(updated), error);
    }
  return fail(error, "That token no longer exists.");
}
bool TokenLibrary::remove(uint32_t id, std::string &error) {
  for (const auto &t : tokens_)
    if (t.id == id && t.characterLinked)
      return fail(error, "Player entities are permanent. Remove the token from "
                         "the table instead.");
  auto updated = tokens_;
  if (!std::erase_if(updated, [&](const auto &t) { return t.id == id; }))
    return fail(error, "That token no longer exists.");
  ensureSelections(updated);
  return commit(std::move(updated), error);
}
bool TokenLibrary::assign(uint32_t id, std::string_view player,
                          std::string &error) {
  if (!validTokenOwner(player))
    return fail(error, "Invalid player name.");
  auto updated = tokens_;
  for (auto &token : updated)
    if (token.id == id) {
      if (token.characterLinked && !tokenOwnedBy(token, player))
        return fail(error, "A character token always belongs to its player.");
      if (!tokenOwnedBy(token, player)) {
        token.owner = player;
        token.selected = false;
      }
      ensureSelections(updated);
      return commit(std::move(updated), error);
    }
  return fail(error, "That token no longer exists.");
}
bool TokenLibrary::select(uint32_t id, std::string_view player,
                          std::string &error) {
  const auto found =
      std::find_if(tokens_.begin(), tokens_.end(), [&](const auto &t) {
        return t.id == id && tokenOwnedBy(t, player);
      });
  if (found == tokens_.end())
    return fail(error, "That token is not assigned to you.");
  auto updated = tokens_;
  for (auto &token : updated)
    if (tokenOwnedBy(token, player))
      token.selected = token.id == id;
  return commit(std::move(updated), error);
}
bool TokenLibrary::createEntity(std::string name, uint8_t portrait,
                                EntityKind kind, uint32_t maxHealth,
                                uint32_t health, std::string &error, double lightRange) {
  if (tokens_.size() >= MaxTokens)
    return fail(error, "This campaign already has 512 entities.");
  if (name.empty() || name.find_first_not_of(' ') == std::string::npos ||
      !nextId_)
    return fail(error, "Enter an entity name.");
  auto updated = tokens_;
  Token entity{nextId_, 0, portrait};
  entity.name = std::move(name);
  entity.maxHealth = maxHealth;
  entity.health = health;
  entity.kind = kind;
  entity.lightRange = lightRange;
  updated.push_back(std::move(entity));
  if (!commit(std::move(updated), error))
    return false;
  ++nextId_;
  return true;
}
bool TokenLibrary::editEntity(uint32_t id, std::string name, uint8_t portrait,
                              EntityKind kind, uint32_t maxHealth,
                              uint32_t health, std::string &error, double lightRange) {
  if (name.empty() || name.find_first_not_of(' ') == std::string::npos)
    return fail(error, "Enter an entity name.");
  auto updated = tokens_;
  for (auto &entity : updated)
    if (entity.id == id) {
      if (entity.characterLinked &&
          (entity.name != name || entity.maxHealth != maxHealth ||
           kind != EntityKind::Player))
        return fail(error,
                    "Edit player Name and Max Health in the character sheet.");
      entity.name = std::move(name);
      entity.portrait = portrait;
      entity.kind = kind;
      entity.maxHealth = maxHealth;
      entity.health = health;
      entity.lightRange = lightRange;
      return commit(std::move(updated), error);
    }
  return fail(error, "That entity no longer exists.");
}
bool TokenLibrary::ensurePlayerEntity(std::string_view player, std::string name,
                                      uint32_t maxHealth, std::string &error) {
  if (player.empty() || !validTokenOwner(player))
    return fail(error, "Invalid player login.");
  auto updated = tokens_;
  auto found = std::find_if(updated.begin(), updated.end(), [&](const auto &t) {
    return t.characterLinked && tokenOwnedBy(t, player);
  });
  // Adopt an existing player entity from campaigns predating sheet links.
  if (found == updated.end())
    found = std::find_if(updated.begin(), updated.end(), [&](const auto &t) {
      return t.kind == EntityKind::Player && tokenOwnedBy(t, player);
    });
  const bool created = found == updated.end();
  if (created) {
    if (updated.size() >= MaxTokens || !nextId_)
      return fail(error,
                  "No room for the player's entity (maximum 512 entities).");
    updated.push_back(Token{nextId_, 0, 0});
    found = std::prev(updated.end());
    found->owner = player;
    found->health = maxHealth;
  }
  found->characterLinked = true;
  found->kind = EntityKind::Player;
  found->name = std::move(name);
  found->maxHealth = maxHealth;
  found->health = std::min(found->health, maxHealth);
  ensureSelections(updated);
  if (updated == tokens_) {
    error.clear();
    return true;
  }
  if (!commit(std::move(updated), error))
    return false;
  if (created)
    ++nextId_;
  return true;
}
bool TokenLibrary::changeHealth(uint32_t id, int delta, std::string &error) {
  auto updated = tokens_;
  for (auto &entity : updated)
    if (entity.id == id) {
      entity.health =
          uint32_t(std::clamp(int64_t(entity.health) + delta, int64_t(0),
                              int64_t(entity.maxHealth)));
      return commit(std::move(updated), error);
    }
  return fail(error, "That entity no longer exists.");
}
bool TokenLibrary::placeEntity(uint32_t id, uint32_t scene, Point center,
                               std::string &error) {
  auto updated = tokens_;
  for (auto &entity : updated)
    if (entity.id == id) {
      // Legacy tokens acquire a name before being retained off the map.
      if (entity.name.empty())
        entity.name = entityName(entity);
      entity.scene = scene;
      entity.x = center.x;
      entity.y = center.y;
      return commit(std::move(updated), error);
    }
  return fail(error, "That entity no longer exists.");
}
} // namespace vtt
