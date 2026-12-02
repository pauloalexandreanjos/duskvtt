#include "scene_editor.hpp"
#include "campaign_assets.hpp"
#include <SDL3_image/SDL_image.h>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
std::string utf8(const std::filesystem::path &path) {
  const auto value = path.u8string();
  return {value.begin(), value.end()};
}
bool contains(vtt::Bounds bounds, float x, float y) {
  return x >= bounds.x && y >= bounds.y && x < bounds.x + bounds.width &&
         y < bounds.y + bounds.height;
}
} // namespace

SceneEditor::~SceneEditor() { releasePreview(); }
void SceneEditor::releasePreview() {
  if (preview_ != INVALID_TEXTURE_ID)
    gpu_.renderer().textures().release(preview_);
  preview_ = INVALID_TEXTURE_ID;
}
void SceneEditor::resize(float width, float height) {
  width_ = width;
  height_ = height;
  const auto bounds = scenePreviewBounds(width, height);
  camera_.resize(bounds.width, bounds.height);
  lightingContext();
  if (active())
    refresh();
}
void SceneEditor::reset() {
  lighting_.reset();
  picker_.cancel();
  releasePreview();
  selected_ = 0;
  dragging_ = false;
  draftImage_.clear();
  error_.clear();
  showSceneModal(ui_, views_, false);
}
void SceneEditor::refresh() {
  refreshScenes(ui_, views_, session_.scenes(), selected_, error_,
                [&](std::string_view text) {
                  return gpu_.renderer().measureTextGlyphs(text);
                });
}
void SceneEditor::open() {
  if (session_.mode() != vtt::Mode::DM || !session_.campaign())
    return;
  reset();
  ui_.changeView(views_.sceneEditor);
  refresh();
  if (!session_.scenes().empty())
    select(session_.scenes().front().id);
}
void SceneEditor::close() {
  reset();
  SDL_CaptureMouse(false);
  ui_.changeView(views_.game);
}
void SceneEditor::select(uint32_t id) {
  const auto &scenes = session_.scenes();
  const auto scene = std::find_if(scenes.begin(), scenes.end(),
                                  [id](const auto &s) { return s.id == id; });
  if (scene == scenes.end() || !session_.campaign())
    return;
  error_.clear();
  ui_.setInputText(views_.tileSize, vtt::formatTileSize(scene->tileSize));
  ui_.setInputText(views_.tileDistance, vtt::formatTileSize(scene->distancePerTile));
  selectDistanceUnit(views_.tileDistanceUnit, scene->distanceUnit);
  if (selected_ == id && preview_ != INVALID_TEXTURE_ID) {
    camera_.reset();
    lightingContext();
    refresh();
    return;
  }
  selected_ = id;
  releasePreview();
  auto path = vtt::checkedAssetPath(session_.campaign()->directory / "assets",
                                    scene->image, false, error_);
  if (path && validateImage(*path)) {
    auto &textures = gpu_.renderer().textures();
    textures.load("scene-editor-preview", utf8(*path));
    const auto candidate = textures.getId("scene-editor-preview");
    const bool uploaded = textures.execute();
    if (candidate != INVALID_TEXTURE_ID && uploaded) {
      preview_ = candidate;
      const auto &image = textures.access(preview_);
      camera_.setBoard(float(image.getWidth()), float(image.getHeight()));
    } else {
      if (candidate != INVALID_TEXTURE_ID)
        textures.release(candidate);
      error_ = "Could not upload the scene image.";
    }
  }
  lightingContext();
  refresh();
}
void SceneEditor::lightingContext() {
  vtt::Point image{};
  if (preview_ != INVALID_TEXTURE_ID) {
    const auto &texture = gpu_.renderer().textures().access(preview_);
    image = {float(texture.getWidth()), float(texture.getHeight())};
  }
  lighting_.setScene(selected_, scenePreviewBounds(width_, height_), image);
}
bool SceneEditor::validateImage(const std::filesystem::path &path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) {
    error_ = "Choose an existing image file.";
    return false;
  }
  const auto bytes = std::filesystem::file_size(path, ec);
  if (ec || !bytes || bytes > vtt::MaxAssetBytes) {
    error_ = "Scene images must be nonempty files of at most 64 MiB.";
    return false;
  }
  std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
      IMG_Load(utf8(path).c_str()), SDL_DestroySurface);
  if (!image) {
    error_ = "Could not load the image. Choose a valid image file.";
    return false;
  }
  if (image->w <= 0 || image->h <= 0 || image->w > 16384 || image->h > 16384 ||
      uint64_t(image->w) * uint64_t(image->h) > 64 * 1024 * 1024) {
    error_ = "Choose an image up to 16384 pixels per side and 64 megapixels.";
    return false;
  }
  return true;
}
void SceneEditor::newScene() {
  error_.clear();
  draftImage_.clear();
  ui_.setInputText(views_.sceneName, "");
  ui_.setInputText(views_.newTileDistance, "1");
  selectDistanceUnit(views_.newTileDistanceUnit, vtt::DistanceUnit::Mt);
  ui_.setCheckboxChecked(views_.newSceneGridless, false);
  ui_.setCheckboxChecked(views_.newSceneMain, session_.scenes().empty());
  ui_.setCheckboxEnabled(views_.newSceneMain, !session_.scenes().empty());
  ui_.setLabelText(views_.sceneImageName, "No image selected");
  ui_.setLabelText(views_.sceneModalError, "");
  ui_.setButtonEnabled(views_.browseSceneImage, true);
  ui_.setButtonEnabled(views_.createScene, true);
  showSceneModal(ui_, views_, true);
  dragging_ = false;
  SDL_CaptureMouse(false);
}
void SceneEditor::cancelScene() {
  picker_.cancel();
  draftImage_.clear();
  error_.clear();
  showSceneModal(ui_, views_, false);
  refresh();
}
void SceneEditor::createScene() {
  const auto distance =
      vtt::parseTileSize(ui_.input(views_.newTileDistance)->text);
  if (!distance) {
    ui_.setLabelText(views_.sceneModalError,
                     "Enter a distance per tile greater than 0.");
    return;
  }
  if (draftImage_.empty()) {
    ui_.setLabelText(views_.sceneModalError, "Choose an image for the scene.");
    return;
  }
  if (!validateImage(draftImage_)) {
    ui_.setLabelText(views_.sceneModalError, error_);
    return;
  }
  const auto *unit = ui_.combo(views_.newTileDistanceUnit);
  const vtt::SceneOptions options{
      ui_.checkbox(views_.newSceneGridless)->checked,
      ui_.checkbox(views_.newSceneMain)->checked, *distance,
      unit->items[unit->selected] == "inch" ? vtt::DistanceUnit::Inch
                                            : vtt::DistanceUnit::Mt};
  if (!session_.createScene(ui_.input(views_.sceneName)->text, draftImage_,
                            options)) {
    ui_.setLabelText(views_.sceneModalError, session_.error());
    return;
  }
  draftImage_.clear();
  showSceneModal(ui_, views_, false);
  select(session_.scenes().back().id);
}
void SceneEditor::selectDistanceUnit(ComboId &id, vtt::DistanceUnit unit) {
  const auto old = *ui_.combo(id);
  const auto name = std::string(vtt::distanceUnitName(unit));
  if (old.items[old.selected] == name)
    return;
  const auto element = *ui_.element(old.placement);
  ui_.remove(old.placement);
  id = ui_.createCombo({name, name == "mt" ? "inch" : "mt"}, old.actionId, 2);
  ui_.setComboStyle(id, old.style);
  ui_.setComboFont(id, old.font);
  ui_.setComboScrollbarStyles(id, old.scrollbarTrackStyle,
                              old.scrollbarThumbStyle);
  ui_.addCombo(element.parent, id, element.layer, element.placement);
}
void SceneEditor::editTileDistance() {
  if (!selected_ || ui_.checkbox(views_.sceneGridless)->checked)
    return;
  const auto value = vtt::parseTileSize(ui_.input(views_.tileDistance)->text);
  const auto *combo = ui_.combo(views_.tileDistanceUnit);
  const auto unit = combo->items[combo->selected] == "inch"
                        ? vtt::DistanceUnit::Inch
                        : vtt::DistanceUnit::Mt;
  if (!value)
    error_ = "Enter a distance per tile greater than 0.";
  else if (!session_.setSceneTileDistance(selected_, *value, unit))
    error_ = session_.error();
  else
    error_.clear();
  refresh();
}
void SceneEditor::editTileSize() {
  if (ui_.checkbox(views_.sceneGridless)->checked)
    return;
  auto value = vtt::parseTileSize(ui_.input(views_.tileSize)->text);
  if (!value)
    error_ = "Enter a tile size greater than 0 to show square tiles.";
  else if (!session_.setSceneTileSize(selected_, *value))
    error_ = session_.error();
  else
    error_.clear();
  refresh();
}
bool SceneEditor::action(const UIEvent &event) {
  const bool activate =
      event.type == UIEventType::Click || event.type == UIEventType::Submit;
  if (event.actionId == OpenSceneCreator && activate) {
    open();
    return true;
  }
  if (!active())
    return false;
  if (picker_.pending())
    return true;
  if (!views_.sceneModalOpen && lighting_.action(event)) {
    refresh();
    return true;
  }
  if (event.actionId == EditTileDistance &&
      (event.type == UIEventType::ValueChanged || event.type == UIEventType::Submit)) {
    if (!views_.sceneModalOpen) editTileDistance();
    return true;
  }
  if (event.actionId == ToggleSceneGridless &&
      event.type == UIEventType::ValueChanged) {
    if (!views_.sceneModalOpen) {
      if (!session_.setSceneGridless(selected_, ui_.checkbox(views_.sceneGridless)->checked))
        error_ = session_.error();
      else {
        error_.clear();
        const auto &scenes = session_.scenes();
        auto scene = std::find_if(scenes.begin(), scenes.end(),
                                  [&](const auto &s) { return s.id == selected_; });
        if (scene != scenes.end())
          ui_.setInputText(views_.tileSize, vtt::formatTileSize(scene->tileSize));
      }
      refresh();
    }
    return true;
  }
  if (event.actionId == EditTileSize &&
      (event.type == UIEventType::ValueChanged ||
       event.type == UIEventType::Submit)) {
    if (!views_.sceneModalOpen)
      editTileSize();
    return true;
  }
  if (!activate)
    return true;
  if (views_.sceneModalOpen) {
    switch (event.actionId) {
    case ChooseSceneImage:
      ui_.setLabelText(views_.sceneModalError, "");
      ui_.setButtonEnabled(views_.browseSceneImage, false);
      ui_.setButtonEnabled(views_.createScene, false);
      picker_.open(gpu_.getDevice().getWindow(gpu_.windowId()).pointer(),
                   SDL_ShowOpenFileDialog, CampaignFileDialog::Filter::Image);
      break;
    case CreateScene:
      createScene();
      break;
    case CancelScene:
      cancelScene();
      break;
    default:
      break;
    }
  } else {
    switch (event.actionId) {
    case CloseSceneCreator:
      close();
      break;
    case AddScene:
      newScene();
      break;
    case SelectScene:
      for (const auto &row : views_.sceneRows)
        if (event.source == componentRef(ComponentType::Button, row.button)) {
          select(row.id);
          break;
        }
      break;
    case SetMainScene:
      if (!session_.setMainScene(selected_))
        error_ = session_.error();
      else
        error_.clear();
      refresh();
      break;
    case FitScene:
      camera_.reset();
      break;
    default:
      break;
    }
  }
  return true;
}
bool SceneEditor::escape() {
  if (!active())
    return false;
  if (!views_.sceneModalOpen && lighting_.escape()) return true;
  if (views_.sceneModalOpen)
    cancelScene();
  else
    close();
  return true;
}
void SceneEditor::poll() {
  if (active()) lighting_.poll();
  auto result = picker_.poll();
  if (!result || !active() || !views_.sceneModalOpen)
    return;
  ui_.setButtonEnabled(views_.browseSceneImage, true);
  ui_.setButtonEnabled(views_.createScene, true);
  if (!result->error.empty()) {
    ui_.setLabelText(views_.sceneModalError,
                     "Could not open the image file picker.");
    return;
  }
  if (result->path.empty())
    return; // Cancel keeps any previously selected file.
  const auto path = std::filesystem::path(
      std::u8string(result->path.begin(), result->path.end()));
  error_.clear();
  if (!validateImage(path)) {
    ui_.setLabelText(views_.sceneModalError, error_);
    return;
  }
  draftImage_ = path;
  ui_.setLabelText(views_.sceneImageName, utf8(path.filename()));
  ui_.setLabelText(views_.sceneModalError, "");
}
void SceneEditor::pointer(const SDL_Event &event, bool consumed) {
  if (!active())
    return;
  const auto revision = session_.revision();
  if (lighting_.pointer(event) || lighting_.boardPointer(event, consumed)) {
    dragging_ = false;
    if (session_.revision() != revision) refresh();
    return;
  }
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
      event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
    dragging_ = false;
    SDL_CaptureMouse(false);
  }
  if (views_.sceneModalOpen || preview_ == INVALID_TEXTURE_ID)
    return;
  const auto bounds = scenePreviewBounds(width_, height_);
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      (event.button.button == SDL_BUTTON_LEFT ||
       event.button.button == SDL_BUTTON_MIDDLE) &&
      !consumed &&
      contains(bounds, event.button.x, event.button.y) &&
      !ui_.hitTest(event.button.x, event.button.y).valid()) {
    dragging_ = true;
    SDL_CaptureMouse(true);
  }
  if (event.type == SDL_EVENT_MOUSE_MOTION && dragging_)
    camera_.pan({event.motion.xrel, event.motion.yrel});
  if (event.type == SDL_EVENT_MOUSE_WHEEL && !consumed &&
      contains(bounds, event.wheel.mouse_x, event.wheel.mouse_y) &&
      !ui_.hitTest(event.wheel.mouse_x, event.wheel.mouse_y).valid()) {
    const float direction =
        event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
    camera_.zoomAt(direction * event.wheel.y, {event.wheel.mouse_x - bounds.x,
                                               event.wheel.mouse_y - bounds.y});
  }
}
bool SceneEditor::prepareLighting(Renderer &renderer, Frame &frame, LightingRenderer &lighting) {
  const auto &scenes = session_.scenes();
  const auto chosen = std::find_if(scenes.begin(), scenes.end(),
      [&](const auto &value) { return value.id == selected_; });
  const auto sources = lighting_.lights();
  if (!active() || preview_ == INVALID_TEXTURE_ID || chosen == scenes.end() ||
      !chosen->allowsTokens() || sources.empty()) return true;
  // Preview authored lighting without changing the live scene's enabled flag.
  auto preview = *chosen;
  preview.lighting = lighting_.previewLighting();
  preview.lighting.enabled = true;
  const auto viewport = scenePreviewBounds(width_, height_);
  return lighting.prepare(renderer, frame, camera_, {width_, height_}, preview, sources,
                           {viewport.x, viewport.y});
}
void SceneEditor::drawLighting(Frame &frame, Target &target, LightingRenderer &lighting) {
  if (!active()) return;
  const auto viewport = scenePreviewBounds(width_, height_);
  auto bounds = camera_.bounds();
  bounds.x += viewport.x; bounds.y += viewport.y;
  const float sx = target.width() / width_, sy = target.height() / height_;
  const float left = std::max(viewport.x, bounds.x), top = std::max(viewport.y, bounds.y);
  lighting.draw(frame, target, {left * sx, top * sy,
      (std::min(viewport.x + viewport.width, bounds.x + bounds.width) - left) * sx,
      (std::min(viewport.y + viewport.height, bounds.y + bounds.height) - top) * sy});
  lighting_.draw(gpu_.renderer(), target);
}
void SceneEditor::draw(Renderer &renderer, Target &target) {
  if (!active() || session_.scenes().empty())
    return;
  const auto viewport = scenePreviewBounds(width_, height_);
  const float sx = target.width() / width_, sy = target.height() / height_;
  renderer.drawRect(target,
                    {viewport.x * sx, viewport.y * sy, viewport.width * sx,
                     viewport.height * sy},
                    Color(0, 0, 0, 1));
  if (preview_ == INVALID_TEXTURE_ID)
    return;
  const auto &image = renderer.textures().access(preview_);
  auto bounds = camera_.bounds();
  bounds.x += viewport.x;
  bounds.y += viewport.y;
  target.scissor({viewport.x * sx, viewport.y * sy, viewport.width * sx,
                  viewport.height * sy});
  renderer.drawTexture(
      target, image, {0, 0, float(image.getWidth()), float(image.getHeight())},
      {bounds.x * sx, bounds.y * sy, bounds.width * sx, bounds.height * sy});
  const auto size = vtt::parseTileSize(ui_.input(views_.tileSize)->text);
  if (!ui_.checkbox(views_.sceneGridless)->checked && size) {
    const auto grid = vtt::squareGrid(bounds, viewport, camera_.scale(), *size);
    for (float x : grid.vertical)
      renderer.drawRect(
          target,
          {x * sx, bounds.y * sy, std::max(1.f, sx), bounds.height * sy},
          Color(1, 1, 1, .45f));
    for (float y : grid.horizontal)
      renderer.drawRect(
          target, {bounds.x * sx, y * sy, bounds.width * sx, std::max(1.f, sy)},
          Color(1, 1, 1, .45f));
  }
  target.disableScissor();
}
} // namespace app_ui
