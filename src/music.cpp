#include "music.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>

namespace vtt {
namespace fs = std::filesystem;
namespace {
std::string utf8(const fs::path &path) {
  const auto s = path.generic_u8string();
  return {s.begin(), s.end()};
}
std::string extension(std::string_view path) {
  const auto dot = path.rfind('.');
  std::string ext(dot == path.npos ? "" : path.substr(dot));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return ext;
}
} // namespace
bool isMusicAsset(std::string_view path) {
  if (!path.starts_with("music/") || !validAssetPath(path))
    return false;
  const auto ext = extension(path);
  return ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac" ||
         ext == ".m4a" || ext == ".aac";
}
std::string musicName(std::string_view path) {
  const auto slash = path.rfind('/');
  path = path.substr(slash == path.npos ? 0 : slash + 1);
  return std::string(path.substr(0, path.rfind('.')));
}
bool validMusicState(const MusicState &s) {
  if (!s.revision || s.playback > MusicPlayback::Paused ||
      !std::isfinite(s.volume) || s.volume < 0 || s.volume > 1 ||
      !std::isfinite(s.position) || !std::isfinite(s.duration) ||
      s.position < 0 || s.duration < 0 || s.duration > MaxMusicDuration ||
      s.position > s.duration)
    return false;
  if (s.track.empty())
    return s.playback == MusicPlayback::Stopped && s.position == 0 &&
           s.duration == 0;
  return isMusicAsset(s.track) && s.duration > 0 &&
         (s.playback != MusicPlayback::Stopped || s.position == 0);
}
std::vector<MusicTrack> campaignMusic(const Campaign &campaign,
                                      std::span<const CampaignAsset> files) {
  std::vector<MusicTrack> result;
  for (const auto &asset : files) {
    if (!isMusicAsset(asset.path))
      continue;
    std::string error;
    const auto safe = checkedAssetPath(campaign.directory / "assets",
                                       asset.path, false, error);
    if (!safe)
      continue;
    if (auto duration = inspectMusic(*safe, error))
      result.push_back({asset.path, musicName(asset.path), *duration});
  }
  std::sort(result.begin(), result.end(),
            [](const auto &a, const auto &b) { return a.path < b.path; });
  return result;
}
std::optional<std::string> importCampaignMusic(const Campaign &campaign,
                                               const fs::path &source,
                                               std::string &error) {
  error.clear();
  if (!isMusicAsset("music/track" + extension(utf8(source))) ||
      !inspectMusic(source, error)) {
    if (error.empty())
      error = "Choose an MP3, WAV, OGG, FLAC, M4A or AAC audio file.";
    return {};
  }
  const auto digest = digestAsset(source, error);
  if (!digest)
    return {};
  auto catalog = scanCampaignAssets(campaign, error);
  if (!catalog)
    return {};
  for (const auto &file : catalog->files)
    if (isMusicAsset(file.path) && file.digest == *digest)
      return file.path;
  std::error_code ec;
  uint64_t total = fs::file_size(source, ec);
  for (const auto &file : catalog->files)
    total += file.size;
  if (ec || total > MaxCampaignAssetBytes ||
      catalog->files.size() >= MaxCampaignAssets) {
    error = "The campaign asset limit would be exceeded.";
    return {};
  }
  const auto ext = extension(utf8(source));
  auto stem = utf8(source.stem());
  if (stem.size() > 160 || !validAssetPath("music/" + stem + ext))
    stem = "Music";
  std::string relative;
  std::optional<fs::path> destination;
  for (unsigned i = 1; i <= MaxCampaignAssets + 1; ++i) {
    relative =
        "music/" + stem + (i == 1 ? "" : " (" + std::to_string(i) + ")") + ext;
    destination =
        checkedAssetPath(campaign.directory / "assets", relative, true, error);
    if (!destination)
      return {};
    if (!fs::exists(*destination, ec) && !ec)
      break;
    destination.reset();
  }
  if (!destination) {
    error = "Could not choose a music filename.";
    return {};
  }
  static std::atomic_uint64_t sequence{0};
  const auto temporary =
      campaign.directory /
      (".music-import-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(++sequence));
  if (!fs::create_directory(temporary, ec)) {
    error = "Could not prepare the music import.";
    return {};
  }
  struct Cleanup {
    fs::path directory;
    ~Cleanup() {
      std::error_code ignored;
      fs::remove_all(directory, ignored);
    }
  } cleanup{temporary};
  const auto staged = temporary / ("track" + ext);
  if (!fs::copy_file(source, staged, fs::copy_options::none, ec) || ec ||
      digestAsset(staged, error) != digest || !inspectMusic(staged, error)) {
    error = "Could not copy the music, or the source changed during import.";
    return {};
  }
  fs::rename(staged, *destination, ec);
  if (ec) {
    error = "Could not save music in the campaign.";
    return {};
  }
  return relative;
}
} // namespace vtt
