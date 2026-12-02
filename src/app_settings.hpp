#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace app_config {
struct Settings {
  std::string playerName;
  std::string playerAddress = "127.0.0.1:20912";
  std::string dmName = "DM";
  uint16_t dmPort = 20912;
  bool showNowPlaying = true;
};

// Missing files/keys use defaults. Errors never prevent application startup.
Settings loadSettings(const std::filesystem::path &directory,
                      std::string &error);
// Each save reads the latest file and updates only its own role's keys.
bool savePlayerSettings(const std::filesystem::path &directory,
                        std::string_view name, std::string_view address,
                        std::string &error);
bool saveDmPort(const std::filesystem::path &directory, uint16_t port,
                std::string &error);
bool saveDmSettings(const std::filesystem::path &directory, std::string_view name,
                    uint16_t port, std::string &error);
bool saveNowPlayingVisibility(const std::filesystem::path &directory, bool show,
                              std::string &error);
} // namespace app_config
