#pragma once
#include "app_ui.hpp"
#include "lighting_renderer.hpp"

namespace app_ui {
class BoardLighting {
public:
  BoardLighting(vtt::Session &session, dusk::ui::UIContext &ui, Views &views,
                vtt::BoardCamera &camera)
      : session_(session), ui_(ui), views_(views), camera_(camera) {}
  bool build(const dusk::ui::JsonDocument &);
  void setScene(uint32_t scene, vtt::Bounds viewport, vtt::Point image);
  void reset();
  void poll(float seconds = 0);
  bool action(const dusk::ui::UIEvent &);
  bool pointer(const SDL_Event &); // Active drawing/drag, before UI dispatch.
  bool boardPointer(const SDL_Event &, bool consumed);
  bool escape();
  void draw(dusk::Renderer &, dusk::Target &);
  std::vector<RenderLight> lights() const;
  vtt::SceneLighting previewLighting() const;
  bool editing() const {
    return mode_ != Mode::None || dragLight_ != 0 || dragWall_ != 0;
  }
  dusk::ui::InputId nameInput() const { return name_; }
  dusk::ui::InputId rangeInput() const { return range_; }
  dusk::ui::InputId wallWidthInput() const { return width_; }
  dusk::ui::InputId wallHeightInput() const { return height_; }
  dusk::ui::InputId wallRotationInput() const { return rotation_; }
  uint32_t selectedLight() const { return selectedLight_; }
  uint32_t selectedWall() const { return selectedWall_; }
  bool panelOpen() const { return panelOpen_; }

private:
  enum class Mode { None, Wall, Light };
  bool visible() const;
  bool allowed() const;
  const vtt::Scene *currentScene() const;
  vtt::Point toScreen(vtt::Point world) const;
  void show(bool);
  std::optional<vtt::Point> point(vtt::Point screen) const;
  bool commit(vtt::SceneLighting);
  void selectLight(uint32_t);
  void selectWall(uint32_t);
  void wallFields();
  void selection();
  void cancelDrawing();
  vtt::SceneWall draftWall() const;
  vtt::SceneWall displayedWall(vtt::SceneWall) const;
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  vtt::BoardCamera &camera_;
  vtt::Point image_{}, start_{}, mouse_{}, dragStart_{};
  vtt::Bounds viewport_{};
  uint32_t selectedScene_ = 0;
  bool panelOpen_ = false;
  Mode mode_ = Mode::None;
  bool drawing_ = false, dragMoved_ = false;
  uint32_t dragLight_ = 0, dragWall_ = 0, selectedLight_ = 0, selectedWall_ = 0,
           scene_ = 0;
  std::filesystem::path campaign_;
  dusk::ui::ContainerId panel_, fields_, wallFields_;
  dusk::ui::LabelId status_, unit_, widthUnit_, heightUnit_, message_;
  dusk::ui::InputId name_, range_, width_, height_, rotation_;
  dusk::ui::ButtonId save_, saveWall_, remove_;
};
} // namespace app_ui
