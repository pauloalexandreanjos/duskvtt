#pragma once

#include "asset_sync.hpp"
#include "campaign.hpp"
#include "character_sync.hpp"
#include "chat_commands.hpp"
#include "chat_history.hpp"
#include "dice_types.hpp"
#include "enet_network.hpp"
#include "item_sync.hpp"
#include "measurements.hpp"
#include "music_sync.hpp"
#include "roll_request.hpp"
#include "scene_sync.hpp"
#include "scenes.hpp"
#include "token_sync.hpp"
#include "vtt_events.hpp"
#include <chrono>
#include <deque>
#include <string>

namespace vtt {
std::optional<uint16_t> parsePort(std::string_view text);
// Blank names use the default host name; other names follow player name limits.
std::optional<std::string> parseDmName(std::string_view text);
struct Endpoint {
  std::string ip;
  uint16_t port;
};
std::optional<Endpoint> parseEndpoint(std::string_view text);

enum class Mode { None, DM, Player };
enum class Connection { Offline, Hosting, Connecting, Synchronizing, Joined };

// Presentation history includes local server logs. Remote entry kinds come
// only from server messages; client submissions cannot choose a kind.
struct ChatEntry {
  Player sender;
  net::FixedText<256> text;
  ChatKind kind = ChatKind::Player;
  std::vector<DiceTerm> dice;
  std::vector<uint16_t> results;
  bool operator==(const ChatEntry &) const = default;
};

// Polled on the application thread: ENet queues typed events, then game
// handlers consume them. Each session owns its transport; ENet initialization
// is external.
class Session {
public:
  Session() = default;
  ~Session();
  Session(const Session &) = delete;
  Session &operator=(const Session &) = delete;
  // Port zero requests an ephemeral port (useful for loopback tests).
  // The unnamed overload is in-memory; the application uses the named overload.
  void newCampaign(uint16_t port = DefaultPort);
  bool newCampaign(uint16_t port, std::string_view dmName);
  bool newCampaign(std::string_view name, uint16_t port = DefaultPort,
                   const std::filesystem::path &root = {},
                   std::string_view dmName = "DM");
  bool continueCampaign(const std::filesystem::path &manifest,
                        std::string_view dmName = "DM");
  bool createScene(std::string_view name, const std::filesystem::path &image,
                   SceneOptions options = {});
  bool setSceneTileSize(uint32_t id, double size);
  bool setSceneTileDistance(uint32_t id, double value, DistanceUnit unit);
  bool setSceneGridless(uint32_t id, bool gridless);
  bool setMainScene(uint32_t id);
  bool setSceneLighting(uint32_t id, SceneLighting);
  bool saveCharacterSheet(CharacterSheet sheet);
  bool assignCharacter(std::string_view player, uint32_t sheet);
  bool setCharacterValue(std::string_view player, uint32_t sheet,
                         uint32_t field, std::string value);
  bool saveCharacterValues(std::string_view player, uint32_t sheet,
                           const std::map<uint32_t, std::string> &values);
  bool characterSavePending() const { return pendingCharacterSave_ != 0; }
  bool characterSaveSucceeded() const { return characterSaveSucceeded_; }
  const PlayersData &characters() const {
    return mode_ == Mode::Player ? remoteCharacters_ : characters_.data();
  }
  uint64_t characterRevision() const { return characterRevision_; }
  bool canPlaceTokens() const {
    const auto *scene = activeScene();
    return mode_ == Mode::DM && scene && scene->allowsTokens();
  }
  const std::vector<Token> &entities() const {
    return mode_ == Mode::Player ? remoteTokens_ : tokens_.tokens();
  }
  // Only entities currently placed on a map participate in tabletop logic.
  const std::vector<Token> &tokens() const;
  const std::vector<Item> &items() const {
    return mode_ == Mode::Player ? remoteItems_ : items_.items();
  }
  bool saveItem(Item); // DM creates or edits an instance.
  bool removeItem(uint32_t);
  bool giveItem(uint32_t, std::string_view player);
  bool unplaceItem(uint32_t);
  bool moveItem(uint32_t, Point);
  bool pickupItem(uint32_t);
  bool dropItem(uint32_t, Point);
  bool canDragItem(uint32_t) const;
  bool placeToken(uint8_t portrait, Point world);
  bool createEntity(std::string name, uint8_t portrait, EntityKind,
                    uint32_t maxHealth, uint32_t health, double lightRange = 0);
  bool editEntity(uint32_t id, std::string name, uint8_t portrait, EntityKind,
                  uint32_t maxHealth, uint32_t health, double lightRange = 0);
  bool changeEntityHealth(uint32_t id, int delta);
  bool placeEntity(uint32_t id, Point world);
  bool unplaceEntity(uint32_t id);
  bool moveToken(uint32_t id, Point world);
  bool canMoveToken(uint32_t id) const;
  bool removeToken(uint32_t id);
  bool assignToken(uint32_t token, uint64_t playerId);
  bool unassignToken(uint32_t token);
  bool selectRosterToken(uint32_t token);
  uint8_t dmIcon() const {
    return mode_ == Mode::Player ? remoteDmIcon_ : tokens_.dmIcon();
  }
  bool selectDmIcon(uint8_t icon);
  TokenVisibility tokenVisibility() const {
    return mode_ == Mode::Player ? remoteTokenVisibility_ : tokens_.visibility();
  }
  bool setTokenVisibility(TokenVisibility);
  bool createMeasureCircle(Point world);
  bool resizeMeasureCircle(uint32_t id, int steps);
  bool removeMeasureCircle(uint32_t id);
  bool setSharedMeasureLine(MeasureLine);
  bool clearSharedMeasureLine();
  const Measurements &measurements() const { return measurements_; }
  const std::vector<Scene> &scenes() const {
    return mode_ == Mode::Player ? remoteScenes_ : sceneLibrary_.scenes();
  }
  bool selectScene(uint32_t id);
  uint32_t activeSceneId() const { return activeScene_; }
  const Scene *activeScene() const;
  // Changes when verified assets are replaced, independently of chat/UI state.
  uint64_t assetRevision() const { return assetRevision_; }
  bool startServer();
  bool stopServer();
  // Disconnect an online player. Their saved character remains in the campaign.
  bool kickPlayer(uint64_t playerId);
  bool join(std::string_view name, std::string_view endpoint,
            const std::filesystem::path &clientRoot = {});
  // Explicit refreshes verify content. UI callers may reuse the catalog when
  // file sizes, modification times and inventory are unchanged.
  bool refreshAssets(bool force = true);
  std::span<const CampaignAsset> assetFiles() const;
  std::optional<std::string> importPdf(const std::filesystem::path &source);
  std::optional<std::string> importMusic(const std::filesystem::path &source);
  const std::vector<MusicTrack> &musicTracks() const { return musicTracks_; }
  const MusicState &music() const { return music_; }
  double musicPosition() const;
  bool playMusic(std::string_view path = {});
  bool pauseMusic();
  bool stopMusic();
  bool seekMusic(double seconds);
  bool setMusicVolume(double volume);
  bool nextMusic(int direction = 1);
  void cancelJoin();
  void poll();
  bool sendChat(std::string_view text);
  bool requestRoll(std::string_view label, std::span<const uint64_t> recipients);
  bool cancelRollRequests();
  const RollRequest &rollRequest() const { return rollRequest_; }

