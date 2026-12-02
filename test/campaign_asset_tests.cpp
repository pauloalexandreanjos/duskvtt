#include "asset_sync.hpp"
#include "vtt_session.hpp"
#include "campaign_library.hpp"
#include "pdf_document.hpp"
#include "pdf_fixture.hpp"
#include <gtest/gtest.h>

#include <chrono>
#include <deque>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace vtt;
using namespace std::chrono_literals;

class CampaignAssets : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    for (int i = 0; i < 32; ++i) {
      auto path = fs::temp_directory_path() /
                  ("duskvtt-assets-test-" + std::to_string(stamp) + "-" +
                   std::to_string(i));
      if (fs::create_directory(path)) {
        root = path;
        break;
      }
    }
    ASSERT_FALSE(root.empty());
  }
  void TearDown() override {
    if (!root.empty()) {
      std::error_code ec;
      fs::remove_all(root, ec);
    }
    enet_deinitialize();
  }
  static void write(const fs::path &path, std::string_view data) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), data.size());
    ASSERT_TRUE(file);
  }
  static std::string read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  }
  static std::string hex(const AssetDigest &digest) {
    std::ostringstream out;
    for (auto byte : digest)
      out << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte);
    return out.str();
  }
  std::shared_ptr<const AssetCatalog>
  catalog(std::string_view name = "Adventure") {
    std::string error;
    auto result = scanCampaignAssets({std::string(name), root / name}, error);
    EXPECT_NE(result, nullptr) << error;
    return result;
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done,
             std::chrono::milliseconds timeout = 4000ms) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do {
      for (auto *session : sessions)
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
  static std::string address(const Session &dm) {
    return "127.0.0.1:" + std::to_string(dm.port());
  }
  // Exercise the same codecs as the real network, including binary chunks.
  size_t transfer(const std::shared_ptr<const AssetCatalog> &source,
                  AssetReceiver &receiver, uint64_t generation = 1) {
    AssetSender sender(source, generation);
    net::EventParser parser;
    std::string error;
    size_t bytes = 0;
    for (size_t i = 0; i < 10000 && !sender.done(); ++i) {
      auto event = sender.next(error);
      EXPECT_TRUE(error.empty()) << error;
      if (!event) {
        ADD_FAILURE() << "Transfer stalled";
        break;
      }
      bytes += event->bytes.size();
      const auto packet = parser.serialize(*event);
      EXPECT_TRUE(packet);
      if (!packet)
        break;
      auto wire = *packet;
      auto decoded = parser.parse<AssetSync>(wire);
      EXPECT_TRUE(decoded);
      if (!decoded)
        break;
      std::vector<AssetSync> responses;
      if (!receiver.receive(*decoded, responses, error)) {
        ADD_FAILURE() << error;
        break;
      }
      for (const auto &response : responses) {
        EXPECT_TRUE(sender.receive(response, error)) << error;
      }
    }
    EXPECT_TRUE(sender.done());
    EXPECT_TRUE(receiver.complete());
    return bytes;
  }
};

TEST_F(CampaignAssets, ClientFolderUsesSuffixAndReusesOnlyItsOwnServerCache) {
  auto dm = createCampaignFiles("Ação Épica", DefaultPort, root);
  ASSERT_TRUE(dm) << dm.error;
  const auto original = read(dm.campaign->directory / "campaign.json");
  auto client =
      createClientCampaignFiles("Ação Épica", "127.0.0.1:20912", root);
  ASSERT_TRUE(client) << client.error;
  EXPECT_EQ(client.campaign->directory, root / fs::path(u8"Ação Épica-client"));
  EXPECT_EQ(client.campaign->name, "Ação Épica");
  EXPECT_TRUE(fs::is_directory(client.campaign->directory / "assets"));
  EXPECT_NE(read(client.campaign->directory / "campaign.json")
                .find("\"client\": true"),
            std::string::npos);
  write(client.campaign->directory / "assets/map.bin", "keep cached asset");
  auto repeated =
      createClientCampaignFiles("Ação Épica", "127.0.0.1:20912", root);
  ASSERT_TRUE(repeated) << repeated.error;
  EXPECT_EQ(read(repeated.campaign->directory / "assets/map.bin"),
            "keep cached asset");
  EXPECT_FALSE(
      createClientCampaignFiles("Ação Épica", "127.0.0.2:20912", root));
  EXPECT_EQ(read(dm.campaign->directory / "campaign.json"), original);
}

TEST_F(CampaignAssets, ClientFolderRejectsTraversalUnownedPathsAndSymlinks) {
  EXPECT_FALSE(createClientCampaignFiles("../Escape", "127.0.0.1:20912", root));
  EXPECT_TRUE(fs::is_empty(root));
  write(root / "Adventure-client" / "keep.txt", "user file");
  EXPECT_FALSE(createClientCampaignFiles("Adventure", "127.0.0.1:20912", root));
  EXPECT_EQ(read(root / "Adventure-client" / "keep.txt"), "user file");
  fs::create_directory(root / "Target");
  fs::create_directory_symlink(root / "Target", root / "Linked-client");
  EXPECT_FALSE(createClientCampaignFiles("Linked", "127.0.0.1:20912", root));
  auto owned = createClientCampaignFiles("Owned", "127.0.0.1:20912", root);
  ASSERT_TRUE(owned);
  fs::remove(owned.campaign->directory / "assets");
  fs::create_directory_symlink(root / "Target",
                               owned.campaign->directory / "assets");
  EXPECT_FALSE(createClientCampaignFiles("Owned", "127.0.0.1:20912", root));
  EXPECT_TRUE(fs::is_empty(root / "Target"));
}

