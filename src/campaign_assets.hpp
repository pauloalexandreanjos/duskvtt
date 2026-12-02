#pragma once

#include "campaign.hpp"
#include <array>
#include <memory>
#include <vector>

namespace vtt {
inline constexpr uint32_t MaxCampaignAssets = 1024;
inline constexpr uint64_t MaxAssetBytes = 64 * 1024 * 1024;
inline constexpr uint64_t MaxCampaignAssetBytes = 256 * 1024 * 1024;
inline constexpr size_t MaxAssetPathBytes = 512;
using AssetDigest = std::array<uint8_t, 32>;
struct CampaignAsset {
  std::string path;
  uint64_t size = 0;
  AssetDigest digest{};
  bool operator==(const CampaignAsset &) const = default;
};
struct AssetCatalog {
  std::filesystem::path directory;
  std::vector<CampaignAsset> files;
  std::vector<std::filesystem::file_time_type> modified;
};

bool validAssetPath(std::string_view path);
// Checks every component for links and non-directory parents. Never resolves a
// network path outside root. Root must already exist and must not be a link.
std::optional<std::filesystem::path>
checkedAssetPath(const std::filesystem::path &root, std::string_view relative,
                 bool createParents, std::string &error);
std::optional<AssetDigest> digestAsset(const std::filesystem::path &file,
                                       std::string &error);
std::shared_ptr<const AssetCatalog> scanCampaignAssets(const Campaign &campaign,
                                                       std::string &error);
// Cheap metadata check; unchanged inventories do not hash every file per tick.
bool campaignAssetsChanged(const AssetCatalog &catalog, std::string &error);
} // namespace vtt
