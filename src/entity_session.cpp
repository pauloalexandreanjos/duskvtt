#include "vtt_session.hpp"
#include <charconv>

namespace vtt {
bool Session::ensurePlayerEntity(std::string_view login) {
  std::string name(login);
  uint32_t maximum = 1;
  const auto *player = findCharacter(characters_.data(), login);
  const auto *sheet =
      player ? findSheet(characters_.data(), player->sheet) : nullptr;
  if (sheet)
    for (const auto &attribute : sheet->attributes) {
      auto value = attribute.defaultValue;
      if (auto it = player->attributes.find(attribute.id);
          it != player->attributes.end())
        value = it->second;
      if (attribute.role == CharacterAttributeRole::Name)
        name = value;
      if (attribute.role == CharacterAttributeRole::MaxHealth)
        std::from_chars(value.data(), value.data() + value.size(), maximum);
    }
  const auto before = tokens_.tokens();
  std::string error;
  if (!tokens_.ensurePlayerEntity(login, std::move(name), maximum, error))
    return fail(error);
  if (before != tokens_.tokens())
    publishTokens();
  return true;
}
bool Session::syncPlayerEntities() {
  // Work from a copy: publishing can replace token storage.
  const auto existing = tokens_.tokens();
  for (const auto &entity : existing)
    if (entity.characterLinked && !ensurePlayerEntity(entity.owner))
      return false;
  return true;
}
const std::vector<Token> &Session::tokens() const {
  if (placedTokenRevision_ != revision_) {
    placedTokens_.clear();
    for (const auto &entity : entities())
      if (entity.scene)
        placedTokens_.push_back(entity);
    placedTokenRevision_ = revision_;
  }
  return placedTokens_;
}
bool Session::createEntity(std::string name, uint8_t portrait, EntityKind kind,
                           uint32_t maxHealth, uint32_t health, double lightRange) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can create entities.");
  std::string error;
  if (!tokens_.createEntity(std::move(name), portrait, kind, maxHealth, health,
                            error, lightRange))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::editEntity(uint32_t id, std::string name, uint8_t portrait,
                         EntityKind kind, uint32_t maxHealth, uint32_t health,
                         double lightRange) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can edit entities.");
  if (!validLightRange(lightRange)) return fail("Light range must be between 0 and 1000000.");
  const auto found =
      std::find_if(tokens_.tokens().begin(), tokens_.tokens().end(),
                   [&](const auto &entity) { return entity.id == id; });
  if (found != tokens_.tokens().end() && found->characterLinked) {
    if (name != found->name || kind != EntityKind::Player)
      return fail("The character entity name comes from its character sheet.");
    if (!maxHealth || maxHealth > MaxEntityHealth || health > maxHealth ||
        portrait >= TokenPortraits.size())
      return fail("Invalid entity health or token sprite.");
    if (maxHealth != found->maxHealth) {
      const std::string owner = found->owner;
      const auto *player = findCharacter(characters_.data(), owner);
      const auto *sheet =
          player ? findSheet(characters_.data(), player->sheet) : nullptr;
      const auto *maximum =
          sheet ? characterAttribute(*sheet, CharacterAttributeRole::MaxHealth)
                : nullptr;
      if (!maximum)
        return fail("Prepare the campaign character sheet before changing a "
                    "player's maximum health.");
      const auto field = std::find_if(
          sheet->fields.begin(), sheet->fields.end(),
          [&](const auto &f) { return f.attribute == maximum->id; });
      if (field == sheet->fields.end())
        return fail(
            "The character sheet needs its mandatory Max Health field.");
      if (!saveCharacterValues(owner, sheet->id,
                               {{field->id, std::to_string(maxHealth)}}))
        return false;
    }
  }
  std::string error;
  if (!tokens_.editEntity(id, std::move(name), portrait, kind, maxHealth,
                          health, error, lightRange))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::changeEntityHealth(uint32_t id, int delta) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can change entity health.");
  std::string error;
  if (!tokens_.changeHealth(id, delta, error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::placeEntity(uint32_t id, Point world) {
  if (!campaign_ || !canPlaceTokens())
    return fail("Place entities on a scene with a configured grid.");
  if (!std::isfinite(world.x) || !std::isfinite(world.y) || world.x < 0 ||
      world.y < 0)
    return fail("Drop the entity inside the tabletop.");
  const auto size = activeScene()->tileSize;
  const Point center{float((std::floor(world.x / size) + .5) * size),
                     float((std::floor(world.y / size) + .5) * size)};
  std::string error;
  if (!tokens_.placeEntity(id, activeScene_, center, error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::unplaceEntity(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can remove entity placements.");
  std::string error;
  if (!tokens_.placeEntity(id, 0, {}, error))
    return fail(error);
  publishTokens();
  return true;
}
} // namespace vtt