TEST_F(CampaignAssets, AssetPathsStayInsideAssetsAndNeverFollowLinks) {
  fs::create_directory(root / "assets");
  for (auto path : {"", "/tmp/a", "../a", "a/../b", "a/./b", "a//b", "a/",
                    "a\\b", "C:/x", "a:b", "a\nfile", "a.", "a /b"}) {
    SCOPED_TRACE(path);
    EXPECT_FALSE(validAssetPath(path));
  }
  EXPECT_TRUE(validAssetPath("maps/Ação Épica.jpg"));
  std::string error;
  auto path =
      checkedAssetPath(root / "assets", "maps/nested/scene.bin", true, error);
  ASSERT_TRUE(path) << error;
  EXPECT_EQ(*path, root / "assets/maps/nested/scene.bin");
  fs::create_directory(root / "outside");
  fs::create_directory_symlink(root / "outside", root / "assets/link");
  EXPECT_FALSE(
      checkedAssetPath(root / "assets", "link/escape.bin", true, error));
  EXPECT_TRUE(fs::is_empty(root / "outside"));
}

TEST_F(CampaignAssets, Sha256MatchesStandardVectorsAcrossBlockBoundaries) {
  const std::vector<std::pair<std::string, std::string>> vectors{
      {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {"abc",
       "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
      {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
       "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
      {std::string(1000000, 'a'),
       "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"}};
  for (const auto &[text, expected] : vectors) {
    write(root / "hash.bin", text);
    std::string error;
    auto digest = digestAsset(root / "hash.bin", error);
    ASSERT_TRUE(digest) << error;
    EXPECT_EQ(hex(*digest), expected);
  }
}

TEST_F(CampaignAssets, CatalogIncludesOnlySharedAssetsAndDetectsFileChanges) {
  auto dm = createCampaignFiles("Adventure", DefaultPort, root);
  ASSERT_TRUE(dm);
  write(root / "Adventure/private-notes.txt", "secret");
  write(root / "Adventure/assets/maps/ação.bin", std::string("a\0b", 3));
  write(root / "Adventure/assets/empty.bin", "");
  auto first = catalog();
  ASSERT_NE(first, nullptr);
  ASSERT_EQ(first->files.size(), 2);
  EXPECT_EQ(first->files[0].path, "empty.bin");
  EXPECT_EQ(first->files[1].path, "maps/ação.bin");
  EXPECT_EQ(first->files[1].size, 3);
  std::string error;
  EXPECT_FALSE(campaignAssetsChanged(*first, error));
  write(root / "Adventure/private-notes.txt", "changed private notes");
  EXPECT_FALSE(campaignAssetsChanged(*first, error));
  write(root / "Adventure/assets/new.bin", "new");
  EXPECT_TRUE(campaignAssetsChanged(*first, error));
  auto second = catalog();
  ASSERT_NE(second, nullptr);
  EXPECT_FALSE(campaignAssetsChanged(*second, error));
  write(root / "Adventure/assets/new.bin", "different size");
  EXPECT_TRUE(campaignAssetsChanged(*second, error));
}

TEST_F(CampaignAssets, CatalogRejectsSymlinksAndOversizedFiles) {
  auto dm = createCampaignFiles("Adventure", DefaultPort, root);
  ASSERT_TRUE(dm);
  write(root / "private.txt", "private data");
  fs::create_symlink(root / "private.txt",
                     root / "Adventure/assets/private-link");
  std::string error;
  EXPECT_FALSE(scanCampaignAssets(*dm.campaign, error));
  fs::remove(root / "Adventure/assets/private-link");
  fs::create_directory_symlink(root, root / "Adventure/assets/directory-link");
  EXPECT_FALSE(scanCampaignAssets(*dm.campaign, error));
  fs::remove(root / "Adventure/assets/directory-link");
  write(root / "Adventure/assets/large", "");
  fs::resize_file(root / "Adventure/assets/large", MaxAssetBytes + 1);
  EXPECT_FALSE(scanCampaignAssets(*dm.campaign, error));
  EXPECT_FALSE(error.empty());
}

TEST_F(CampaignAssets, CodecRejectsMalformedUnboundedAndUnsafeTransfers) {
  net::EventParser parser;
  std::vector<AssetSync> events;
  for (auto kind :
       {AssetSyncKind::Begin, AssetSyncKind::Entry, AssetSyncKind::ManifestEnd,
        AssetSyncKind::Need, AssetSyncKind::RequestsEnd,
        AssetSyncKind::FileBegin, AssetSyncKind::Chunk, AssetSyncKind::FileEnd,
        AssetSyncKind::Complete, AssetSyncKind::Ack}) {
    AssetSync event{kind, 42};
    if (kind == AssetSyncKind::Entry)
      event.asset = {"maps/map.bin", 10, {}};
    if (kind == AssetSyncKind::Chunk)
      event.bytes = {0, 1, 255, 2};
    auto packet = parser.serialize(event);
    ASSERT_TRUE(packet);
    auto decoded = parser.parse<AssetSync>(*packet);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(*decoded, event);
    ASSERT_TRUE(packet->writeU8(0));
    EXPECT_FALSE(parser.parse<AssetSync>(*packet));
    event.generation = 0;
    EXPECT_FALSE(parser.serialize(event));
  }
  EXPECT_FALSE(parser.serialize(
      AssetSync{AssetSyncKind::Begin, 1, MaxCampaignAssets + 1}));
  AssetSync unsafe{AssetSyncKind::Entry, 1, 0, {"../outside", 1, {}}};
  EXPECT_FALSE(parser.serialize(unsafe));
  unsafe.asset.path = "safe.bin";
  unsafe.asset.size = MaxAssetBytes + 1;
  EXPECT_FALSE(parser.serialize(unsafe));
  AssetSync chunk{AssetSyncKind::Chunk, 1};
  EXPECT_FALSE(parser.serialize(chunk));
  chunk.bytes.resize(AssetChunkBytes + 1);
  EXPECT_FALSE(parser.serialize(chunk));
  net::Packet bad(net::EventType::VTT_ASSET_SYNC);
  ASSERT_TRUE(bad.writeU8(255));
  ASSERT_TRUE(bad.writeU64(1));
  EXPECT_FALSE(parser.parse<AssetSync>(bad));
  net::Packet traversal(net::EventType::VTT_ASSET_SYNC);
  ASSERT_TRUE(traversal.writeU8(static_cast<uint8_t>(AssetSyncKind::Entry)));
  ASSERT_TRUE(traversal.writeU64(1));
  ASSERT_TRUE(traversal.writeU32(0));
  ASSERT_TRUE(
      net::writeField(traversal, "../outside", 512, net::TextEncoding::Utf8));
  ASSERT_TRUE(traversal.writeU64(0));
  ASSERT_TRUE(traversal.writeBytes(AssetDigest{}));
  EXPECT_FALSE(parser.parse<AssetSync>(traversal));
  auto welcome = parser.serialize(Welcome{5, "Ação Épica"});
  ASSERT_TRUE(welcome);
  auto decoded = parser.parse<Welcome>(*welcome);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->campaign.view(), "Ação Épica");
}

TEST_F(CampaignAssets,
       TransfersBinaryNestedAndEmptyFilesAndSkipsVerifiedCache) {
  ASSERT_TRUE(createCampaignFiles("Adventure", DefaultPort, root));
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  std::string binary(AssetChunkBytes * 3 + 93, '\0');
  for (size_t i = 0; i < binary.size(); ++i)
    binary[i] = static_cast<char>(i % 256);
  write(root / "Adventure/assets/maps/ação.bin", binary);
  write(root / "Adventure/assets/empty.bin", "");
  auto source = catalog();
  ASSERT_NE(source, nullptr);
  AssetReceiver receiver(client.campaign->directory);
  EXPECT_EQ(transfer(source, receiver), binary.size());
  EXPECT_EQ(read(client.campaign->directory / "assets/maps/ação.bin"), binary);
  EXPECT_TRUE(fs::exists(client.campaign->directory / "assets/empty.bin"));
  EXPECT_EQ(receiver.requestedBytes(), binary.size());
  EXPECT_EQ(receiver.receivedBytes(), binary.size());
  EXPECT_TRUE(fs::is_empty(client.campaign->directory / ".asset-sync"));
  auto modified =
      fs::last_write_time(client.campaign->directory / "assets/maps/ação.bin");
  EXPECT_EQ(transfer(source, receiver, 2), 0);
  EXPECT_EQ(
      fs::last_write_time(client.campaign->directory / "assets/maps/ação.bin"),
      modified);
  // Same-size corruption is detected by SHA-256 rather than size alone.
  write(client.campaign->directory / "assets/maps/ação.bin",
        std::string(binary.size(), 'x'));
  EXPECT_EQ(transfer(source, receiver, 3), binary.size());
  EXPECT_EQ(read(client.campaign->directory / "assets/maps/ação.bin"), binary);
}

TEST_F(CampaignAssets,
       RefreshReplacesChangedAssetsAndPrunesOnlyPreviouslyManagedFiles) {
  ASSERT_TRUE(createCampaignFiles("Adventure", DefaultPort, root));
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  write(root / "Adventure/assets/map.bin", "old map");
  write(root / "Adventure/assets/token.bin", "token");
  write(client.campaign->directory / "assets/local.txt", "leave alone");
  write(client.campaign->directory / "notes.txt", "player notes");
  AssetReceiver receiver(client.campaign->directory);
  EXPECT_EQ(transfer(catalog(), receiver), 12);
  write(root / "Adventure/assets/map.bin", "new map");
  fs::remove(root / "Adventure/assets/token.bin");
  write(root / "Adventure/assets/new.bin", "new");
  EXPECT_EQ(transfer(catalog(), receiver, 2), 10);
  EXPECT_EQ(read(client.campaign->directory / "assets/map.bin"), "new map");
  EXPECT_EQ(read(client.campaign->directory / "assets/new.bin"), "new");
  EXPECT_FALSE(fs::exists(client.campaign->directory / "assets/token.bin"));
  EXPECT_EQ(read(client.campaign->directory / "assets/local.txt"),
            "leave alone");
  EXPECT_EQ(read(client.campaign->directory / "notes.txt"), "player notes");
}

TEST_F(CampaignAssets, FailedChecksumAndCancellationPreserveLastGoodAsset) {
  ASSERT_TRUE(createCampaignFiles("Adventure", DefaultPort, root));
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  write(root / "Adventure/assets/map.bin", "new map");
  write(client.campaign->directory / "assets/map.bin", "old map");
  auto source = catalog();
  ASSERT_NE(source, nullptr);
  for (bool cancel : {true, false}) {
    auto receiver = std::make_unique<AssetReceiver>(client.campaign->directory);
    std::vector<AssetSync> responses;
    std::string error;
    ASSERT_TRUE(
        receiver->receive({AssetSyncKind::Begin, 1, 1}, responses, error));
    ASSERT_TRUE(receiver->receive(
        {AssetSyncKind::Entry, 1, 0, source->files[0]}, responses, error));
    ASSERT_TRUE(
        receiver->receive({AssetSyncKind::ManifestEnd, 1}, responses, error));
    ASSERT_TRUE(
        receiver->receive({AssetSyncKind::FileBegin, 1, 0}, responses, error));
    AssetSync data{AssetSyncKind::Chunk, 1, 0};
    data.bytes = {'b', 'a', 'd', ' ', 'm', 'a', 'p'};
    ASSERT_TRUE(receiver->receive(data, responses, error));
    if (!cancel) {
      EXPECT_FALSE(
          receiver->receive({AssetSyncKind::FileEnd, 1, 0}, responses, error));
      EXPECT_NE(error.find("checksum"), std::string::npos);
    }
    EXPECT_EQ(read(client.campaign->directory / "assets/map.bin"), "old map");
    receiver.reset();
    EXPECT_TRUE(fs::is_empty(client.campaign->directory / ".asset-sync"));
  }
}

TEST_F(CampaignAssets,
       TransferRejectsWrongGenerationOffsetsEarlyCompletionAndRequests) {
  ASSERT_TRUE(createCampaignFiles("Adventure", DefaultPort, root));
  write(root / "Adventure/assets/map.bin", "map");
  auto source = catalog();
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  AssetReceiver receiver(client.campaign->directory);
  std::vector<AssetSync> responses;
  std::string error;
  EXPECT_FALSE(receiver.receive({AssetSyncKind::Chunk, 1}, responses, error));
  ASSERT_TRUE(receiver.receive({AssetSyncKind::Begin, 1, 1}, responses, error));
  EXPECT_FALSE(
      receiver.receive({AssetSyncKind::ManifestEnd, 1}, responses, error));
  EXPECT_FALSE(receiver.receive({AssetSyncKind::Entry, 2, 0, source->files[0]},
                                responses, error));
  ASSERT_TRUE(receiver.receive({AssetSyncKind::Entry, 1, 0, source->files[0]},
                               responses, error));
  ASSERT_TRUE(
      receiver.receive({AssetSyncKind::ManifestEnd, 1}, responses, error));
  EXPECT_FALSE(
      receiver.receive({AssetSyncKind::Complete, 1}, responses, error));
  ASSERT_TRUE(
      receiver.receive({AssetSyncKind::FileBegin, 1, 0}, responses, error));
  AssetSync data{AssetSyncKind::Chunk, 1, 0};
  data.offset = 1;
  data.bytes = {'m', 'a', 'p'};
  EXPECT_FALSE(receiver.receive(data, responses, error));
  AssetSender sender(source, 1);
  EXPECT_FALSE(sender.receive({AssetSyncKind::Need, 1, 0}, error));
  while (sender.next(error)) {
  }
  EXPECT_FALSE(sender.receive({AssetSyncKind::Need, 1, 1}, error));
  ASSERT_TRUE(sender.receive({AssetSyncKind::Need, 1, 0}, error));
  EXPECT_FALSE(sender.receive({AssetSyncKind::Need, 1, 0}, error));
}

TEST_F(CampaignAssets, NetworkLoginCreatesClientFolderAndWaitsForCompleteSync) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  const std::string bytes(AssetChunkBytes * 20 + 1, 'a');
  write(root / "Adventure/assets/maps/board.bin", bytes);
  write(root / "Adventure/dm-secrets.txt", "secret");
  ASSERT_TRUE(dm.startServer()) << dm.error();
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  bool sawSync = false;
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    if (alice.connection() == Connection::Synchronizing) {
      sawSync = true;
      EXPECT_FALSE(alice.inCampaign());
    }
    return alice.connection() == Connection::Joined;
  })) << alice.error();
  EXPECT_TRUE(sawSync);
  ASSERT_TRUE(alice.campaign());
  EXPECT_EQ(alice.campaign()->directory, root / "Adventure-client");
  EXPECT_EQ(read(root / "Adventure-client/assets/maps/board.bin"), bytes);
  EXPECT_FALSE(fs::exists(root / "Adventure-client/dm-secrets.txt"));
  EXPECT_EQ(alice.syncedAssetBytes(), bytes.size());
  ASSERT_TRUE(alice.sendChat("ready"));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return !alice.chat().empty(); }));
  EXPECT_EQ(alice.chat().back().text.view(), "ready");
  ASSERT_TRUE(dm.stopServer());
  ASSERT_TRUE(until({&alice},
                    [&] { return alice.connection() == Connection::Offline; }));
  EXPECT_TRUE(fs::exists(root / "Adventure-client/assets/maps/board.bin"));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Joined; }));
  EXPECT_EQ(alice.requestedAssetBytes(), 0);
}

