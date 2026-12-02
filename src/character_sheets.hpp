#pragma once
#include "campaign.hpp"
#include <map>
#include <vector>

namespace vtt {
inline constexpr size_t MaxPlayersDataBytes = 60 * 1024;
enum class CharacterAttributeRole : uint8_t { Generic, Name, MaxHealth };
struct CharacterAttribute {
  uint32_t id = 0;
  std::string name, defaultValue;
  CharacterAttributeRole role = CharacterAttributeRole::Generic;
  bool operator==(const CharacterAttribute &) const = default;
};
enum class CharacterFieldKind { Text, Checkbox };
struct CharacterField {
  uint32_t id = 0, page = 1, attribute = 0;
  std::string name;
  CharacterFieldKind kind = CharacterFieldKind::Text;
  // Fractions of the page, independent of PDF raster resolution and zoom.
  double x = 0, y = 0, width = .2, height = .04;
  std::string defaultValue;
  bool operator==(const CharacterField &) const = default;
};
struct CharacterSheet {
  uint32_t id = 0;
  std::string name, pdf;
  std::vector<CharacterAttribute> attributes;
  std::vector<CharacterField> fields;
  bool operator==(const CharacterSheet &) const = default;
};
struct CharacterPlayer {
  std::string name;
  uint32_t sheet = 0;
  std::map<uint32_t, std::string> attributes, fields;
  bool operator==(const CharacterPlayer &) const = default;
};
struct PlayersData {
  std::vector<CharacterSheet> sheets;
  std::vector<CharacterPlayer> players;
  bool operator==(const PlayersData &) const = default;
};
std::string encodePlayers(const PlayersData &data);
std::optional<PlayersData> decodePlayers(std::string_view text,
                                         std::string &error);
const CharacterSheet *findSheet(const PlayersData &, uint32_t id);
const CharacterPlayer *findCharacter(const PlayersData &,
                                     std::string_view name);
std::string characterValue(const CharacterSheet &, const CharacterPlayer *,
                           const CharacterField &);
bool ensureRequiredAttributes(CharacterSheet &, std::string &error);
const CharacterAttribute *characterAttribute(const CharacterSheet &,
                                             CharacterAttributeRole);
bool validRequiredValue(CharacterAttributeRole, std::string_view);
CharacterSheet newCharacterSheet(std::string pdf = {});
// Add a top-left text field for any attribute without a field.
bool ensureAttributeFields(CharacterSheet &, std::string &error);
class CharacterSheets {
public:
  bool open(const Campaign &, std::string &error);
  bool saveSheet(CharacterSheet sheet, std::string &error);
  bool assign(std::string_view player, uint32_t sheet, std::string &error);
  bool setValue(std::string_view player, uint32_t sheet, uint32_t field,
                std::string value, std::string &error);
  bool setValues(std::string_view player, uint32_t sheet,
                 const std::map<uint32_t, std::string> &values,
                 std::string &error);
  const PlayersData &data() const { return data_; }
  void clear() {
    campaign_.reset();
    data_ = {};
  }

private:
  bool commit(PlayersData data, std::string &error);
  std::optional<Campaign> campaign_;
  PlayersData data_;
};
} // namespace vtt
