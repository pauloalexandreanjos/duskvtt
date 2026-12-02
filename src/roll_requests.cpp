#include "roll_requests.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
constexpr float FadeSeconds = .8f;
}

bool RollRequests::build(const JsonDocument &theme) {
  if (built_)
    return false;
  checkboxStyle_ = theme.styles.at("checkbox").at("default");
  labelStyle_ = theme.styles.at("label").at("default");
  comboStyle_ = theme.styles.at("combo").at("default");
  font_ = ui_.style(comboStyle_)->font;
  if (font_ == INVALID_FONT)
    font_ = theme.defaultFont;
  track_ = theme.styles.at("scrollbar").at("track");
  thumb_ = theme.styles.at("scrollbar").at("thumb");
  dialog_ = ui_.createContainer(480, 520);
  bool ok = bool(ui_.addInnerContainer(
      views_.gameWorkspace, dialog_,
      {0, 0, 480, 520, Alignment::Start, Alignment::Start, false}));
  ui_.setContainerStyle(dialog_,
                        theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(dialog_, true);
  const auto label = [&](std::string text, Placement p, StyleId style) {
    const auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id, style);
    ok &= bool(ui_.addLabel(dialog_, id, Layer::Outer, p));
    return id;
  };
  const auto button = [&](std::string text, uint32_t action, Placement p) {
    const auto id = ui_.createButton(std::move(text), action);
    ui_.setButtonStyle(id, theme.styles.at("button").at("default"));
    ok &= bool(ui_.addButton(dialog_, id, Layer::Outer, p));
    return id;
  };
  ok &= bool(createWindowHeader(ui_, theme, dialog_, "Request Roll",
                                CloseRollRequest, "Close", 1));
  label("Roll for", {24, 48, 432, 24}, labelStyle_);
  list_ = ui_.createContainer(432, 264);
  ui_.setHitBackground(list_, true);
  ui_.setScrollable(list_, true);
  ui_.setScrollbarStyles(list_, track_, thumb_);
  ok &= bool(ui_.addInnerContainer(dialog_, list_, {24, 152, 432, 264}));
  label("Select players", {24, 120, 432, 26}, labelStyle_);
  status_ = label("", {24, 424, 432, 36}, theme.styles.at("label").at("error"));
  send_ = button("Send", SendRollRequest, {24, 466, 204, 36});
  sendAll_ = button("Send All", SendAllRollRequest, {252, 466, 204, 36});
  ok &= registerSideWindow(ui_, views_, theme, SideWindow::RollRequest, dialog_);
  built_ = ok;
  resize();
  return ok;
}

void RollRequests::resize() {
  if (!built_)
    return;
  updateSideWindow(ui_, views_, SideWindow::RollRequest);
  const auto *panel = ui_.container(dialog_);
  const float width = panel->width - 48;
  const float height = std::max(24.f, panel->height - 258);
  ui_.setContainerSize(list_, width, height);
  ui_.setPlacement(ui_.container(list_)->placement, {24, 152, width, height});
  if (const auto *selector = ui_.combo(selector_))
    ui_.setPlacement(selector->placement, {24, 78, width, 34});
  ui_.setPlacement(ui_.label(status_)->placement,
                    {24, 62, width, 36, Alignment::Start, Alignment::End});
  const float buttonWidth = (width - 12) / 2;
  ui_.setPlacement(ui_.button(send_)->placement,
                    {24, 18, buttonWidth, 36, Alignment::Start, Alignment::End});
  ui_.setPlacement(ui_.button(sendAll_)->placement,
                    {24, 18, buttonWidth, 36, Alignment::End, Alignment::End});
  if (rows_.valid()) {
    ui_.setContainerSize(rows_, width - 20, ui_.container(rows_)->height);
    const auto *rows = ui_.container(rows_);
    for (size_t i = 0; i < rows->innerCount; ++i) {
      const auto element = rows->innerElements[i];
      if (ui_.element(element)->component.type == ComponentType::Label) {
        auto p = ui_.element(element)->placement;
        p.width = std::max(1.f, width - 78);
        ui_.setPlacement(element, p);
      }
    }
  }
}
void RollRequests::close() {
  if (!built_)
    return;
  showSideWindow(ui_, views_, SideWindow::RollRequest, false);
}
void RollRequests::reset() {
  if (built_)
    showSideWindow(ui_, views_, SideWindow::RollRequest, false, true);
  applied_ = 0;
  prompt_.clear();
  opacity_ = 0;
  fading_ = false;
}
void RollRequests::open() {
  ui_.closeContextMenu();
  views_.diceRightPressed = {};
  // Each new dialog starts with an explicit, empty recipient selection.
  for (const auto check : checks_)
    ui_.setCheckboxChecked(check, false);
  ui_.setLabelText(status_, "");
  showSideWindow(ui_, views_, SideWindow::RollRequest, true);
  refreshDialog();
  resize();
  ui_.update();
}

