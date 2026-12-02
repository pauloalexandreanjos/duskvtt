#include "vtt_session.hpp"
#include "campaign_library.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace vtt {
namespace {
constexpr uint32_t ServerStopped = 1;
std::string trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos)
    return {};
  return std::string(
      text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}
std::string folded(std::string_view text) {
  std::string result(text);
  for (auto &c : result)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return result;
}
bool validName(std::string_view name) {
  return net::validField(name, 32) && trim(name) == name;
}
size_t queuedReliableBytes(ENetPeer *peer) {
  size_t bytes = 0;
  for (auto *list :
       {&peer->sentReliableCommands, &peer->outgoingSendReliableCommands,
        &peer->outgoingCommands}) {
    for (auto it = enet_list_begin(list); it != enet_list_end(list);
         it = enet_list_next(it)) {
      const auto *command = reinterpret_cast<const ENetOutgoingCommand *>(it);
      bytes += command->fragmentLength;
    }
  }
  return bytes;
}
} // namespace

std::optional<uint16_t> parsePort(std::string_view text) {
  if (text.empty())
    return {};
  unsigned value = 0;
  auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size() || !value ||
      value > 65535)
    return {};
  return static_cast<uint16_t>(value);
}

std::optional<std::string> parseDmName(std::string_view text) {
  auto name = trim(text);
  if (name.empty())
    return "DM";
  if (!validName(name))
    return {};
  return name;
}

std::optional<Endpoint> parseEndpoint(std::string_view text) {
  const auto colon = text.find(':');
  if (colon == std::string_view::npos)
    return {};
  auto port = parsePort(text.substr(colon + 1));
  if (!port)
    return {};
  const auto ip = text.substr(0, colon);
  size_t start = 0;
  for (int part = 0; part < 4; ++part) {
    auto end = ip.find('.', start);
    if (end == std::string_view::npos)
      end = ip.size();
    if (end == start || (part < 3 && end == ip.size()) ||
        (part == 3 && end != ip.size()))
      return {};
    unsigned value = 0;
    auto [parsed, error] =
        std::from_chars(ip.data() + start, ip.data() + end, value);
    if (error != std::errc{} || parsed != ip.data() + end || value > 255)
      return {};
    start = end + 1;
  }
  return Endpoint{std::string(ip), *port};
}

Session::~Session() { closeTransport(); }

bool Session::fail(std::string message) {
  error_ = std::move(message);
  ++revision_;
  return false;
}

void Session::closeTransport(uint32_t reason) {
  measurements_ = {};
  nextMeasureId_ = 1;
  rollRequest_ = {};
  sentRollRequest_ = 0;
  pendingCharacterSave_ = 0;
  characterSaveSucceeded_ = false;
  if (host_) {
    for (size_t i = 0; i < host_->peerCount; ++i)
      if (host_->peers[i].state != ENET_PEER_STATE_DISCONNECTED)
        enet_peer_disconnect_now(&host_->peers[i], reason);
    enet_host_flush(host_);
    enet_host_destroy(host_);
  }
  host_ = nullptr;
  server_ = nullptr;
  sessions_ = {};
  peers_.clear();
  pending_.clear();
  assetSenders_.clear();
  assetReceiver_.reset();
  assetCatalog_.reset();
  assetGeneration_ = 0;
  sceneReceiver_ = {};
  pendingScenes_.reset();
  receivedScenes_ = false;
  receivedChatHistory_ = false;
  if (mode_ == Mode::Player) {
    music_ = {};
    musicTracks_.clear();
    musicStarted_ = std::chrono::steady_clock::now();
    remoteTokens_.clear();
    remoteDmIcon_ = 0;
    remoteTokenVisibility_ = {};
    receivedTokens_ = false;
    remoteItems_.clear();
    receivedItemRevision_ = 0;
    receivedItems_ = false;
    receivedTokenRevision_ = 0;
    players_.clear();
    playerId_ = 0;
    remoteScenes_.clear();
    activeScene_ = 0;
  }
  serverEvents_.drain();
  clientEvents_.drain();
  connection_ = Connection::Offline;
}

void Session::newCampaign(uint16_t port) { newCampaign(port, "DM"); }

bool Session::newCampaign(uint16_t port, std::string_view dmName) {
  const auto name = parseDmName(dmName);
  if (!name)
    return fail("DM name: use up to 32 printable ASCII characters.");
  closeTransport();
  chatHistory_.clear();
  campaign_.reset();
  sceneLibrary_.clear();
  characters_.clear();
  tokens_.clear();
  items_.clear();
  remoteItems_.clear();
  ++itemRevision_;
  publishedTokens_.reset();
  music_ = {};
  musicTracks_.clear();
  musicStarted_ = std::chrono::steady_clock::now();
  ++tokenRevision_;
  remoteCharacters_ = {};
  ++characterRevision_;
  remoteScenes_.clear();
  activeScene_ = 0;
  ++sceneRevision_;
  mode_ = Mode::DM;
  port_ = port;
  playerId_ = 0;
  name_ = *name;
  players_ = {{0, name_}};
  chat_.clear();
  recentDice_.clear();
  error_.clear();
  ++revision_;
  return true;
}

bool Session::newCampaign(std::string_view name, uint16_t port,
                          const std::filesystem::path &root,
                          std::string_view dmName) {
  const auto hostName = parseDmName(dmName);
  if (!hostName)
    return fail("DM name: use up to 32 printable ASCII characters.");
  auto created = createCampaignFiles(name, port, root);
  if (!created)
    return fail(std::move(created.error));
  newCampaign(port, *hostName);
  campaign_ = std::move(created.campaign);
  std::string error;
  sceneLibrary_.open(*campaign_, error);
  if (!characters_.open(*campaign_, error))
    return fail(std::move(error));
  if (!items_.open(*campaign_, error))
    return fail(std::move(error));
  if (!tokens_.open(*campaign_, error))
    return fail(std::move(error));
  if (!chatHistory_.open(*campaign_, error))
    return fail(std::move(error));
  return true;
}

