#include "board_measurements.hpp"
#include <numbers>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
bool BoardMeasurements::visible() const {
  const auto *scene = session_.activeScene();
  return ui_.activeView() == views_.game && session_.inCampaign() &&
         session_.campaign() && scene && scene->allowsTokens() &&
         image_.x > 0 && image_.y > 0 &&
         scene->tileSize <= std::min(image_.x, image_.y);
}
bool BoardMeasurements::allowed() const {
  return visible() && !views_.exitModalOpen && !views_.pdfPageModalOpen &&
         !views_.entityModalOpen && !views_.itemModalOpen &&
         !ui_.contextMenuOpen();
}
void BoardMeasurements::cancelMeasure() {
  if (active_ && active_->shared && session_.mode() == vtt::Mode::DM &&
      session_.campaign() &&
      active_->campaign == session_.campaign()->directory &&
      session_.measurements().line &&
      session_.measurements().line->scene == active_->line.scene)
    session_.clearSharedMeasureLine();
  active_.reset();
}
void BoardMeasurements::updateMeasure() {
  if (!active_ || !visible())
    return;
  const auto world = camera_.toWorld(mouse_);
  if (!std::isfinite(world.x) || !std::isfinite(world.y))
    return;
  active_->line.endX = std::clamp(world.x, 0.f, image_.x);
  active_->line.endY = std::clamp(world.y, 0.f, image_.y);
  if (!(SDL_GetModState() & SDL_KMOD_CTRL)) {
    const auto size = session_.activeScene()->tileSize;
    const auto center = [&](float coordinate, float extent) {
      const double inside =
          std::clamp(coordinate, 0.f, std::nextafter(extent, 0.f));
      return (std::floor(inside / size) + .5) * size;
    };
    active_->line.endX = center(world.x, image_.x);
    active_->line.endY = center(world.y, image_.y);
  }
}
bool BoardMeasurements::pointer(const SDL_Event &event) {
  if (event.type == SDL_EVENT_MOUSE_MOTION)
    mouse_ = {event.motion.x, event.motion.y};
  else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    mouse_ = {event.button.x, event.button.y};
  if (!active_)
    return false;
  if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
       (event.button.button == SDL_BUTTON_LEFT ||
        event.button.button == SDL_BUTTON_RIGHT)) ||
      (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
    cancelMeasure();
    return true;
  }
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
    cancelMeasure();
  else if (event.type == SDL_EVENT_MOUSE_MOTION ||
           ((event.type == SDL_EVENT_KEY_DOWN ||
             event.type == SDL_EVENT_KEY_UP) &&
            (event.key.key == SDLK_LCTRL || event.key.key == SDLK_RCTRL)))
    updateMeasure();
  return false;
}
std::optional<vtt::Point>
BoardMeasurements::boardPoint(vtt::Point mouse) const {
  if (!visible())
    return {};
  const auto *workspace = ui_.container(views_.gameWorkspace);
  if (mouse.x < 0 || mouse.y < 0 || mouse.x >= workspace->width ||
      mouse.y >= workspace->height)
    return {};
  const auto world = camera_.toWorld(mouse);
  if (!std::isfinite(world.x) || !std::isfinite(world.y) || world.x < 0 ||
      world.y < 0 || world.x >= image_.x || world.y >= image_.y)
    return {};
  return world;
}
uint32_t BoardMeasurements::circleAt(vtt::Point world) const {
  const auto &circles = session_.measurements().circles;
  for (auto it = circles.rbegin(); it != circles.rend(); ++it)
    if (vtt::circleContains(*it, *session_.activeScene(), world))
      return it->id;
  return 0;
}
void BoardMeasurements::reset() {
  cancelMeasure();
  if (pending_ && ui_.contextMenuOpen())
    ui_.closeContextMenu();
  pending_.reset();
  wheelCircle_ = wheelScene_ = 0;
  wheelRemainder_ = 0;
  image_ = {};
}
void BoardMeasurements::poll() {
  if (active_) {
    if (!allowed() || active_->line.scene != session_.activeSceneId() ||
        active_->campaign != session_.campaign()->directory ||
        (active_->shared &&
         (session_.mode() != vtt::Mode::DM || !session_.measurements().line))) {
      cancelMeasure();
    } else {
      updateMeasure();
      const auto now = std::chrono::steady_clock::now();
      if (active_->shared && active_->line != active_->sent &&
          now - active_->lastSent >= std::chrono::milliseconds(33)) {
        if (session_.setSharedMeasureLine(active_->line)) {
          active_->sent = active_->line;
          active_->lastSent = now;
        } else
          cancelMeasure();
      }
    }
  }
  if (pending_ && (!visible() || pending_->scene != session_.activeSceneId() ||
                   !session_.campaign() ||
                   pending_->campaign != session_.campaign()->directory)) {
    if (ui_.contextMenuOpen())
      ui_.closeContextMenu();
    pending_.reset();
  }
  if (!ui_.contextMenuOpen())
    pending_.reset();
  if (!visible() || wheelScene_ != session_.activeSceneId()) {
    wheelCircle_ = 0;
    wheelRemainder_ = 0;
    wheelScene_ = session_.activeSceneId();
  }
}
std::vector<ContextMenuItem>
BoardMeasurements::menuItems(const SDL_Event &event, bool consumed) {
  if (consumed || !allowed() || event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.button.button != SDL_BUTTON_RIGHT ||
      ui_.hitTest(event.button.x, event.button.y).valid())
    return {};
  const auto world = boardPoint({event.button.x, event.button.y});
  if (!world)
    return {};
  const auto center =
      vtt::tokenDropPoint(*world, image_, session_.activeScene()->tileSize);
  const auto id = circleAt(*world);
  std::vector<ContextMenuItem> items;
  const bool gm = session_.mode() == vtt::Mode::DM;
  if (gm && center)
    items.push_back(
        {"Create circle",
         CreateMeasureCircle,
         session_.measurements().circles.size() < vtt::MaxMeasureCircles,
         {},
         uint64_t(0)});
  if (gm && id)
    items.push_back(
        {"Remove measure mark", RemoveMeasureCircle, true, {}, uint64_t(id)});
  if (center) {
    items.push_back({"Measure", MeasureDistance, true, {}, uint64_t(0)});
    if (gm)
      items.push_back(
          {"Measure shared", MeasureDistanceShared, true, {}, uint64_t(0)});
  }
  if (!items.empty()) {
    mouse_ = {event.button.x, event.button.y};
    pending_ = Pending{session_.campaign()->directory, session_.activeSceneId(),
                       id, center.value_or(*world)};
  }
  return items;
}
bool BoardMeasurements::boardPointer(const SDL_Event &event, bool consumed,
                                     std::span<const ContextMenuItem> items) {
  if (consumed || !allowed())
    return false;
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      event.button.button == SDL_BUTTON_RIGHT && !items.empty())
    return ui_.openContextMenu(
        event.button.x, event.button.y,
        std::vector<ContextMenuItem>(items.begin(), items.end()), {}, 0,
        {.width = 210});
  if (session_.mode() != vtt::Mode::DM)
    return false;
  if (event.type != SDL_EVENT_MOUSE_WHEEL ||
      ui_.hitTest(event.wheel.mouse_x, event.wheel.mouse_y).valid())
    return false;
  const auto world = boardPoint({event.wheel.mouse_x, event.wheel.mouse_y});
  const auto id = world ? circleAt(*world) : 0;
  if (!id) {
    wheelCircle_ = 0;
    wheelRemainder_ = 0;
    return false;
  }
  if (wheelCircle_ != id || wheelScene_ != session_.activeSceneId()) {
    wheelCircle_ = id;
    wheelScene_ = session_.activeSceneId();
    wheelRemainder_ = 0;
  }
  const double delta =
      event.wheel.y *
      (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1. : 1.);
  if (std::isfinite(delta)) {
    wheelRemainder_ += std::clamp(delta, -double(vtt::MaxMeasureTiles),
                                  double(vtt::MaxMeasureTiles));
    const int steps = int(wheelRemainder_);
    wheelRemainder_ -= steps;
    if (steps)
      session_.resizeMeasureCircle(id, steps);
  }
  return true; // Never zoom the board when adjusting a circle.
}
bool BoardMeasurements::action(const UIEvent &event) {
  if (event.type != UIEventType::ContextMenuSelected ||
      (event.actionId != CreateMeasureCircle &&
       event.actionId != RemoveMeasureCircle &&
       event.actionId != MeasureDistance &&
       event.actionId != MeasureDistanceShared))
    return false;
  if (pending_ && visible() && !views_.exitModalOpen &&
      !views_.pdfPageModalOpen && !views_.entityModalOpen &&
      !views_.itemModalOpen && pending_->scene == session_.activeSceneId() &&
      pending_->campaign == session_.campaign()->directory) {
    const bool gm = session_.mode() == vtt::Mode::DM;
    if ((event.actionId == MeasureDistance ||
         (event.actionId == MeasureDistanceShared && gm)) &&
        event.contextId == 0) {
      cancelMeasure();
      const auto center = pending_->center;
      const vtt::MeasureLine line{pending_->scene, center.x, center.y, center.x,
                                  center.y};
      active_ = Active{pending_->campaign,
                       line,
                       event.actionId == MeasureDistanceShared,
                       {},
                       {}};
      updateMeasure();
      if (active_->shared) {
        if (session_.setSharedMeasureLine(active_->line)) {
          active_->sent = active_->line;
          active_->lastSent = std::chrono::steady_clock::now();
        } else
          active_.reset();
      }
    } else if (gm && event.actionId == CreateMeasureCircle &&
               event.contextId == 0)
      session_.createMeasureCircle(pending_->center);
    else if (gm && event.actionId == RemoveMeasureCircle &&
             event.contextId == pending_->circle)
      session_.removeMeasureCircle(pending_->circle);
  }
  pending_.reset();
  return true;
}
void BoardMeasurements::drawMeasureLine(Renderer &renderer, Frame &frame,
                                        Target &target,
                                        const vtt::MeasureLine &line) {
  const auto &scene = *session_.activeScene();
  const auto distance = vtt::measureLineDistance(line, scene);
  if (!distance)
    return;
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const auto from = camera_.toScreen({float(line.x), float(line.y)}),
             to = camera_.toScreen({float(line.endX), float(line.endY)});
  const float dx = to.x - from.x, dy = to.y - from.y;
  const float length = std::hypot(dx, dy);
  const Color green(.2f, 1, .3f, 1);
  if (length > .001f) {
    const float nx = -dy / length * 1.25f, ny = dx / length * 1.25f;
    renderer.drawQuad(target,
                      {{{(from.x + nx) * sx, (from.y + ny) * sy},
                        {(to.x + nx) * sx, (to.y + ny) * sy},
                        {(from.x - nx) * sx, (from.y - ny) * sy},
                        {(to.x - nx) * sx, (to.y - ny) * sy}}},
                      green);
  }
  renderer.drawRect(
      target, {(from.x - 2) * sx, (from.y - 2) * sy, 4 * sx, 4 * sy}, green);
  const auto text = vtt::formatMovementDistance(*distance, scene.distanceUnit);
  const auto atlas = views_.rosterFontAtlas != INVALID_FONT_ATLAS
                         ? views_.rosterFontAtlas
                         : views_.chatFontAtlas;
  const auto size = atlas == INVALID_FONT_ATLAS
                        ? renderer.measureTextGlyphs(text)
                        : renderer.measureTextGlyphsFromAtlas(atlas, text);
  float x = to.x + 12;
  if (x + size.w > workspace->width - 8)
    x = to.x - size.w - 12;
  x = std::clamp(x, 8.f, std::max(8.f, workspace->width - size.w - 8));
  const float y = std::clamp(to.y - size.h - 8, 8.f,
                             std::max(8.f, workspace->height - size.h - 8));
  const auto draw = [&](float dx, float dy, Color color) {
    const Rect rect{(x + dx) * sx, (y + dy) * sy, size.w * sx, size.h * sy};
    if (atlas == INVALID_FONT_ATLAS)
      renderer.drawTextGlyphs(frame, target, text, rect, color);
    else
      renderer.drawTextGlyphsFromAtlas(frame, target, atlas, text, rect, color);
  };
  for (const auto offset : {Pos{-1, 0}, Pos{1, 0}, Pos{0, -1}, Pos{0, 1}})
    draw(offset.x, offset.y, Color(0, 0, 0, .9f));
  draw(0, 0, green);
}
void BoardMeasurements::draw(Renderer &renderer, Frame &frame, Target &target) {
  if (!visible())
    return;
  const auto &scene = *session_.activeScene();
  const auto *workspace = ui_.container(views_.gameWorkspace);
  const float sx = target.width() / workspace->width,
              sy = target.height() / workspace->height;
  const auto board = camera_.bounds();
  const float left = std::max(0.f, board.x), top = std::max(0.f, board.y);
  const float right = std::min(workspace->width, board.x + board.width),
              bottom = std::min(workspace->height, board.y + board.height);
  if (right <= left || bottom <= top)
    return;
  target.scissor(
      {left * sx, top * sy, (right - left) * sx, (bottom - top) * sy});
  for (const auto &circle : session_.measurements().circles) {
    if (circle.scene != scene.id)
      continue;
    const auto center = camera_.toScreen({float(circle.x), float(circle.y)});
    const float radius =
        float(scene.tileSize * circle.tiles / 2) * camera_.scale();
    const int segments = int(
        std::clamp(std::ceil(2 * std::numbers::pi * radius / 8), 32., 256.));
    const auto point = [&](double angle, float r) {
      return Pos{(center.x + float(std::cos(angle)) * r) * sx,
                 (center.y + float(std::sin(angle)) * r) * sy};
    };
    for (int i = 0; i < segments; ++i) {
      const double a = i * 2 * std::numbers::pi / segments,
                   b = (i + 1) * 2 * std::numbers::pi / segments;
      const auto first = point(a, radius), second = point(b, radius);
      renderer.drawQuad(
          target, {{{center.x * sx, center.y * sy}, first, second, second}},
          Color(.2f, 1, .3f, .09f));
      renderer.drawQuad(target,
                        {{point(a, radius + 1), point(b, radius + 1),
                          point(a, std::max(0.f, radius - 1)),
                          point(b, std::max(0.f, radius - 1))}},
                        Color(.2f, 1, .3f, .95f));
    }
  }
  target.disableScissor();
  if (session_.measurements().line && (!active_ || !active_->shared))
    drawMeasureLine(renderer, frame, target, *session_.measurements().line);
  if (active_)
    drawMeasureLine(renderer, frame, target, active_->line);
  if (views_.rosterFontAtlas == INVALID_FONT_ATLAS)
    return;
  for (const auto &circle : session_.measurements().circles) {
    if (circle.scene != scene.id)
      continue;
    const auto text = vtt::formatMovementDistance(
        scene.distancePerTile * circle.tiles, scene.distanceUnit);
    const auto size =
        renderer.measureTextGlyphsFromAtlas(views_.rosterFontAtlas, text);
    const auto center = camera_.toScreen({float(circle.x), float(circle.y)});
    const Rect rect{(center.x - size.w / 2) * sx, (center.y - size.h / 2) * sy,
                    size.w * sx, size.h * sy};
    for (const auto offset : {Pos{-1, 0}, Pos{1, 0}, Pos{0, -1}, Pos{0, 1}})
      renderer.drawTextGlyphsFromAtlas(
          frame, target, views_.rosterFontAtlas, text,
          {rect.x + offset.x * sx, rect.y + offset.y * sy, rect.w, rect.h},
          Color(0, 0, 0, .9f));
    renderer.drawTextGlyphsFromAtlas(frame, target, views_.rosterFontAtlas,
                                     text, rect, Color(.2f, 1, .3f, 1));
  }
}
} // namespace app_ui
