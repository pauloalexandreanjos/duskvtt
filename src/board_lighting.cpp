#include "board_lighting.hpp"
#include <cmath>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
bool BoardLighting::build(const JsonDocument &theme) {
  panel_ = ui_.createContainer(280, 708);
  ui_.setContainerStyle(panel_, theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(panel_, true);
  ui_.setMargins(panel_, {48, 14, 14, 14});
  if (!ui_.addInnerContainer(
          views_.editorWorkspace, panel_,
          {16, 76, 280, 708, Alignment::Start, Alignment::Start, false}))
    return false;
  ui_.setScrollable(panel_, true);
  ui_.setScrollbarStyles(panel_, theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  auto label = [&](std::string text, Placement p, bool title = false,
                   Layer layer = Layer::Inner) {
    auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id,
                      theme.styles.at("label").at(title ? "title" : "default"));
    ui_.addLabel(panel_, id, layer, p);
    return id;
  };
  if (!createWindowHeader(ui_, theme, panel_, "Scene lighting",
                          CloseSceneLighting, "Close lighting editor"))
    return false;
  status_ = label("", {0, 4, 252, 64});
  fields_ = ui_.createContainer(252, 164);
  ui_.addInnerContainer(panel_, fields_, {0, 76, 252, 164});
  auto field = [&](const char *text, float y) {
    auto id = ui_.createInput(text, SaveSceneLight);
    ui_.setInputStyle(id, theme.styles.at("input").at("default"));
    ui_.addInput(fields_, id, Layer::Inner, {0, y, 252, 36});
    return id;
  };
  const auto nameLabel = ui_.createLabel("Light source name");
  ui_.setLabelStyle(nameLabel, theme.styles.at("label").at("default"));
  ui_.addLabel(fields_, nameLabel, Layer::Inner, {0, 0, 252, 24});
  name_ = field("Light source name", 28);
  unit_ = ui_.createLabel("Light radius");
  ui_.setLabelStyle(unit_, theme.styles.at("label").at("default"));
  ui_.addLabel(fields_, unit_, Layer::Inner, {0, 80, 252, 24});
  range_ = field("Light radius", 108);
  ui_.addHint(range_,
              "Radius in scene distance units. Zero turns this source off.");
  wallFields_ = ui_.createContainer(252, 224);
  ui_.addInnerContainer(panel_, wallFields_, {0, 76, 252, 224});
  auto wallField = [&](const char *text, float y, InputId &input) {
    auto label = ui_.createLabel(text);
    ui_.setLabelStyle(label, theme.styles.at("label").at("default"));
    ui_.addLabel(wallFields_, label, Layer::Inner, {0, y, 252, 24});
    input = ui_.createInput(text, SaveSceneWall);
    ui_.setInputStyle(input, theme.styles.at("input").at("default"));
    ui_.addInput(wallFields_, input, Layer::Inner, {0, y + 28, 252, 36});
    return label;
  };
  widthUnit_ = wallField("Width", 0, width_);
  heightUnit_ = wallField("Height", 80, height_);
  wallField("Rotation (degrees)", 160, rotation_);
  ui_.addHint(rotation_, "Clockwise rotation around the wall's center.");
  auto button = [&](const char *text, uint32_t action, Placement p) {
    auto id = ui_.createButton(text, action);
    ui_.setButtonStyle(id, theme.styles.at("button").at("default"));
    ui_.addButton(panel_, id, Layer::Inner, p);
    return id;
  };
  save_ = button("Save light", SaveSceneLight, {0, 252, 120, 36});
  saveWall_ = button("Save wall", SaveSceneWall, {0, 316, 120, 36});
  remove_ = button("Delete", DeleteLightingSelection, {132, 252, 120, 36});
  message_ = label("", {0, 304, 252, 96});
  ui_.setLabelStyle(message_, theme.styles.at("label").at("error"));
  selection();
  return true;
}
const vtt::Scene *BoardLighting::currentScene() const {
  const auto &scenes = session_.scenes();
  const auto found =
      std::find_if(scenes.begin(), scenes.end(), [&](const auto &value) {
        return value.id == selectedScene_;
      });
  return found == scenes.end() ? nullptr : &*found;
}
vtt::Point BoardLighting::toScreen(vtt::Point world) const {
  const auto p = camera_.toScreen(world);
  return {p.x + viewport_.x, p.y + viewport_.y};
}
void BoardLighting::show(bool open) {
  panelOpen_ = open;
  ui_.setVisible(ui_.container(panel_)->placement, open);
  ui_.setVisible(ui_.container(views_.sceneSidebar)->placement, !open);
}
void BoardLighting::setScene(uint32_t id, vtt::Bounds viewport,
                             vtt::Point image) {
  if (selectedScene_ != id || !session_.campaign() ||
      campaign_ != session_.campaign()->directory)
    reset();
  selectedScene_ = scene_ = id;
  campaign_ = session_.campaign() ? session_.campaign()->directory
                                  : std::filesystem::path{};
  viewport_ = viewport;
  image_ = image;
  const auto *workspace = ui_.container(views_.editorWorkspace);
  ui_.setContainerSize(panel_, 280, std::max(112.f, workspace->height - 92));
}
bool BoardLighting::visible() const {
  const auto *scene = currentScene();
  return ui_.activeView() == views_.sceneEditor && session_.inCampaign() &&
         session_.campaign() && scene && scene->allowsTokens() &&
         image_.x > 0 && image_.y > 0;
}
bool BoardLighting::allowed() const {
  return visible() && session_.mode() == vtt::Mode::DM &&
         !views_.entityModalOpen && !views_.exitModalOpen &&
         !views_.pdfPageModalOpen && !views_.sceneModalOpen &&
         !ui_.contextMenuOpen();
}
std::optional<vtt::Point> BoardLighting::point(vtt::Point screen) const {
  if (!allowed())
    return {};
  if (screen.x < viewport_.x || screen.y < viewport_.y ||
      screen.x >= viewport_.x + viewport_.width ||
      screen.y >= viewport_.y + viewport_.height)
    return {};
  auto world =
      camera_.toWorld({screen.x - viewport_.x, screen.y - viewport_.y});
  if (!std::isfinite(world.x) || !std::isfinite(world.y) || world.x < 0 ||
      world.y < 0 || world.x >= image_.x || world.y >= image_.y)
    return {};
  return world;
}
void BoardLighting::cancelDrawing() {
  const bool captured = drawing_ || dragLight_ || dragWall_;
  mode_ = Mode::None;
  drawing_ = false;
  dragLight_ = 0;
  dragWall_ = 0;
  dragMoved_ = false;
  if (captured)
    SDL_CaptureMouse(false);
}
void BoardLighting::reset() {
  cancelDrawing();
  selectedLight_ = selectedWall_ = scene_ = selectedScene_ = 0;
  campaign_.clear();
  image_ = {};
  if (panel_.valid()) {
    show(false);
    selection();
  }
}
bool BoardLighting::escape() {
  if (editing()) {
    cancelDrawing();
    selection();
    return true;
  }
  if (panelOpen_) {
    show(false);
    selectedLight_ = selectedWall_ = 0;
    selection();
    return true;
  }
  return false;
}
void BoardLighting::poll(float seconds) {
  if (!visible() || session_.mode() != vtt::Mode::DM ||
      scene_ != selectedScene_ ||
      (session_.campaign() && campaign_ != session_.campaign()->directory)) {
    cancelDrawing();
    selectedLight_ = selectedWall_ = 0;
    show(false);
    scene_ = selectedScene_;
    campaign_ = session_.campaign() ? session_.campaign()->directory
                                    : std::filesystem::path{};
  }
  if (editing() && !allowed()) {
    cancelDrawing();
    selection();
  }

  if (const auto *scene = currentScene()) {
    ui_.setLabelText(
        unit_, "Light radius (" +
                   std::string(vtt::distanceUnitName(scene->distanceUnit)) +
                   ")");
    const auto unit = std::string(vtt::distanceUnitName(scene->distanceUnit));
    ui_.setLabelText(widthUnit_, "Width (" + unit + ")");
    ui_.setLabelText(heightUnit_, "Height (" + unit + ")");
  }
}
void BoardLighting::selection() {
  if (!panel_.valid())
    return;
  ui_.setVisible(ui_.container(fields_)->placement, selectedLight_ != 0);
  ui_.setVisible(ui_.container(wallFields_)->placement, selectedWall_ != 0);
  ui_.setVisible(ui_.button(save_)->placement, selectedLight_ != 0);
  ui_.setVisible(ui_.button(saveWall_)->placement, selectedWall_ != 0);
  ui_.setVisible(ui_.button(remove_)->placement,
                 selectedLight_ || selectedWall_);
  ui_.setPlacement(ui_.button(remove_)->placement,
                   {132, selectedWall_ ? 316.f : 252.f, 120, 36});
  ui_.setPlacement(ui_.label(message_)->placement,
                   {0, selectedWall_ ? 368.f : 304.f, 252, 96});
  ui_.setLabelText(
      status_,
      mode_ == Mode::Wall    ? "Drag to draw a wall.\nEscape cancels."
      : mode_ == Mode::Light ? "Click to place a light.\nEscape cancels."
      : selectedLight_ ? "Edit this light below.\nDrag its marker to move it."
      : selectedWall_
          ? "Drag to move this wall.\nScroll to rotate by 5 degrees."
          : "Select a light or wall\nin the scene preview.");
  ui_.setLabelText(
      views_.sceneToolHint,
      mode_ == Mode::Wall
          ? "Drag to draw a wall | Right-click or Escape cancels"
      : mode_ == Mode::Light
          ? "Click to place a light | Right-click or Escape cancels"
      : selectedWall_
          ? "Drag wall to move | wheel rotates 5 degrees | edit size and "
            "rotation in the left panel"
          : "Drag to pan | wheel to zoom | click a light or wall to edit");
  ui_.setLabelText(message_, "");
}
void BoardLighting::selectLight(uint32_t id) {
  const auto &lights = currentScene()->lighting.lights;
  const auto it = std::find_if(lights.begin(), lights.end(),
                               [id](const auto &l) { return l.id == id; });
  if (it == lights.end())
    return;
  selectedLight_ = id;
  selectedWall_ = 0;
  ui_.setInputText(name_, it->name);
  ui_.setInputText(range_,
                   it->range > 0 ? vtt::formatTileSize(it->range) : "0");
  selection();
  show(true);
}
void BoardLighting::wallFields() {
  const auto *scene = currentScene();
  if (!scene || !scene->allowsTokens())
    return;
  for (const auto &wall : scene->lighting.walls)
    if (wall.id == selectedWall_) {
      const double unitsPerPixel = scene->distancePerTile / scene->tileSize;
      ui_.setInputText(width_, vtt::formatTileSize(wall.width * unitsPerPixel));
      ui_.setInputText(height_,
                       vtt::formatTileSize(wall.height * unitsPerPixel));
      ui_.setInputText(rotation_, wall.rotation > 0
                                      ? vtt::formatTileSize(wall.rotation)
                                      : "0");
      return;
    }
}
void BoardLighting::selectWall(uint32_t id) {
  selectedWall_ = id;
  selectedLight_ = 0;
  wallFields();
  selection();
  show(true);
}
bool BoardLighting::commit(vtt::SceneLighting lighting) {
  if (!session_.setSceneLighting(selectedScene_, std::move(lighting))) {
    ui_.setLabelText(message_, session_.error());
    return false;
  }
  ui_.setLabelText(message_, "");
  return true;
}
bool BoardLighting::action(const UIEvent &event) {
  if (event.type != UIEventType::Click && event.type != UIEventType::Submit)
    return false;
  switch (event.actionId) {
  case AddSceneWall:
  case AddSceneLight:
  case SaveSceneLight:
  case SaveSceneWall:
  case DeleteLightingSelection:
  case CloseSceneLighting:
    break;
  default:
    return false;
  }
  if (!allowed())
    return true;
  if ((event.actionId == SaveSceneLight || event.actionId == SaveSceneWall ||
       event.actionId == DeleteLightingSelection) &&
      (scene_ != selectedScene_ || campaign_ != session_.campaign()->directory))
    return true;
  if (event.actionId == CloseSceneLighting) {
    cancelDrawing();
    selectedLight_ = selectedWall_ = 0;
    selection();
    show(false);
    return true;
  }
  if (event.actionId == AddSceneWall || event.actionId == AddSceneLight) {
    cancelDrawing();
    selectedLight_ = selectedWall_ = 0;
    mode_ = event.actionId == AddSceneWall ? Mode::Wall : Mode::Light;
    scene_ = selectedScene_;
    campaign_ = session_.campaign()->directory;
    selection();
    show(false);
    return true;
  }
  auto lighting = currentScene()->lighting;
  if (event.actionId == SaveSceneWall && selectedWall_) {
    const auto width = vtt::parseTileSize(ui_.input(width_)->text);
    const auto height = vtt::parseTileSize(ui_.input(height_)->text);
    const auto rotation = vtt::parseWallRotation(ui_.input(rotation_)->text);
    if (!width || !height || !rotation) {
      ui_.setLabelText(message_,
                       "Enter positive dimensions and a rotation in degrees.");
      return true;
    }
    for (auto &wall : lighting.walls)
      if (wall.id == selectedWall_) {
        const auto &scene = *currentScene();
        wall.width = *width / scene.distancePerTile * scene.tileSize;
        wall.height = *height / scene.distancePerTile * scene.tileSize;
        wall.rotation = *rotation;
      }
    if (!vtt::validLighting(lighting)) {
      ui_.setLabelText(message_, "Wall dimensions exceed the scene limits.");
      return true;
    }
    if (commit(std::move(lighting)))
      wallFields();
  } else if (event.actionId == SaveSceneLight && selectedLight_) {
    const auto range = vtt::parseLightRange(ui_.input(range_)->text);
    if (!range) {
      ui_.setLabelText(message_, "Use a light radius from 0 to 1000000.");
      return true;
    }
    for (auto &light : lighting.lights)
      if (light.id == selectedLight_) {
        light.name = ui_.input(name_)->text;
        light.range = *range;
      }
    if (!vtt::validLighting(lighting)) {
      ui_.setLabelText(message_, "Enter a light name of 1-48 UTF-8 bytes.");
      return true;
    }
    commit(std::move(lighting));
  } else if (event.actionId == DeleteLightingSelection &&
             (selectedLight_ || selectedWall_)) {
    std::erase_if(lighting.lights,
                  [&](const auto &l) { return l.id == selectedLight_; });
    std::erase_if(lighting.walls,
                  [&](const auto &w) { return w.id == selectedWall_; });
    if (commit(std::move(lighting))) {
      cancelDrawing();
      selectedLight_ = selectedWall_ = 0;
      selection();
    }
  }
  return true;
}
vtt::SceneWall BoardLighting::draftWall() const {
  return {0, std::min(start_.x, mouse_.x), std::min(start_.y, mouse_.y),
          std::abs(start_.x - mouse_.x), std::abs(start_.y - mouse_.y)};
}
vtt::SceneWall BoardLighting::displayedWall(vtt::SceneWall wall) const {
  if (wall.id == dragWall_ && dragMoved_) {
    wall.x = std::clamp(wall.x + mouse_.x - dragStart_.x, 0.,
                        vtt::MaxLightCoordinate - wall.width);
    wall.y = std::clamp(wall.y + mouse_.y - dragStart_.y, 0.,
                        vtt::MaxLightCoordinate - wall.height);
  }
  return wall;
}
vtt::SceneLighting BoardLighting::previewLighting() const {
  if (!visible())
    return {};
  auto lighting = currentScene()->lighting;
  for (auto &wall : lighting.walls)
    wall = displayedWall(wall);
  return lighting;
}
bool BoardLighting::pointer(const SDL_Event &event) {
  if (!editing())
    return false;
  if (!allowed() || event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
      event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
    cancelDrawing();
    selection();
    return false;
  }
  if ((event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) ||
      (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
       event.button.button == SDL_BUTTON_RIGHT)) {
    cancelDrawing();
    selection();
    return true;
  }
  if (event.type == SDL_EVENT_MOUSE_MOTION) {
    if (auto world = point({event.motion.x, event.motion.y}))
      mouse_ = *world;
    if (dragLight_ || dragWall_) {
      const auto delta = toScreen(mouse_), origin = toScreen(dragStart_);
      dragMoved_ |= std::hypot(delta.x - origin.x, delta.y - origin.y) > 3;
    }
    return drawing_ || dragLight_ || dragWall_;
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      event.button.button == SDL_BUTTON_LEFT &&
      !ui_.hitTest(event.button.x, event.button.y).valid()) {
    auto world = point({event.button.x, event.button.y});
    if (!world)
      return true;
    mouse_ = *world;
    if (mode_ == Mode::Wall) {
      start_ = mouse_;
      drawing_ = true;
      SDL_CaptureMouse(true);
      return true;
    }
    if (mode_ == Mode::Light) {
      auto lighting = currentScene()->lighting;
      uint32_t id = 1;
      for (const auto &l : lighting.lights)
        id = std::max(id, l.id + 1);
      lighting.lights.push_back(
          {id, "Light " + std::to_string(id), world->x, world->y,
           std::min(vtt::MaxLightRange, currentScene()->distancePerTile * 3)});
      if (commit(std::move(lighting))) {
        mode_ = Mode::None;
        selectLight(id);
      }
      return true;
    }
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
      event.button.button == SDL_BUTTON_LEFT &&
      (drawing_ || dragLight_ || dragWall_)) {
    const auto destination = point({event.button.x, event.button.y});
    if (destination && !ui_.hitTest(event.button.x, event.button.y).valid()) {
      mouse_ = *destination;
      if (dragLight_ || dragWall_) {
        const auto p = toScreen(mouse_), origin = toScreen(dragStart_);
        dragMoved_ |= std::hypot(p.x - origin.x, p.y - origin.y) > 3;
      }
      auto lighting = currentScene()->lighting;
      if (drawing_) {
        auto wall = draftWall();
        if (wall.width >= 1 && wall.height >= 1) {
          wall.id = 1;
          for (const auto &w : lighting.walls)
            wall.id = std::max(wall.id, w.id + 1);
          lighting.walls.push_back(wall);
          if (commit(std::move(lighting))) {
            selectWall(wall.id);
          }
        }
      } else if (dragLight_ && dragMoved_) {
        for (auto &light : lighting.lights)
          if (light.id == dragLight_) {
            light.x = mouse_.x;
            light.y = mouse_.y;
          }
        commit(std::move(lighting));
      } else if (dragWall_ && dragMoved_) {
        for (auto &wall : lighting.walls)
          wall = displayedWall(wall);
        commit(std::move(lighting));
      }
    }
    cancelDrawing();
    selection();
    return true;
  }
  return false;
}
bool BoardLighting::boardPointer(const SDL_Event &event, bool consumed) {
  if (allowed() && !consumed && selectedWall_ && mode_ == Mode::None &&
      event.type == SDL_EVENT_MOUSE_WHEEL &&
      !ui_.hitTest(event.wheel.mouse_x, event.wheel.mouse_y).valid() &&
      point({event.wheel.mouse_x, event.wheel.mouse_y})) {
    const double steps = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                             ? -event.wheel.y
                             : event.wheel.y;
    if (!std::isfinite(steps) || steps == 0)
      return true;
    auto lighting = currentScene()->lighting;
    for (auto &wall : lighting.walls)
      if (wall.id == selectedWall_)
        wall.rotation = vtt::normalizeWallRotation(wall.rotation + steps * 5);
    if (commit(std::move(lighting)))
      wallFields();
    return true;
  }
  if (!allowed() || consumed || editing() ||
      event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.button.button != SDL_BUTTON_LEFT ||
      ui_.hitTest(event.button.x, event.button.y).valid())
    return false;
  auto world = point({event.button.x, event.button.y});
  if (!world)
    return false;
  const auto &lighting = currentScene()->lighting;
  for (auto it = lighting.lights.rbegin(); it != lighting.lights.rend(); ++it) {
    const auto screen = toScreen({float(it->x), float(it->y)});
    if (std::hypot(screen.x - event.button.x, screen.y - event.button.y) <=
        12) {
      selectLight(it->id);
      dragLight_ = it->id;
      dragMoved_ = false;
      dragStart_ = mouse_ = *world;
      SDL_CaptureMouse(true);
      return true;
    }
  }
  const double tolerance = 5 / camera_.scale();
  for (auto it = lighting.walls.rbegin(); it != lighting.walls.rend(); ++it) {
    if (vtt::wallContains(*it, *world, tolerance)) {
      selectWall(it->id);
      dragWall_ = it->id;
      dragMoved_ = false;
      dragStart_ = mouse_ = *world;
      SDL_CaptureMouse(true);
      return true;
    }
  }
  return false;
}
std::vector<RenderLight> BoardLighting::lights() const {
  std::vector<RenderLight> result;
  if (!visible())
    return result;
  const auto &scene = *currentScene();
  for (const auto &light : scene.lighting.lights)
    if (light.range > 0)
      result.push_back({dragLight_ == light.id && dragMoved_
                            ? mouse_
                            : vtt::Point{float(light.x), float(light.y)},
                        vtt::lightRadiusPixels(scene, light.range)});
  return result;
}
void BoardLighting::draw(Renderer &renderer, Target &target) {
  if (!visible() || session_.mode() != vtt::Mode::DM)
    return;
  const auto *workspace = ui_.container(views_.editorWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  auto bounds = camera_.bounds();
  bounds.x += viewport_.x;
  bounds.y += viewport_.y;
  const Rect clip{
      std::max(viewport_.x, bounds.x) * sx,
      std::max(viewport_.y, bounds.y) * sy,
      (std::min(viewport_.x + viewport_.width, bounds.x + bounds.width) -
       std::max(viewport_.x, bounds.x)) *
          sx,
      (std::min(viewport_.y + viewport_.height, bounds.y + bounds.height) -
       std::max(viewport_.y, bounds.y)) *
          sy};
  if (clip.w <= 0 || clip.h <= 0)
    return;
  target.scissor(clip);
  const auto wall = [&](const vtt::SceneWall &w, bool selected) {
    const auto corners = vtt::wallCorners(w);
    for (size_t i = 0; i < corners.size(); ++i) {
      auto a = toScreen(corners[i]),
           b = toScreen(corners[(i + 1) % corners.size()]);
      a = {a.x * sx, a.y * sy};
      b = {b.x * sx, b.y * sy};
      const float length = std::hypot(b.x - a.x, b.y - a.y);
      if (length <= 0)
        continue;
      const float half = selected ? 1.5f : .75f;
      const float nx = (b.y - a.y) / length * half,
                  ny = (a.x - b.x) / length * half;
      renderer.drawQuad(target,
                        {{{a.x + nx, a.y + ny},
                          {b.x + nx, b.y + ny},
                          {a.x - nx, a.y - ny},
                          {b.x - nx, b.y - ny}}},
                        selected ? Color(.2f, 1, .5f)
                                 : Color(.9f, .65f, .25f, .7f));
    }
  };
  for (const auto &w : currentScene()->lighting.walls)
    wall(displayedWall(w), w.id == selectedWall_);
  if (drawing_)
    wall(draftWall(), true);
  for (const auto &light : currentScene()->lighting.lights) {
    auto p = toScreen(dragLight_ == light.id && dragMoved_
                          ? mouse_
                          : vtt::Point{float(light.x), float(light.y)});
    const Color color =
        light.id == selectedLight_ ? Color(.2f, 1, .5f) : Color(1, .8f, .3f);
    renderer.drawRadialLight(
        target, {(p.x - 12) * sx, (p.y - 12) * sy, 24 * sx, 24 * sy}, color);
    renderer.drawRectOutline(
        target, {(p.x - 4) * sx, (p.y - 4) * sy, 8 * sx, 8 * sy}, color, 2);
  }
  target.disableScissor();
}
} // namespace app_ui
