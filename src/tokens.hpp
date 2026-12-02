#pragma once
#include "scenes.hpp"
#include <array>

namespace vtt {
inline constexpr size_t MaxTokens = 512;
inline constexpr double MaxTokenCoordinate = 1000000;
inline constexpr size_t MaxEntityNameBytes = 48;
inline constexpr uint32_t MaxEntityHealth = 1000000;
enum class EntityKind : uint8_t { Npc, Player, Monster };
inline constexpr std::array<std::string_view, 4> TokenSpriteSheets{
    "tokens", "monsters1", "monsters2", "monsters3"};
struct TokenPortrait {
  std::string_view name, label;
  size_t sheet;
};
// Portrait order is persisted and sent over the network. Append new choices.
inline constexpr std::array<TokenPortrait, 76> TokenPortraits{{
    {"human-warrior", "Human", 0},
    {"red-haired-elf", "Red Elf", 0},
    {"dwarf", "Dwarf", 0},
    {"silver-haired-elf", "Silver Elf", 0},
    {"goblin-hooded", "Hooded Goblin", 1},
    {"goblin-tinkerer", "Goblin Tinkerer", 1},
    {"orc-warrior", "Orc Warrior", 1},
    {"orc-brute", "Orc Brute", 1},
    {"troll", "Troll", 1},
    {"ogre", "Ogre", 1},
    {"minotaur", "Minotaur", 1},
    {"minotaur-raging", "Raging Minotaur", 1},
    {"red-dragon", "Red Dragon", 1},
    {"gray-dragon", "Gray Dragon", 1},
    {"wereboar", "Wereboar", 1},
    {"werewolf-brown", "Brown Werewolf", 1},
    {"skeleton-warrior", "Skeleton Warrior", 1},
    {"lich", "Lich", 1},
    {"zombie", "Zombie", 1},
    {"mummy", "Mummy", 1},
    {"vampire", "Vampire", 1},
    {"death-knight", "Death Knight", 1},
    {"giant-spider", "Giant Spider", 1},
    {"giant-scorpion", "Giant Scorpion", 1},
    {"giant-snake", "Giant Snake", 1},
    {"beholder", "Beholder", 1},
    {"slime", "Slime", 1},
    {"stone-golem", "Stone Golem", 1},
    {"gray-wolf", "Gray Wolf", 2},
    {"white-wolf", "White Wolf", 2},
    {"brown-bear", "Brown Bear", 2},
    {"polar-bear", "Polar Bear", 2},
    {"saber-toothed-cat", "Saber-toothed Cat", 2},
    {"lion", "Lion", 2},
    {"tiger", "Tiger", 2},
    {"leopard", "Leopard", 2},
    {"black-panther", "Black Panther", 2},
    {"dire-boar", "Dire Boar", 2},
    {"wild-boar", "Wild Boar", 2},
    {"elk", "Elk", 2},
    {"moose", "Moose", 2},
    {"bison", "Bison", 2},
    {"eagle", "Eagle", 2},
    {"hawk", "Hawk", 2},
    {"owl", "Owl", 2},
    {"raven", "Raven", 2},
    {"snake", "Snake", 2},
    {"crocodile", "Crocodile", 2},
    {"shark", "Shark", 2},
    {"spider", "Spider", 2},
    {"scorpion", "Scorpion", 2},
    {"werewolf-gray", "Gray Werewolf", 2},
    {"bandit-masked", "Masked Bandit", 3},
    {"bandit-red-bandana", "Red Bandana Bandit", 3},
    {"bandit-hooded", "Hooded Bandit", 3},
    {"bandit-tattooed", "Tattooed Bandit", 3},
    {"bandit-ragged", "Ragged Bandit", 3},
    {"assassin-blue", "Blue Assassin", 3},
    {"bandit-veteran", "Veteran Bandit", 3},
    {"bandit-scarred", "Scarred Bandit", 3},
    {"mercenary-blond", "Blond Mercenary", 3},
    {"bandit-grinning", "Grinning Bandit", 3},
    {"mercenary-helmeted", "Helmeted Mercenary", 3},
    {"raider", "Raider", 3},
    {"guard", "Guard", 3},
    {"knight-red", "Red Knight", 3},
    {"soldier-chainmail", "Chainmail Soldier", 3},
    {"soldier-blue", "Blue Soldier", 3},
    {"knight-blue", "Blue Knight", 3},
    {"captain", "Captain", 3},
    {"cultist", "Cultist", 3},
    {"thug", "Thug", 3},
    {"plague-doctor", "Plague Doctor", 3},
    {"assassin-hooded", "Hooded Assassin", 3},
    {"cultist-scarred", "Scarred Cultist", 3},
    {"swordsman-masked", "Masked Swordsman", 3},
}};
static_assert(TokenPortraits.size() <= 256);
inline constexpr std::array<std::string_view, 8> DmPortraits{
    "idle",    "thinking", "eyes-closed",   "smiling",
    "talking", "laughing", "laughing-hard", "angry"};
struct TokenVisibility {
  bool names = true, health = true;
  bool operator==(const TokenVisibility &) const = default;
};
struct Token {
  uint32_t id = 0, scene = 0;
  uint8_t portrait = 0;
  double x = 0, y = 0;   // Center in scene image pixels.
  std::string owner;     // Campaign player name; empty means unassigned.
  bool selected = false; // This owner's displayed roster token.
  std::string name;
  uint32_t maxHealth = 1, health = 1;
  EntityKind kind = EntityKind::Npc;
  bool characterLinked = false; // Owner is the immutable player login.
  double lightRange = 0; // Radius in the active scene's distance units.
  bool operator==(const Token &) const = default;
};
bool validToken(const Token &token);
std::string_view entityName(const Token &);
bool validTokens(std::span<const Token> tokens);
bool validTokenOwner(std::string_view name);
bool tokenOwnedBy(const Token &, std::string_view player);
const Token *rosterToken(std::span<const Token>, std::string_view player);
// Fits a complete grid cell within the image before returning its center.
std::optional<Point> tokenDropPoint(Point world, Point image, double tileSize);

class TokenLibrary {
public:
  bool open(const Campaign &, std::string &error);
  void clear() {
    campaign_.reset();
    tokens_.clear();
    nextId_ = 1;
    dmIcon_ = 0;
    visibility_ = {};
  }
  const std::vector<Token> &tokens() const { return tokens_; }
  uint8_t dmIcon() const { return dmIcon_; }
  bool selectDmIcon(uint8_t icon, std::string &error);
  TokenVisibility visibility() const { return visibility_; }
  bool setVisibility(TokenVisibility, std::string &error);
  bool add(uint32_t scene, uint8_t portrait, Point center, std::string &error);
  bool move(uint32_t id, Point center, std::string &error);
  bool remove(uint32_t id, std::string &error);
  bool assign(uint32_t id, std::string_view player, std::string &error);
  bool select(uint32_t id, std::string_view player, std::string &error);
  bool createEntity(std::string name, uint8_t portrait, EntityKind,
                    uint32_t maxHealth, uint32_t health, std::string &error,
                    double lightRange = 0);
  bool editEntity(uint32_t id, std::string name, uint8_t portrait, EntityKind,
                  uint32_t maxHealth, uint32_t health, std::string &error,
                  double lightRange = 0);
  bool ensurePlayerEntity(std::string_view player, std::string name,
                          uint32_t maxHealth, std::string &error);
  bool changeHealth(uint32_t id, int delta, std::string &error);
  bool placeEntity(uint32_t id, uint32_t scene, Point center,
                   std::string &error);

private:
  bool commit(std::vector<Token>, std::string &error,
              std::optional<uint8_t> dmIcon = {},
              std::optional<TokenVisibility> visibility = {});
  std::optional<Campaign> campaign_;
  std::vector<Token> tokens_;
  uint32_t nextId_ = 1;
  uint8_t dmIcon_ = 0;
  TokenVisibility visibility_;
};
} // namespace vtt
