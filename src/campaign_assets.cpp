#include "campaign_assets.hpp"
#include "event_parser.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <map>

namespace vtt {
namespace fs = std::filesystem;
namespace {
// Streaming SHA-256 (FIPS 180-4). No platform crypto dependency is required.
class Sha256 {
  std::array<uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372,
                                 0xa54ff53a, 0x510e527f, 0x9b05688c,
                                 0x1f83d9ab, 0x5be0cd19};
  std::array<uint8_t, 64> block_{};
  size_t used_ = 0;
  uint64_t size_ = 0;
  void compress() {
    static constexpr uint32_t k[64]{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
        0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64]{};
    for (size_t i = 0; i < 16; ++i)
      for (size_t j = 0; j < 4; ++j)
        w[i] = (w[i] << 8) | block_[4 * i + j];
    for (size_t i = 16; i < 64; ++i) {
      const auto s0 =
          std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const auto s1 =
          std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    auto [a, b, c, d, e, f, g, h] = state_;
    for (size_t i = 0; i < 64; ++i) {
      const auto s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
      const auto t1 = h + s1 + ((e & f) ^ (~e & g)) + k[i] + w[i];
      const auto s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
      const auto t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
      h = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
    }
    const std::array<uint32_t, 8> result{a, b, c, d, e, f, g, h};
    for (size_t i = 0; i < 8; ++i)
      state_[i] += result[i];
  }

public:
  void update(std::span<const uint8_t> bytes) {
    size_ += bytes.size();
    for (auto byte : bytes) {
      block_[used_++] = byte;
      if (used_ == block_.size()) {
        compress();
        used_ = 0;
      }
    }
  }
  AssetDigest finish() {
    const uint64_t bits = size_ * 8;
    const uint8_t marker = 0x80, zero = 0;
    update({&marker, 1});
    while (used_ != 56)
      update({&zero, 1});
    uint8_t length[8];
    for (size_t i = 0; i < 8; ++i)
      length[i] = uint8_t(bits >> (56 - i * 8));
    update(length);
    AssetDigest digest;
    for (size_t i = 0; i < 32; ++i)
      digest[i] = uint8_t(state_[i / 4] >> (24 - (i % 4) * 8));
    return digest;
  }
};
std::string utf8(const fs::path &path) {
  const auto text = path.generic_u8string();
  return {text.begin(), text.end()};
}
} // namespace

bool validAssetPath(std::string_view path) {
  if (!net::validField(path, MaxAssetPathBytes, net::TextEncoding::Utf8) ||
      path.find_first_of("\\:<>\"|?*") != std::string_view::npos)
    return false;
  size_t begin = 0;
  while (begin < path.size()) {
    const auto end = path.find('/', begin);
    const auto part =
        path.substr(begin, end == path.npos ? path.npos : end - begin);
    if (part.empty() || part == "." || part == ".." || part.back() == '.' ||
        part.back() == ' ')
      return false;
    if (end == path.npos)
      return true;
    begin = end + 1;
  }
  return false;
}

std::optional<fs::path> checkedAssetPath(const fs::path &root,
                                         std::string_view relative,
                                         bool createParents,
                                         std::string &error) {
  if (!validAssetPath(relative)) {
    error = "Invalid campaign asset path.";
    return {};
  }
  std::error_code ec;
  const auto status = fs::symlink_status(root, ec);
  if (ec || !fs::is_directory(status) || fs::is_symlink(status)) {
    error = "Campaign assets must be stored in a directory, not a link.";
    return {};
  }
  auto result = root;
  const auto path = fs::path(std::u8string(relative.begin(), relative.end()));
  for (auto it = path.begin(); it != path.end(); ++it) {
    result /= *it;
    const bool parent = std::next(it) != path.end();
    auto entry = fs::symlink_status(result, ec);
    if (ec == std::errc::no_such_file_or_directory)
      ec.clear();
    if (ec || fs::is_symlink(entry) ||
        (fs::exists(entry) &&
         (parent ? !fs::is_directory(entry) : !fs::is_regular_file(entry)))) {
      error = "An asset path contains a link or an incompatible file.";
      return {};
    }
    if (!fs::exists(entry) && parent && createParents &&
        !fs::create_directory(result, ec)) {
      error = "Could not create an asset directory: " + ec.message();
      return {};
    }
  }
  return result;
}

std::optional<AssetDigest> digestAsset(const fs::path &path,
                                       std::string &error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "Could not read campaign asset.";
    return {};
  }
  Sha256 hash;
  uint64_t size = 0;
  std::array<uint8_t, 16384> bytes;
  while (file) {
    file.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
    const auto count = static_cast<size_t>(file.gcount());
    size += count;
    if (size > MaxAssetBytes) {
      error = "Campaign asset exceeds 64 MiB.";
      return {};
    }
    hash.update(std::span(bytes).first(count));
  }
  if (!file.eof()) {
    error = "Could not read campaign asset.";
    return {};
  }
  return hash.finish();
}