bool Session::continueCampaign(const std::filesystem::path &manifest,
                               std::string_view dmName) {
  const auto hostName = parseDmName(dmName);
  if (!hostName)
    return fail("DM name: use up to 32 printable ASCII characters.");
  auto loaded = loadCampaignFiles(manifest);
  if (!loaded)
    return fail(std::move(loaded.error));
  SceneLibrary scenes;
  std::string error;
  if (!scenes.open(*loaded.campaign, error))
    return fail(std::move(error));
  CharacterSheets characters;
  if (!characters.open(*loaded.campaign, error))
    return fail(std::move(error));
  ItemLibrary items;
  if (!items.open(*loaded.campaign, error))
    return fail(std::move(error));
  for (const auto &i : items.items())
    if (i.scene && std::none_of(scenes.scenes().begin(), scenes.scenes().end(),
                                [&](const auto &s) { return s.id == i.scene; }))
      return fail("Invalid items.json: unknown scene.");
  TokenLibrary tokens;
  if (!tokens.open(*loaded.campaign, error))
    return fail(std::move(error));
  for (const auto &token : tokens.tokens())
    if (token.scene &&
        std::none_of(scenes.scenes().begin(), scenes.scenes().end(),
                     [&](const auto &s) { return s.id == token.scene; }))
      return fail("Invalid tokens.json: token references an unknown scene.");
  CampaignChatHistory history;
  if (!history.open(*loaded.campaign, error))
    return fail(std::move(error));
  newCampaign(loaded.port, *hostName);
  campaign_ = std::move(loaded.campaign);
  sceneLibrary_ = std::move(scenes);
  characters_ = std::move(characters);
  tokens_ = std::move(tokens);
  items_ = std::move(items);
  activeScene_ = sceneLibrary_.mainSceneId();
  chatHistory_ = std::move(history);
  if (!syncPlayerEntities())
    return false;
  // Restore presentation without treating old rolls as new gameplay events.
  for (const auto &message : chatHistory_.messages())
    appendEntry({message.sender, message.text, message.kind, message.dice,
                 message.results});
  return true;
}

