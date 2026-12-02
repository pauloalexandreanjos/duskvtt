#include "token_tabletop.hpp"

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
constexpr float TokenMoveSeconds = .35f;
constexpr double TokenDropMs = 180;
constexpr float TokenDropScale = 1.25f;
bool contains(vtt::Point p, vtt::Point size) {
  return p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y;
}
} // namespace
bool TokenTabletop::build(
    const JsonDocument &theme,
    const std::array<SpriteId, vtt::TokenSpriteSheets.size()> &sprites,
    SpriteId dust) {
  sprites_ = sprites;
  if (std::find(sprites_.begin(), sprites_.end(), INVALID_SPRITE_ID) !=
      sprites_.end())
    return false;
  dustSprite_ = dust;
  if (dustSprite_ == INVALID_SPRITE_ID)
    return false;
  const auto *animation =
      gpu_.renderer().sprites().access(dustSprite_).animation("drop");
  if (!animation || animation->loop || animation->frames.empty() ||
      !animation->frameDurationMs)
    return false;
  dustDurationMs_ =
      uint64_t(animation->frames.size()) * animation->frameDurationMs;
  none_ = theme.styles.at("button").at("none");
  buttonStyle_ = theme.styles.at("button").at("default");
  labelStyle_ = theme.styles.at("label").at("default");
  Style row;
  row.backgroundType = BackgroundType::SolidColor;
  row.backgroundColor = Color(0, 0, 0, .4f);
  rowStyle_ = ui_.createStyle(row);
  toggle_ = ui_.createButton("", ToggleTokens);
  ui_.setButtonStyle(toggle_, theme.styles.at("button").at("simple"));
  ui_.setButtonIcon(toggle_, theme.resources.at("wizard"));
  ui_.addHint(toggle_, "Entities");
  if (!ui_.addButton(
          views_.commands, toggle_, Layer::Inner,
          commandButtonPlacement(4)))
    return false;
  panel_ = ui_.createContainer(420, 340);
  ui_.setContainerStyle(panel_, theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(panel_, true);
  ui_.setMargins(panel_, {124, 12, 12, 12});
  if (!ui_.addInnerContainer(
          views_.gameWorkspace, panel_,
          {-426, 288, 420, 340, Alignment::Start, Alignment::End, false}))
    return false;
  const auto header = createWindowHeader(ui_, theme, panel_, "Entities",
                                         CloseTokens, "Close Entities", 1);
  if (!header)
    return false;
  close_ = header.close;
  const auto add = ui_.createButton("New Entity", NewEntity);
  ui_.setButtonStyle(add, buttonStyle_);
  ui_.addButton(panel_, add, Layer::Outer, {14, 44, 180, 32});
  const auto visibilityCheckbox = [&](const char *text, float x,
                                      uint32_t action) {
    const auto id = ui_.createCheckbox(true, action);
    ui_.setCheckboxStyle(id, theme.styles.at("checkbox").at("default"));
    ui_.addCheckbox(panel_, id, Layer::Outer, {x, 80, 36, 36});
    const auto label = ui_.createLabel(text);
    ui_.setLabelStyle(label, labelStyle_);
    ui_.addLabel(panel_, label, Layer::Outer, {x + 44, 86, 116, 24});
    return id;
  };
  showTokenNames_ = visibilityCheckbox("Token names", 14, ToggleTokenNames);
  showTokenHealth_ = visibilityCheckbox("Health bars", 188, ToggleTokenHealth);
  ui_.addHint(showTokenNames_, "Show names for all tokens");
  ui_.addHint(showTokenHealth_,
               "Show health bars for all tokens and send health updates to players");
  list_ = ui_.createContainer(396, 204);
  ui_.addInnerContainer(panel_, list_, {0, 0, 396, 204});
  ui_.setFollowParentResize(list_, true);
  ui_.setScrollable(list_, true);
  ui_.setScrollbarStyles(list_, theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  for (size_t i = 0; i < portraits_.size(); ++i) {
    const auto &portrait = vtt::TokenPortraits[i];
    const auto &sheet =
        gpu_.renderer().sprites().access(sprites_[portrait.sheet]);
    const auto state = std::string(portrait.name) + "-idle";
    if (!portraits_[i].play(sheet, state))
      return false;
    views_.tokenResources[i] = ui_.createSpriteResource(sheet, state);
    if (!views_.tokenResources[i].valid())
      return false;
  }
  if (!registerSideWindow(ui_, views_, theme, SideWindow::Entities, panel_))
    return false;
  if (!buildEntityDialog(theme))
    return false;
  layout();
  return true;
}
bool TokenTabletop::gmView() const {
  return ui_.activeView() == views_.game && session_.mode() == vtt::Mode::DM &&
         session_.inCampaign();
}
bool TokenTabletop::interactive() const {
  return ui_.activeView() == views_.game && session_.inCampaign() &&
         !views_.exitModalOpen && !views_.pdfPageModalOpen &&
         !views_.entityModalOpen && !views_.itemModalOpen &&
         !ui_.contextMenuOpen();
}
bool TokenTabletop::canDrag() const {
  return drag_ && interactive() && drag_->scene == session_.activeSceneId() &&
         (drag_->entity
              ? session_.canPlaceTokens() &&
                    std::any_of(
                        session_.entities().begin(), session_.entities().end(),
                        [&](const auto &t) { return t.id == drag_->entity; })
          : drag_->token ? session_.canMoveToken(drag_->token)
                         : session_.canPlaceTokens());
}
void TokenTabletop::layout() {
  if (!panel_.valid())
    return;
  updateSideWindow(ui_, views_, SideWindow::Entities);
  ui_.setVisible(ui_.button(toggle_)->placement, gmView());
  entityLayout();
}
void TokenTabletop::resize() { layout(); }
void TokenTabletop::show(bool open) {
  showSideWindow(ui_, views_, SideWindow::Entities, open);
  if (!open)
    cancelDrag();
}
void TokenTabletop::reset() {
  moveSound_.stop();
  closeEntity();
  listedCampaign_.clear();
  listedEntities_.clear();
  cancelDrag();
  dust_.clear();
  movements_.clear();
  previousTokens_.clear();
  observedCampaign_.clear();
  observedScene_ = 0;
  observedRevision_ = UINT64_MAX;
  showSideWindow(ui_, views_, SideWindow::Entities, false, true);
  if (contextToken_ && ui_.contextMenuOpen())
    ui_.closeContextMenu();
  contextToken_.reset();
  image_ = {};
  layout();
}
void TokenTabletop::playDust(const vtt::Token &token) {
  if (dustSprite_ == INVALID_SPRITE_ID)
    return;
  std::erase_if(dust_,
                [&](const auto &effect) { return effect.token == token.id; });
  Dust effect{token.id, {float(token.x), float(token.y)}, {}};
  if (effect.state.play(gpu_.renderer().sprites().access(dustSprite_), "drop"))
    dust_.push_back(std::move(effect));
}
vtt::Point TokenTabletop::emissionPosition(const vtt::Token &token) const {
  // Dragging previews a destination; light follows only committed movement.
  return displayedPosition(token);
}
std::vector<vtt::LightSource> TokenTabletop::lightSources() const {
  std::vector<vtt::LightSource> lights;
  const auto *scene = session_.activeScene();
  if (!scene || !scene->allowsTokens())
    return lights;
  for (const auto &light : scene->lighting.lights)
    if (light.range > 0)
      lights.push_back({{float(light.x), float(light.y)},
                        vtt::lightRadiusPixels(*scene, light.range)});
  for (const auto &token : session_.tokens())
    if (token.scene == scene->id && token.lightRange > 0)
      lights.push_back({emissionPosition(token),
                        vtt::lightRadiusPixels(*scene, token.lightRange)});
  for (const auto &item : session_.items())
    if (item.scene == scene->id && item.lightRange > 0)
      lights.push_back({{float(item.x), float(item.y)},
                        vtt::lightRadiusPixels(*scene, item.lightRange)});
  return lights;
}
vtt::TokenVisibility TokenTabletop::labelVisibility(
    const vtt::Token &token, std::span<const vtt::LightSource> lights) const {
  const auto *scene = session_.activeScene();
  if (session_.mode() == vtt::Mode::Player &&
      token.kind == vtt::EntityKind::Monster && scene &&
      token.scene == scene->id &&
      !vtt::pointIlluminated(*scene, displayedPosition(token), lights))
    return {false, false};
  return session_.tokenVisibility();
}
vtt::Point TokenTabletop::displayedPosition(const vtt::Token &token) const {
  if (token.scene == observedScene_)
    for (const auto &movement : movements_)
      if (movement.token == token.id) {
        const float t =
            std::clamp(movement.elapsed / TokenMoveSeconds, 0.f, 1.f);
        const float eased = t * t * (3 - 2 * t);
        return {movement.from.x + (movement.to.x - movement.from.x) * eased,
                movement.from.y + (movement.to.y - movement.from.y) * eased};
      }
  return {float(token.x), float(token.y)};
}
float TokenTabletop::dropProgress(const vtt::Token &token) const {
  if (token.scene == observedScene_)
    for (const auto &effect : dust_)
      if (effect.token == token.id) {
        // Share the placement effect's clock and cleanup on every client.
        return float(std::clamp(effect.elapsedMs / TokenDropMs, 0., 1.));
      }
  return 1;
}
float TokenTabletop::displayedScale(const vtt::Token &token) const {
  const float remaining = 1 - dropProgress(token);
  return 1 + (TokenDropScale - 1) * remaining * remaining * remaining;
}
float TokenTabletop::displayedOpacity(const vtt::Token &token) const {
  const float remaining = 1 - dropProgress(token);
  return 1 - .5f * remaining * remaining * remaining;
}
void TokenTabletop::moveTo(const vtt::Token &token, vtt::Point from) {
  std::erase_if(movements_, [&](const auto &m) { return m.token == token.id; });
  std::erase_if(dust_, [&](const auto &d) { return d.token == token.id; });
  const vtt::Point to{float(token.x), float(token.y)};
  if (from.x != to.x || from.y != to.y) {
    movements_.push_back({token.id, from, to});
    if (moveSoundReady_ && !moveSound_.play())
      SDL_Log("Could not play token movement audio: %s", SDL_GetError());
  }
}
void TokenTabletop::observeTokens() {
  const auto *scene = session_.activeScene();
  if (ui_.activeView() != views_.game || !session_.inCampaign() || !scene ||
      !scene->allowsTokens() || image_.x <= 0 || image_.y <= 0) {
    moveSound_.stop();
    dust_.clear();
    movements_.clear();
    previousTokens_.clear();
    observedCampaign_.clear();
    observedScene_ = 0;
    observedRevision_ = UINT64_MAX;
    return;
  }
  const auto &campaign = session_.campaign()->directory;
  const auto &tokens = session_.tokens();
  if (observedCampaign_ != campaign || observedScene_ != scene->id) {
    moveSound_.stop();
    // Loading a campaign, changing scenes, or joining a session establishes a
    // baseline. Existing tokens should not look as though they were just
    // dropped.
    dust_.clear();
    movements_.clear();
    previousTokens_ = tokens;
    observedCampaign_ = campaign;
    observedScene_ = scene->id;
    observedRevision_ = session_.revision();
    return;
  }
  if (observedRevision_ == session_.revision())
    return;
  std::erase_if(dust_, [&](const auto &effect) {
    return std::none_of(tokens.begin(), tokens.end(), [&](const auto &token) {
      return token.id == effect.token && token.scene == scene->id;
    });
  });
  std::erase_if(movements_, [&](const auto &movement) {
    return std::none_of(tokens.begin(), tokens.end(), [&](const auto &token) {
      return token.id == movement.token && token.scene == scene->id;
    });
  });
  for (const auto &token : tokens) {
    if (token.scene != scene->id)
      continue;
    const auto previous =
        std::find_if(previousTokens_.begin(), previousTokens_.end(),
                     [&](const auto &old) { return old.id == token.id; });
    if (previous == previousTokens_.end() || previous->scene != token.scene)
      playDust(token);
    else if (previous->x != token.x || previous->y != token.y)
      moveTo(token, displayedPosition(*previous));
  }
  previousTokens_ = tokens;
  observedRevision_ = session_.revision();
}
void TokenTabletop::updateEffects(float seconds) {
  if (std::isfinite(seconds) && seconds > 0) {
    for (auto &effect : dust_) {
      const auto before = uint64_t(effect.elapsedMs);
      effect.elapsedMs = std::min(double(dustDurationMs_),
                                  effect.elapsedMs + double(seconds) * 1000);
      effect.state.update(uint64_t(effect.elapsedMs) - before);
    }
    std::erase_if(dust_, [&](const auto &effect) {
      return effect.elapsedMs >= double(dustDurationMs_);
    });
    for (auto &movement : movements_)
      movement.elapsed = std::min(TokenMoveSeconds, movement.elapsed + seconds);
    std::erase_if(movements_, [](const auto &movement) {
      return movement.elapsed >= TokenMoveSeconds;
    });
  }
  observeTokens();
}
void TokenTabletop::update(float seconds) {
  updateEffects(seconds);
  if (views_.entityModalOpen &&
      (!gmView() || !session_.campaign() ||
       session_.campaign()->directory != editCampaign_))
    closeEntity();
  if (gmView()) {
    const auto visibility = session_.tokenVisibility();
    ui_.setCheckboxChecked(showTokenNames_, visibility.names);
    ui_.setCheckboxChecked(showTokenHealth_, visibility.health);
    refreshEntities();
  }
  if (drag_ && !canDrag())
    cancelDrag();
  if (!gmView()) {
    showSideWindow(ui_, views_, SideWindow::Entities, false, true);
    if (toggle_.valid() &&
        ui_.element(ui_.button(toggle_)->placement)->placement.visible)
      ui_.setVisible(ui_.button(toggle_)->placement, false);
    return;
  }
  if (!ui_.element(ui_.button(toggle_)->placement)->placement.visible)
    layout();
  if (contextToken_ &&
      (!ui_.contextMenuOpen() || contextPlayers_ != session_.players() ||
       contextScene_ != session_.activeSceneId() ||
       std::none_of(session_.entities().begin(), session_.entities().end(),
                    [&](const auto &t) { return t.id == *contextToken_; }))) {
    if (ui_.contextMenuOpen())
      ui_.closeContextMenu();
    contextToken_.reset();
  }
  updateSideWindow(ui_, views_, SideWindow::Entities, seconds);
  entityLayout();
  const bool enabled =
      !drag_ && session_.canPlaceTokens() && image_.x > 0 && image_.y > 0;
  for (auto button : buttons_)
    if (ui_.button(button)->enabled != enabled)
      ui_.setButtonEnabled(button, enabled);
}
bool TokenTabletop::action(const UIEvent &event) {
  if (!gmView())
    return false;
  if (entityAction(event))
    return true;
  if (event.type == UIEventType::ValueChanged && interactive() &&
      ((event.actionId == ToggleTokenNames &&
        event.source == componentRef(ComponentType::Checkbox, showTokenNames_)) ||
       (event.actionId == ToggleTokenHealth &&
        event.source == componentRef(ComponentType::Checkbox, showTokenHealth_)))) {
    session_.setTokenVisibility({ui_.checkbox(showTokenNames_)->checked,
                                 ui_.checkbox(showTokenHealth_)->checked});
    const auto visibility = session_.tokenVisibility();
    ui_.setCheckboxChecked(showTokenNames_, visibility.names);
    ui_.setCheckboxChecked(showTokenHealth_, visibility.health);
    return true;
  }
  if (event.type == UIEventType::ContextMenuSelected &&
      (event.actionId == RemoveTableToken ||
       event.actionId == AssignTableToken ||
       event.actionId == UnassignTableToken)) {
    if (contextToken_ && contextScene_ == session_.activeSceneId() &&
        contextPlayers_ == session_.players()) {
      if (event.actionId == AssignTableToken)
        session_.assignToken(*contextToken_, event.contextId);
      else if (event.actionId == UnassignTableToken)
        session_.unassignToken(*contextToken_);
      else if (*contextToken_ == event.contextId)
        session_.unplaceEntity(*contextToken_);
    }
    contextToken_.reset();
    return true;
  }
  if (event.type != UIEventType::Click || !interactive())
    return false;
  if (event.actionId == ToggleTokens) {
    show(!open());
    return true;
  }
  if (event.actionId == CloseTokens) {
    show(false);
    return true;
  }
  return false;
}
void TokenTabletop::cancelDrag() {
  if (drag_) {
    drag_.reset();
    SDL_CaptureMouse(false);
  }
}
bool TokenTabletop::escape() {
  if (ui_.activeView() != views_.game || !session_.inCampaign() ||
      views_.exitModalOpen || views_.pdfPageModalOpen)
    return false;
  if (views_.entityModalOpen) {
    closeEntity();
    return true;
  }
  if (drag_) {
    cancelDrag();
    return true;
  }
  if (open()) {
    show(false);
    return true;
  }
  return false;
}
void TokenTabletop::beginDrag(uint8_t portrait, uint32_t token,
                              vtt::Point mouse, vtt::Point offset) {
  drag_ = Drag{portrait, token, session_.activeSceneId(), mouse, mouse, offset};
  SDL_CaptureMouse(true);
}
std::optional<vtt::Point> TokenTabletop::dropPoint() {
  if (!canDrag())
    return {};
  const auto *workspace = ui_.container(views_.gameWorkspace);
  if (!contains(drag_->mouse, {workspace->width, workspace->height}) ||
      ui_.hitTest(drag_->mouse.x, drag_->mouse.y).valid())
    return {};
  auto world = camera_.toWorld(drag_->mouse);
  world.x -= drag_->offset.x;
  world.y -= drag_->offset.y;
  return vtt::tokenDropPoint(world, image_, session_.activeScene()->tileSize);
}
std::optional<double> TokenTabletop::previewDistance() {
  if (!drag_ || !drag_->token || !drag_->moved)
    return {};
  const auto destination = dropPoint();
  if (!destination)
    return {};
  for (const auto &token : session_.tokens())
    if (token.id == drag_->token && token.scene == drag_->scene)
      return vtt::movementDistance(*session_.activeScene(),
                                   {float(token.x), float(token.y)},
                                   *destination);
  return {};
}
bool TokenTabletop::pointer(const SDL_Event &event) {
  if (drag_) {
    if (!canDrag()) {
      cancelDrag();
      return false;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
        event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
      cancelDrag();
      return true;
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
      drag_->mouse = {event.motion.x, event.motion.y};
      const auto dx = drag_->mouse.x - drag_->start.x,
                 dy = drag_->mouse.y - drag_->start.y;
      drag_->moved |= dx * dx + dy * dy >= 25;
      return true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_RIGHT) {
      cancelDrag();
      return true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
        event.button.button == SDL_BUTTON_LEFT) {
      drag_->mouse = {event.button.x, event.button.y};
      if (drag_->moved)
        if (auto center = dropPoint()) {
          const bool saved = drag_->entity
                                 ? session_.placeEntity(drag_->entity, *center)
                                 : session_.moveToken(drag_->token, *center);
          if (saved) {
            observeTokens();
          }
        }
      cancelDrag();
      return true;
    }
    return event.type == SDL_EVENT_MOUSE_WHEEL ||
           event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
           event.type == SDL_EVENT_MOUSE_BUTTON_UP;
  }
  if (gmView() && interactive() && open() &&
      event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      event.button.button == SDL_BUTTON_RIGHT) {
    const auto hit = ui_.hitTest(event.button.x, event.button.y);
    const auto *element = ui_.element(hit);
    for (const auto &row : entities_)
      if (hit == ui_.container(row.box)->placement ||
          (element && element->parent == row.box)) {
        if (ui_.openContextMenu(event.button.x, event.button.y,
                                {{"Edit", EditEntity}}, {}, row.id,
                                {.width = 210})) {
          contextToken_ = row.id;
          contextScene_ = session_.activeSceneId();
          contextPlayers_ = session_.players();
        }
        return true;
      }
  }
  if (!interactive() || !open() || !session_.canPlaceTokens() ||
      image_.x <= 0 || image_.y <= 0 ||
      event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.button.button != SDL_BUTTON_LEFT)
    return false;
  const auto hit = ui_.hitTest(event.button.x, event.button.y);
  for (size_t i = 0; i < buttons_.size(); ++i)
    if (hit == ui_.button(buttons_[i])->placement) {
      const auto id = entities_[i].id;
      const auto found =
          std::find_if(session_.entities().begin(), session_.entities().end(),
                       [&](const auto &t) { return t.id == id; });
      if (found == session_.entities().end())
        return false;
      beginDrag(found->portrait, 0, {event.button.x, event.button.y});
      drag_->entity = id;
      return true;
    }
  return false;
}
uint32_t TokenTabletop::hitToken(vtt::Point mouse) const {
  const auto world = camera_.toWorld(mouse);
  const auto *scene = session_.activeScene();
  if (!contains(world, image_) || !scene || !scene->allowsTokens())
    return 0;
  const double tileRadius = session_.activeScene()->tileSize / 2;
  for (auto it = session_.tokens().rbegin(); it != session_.tokens().rend();
       ++it) {
    if (it->scene != session_.activeSceneId())
      continue;
    const auto center = displayedPosition(*it);
    const double radius = tileRadius * displayedScale(*it);
    const double dx = world.x - center.x, dy = world.y - center.y;
    if (dx * dx + dy * dy <= radius * radius)
      return it->id;
  }
  return 0;
}
bool TokenTabletop::boardPointer(const SDL_Event &event, bool consumed,
                                 std::span<const ContextMenuItem> extraItems) {
  if (!interactive() || consumed || event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      (event.button.button != SDL_BUTTON_LEFT &&
       event.button.button != SDL_BUTTON_RIGHT))
    return false;
  const vtt::Point mouse{event.button.x, event.button.y};
  if (ui_.hitTest(mouse.x, mouse.y).valid())
    return false;
  if (const auto id = hitToken(mouse)) {
    if (event.button.button == SDL_BUTTON_RIGHT) {
      if (!gmView())
        return false;
      std::vector<ContextMenuItem> players;
      for (const auto &player : session_.players())
        if (player.id != 0)
          players.push_back({std::string(player.name.view()),
                             AssignTableToken,
                             true,
                             {},
                             player.id});
      players.push_back({"Unassigned", UnassignTableToken});
      const auto entity =
          std::find_if(session_.entities().begin(), session_.entities().end(),
                       [&](const auto &t) { return t.id == id; });
      const bool linked =
          entity != session_.entities().end() && entity->characterLinked;
      std::vector<ContextMenuItem> items{
          {"Remove token", RemoveTableToken},
          {"Assign to player", 0, !linked, std::move(players)},
          {"Edit", EditEntity}};
      items.insert(items.end(), extraItems.begin(), extraItems.end());
      if (ui_.openContextMenu(mouse.x, mouse.y, std::move(items), {}, id,
                              {.width = 210})) {
        contextToken_ = id;
        contextScene_ = session_.activeSceneId();
        contextPlayers_ = session_.players();
      }
    } else {
      if (!session_.canMoveToken(id))
        return false;
      for (const auto &t : session_.tokens())
        if (t.id == id) {
          const auto world = camera_.toWorld(mouse);
          const auto center = displayedPosition(t);
          beginDrag(t.portrait, t.id, mouse,
                    {world.x - center.x, world.y - center.y});
          break;
        }
    }
    return true;
  }
  return false;
}
void TokenTabletop::draw(Renderer &renderer, Target &target) {
  const auto *scene = session_.activeScene();
  if (ui_.activeView() != views_.game || !session_.inCampaign() || !scene ||
      !scene->allowsTokens() || image_.x <= 0 || image_.y <= 0 ||
      scene->tileSize > std::min(image_.x, image_.y))
    return;
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const float size = float(scene->tileSize) * camera_.scale();
  const auto board = camera_.bounds();
  const float left = std::max(0.f, board.x), top = std::max(0.f, board.y);
  const float right = std::min(workspace->width, board.x + board.width);
  const float bottom = std::min(workspace->height, board.y + board.height);
  if (right <= left || bottom <= top)
    return;
  target.scissor(
      {left * sx, top * sy, (right - left) * sx, (bottom - top) * sy});
  const auto previous = renderer.getSamplerMode();
  renderer.changeSamplerMode(SamplerMode::Linear);
  const auto &dustSheet = renderer.sprites().access(dustSprite_);
  const auto &dustTexture = renderer.textures().access(dustSheet.textureId());
  for (const auto &effect : dust_) {
    const auto point = camera_.toScreen(effect.center);
    const float diameter = size * 2;
    if (const auto *frame = effect.state.currentFrame())
      renderer.drawTextureAdditive(target, dustTexture, frame->source,
                                   {(point.x - diameter / 2) * sx,
                                    (point.y - diameter / 2) * sy,
                                    diameter * sx, diameter * sy});
  }
  // Draw the drag path on the board, beneath the tokens and interface.
  if (drag_ && drag_->token && drag_->moved)
    if (const auto destination = dropPoint())
      for (const auto &token : session_.tokens()) {
        if (token.id != drag_->token || token.scene != scene->id)
          continue;
        const auto from = camera_.toScreen({float(token.x), float(token.y)});
        const auto to = camera_.toScreen(*destination);
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float length = std::hypot(dx, dy);
        if (length > .001f) {
          const float nx = -dy / length * 1.25f, ny = dx / length * 1.25f;
          renderer.drawQuad(target,
                            {{{(from.x + nx) * sx, (from.y + ny) * sy},
                              {(to.x + nx) * sx, (to.y + ny) * sy},
                              {(from.x - nx) * sx, (from.y - ny) * sy},
                              {(to.x - nx) * sx, (to.y - ny) * sy}}},
                            Color(.2f, 1, .3f, 1));
        }
        break;
      }
  for (const auto &t : session_.tokens()) {
    if (t.scene != scene->id || !contains({float(t.x), float(t.y)}, image_))
      continue;
    const auto point = camera_.toScreen(displayedPosition(t));
    const float diameter = size * displayedScale(t);
    const Rect destination{(point.x - diameter / 2) * sx,
                           (point.y - diameter / 2) * sy, diameter * sx,
                           diameter * sy};
    const float opacity = displayedOpacity(t);
    const auto &sheet = renderer.sprites().access(
        sprites_[vtt::TokenPortraits[t.portrait].sheet]);
    if (opacity < 1)
      renderer.drawSpriteOpacity(target, sheet, portraits_[t.portrait],
                                 destination, opacity);
    else
      renderer.drawSprite(target, sheet, portraits_[t.portrait], destination);
  }
  renderer.changeSamplerMode(previous);
  target.disableScissor();
}
void TokenTabletop::drawDrag(Renderer &renderer, Target &target) {
  if (!drag_ || !drag_->moved || !interactive())
    return;
  const auto center = dropPoint();
  auto mouse = drag_->mouse;
  float size = 64;
  if (center) {
    mouse = camera_.toScreen(*center);
    size = float(session_.activeScene()->tileSize) * camera_.scale();
  }
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const Rect rect{(mouse.x - size / 2) * sx, (mouse.y - size / 2) * sy,
                  size * sx, size * sy};
  const auto previous = renderer.getSamplerMode();
  renderer.changeSamplerMode(SamplerMode::Linear);
  renderer.drawSpriteOpacity(
      target,
      renderer.sprites().access(
          sprites_[vtt::TokenPortraits[drag_->portrait].sheet]),
      portraits_[drag_->portrait], rect, .5f);
  renderer.changeSamplerMode(previous);
  renderer.drawRectOutline(
      target, rect, center ? Color(.4f, 1, .5f, .9f) : Color(1, .3f, .2f, .9f));
}
void TokenTabletop::drawDistances(Renderer &renderer, Frame &frame,
                                  Target &target) {
  const auto *scene = session_.activeScene();
  if (!drag_ || !drag_->token || !drag_->moved || !interactive() || !scene ||
      !scene->allowsTokens() || views_.rosterFontAtlas == INVALID_FONT_ATLAS)
    return;
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const float radius = float(scene->tileSize) * camera_.scale() / 2;
  const auto label = [&](double distance, vtt::Point world) {
    const auto text =
        vtt::formatMovementDistance(distance, scene->distanceUnit);
    const auto size =
        renderer.measureTextGlyphsFromAtlas(views_.rosterFontAtlas, text);
    auto point = camera_.toScreen(world);
    float x = point.x + radius + 8;
    if (x + size.w > workspace->width - 8)
      x = point.x - radius - 8 - size.w;
    x = std::clamp(x, 8.f, std::max(8.f, workspace->width - size.w - 8));
    const float y = std::clamp(point.y - size.h / 2, 8.f,
                               std::max(8.f, workspace->height - size.h - 8));
    for (const auto offset : {vtt::Point{-1, 0}, vtt::Point{1, 0},
                              vtt::Point{0, -1}, vtt::Point{0, 1}})
      renderer.drawTextGlyphsFromAtlas(
          frame, target, views_.rosterFontAtlas, text,
          {(x + offset.x) * sx, (y + offset.y) * sy, size.w * sx, size.h * sy},
          Color(0, 0, 0, .9f));
    renderer.drawTextGlyphsFromAtlas(
        frame, target, views_.rosterFontAtlas, text,
        {x * sx, y * sy, size.w * sx, size.h * sy}, Color(.2f, 1, .3f, 1));
  };
  if (const auto distance = previewDistance())
    if (const auto destination = dropPoint())
      label(*distance, *destination);
}
} // namespace app_ui
