#include "token_tabletop.hpp"
#include <charconv>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
std::optional<uint32_t> healthNumber(std::string_view text) {
  uint32_t value;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
    return {};
  return value;
}
} // namespace
bool TokenTabletop::buildEntityDialog(const JsonDocument &theme) {
  entityModal_ = ui_.createContainer(1280, 800);
  ui_.addInnerContainer(
      ui_.rootContainer(views_.game), entityModal_,
      {0, 0, 1280, 800, Alignment::Start, Alignment::Start, false});
  Style backdrop;
  backdrop.backgroundType = BackgroundType::SolidColor;
  backdrop.backgroundColor = Color(0, 0, 0, .65f);
  ui_.setContainerStyle(entityModal_, ui_.createStyle(backdrop));
  ui_.setHitBackground(entityModal_, true);
  entityDialog_ = ui_.createContainer(560, 550);
  ui_.addInnerContainer(entityModal_, entityDialog_,
                        {0, 0, 560, 550, Alignment::Center, Alignment::Center});
  ui_.setContainerStyle(entityDialog_,
                        theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(entityDialog_, true);
  auto label = [&](std::string text, Placement p, bool title = false) {
    auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id,
                      theme.styles.at("label").at(title ? "title" : "default"));
    ui_.addLabel(entityDialog_, id, Layer::Outer, p);
    return id;
  };
  if (!createWindowHeader(ui_, theme, entityDialog_, "Entity"))
    return false;
  auto input = [&](const char *name, Placement p) {
    auto id = ui_.createInput(name, SaveEntity);
    ui_.setInputStyle(id, theme.styles.at("input").at("default"));
    ui_.addInput(entityDialog_, id, Layer::Outer, p);
    return id;
  };
  label("Name", {24, 52, 332, 24});
  entityName_ = input("Entity name", {24, 78, 332, 36});
  label("Type", {380, 52, 156, 24});
  label("Maximum health", {24, 130, 156, 24});
  label("Current health", {202, 130, 156, 24});
  entityLightLabel_ = label("Light radius", {380, 130, 156, 24});
  entityMax_ = input("Maximum health", {24, 156, 156, 36});
  entityHealth_ = input("Current health", {202, 156, 156, 36});
  entityLight_ = input("Light radius", {380, 156, 156, 36});
  ui_.addHint(entityLight_, "Light radius in scene distance units. Zero emits no light.");
  label("Token sprite", {24, 208, 244, 24});
  entityPortraitName_ = label("", {180, 208, 356, 24});
  entityKind_ = ui_.createCombo({"NPC", "Player", "Monster"});
  ui_.setComboStyle(entityKind_, theme.styles.at("combo").at("default"));
  ui_.setComboFont(entityKind_, theme.defaultFont);
  ui_.setComboScrollbarStyles(entityKind_,
                              theme.styles.at("scrollbar").at("track"),
                              theme.styles.at("scrollbar").at("thumb"));
  ui_.addCombo(entityDialog_, entityKind_, Layer::Outer, {380, 78, 156, 36});
  entityPortraitList_ = ui_.createContainer(512, 144);
  ui_.addInnerContainer(entityDialog_, entityPortraitList_,
                        {24, 234, 512, 144});
  ui_.setScrollable(entityPortraitList_, true);
  ui_.setScrollbarStyles(entityPortraitList_,
                         theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  Style selected;
  selected.backgroundType = BackgroundType::SolidColor;
  selected.normal = Color(.75f, .52f, .18f, 1);
  selected.hover = selected.focused = Color(.9f, .7f, .3f, 1);
  selected.pressed = Color(.6f, .4f, .12f, 1);
  selectedPortraitStyle_ = ui_.createStyle(selected);
  ContainerId group;
  for (size_t i = 0; i < entityPortraitButtons_.size(); ++i) {
    // Keep each group within the UI's child container limit.
    if (i % 14 == 0) {
      const float height =
          std::min(size_t(2), (entityPortraitButtons_.size() - i + 6) / 7) *
          68.f;
      group = ui_.createContainer(488, height);
      ui_.addInnerContainer(entityPortraitList_, group,
                            {0, float(i / 7) * 68, 488, height});
    }
    auto &button = entityPortraitButtons_[i];
    button = ui_.createButton("", SelectEntityPortrait);
    ui_.setButtonStyle(button, none_);
    ui_.setButtonIcon(button, views_.tokenResources[i]);
    ui_.addHint(button, std::string(vtt::TokenPortraits[i].label));
    ui_.addButton(group, button, Layer::Inner,
                  {float(i % 7) * 68, float(i % 14 / 7) * 68, 64, 64});
  }
  entityError_ = label("", {24, 390, 512, 44});
  ui_.setLabelStyle(entityError_, theme.styles.at("label").at("error"));
  auto button = [&](const char *name, uint32_t action, Placement p) {
    auto id = ui_.createButton(name, action);
    ui_.setButtonStyle(id, buttonStyle_);
    ui_.addButton(entityDialog_, id, Layer::Outer, p);
    return id;
  };
  deleteEntity_ = button("Delete Entity", DeleteEntity, {24, 440, 244, 28});
  button("Cancel", CancelEntity, {24, 490, 244, 36});
  button("Save", SaveEntity, {292, 490, 244, 36});
  return true;
}
void TokenTabletop::selectEntityPortrait(uint8_t portrait) {
  ui_.setButtonStyle(entityPortraitButtons_[entityPortrait_], none_);
  entityPortrait_ = portrait;
  ui_.setButtonStyle(entityPortraitButtons_[portrait], selectedPortraitStyle_);
  ui_.setLabelText(entityPortraitName_,
                   std::string(vtt::TokenPortraits[portrait].label));
}
void TokenTabletop::entityLayout() {
  if (!ui_.container(list_))
    return;
  const float width = ui_.container(panel_)->width - 46;
  for (auto group : entityGroups_)
    ui_.setContainerSize(group, width, ui_.container(group)->height);
  for (const auto &row : entities_) {
    ui_.setContainerSize(row.box, width, 84);
    ui_.setPlacement(ui_.button(row.name)->placement,
                     {78, 4, std::max(40.f, width - 204), 28});
    ui_.setPlacement(ui_.label(row.health)->placement,
                     {4, 8, 122, 24, Alignment::End});
  }
  const auto *workspace = ui_.container(views_.gameWorkspace);
  ui_.setContainerSize(entityModal_, workspace->width, workspace->height);
  ui_.setPlacement(ui_.container(entityModal_)->placement,
                   {0, 0, workspace->width, workspace->height, Alignment::Start,
                    Alignment::Start, views_.entityModalOpen});
}
void TokenTabletop::refreshEntities() {
  const auto &tokens = session_.entities();
  const auto campaign = session_.campaign()->directory;
  if (listedCampaign_ == campaign && listedEntities_ == tokens)
    return;
  const bool rebuild =
      listedCampaign_ != campaign || tokens.size() != entities_.size() ||
      listedEntities_.size() != tokens.size() ||
      !std::equal(listedEntities_.begin(), listedEntities_.end(),
                  tokens.begin(), [](const auto &a, const auto &b) {
                    return a.id == b.id && a.name == b.name;
                  });
  if (rebuild) {
    for (auto group : entityGroups_)
      ui_.destroyContainer(group);
    entityGroups_.clear();
    entities_.clear();
    buttons_.clear();
    for (size_t i = 0; i < tokens.size(); ++i) {
      if (i % 16 == 0) {
        const float h = std::min(size_t(16), tokens.size() - i) * 92.f;
        auto group = ui_.createContainer(374, h);
        ui_.addInnerContainer(list_, group, {0, float(i) * 92, 374, h});
        entityGroups_.push_back(group);
      }
      EntityRow row{tokens[i].id, ui_.createContainer(374, 84)};
      ui_.addInnerContainer(entityGroups_.back(), row.box,
                            {0, float(i % 16) * 92, 374, 84});
      ui_.setContainerStyle(row.box, rowStyle_);
      ui_.setHitBackground(row.box, true);
      row.token = ui_.createButton("");
      ui_.setButtonStyle(row.token, none_);
      ui_.addButton(row.box, row.token, Layer::Inner, {6, 10, 64, 64});
      row.name =
          ui_.createButton(std::string(vtt::entityName(tokens[i])), EditEntity);
      ui_.setButtonStyle(row.name, none_);
      ui_.addButton(row.box, row.name, Layer::Inner, {78, 4, 170, 28});
      row.health = ui_.createLabel("");
      ui_.setLabelStyle(row.health, labelStyle_);
      ui_.setLabelFontAtlas(row.health, views_.chatFontAtlas);
      ui_.addLabel(row.box, row.health, Layer::Inner,
                   {4, 8, 122, 24, Alignment::End});
      constexpr std::array actions{EntityDamage10, EntityDamage1, EntityHeal1,
                                   EntityHeal10};
      constexpr std::array labels{"-10", "-1", "+1", "+10"};
      for (size_t n = 0; n < 4; ++n) {
        row.quick[n] = ui_.createButton(labels[n], actions[n]);
        ui_.setButtonStyle(row.quick[n], buttonStyle_);
        ui_.addButton(row.box, row.quick[n], Layer::Inner,
                      {78 + n * 54.f, 44, 48, 30});
      }
      buttons_.push_back(row.token);
      entities_.push_back(row);
    }
  }
  for (size_t i = 0; i < tokens.size(); ++i) {
    const auto &token = tokens[i];
    const auto &row = entities_[i];
    ui_.addHint(row.name, "Edit " + std::string(vtt::entityName(token)));
    ui_.setButtonIcon(row.token, views_.tokenResources[token.portrait]);
    ui_.addHint(row.token, "Drag " + std::string(vtt::entityName(token)) +
                               " onto the tabletop");
    ui_.setLabelText(row.health, std::to_string(token.health) + "/" +
                                     std::to_string(token.maxHealth));
    for (size_t n = 0; n < 4; ++n)
      ui_.setButtonEnabled(row.quick[n], n < 2
                                             ? token.health > 0
                                             : token.health < token.maxHealth);
  }
  listedEntities_ = tokens;
  listedCampaign_ = campaign;
  entityLayout();
}
void TokenTabletop::closeEntity() {
  if (!ui_.container(entityModal_))
    return;
  views_.entityModalOpen = false;
  ui_.setVisible(ui_.container(entityModal_)->placement, false);
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement,
                 !views_.exitModalOpen && !views_.pdfPageModalOpen);
  editingEntity_ = 0;
  editCampaign_.clear();
}
void TokenTabletop::openEntity(uint32_t id) {
  if (!gmView())
    return;
  cancelDrag();
  const auto found =
      std::find_if(session_.entities().begin(), session_.entities().end(),
                   [&](const auto &t) { return t.id == id; });
  if (id && found == session_.entities().end())
    return;
  editingEntity_ = id;
  editCampaign_ = session_.campaign()->directory;
  ui_.setInputText(entityName_, id ? std::string(vtt::entityName(*found)) : "");
  ui_.setInputText(entityMax_, id ? std::to_string(found->maxHealth) : "1");
  ui_.setInputText(entityHealth_, id ? std::to_string(found->health) : "1");
  ui_.setInputText(entityLight_, id && found->lightRange > 0
                                    ? vtt::formatTileSize(found->lightRange) : "0");
  const auto *scene = session_.activeScene();
  ui_.setLabelText(entityLightLabel_, "Light (" +
      std::string(vtt::distanceUnitName(scene ? scene->distanceUnit : vtt::DistanceUnit::Mt)) + ")");
  // Combo selection is read-only: rotate choices while retaining their IDs.
  const auto rebuild = [&](ComboId &combo, std::vector<std::string> names,
                           size_t selected, Placement p) {
    const auto previous = *ui_.combo(combo);
    ui_.remove(previous.placement);
    std::rotate(names.begin(), names.begin() + selected, names.end());
    combo = ui_.createCombo(std::move(names));
    ui_.setComboStyle(combo, previous.style);
    ui_.setComboFont(combo, previous.font);
    ui_.setComboScrollbarStyles(combo, previous.scrollbarTrackStyle,
                                previous.scrollbarThumbStyle);
    ui_.addCombo(entityDialog_, combo, Layer::Outer, p);
  };
  selectEntityPortrait(id ? found->portrait : 0);
  rebuild(entityKind_, {"NPC", "Player", "Monster"},
          id ? size_t(found->kind) : 0, {380, 78, 156, 36});
  const bool linked = id && found->characterLinked;
  ui_.setEnabled(ui_.input(entityName_)->placement, !linked);
  ui_.setEnabled(ui_.input(entityMax_)->placement, true);
  ui_.setEnabled(ui_.combo(entityKind_)->placement, !linked);
  ui_.setButtonEnabled(deleteEntity_, id != 0 && !linked);
  ui_.setLabelText(
      entityError_,
      linked ? "Name comes from the sheet. Maximum health updates the sheet."
             : "");
  views_.entityModalOpen = true;
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement, false);
  entityLayout();
  ui_.update();
  ui_.setScroll(entityPortraitList_, 0, float(entityPortrait_ / 7) * 68);
  ui_.update();
}
bool TokenTabletop::entityAction(const UIEvent &event) {
  if (event.type == UIEventType::ContextMenuSelected &&
      event.actionId == EditEntity) {
    if (contextToken_ && *contextToken_ == event.contextId &&
        contextScene_ == session_.activeSceneId() &&
        contextPlayers_ == session_.players())
      openEntity(*contextToken_);
    contextToken_.reset();
    return true;
  }
  const bool activate =
      event.type == UIEventType::Click || event.type == UIEventType::Submit;
  if (views_.entityModalOpen) {
    if (!activate)
      return true;
    if (event.actionId == SelectEntityPortrait) {
      for (size_t i = 0; i < entityPortraitButtons_.size(); ++i)
        if (event.source ==
            componentRef(ComponentType::Button, entityPortraitButtons_[i])) {
          selectEntityPortrait(uint8_t(i));
          break;
        }
    } else if (event.actionId == CancelEntity)
      closeEntity();
    else if (event.actionId == DeleteEntity && editingEntity_) {
      if (session_.removeToken(editingEntity_))
        closeEntity();
      else
        ui_.setLabelText(entityError_, session_.error());
    } else if (event.actionId == SaveEntity) {
      const auto light = vtt::parseLightRange(ui_.input(entityLight_)->text);
      if (!light) {
        ui_.setLabelText(entityError_, "Light radius must be between 0 and 1000000.");
        return true;
      }
      const auto maximum = healthNumber(ui_.input(entityMax_)->text),
                 health = healthNumber(ui_.input(entityHealth_)->text);
      if (!maximum || !health || !*maximum || *maximum > vtt::MaxEntityHealth ||
          *health > *maximum) {
        ui_.setLabelText(
            entityError_,
            "Use whole numbers: maximum 1-1000000,\ncurrent health 0-maximum.");
        return true;
      }
      const auto typeName =
          ui_.combo(entityKind_)->items[ui_.combo(entityKind_)->selected];
      const auto portrait = entityPortrait_;
      const auto kind = typeName == "Player"    ? vtt::EntityKind::Player
                        : typeName == "Monster" ? vtt::EntityKind::Monster
                                                : vtt::EntityKind::Npc;
      const auto name = ui_.input(entityName_)->text;
      if (!net::validField(name, vtt::MaxEntityNameBytes,
                           net::TextEncoding::Utf8) ||
          name.find_first_not_of(' ') == std::string::npos) {
        ui_.setLabelText(entityError_,
                         "Enter an entity name of 1-48 UTF-8 bytes.");
        return true;
      }
      const bool saved =
          editingEntity_
              ? session_.editEntity(editingEntity_, name, portrait, kind,
                                    *maximum, *health, *light)
              : session_.createEntity(name, portrait, kind, *maximum, *health, *light);
      if (saved)
        closeEntity();
      else
        ui_.setLabelText(entityError_, session_.error());
    }
    return true;
  }
  if (!activate || !interactive())
    return false;
  if (event.actionId == NewEntity) {
    openEntity();
    return true;
  }
  if (event.actionId == EditEntity || event.actionId == EntityDamage10 ||
      event.actionId == EntityDamage1 || event.actionId == EntityHeal1 ||
      event.actionId == EntityHeal10) {
    for (const auto &row : entities_) {
      if (event.source == componentRef(ComponentType::Button, row.name)) {
        openEntity(row.id);
        break;
      }
      constexpr std::array deltas{-10, -1, 1, 10};
      for (size_t n = 0; n < 4; ++n)
        if (event.source == componentRef(ComponentType::Button, row.quick[n])) {
          session_.changeEntityHealth(row.id, deltas[n]);
          break;
        }
    }
    return true;
  }
  return false;
}
void TokenTabletop::drawEntityLabels(Renderer &renderer, Frame &frame,
                                     Target &target) {
  const auto *scene = session_.activeScene();
  if (ui_.activeView() != views_.game || !session_.inCampaign() || !scene ||
      !scene->allowsTokens() || image_.x <= 0 || image_.y <= 0 ||
      scene->tileSize > std::min(image_.x, image_.y))
    return;
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const auto atlas = views_.chatFontAtlas != INVALID_FONT_ATLAS
                         ? views_.chatFontAtlas
                         : views_.rosterFontAtlas;
  const auto lights = session_.mode() == vtt::Mode::Player && scene->lighting.enabled
                          ? lightSources() : std::vector<vtt::LightSource>{};
  for (const auto &entity : session_.tokens()) {
    if (entity.scene != scene->id)
      continue;
    const auto visibility = labelVisibility(entity, lights);
    if (!visibility.names && !visibility.health)
      continue;
    const auto center = camera_.toScreen(displayedPosition(entity));
    const float diameter =
        float(scene->tileSize) * camera_.scale() * displayedScale(entity);
    const float left = center.x - diameter / 2,
                bottom = center.y + diameter / 2 + 4;
    if (left > workspace->width || center.x + diameter / 2 < 0 || bottom < 0 ||
        center.y - diameter / 2 > workspace->height)
      continue;
    const float opacity = displayedOpacity(entity);
    if (visibility.health) {
      const float height = std::clamp(diameter * .1f, 4.f, 10.f);
      renderer.drawRect(target,
                        {left * sx, bottom * sy, diameter * sx, height * sy},
                        Color(1, 0, 0, opacity));
      renderer.drawRect(target,
                        {left * sx, bottom * sy,
                         diameter * sx * entity.health / entity.maxHealth,
                         height * sy},
                        Color(0, 1, 0, opacity));
    }
    if (!visibility.names)
      continue;
    const auto name = vtt::entityName(entity);
    const auto text = atlas == INVALID_FONT_ATLAS
                          ? renderer.measureTextGlyphs(name)
                          : renderer.measureTextGlyphsFromAtlas(atlas, name);
    const float x = (center.x - text.w / 2) * sx,
                y = (center.y - diameter / 2 - text.h - 4) * sy;
    const auto draw = [&](Rect rect, Color color) {
      if (atlas == INVALID_FONT_ATLAS)
        renderer.drawTextGlyphs(frame, target, name, rect, color);
      else
        renderer.drawTextGlyphsFromAtlas(frame, target, atlas, name, rect,
                                         color);
    };
    for (const auto offset : {Pos{-1, 0}, Pos{1, 0}, Pos{0, -1}, Pos{0, 1}})
      draw({x + offset.x * sx, y + offset.y * sy, text.w * sx, text.h * sy},
           Color(0, 0, 0, opacity));
    draw({x, y, text.w * sx, text.h * sy}, Color(1, 1, 1, opacity));
  }
}
} // namespace app_ui