bool Session::setTokenVisibility(TokenVisibility visibility) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can change token visibility.");
  std::string error;
  if (!tokens_.setVisibility(visibility, error))
    return fail(error);
  publishTokens();
  return true;
}
void Session::publishTokens() {
  TokensSync snapshot{tokenRevision_, tokens_.tokens(), tokens_.dmIcon(),
                      tokens_.visibility()};
  // Hidden health never changes the player-facing snapshot or triggers a send.
  for (auto &token : snapshot.tokens)
    if (!snapshot.visibility.health)
      token.health = token.maxHealth = 1;
  if (!publishedTokens_ || publishedTokens_->tokens != snapshot.tokens ||
      publishedTokens_->dmIcon != snapshot.dmIcon ||
      publishedTokens_->visibility != snapshot.visibility) {
    snapshot.revision = ++tokenRevision_;
    publishedTokens_ = snapshot;
    broadcast(snapshot);
  }
  error_.clear();
  ++revision_;
}
bool Session::placeToken(uint8_t portrait, Point world) {
  if (!campaign_ || !canPlaceTokens())
    return fail(
        "Only the GM can place tokens on a scene with a configured grid.");
  if (!std::isfinite(world.x) || !std::isfinite(world.y) || world.x < 0 ||
      world.y < 0)
    return fail("Drop the token inside the tabletop.");
  const auto size = activeScene()->tileSize;
  const Point center{float((std::floor(world.x / size) + .5) * size),
                     float((std::floor(world.y / size) + .5) * size)};
  std::string error;
  if (!tokens_.add(activeScene_, portrait, center, error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::canMoveToken(uint32_t id) const {
  const auto *scene = activeScene();
  if (!inCampaign() || !campaign_ || !scene || !scene->allowsTokens())
    return false;
  return std::any_of(tokens().begin(), tokens().end(), [&](const auto &t) {
    return t.id == id && t.scene == activeScene_ &&
           (mode_ == Mode::DM ||
            (mode_ == Mode::Player && tokenOwnedBy(t, name_)));
  });
}
bool Session::moveToken(uint32_t id, Point world) {
  if (!canMoveToken(id))
    return fail(
        "You can only move tokens you control on the active gridded scene.");
  if (!validTokenMove({id, activeScene_, world.x, world.y}))
    return fail("Drop the token inside the tabletop.");
  if (mode_ == Mode::Player) {
    if (!send(server_, TokenMove{id, activeScene_, world.x, world.y}))
      return fail("Could not move your token.");
    error_.clear();
    return true;
  }
  std::string error;
  if (!commitTokenMove(id, activeScene_, world, error))
    return fail(error);
  return true;
}
bool Session::commitTokenMove(uint32_t id, uint32_t scene, Point world,
                              std::string &error,
                              std::optional<std::string_view> owner) {
  const auto reject = [&](std::string message) {
    error = std::move(message);
    return false;
  };
  if (!canPlaceTokens() || scene != activeScene_ || !campaign_)
    return reject("That scene is no longer active or has no configured grid.");
  const auto found =
      std::find_if(tokens().begin(), tokens().end(), [&](const auto &t) {
        return t.id == id && t.scene == activeScene_;
      });
  if (found == tokens().end())
    return reject("That token is not in this scene.");
  if (owner && !tokenOwnedBy(*found, *owner))
    return reject("That token is not assigned to you.");
  if (!validTokenMove({id, scene, world.x, world.y}))
    return reject("Drop the token inside the tabletop.");
  const auto size = activeScene()->tileSize;
  const Point center{float((std::floor(world.x / size) + .5) * size),
                     float((std::floor(world.y / size) + .5) * size)};
  if (!tokens_.move(id, center, error))
    return false;
  publishTokens();
  return true;
}
bool Session::removeToken(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can remove tokens.");
  std::string error;
  if (!tokens_.remove(id, error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::assignToken(uint32_t token, uint64_t playerId) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can assign tokens.");
  const auto player =
      std::find_if(players_.begin(), players_.end(),
                   [&](const auto &p) { return p.id == playerId; });
  if (player == players_.end())
    return fail("That player is no longer online.");
  std::string error;
  if (!tokens_.assign(token, player->name.view(), error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::unassignToken(uint32_t token) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the GM can assign tokens.");
  std::string error;
  if (!tokens_.assign(token, "", error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::selectDmIcon(uint8_t icon) {
  if (mode_ != Mode::DM || !campaign_ || !inCampaign())
    return fail("Only the GM can choose the DM icon.");
  std::string error;
  if (!tokens_.selectDmIcon(icon, error))
    return fail(error);
  publishTokens();
  return true;
}
bool Session::selectRosterToken(uint32_t token) {
  const auto found =
      std::find_if(entities().begin(), entities().end(), [&](const auto &t) {
        return t.id == token && tokenOwnedBy(t, name_);
      });
  if (!inCampaign() || found == entities().end())
    return fail("That token is not assigned to you.");
  if (mode_ == Mode::Player) {
    if (!send(server_, TokenSelect{token}))
      return fail("Could not select your token.");
    error_.clear();
    return true;
  }
  std::string error;
  if (mode_ != Mode::DM || !campaign_ || !tokens_.select(token, name_, error))
    return fail(error);
  publishTokens();
  return true;
}

void Session::publishCharacters() {
  broadcast(CharactersSync{encodePlayers(characters_.data())});
  ++characterRevision_;
  error_.clear();
  ++revision_;
}
bool Session::saveCharacterSheet(CharacterSheet sheet) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can build character sheets.");
  const auto assets = assetFiles();
  if (std::none_of(assets.begin(), assets.end(), [&](const auto &a) {
        return a.path == sheet.pdf && isPdfAsset(a.path);
      }))
    return fail("Choose a PDF already imported into this campaign.");
  std::string error;
  if (!characters_.saveSheet(std::move(sheet), error))
    return fail(error);
  for (const auto &player : players_)
    if (player.id && !ensureCharacter(player.name.view()))
      return false;
  if (!syncPlayerEntities())
    return false;
  publishCharacters();
  return true;
}
bool Session::ensureCharacter(std::string_view player) {
  if (!campaign_)
    return true;
  if (characters_.data().sheets.empty() ||
      findCharacter(characters_.data(), player))
    return ensurePlayerEntity(player);
  std::string error;
  if (!characters_.assign(player, characters_.data().sheets.front().id, error))
    return fail(error);
  return ensurePlayerEntity(player);
}
bool Session::assignCharacter(std::string_view player, uint32_t sheet) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can assign character sheets.");
  std::string error;
  if (!characters_.assign(player, sheet, error))
    return fail(error);
  if (!syncPlayerEntities())
    return false;
  if (!ensurePlayerEntity(player))
    return false;
  publishCharacters();
  return true;
}
bool Session::setCharacterValue(std::string_view player, uint32_t sheet,
                                uint32_t field, std::string value) {
  if (!inCampaign() || !campaign_)
    return fail("Open a campaign first.");
  if (mode_ == Mode::Player) {
    const auto *own = findCharacter(characters(), name_);
    if (!own || own->sheet != sheet ||
        own != findCharacter(characters(), player))
      return fail("You can edit only your own character.");
    if (!send(server_, CharacterValueSubmit{sheet, field, std::move(value)}))
      return fail("Could not send character value.");
    error_.clear();
    return true;
  }
  std::string error;
  if (!characters_.setValue(player, sheet, field, std::move(value), error))
    return fail(error);
  if (!syncPlayerEntities())
    return false;
  publishCharacters();
  return true;
}

bool Session::saveCharacterValues(
    std::string_view player, uint32_t sheet,
    const std::map<uint32_t, std::string> &values) {
  if (!inCampaign() || !campaign_)
    return fail("Open a campaign first.");
  if (mode_ == Mode::Player) {
    const auto *own = findCharacter(characters(), name_);
    if (!own || own->sheet != sheet ||
        own != findCharacter(characters(), player))
      return fail("You can edit only your own character.");
    if (pendingCharacterSave_)
      return fail("Wait for the current save to finish.");
    if (++nextCharacterSave_ == 0)
      ++nextCharacterSave_;
    if (!send(server_, CharacterSaveSubmit{nextCharacterSave_, sheet, values}))
      return fail("Could not send character sheet values.");
    pendingCharacterSave_ = nextCharacterSave_;
    characterSaveSucceeded_ = false;
    error_.clear();
    return true;
  }
  std::string error;
  if (!characters_.setValues(player, sheet, values, error))
    return fail(error);
  if (!syncPlayerEntities())
    return false;
  characterSaveSucceeded_ = true;
  publishCharacters();
  return true;
}

bool Session::createScene(std::string_view name,
                          const std::filesystem::path &image,
                          SceneOptions options) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM of a stored campaign can create scenes.");
  std::string error;
  if (!sceneLibrary_.add(name, image, error, options))
    return fail(std::move(error));
  error_.clear();
  nextAssetScan_ = std::chrono::steady_clock::now();
  if (!activeScene_)
    activeScene_ = sceneLibrary_.mainSceneId();
  ++sceneRevision_;
  ++revision_;
  return true;
}

bool Session::setSceneLighting(uint32_t id, SceneLighting lighting) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can edit scene lighting.");
  std::string error;
  if (!sceneLibrary_.setLighting(id, std::move(lighting), error)) return fail(error);
  ++sceneRevision_;
  ++revision_;
  error_.clear();
  return true;
}

bool Session::setSceneTileSize(uint32_t id, double size) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can edit scene settings.");
  std::string error;
  if (!sceneLibrary_.setTileSize(id, size, error))
    return fail(std::move(error));
  ++sceneRevision_;
  error_.clear();
  ++revision_;
  return true;
}

bool Session::setSceneTileDistance(uint32_t id, double value,
                                   DistanceUnit unit) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can edit scene settings.");
  std::string error;
  if (!sceneLibrary_.setTileDistance(id, value, unit, error))
    return fail(std::move(error));
  ++sceneRevision_;
  error_.clear();
  ++revision_;
  return true;
}

bool Session::setSceneGridless(uint32_t id, bool gridless) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can edit scene settings.");
  std::string error;
  if (!sceneLibrary_.setGridless(id, gridless, error))
    return fail(std::move(error));
  if (gridless && measurements_.line && measurements_.line->scene == id)
    clearSharedMeasureLine();
  ++sceneRevision_;
  error_.clear();
  ++revision_;
  return true;
}

bool Session::setMainScene(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can choose the main scene.");
  std::string error;
  if (!sceneLibrary_.setMainScene(id, error))
    return fail(std::move(error));
  ++sceneRevision_;
  error_.clear();
  ++revision_;
  return true;
}

const Scene *Session::activeScene() const {
  const auto &list = scenes();
  const auto scene =
      std::find_if(list.begin(), list.end(),
                   [&](const Scene &s) { return s.id == activeScene_; });
  return scene == list.end() ? nullptr : &*scene;
}

bool Session::selectScene(uint32_t id) {
  if (mode_ != Mode::DM)
    return fail("Only the DM can select the current scene.");
  const auto &list = scenes();
  if (!id || std::none_of(list.begin(), list.end(),
                          [id](const Scene &s) { return s.id == id; }))
    return fail("Choose an existing campaign scene.");
  if (activeScene_ != id) {
    activeScene_ = id;
    clearSharedMeasureLine();
    ++sceneRevision_;
  }
  error_.clear();
  ++revision_;
  return true;
}

bool Session::startServer() {
  if (mode_ != Mode::DM)
    return fail("Only the DM can start the server.");
  if (connection_ == Connection::Hosting)
    return true;
  if (campaign_ && !refreshAssets())
    return false;
  ENetAddress address{};
  address.host = ENET_HOST_ANY;
  address.port = port_;
  host_ = enet_host_create(&address, MaxPlayers, 1, 0, 0);
  if (!host_)
    return fail("Could not bind server port. Choose an available port.");
  host_->maximumPacketSize =
      net::Packet::headerSize + net::Packet::maxPayloadSize;
  host_->maximumWaitingData = 2 * 1024 * 1024;
  port_ = host_->address.port;
  connection_ = Connection::Hosting;
  error_.clear();
  appendLog("Server listening on port " + std::to_string(port_) + ".");
  return true;
}

bool Session::stopServer() {
  if (mode_ != Mode::DM)
    return fail("Only the DM can stop the server.");
  if (connection_ != Connection::Hosting)
    return true;
  closeTransport(ServerStopped);
  players_ = {{0, name_}};
  error_.clear();
  appendLog("Server stopped. All players have been disconnected.");
  return true;
}

bool Session::kickPlayer(uint64_t playerId) {
  if (mode_ != Mode::DM || connection_ != Connection::Hosting)
    return fail("Only the hosting GM can kick a player.");
  if (playerId == 0)
    return fail("The GM cannot be kicked from the session.");
  const auto player =
      std::find_if(players_.begin(), players_.end(),
                   [&](const auto &p) { return p.id == playerId; });
  const auto peer = peers_.find(playerId);
  if (player == players_.end() || peer == peers_.end())
    return fail("That player is no longer online.");
  if (!send(peer->second,
            Reject{"You were kicked from the session by the GM."}))
    return fail("Could not disconnect that player. Try again.");
  ENetPeer *connection = peer->second;
  enet_peer_disconnect_later(connection, 0);
  removePeer(connection);
  enet_host_flush(host_);
  error_.clear();
  return true;
}
bool Session::join(std::string_view name, std::string_view endpoint,
                   const std::filesystem::path &clientRoot) {
  const auto cleanedName = trim(name);
  if (!validName(cleanedName))
    return fail("Name: use 1-32 printable ASCII characters.");
  if (folded(cleanedName) == "dm")
    return fail("The name DM is reserved for the host.");
  const auto address = parseEndpoint(trim(endpoint));
  if (!address)
    return fail("Enter an IPv4 address and port, e.g. 127.0.0.1:20912.");
  closeTransport();
  clientRoot_ = clientRoot;
  serverAddress_ = address->ip + ":" + std::to_string(address->port);
  mode_ = Mode::Player;
  music_ = {};
  musicTracks_.clear();
  musicStarted_ = std::chrono::steady_clock::now();
  chatHistory_.clear();
  campaign_.reset();
  sceneLibrary_.clear();
  characters_.clear();
  tokens_.clear();
  items_.clear();
  remoteItems_.clear();
  ++itemRevision_;
  publishedTokens_.reset();
  remoteCharacters_ = {};
  ++characterRevision_;
  remoteScenes_.clear();
  activeScene_ = 0;
  ++sceneRevision_;
  name_ = cleanedName;
  players_.clear();
  chat_.clear();
  recentDice_.clear();
  playerId_ = 0;
  error_.clear();
  host_ = enet_host_create(nullptr, 1, 1, 0, 0);
  if (!host_)
    return fail("Could not create the network client.");
  host_->maximumPacketSize =
      net::Packet::headerSize + net::Packet::maxPayloadSize;
  host_->maximumWaitingData = 2 * 1024 * 1024;
  ENetAddress destination{};
  destination.port = address->port;
  if (enet_address_set_host_ip(&destination, address->ip.c_str()) == 0)
    server_ = enet_host_connect(host_, &destination, 1, 0);
  if (!server_) {
    closeTransport();
    return fail("Could not connect to the campaign server.");
  }
  // Bound dead-peer detection as well as the initial login deadline.
  enet_peer_timeout(server_, 8, 3000, 6000);
  connection_ = Connection::Connecting;
  connectStarted_ = std::chrono::steady_clock::now();
  ++revision_;
  return true;
}

void Session::cancelJoin() {
  closeTransport();
  music_ = {};
  musicTracks_.clear();
  chatHistory_.clear();
  mode_ = Mode::None;
  campaign_.reset();
  sceneLibrary_.clear();
  characters_.clear();
  tokens_.clear();
  items_.clear();
  remoteItems_.clear();
  ++itemRevision_;
  publishedTokens_.reset();
  remoteCharacters_ = {};
  ++characterRevision_;
  remoteScenes_.clear();
  activeScene_ = 0;
  ++sceneRevision_;
  playerId_ = 0;
  name_.clear();
  players_.clear();
  chat_.clear();
  recentDice_.clear();
  error_.clear();
  ++revision_;
}

void Session::publishRoster() {
  broadcast(Roster{players_});
  ++revision_;
}

void Session::removePeer(ENetPeer *peer) {
  const auto id = sessions_.session(peer);
  if (!id)
    return;
  sessions_.disconnect(peer);
  peers_.erase(*id);
  pending_.erase(*id);
  assetSenders_.erase(*id);
  const auto count = players_.size();
  std::erase_if(players_, [&](const auto &player) { return player.id == *id; });
  if (players_.size() != count)
    publishRoster();
}

void Session::appendChat(ChatMessage message) {
  if (mode_ == Mode::DM) {
    std::string error;
    if (!chatHistory_.append(message, error))
      fail(std::move(error));
  }
  if (message.kind == ChatKind::Roll) {
    ++rollCount_;
    size_t result = 0;
    for (const auto &term : message.dice) {
      if (auto index = animatedDiceIndex(term.sides))
        animatedRollCounts_[*index] += term.count;
      for (unsigned i = 0; i < term.count; ++i, ++result) {
        if (!animatedDiceIndex(term.sides))
          continue;
        const auto value =
            result < message.results.size() ? message.results[result] : 0;
        recentDice_.push_back(
            {++dieSequence_, term.sides, static_cast<uint16_t>(value)});
        if (recentDice_.size() > MaxRecentDice)
          recentDice_.pop_front();
      }
    }
  }
  appendEntry({std::move(message.sender), std::move(message.text), message.kind,
               std::move(message.dice), std::move(message.results)});
}

void Session::appendLog(std::string_view text) {
  appendEntry({{0, "Server"}, text, ChatKind::System});
}

void Session::appendEntry(ChatEntry entry) {
  chat_.push_back(std::move(entry));
  if (chat_.size() > MaxChatHistory)
    chat_.pop_front();
  ++revision_;
}

bool Session::sendChat(std::string_view text) {
  const auto cleaned = trim(text);
  if (!net::validField(cleaned, 256, net::TextEncoding::Utf8))
    return fail(
        "Message: use valid UTF-8 text (1-256 bytes, no control characters).");
  if (!inCampaign())
    return fail("Join a campaign before sending messages.");
  if (auto error = ChatCommands::validate(cleaned))
    return fail(std::move(*error));
  if (mode_ == Mode::DM) {
    if (!serverEvents_.enqueue<ChatSubmit>(0, {cleaned}))
      return fail("Chat queue is full.");
  } else if (!send(server_, ChatSubmit{cleaned}))
    return fail("Could not send the message.");
  error_.clear();
  ++revision_;
  return true;
}

void Session::handleServerEvents() {
  serverEvents_.drain();
  for (const auto &item : serverEvents_.buffer<Join>()) {
    const auto peer = peers_.find(item.sessionId);
    if (peer == peers_.end())
      continue;
    if (std::any_of(players_.begin(), players_.end(),
                    [&](const auto &p) { return p.id == item.sessionId; }))
      continue; // A logged-in peer cannot rename or allocate another player.
    const auto name = item.event.name.view();
    const bool duplicate =
        std::any_of(players_.begin(), players_.end(), [&](const auto &p) {
          return folded(p.name.view()) == folded(name);
        });
    const bool reserved = folded(name) == "dm";
    if (!validName(name) || duplicate || reserved ||
        players_.size() >= MaxPlayers + 1) {
      send(peer->second,
           Reject{duplicate  ? "That name is already in use."
                  : reserved ? "The name DM is reserved for the host."
                             : "Invalid name or campaign is full."});
      auto *rejected = peer->second;
      enet_peer_disconnect_later(rejected, 0);
      removePeer(rejected);
      continue;
    }
    if (!ensureCharacter(name)) {
      send(peer->second, Reject{"Could not prepare character sheet."});
      auto *rejected = peer->second;
      enet_peer_disconnect_later(rejected, 0);
      removePeer(rejected);
      continue;
    }
    // Publish any newly created assignment to existing clients as well.
    publishCharacters();
    if (!send(peer->second,
              Welcome{item.sessionId, campaign_ ? campaign_->name : ""}) ||
        !send(peer->second, chatHistory_.snapshot()) ||
        !send(peer->second,
              CharactersSync{encodePlayers(characters_.data())}) ||
        !send(peer->second,
              TokensSync{tokenRevision_, tokens_.tokens(), tokens_.dmIcon(),
                         tokens_.visibility()}) ||
        !send(peer->second, ItemsSync{itemRevision_, items_.items()}) ||
        !send(peer->second, musicSnapshot()) ||
        !send(peer->second, measurements_)) {
      enet_peer_disconnect_now(peer->second, 0);
      removePeer(peer->second);
      continue;
    }
    pending_.erase(item.sessionId);
    players_.push_back({item.sessionId, item.event.name});
    if (assetCatalog_)
      assetSenders_.emplace(item.sessionId,
                            PeerAssets{assetGeneration_,
                                       std::make_unique<AssetSender>(
                                           assetCatalog_, assetGeneration_),
                                       std::chrono::steady_clock::now()});
    publishRoster();
  }
  for (const auto &item : serverEvents_.buffer<AssetSync>()) {
    auto transfer = assetSenders_.find(item.sessionId);
    if (transfer == assetSenders_.end())
      continue;
    std::string error;
    if (!transfer->second.sender->receive(item.event, error)) {
      auto peer = peers_.find(item.sessionId);
      if (peer != peers_.end()) {
        auto *badPeer = peer->second;
        send(badPeer, Reject{"Invalid campaign asset request."});
        enet_peer_disconnect_later(badPeer, 0);
        removePeer(badPeer);
      }
    } else {
      transfer->second.activity = std::chrono::steady_clock::now();
    }
  }
  for (const auto &item : serverEvents_.buffer<TokenSelect>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == item.sessionId; });
    if (player == players_.end() || !campaign_)
      continue;
    std::string error;
    if (tokens_.select(item.event.token, player->name.view(), error))
      publishTokens();
    else if (auto peer = peers_.find(item.sessionId); peer != peers_.end())
      send(peer->second,
           TokensSync{tokenRevision_, tokens_.tokens(), tokens_.dmIcon(),
                         tokens_.visibility()});
  }
  for (const auto &request : serverEvents_.buffer<ItemRequest>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == request.sessionId; });
    if (player == players_.end())
      continue;
    if (!commitItemRequest(request.event, player->name.view()))
      if (auto peer = peers_.find(request.sessionId); peer != peers_.end())
        send(peer->second, ItemsSync{itemRevision_, items_.items()});
  }
  for (const auto &item : serverEvents_.buffer<TokenMove>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == item.sessionId; });
    if (player == players_.end() || !campaign_)
      continue;
    const auto &move = item.event;
    std::string error;
    if (!commitTokenMove(move.token, move.scene, {float(move.x), float(move.y)},
                         error, player->name.view())) {
      if (auto peer = peers_.find(item.sessionId); peer != peers_.end())
        send(peer->second,
             TokensSync{tokenRevision_, tokens_.tokens(), tokens_.dmIcon(),
                         tokens_.visibility()});
    }
  }
  for (const auto &item : serverEvents_.buffer<CharacterValueSubmit>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == item.sessionId; });
    if (player == players_.end() || !campaign_)
      continue;
    std::string error;
    if (characters_.setValue(player->name.view(), item.event.sheet,
                             item.event.field, item.event.value, error)) {
      if (!syncPlayerEntities())
        error = error_;
      publishCharacters();
    } else if (auto peer = peers_.find(item.sessionId); peer != peers_.end())
      send(peer->second, CharactersSync{encodePlayers(characters_.data())});
  }
  for (const auto &item : serverEvents_.buffer<CharacterSaveSubmit>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == item.sessionId; });
    if (player == players_.end() || !campaign_)
      continue;
    std::string error;
    if (characters_.setValues(player->name.view(), item.event.sheet,
                              item.event.values, error)) {
      if (!syncPlayerEntities())
        error = error_;
      publishCharacters();
    }
    if (auto peer = peers_.find(item.sessionId); peer != peers_.end())
      send(peer->second, CharacterSaved{item.event.request, error});
  }
  for (const auto &item : serverEvents_.buffer<ChatSubmit>()) {
    const auto player =
        std::find_if(players_.begin(), players_.end(),
                     [&](const auto &p) { return p.id == item.sessionId; });
    if (player == players_.end())
      continue; // No chat before login.
    const auto text = trim(item.event.text.view());
    if (!net::validField(text, 256, net::TextEncoding::Utf8))
      continue;
    const auto result = commands_.execute(text);
    if (!result.success) {
      // Revalidate on the host too: a modified client can bypass sendChat.
      // Command errors are private and never reject an established login.
      if (item.sessionId == 0)
        appendLog(result.text);
      else if (auto peer = peers_.find(item.sessionId); peer != peers_.end())
        send(peer->second,
             ChatMessage{{0, "Server"}, result.text, ChatKind::System});
      continue;
    }
    ChatMessage message{*player, result.text,
                        result.dice.empty() ? ChatKind::Player : ChatKind::Roll,
                        result.dice, result.results};
    appendChat(message);
    broadcast(message);
  }
}

