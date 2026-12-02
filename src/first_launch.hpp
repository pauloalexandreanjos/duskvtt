#pragma once

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string>

namespace app_config {
struct LaunchResult {
  bool showWelcome = true;
  std::string error;
};

// Presence of vtt.ini marks a previous launch. Exclusive creation preserves
// existing settings and allows only one concurrent first launch to claim it.
inline LaunchResult recordLaunch(const std::filesystem::path &directory) {
  if (directory.empty())
    return {true, "Could not locate the application folder for vtt.ini."};
  const auto marker = directory / "vtt.ini";
#ifdef _WIN32
  auto *file = _wfopen(marker.c_str(), L"wx");
#else
  auto *file = std::fopen(marker.c_str(), "wx");
#endif
  if (!file) {
    if (errno == EEXIST)
      return {false, {}};
    return {true, "Could not create vtt.ini in the application folder."};
  }
  const bool written = std::fputs("[application]\nopened=true\n", file) >= 0;
  const bool closed = std::fclose(file) == 0;
  if (!written || !closed) {
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
    return {true, "Could not save vtt.ini in the application folder."};
  }
  return {};
}
} // namespace app_config
