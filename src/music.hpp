#pragma once
#include "campaign_assets.hpp"
#include <chrono>
#include <memory>
#include <span>

namespace vtt {
inline constexpr double MaxMusicDuration = 24 * 60 * 60;
struct MusicTrack {
  std::string path, name;
  double duration = 0;
};
bool isMusicAsset(std::string_view path);
std::optional<double> inspectMusic(const std::filesystem::path &,
                                   std::string &error);
std::optional<std::string> importCampaignMusic(const Campaign &,
                                               const std::filesystem::path &,
                                               std::string &error);
std::vector<MusicTrack> campaignMusic(const Campaign &,
                                      std::span<const CampaignAsset>);
enum class MusicPlayback : uint8_t { Stopped, Playing, Paused };
struct MusicState {
  uint64_t revision = 1;
  std::string track;
  MusicPlayback playback = MusicPlayback::Stopped;
  double position = 0, duration = 0, volume = 1;
};
bool validMusicState(const MusicState &);
std::string musicName(std::string_view path);
} // namespace vtt

namespace app_audio {
// Decodes on a worker and keeps roughly half a second of PCM queued. Track
// changes and seeks discard old samples; destruction joins the worker.
class MusicAudio {
public:
  MusicAudio();
  ~MusicAudio();
  MusicAudio(const MusicAudio &) = delete;
  MusicAudio &operator=(const MusicAudio &) = delete;
  void apply(const std::filesystem::path &, double position, bool playing,
             float volume);
  void stop();
  bool ready() const;
  std::string error() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
} // namespace app_audio