void RollRequests::refreshDialog() {
  const auto options = vtt::rollRequestOptions(session_.characters());
  if (options != schemaOptions_) {
    std::string selected;
    if (const auto *old = ui_.combo(selector_)) {
      if (old->selected < options_.size())
        selected = options_[old->selected];
      ui_.remove(old->placement);
    }
    schemaOptions_ = options;
    options_ = options;
    // Combos start at index zero. Keep the current choice across schema edits.
    if (const auto it = std::find(options_.begin(), options_.end(), selected);
        it != options_.end())
      std::rotate(options_.begin(), it, it + 1);
    selector_ = ui_.createCombo(options_, ChooseRequestedRoll, 5);
    ui_.setComboStyle(selector_, comboStyle_);
    ui_.setComboFont(selector_, font_);
    ui_.setComboScrollbarStyles(selector_, track_, thumb_);
    ui_.addCombo(dialog_, selector_, Layer::Outer, {24, 78, 432, 34});
  }
  std::vector<vtt::Player> players;
  for (const auto &player : session_.players())
    if (player.id)
      players.push_back(player);
  if (players != players_) {
    ui_.setLabelText(status_, "");
    std::map<uint64_t, bool> selected;
    for (size_t i = 0; i < players_.size(); ++i)
      selected[players_[i].id] = ui_.checkbox(checks_[i])->checked;
    if (rows_.valid())
      ui_.destroyContainer(rows_);
    players_ = std::move(players);
    checks_.clear();
    rows_ = ui_.createContainer(412, float(players_.size()) * 52);
    ui_.addInnerContainer(list_, rows_,
                          {0, 0, 412, float(players_.size()) * 52});
    for (size_t i = 0; i < players_.size(); ++i) {
      const auto check =
          ui_.createCheckbox(selected[players_[i].id], SelectRollRecipient);
      ui_.setCheckboxStyle(check, checkboxStyle_);
      ui_.addCheckbox(rows_, check, Layer::Inner,
                      {0, float(i) * 52 + 2, 48, 48});
      checks_.push_back(check);
      const auto name = ui_.createLabel(std::string(players_[i].name.view()));
      ui_.setLabelStyle(name, labelStyle_);
      ui_.addLabel(rows_, name, Layer::Inner,
                   {58, float(i) * 52 + 12, 346, 28});
    }
  }
  const bool hosting = session_.connection() == vtt::Connection::Hosting;
  const bool selected =
      std::any_of(checks_.begin(), checks_.end(), [&](const auto check) {
        return ui_.checkbox(check)->checked;
      });
  ui_.setButtonEnabled(send_, hosting && selected);
  ui_.setButtonEnabled(sendAll_, hosting && !players_.empty());
  if (players_.empty())
    ui_.setLabelText(status_, "No players online.");
}

