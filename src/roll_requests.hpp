#pragma once
#include "app_ui.hpp"

namespace app_ui {
class RollRequests {
public:
  RollRequests(vtt::Session &session, dusk::ui::UIContext &ui, Views &views)
      : session_(session), ui_(ui), views_(views) {}
  bool build(const dusk::ui::JsonDocument &);
  bool action(const dusk::ui::UIEvent &);
  void poll(float seconds = 0);
  void resize();
  void close();
  void reset();
  void rolled();
  void draw(dusk::Renderer &, dusk::Frame &, dusk::Target &, dusk::FontAtlasId);
  std::string_view prompt() const { return prompt_; }
  float opacity() const { return opacity_; }
  bool isOpen() const { return sideWindow(views_, SideWindow::RollRequest).opened; }
  dusk::ui::ComboId rollSelector() const { return selector_; }
  dusk::ui::ButtonId sendButton() const { return send_; }
  dusk::ui::ButtonId sendAllButton() const { return sendAll_; }
  const std::vector<dusk::ui::CheckboxId> &checkboxes() const {
    return checks_;
  }

private:
  void refreshDialog();
  void open();
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::ui::ContainerId dialog_, list_, rows_;
  dusk::ui::ComboId selector_;
  dusk::ui::ButtonId send_, sendAll_;
  dusk::ui::LabelId status_;
  dusk::ui::StyleId checkboxStyle_, labelStyle_, comboStyle_, track_, thumb_;
  dusk::FontId font_ = dusk::INVALID_FONT;
  std::vector<dusk::ui::CheckboxId> checks_;
  std::vector<vtt::Player> players_;
  std::vector<std::string> options_;
  std::vector<std::string> schemaOptions_;
  uint64_t applied_ = 0;
  std::string prompt_;
  float opacity_ = 0;
  bool built_ = false, fading_ = false;
};
} // namespace app_ui
