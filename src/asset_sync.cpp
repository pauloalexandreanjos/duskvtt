#include "asset_sync.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <set>

namespace net {
bool EventCodec<vtt::AssetSync>::serialize(Packet &p, const vtt::AssetSync &e) {
  using enum vtt::AssetSyncKind;
  if (!e.generation || !p.writeU8(static_cast<uint8_t>(e.kind)) ||
      !p.writeU64(e.generation))
    return false;
  switch (e.kind) {
  case Begin:
    return e.index <= vtt::MaxCampaignAssets && p.writeU32(e.index);
  case Entry:
    return e.index < vtt::MaxCampaignAssets &&
           vtt::validAssetPath(e.asset.path) &&
           e.asset.size <= vtt::MaxAssetBytes && p.writeU32(e.index) &&
           writeField(p, e.asset.path, vtt::MaxAssetPathBytes,
                      TextEncoding::Utf8) &&
           p.writeU64(e.asset.size) && p.writeBytes(e.asset.digest);
  case Need:
  case FileBegin:
  case FileEnd:
    return e.index < vtt::MaxCampaignAssets && p.writeU32(e.index);
  case Chunk:
    return e.index < vtt::MaxCampaignAssets && e.offset <= vtt::MaxAssetBytes &&
           !e.bytes.empty() && e.bytes.size() <= vtt::AssetChunkBytes &&
           p.writeU32(e.index) && p.writeU64(e.offset) &&
           p.writeU16(static_cast<uint16_t>(e.bytes.size())) &&
           p.writeBytes(e.bytes);
  case ManifestEnd:
  case RequestsEnd:
  case Complete:
  case Ack:
    return true;
  }
  return false;
}
std::optional<vtt::AssetSync>
EventCodec<vtt::AssetSync>::deserialize(Packet &p) {
  using enum vtt::AssetSyncKind;
  vtt::AssetSync e;
  uint8_t kind;
  if (!p.readU8(kind) || kind > static_cast<uint8_t>(Ack) ||
      !p.readU64(e.generation) || !e.generation)
    return {};
  e.kind = static_cast<vtt::AssetSyncKind>(kind);
  switch (e.kind) {
  case Begin:
    if (!p.readU32(e.index) || e.index > vtt::MaxCampaignAssets)
      return {};
    break;
  case Entry: {
    if (!p.readU32(e.index) || e.index >= vtt::MaxCampaignAssets)
      return {};
    const auto path = readField<vtt::MaxAssetPathBytes>(p, TextEncoding::Utf8);
    if (!path || !vtt::validAssetPath(path->view()) ||
        !p.readU64(e.asset.size) || e.asset.size > vtt::MaxAssetBytes ||
        !p.readBytes(e.asset.digest))
      return {};
    e.asset.path = path->view();
    break;
  }
  case Need:
  case FileBegin:
  case FileEnd:
    if (!p.readU32(e.index) || e.index >= vtt::MaxCampaignAssets)
      return {};
    break;
  case Chunk: {
    uint16_t count;
    if (!p.readU32(e.index) || e.index >= vtt::MaxCampaignAssets ||
        !p.readU64(e.offset) || e.offset > vtt::MaxAssetBytes ||
        !p.readU16(count) || !count || count > vtt::AssetChunkBytes ||
        p.remaining() != count)
      return {};
    e.bytes.resize(count);
    if (!p.readBytes(e.bytes))
      return {};
    break;
  }
  case ManifestEnd:
  case RequestsEnd:
  case Complete:
  case Ack:
    break;
  }
  return e;
}
} // namespace net

namespace vtt {
namespace fs = std::filesystem;
namespace {
bool failure(std::string &error,
             std::string text = "Invalid campaign asset transfer.") {
  error = std::move(text);
  return false;
}
// Control files are separate from assets and cannot redirect writes via links.
bool controlPath(const fs::path &path, std::string &error) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory)
    ec.clear();
  if (ec || (fs::exists(status) && !fs::is_regular_file(status)))
    return failure(error, "Invalid client asset cache file.");
  return true;
}
} // namespace

