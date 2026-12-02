#pragma once
#include "campaign_assets.hpp"
#include <span>

namespace vtt {
bool isPdfAsset(std::string_view path);
std::vector<CampaignAsset> libraryPdfs(std::span<const CampaignAsset> assets);
// Imports a complete PDF into assets/library. Existing files are never
// replaced.
std::optional<std::string>
importCampaignPdf(const Campaign &campaign, const std::filesystem::path &source,
                  std::string &error);
} // namespace vtt
