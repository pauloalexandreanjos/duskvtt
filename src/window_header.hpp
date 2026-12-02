#pragma once

#include <algorithm>
#include <duskui/ui_json.hpp>
#include <string>

namespace app_ui {
// Shared logical-pixel positions for every framed window's header.
// Change these defaults, rebuild, and restart to move all window headers.
struct WindowHeaderLayout {
  float titleX = 28;
  float titleY = 10;
  float titleHeight = 30;
  float titleRight = 14;
  float closeRight = 5; // Distance inward from the window's right edge.
  float closeY = 5;
  float closeSize = 32;
  float buttonGap = 4;
  float titleButtonGap = 8;
};
inline constexpr WindowHeaderLayout DefaultWindowHeader{};

inline dusk::ui::Placement windowHeaderButtonPlacement(size_t index = 0) {
  const auto &layout = DefaultWindowHeader;
  return {layout.closeRight + index * (layout.closeSize + layout.buttonGap),
          layout.closeY,
          layout.closeSize,
          layout.closeSize,
          dusk::ui::Alignment::End,
          dusk::ui::Alignment::Start};
}

inline dusk::ui::Placement windowTitlePlacement(float width,
                                                size_t buttons = 0) {
  const auto &layout = DefaultWindowHeader;
  const float right = buttons ? layout.closeRight + buttons * layout.closeSize +
                                    (buttons - 1) * layout.buttonGap +
                                    layout.titleButtonGap
                              : layout.titleRight;
  return {layout.titleX, layout.titleY,
          std::max(1.f, width - layout.titleX - right), layout.titleHeight};
}

struct WindowHeader {
  dusk::ui::ContainerId window;
  dusk::ui::LabelId title;
  dusk::ui::ButtonId close;
  size_t extraButtons = 0;
  bool valid = false;
  explicit operator bool() const { return valid; }
};

// Can also be called after resizing a window to refit its title's width.
inline bool positionWindowHeader(dusk::ui::UIContext &ui,
                                 const WindowHeader &header) {
  const auto *window = ui.container(header.window);
  const auto *title = ui.label(header.title);
  if (!window || !title)
    return false;
  const auto titleElement = title->placement;
  const auto *element = ui.element(titleElement);
  if (!element)
    return false;
  auto placement = windowTitlePlacement(
      window->width, header.extraButtons + (header.close.valid() ? 1 : 0));
  const auto previous = element->placement;
  placement.visible = previous.visible;
  placement.enabled = previous.enabled;
  bool ok = ui.setPlacement(titleElement, placement);
  if (header.close.valid()) {
    const auto *close = ui.button(header.close);
    const auto *closeElement = close ? ui.element(close->placement) : nullptr;
    if (!closeElement)
      return false;
    placement = windowHeaderButtonPlacement();
    const auto state = closeElement->placement;
    placement.visible = state.visible;
    placement.enabled = state.enabled;
    ok &= ui.setPlacement(close->placement, placement);
  }
  return ok;
}

// A zero closeAction creates a title-only header. The caller owns the returned
// handles through UIContext, just like other labels and buttons.
inline WindowHeader
createWindowHeader(dusk::ui::UIContext &ui, const dusk::ui::JsonDocument &theme,
                   dusk::ui::ContainerId window, std::string title,
                   uint32_t closeAction = 0, std::string closeHint = "Close",
                   size_t extraButtons = 0) {
  using namespace dusk::ui;
  WindowHeader header{window, {}, {}, extraButtons};
  if (!ui.container(window))
    return header;
  header.title = ui.createLabel(std::move(title));
  bool ok =
      ui.setLabelStyle(header.title, theme.styles.at("label").at("title"));
  ok &= bool(ui.addLabel(window, header.title, Layer::Outer, {}));
  if (closeAction) {
    header.close = ui.createButton("", closeAction);
    ok &= ui.setButtonStyle(header.close, theme.styles.at("button").at("none"));
    ok &= ui.setButtonIcon(header.close, theme.resources.at("close"));
    ui.addHint(header.close, std::move(closeHint));
    ok &= bool(ui.addButton(window, header.close, Layer::Outer, {}));
  }
  header.valid = ok && positionWindowHeader(ui, header);
  return header;
}
} // namespace app_ui