AssetSender::AssetSender(std::shared_ptr<const AssetCatalog> catalog,
                         uint64_t generation)
    : catalog_(std::move(catalog)), generation_(generation) {}

bool AssetSender::receive(const AssetSync &event, std::string &error) {
  if (event.generation != generation_)
    return failure(error);
  if (stage_ == Stage::Requests && event.kind == AssetSyncKind::Need) {
    if (event.index >= catalog_->files.size() ||
        (!requests_.empty() && event.index <= requests_.back()))
      return failure(error);
    requests_.push_back(event.index);
    return true;
  }
  if (stage_ == Stage::Requests && event.kind == AssetSyncKind::RequestsEnd) {
    stage_ = Stage::Files;
    return true;
  }
  if (stage_ == Stage::Ack && event.kind == AssetSyncKind::Ack) {
    stage_ = Stage::Done;
    return true;
  }
  return failure(error);
}

std::optional<AssetSync> AssetSender::next(std::string &error) {
  AssetSync event;
  event.generation = generation_;
  switch (stage_) {
  case Stage::Begin:
    event.kind = AssetSyncKind::Begin;
    event.index = static_cast<uint32_t>(catalog_->files.size());
    stage_ = Stage::Entries;
    return event;
  case Stage::Entries:
    if (entry_ < catalog_->files.size()) {
      event.kind = AssetSyncKind::Entry;
      event.index = static_cast<uint32_t>(entry_);
      event.asset = catalog_->files[entry_++];
      return event;
    }
    stage_ = Stage::ManifestEnd;
    [[fallthrough]];
  case Stage::ManifestEnd:
    event.kind = AssetSyncKind::ManifestEnd;
    stage_ = Stage::Requests;
    return event;
  case Stage::Files: {
    if (requested_ == requests_.size()) {
      stage_ = Stage::Complete;
      return next(error);
    }
    event.index = requests_[requested_];
    const auto &asset = catalog_->files[event.index];
    if (!fileStarted_) {
      auto path =
          checkedAssetPath(catalog_->directory, asset.path, false, error);
      if (!path)
        return {};
      std::error_code ec;
      const auto size = fs::file_size(*path, ec);
      if (ec || size != asset.size) {
        failure(error, "A campaign asset changed during synchronization. "
                       "Reconnect to retry.");
        return {};
      }
      file_.open(*path, std::ios::binary);
      if (!file_) {
        failure(error, "Could not open a campaign asset.");
        return {};
      }
      offset_ = 0;
      fileStarted_ = true;
      event.kind = AssetSyncKind::FileBegin;
      return event;
    }
    if (offset_ < asset.size) {
      event.kind = AssetSyncKind::Chunk;
      event.offset = offset_;
      event.bytes.resize(static_cast<size_t>(
          std::min<uint64_t>(AssetChunkBytes, asset.size - offset_)));
      file_.read(reinterpret_cast<char *>(event.bytes.data()),
                 event.bytes.size());
      if (static_cast<size_t>(file_.gcount()) != event.bytes.size()) {
        failure(error,
                "Could not read a campaign asset during synchronization.");
        return {};
      }
      offset_ += event.bytes.size();
      return event;
    }
    file_.close();
    file_.clear();
    fileStarted_ = false;
    ++requested_;
    event.kind = AssetSyncKind::FileEnd;
    return event;
  }
  case Stage::Complete:
    event.kind = AssetSyncKind::Complete;
    stage_ = Stage::Ack;
    return event;
  case Stage::Requests:
  case Stage::Ack:
  case Stage::Done:
    return {};
  }
  return {};
}

AssetReceiver::AssetReceiver(fs::path directory)
    : directory_(std::move(directory)), assets_(directory_ / "assets") {
  static std::atomic<uint64_t> sequence{0};
  temporaryName_ =
      std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()) +
      "-" + std::to_string(sequence.fetch_add(1));
}
AssetReceiver::~AssetReceiver() { discardPartial(); }
void AssetReceiver::discardPartial() {
  if (file_.is_open())
    file_.close();
  file_.clear();
  if (!partial_.empty()) {
    std::error_code ec;
    fs::remove(partial_, ec);
  }
  partial_.clear();
  writing_ = false;
}