  Mode mode() const { return mode_; }
  Connection connection() const { return connection_; }
  bool inCampaign() const {
    return mode_ == Mode::DM || connection_ == Connection::Joined;
  }
  bool canManageScene() const { return mode_ == Mode::DM; }
  uint16_t port() const { return port_; }
  const std::string &name() const { return name_; }
  uint64_t playerId() const { return playerId_; }
  const std::vector<Player> &players() const { return players_; }
  const std::deque<ChatEntry> &chat() const { return chat_; }
  const std::deque<ChatMessage> &campaignChat() const {
    return chatHistory_.messages();
  }
  const std::string &error() const { return error_; }
  uint64_t revision() const { return revision_; }
  const std::optional<Campaign> &campaign() const { return campaign_; }
  bool syncingAssets() const {
    return assetReceiver_ && !assetReceiver_->complete();
  }
  uint64_t syncedAssetBytes() const {
    return assetReceiver_ ? assetReceiver_->receivedBytes() : 0;
  }
  uint64_t requestedAssetBytes() const {
    return assetReceiver_ ? assetReceiver_->requestedBytes() : 0;
  }
  // Monotonic notification count, independent of bounded/cleared chat history.
  uint64_t rollCount() const { return rollCount_; }
  const std::deque<DieRoll> &recentDice() const { return recentDice_; }
  uint64_t dieSequence() const { return dieSequence_; }
  uint64_t rollCount(uint16_t sides) const {
    const auto index = animatedDiceIndex(sides);
    return index ? animatedRollCounts_[*index] : 0;
  }

private:
  mutable std::vector<Token> placedTokens_;
  mutable uint64_t placedTokenRevision_ = UINT64_MAX;
  using ServerEvents =
      net::EventManager<256, Join, ChatSubmit, AssetSync, CharacterValueSubmit,
                        CharacterSaveSubmit, TokenSelect, TokenMove,
                        ItemRequest>;
  using ClientEvents =
      net::EventManager<256, Welcome, Roster, ChatMessage, Reject, AssetSync,
                        SceneSync, ChatHistorySnapshot, CharactersSync,
                        CharacterSaved, TokensSync, ItemsSync, MusicState,
                        RollRequest, Measurements>;
  template <typename Event> bool send(ENetPeer *peer, const Event &event) {
    auto packet = parser_.serialize(event);
    return packet && peer && net::sendPacket(peer, *packet);
  }
  template <typename Event> void broadcast(const Event &event) {
    for (const auto &player : players_) {
      auto peer = peers_.find(player.id);
      if (peer != peers_.end())
        send(peer->second, event);
    }
  }
  void closeTransport(uint32_t reason = 0);
  void removePeer(ENetPeer *peer);
  void handleServerEvents();
  void handleClientEvents();
  void pumpAssetTransfers();
  void appendChat(ChatMessage message);
  void appendLog(std::string_view text);
  void appendEntry(ChatEntry entry);
  void publishRoster();
  bool commitTokenMove(uint32_t id, uint32_t scene, Point world, std::string &error,
                       std::optional<std::string_view> owner = {});
  bool fail(std::string message);
  void publishMusic();
  void updateMusic();
  MusicState musicSnapshot() const;
  MusicState music_;
  RollRequest rollRequest_;
  uint64_t sentRollRequest_ = 0;
  Measurements measurements_;
  uint32_t nextMeasureId_ = 1;
  void publishMeasurements();
  std::vector<MusicTrack> musicTracks_;
  std::chrono::steady_clock::time_point musicStarted_ = std::chrono::steady_clock::now();