TEST_F(CampaignAssets,
       NetworkPublishesNewModifiedAndRemovedAssetsToTwoClients) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "Adventure/assets/map.bin", "old");
  ASSERT_TRUE(dm.startServer());
  fs::create_directory(root / "bob");
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(bob.join("Bob", address(dm), root / "bob"));
  ASSERT_TRUE(until({&dm, &alice, &bob},
                    [&] {
                      return alice.connection() == Connection::Joined &&
                             bob.connection() == Connection::Joined;
                    }))
      << alice.error() << bob.error();
  write(root / "Adventure/assets/map.bin", "updated map");
  write(root / "Adventure/assets/tokens/new.bin", "token");
  ASSERT_TRUE(dm.refreshAssets()) << dm.error();
  ASSERT_TRUE(until(
      {&dm, &alice, &bob},
      [&] {
        return read(root / "Adventure-client/assets/map.bin") ==
                   "updated map" &&
               read(root / "bob/Adventure-client/assets/map.bin") ==
                   "updated map" &&
               fs::exists(root / "Adventure-client/assets/tokens/new.bin") &&
               fs::exists(root /
                          "bob/Adventure-client/assets/tokens/new.bin") &&
               !alice.syncingAssets() && !bob.syncingAssets();
      }))
      << alice.error() << bob.error();
  fs::remove(root / "Adventure/assets/map.bin");
  ASSERT_TRUE(dm.refreshAssets());
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return !fs::exists(root / "Adventure-client/assets/map.bin") &&
           !fs::exists(root / "bob/Adventure-client/assets/map.bin");
  }));
  EXPECT_EQ(alice.connection(), Connection::Joined);
  EXPECT_EQ(bob.connection(), Connection::Joined);
}