bool AssetReceiver::openFile(uint32_t index, std::string &error) {
  if (writing_ || received_ >= requests_.size() ||
      requests_[received_] != index)
    return failure(error);
  auto destination = checkedAssetPath(assets_, files_[index].path, true, error);
  if (!destination)
    return false;
  const auto staging = directory_ / ".asset-sync";
  std::error_code ec;
  auto status = fs::symlink_status(staging, ec);
  if (!fs::exists(status)) {
    ec.clear();
    fs::create_directory(staging, ec);
    status = fs::symlink_status(staging, ec);
  }
  if (ec || !fs::is_directory(status) || fs::is_symlink(status))
    return failure(error, "Could not create the asset download directory.");
  const auto partial = staging / (temporaryName_ + ".part");
  if (!controlPath(partial, error))
    return false;
  file_.open(partial, std::ios::binary | std::ios::trunc);
  if (!file_)
    return failure(error, "Could not save a downloaded campaign asset.");
  partial_ = partial;
  destination_ = *destination;
  offset_ = 0;
  current_ = index;
  writing_ = true;
  return true;
}

bool AssetReceiver::pruneObsolete(std::string &error) {
  const auto index = directory_ / ".asset-index";
  if (!controlPath(index, error))
    return false;
  // Prune only files recorded by a previous successful synchronization.
  std::ifstream previous(index, std::ios::binary);
  std::set<std::string> current;
  for (const auto &file : files_)
    current.insert(file.path);
  std::vector<fs::path> obsolete;
  if (previous) {
    std::error_code ec;
    if (fs::file_size(index, ec) >
            MaxCampaignAssets * (MaxAssetPathBytes + 4) ||
        ec)
      return failure(error, "Invalid client asset index.");
    std::string path;
    uint32_t count = 0;
    while (previous >> std::quoted(path)) {
      if (++count > MaxCampaignAssets || !validAssetPath(path))
        return failure(error, "Invalid client asset index.");
      if (!current.contains(path)) {
        auto safe = checkedAssetPath(assets_, path, false, error);
        if (!safe)
          return false;
        obsolete.push_back(*safe);
      }
    }
    if (!previous.eof())
      return failure(error, "Invalid client asset index.");
  }
  previous.close();
  std::error_code ec;
  for (const auto &path : obsolete) {
    fs::remove(path, ec);
    if (ec)
      return failure(error, "Could not remove an obsolete campaign asset.");
    // Only empty parent directories of managed files can be removed. This
    // supports changing a file into a folder (or the reverse) on the DM.
    for (auto parent = path.parent_path(); parent != assets_;
         parent = parent.parent_path()) {
      const auto status = fs::symlink_status(parent, ec);
      if (ec || !fs::is_directory(status) || fs::is_symlink(status) ||
          !fs::is_empty(parent, ec) || ec)
        break;
      if (!fs::remove(parent, ec) || ec)
        break;
    }
  }
  return true;
}

bool AssetReceiver::finishIndex(std::string &error) {
  const auto index = directory_ / ".asset-index";
  const auto temporary =
      directory_ / (".asset-index-" + temporaryName_ + ".tmp");
  if (!controlPath(index, error) || !controlPath(temporary, error))
    return false;
  std::ofstream saved(temporary, std::ios::binary | std::ios::trunc);
  for (const auto &file : files_)
    saved << std::quoted(file.path) << '\n';
  saved.close();
  if (!saved)
    return failure(error, "Could not save the client asset index.");
  std::error_code ec;
  fs::rename(temporary, index, ec);
  if (ec)
    return failure(error, "Could not commit the client asset index.");
  return true;
}

