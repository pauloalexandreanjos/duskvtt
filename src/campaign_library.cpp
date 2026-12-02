#include "campaign_library.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <fstream>

namespace vtt {
namespace fs = std::filesystem;
namespace {
std::string utf8(const fs::path &path) {
  const auto s = path.generic_u8string();
  return {s.begin(), s.end()};
}
} // namespace
bool isPdfAsset(std::string_view path) {
  if (path.size() < 4)
    return false;
  auto ext = std::string(path.substr(path.size() - 4));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return ext == ".pdf" && validAssetPath(path);
}
std::vector<CampaignAsset> libraryPdfs(std::span<const CampaignAsset> assets) {
  std::vector<CampaignAsset> result;
  for (const auto &asset : assets)
    if (isPdfAsset(asset.path))
      result.push_back(asset);
  return result;
}
std::optional<std::string> importCampaignPdf(const Campaign &campaign,
                                             const fs::path &source,
                                             std::string &error) {
  error.clear();
  std::error_code ec;
  const auto status = fs::symlink_status(source, ec);
  if (ec || !fs::is_regular_file(status) || fs::is_symlink(status)) {
    error = "Choose an existing PDF file, not a link.";
    return {};
  }
  const auto bytes = fs::file_size(source, ec);
  if (ec || !bytes || bytes > MaxAssetBytes) {
    error = "PDF files must be nonempty and at most 64 MiB.";
    return {};
  }
  std::ifstream input(source, std::ios::binary);
  std::string header(std::min<uint64_t>(bytes, 1024), '\0');
  input.read(header.data(), header.size());
  if (header.find("%PDF-") == std::string::npos) {
    error = "Choose a valid PDF file.";
    return {};
  }
  const auto digest = digestAsset(source, error);
  if (!digest)
    return {};
  const auto catalog = scanCampaignAssets(campaign, error);
  if (!catalog)
    return {};
  for (const auto &asset : catalog->files)
    if (isPdfAsset(asset.path) && asset.digest == *digest)
      return asset.path;
  uint64_t total = bytes;
  for (const auto &asset : catalog->files)
    total += asset.size;
  if (catalog->files.size() >= MaxCampaignAssets ||
      total > MaxCampaignAssetBytes) {
    error = "The campaign asset limit would be exceeded.";
    return {};
  }
  std::string stem = utf8(source.stem());
  if (stem.size() > 160 || !validAssetPath("library/" + stem + ".pdf"))
    stem = "Document";
  std::string relative;
  std::optional<fs::path> destination;
  for (unsigned i = 1; i <= MaxCampaignAssets + 1; ++i) {
    relative = "library/" + stem +
               (i == 1 ? "" : " (" + std::to_string(i) + ")") + ".pdf";
    destination =
        checkedAssetPath(campaign.directory / "assets", relative, true, error);
    if (!destination)
      return {};
    if (!fs::exists(*destination, ec) && !ec)
      break;
    destination.reset();
  }
  if (!destination) {
    error = "Could not choose a PDF filename.";
    return {};
  }
  static std::atomic_uint64_t sequence{0};
  const auto temporary =
      campaign.directory /
      (".pdf-import-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(++sequence));
  if (!fs::create_directory(temporary, ec)) {
    error = "Could not prepare the PDF import.";
    return {};
  }
  struct Cleanup {
    fs::path directory;
    ~Cleanup() {
      std::error_code ignored;
      fs::remove_all(directory, ignored);
    }
  } cleanup{temporary};
  const auto staged = temporary / "document.pdf";
  if (!fs::copy_file(source, staged, fs::copy_options::none, ec) || ec ||
      digestAsset(staged, error) != digest) {
    error = "Could not copy the PDF, or the source changed during import.";
    return {};
  }
  fs::rename(staged, *destination, ec);
  if (ec) {
    error = "Could not save the PDF in the campaign.";
    return {};
  }
  return relative;
}
} // namespace vtt
