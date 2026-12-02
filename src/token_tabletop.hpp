#pragma once
#include "app_ui.hpp"
#include "sound_effect.hpp"

namespace app_ui {
class TokenTabletop {
public:
  TokenTabletop(vtt::Session &session, dusk::ui::UIContext &ui, Views &views,
                vtt::BoardCamera &camera, dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), camera_(camera), gpu_(gpu) {}
  bool build(const dusk::ui::JsonDocument &,
             const std::array<dusk::SpriteId, vtt::TokenSpriteSheets.size()> &,
             dusk::SpriteId dust);
  bool loadMoveSound(const char *path) {
    return moveSoundReady_ = moveSound_.load(path);
  }
  void resize();
  void update(float seconds);
  void reset();
  void setBoardSize(vtt::Point size) { image_ = size; }
  bool action(const dusk::ui::UIEvent &);
  bool
  pointer(const SDL_Event &); // Palette and active drag; before UI dispatch.
  bool boardPointer(const SDL_Event &, bool consumed,
                    std::span<const dusk::ui::ContextMenuItem> extraItems =
                        {}); // After PDF/UI dispatch.
  bool escape();
  void cancelDrag();
  void draw(dusk::Renderer &, dusk::Target &);
  void drawEntityLabels(dusk::Renderer &, dusk::Frame &, dusk::Target &);
  void drawDrag(dusk::Renderer &, dusk::Target &); // Above the UI.
  void drawDistances(dusk::Renderer &, dusk::Frame &, dusk::Target &);
  std::optional<double> previewDistance();
  dusk::ui::ContainerId panel() const { return panel_; }
  dusk::ui::ButtonId toggleButton() const { return toggle_; }
  const auto &paletteButtons() const { return buttons_; }
  bool open() const { return sideWindow(views_, SideWindow::Entities).opened; }
  float progress() const { return sideWindow(views_, SideWindow::Entities).progress; }
  bool dragging() const { return bool(drag_); }
  size_t dropEffectCount() const { return dust_.size(); }
  // Scene-image coordinates, including any tile-to-tile animation.
  vtt::Point displayedPosition(const vtt::Token &) const;
  vtt::Point emissionPosition(const vtt::Token &) const;
  std::vector<vtt::LightSource> lightSources() const;
  vtt::TokenVisibility labelVisibility(
      const vtt::Token &, std::span<const vtt::LightSource>) const;
  float displayedScale(const vtt::Token &) const;
  float displayedOpacity(const vtt::Token &) const;

private:
  struct Drag {
    uint8_t portrait;
    uint32_t token, scene;
    vtt::Point start, mouse, offset;
    bool moved = false;
    uint32_t entity = 0; // Dragging an entity from the management list.
  };
  struct Dust {
    uint32_t token;
    vtt::Point center;
    dusk::SpriteState state;
    double elapsedMs = 0;
  };
  struct Movement {
    uint32_t token;
    vtt::Point from, to;
    float elapsed = 0;
  };
  void updateEffects(float seconds);
  void observeTokens();
  void moveTo(const vtt::Token &, vtt::Point from);
  void playDust(const vtt::Token &);
  float dropProgress(const vtt::Token &) const;
  bool gmView() const;
  bool interactive() const;
  bool canDrag() const;
  std::optional<vtt::Point> dropPoint();
  uint32_t hitToken(vtt::Point mouse) const;
  void layout();
  void show(bool);
  void refreshEntities();
  bool buildEntityDialog(const dusk::ui::JsonDocument &);
  void openEntity(uint32_t id = 0);
  void selectEntityPortrait(uint8_t);
  void closeEntity();
  bool entityAction(const dusk::ui::UIEvent &);
  void entityLayout();
  void beginDrag(uint8_t portrait, uint32_t token, vtt::Point mouse,
                 vtt::Point offset = {});
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  vtt::BoardCamera &camera_;
  dusk::GraphicsContext &gpu_;
  app_audio::SoundEffect moveSound_;
  bool moveSoundReady_ = false;
  std::array<dusk::SpriteId, vtt::TokenSpriteSheets.size()> sprites_{};
  dusk::SpriteId dustSprite_ = dusk::INVALID_SPRITE_ID;
  uint64_t dustDurationMs_ = 0;
  std::vector<Dust> dust_;
  std::vector<Movement> movements_;
  std::vector<vtt::Token> previousTokens_;
  std::filesystem::path observedCampaign_;
  uint32_t observedScene_ = 0;
  uint64_t observedRevision_ = UINT64_MAX;
  dusk::ui::ContainerId panel_;
  struct EntityRow {
    uint32_t id;
    dusk::ui::ContainerId box;
    dusk::ui::ButtonId token, name;
    dusk::ui::LabelId health;
    std::array<dusk::ui::ButtonId, 4> quick;
  };
  std::vector<EntityRow> entities_;
  std::vector<dusk::ui::ContainerId> entityGroups_;
  dusk::ui::ContainerId list_, entityModal_, entityDialog_;
  dusk::ui::InputId entityName_, entityMax_, entityHealth_, entityLight_;
  dusk::ui::LabelId entityLightLabel_;
  dusk::ui::ComboId entityKind_;
  dusk::ui::CheckboxId showTokenNames_, showTokenHealth_;
  dusk::ui::ContainerId entityPortraitList_;
  dusk::ui::LabelId entityPortraitName_;
  std::array<dusk::ui::ButtonId, vtt::TokenPortraits.size()>
      entityPortraitButtons_{};
  dusk::ui::StyleId selectedPortraitStyle_;
  uint8_t entityPortrait_ = 0;
  dusk::ui::LabelId entityError_;
  dusk::ui::ButtonId deleteEntity_;
  dusk::ui::StyleId none_, buttonStyle_, labelStyle_, rowStyle_;
  std::vector<vtt::Token> listedEntities_;
  std::filesystem::path listedCampaign_, editCampaign_;
  uint32_t editingEntity_ = 0;
  dusk::ui::ButtonId toggle_, close_;
  std::vector<dusk::ui::ButtonId> buttons_;
  std::array<dusk::SpriteState, vtt::TokenPortraits.size()> portraits_{};
  std::optional<Drag> drag_;
  std::optional<uint32_t> contextToken_;
  uint32_t contextScene_ = 0;
  std::vector<vtt::Player> contextPlayers_;
  vtt::Point image_{};
};
} // namespace app_ui