bool AssetReceiver::receive(const AssetSync &event,
                            std::vector<AssetSync> &responses,
                            std::string &error) {
  using enum AssetSyncKind;
  if (event.kind == Begin) {
    if ((stage_ != Stage::Idle && stage_ != Stage::Complete) ||
        !event.generation || event.generation <= generation_ ||
        event.index > MaxCampaignAssets)
      return failure(error);
    generation_ = event.generation;
    count_ = event.index;
    files_.clear();
    requests_.clear();
    received_ = 0;
    total_ = 0;
    receivedBytes_ = 0;
    requestedBytes_ = 0;
    stage_ = Stage::Manifest;
    return true;
  }
  if (!generation_ || event.generation != generation_)
    return failure(error);
  if (stage_ == Stage::Manifest && event.kind == Entry) {
    if (event.index != files_.size() || event.index >= count_ ||
        !validAssetPath(event.asset.path) || event.asset.size > MaxAssetBytes ||
        total_ + event.asset.size > MaxCampaignAssetBytes ||
        (!files_.empty() && event.asset.path <= files_.back().path))
      return failure(error);
    total_ += event.asset.size;
    files_.push_back(event.asset);
    return true;
  }
  if (stage_ == Stage::Manifest && event.kind == ManifestEnd) {
    if (files_.size() != count_)
      return failure(error);
    if (!pruneObsolete(error))
      return false;
    for (uint32_t i = 0; i < files_.size(); ++i) {
      auto path = checkedAssetPath(assets_, files_[i].path, false, error);
      if (!path)
        return false;
      std::error_code ec;
      auto status = fs::symlink_status(*path, ec);
      if (ec == std::errc::no_such_file_or_directory)
        ec.clear();
      if (ec)
        return failure(error, "Could not inspect a cached campaign asset.");
      bool cached = false;
      if (fs::exists(status)) {
        const auto size = fs::file_size(*path, ec);
        if (ec)
          return failure(error, "Could not inspect a cached campaign asset.");
        if (size == files_[i].size) {
          auto digest = digestAsset(*path, error);
          if (!digest)
            return false;
          cached = *digest == files_[i].digest;
        }
      }
      if (!cached) {
        requests_.push_back(i);
        requestedBytes_ += files_[i].size;
        responses.push_back({Need, generation_, i});
      }
    }
    responses.push_back({RequestsEnd, generation_});
    stage_ = Stage::Files;
    return true;
  }
  if (stage_ != Stage::Files)
    return failure(error);
  if (event.kind == FileBegin)
    return openFile(event.index, error);
  if (event.kind == Chunk) {
    if (!writing_ || event.index != current_ || event.offset != offset_ ||
        event.bytes.empty() || event.bytes.size() > AssetChunkBytes ||
        event.bytes.size() > files_[current_].size - offset_)
      return failure(error);
    file_.write(reinterpret_cast<const char *>(event.bytes.data()),
                event.bytes.size());
    if (!file_)
      return failure(error, "Could not write a downloaded campaign asset.");
    offset_ += event.bytes.size();
    receivedBytes_ += event.bytes.size();
    return true;
  }
  if (event.kind == FileEnd) {
    if (!writing_ || event.index != current_ ||
        offset_ != files_[current_].size)
      return failure(error);
    file_.close();
    if (!file_)
      return failure(error, "Could not save a downloaded campaign asset.");
    auto digest = digestAsset(partial_, error);
    if (!digest)
      return false;
    if (*digest != files_[current_].digest)
      return failure(error,
                     "Campaign asset checksum mismatch. Reconnect to retry.");
    // Recheck parents immediately before committing the verified file.
    if (!checkedAssetPath(assets_, files_[current_].path, false, error))
      return false;
    std::error_code ec;
    fs::rename(partial_, destination_, ec);
    if (ec)
      return failure(error, "Could not commit a downloaded campaign asset.");
    partial_.clear();
    writing_ = false;
    ++received_;
    return true;
  }
  if (event.kind == Complete) {
    if (writing_ || received_ != requests_.size())
      return failure(error);
    if (!finishIndex(error))
      return false;
    stage_ = Stage::Complete;
    responses.push_back({Ack, generation_});
    return true;
  }
  return failure(error);
}
} // namespace vtt