TEST_F(CampaignAssets, CachedRefreshDetectsInventoryChangesAndExplicitRefreshStillVerifiesContent) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Cached", 0, root));
  const auto assets = dm.campaign()->directory / "assets";
  const auto first = assets / "first.bin", second = assets / "second.bin";
  write(first, "first");
  ASSERT_TRUE(dm.refreshAssets(false)) << dm.error();
  const auto revision = dm.assetRevision();
  ASSERT_EQ(dm.assetFiles().size(), 1);
  ASSERT_TRUE(dm.refreshAssets(false));
  EXPECT_EQ(dm.assetRevision(), revision);
  write(first, "different size");
  ASSERT_TRUE(dm.refreshAssets(false));
  EXPECT_GT(dm.assetRevision(), revision);
  EXPECT_EQ(dm.assetFiles().front().size, 14);
  write(second, "second");
  ASSERT_TRUE(dm.refreshAssets(false));
  ASSERT_EQ(dm.assetFiles().size(), 2);
  ASSERT_TRUE(fs::remove(first));
  ASSERT_TRUE(dm.refreshAssets(false));
  ASSERT_EQ(dm.assetFiles().size(), 1);
  const auto previous = dm.assetFiles().front().digest;
  const auto stamp = fs::last_write_time(second);
  write(second, "xxxxxx");
  fs::last_write_time(second, stamp);
  // A forced refresh remains available even if metadata was preserved.
  ASSERT_TRUE(dm.refreshAssets(false));
  EXPECT_EQ(dm.assetFiles().front().digest, previous);
  ASSERT_TRUE(dm.refreshAssets());
  EXPECT_NE(dm.assetFiles().front().digest, previous);
}