void Session::handleClientEvents() {
  clientEvents_.drain();
  for (const auto &item : clientEvents_.buffer<Reject>()) {
    fail(std::string(item.event.reason.view()));
    closeTransport();
    return;
  }
  for (const auto &item : clientEvents_.buffer<Welcome>()) {
    if (connection_ != Connection::Connecting)
      continue;
    playerId_ = item.event.id;
    if (!item.event.campaign.view().empty()) {
      auto created = createClientCampaignFiles(item.event.campaign.view(),
                                               serverAddress_, clientRoot_);
      if (!created) {
        fail(std::move(created.error));
        closeTransport();
        playerId_ = 0;
        return;
      }
      campaign_ = std::move(created.campaign);
      assetReceiver_ = std::make_unique<AssetReceiver>(campaign_->directory);
      assetActivity_ = std::chrono::steady_clock::now();
      connection_ = Connection::Synchronizing;
    } else {
      connection_ = Connection::Joined;
    }
    ++revision_;
  }
  if (connection_ != Connection::Joined &&
      connection_ != Connection::Synchronizing)
    return;
  for (const auto &event : clientEvents_.buffer<ItemsSync>()) {
    if (event.event.revision <= receivedItemRevision_)
      continue;
    remoteItems_ = event.event.items;
    receivedItemRevision_ = event.event.revision;
    receivedItems_ = true;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<TokensSync>()) {
    if (item.event.revision <= receivedTokenRevision_)
      continue;
    receivedTokenRevision_ = item.event.revision;
    auto updated = item.event.tokens;
    for (auto &token : updated)
      if (!item.event.visibility.health) {
        const auto previous = std::find_if(
            remoteTokens_.begin(), remoteTokens_.end(),
            [&](const auto &old) { return old.id == token.id; });
        if (previous != remoteTokens_.end()) {
          token.maxHealth = previous->maxHealth;
          token.health = previous->health;
        }
      }
    remoteTokens_ = std::move(updated);
    remoteDmIcon_ = item.event.dmIcon;
    remoteTokenVisibility_ = item.event.visibility;
    receivedTokens_ = true;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<MusicState>()) {
    if (item.event.revision <= music_.revision)
      continue;
    music_ = item.event;
    musicStarted_ = std::chrono::steady_clock::now();
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<RollRequest>()) {
    if (item.event.revision <= rollRequest_.revision)
      continue;
    rollRequest_ = item.event;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<Measurements>()) {
    if (item.event.revision <= measurements_.revision)
      continue;
    measurements_ = item.event;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<CharactersSync>()) {
    std::string error;
    auto data = decodePlayers(item.event.json, error);
    if (!data) {
      fail(error);
      closeTransport();
      return;
    }
    remoteCharacters_ = std::move(*data);
    ++characterRevision_;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<CharacterSaved>()) {
    if (item.event.request != pendingCharacterSave_)
      continue;
    pendingCharacterSave_ = 0;
    characterSaveSucceeded_ = item.event.error.empty();
    if (!characterSaveSucceeded_)
      fail(item.event.error);
    else
      error_.clear();
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<AssetSync>()) {
    if (!assetReceiver_)
      continue;
    std::vector<AssetSync> responses;
    std::string error;
    if (!assetReceiver_->receive(item.event, responses, error)) {
      fail(std::move(error));
      closeTransport();
      players_.clear();
      playerId_ = 0;
      return;
    }
    for (const auto &response : responses) {
      if (!send(server_, response)) {
        fail("Could not request campaign assets.");
        closeTransport();
        players_.clear();
        playerId_ = 0;
        return;
      }
    }
    assetActivity_ = std::chrono::steady_clock::now();
    if (item.event.kind == AssetSyncKind::Complete)
      ++assetRevision_;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<SceneSync>()) {
    if (!campaign_ || !sceneReceiver_.receive(item.event)) {
      fail("Invalid campaign scene state from the server.");
      closeTransport();
      return;
    }
    if (auto state = sceneReceiver_.take())
      pendingScenes_ = std::move(state);
  }
  // Snapshots are sent only after the host receives the asset ACK. Typed queues
  // may process a later asset Begin first, so wait for that transfer too.
  if (pendingScenes_ && (!assetReceiver_ || assetReceiver_->complete())) {
    remoteScenes_ = std::move(pendingScenes_->scenes);
    activeScene_ = pendingScenes_->active;
    pendingScenes_.reset();
    receivedScenes_ = true;
    ++revision_;
  }
  if (connection_ == Connection::Synchronizing && receivedScenes_ &&
      receivedTokens_ && receivedItems_ && assetReceiver_ &&
      assetReceiver_->complete()) {
    connection_ = Connection::Joined;
    ++revision_;
  }
  for (const auto &item : clientEvents_.buffer<Roster>()) {
    players_ = item.event.players;
    ++revision_;
  }
  // Process the login snapshot before live chat, even when both packets were
  // received in one poll. Historical rolls never trigger sound/animations.
  for (const auto &item : clientEvents_.buffer<ChatHistorySnapshot>()) {
    if (receivedChatHistory_) {
      fail("Unexpected repeated campaign chat history.");
      closeTransport();
      return;
    }
    receivedChatHistory_ = true;
    for (const auto &message : item.event.messages)
      appendEntry({message.sender, message.text, message.kind, message.dice,
                   message.results});
  }
  for (const auto &item : clientEvents_.buffer<ChatMessage>())
    appendChat(item.event);
}