  Mode mode_ = Mode::None;
  Connection connection_ = Connection::Offline;
  uint16_t port_ = DefaultPort;
  uint64_t playerId_ = 0, revision_ = 0, rollCount_ = 0;
  std::array<uint64_t, AnimatedDiceSides.size()> animatedRollCounts_{};
  std::deque<DieRoll> recentDice_;
  uint64_t dieSequence_ = 0;
  std::string name_, error_;
  std::optional<Campaign> campaign_;
  SceneLibrary sceneLibrary_;
  CharacterSheets characters_;
  ItemLibrary items_;
  std::vector<Item> remoteItems_;
  uint64_t itemRevision_ = 1, receivedItemRevision_ = 0;
  bool receivedItems_ = false;
  void publishItems();
  bool commitItemRequest(const ItemRequest &,
                         std::optional<std::string_view> actor = {});
  TokenLibrary tokens_;
  std::vector<Token> remoteTokens_;
  uint8_t remoteDmIcon_ = 0;
  uint64_t tokenRevision_ = 1, receivedTokenRevision_ = 0;
  bool receivedTokens_ = false;
  void publishTokens();
  std::optional<TokensSync> publishedTokens_;
  TokenVisibility remoteTokenVisibility_;
  PlayersData remoteCharacters_;
  uint64_t characterRevision_ = 0;
  bool syncPlayerEntities();
  bool ensurePlayerEntity(std::string_view);
  void publishCharacters();
  bool ensureCharacter(std::string_view player);
  uint32_t nextCharacterSave_ = 0, pendingCharacterSave_ = 0;
  bool characterSaveSucceeded_ = false;
  std::vector<Scene> remoteScenes_;
  uint32_t activeScene_ = 0;
  uint64_t sceneRevision_ = 1, assetRevision_ = 0;
  bool receivedScenes_ = false;
  SceneStateReceiver sceneReceiver_;
  std::optional<SceneState> pendingScenes_;
  std::filesystem::path clientRoot_;
  std::string serverAddress_;
  std::shared_ptr<const AssetCatalog> assetCatalog_;
  uint64_t assetGeneration_ = 0;
  struct PeerAssets {
    uint64_t generation;
    std::unique_ptr<AssetSender> sender;
    std::chrono::steady_clock::time_point activity;
    uint64_t sceneRevision = 0;
    std::deque<SceneSync> scenes;
  };
  std::unordered_map<uint64_t, PeerAssets> assetSenders_;
  std::unique_ptr<AssetReceiver> assetReceiver_;
  std::chrono::steady_clock::time_point nextAssetScan_, assetActivity_;
  std::vector<Player> players_;
  std::deque<ChatEntry> chat_;
  CampaignChatHistory chatHistory_;
  bool receivedChatHistory_ = false;
  ENetHost *host_ = nullptr;
  ENetPeer *server_ = nullptr;
  net::PeerSessions sessions_;
  std::unordered_map<uint64_t, ENetPeer *> peers_;
  std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> pending_;
  net::EventParser parser_;
  ChatCommands commands_;
  ServerEvents serverEvents_;
  ClientEvents clientEvents_;
  std::chrono::steady_clock::time_point connectStarted_;
};
} // namespace vtt
