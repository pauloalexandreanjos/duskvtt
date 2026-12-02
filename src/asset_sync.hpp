#pragma once

#include "campaign_assets.hpp"
#include "event_parser.hpp"
#include <fstream>

namespace vtt {
inline constexpr size_t AssetChunkBytes = 16 * 1024;
// One typed queue preserves ordering across inventory, chunks and completion.
enum class AssetSyncKind : uint8_t {
  Begin,
  Entry,
  ManifestEnd,
  Need,
  RequestsEnd,
  FileBegin,
  Chunk,
  FileEnd,
  Complete,
  Ack
};
struct AssetSync {
  AssetSyncKind kind = AssetSyncKind::Begin;
  uint64_t generation = 0;
  uint32_t index = 0; // Begin: file count; otherwise file index.
  CampaignAsset asset;
  uint64_t offset = 0;
  std::vector<uint8_t> bytes;
  bool operator==(const AssetSync &) const = default;
};

// A transfer owns its immutable inventory; a later scan cannot replace it.
class AssetSender {
public:
  AssetSender(std::shared_ptr<const AssetCatalog> catalog, uint64_t generation);
  bool receive(const AssetSync &event, std::string &error);
  std::optional<AssetSync> next(std::string &error);
  bool done() const { return stage_ == Stage::Done; }

private:
  enum class Stage {
    Begin,
    Entries,
    ManifestEnd,
    Requests,
    Files,
    Complete,
    Ack,
    Done
  };
  Stage stage_ = Stage::Begin;
  std::shared_ptr<const AssetCatalog> catalog_;
  uint64_t generation_, offset_ = 0;
  size_t entry_ = 0, requested_ = 0;
  std::vector<uint32_t> requests_;
  std::ifstream file_;
  bool fileStarted_ = false;
};

class AssetReceiver {
public:
  explicit AssetReceiver(std::filesystem::path campaignDirectory);
  ~AssetReceiver();
  AssetReceiver(const AssetReceiver &) = delete;
  AssetReceiver &operator=(const AssetReceiver &) = delete;
  bool receive(const AssetSync &event, std::vector<AssetSync> &responses,
               std::string &error);
  bool complete() const { return stage_ == Stage::Complete; }
  const std::vector<CampaignAsset> &files() const { return files_; }
  uint64_t receivedBytes() const { return receivedBytes_; }
  uint64_t requestedBytes() const { return requestedBytes_; }

private:
  enum class Stage { Idle, Manifest, Files, Complete };
  bool finishIndex(std::string &error);
  bool pruneObsolete(std::string &error);
  bool openFile(uint32_t index, std::string &error);
  void discardPartial();
  Stage stage_ = Stage::Idle;
  std::filesystem::path directory_, assets_, partial_, destination_;
  std::string temporaryName_;
  uint64_t generation_ = 0, total_ = 0, offset_ = 0;
  uint64_t receivedBytes_ = 0, requestedBytes_ = 0;
  uint32_t count_ = 0, current_ = 0;
  std::vector<CampaignAsset> files_;
  std::vector<uint32_t> requests_;
  size_t received_ = 0;
  std::ofstream file_;
  bool writing_ = false;
};
} // namespace vtt

namespace net {
template <> struct EventCodec<vtt::AssetSync> {
  static constexpr EventType type = EventType::VTT_ASSET_SYNC;
  static bool serialize(Packet &p, const vtt::AssetSync &e);
  static std::optional<vtt::AssetSync> deserialize(Packet &p);
};
} // namespace net
