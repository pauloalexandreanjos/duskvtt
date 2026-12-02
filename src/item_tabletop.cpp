#include "item_tabletop.hpp"
#include <charconv>
namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
bool ItemTabletop::build(const JsonDocument &theme, SpriteId sheet) {
  sheet_ = sheet;
  if (sheet == INVALID_SPRITE_ID)
    return false;
  none_ = theme.styles.at("button").at("none");
  simple_ = theme.styles.at("button").at("simple");
  label_ = theme.styles.at("label").at("default");
  Style selected;
  selected.backgroundType = BackgroundType::SolidColor;
  selected.normal = selected.hover = selected.pressed =
      Color(.65f, .45f, .2f, 1);
  selected_ = ui_.createStyle(selected);
  const auto &asset = gpu_.renderer().sprites().access(sheet);
  for (size_t i = 0; i < sprites_.size(); ++i) {
    auto state = std::string(vtt::ItemSprites[i]) + "-idle";
    if (!sprites_[i].play(asset, state))
      return false;
    resources_[i] = ui_.createSpriteResource(asset, state);
    if (!resources_[i].valid())
      return false;
  }
  toggle_ = ui_.createButton("", ToggleInventory);
  ui_.setButtonStyle(toggle_, simple_);
  ui_.setButtonIcon(toggle_, resources_[57]);
  ui_.addHint(toggle_, "Items / Inventory");
  if (!ui_.addButton(views_.commands, toggle_, Layer::Inner,
                     commandButtonPlacement(9)))
    return false;
  panel_ = ui_.createContainer(420, 340);
  ui_.setContainerStyle(panel_, theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(panel_, true);
  ui_.setMargins(panel_, {88, 16, 12, 16});
  if (!ui_.addInnerContainer(views_.gameWorkspace, panel_, {0, 54, 420, 340}))
    return false;
  if (!createWindowHeader(ui_, theme, panel_, "Items / Inventory",
                          CloseInventory, "Close inventory", 1))
    return false;
  add_ = ui_.createButton("New Item", NewItem);
  ui_.setButtonStyle(add_, theme.styles.at("button").at("default"));
  ui_.addButton(panel_, add_, Layer::Outer, {20, 44, 160, 32});
  empty_ = ui_.createLabel("Your inventory is empty.");
  ui_.setLabelStyle(empty_, label_);
  ui_.addLabel(panel_, empty_, Layer::Outer, {20, 48, 300, 28});
  list_ = ui_.createContainer(380, 230);
  ui_.addInnerContainer(panel_, list_, {0, 0, 380, 230});
  ui_.setFollowParentResize(list_, true);
  ui_.setScrollable(list_, true);
  ui_.setScrollbarStyles(list_, theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  if (!registerSideWindow(ui_, views_, theme, SideWindow::Inventory, panel_))
    return false;
  modal_ = ui_.createContainer(1280, 800);
  ui_.addInnerContainer(ui_.rootContainer(views_.game), modal_,
                        {0, 0, 1280, 800});
  Style backdrop;
  backdrop.backgroundType = BackgroundType::SolidColor;
  backdrop.backgroundColor = Color(0, 0, 0, .65f);
  ui_.setContainerStyle(modal_, ui_.createStyle(backdrop));
  ui_.setHitBackground(modal_, true);
  dialog_ = ui_.createContainer(560, 550);
  ui_.addInnerContainer(modal_, dialog_,
                        {0, 0, 560, 550, Alignment::Center, Alignment::Center});
  ui_.setContainerStyle(dialog_,
                        theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(dialog_, true);
  if (!createWindowHeader(ui_, theme, dialog_, "Item", CancelItem,
                          "Close item editor"))
    return false;
  auto label = [&](std::string text, Placement p) {
    auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id, label_);
    ui_.addLabel(dialog_, id, Layer::Outer, p);
    return id;
  };
  auto input = [&](const char *text, Placement p) {
    auto id = ui_.createInput(text, SaveItem);
    ui_.setInputStyle(id, theme.styles.at("input").at("default"));
    ui_.addInput(dialog_, id, Layer::Outer, p);
    return id;
  };
  label("Name", {24, 48, 300, 24});
  name_ = input("Item name", {24, 76, 320, 36});
  lightLabel_ = label("Light radius", {365, 48, 170, 24});
  light_ = input("Light radius", {365, 76, 170, 36});
  ui_.addHint(light_,
              "Radius in scenario distance units. Zero emits no light.");
  pickable_ = ui_.createCheckbox(true);
  draggable_ = ui_.createCheckbox(true);
  for (auto id : {pickable_, draggable_})
    ui_.setCheckboxStyle(id, theme.styles.at("checkbox").at("default"));
  ui_.addCheckbox(dialog_, pickable_, Layer::Outer, {24, 128, 36, 36});
  label("Players can pick up", {68, 134, 210, 24});
  ui_.addCheckbox(dialog_, draggable_, Layer::Outer, {292, 128, 36, 36});
  label("Players can drag", {336, 134, 200, 24});
  spriteLabel_ = label("", {24, 180, 510, 24});
  spriteList_ = ui_.createContainer(512, 220);
  ui_.addInnerContainer(dialog_, spriteList_, {24, 210, 512, 220});
  ui_.setScrollable(spriteList_, true);
  ui_.setScrollbarStyles(spriteList_, theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  ContainerId group;
  for (size_t i = 0; i < choices_.size(); ++i) {
    if (i % 14 == 0) {
      group = ui_.createContainer(490, 136);
      ui_.addInnerContainer(spriteList_, group,
                            {0, float(i / 14) * 136, 490, 136});
    }
    auto b = choices_[i] = ui_.createButton("", SelectItemSprite);
    ui_.setButtonStyle(b, none_);
    ui_.setButtonIcon(b, resources_[i]);
    ui_.addHint(b, std::string(vtt::ItemSprites[i]));
    ui_.addButton(group, b, Layer::Inner,
                  {float(i % 7) * 68, float(i % 14 / 7) * 68, 64, 64});
  }
  error_ = label("", {24, 438, 512, 42});
  ui_.setLabelStyle(error_, theme.styles.at("label").at("error"));
  for (auto [text, action, x] : {std::tuple{"Cancel", CancelItem, 24.f},
                                 std::tuple{"Save", SaveItem, 292.f}}) {
    auto b = ui_.createButton(text, action);
    ui_.setButtonStyle(b, theme.styles.at("button").at("default"));
    ui_.addButton(dialog_, b, Layer::Outer, {x, 490, 244, 36});
  }
  ui_.setVisible(ui_.container(modal_)->placement, false);
  resize();
  return true;
}
const vtt::Item *ItemTabletop::find(uint32_t id) const {
  for (auto &i : session_.items())
    if (i.id == id)
      return &i;
  return nullptr;
}
bool ItemTabletop::interactive() const {
  return session_.inCampaign() && ui_.activeView() == views_.game &&
         !views_.exitModalOpen && !views_.pdfPageModalOpen &&
         !views_.entityModalOpen && !views_.itemModalOpen &&
         !ui_.contextMenuOpen();
}
void ItemTabletop::resize() {
  if (!panel_.valid())
    return;
  updateSideWindow(ui_, views_, SideWindow::Inventory);
  // View roots use the viewport during layout; their stored size stays zero.
  const auto *workspace = ui_.container(views_.gameWorkspace);
  ui_.setContainerSize(modal_, workspace->width, workspace->height);
  float w = ui_.container(list_)->width;
  for (auto g : groups_)
    ui_.setContainerSize(g, w, 320);
  for (size_t n = 0; n < cells_.size(); ++n)
    ui_.setPlacement(ui_.button(cells_[n].button)->placement,
                     {float(n % 4) * w / 4, float(n % 16 / 4) * 80,
                      std::max(1.f, w / 4 - 8), 72});
}
void ItemTabletop::refresh() {
  bool dm = session_.mode() == vtt::Mode::DM;
  std::vector<vtt::Item> visible;
  for (auto &i : session_.items())
    if (dm || (!i.scene && vtt::itemOwnedBy(i, session_.name())))
      visible.push_back(i);
  ui_.setVisible(ui_.button(add_)->placement, dm);
  ui_.setVisible(ui_.label(empty_)->placement, visible.empty() && !dm);
  ui_.setPlacement(ui_.button(toggle_)->placement,
                   commandButtonPlacement(dm ? 9 : 4));
  ui_.setVisible(ui_.button(toggle_)->placement, session_.inCampaign());
  if (listed_ == visible && listedDm_ == dm)
    return;
  for (auto g : groups_)
    ui_.destroyContainer(g);
  groups_.clear();
  cells_.clear();
  listed_ = visible;
  listedDm_ = dm;
  ContainerId group;
  for (size_t n = 0; n < visible.size(); ++n) {
    auto &i = visible[n];
    // Keep groups within UI child limits: 16 buttons per group, 25 groups.
    if (n % 16 == 0) {
      group = ui_.createContainer(360, 320);
      ui_.addInnerContainer(list_, group, {0, float(n / 16) * 320, 360, 320});
      groups_.push_back(group);
    }
    auto b = ui_.createButton("", EditItem);
    ui_.setButtonStyle(b, simple_);
    ui_.setButtonIcon(b, resources_[i.sprite]);
    ui_.addHint(b, i.name +
                       (i.scene            ? " (on board)"
                        : !i.owner.empty() ? " (" + i.owner + ")"
                                           : "") +
                       "\nRight click for actions");
    ui_.addButton(group, b, Layer::Inner,
                  {float(n % 4) * 88, float(n % 16 / 4) * 80, 80, 72});
    cells_.push_back({i.id, b});
  }
  resize();
}
void ItemTabletop::update(float seconds) {
  if (views_.itemModalOpen &&
      (!session_.inCampaign() || session_.mode() != vtt::Mode::DM ||
       (editing_ && !find(editing_))))
    closeEditor();
  if (drag_ && (!interactive() || !session_.canDragItem(drag_->id) ||
                drag_->scene != session_.activeSceneId()))
    cancelDrag();
  if (context_ && (contextScene_ != session_.activeSceneId() ||
                   !find(context_) || contextPlayers_ != session_.players())) {
    ui_.closeContextMenu();
    context_ = 0;
  }
  refresh();
  updateSideWindow(ui_, views_, SideWindow::Inventory, seconds);
  resize();
}
void ItemTabletop::reset() {
  cancelDrag();
  closeEditor();
  context_ = 0;
  listed_.clear();
  for (auto g : groups_)
    ui_.destroyContainer(g);
  groups_.clear();
  cells_.clear();
  showSideWindow(ui_, views_, SideWindow::Inventory, false, true);
  image_ = {};
}
void ItemTabletop::selectSprite(uint8_t s) {
  ui_.setButtonStyle(choices_[sprite_], none_);
  sprite_ = s;
  ui_.setButtonStyle(choices_[s], selected_);
  ui_.setLabelText(spriteLabel_, std::string(vtt::ItemSprites[s]));
}
void ItemTabletop::edit(uint32_t id) {
  if (session_.mode() != vtt::Mode::DM)
    return;
  const auto *i = find(id);
  if (id && !i)
    return;
  cancelDrag();
  editing_ = id;
  selectSprite(i ? i->sprite : 0);
  ui_.setInputText(name_, i ? i->name : std::string(vtt::ItemSprites[0]));
  ui_.setInputText(light_, i ? vtt::formatTileSize(i->lightRange) : "0");
  ui_.setCheckboxChecked(pickable_, i ? i->pickable : true);
  ui_.setCheckboxChecked(draggable_, i ? i->draggable : true);
  ui_.setLabelText(error_, "");
  ui_.setLabelText(
      lightLabel_,
      "Light radius (" +
          std::string(
              session_.activeScene()
                  ? vtt::distanceUnitName(session_.activeScene()->distanceUnit)
                  : "scene units") +
          ")");
  views_.itemModalOpen = true;
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement, false);
  ui_.setVisible(ui_.container(modal_)->placement, true);
  resize();
  ui_.update();
  ui_.setScroll(spriteList_, 0, float(sprite_ / 7) * 68);
}
void ItemTabletop::closeEditor() {
  if (!modal_.valid())
    return;
  views_.itemModalOpen = false;
  ui_.setVisible(ui_.container(modal_)->placement, false);
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement,
                 !views_.exitModalOpen && !views_.pdfPageModalOpen &&
                     !views_.entityModalOpen);
  editing_ = 0;
}
bool ItemTabletop::action(const UIEvent &e) {
  if (views_.itemModalOpen) {
    if (e.type != UIEventType::Click && e.type != UIEventType::Submit)
      return true;
    if (e.actionId == CancelItem)
      closeEditor();
    if (e.actionId == SelectItemSprite)
      for (size_t n = 0; n < choices_.size(); ++n)
        if (e.source == componentRef(ComponentType::Button, choices_[n])) {
          selectSprite(uint8_t(n));
          if (!editing_)
            ui_.setInputText(name_, std::string(vtt::ItemSprites[n]));
        }
    if (e.actionId == SaveItem) {
      auto text = ui_.input(light_)->text;
      double light = 0;
      auto parsed =
          std::from_chars(text.data(), text.data() + text.size(), light);
      if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
          !vtt::validLightRange(light)) {
        ui_.setLabelText(error_,
                         "Enter a valid light radius (zero emits no light).");
        return true;
      }
      vtt::Item i;
      i.id = editing_;
      i.name = ui_.input(name_)->text;
      i.sprite = sprite_;
      i.lightRange = light;
      i.pickable = ui_.checkbox(pickable_)->checked;
      i.draggable = ui_.checkbox(draggable_)->checked;
      if (session_.saveItem(i))
        closeEditor();
      else
        ui_.setLabelText(error_, session_.error());
    }
    return true;
  }
  if (e.type == UIEventType::ContextMenuSelected && e.actionId >= PickupItem &&
      e.actionId <= DeleteItem) {
    if (context_ && contextScene_ == session_.activeSceneId() &&
        contextPlayers_ == session_.players() && find(context_)) {
      if (e.actionId == PickupItem)
        session_.pickupItem(context_);
      if (e.actionId == GiveItem)
        for (auto &p : contextPlayers_)
          if (p.id == e.contextId && p.id) {
            session_.giveItem(context_, p.name.view());
            break;
          }
      if (e.actionId == UnplaceItem)
        session_.unplaceItem(context_);
      if (e.actionId == DeleteItem)
        session_.removeItem(context_);
      if (e.actionId == EditBoardItem)
        edit(context_);
    }
    context_ = 0;
    return true;
  }
  if (e.type != UIEventType::Click || !interactive())
    return false;
  if (e.actionId == ToggleInventory || e.actionId == CloseInventory) {
    showSideWindow(ui_, views_, SideWindow::Inventory,
                   e.actionId == ToggleInventory &&
                       !sideWindow(views_, SideWindow::Inventory).opened);
    return true;
  }
  if (e.actionId == NewItem) {
    edit();
    return true;
  }
  if (e.actionId == EditItem) {
    if (session_.mode() == vtt::Mode::DM)
      for (auto &c : cells_)
        if (e.source == componentRef(ComponentType::Button, c.button))
          edit(c.id);
    return true;
  }
  return false;
}
void ItemTabletop::menu(uint32_t id, vtt::Point p,
                        std::span<const ContextMenuItem> extras) {
  const auto *i = find(id);
  if (!i)
    return;
  std::vector<ContextMenuItem> entries;
  if (session_.mode() == vtt::Mode::DM) {
    std::vector<ContextMenuItem> players;
    for (auto &player : session_.players())
      if (player.id)
        players.push_back(
            {std::string(player.name.view()), GiveItem, true, {}, player.id});
    entries = {{"Edit item", EditBoardItem},
               {"Give to player", 0, !players.empty(), std::move(players)},
               {"Remove from board / inventory", UnplaceItem,
                i->scene != 0 || !i->owner.empty()},
               {"Delete item", DeleteItem}};
  } else if (i->scene == session_.activeSceneId())
    entries.push_back({"Pick up item", PickupItem, i->pickable});
  entries.insert(entries.end(), extras.begin(), extras.end());
  if (entries.empty())
    return;
  if (ui_.openContextMenu(p.x, p.y, std::move(entries), {}, id,
                          {.width = 250})) {
    context_ = id;
    contextScene_ = session_.activeSceneId();
    contextPlayers_ = session_.players();
  }
}
std::optional<vtt::Point> ItemTabletop::destination(vtt::Point mouse) {
  if (!session_.activeScene() || ui_.hitTest(mouse.x, mouse.y).valid())
    return {};
  return vtt::tokenDropPoint(camera_.toWorld(mouse), image_,
                             session_.activeScene()->tileSize);
}
void ItemTabletop::cancelDrag() {
  if (drag_) {
    drag_.reset();
    SDL_CaptureMouse(false);
  }
}
bool ItemTabletop::escape() {
  if (views_.itemModalOpen) {
    closeEditor();
    return true;
  }
  if (drag_) {
    cancelDrag();
    return true;
  }
  return false;
}
bool ItemTabletop::pointer(const SDL_Event &e) {
  if (drag_) {
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
        e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
      cancelDrag();
      return true;
    }
    if (e.type == SDL_EVENT_MOUSE_MOTION) {
      drag_->mouse = {e.motion.x, e.motion.y};
      drag_->moved |= std::hypot(drag_->mouse.x - drag_->start.x,
                                 drag_->mouse.y - drag_->start.y) >= 5;
      return true;
    }
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        e.button.button == SDL_BUTTON_RIGHT) {
      cancelDrag();
      return true;
    }
    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP &&
        e.button.button == SDL_BUTTON_LEFT) {
      const auto drag = *drag_;
      if (drag.moved && drag.scene == session_.activeSceneId()) {
        if (auto p = destination({e.button.x, e.button.y})) {
          if (drag.inventory)
            session_.dropItem(drag.id, *p);
          else
            session_.moveItem(drag.id, *p);
        }
      } else if (drag.inventory && session_.mode() == vtt::Mode::DM) {
        cancelDrag();
        edit(drag.id);
        return true;
      }
      cancelDrag();
      return true;
    }
    return e.type == SDL_EVENT_MOUSE_WHEEL ||
           e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
           e.type == SDL_EVENT_MOUSE_BUTTON_UP;
  }
  if (!interactive() || !sideWindow(views_, SideWindow::Inventory).opened ||
      e.type != SDL_EVENT_MOUSE_BUTTON_DOWN)
    return false;
  const auto hit = ui_.hitTest(e.button.x, e.button.y);
  for (auto &c : cells_)
    if (hit == ui_.button(c.button)->placement) {
      if (e.button.button == SDL_BUTTON_RIGHT) {
        menu(c.id, {e.button.x, e.button.y});
        return true;
      }
      if (e.button.button == SDL_BUTTON_LEFT && session_.canDragItem(c.id)) {
        drag_ = Drag{c.id,
                     session_.activeSceneId(),
                     true,
                     {e.button.x, e.button.y},
                     {e.button.x, e.button.y}};
        SDL_CaptureMouse(true);
        return true;
      }
    }
  return false;
}
bool ItemTabletop::boardPointer(const SDL_Event &e, bool consumed,
                                std::span<const ContextMenuItem> extras) {
  if (consumed || !interactive() || !session_.activeScene() ||
      !session_.activeScene()->allowsTokens() ||
      e.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      ui_.hitTest(e.button.x, e.button.y).valid())
    return false;
  auto world = camera_.toWorld({e.button.x, e.button.y});
  if (world.x < 0 || world.y < 0 || world.x >= image_.x || world.y >= image_.y)
    return false;
  auto radius = session_.activeScene()->tileSize * .4;
  for (auto it = session_.items().rbegin(); it != session_.items().rend(); ++it)
    if (it->scene == session_.activeSceneId() &&
        std::abs(world.x - it->x) <= radius &&
        std::abs(world.y - it->y) <= radius) {
      if (e.button.button == SDL_BUTTON_RIGHT) {
        menu(it->id, {e.button.x, e.button.y}, extras);
        return true;
      }
      if (e.button.button == SDL_BUTTON_LEFT) {
        if (session_.canDragItem(it->id)) {
          drag_ = Drag{it->id,
                       session_.activeSceneId(),
                       false,
                       {e.button.x, e.button.y},
                       {e.button.x, e.button.y}};
          SDL_CaptureMouse(true);
        }
        return true;
      }
    }
  return false;
}
void ItemTabletop::draw(Renderer &r, Target &target) {
  const auto *scene = session_.activeScene();
  if (ui_.activeView() != views_.game || !session_.inCampaign() || !scene ||
      !scene->allowsTokens() || image_.x <= 0 || image_.y <= 0)
    return;
  const auto *w = ui_.container(views_.gameWorkspace);
  float sx = target.width() / w->width, sy = target.height() / w->height;
  auto b = camera_.bounds();
  float left = std::max(0.f, b.x), top = std::max(0.f, b.y),
        right = std::min(w->width, b.x + b.width),
        bottom = std::min(w->height, b.y + b.height);
  if (right <= left || bottom <= top)
    return;
  target.scissor(
      {left * sx, top * sy, (right - left) * sx, (bottom - top) * sy});
  auto previous = r.getSamplerMode();
  r.changeSamplerMode(SamplerMode::Linear);
  for (auto &i : session_.items())
    if (i.scene == scene->id) {
      auto p = camera_.toScreen({float(i.x), float(i.y)});
      float size = scene->tileSize * camera_.scale() * .8f;
      r.drawSprite(
          target, r.sprites().access(sheet_), sprites_[i.sprite],
          {(p.x - size / 2) * sx, (p.y - size / 2) * sy, size * sx, size * sy});
    }
  r.changeSamplerMode(previous);
  target.disableScissor();
}
void ItemTabletop::drawDrag(Renderer &r, Target &target) {
  if (!drag_ || !drag_->moved || !interactive())
    return;
  auto i = find(drag_->id);
  if (!i)
    return;
  auto p = drag_->mouse;
  float size = 64;
  if (auto d = destination(p)) {
    p = camera_.toScreen(*d);
    size = session_.activeScene()->tileSize * camera_.scale() * .8f;
  }
  auto w = ui_.container(views_.gameWorkspace);
  float sx = target.width() / w->width, sy = target.height() / w->height;
  auto previous = r.getSamplerMode();
  r.changeSamplerMode(SamplerMode::Linear);
  r.drawSpriteOpacity(
      target, r.sprites().access(sheet_), sprites_[i->sprite],
      {(p.x - size / 2) * sx, (p.y - size / 2) * sy, size * sx, size * sy},
      .6f);
  r.changeSamplerMode(previous);
}
} // namespace app_ui
