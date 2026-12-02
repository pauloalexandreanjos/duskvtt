#pragma once
#include "app_ui.hpp"
namespace app_ui {
class ItemTabletop {
public:
  ItemTabletop(vtt::Session &s, dusk::ui::UIContext &u, Views &v,
               vtt::BoardCamera &c, dusk::GraphicsContext &g)
      : session_(s), ui_(u), views_(v), camera_(c), gpu_(g) {}
  bool build(const dusk::ui::JsonDocument &, dusk::SpriteId);
  dusk::ui::ContainerId panel() const { return panel_; }
  dusk::ui::ButtonId toggleButton() const { return toggle_; }
  void update(float seconds = 0);
  void reset();
  void resize();
  void setBoardSize(vtt::Point size) { image_ = size; }
  bool action(const dusk::ui::UIEvent &);
  bool pointer(const SDL_Event &);
  bool boardPointer(const SDL_Event &, bool consumed,
                    std::span<const dusk::ui::ContextMenuItem> extras = {});
  bool escape();
  void cancelDrag();
  void draw(dusk::Renderer &, dusk::Target &);
  void drawDrag(dusk::Renderer &, dusk::Target &);

private:
  const vtt::Item *find(uint32_t) const;
  bool interactive() const;
  void refresh();
  void edit(uint32_t id = 0);
  void closeEditor();
  void menu(uint32_t, vtt::Point,
            std::span<const dusk::ui::ContextMenuItem> extras = {});
  std::optional<vtt::Point> destination(vtt::Point);
  void selectSprite(uint8_t);
  struct Cell {
    uint32_t id;
    dusk::ui::ButtonId button;
  };
  struct Drag {
    uint32_t id, scene;
    bool inventory;
    vtt::Point start, mouse;
    bool moved = false;
  };
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  vtt::BoardCamera &camera_;
  dusk::GraphicsContext &gpu_;
  dusk::SpriteId sheet_ = dusk::INVALID_SPRITE_ID;
  std::array<dusk::SpriteState, vtt::ItemSprites.size()> sprites_{};
  std::array<dusk::ui::ResourceId, vtt::ItemSprites.size()> resources_{};
  std::array<dusk::ui::ButtonId, vtt::ItemSprites.size()> choices_{};
  dusk::ui::StyleId none_, simple_, label_, selected_;
  dusk::ui::ContainerId panel_, list_, modal_, dialog_, spriteList_;
  dusk::ui::ButtonId toggle_, add_;
  dusk::ui::InputId name_, light_;
  dusk::ui::LabelId error_, lightLabel_, spriteLabel_, empty_;
  dusk::ui::CheckboxId pickable_, draggable_;
  std::vector<dusk::ui::ContainerId> groups_;
  std::vector<Cell> cells_;
  std::vector<vtt::Item> listed_;
  std::optional<Drag> drag_;
  uint32_t editing_ = 0, context_ = 0, contextScene_ = 0;
  std::vector<vtt::Player> contextPlayers_;
  uint8_t sprite_ = 0;
  bool listedDm_ = false;
  vtt::Point image_{};
};
} // namespace app_ui
