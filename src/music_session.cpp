#include "vtt_session.hpp"
#include <algorithm>
#include <cmath>

namespace vtt {
double Session::musicPosition() const {
  const auto elapsed =
      music_.playback == MusicPlayback::Playing
          ? std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                          musicStarted_)
                .count()
          : 0;
  return std::clamp(music_.position + elapsed, 0., music_.duration);
}
MusicState Session::musicSnapshot() const {
  auto snapshot = music_;
  snapshot.position = musicPosition();
  return snapshot;
}
void Session::publishMusic() {
  ++music_.revision;
  musicStarted_ = std::chrono::steady_clock::now();
  broadcast(music_);
  error_.clear();
  ++revision_;
}
std::optional<std::string>
Session::importMusic(const std::filesystem::path &source) {
  if (mode_ != Mode::DM || !campaign_) {
    fail("Only the GM can import music into a campaign.");
    return {};
  }
  auto imported = importCampaignMusic(*campaign_, source, error_);
  if (!imported) {
    ++revision_;
    return {};
  }
  if (!refreshAssets())
    return {};
  error_.clear();
  ++revision_;
  return imported;
}
bool Session::playMusic(std::string_view path) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  const bool resume = path.empty() && !music_.track.empty();
  if (path.empty())
    path = resume                 ? std::string_view(music_.track)
           : musicTracks_.empty() ? std::string_view{}
                                  : musicTracks_.front().path;
  const auto track =
      std::find_if(musicTracks_.begin(), musicTracks_.end(),
                   [&](const auto &t) { return t.path == path; });
  if (track == musicTracks_.end())
    return fail("Import and select music first.");
  const auto position = resume ? musicPosition() : 0;
  music_.track = track->path;
  music_.duration = track->duration;
  music_.position = position >= music_.duration ? 0 : position;
  music_.playback = MusicPlayback::Playing;
  publishMusic();
  return true;
}
bool Session::pauseMusic() {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  if (music_.track.empty())
    return false;
  music_.position = musicPosition();
  music_.playback = MusicPlayback::Paused;
  publishMusic();
  return true;
}
bool Session::stopMusic() {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  music_.position = 0;
  music_.playback = MusicPlayback::Stopped;
  publishMusic();
  return true;
}
bool Session::seekMusic(double seconds) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  if (music_.track.empty() || !std::isfinite(seconds) || seconds < 0 ||
      seconds > music_.duration)
    return fail("Choose a position within the current music track.");
  music_.position = seconds;
  if (music_.playback == MusicPlayback::Stopped)
    music_.playback = MusicPlayback::Paused;
  publishMusic();
  return true;
}
bool Session::setMusicVolume(double volume) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  if (!std::isfinite(volume) || volume < 0 || volume > 1)
    return fail("Music volume must be between zero and one.");
  music_.position = musicPosition();
  music_.volume = volume;
  publishMusic();
  return true;
}
bool Session::nextMusic(int direction) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can control campaign music.");
  if (musicTracks_.empty() || (direction != -1 && direction != 1))
    return false;
  auto found = std::find_if(
      musicTracks_.begin(), musicTracks_.end(),
      [&](const auto &track) { return track.path == music_.track; });
  if (found == musicTracks_.end())
    return playMusic(musicTracks_.front().path);
  if (direction > 0 && std::next(found) == musicTracks_.end())
    return stopMusic();
  if (direction < 0 && found != musicTracks_.begin())
    --found;
  else if (direction > 0)
    ++found;
  return playMusic(found->path);
}
void Session::updateMusic() {
  if (music_.playback == MusicPlayback::Playing &&
      musicPosition() >= music_.duration)
    nextMusic();
}
} // namespace vtt
