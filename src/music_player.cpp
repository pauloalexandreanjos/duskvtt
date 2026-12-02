#include "music_player.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
constexpr float MarqueeSpeed = 45, MarqueeHeight = 30;
constexpr float NoteButtonSize = 24, NoteGap = 6;
std::string clockText(double seconds) {
  const auto total = unsigned(std::max(0., seconds));
  char text[32];
  std::snprintf(text, sizeof(text), "%u:%02u", total / 60, total % 60);
  return text;
}
} // namespace
bool MusicPlayer::build(const JsonDocument &theme, ContainerId parent) {
  if (built_)
    return false;
  const auto resource = [&](const char *name) { return theme.resources.at(name); };
  const auto controlStyle = theme.styles.at("button").at("music-control");
  playIcon_ = resource("play");
  pauseIcon_ = resource("pause");
  mutedIcon_ = resource("mute");
  volumeIcon_ = resource("volume");
  rowStyle_ = theme.styles.at("button").at("none");
  auto selected = *ui_.style(rowStyle_);
  selected.text = Color(1, .82f, .35f, 1);
  selectedRowStyle_ = ui_.createStyle(selected);
  sidebar_ = !parent.valid();
  panel_ = ui_.createContainer(480, 390);
  ui_.setContainerStyle(panel_, theme.styles.at("window").at("default-window"));
  ui_.setHitBackground(panel_, true);
  ui_.setMargins(panel_, {44, 14, 12, 12});
  ui_.setDraggable(panel_, true);
  ui_.setDragRegion(panel_, {0, 0, 0, 38});
  if (!ui_.addInnerContainer(
          parent.valid() ? parent : views_.gameWorkspace, panel_,
          {180, 100, 480, 390, Alignment::Start, Alignment::Start, false}))
    return false;
  const auto label = [&](ContainerId p, std::string text, Placement rect,
                         bool title = false, Layer layer = Layer::Inner) {
    const auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id,
                      theme.styles.at("label").at(title ? "title" : "default"));
    ui_.addLabel(p, id, layer, rect);
    return id;
  };
  const auto header = createWindowHeader(ui_, theme, panel_, "Music Player",
                                         CloseMusic, "Hide Music Player",
                                         sidebar_ ? 1 : 0);
  if (!header)
    return false;
  close_ = header.close;
  const auto button = [&](std::string text, uint32_t action, Placement rect,
                          StyleId style, Layer layer = Layer::Inner) {
    const auto id = ui_.createButton(std::move(text), action);
    ui_.setButtonStyle(id, style);
    ui_.addButton(panel_, id, layer, rect);
    return id;
  };
  track_ = label(panel_, "Import music to begin.", {0, 0, 456, 26});
  previous_ = button("", PreviousMusic, {0, 30, 48, 48}, controlStyle);
  play_ = button("", PlayPauseMusic, {54, 30, 48, 48}, controlStyle);
  stop_ = button("", StopMusic, {108, 30, 48, 48}, controlStyle);
  next_ = button("", NextMusic, {162, 30, 48, 48}, controlStyle);
  ui_.setButtonIcon(previous_, resource("previous"));
  ui_.setButtonIcon(play_, playIcon_);
  ui_.setButtonIcon(stop_, resource("stop"));
  ui_.setButtonIcon(next_, resource("next"));
  import_ = button("Import Music", ImportMusic, {304, 36, 148, 36},
                   theme.styles.at("button").at("default"));
  time_ = label(panel_, "0:00 / 0:00", {0, 84, 300, 22});
  progress_ = ui_.createImage(resource("music-progress-track"));
  if (!ui_.addImage(panel_, progress_, Layer::Inner, {0, 110, 310, 24}))
    return false;
  const auto full = resource("music-progress-fill");
  if (!full.valid())
    return false;
  const auto *fullResource = ui_.resource(full);
  const auto *frame = fullResource->spriteState.currentFrame();
  if (!frame)
    return false;
  fullSource_ = frame->source;
  texture_ = gpu_.renderer().sprites().access(fullResource->sprite).textureId();
  const auto *trackFrame = ui_.resource(resource("music-progress-track"))->spriteState.currentFrame();
  if (!trackFrame)
    return false;
  trackSource_ = trackFrame->source;
  // The decorative track includes a sample fill. Cover its interior with an
  // empty segment from the sheet before drawing the actual playback progress.
  const auto background = resource("music-progress-background");
  const auto *backgroundFrame = ui_.resource(background)->spriteState.currentFrame();
  if (!backgroundFrame)
    return false;
  backgroundSource_ = backgroundFrame->source;
  progressBackground_ = ui_.createImage(background);
  ui_.addImage(panel_, progressBackground_, Layer::Inner, {0, 110, 310, 24});
  fillResource_ = ui_.createResource(texture_, fullSource_);
  fill_ = ui_.createImage(fillResource_);
  ui_.addImage(panel_, fill_, Layer::Inner,
               {0, 110, 0, 24, Alignment::Start, Alignment::Start, false});
  mute_ = button("", MuteMusic, {318, 100, 40, 40}, controlStyle);
  ui_.setButtonIcon(mute_, volumeIcon_);
  quieter_ = button("-", MusicVolumeDown, {364, 106, 32, 30},
                    controlStyle);
  louder_ = button("+", MusicVolumeUp, {404, 106, 32, 30},
                   controlStyle);
  status_ = label(panel_, "Volume 100%", {0, 138, 456, 24});
  playlist_ = ui_.createContainer(456, 164);
  ui_.setScrollable(playlist_, true);
  ui_.setHitBackground(playlist_, true);
  ui_.setScrollbarStyles(playlist_, theme.styles.at("scrollbar").at("track"),
                         theme.styles.at("scrollbar").at("thumb"));
  if (!ui_.addInnerContainer(panel_, playlist_, {0, 166, 456, 164}))
    return false;
  nowViewport_ = ui_.createContainer(360, MarqueeHeight);
  ui_.setHitBackground(nowViewport_, true);
  if (!ui_.addInnerContainer(views_.gameWorkspace, nowViewport_,
                             {46, 16, 360, MarqueeHeight}))
    return false;
  now_ = label(nowViewport_, "", {0, 0, 360, MarqueeHeight});
  ui_.setLabelFontAtlas(now_, views_.rosterFontAtlas);
  nowToggle_ = ui_.createButton("", ToggleNowPlaying);
  ui_.setButtonStyle(nowToggle_, theme.styles.at("button").at("zoom-icon"));
  ui_.setButtonIcon(nowToggle_, theme.resources.at("music-note"));
  if (!ui_.addButton(views_.gameWorkspace, nowToggle_, Layer::Inner,
                     {16, 19, NoteButtonSize, NoteButtonSize}))
    return false;
  for (const auto &[id, hint] :
       std::initializer_list<std::pair<ButtonId, const char *>>{
           {close_, "Hide Music Player"},
           {nowToggle_, "Hide / Show"},
           {previous_, "Previous track"},
           {play_, "Play / pause"},
           {stop_, "Stop"},
           {next_, "Next track"},
           {mute_, "Mute / unmute music for everyone"},
           {quieter_, "Lower campaign music volume"},
           {louder_, "Raise campaign music volume"}})
    ui_.addHint(id, hint);
  if (sidebar_ && !registerSideWindow(ui_, views_, theme, SideWindow::Music, panel_))
    return false;
  built_ = true;
  reset();
  return true;
}
void MusicPlayer::reset() {
  audio_.stop();
  picker_.cancel();
  campaign_.clear();
  appliedMusic_ = 0;
  assetRevision_ = UINT64_MAX;
  opened_ = waiting_ = false;
  importError_.clear();
  nowText_.clear();
  marqueeOffset_ = 0;
  nowTextWidth_ = 0;
  if (!built_)
    return;
  if (sidebar_)
    showSideWindow(ui_, views_, SideWindow::Music, false, true);
  else
    ui_.setVisible(ui_.container(panel_)->placement, false);
  ui_.setVisible(ui_.label(now_)->placement, false);
  ui_.setVisible(ui_.container(nowViewport_)->placement, false);
  ui_.setVisible(ui_.button(nowToggle_)->placement, false);
  for (const auto group : groups_)
    ui_.destroyContainer(group);
  groups_.clear();
  rows_.clear();
  files_.clear();
}
std::string MusicPlayer::fit(std::string text, float width) const {
  auto &renderer = gpu_.renderer();
  if (renderer.measureTextGlyphs(text).w <= width)
    return text;
  while (!text.empty()) {
    auto end = text.size() - 1;
    while (end && (uint8_t(text[end]) & 0xc0) == 0x80)
      --end;
    text.resize(end);
    if (renderer.measureTextGlyphs(text + "...").w <= width)
      return text + "...";
  }
  return "...";
}
void MusicPlayer::resize() {
  if (!built_)
    return;
  if (sidebar_) {
    updateSideWindow(ui_, views_, SideWindow::Music);
  } else {
    const auto *workspace = ui_.container(views_.gameWorkspace);
    auto p = ui_.element(ui_.container(panel_)->placement)->placement;
    p.x = std::clamp(p.x, 0.f, std::max(0.f, workspace->width - p.width));
    p.y = std::clamp(p.y, 0.f, std::max(0.f, workspace->height - p.height));
    ui_.setPlacement(ui_.container(panel_)->placement, p);
  }
  controls();
}
void MusicPlayer::show(bool show) {
  if (sidebar_)
    showSideWindow(ui_, views_, SideWindow::Music, show);
  else
    opened_ = show;
}