TEST_F(CampaignAssets, NetworkAutomaticallyDetectsAssetsAddedByTheDm) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Joined; }));
  write(root / "Adventure/assets/new-map.bin", "added while hosting");
  ASSERT_TRUE(until(
      {&dm, &alice},
      [&] {
        return read(root / "Adventure-client/assets/new-map.bin") ==
               "added while hosting";
      },
      5000ms))
      << alice.error() << dm.error();
}

TEST_F(CampaignAssets,
       NetworkFolderConflictFailsLoginWithoutOverwritingLocalFiles) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "Adventure-client/notes.txt", "user notes");
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Offline; }));
  EXPECT_FALSE(alice.error().empty());
  EXPECT_EQ(read(root / "Adventure-client/notes.txt"), "user notes");
  EXPECT_FALSE(fs::exists(root / "Adventure-client/campaign.json"));
  EXPECT_FALSE(alice.campaign());
}

TEST_F(CampaignAssets, ReceiverEnforcesInventoryCountTotalSizeAndUniquePaths) {
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  AssetReceiver receiver(client.campaign->directory);
  std::vector<AssetSync> responses;
  std::string error;
  EXPECT_FALSE(receiver.receive(
      {AssetSyncKind::Begin, 1, MaxCampaignAssets + 1}, responses, error));
  ASSERT_TRUE(receiver.receive({AssetSyncKind::Begin, 1, 5}, responses, error));
  for (uint32_t i = 0; i < 4; ++i) {
    ASSERT_TRUE(
        receiver.receive({AssetSyncKind::Entry,
                          1,
                          i,
                          {std::to_string(i) + ".bin", MaxAssetBytes, {}}},
                         responses, error));
  }
  EXPECT_FALSE(receiver.receive({AssetSyncKind::Entry, 1, 4, {"4.bin", 1, {}}},
                                responses, error));
  EXPECT_FALSE(receiver.receive({AssetSyncKind::Entry, 1, 4, {"3.bin", 0, {}}},
                                responses, error));
  EXPECT_FALSE(fs::exists(client.campaign->directory / "assets/0.bin"));
}

TEST_F(CampaignAssets, NetworkCancellationCleansPartialFilesAndCanRetry) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  std::string bytes(AssetChunkBytes * 100, 'n');
  write(root / "Adventure/assets/map.bin", bytes);
  ASSERT_TRUE(dm.startServer());
  auto client = createClientCampaignFiles("Adventure", address(dm), root);
  ASSERT_TRUE(client);
  write(client.campaign->directory / "assets/map.bin", "last good map");
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Synchronizing &&
           alice.syncedAssetBytes() > 0;
  })) << alice.error();
  alice.cancelJoin();
  EXPECT_EQ(alice.connection(), Connection::Offline);
  EXPECT_FALSE(alice.campaign());
  EXPECT_EQ(read(client.campaign->directory / "assets/map.bin"),
            "last good map");
  EXPECT_TRUE(fs::is_empty(client.campaign->directory / ".asset-sync"));
  ASSERT_TRUE(until({&dm}, [&] { return dm.players().size() == 1; }));
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Joined; }));
  EXPECT_EQ(read(client.campaign->directory / "assets/map.bin"), bytes);
}

TEST_F(CampaignAssets,
       TwoLocalClientsCanShareTheCampaignCacheWithoutPartialFileConflicts) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  const std::string bytes(AssetChunkBytes * 25 + 13, 'x');
  write(root / "Adventure/assets/map.bin", bytes);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(bob.join("Bob", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice, &bob},
                    [&] {
                      return alice.connection() == Connection::Joined &&
                             bob.connection() == Connection::Joined;
                    }))
      << alice.error() << bob.error();
  EXPECT_EQ(read(root / "Adventure-client/assets/map.bin"), bytes);
  EXPECT_TRUE(fs::is_empty(root / "Adventure-client/.asset-sync"));
  EXPECT_EQ(alice.campaign()->directory, bob.campaign()->directory);
}