std::span<const CampaignAsset> Session::assetFiles() const {
  if (mode_ == Mode::DM && assetCatalog_)
    return assetCatalog_->files;
  if (mode_ == Mode::Player && assetReceiver_ && assetReceiver_->complete())
    return assetReceiver_->files();
  return {};
}

std::optional<std::string>
Session::importPdf(const std::filesystem::path &source) {
  if (mode_ != Mode::DM || !campaign_) {
    fail("Only the DM can add PDFs to a stored campaign.");
    return {};
  }
  auto imported = importCampaignPdf(*campaign_, source, error_);
  if (!imported) {
    ++revision_;
    return {};
  }
  if (!refreshAssets())
    return {};
  error_.clear();
  ++revision_;
  return imported;
}

bool Session::refreshAssets(bool force) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only a stored DM campaign can publish assets.");
  std::string error;
  if (!force && assetCatalog_) {
    const bool changed = campaignAssetsChanged(*assetCatalog_, error);
    if (!error.empty())
      return fail(std::move(error));
    if (!changed)
      return true;
  }
  auto catalog = scanCampaignAssets(*campaign_, error);
  nextAssetScan_ = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  if (!catalog)
    return fail(std::move(error));
  if (!assetCatalog_ || assetCatalog_->files != catalog->files) {
    ++assetGeneration_;
    ++assetRevision_;
    musicTracks_ = campaignMusic(*campaign_, catalog->files);
    if (!music_.track.empty() &&
        std::none_of(
            musicTracks_.begin(), musicTracks_.end(),
            [&](const auto &track) { return track.path == music_.track; })) {
      music_.track.clear();
      music_.duration = music_.position = 0;
      music_.playback = MusicPlayback::Stopped;
      publishMusic();
    }
  }
  assetCatalog_ = std::move(catalog);
  return true;
}

