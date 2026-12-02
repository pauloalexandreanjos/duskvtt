#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace vtt {
inline constexpr size_t MaxCampaignNameBytes = 128;
struct Campaign {
  std::string name;
  std::filesystem::path directory;
};
struct CampaignCreation {
  std::optional<Campaign> campaign;
  std::string error;
  explicit operator bool() const { return campaign.has_value(); }
};

// An empty root uses the process's current working directory. Creation never
// reuses an existing path. All future campaign files belong under directory.
CampaignCreation createCampaignFiles(std::string_view name, uint16_t port,
                                     const std::filesystem::path &root = {});
struct CampaignLoad {
  std::optional<Campaign> campaign;
  uint16_t port = 0;
  std::string error;
  explicit operator bool() const { return campaign.has_value(); }
};
// Reads version-1 DM metadata without changing any campaign files. Relative
// asset paths belong to the selected file's directory, regardless of its name.
CampaignLoad loadCampaignFiles(const std::filesystem::path &manifest);
// Reuses only a cache previously created for this campaign and server.
CampaignCreation
createClientCampaignFiles(std::string_view name, std::string_view server,
                          const std::filesystem::path &root = {});
bool validCampaignName(std::string_view name);
} // namespace vtt