TEST_F(CampaignAssets, CacheSymlinkCannotRedirectDownloadsOutsideTheCampaign) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "Adventure/assets/maps/board.bin", "map data");
  ASSERT_TRUE(dm.startServer());
  auto client = createClientCampaignFiles("Adventure", address(dm), root);
  ASSERT_TRUE(client);
  fs::create_directory(root / "outside");
  fs::create_directory_symlink(root / "outside",
                               client.campaign->directory / "assets/maps");
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Offline; }));
  EXPECT_FALSE(alice.error().empty());
  EXPECT_EQ(alice.playerId(), 0);
  EXPECT_TRUE(alice.players().empty());
  EXPECT_TRUE(fs::is_empty(root / "outside"));
}

TEST_F(CampaignAssets,
       SyncSupportsFilesBecomingFoldersAndFoldersBecomingFiles) {
  ASSERT_TRUE(createCampaignFiles("Adventure", DefaultPort, root));
  auto client = createClientCampaignFiles("Adventure", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  write(root / "Adventure/assets/map", "file");
  AssetReceiver receiver(client.campaign->directory);
  EXPECT_EQ(transfer(catalog(), receiver), 4);
  fs::remove(root / "Adventure/assets/map");
  write(root / "Adventure/assets/map/child.bin", "nested file");
  EXPECT_EQ(transfer(catalog(), receiver, 2), 11);
  EXPECT_EQ(read(client.campaign->directory / "assets/map/child.bin"),
            "nested file");
  fs::remove(root / "Adventure/assets/map/child.bin");
  fs::remove(root / "Adventure/assets/map");
  write(root / "Adventure/assets/map", "file again");
  EXPECT_EQ(transfer(catalog(), receiver, 3), 10);
  EXPECT_EQ(read(client.campaign->directory / "assets/map"), "file again");
}

TEST_F(CampaignAssets, ClientCannotUploadAssetsOrModifyTheServerInventory) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "Adventure/assets/map.bin", "DM asset");
  ASSERT_TRUE(dm.startServer());
  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> raw(
      enet_host_create(nullptr, 1, 1, 0, 0), enet_host_destroy);
  ASSERT_NE(raw, nullptr);
  ENetAddress destination{};
  destination.port = dm.port();
  ASSERT_EQ(enet_address_set_host_ip(&destination, "127.0.0.1"), 0);
  auto *peer = enet_host_connect(raw.get(), &destination, 1, 0);
  ASSERT_NE(peer, nullptr);
  bool connected = false, rejected = false;
  auto service = [&] {
    ENetEvent event{};
    net::EventParser parser;
    while (enet_host_service(raw.get(), &event, 0) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT)
        connected = true;
      if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        auto packet =
            net::Packet::view({event.packet->data, event.packet->dataLength});
        if (packet && parser.parse<Reject>(*packet))
          rejected = true;
        enet_packet_destroy(event.packet);
      }
    }
  };
  ASSERT_TRUE(until({&dm}, [&] {
    service();
    return connected;
  }));
  net::EventParser parser;
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(Join{"Mallory"})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm}, [&] {
    service();
    return dm.players().size() == 2;
  }));
  AssetSync forged{AssetSyncKind::Entry, 1, 0, {"injected.bin", 1, {}}};
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(forged)));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm}, [&] {
    service();
    return rejected && dm.players().size() == 1;
  }));
  EXPECT_EQ(read(root / "Adventure/assets/map.bin"), "DM asset");
  EXPECT_FALSE(fs::exists(root / "Adventure/assets/injected.bin"));
}

TEST_F(CampaignAssets,
       ContinuedCampaignHostsItsSavedPortAndSynchronizesExistingAssets) {
  Session original;
  ASSERT_TRUE(original.newCampaign("Adventure", 0, root));
  ASSERT_TRUE(original.startServer());
  const auto port = original.port();
  ASSERT_TRUE(original.stopServer());
  original.cancelJoin();
  // Ephemeral ports are only used by tests; persist the selected real port as
  // the application does when creating a campaign with its configured port.
  write(root / "Adventure/campaign.json",
        "{\"version\":1,\"name\":\"Adventure\",\"serverPort\":" +
            std::to_string(port) + "}");
  write(root / "Adventure/assets/maps/board.bin", "saved campaign asset");
  fs::rename(root / "Adventure", root / "Moved DM folder");
  const auto manifest = root / "Moved DM folder/campaign.json";
  const auto metadata = read(manifest);
  Session resumed, alice;
  ASSERT_TRUE(resumed.continueCampaign(manifest)) << resumed.error();
  EXPECT_EQ(resumed.connection(), Connection::Offline);
  EXPECT_EQ(resumed.port(), port);
  ASSERT_TRUE(resumed.startServer()) << resumed.error();
  EXPECT_EQ(resumed.port(), port);
  ASSERT_TRUE(alice.join("Alice", address(resumed), root));
  ASSERT_TRUE(until({&resumed, &alice}, [&] {
    return alice.connection() == Connection::Joined;
  })) << alice.error();
  EXPECT_EQ(read(root / "Adventure-client/assets/maps/board.bin"),
            "saved campaign asset");
  EXPECT_EQ(read(manifest), metadata);
  EXPECT_FALSE(fs::exists(root / "Adventure"));
}