float MusicPlayer::playbackProgress() const {
  const auto duration = session_.music().duration;
  return duration > 0 ? float(std::clamp(session_.musicPosition() / duration, 0., 1.)) : 0;
}

void MusicPlayer::layoutPanel() {
  const auto *panel = ui_.container(panel_);
  const float width = panel->width - 24;
  const float height = std::max(48.f, panel->height - 58 - 190);
  const auto placeLabel = [&](LabelId id, Placement p) {
    ui_.setPlacement(ui_.label(id)->placement, p);
  };
  const auto placeButton = [&](ButtonId id, Placement p) {
    ui_.setPlacement(ui_.button(id)->placement, p);
  };
  placeLabel(track_, {0, 0, width, 26});
  placeButton(import_, {0, 84, 148, 36, Alignment::End});
  placeLabel(time_, {0, 84, std::max(1.f, width - 156), 22});
  const float barWidth = std::max(60.f, width - 148);
  ui_.setPlacement(ui_.image(progress_)->placement, {0, 132, barWidth, 24});
  const float progress = playbackProgress();
  // The end ornaments occupy one ninth of the track width on either side.
  // The gold source is a clean segment stretched across the inset interior.
  const float insetX = barWidth / 9;
  const float insetY = 24 * (trackSource_.h - backgroundSource_.h) / (2 * trackSource_.h);
  ui_.setPlacement(ui_.image(progressBackground_)->placement,
                    {insetX, 132 + insetY, barWidth - 2 * insetX, 24 - 2 * insetY});
  ui_.setPlacement(ui_.image(fill_)->placement,
                    {insetX, 132 + insetY, (barWidth - 2 * insetX) * progress,
                     24 - 2 * insetY, Alignment::Start, Alignment::Start, progress > 0});
  placeButton(mute_, {98, 124, 40, 40, Alignment::End});
  placeButton(quieter_, {54, 130, 32, 30, Alignment::End});
  placeButton(louder_, {10, 130, 32, 30, Alignment::End});
  placeLabel(status_, {0, 160, width, 24});
  ui_.setContainerSize(playlist_, width, height);
  ui_.setPlacement(ui_.container(playlist_)->placement, {0, 190, width, height});
  const float rowWidth = width - 18;
  for (const auto group : groups_)
    ui_.setContainerSize(group, rowWidth, ui_.container(group)->height);
  for (size_t i = 0; i < rows_.size(); ++i)
    ui_.setPlacement(ui_.button(rows_[i])->placement,
                      {0, float(i % INNER_BUFFER_SIZE) * 32, rowWidth, 32});
}

