#pragma once

#include "app_ui.hpp"
#include "campaign_file_dialog.hpp"
#include "board_lighting.hpp"

namespace app_ui {
// DM-only editor controller. Preview camera/selection never activate a game
// scene or change any player's camera.
class SceneEditor {
public:
  SceneEditor(vtt::Session &session, dusk::ui::UIContext &ui, Views &views,
              dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), gpu_(gpu) {}
  ~SceneEditor();
  bool build(const dusk::ui::JsonDocument &theme) { return lighting_.build(theme); }
  bool active() const { return ui_.activeView() == views_.sceneEditor; }
  bool action(const dusk::ui::UIEvent &event);
  bool escape();
  void pointer(const SDL_Event &event, bool consumed);
  void resize(float width, float height);
  void poll();
  void reset();
  void draw(dusk::Renderer &renderer, dusk::Target &target);
  bool prepareLighting(dusk::Renderer &, dusk::Frame &, LightingRenderer &);
  void drawLighting(dusk::Frame &, dusk::Target &, LightingRenderer &);
  BoardLighting &lightingTools() { return lighting_; }

private:
  void open();
  void close();
  void select(uint32_t id);
  void newScene();
  void cancelScene();
  void createScene();
  void editTileSize();
  void editTileDistance();
  void selectDistanceUnit(dusk::ui::ComboId &, vtt::DistanceUnit);
  void refresh();
  void releasePreview();
  void lightingContext();
  bool validateImage(const std::filesystem::path &path);
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::GraphicsContext &gpu_;
  CampaignFileDialog picker_;
  vtt::BoardCamera camera_;
  BoardLighting lighting_{session_, ui_, views_, camera_};
  uint32_t selected_ = 0;
  dusk::TextureId preview_ = dusk::INVALID_TEXTURE_ID;
  std::filesystem::path draftImage_;
  std::string error_;
  float width_ = 1280, height_ = 800;
  bool dragging_ = false;
};
} // namespace app_ui