TEST_F(CampaignAssets,
       CreatingASceneWhileHostingPublishesItsCopiedImageToPlayers) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice},
                    [&] { return alice.connection() == Connection::Joined; }));
  const std::string bytes("binary image\0data", 17);
  write(root / "map.png", bytes);
  ASSERT_TRUE(dm.createScene("Forest", root / "map.png")) << dm.error();
  ASSERT_EQ(dm.scenes().size(), 1);
  const auto image = dm.scenes()[0].image;
  ASSERT_TRUE(until(
      {&dm, &alice},
      [&] { return read(root / "Adventure-client/assets" / image) == bytes &&
                   alice.scenes() == dm.scenes(); }))
      << alice.error() << dm.error();
  ASSERT_NE(alice.activeScene(), nullptr);
  EXPECT_EQ(alice.activeSceneId(), dm.scenes()[0].id);
  EXPECT_FALSE(alice.createScene("Forged", root / "map.png"));
  EXPECT_FALSE(alice.setSceneTileSize(dm.scenes()[0].id, 32));
}

TEST_F(CampaignAssets, DmSelectsScenesAndLateJoinersReceiveTheActiveSceneAndGrid) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "forest.png", "forest image");
  write(root / "cave.png", "cave image");
  ASSERT_TRUE(dm.createScene("Floresta Épica", root / "forest.png"));
  const auto forest = dm.scenes()[0].id;
  ASSERT_EQ(dm.activeSceneId(), forest);
  ASSERT_TRUE(dm.createScene("Cave", root / "cave.png"));
  const auto cave = dm.scenes()[1].id;
  ASSERT_EQ(dm.activeSceneId(), forest); // Importing does not change the scene.
  ASSERT_TRUE(dm.setSceneTileSize(cave, 32.5));
  ASSERT_TRUE(dm.setSceneTileDistance(cave, 2.5, DistanceUnit::Inch));
  EXPECT_FALSE(dm.selectScene(999));
  EXPECT_EQ(dm.activeSceneId(), forest);
  ASSERT_TRUE(dm.selectScene(cave));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Joined;
  })) << alice.error();
  EXPECT_EQ(alice.scenes(), dm.scenes());
  ASSERT_NE(alice.activeScene(), nullptr);
  EXPECT_EQ(alice.activeSceneId(), cave);
  EXPECT_DOUBLE_EQ(alice.activeScene()->tileSize, 32.5);
  EXPECT_DOUBLE_EQ(alice.activeScene()->distancePerTile, 2.5);
  EXPECT_EQ(alice.activeScene()->distanceUnit, DistanceUnit::Inch);
  EXPECT_FALSE(alice.setSceneTileDistance(cave, 8, DistanceUnit::Mt));
  EXPECT_EQ(read(alice.campaign()->directory / "assets" /
                     alice.activeScene()->image), "cave image");
  EXPECT_FALSE(alice.selectScene(forest));
  EXPECT_EQ(alice.activeSceneId(), cave);
  ASSERT_TRUE(dm.selectScene(forest));
  ASSERT_TRUE(dm.setSceneTileSize(forest, 48));
  ASSERT_TRUE(dm.setSceneTileDistance(forest, 5, DistanceUnit::Mt));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.activeSceneId() == forest && alice.scenes() == dm.scenes();
  }));
  ASSERT_TRUE(bob.join("Bob", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.connection() == Connection::Joined;
  }));
  EXPECT_EQ(bob.activeSceneId(), forest);
  EXPECT_EQ(bob.scenes(), dm.scenes());
  ASSERT_TRUE(dm.stopServer());
  EXPECT_EQ(dm.activeSceneId(), forest);
  ASSERT_TRUE(until({&alice, &bob}, [&] {
    return alice.connection() == Connection::Offline &&
           bob.connection() == Connection::Offline;
  }));
  EXPECT_EQ(alice.activeScene(), nullptr);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Joined;
  }));
  EXPECT_EQ(alice.activeSceneId(), forest);
}

TEST_F(CampaignAssets, NewActiveSceneWaitsForItsVerifiedImageDuringLiveSync) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Joined;
  }));
  EXPECT_EQ(alice.activeScene(), nullptr);
  // More than one frame's worth of chunks: metadata must not activate early.
  const std::string bytes(512 * 1024, 'x');
  write(root / "large.png", bytes);
  ASSERT_TRUE(dm.createScene("Large map", root / "large.png"));
  bool observedSync = false;
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    observedSync |= alice.syncingAssets();
    if (!alice.activeScene())
      return false;
    EXPECT_FALSE(alice.syncingAssets());
    EXPECT_EQ(read(alice.campaign()->directory / "assets" /
                       alice.activeScene()->image), bytes);
    return true;
  }));
  EXPECT_TRUE(observedSync);
  EXPECT_EQ(alice.scenes(), dm.scenes());
  const auto assetRevision = alice.assetRevision();
  write(dm.campaign()->directory / "assets" / dm.activeScene()->image,
        "replacement image");
  ASSERT_TRUE(dm.refreshAssets());
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.assetRevision() > assetRevision && !alice.syncingAssets();
  }));
  EXPECT_EQ(read(alice.campaign()->directory / "assets" /
                     alice.activeScene()->image), "replacement image");
}