void MusicPlayer::refreshList() {
  if (assetRevision_ == session_.assetRevision())
    return;
  assetRevision_ = session_.assetRevision();
  for (const auto group : groups_)
    ui_.destroyContainer(group);
  groups_.clear();
  rows_.clear();
  files_.clear();
  for (const auto &track : session_.musicTracks()) {
    const size_t i = rows_.size();
    if (i % INNER_BUFFER_SIZE == 0) {
      const auto group = ui_.createContainer(438, 32 * INNER_BUFFER_SIZE);
      ui_.addInnerContainer(playlist_, group,
                            {0, float(i) * 32, 438, 32 * INNER_BUFFER_SIZE});
      groups_.push_back(group);
    }
    const auto id = ui_.createButton(fit(track.name, ui_.container(panel_)->width - 60), SelectMusic);
    ui_.setButtonStyle(id, rowStyle_);
    ui_.addHint(id, track.name + " (" + clockText(track.duration) + ")");
    ui_.addButton(groups_.back(), id, Layer::Inner,
                  {0, float(i % INNER_BUFFER_SIZE) * 32, 438, 32});
    rows_.push_back(id);
    files_.push_back(track.path);
  }
  if (!groups_.empty()) {
    const float height = float((rows_.size() - 1) % INNER_BUFFER_SIZE + 1) * 32;
    const auto group = groups_.back();
    ui_.setContainerSize(group, 438, height);
    ui_.setPlacement(
        ui_.container(group)->placement,
        {0,
         float((rows_.size() - 1) / INNER_BUFFER_SIZE * INNER_BUFFER_SIZE) * 32,
         438, height});
  }
}
bool MusicPlayer::importFile(const std::filesystem::path &path) {
  if (session_.mode() != vtt::Mode::DM)
    return false;
  const auto imported = session_.importMusic(path);
  importError_ = imported ? "" : session_.error();
  refreshList();
  controls();
  return bool(imported);
}
void MusicPlayer::controls() {
  const auto &music = session_.music();
  const bool dm = session_.mode() == vtt::Mode::DM && session_.campaign() &&
                  session_.inCampaign();
  if (sidebar_) {
    if (!dm)
      showSideWindow(ui_, views_, SideWindow::Music, false, true);
  } else {
    ui_.setVisible(ui_.container(panel_)->placement,
                   opened_ && dm && ui_.activeView() == views_.game);
  }
  const bool hasTracks = !files_.empty(), current = !music.track.empty();
  for (const auto button : {previous_, play_, stop_, next_})
    ui_.setButtonEnabled(button, dm && hasTracks);
  for (const auto button : {mute_, quieter_, louder_})
    ui_.setButtonEnabled(button, dm);
  ui_.setButtonEnabled(import_, dm && !picker_.pending());
  const auto playIcon = music.playback == vtt::MusicPlayback::Playing ? pauseIcon_ : playIcon_;
  const auto volumeIcon = music.volume == 0 ? mutedIcon_ : volumeIcon_;
  if (ui_.button(play_)->icon != playIcon)
    ui_.setButtonIcon(play_, playIcon);
  if (ui_.button(mute_)->icon != volumeIcon)
    ui_.setButtonIcon(mute_, volumeIcon);
  ui_.setLabelText(track_, current
                               ? fit(vtt::musicName(music.track), ui_.container(panel_)->width - 24)
                               : fit("Import music, then click a track to play.",
                                     ui_.container(panel_)->width - 24));
  ui_.setLabelText(time_, clockText(session_.musicPosition()) + " / " +
                              clockText(music.duration));
  const auto failure = audio_.error();
  ui_.setLabelText(
      status_,
      fit(!importError_.empty() ? importError_
          : !failure.empty()    ? failure
          : waiting_
              ? "Syncing music..."
              : "Volume " +
                    std::to_string(int(std::lround(music.volume * 100))) + "%",
          ui_.container(panel_)->width - 24));
  const float progress = playbackProgress();
  auto source = fullSource_;
  source.w *= progress;
  if (progress > 0)
    ui_.setResource(fillResource_, texture_, source);
  for (size_t i = 0; i < rows_.size(); ++i) {
    const auto style = files_[i] == music.track ? selectedRowStyle_ : rowStyle_;
    if (ui_.button(rows_[i])->style != style)
      ui_.setButtonStyle(rows_[i], style);
  }
  const bool audible = current &&
                       music.playback != vtt::MusicPlayback::Stopped &&
                       session_.inCampaign();
  const std::string text = audible ?
      (music.playback == vtt::MusicPlayback::Paused ? "Paused: "
                                                    : "Now playing: ") +
      vtt::musicName(music.track) : "";
  if (text != nowText_) {
    nowText_ = text;
    marqueeOffset_ = 0;
    nowTextWidth_ = gpu_.renderer()
        .measureTextGlyphsFromAtlas(views_.rosterFontAtlas, text).w;
    ui_.setLabelText(now_, text);
  }
  float left = 16;
  // Leave room for Commands when its reopen button occupies the upper left.
  if (const auto *button = ui_.button(views_.reopenCommands)) {
    const auto *element = ui_.element(button->placement);
    if (element && element->placement.visible &&
        element->placement.alignX == Alignment::Start)
      left = std::max(left, element->placement.x + element->placement.width + 8);
  }
  ui_.setPlacement(ui_.button(nowToggle_)->placement,
                   {left, 19, NoteButtonSize, NoteButtonSize, Alignment::Start,
                    Alignment::Start, audible});
  left += NoteButtonSize + NoteGap;
  const float width = std::clamp(
      ui_.container(views_.gameWorkspace)->width / 2 - 232 - left, 1.f, 360.f);
  ui_.setContainerSize(nowViewport_, width, MarqueeHeight);
  ui_.setPlacement(ui_.container(nowViewport_)->placement,
                   {left, 16, width, MarqueeHeight, Alignment::Start,
                    Alignment::Start, audible && showNowPlaying_});
  ui_.setVisible(ui_.label(now_)->placement, audible && showNowPlaying_);
  layoutPanel();
  update(0);
}
void MusicPlayer::setShowNowPlaying(bool show) {
  if (showNowPlaying_ == show)
    return;
  showNowPlaying_ = show;
  if (show)
    marqueeOffset_ = 0;
  if (built_)
    controls();
}
void MusicPlayer::update(float seconds) {
  if (built_ && sidebar_) {
    updateSideWindow(ui_, views_, SideWindow::Music, seconds);
    layoutPanel();
  }
  if (!built_ || !showNowPlaying_ || nowText_.empty() || !std::isfinite(seconds))
    return;
  const float width = ui_.container(nowViewport_)->width;
  // Start again at the right edge only after the final glyph leaves the left.
  marqueeOffset_ = std::fmod(marqueeOffset_ + double(std::max(0.f, seconds)) * MarqueeSpeed,
                             double(width) + nowTextWidth_);
  auto placement = ui_.element(ui_.label(now_)->placement)->placement;
  placement.x = width - float(marqueeOffset_);
  placement.y = 0;
  placement.width = std::max(1.f, nowTextWidth_);
  placement.height = MarqueeHeight;
  ui_.setPlacement(ui_.label(now_)->placement, placement);
}
void MusicPlayer::poll() {
  if (!built_)
    return;
  if (!session_.inCampaign() || !session_.campaign()) {
    if (!campaign_.empty() || isOpen())
      reset();
    return;
  }
  if (campaign_ != session_.campaign()->directory) {
    reset();
    campaign_ = session_.campaign()->directory;
    if (session_.mode() == vtt::Mode::DM)
      session_.refreshAssets(false);
  }
  if (auto result = picker_.poll()) {
    if (!result->error.empty())
      importError_ = result->error;
    else if (!result->path.empty())
      importFile(std::filesystem::path(
          std::u8string(result->path.begin(), result->path.end())));
  }
  refreshList();
  const auto &music = session_.music();
  if (appliedMusic_ != music.revision) {
    if (music.playback == vtt::MusicPlayback::Stopped) {
      audio_.stop();
      appliedMusic_ = music.revision;
      waiting_ = false;
    } else if (session_.syncingAssets()) {
      if (!waiting_)
        audio_.stop();
      waiting_ = true;
    } else {
      std::string error;
      const auto path = vtt::checkedAssetPath(campaign_ / "assets", music.track,
                                              false, error);
      if (path)
        audio_.apply(*path, session_.musicPosition(),
                     music.playback == vtt::MusicPlayback::Playing,
                     float(music.volume));
      else
        importError_ = error;
      appliedMusic_ = music.revision;
      waiting_ = false;
    }
  }
  controls();
}
bool MusicPlayer::action(const UIEvent &event) {
  if (!built_ || event.type != UIEventType::Click ||
      ui_.activeView() != views_.game || views_.exitModalOpen || views_.pdfPageModalOpen)
    return false;
  if (event.actionId == ToggleNowPlaying && session_.inCampaign()) {
    setShowNowPlaying(!showNowPlaying_);
    return true;
  }
  if (session_.mode() != vtt::Mode::DM || !session_.campaign())
    return false;
  if (campaign_ != session_.campaign()->directory)
    poll();
  switch (event.actionId) {
  case ToggleMusic:
    show(!isOpen());
    if (isOpen())
      session_.refreshAssets(false);
    break;
  case CloseMusic:
    show(false);
    break;
  case ImportMusic:
    picker_.open(gpu_.getDevice().getWindow(gpu_.windowId()).pointer(),
                 SDL_ShowOpenFileDialog, CampaignFileDialog::Filter::Music);
    break;
  case PlayPauseMusic:
    if (session_.music().playback == vtt::MusicPlayback::Playing)
      session_.pauseMusic();
    else
      session_.playMusic();
    break;
  case StopMusic:
    session_.stopMusic();
    break;
  case PreviousMusic:
    session_.nextMusic(-1);
    break;
  case NextMusic:
    session_.nextMusic();
    break;
  case SelectMusic:
    for (size_t i = 0; i < rows_.size(); ++i)
      if (event.source == componentRef(ComponentType::Button, rows_[i])) {
        session_.playMusic(files_[i]);
        break;
      }
    break;
  case MuteMusic:
    if (session_.music().volume > 0) {
      unmutedVolume_ = float(session_.music().volume);
      session_.setMusicVolume(0);
    } else
      session_.setMusicVolume(unmutedVolume_);
    break;
  case MusicVolumeDown:
    session_.setMusicVolume(std::max(0., session_.music().volume - .1));
    break;
  case MusicVolumeUp:
    session_.setMusicVolume(std::min(1., session_.music().volume + .1));
    break;
  default:
    return false;
  }
  importError_.clear();
  poll();
  ui_.update();
  return true;
}
bool MusicPlayer::pointer(const SDL_Event &event) {
  if (!built_ || session_.mode() != vtt::Mode::DM ||
      ui_.activeView() != views_.game || views_.exitModalOpen ||
      views_.pdfPageModalOpen || ui_.contextMenuOpen() ||
      event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.button.button != SDL_BUTTON_LEFT)
    return false;
  const auto hit = ui_.hitTest(event.button.x, event.button.y);
  if (event.button.clicks == 2 &&
      hit == ui_.container(nowViewport_)->placement) {
    if (!isOpen())
      return action({UIEventType::Click, {}, ToggleMusic});
    return true;
  }
  if (!isOpen())
    return false;
  if (hit != ui_.container(panel_)->placement)
    return false;
  const auto rect = ui_.element(ui_.image(progress_)->placement)->rect;
  if (event.button.x < rect.x || event.button.x >= rect.x + rect.w ||
      event.button.y < rect.y || event.button.y >= rect.y + rect.h)
    return false;
  session_.seekMusic((event.button.x - rect.x) / rect.w *
                     session_.music().duration);
  poll();
  return true;
}
} // namespace app_ui
