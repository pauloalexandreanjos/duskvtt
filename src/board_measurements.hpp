#pragma once
#include "app_ui.hpp"
#include <chrono>

namespace app_ui {
class BoardMeasurements {
public:
  BoardMeasurements(vtt::Session &session, dusk::ui::UIContext &ui,
                    Views &views, vtt::BoardCamera &camera)
      : session_(session), ui_(ui), views_(views), camera_(camera) {}
  void setBoardSize(vtt::Point size) { image_ = size; }
  void reset();
  void poll();
  bool pointer(const SDL_Event &); // Before UI/token dispatch; clicks dismiss.
  std::optional<vtt::MeasureLine> localMeasure() const {
    return active_ ? std::optional{active_->line} : std::nullopt;
  }
  bool action(const dusk::ui::UIEvent &);
  std::vector<dusk::ui::ContextMenuItem> menuItems(const SDL_Event &,
                                                   bool consumed);
  bool boardPointer(const SDL_Event &, bool consumed,
                    std::span<const dusk::ui::ContextMenuItem> items = {});
  void draw(dusk::Renderer &, dusk::Frame &, dusk::Target &);

private:
  bool visible() const;
  bool allowed() const;
  void cancelMeasure();
  void updateMeasure();
  void drawMeasureLine(dusk::Renderer &, dusk::Frame &, dusk::Target &,
                       const vtt::MeasureLine &);
  std::optional<vtt::Point> boardPoint(vtt::Point mouse) const;
  uint32_t circleAt(vtt::Point world) const;
  struct Pending {
    std::filesystem::path campaign;
    uint32_t scene = 0, circle = 0;
    vtt::Point center;
  };
  std::optional<Pending> pending_;
  struct Active {
    std::filesystem::path campaign;
    vtt::MeasureLine line;
    bool shared = false;
    vtt::MeasureLine sent;
    std::chrono::steady_clock::time_point lastSent;
  };
  std::optional<Active> active_;
  vtt::Point mouse_{};
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  vtt::BoardCamera &camera_;
  vtt::Point image_{};
  uint32_t wheelCircle_ = 0, wheelScene_ = 0;
  double wheelRemainder_ = 0;
};
} // namespace app_ui