std::shared_ptr<const AssetCatalog> scanCampaignAssets(const Campaign &campaign,
                                                       std::string &error) {
  error.clear();
  auto catalog = std::make_shared<AssetCatalog>();
  catalog->directory = campaign.directory / "assets";
  std::error_code ec;
  if (!fs::exists(fs::symlink_status(catalog->directory, ec))) {
    ec.clear();
    fs::create_directory(catalog->directory, ec);
  }
  const auto rootStatus = fs::symlink_status(catalog->directory, ec);
  if (ec || !fs::is_directory(rootStatus) || fs::is_symlink(rootStatus)) {
    if (error.empty())
      error = "Could not open the campaign assets directory.";
    return {};
  }
  uint64_t total = 0;
  std::map<std::string, fs::file_time_type> modified;
  fs::recursive_directory_iterator it(catalog->directory, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const auto status = it->symlink_status(ec);
    if (ec)
      break;
    if (fs::is_directory(status))
      continue;
    if (!fs::is_regular_file(status) || fs::is_symlink(status)) {
      error = "Campaign assets cannot contain links or special files.";
      return {};
    }
    const auto relative =
        utf8(it->path().lexically_relative(catalog->directory));
    const auto size = it->file_size(ec);
    if (ec)
      break;
    const auto timestamp = it->last_write_time(ec);
    if (ec)
      break;
    if (!validAssetPath(relative) || size > MaxAssetBytes ||
        total + size > MaxCampaignAssetBytes ||
        catalog->files.size() >= MaxCampaignAssets) {
      error = "Campaign assets exceed the path, file count or size limits.";
      return {};
    }
    auto digest = digestAsset(it->path(), error);
    if (!digest)
      return {};
    if (fs::file_size(it->path(), ec) != size || ec ||
        fs::last_write_time(it->path(), ec) != timestamp || ec) {
      error = "A campaign asset changed while scanning. Try again.";
      return {};
    }
    total += size;
    catalog->files.push_back({relative, size, *digest});
    modified.emplace(relative, timestamp);
  }
  if (ec) {
    error = "Could not scan campaign assets: " + ec.message();
    return {};
  }
  std::sort(catalog->files.begin(), catalog->files.end(),
            [](const auto &a, const auto &b) { return a.path < b.path; });
  for (const auto &file : catalog->files) {
    catalog->modified.push_back(modified.at(file.path));
  }
  return catalog;
}

bool campaignAssetsChanged(const AssetCatalog &catalog, std::string &error) {
  std::error_code ec;
  const auto rootStatus = fs::symlink_status(catalog.directory, ec);
  if (ec || !fs::is_directory(rootStatus) || fs::is_symlink(rootStatus)) {
    error = "Campaign assets must be stored in a directory, not a link.";
    return true;
  }
  size_t count = 0;
  fs::recursive_directory_iterator it(catalog.directory, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const auto status = it->symlink_status(ec);
    if (ec)
      break;
    if (fs::is_directory(status))
      continue;
    if (!fs::is_regular_file(status) || fs::is_symlink(status))
      return true;
    const auto path = utf8(it->path().lexically_relative(catalog.directory));
    auto found = std::lower_bound(
        catalog.files.begin(), catalog.files.end(), path,
        [](const auto &file, const auto &name) { return file.path < name; });
    if (found == catalog.files.end() || found->path != path)
      return true;
    const auto size = it->file_size(ec);
    if (ec)
      break;
    const auto modified = it->last_write_time(ec);
    if (ec)
      break;
    const auto index = static_cast<size_t>(found - catalog.files.begin());
    if (size != found->size || modified != catalog.modified[index])
      return true;
    ++count;
  }
  if (ec) {
    error = "Could not inspect campaign assets: " + ec.message();
    return true;
  }
  return count != catalog.files.size();
}
} // namespace vtt