bool RollRequests::action(const UIEvent &event) {
  if (!built_ || ui_.activeView() != views_.game || views_.exitModalOpen ||
      views_.pdfPageModalOpen || session_.mode() != vtt::Mode::DM)
    return false;
  if (event.type == UIEventType::ValueChanged && isOpen() &&
      (event.actionId == ChooseRequestedRoll || event.actionId == SelectRollRecipient)) {
    refreshDialog();
    return true;
  }
  if (event.type != UIEventType::Click)
    return false;
  switch (event.actionId) {
  case OpenRollRequest:
    if (isOpen()) close();
    else open();
    return true;
  case CloseRollRequest:
    close();
    return true;
  case CancelRollRequests:
    session_.cancelRollRequests();
    return true;
  case SendRollRequest:
  case SendAllRollRequest: {
    if (!isOpen())
      return true;
    refreshDialog();
    std::vector<uint64_t> recipients;
    for (size_t i = 0; i < players_.size(); ++i)
      if (event.actionId == SendAllRollRequest ||
          ui_.checkbox(checks_[i])->checked)
        recipients.push_back(players_[i].id);
    const auto index = ui_.combo(selector_)->selected;
    if (index < options_.size() &&
        session_.requestRoll(options_[index], recipients))
      close();
    else
      ui_.setLabelText(status_, session_.error());
    return true;
  }
  default:
    return false;
  }
}

void RollRequests::poll(float seconds) {
  if (!built_)
    return;
  if (!session_.inCampaign()) {
    reset();
    return;
  }
  if (isOpen()) {
    if (ui_.activeView() != views_.game || session_.mode() != vtt::Mode::DM)
      close();
    else
      refreshDialog();
  }
  updateSideWindow(ui_, views_, SideWindow::RollRequest, seconds);
  resize();
  const auto &request = session_.rollRequest();
  if (request.revision != applied_) {
    applied_ = request.revision;
    prompt_ = request.label;
    fading_ = false;
    opacity_ = prompt_.empty() ? 0 : 1;
    if (!prompt_.empty())
      selectRequestedDice(ui_, views_);
  } else if (fading_ && std::isfinite(seconds)) {
    opacity_ = std::max(0.f, opacity_ - std::max(0.f, seconds) / FadeSeconds);
    if (opacity_ == 0) {
      prompt_.clear();
      fading_ = false;
    }
  }
}
void RollRequests::rolled() {
  if (!prompt_.empty())
    fading_ = true;
}

void RollRequests::draw(Renderer &renderer, Frame &frame, Target &target,
                        FontAtlasId atlas) {
  if (opacity_ <= 0 || prompt_.empty() || ui_.activeView() != views_.game ||
      views_.exitModalOpen || views_.pdfPageModalOpen)
    return;
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = float(target.width()) / workspace->width,
              sy = float(target.height()) / workspace->height;
  const float maxWidth = std::max(1.f, workspace->width - 64);
  // Use the dice-result atlas and wrap long attribute names at word boundaries.
  std::vector<std::string> lines{"Roll for"};
  std::string line;
  for (size_t i = 0; i < prompt_.size();) {
    const size_t start = i++;
    while (i < prompt_.size() && (uint8_t(prompt_[i]) & 0xc0) == 0x80)
      ++i;
    const auto glyph = prompt_.substr(start, i - start);
    if (!line.empty() &&
        renderer.measureTextGlyphsFromAtlas(atlas, line + glyph).w > maxWidth) {
      const auto space = line.find_last_of(' ');
      if (space != std::string::npos && space > 0) {
        lines.push_back(line.substr(0, space));
        line.erase(0, space + 1);
      } else {
        lines.push_back(line);
        line.clear();
      }
    }
    if (line.empty() && glyph == " ")
      continue;
    line += glyph;
  }
  if (!line.empty())
    lines.push_back(line);
  const float lineHeight =
      renderer.measureTextGlyphsFromAtlas(atlas, "Ag").h + 8;
  // Extremely long names may need several lines. Scale both axes together if
  // necessary to keep the complete prompt inside a small window.
  const float scale = std::min(1.f, std::max(1.f, workspace->height - 64) /
                                        (float(lines.size()) * lineHeight));
  float y = (workspace->height - float(lines.size()) * lineHeight * scale) / 2;
  for (const auto &text : lines) {
    const auto size = renderer.measureTextGlyphsFromAtlas(atlas, text);
    const float x = (workspace->width - size.w * scale) / 2;
    const Rect rect{x * sx, y * sy, size.w * sx * scale, size.h * sy * scale};
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, text, rect,
                                     Color(1, 1, 1, opacity_));
    y += lineHeight * scale;
  }
}
} // namespace app_ui