void Session::pumpAssetTransfers() {
  const auto now = std::chrono::steady_clock::now();
  std::vector<ENetPeer *> failed;
  for (auto &[id, transfer] : assetSenders_) {
    auto peer = peers_.find(id);
    if (peer == peers_.end())
      continue;
    if (transfer.scenes.empty() && transfer.sender->done() &&
        transfer.generation != assetGeneration_) {
      transfer.generation = assetGeneration_;
      transfer.sender =
          std::make_unique<AssetSender>(assetCatalog_, assetGeneration_);
      transfer.activity = now;
    }
    if (!transfer.sender->done() &&
        now - transfer.activity > std::chrono::seconds(30)) {
      send(peer->second, Reject{"Campaign asset synchronization timed out."});
      failed.push_back(peer->second);
      continue;
    }
    if (transfer.sender->done() && transfer.generation == assetGeneration_ &&
        transfer.scenes.empty() && transfer.sceneRevision != sceneRevision_) {
      transfer.sceneRevision = sceneRevision_;
      transfer.scenes.push_back({SceneSyncKind::Begin, sceneRevision_,
                                 activeScene_,
                                 static_cast<uint32_t>(scenes().size())});
      for (const auto &scene : scenes())
        transfer.scenes.push_back(
            {SceneSyncKind::Entry, sceneRevision_, 0, 0, scene});
      transfer.scenes.push_back({SceneSyncKind::End, sceneRevision_});
    }
    // Bound both work per frame and ENet's unacknowledged reliable-data queue.
    for (int packet = 0;
         packet < 4 && queuedReliableBytes(peer->second) < 256 * 1024;
         ++packet) {
      if (!transfer.scenes.empty()) {
        if (!send(peer->second, transfer.scenes.front())) {
          failed.push_back(peer->second);
          break;
        }
        transfer.scenes.pop_front();
        continue;
      }
      std::string error;
      auto event = transfer.sender->next(error);
      if (!error.empty() || (event && !send(peer->second, *event))) {
        send(peer->second,
             Reject{
                 "Could not synchronize campaign assets. Reconnect to retry."});
        failed.push_back(peer->second);
        break;
      }
      if (!event)
        break;
      transfer.activity = now;
    }
  }
  for (auto *peer : failed) {
    enet_peer_disconnect_later(peer, 0);
    removePeer(peer);
  }
}