TEST_F(CampaignAssets, GridlessAndMainSettingsSyncWithoutSwitchingTheActiveScene) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Adventure", 0, root));
  write(root / "map.png", "image data");
  ASSERT_TRUE(dm.createScene("Map", root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(1, 64));
  ASSERT_TRUE(dm.createScene("Intro", root / "map.png", {true, true}));
  EXPECT_EQ(dm.activeSceneId(), 1);
  EXPECT_TRUE(dm.canPlaceTokens());
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.connection() == Connection::Joined; }));
  EXPECT_EQ(alice.scenes(), dm.scenes());
  EXPECT_TRUE(alice.scenes()[1].mainScene);
  EXPECT_TRUE(alice.scenes()[1].gridless);
  EXPECT_FALSE(alice.setSceneGridless(2, false));
  EXPECT_FALSE(alice.setMainScene(1));
  ASSERT_TRUE(dm.selectScene(2));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.activeSceneId() == 2; }));
  EXPECT_FALSE(dm.canPlaceTokens());
  EXPECT_FALSE(alice.activeScene()->allowsTokens());
  EXPECT_DOUBLE_EQ(alice.activeScene()->gridSize(), 0);
  ASSERT_TRUE(dm.setMainScene(1));
  ASSERT_TRUE(dm.setSceneTileSize(2, 32));
  ASSERT_TRUE(dm.setSceneGridless(2, false));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.scenes() == dm.scenes(); }));
  EXPECT_EQ(alice.activeSceneId(), 2);
  EXPECT_TRUE(dm.canPlaceTokens());
  EXPECT_TRUE(alice.activeScene()->allowsTokens());
  ASSERT_TRUE(bob.join("Bob", address(dm), root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] { return bob.connection() == Connection::Joined; }));
  EXPECT_EQ(bob.scenes(), dm.scenes());
  EXPECT_EQ(bob.activeSceneId(), 2);
  ASSERT_TRUE(dm.setSceneGridless(2, true));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.activeScene()->gridless && bob.activeScene()->gridless;
  }));
  EXPECT_FALSE(dm.canPlaceTokens());
}

TEST_F(CampaignAssets, PdfImportsPreserveNamesDeduplicateAndAvoidReplacingFiles) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Pdf Campaign", DefaultPort, root));
  const auto source = root / "Rules ação.PDF";
  writePdfFixture(source);
  const auto first = dm.importPdf(source);
  ASSERT_TRUE(first) << dm.error();
  EXPECT_EQ(*first, "library/Rules ação.pdf");
  const auto destination = dm.campaign()->directory / "assets" / *first;
  EXPECT_EQ(read(destination), read(source));
  EXPECT_EQ(dm.importPdf(source), first);
  EXPECT_EQ(libraryPdfs(dm.assetFiles()).size(), 1);
  writePdfFixture(source, "Different rules");
  const auto second = dm.importPdf(source);
  ASSERT_TRUE(second) << dm.error();
  EXPECT_EQ(*second, "library/Rules ação (2).pdf");
  EXPECT_NE(read(destination), read(source));
  EXPECT_EQ(libraryPdfs(dm.assetFiles()).size(), 2);
  const auto campaign = dm.campaign()->directory / "campaign.json";
  ASSERT_TRUE(dm.continueCampaign(campaign));
  ASSERT_TRUE(dm.refreshAssets());
  EXPECT_EQ(libraryPdfs(dm.assetFiles()).size(), 2);
  EXPECT_TRUE(isPdfAsset("handouts/Rules.PdF"));
  EXPECT_FALSE(isPdfAsset("../Rules.pdf"));
  EXPECT_FALSE(isPdfAsset("Rules.png"));
}

TEST_F(CampaignAssets, PdfImportsRequireAStoredDmCampaignAndSafeValidFiles) {
  const auto source = root / "Rules.pdf";
  writePdfFixture(source);
  Session player, memoryDm, dm;
  EXPECT_FALSE(player.importPdf(source));
  memoryDm.newCampaign(0);
  EXPECT_FALSE(memoryDm.importPdf(source));
  ASSERT_TRUE(dm.newCampaign("Pdf Campaign", 0, root));
  EXPECT_FALSE(dm.importPdf(root / "missing.pdf"));
  const auto bad = root / "bad.pdf";
  write(bad, "not a PDF");
  EXPECT_FALSE(dm.importPdf(bad));
  std::error_code ec;
  std::filesystem::create_symlink(source, root / "linked.pdf", ec);
  if (!ec) EXPECT_FALSE(dm.importPdf(root / "linked.pdf"));
  write(root / "big.pdf", "%PDF-1.4\n");
  std::filesystem::resize_file(root / "big.pdf", MaxAssetBytes + 1);
  EXPECT_FALSE(dm.importPdf(root / "big.pdf"));
  EXPECT_TRUE(libraryPdfs(dm.assetFiles()).empty());
}

TEST_F(CampaignAssets, PdfLibrarySynchronizesOnJoinAndAfterLiveImports) {
  Session dm, alice, bob;
  fs::create_directories(root / "dm");
  fs::create_directories(root / "alice");
  fs::create_directories(root / "bob");
  ASSERT_TRUE(dm.newCampaign("Pdf Campaign", 0, root / "dm"));
  const auto source = root / "Rules.pdf";
  writePdfFixture(source);
  const auto first = dm.importPdf(source);
  ASSERT_TRUE(first) << dm.error();
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm), root / "alice"));
  ASSERT_TRUE(bob.join("Bob", address(dm), root / "bob"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && bob.inCampaign() &&
           libraryPdfs(alice.assetFiles()).size() == 1 && libraryPdfs(bob.assetFiles()).size() == 1;
  }));
  for (auto *player : {&alice, &bob}) {
    EXPECT_EQ(libraryPdfs(player->assetFiles()), libraryPdfs(dm.assetFiles()));
    const auto local = player->campaign()->directory / "assets" / *first;
    EXPECT_EQ(read(local), read(source));
    EXPECT_EQ(inspectPdf(local).pages, 2);
    EXPECT_FALSE(player->importPdf(source));
  }
  const auto before = alice.assetRevision();
  writePdfFixture(root / "Bestiary.pdf", "Campaign bestiary");
  ASSERT_TRUE(dm.importPdf(root / "Bestiary.pdf")) << dm.error();
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.assetRevision() > before && libraryPdfs(alice.assetFiles()).size() == 2 &&
           libraryPdfs(bob.assetFiles()).size() == 2;
  }));
  EXPECT_EQ(libraryPdfs(alice.assetFiles()), libraryPdfs(dm.assetFiles()));
  EXPECT_EQ(libraryPdfs(bob.assetFiles()), libraryPdfs(dm.assetFiles()));
}
