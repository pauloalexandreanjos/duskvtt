#pragma once
#include "app_ui.hpp"
#include "campaign_file_dialog.hpp"

namespace app_ui {
class MusicPlayer {
public:
  MusicPlayer(vtt::Session &session, dusk::ui::UIContext &ui, Views &views,
              dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), gpu_(gpu) {}
  bool build(const dusk::ui::JsonDocument &, dusk::ui::ContainerId parent = {});
  void reset();
  void resize();
  void poll();
  void update(float seconds);
  void setShowNowPlaying(bool show);
  bool showNowPlaying() const { return showNowPlaying_; }
  bool action(const dusk::ui::UIEvent &);
  bool pointer(const SDL_Event &);
  bool importFile(const std::filesystem::path &);
  dusk::ui::ContainerId panel() const { return panel_; }
  dusk::ui::ContainerId playlist() const { return playlist_; }
  dusk::ui::ButtonId playButton() const { return play_; }
  dusk::ui::LabelId nowPlaying() const { return now_; }
  dusk::ui::ContainerId nowPlayingViewport() const { return nowViewport_; }
  dusk::ui::ButtonId nowPlayingToggle() const { return nowToggle_; }
  bool audioReady() const { return audio_.ready(); }
  const auto &trackButtons() const { return rows_; }

private:
  void refreshList();
  void controls();
  void layoutPanel();
  float playbackProgress() const;
  void show(bool);
  bool isOpen() const {
    return sidebar_ ? sideWindow(views_, SideWindow::Music).opened : opened_;
  }
  std::string fit(std::string text, float width) const;
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::GraphicsContext &gpu_;
  app_audio::MusicAudio audio_;
  CampaignFileDialog picker_;
  dusk::ui::ContainerId panel_, playlist_, nowViewport_;
  dusk::ui::LabelId track_, time_, status_, now_;
  dusk::ui::ImageId progress_, progressBackground_, fill_;
  dusk::ui::ResourceId fillResource_;
  dusk::Rect fullSource_{}, trackSource_{}, backgroundSource_{};
  dusk::TextureId texture_ = dusk::INVALID_TEXTURE_ID;
  dusk::ui::ButtonId close_, previous_, play_, stop_, next_, import_, mute_,
      quieter_, louder_, nowToggle_;
  dusk::ui::ResourceId playIcon_, pauseIcon_, mutedIcon_, volumeIcon_;
  dusk::ui::StyleId rowStyle_, selectedRowStyle_;
  std::vector<dusk::ui::ContainerId> groups_;
  std::vector<dusk::ui::ButtonId> rows_;
  std::vector<std::string> files_;
  std::filesystem::path campaign_;
  uint64_t assetRevision_ = UINT64_MAX, appliedMusic_ = 0;
  float unmutedVolume_ = 1;
  bool built_ = false, opened_ = false, waiting_ = false, sidebar_ = false;
  bool showNowPlaying_ = true;
  std::string importError_;
  std::string nowText_;
  double marqueeOffset_ = 0;
  float nowTextWidth_ = 0;
};
} // namespace app_ui