void Session::poll() {
  if (mode_ == Mode::DM)
    updateMusic();
  if (!host_) {
    if (mode_ == Mode::DM)
      handleServerEvents();
    return;
  }
  ENetEvent event{};
  bool disconnected = false;
  for (int i = 0; i < 128; ++i) {
    const auto count = enet_host_service(host_, &event, 0);
    if (count < 0) {
      fail("Network service failed.");
      disconnected = true;
      break;
    }
    if (!count)
      break;
    if (event.type == ENET_EVENT_TYPE_CONNECT) {
      auto id = sessions_.connect(event.peer);
      if (mode_ == Mode::DM) {
        peers_[id] = event.peer;
        pending_[id] = std::chrono::steady_clock::now();
        enet_peer_timeout(event.peer, 8, 3000, 6000);
      } else if (!send(event.peer, Join{name_})) {
        fail("Could not submit login.");
        disconnected = true;
      }
    } else if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
      if (mode_ == Mode::DM)
        removePeer(event.peer);
      else {
        if (event.data == ServerStopped)
          fail("The DM stopped the server. Log in again when it restarts.");
        disconnected = true;
      }
    } else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
      if (mode_ == Mode::DM) {
        const auto id = sessions_.session(event.peer);
        auto packet =
            net::Packet::view({event.packet->data, event.packet->dataLength});
        if (id && packet) {
          const bool loggedIn =
              std::any_of(players_.begin(), players_.end(),
                          [&](const auto &player) { return player.id == *id; });
          // Gate at receipt: typed buffers are processed by type, so checking
          // only in the handler could accept chat pipelined before login.
          if ((packet->type() != net::EventType::VTT_CHAT_SUBMIT &&
               packet->type() != net::EventType::VTT_ASSET_SYNC &&
               packet->type() != net::EventType::VTT_CHARACTER_VALUE &&
               packet->type() != net::EventType::VTT_CHARACTER_SAVE) ||
              loggedIn)
            serverEvents_.route(*packet, *id);
        }
      } else {
        const auto result = net::receivePacket(event, sessions_, clientEvents_);
        if (result == net::RouteResult::malformed ||
            result == net::RouteResult::overflow) {
          fail("Invalid or excessive data from the campaign server.");
          disconnected = true;
        }
      }
      enet_packet_destroy(event.packet);
    }
  }
  if (mode_ == Mode::DM)
    handleServerEvents();
  else
    handleClientEvents();
  if (!host_)
    return;
  const auto now = std::chrono::steady_clock::now();
  if (mode_ == Mode::DM) {
    if (disconnected) {
      closeTransport();
      players_ = {{0, name_}};
      ++revision_;
      return;
    }
    std::vector<ENetPeer *> expired;
    for (const auto &[id, started] : pending_)
      if (now - started > std::chrono::seconds(6))
        expired.push_back(peers_.at(id));
    for (auto *peer : expired) {
      enet_peer_disconnect_now(peer, 0);
      removePeer(peer);
    }
    if (campaign_ && now >= nextAssetScan_) {
      std::string error;
      nextAssetScan_ = now + std::chrono::seconds(2);
      if (!assetCatalog_ || campaignAssetsChanged(*assetCatalog_, error)) {
        if (error.empty())
          refreshAssets();
        else
          fail(std::move(error));
      }
    }
    pumpAssetTransfers();
  } else if (disconnected ||
             (connection_ == Connection::Connecting &&
              now - connectStarted_ > std::chrono::seconds(6)) ||
             ((syncingAssets() || connection_ == Connection::Synchronizing) &&
              now - assetActivity_ > std::chrono::seconds(30))) {
    if (error_.empty())
      fail(disconnected ? "Disconnected from the campaign server."
                        : "Connection or asset synchronization timed out. "
                          "Check the server.");
    closeTransport();
    players_.clear();
    playerId_ = 0;
    ++revision_;
    return;
  }
  enet_host_flush(host_);
}
} // namespace vtt
