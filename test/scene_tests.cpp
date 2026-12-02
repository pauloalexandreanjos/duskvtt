#include "campaign_assets.hpp"
#include "scenes.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>

namespace fs = std::filesystem;
using namespace vtt;

class SceneFiles : public testing::Test {
protected:
  fs::path root;
  Campaign campaign;
  void SetUp() override {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    root = fs::temp_directory_path() /
           ("duskvtt-scenes-test-" + std::to_string(stamp));
    ASSERT_TRUE(fs::create_directory(root));
    auto created = createCampaignFiles("Adventure", 20912, root);
    ASSERT_TRUE(created) << created.error;
    campaign = *created.campaign;
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  static void write(const fs::path &file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(text.data(), text.size());
    ASSERT_TRUE(out);
  }
  static std::string read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()};
  }
};

TEST_F(SceneFiles,
       CreatesScenesCopiesImagesAndReloadsMetadataWithoutChangingCampaignJson) {
  const auto original = read(campaign.directory / "campaign.json");
  const auto source = root / "pictures/map.PNG";
  const std::string bytes("image\0binary\xff", 13);
  write(source, bytes);
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  EXPECT_TRUE(library.scenes().empty());
  EXPECT_FALSE(fs::exists(campaign.directory / "scenes.json"));
  ASSERT_TRUE(library.add("  Ação \"Épica\"  ", source, error)) << error;
  ASSERT_EQ(library.scenes().size(), 1);
  EXPECT_EQ(library.scenes()[0].name, "Ação \"Épica\"");
  EXPECT_EQ(library.scenes()[0].tileSize, 0);
  EXPECT_EQ(library.scenes()[0].image, "scenes/scene-1.png");
  EXPECT_EQ(read(campaign.directory / "assets" / library.scenes()[0].image),
            bytes);
  write(root / "other/map.PNG", "another map");
  ASSERT_TRUE(library.add("Second scene", root / "other/map.PNG", error))
      << error;
  EXPECT_NE(library.scenes()[0].image, library.scenes()[1].image);
  EXPECT_EQ(read(source), bytes);
  SceneLibrary reloaded;
  ASSERT_TRUE(reloaded.open(campaign, error)) << error;
  EXPECT_EQ(reloaded.scenes(), library.scenes());
  Session resumed;
  ASSERT_TRUE(resumed.continueCampaign(campaign.directory / "campaign.json"))
      << resumed.error();
  EXPECT_EQ(resumed.scenes(), library.scenes());
  EXPECT_EQ(read(campaign.directory / "campaign.json"), original);
}

TEST_F(SceneFiles,
       TileSizesSavePerSceneAndInvalidValuesPreserveTheLastSettings) {
  write(root / "map.jpg", "map data");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add("First", root / "map.jpg", error));
  ASSERT_TRUE(library.add("Second", root / "map.jpg", error));
  ASSERT_TRUE(library.setTileSize(1, 32.5, error));
  ASSERT_TRUE(library.setTileSize(2, .00001, error));
  const auto metadata = read(campaign.directory / "scenes.json");
  for (double invalid : {0., -1., std::numeric_limits<double>::infinity(),
                         -std::numeric_limits<double>::infinity(),
                         std::numeric_limits<double>::quiet_NaN()}) {
    EXPECT_FALSE(library.setTileSize(1, invalid, error));
    EXPECT_EQ(read(campaign.directory / "scenes.json"), metadata);
  }
  EXPECT_FALSE(library.setTileSize(999, 64, error));
  SceneLibrary reloaded;
  ASSERT_TRUE(reloaded.open(campaign, error)) << error;
  EXPECT_DOUBLE_EQ(reloaded.scenes()[0].tileSize, 32.5);
  EXPECT_DOUBLE_EQ(reloaded.scenes()[1].tileSize, .00001);
}

TEST_F(SceneFiles, InvalidNamesDuplicateNamesAndInvalidSourcesDoNotAddAssets) {
  write(root / "map.jpg", "map data");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  for (const auto &name : std::vector<std::string>{"", "  ", "a\nb", "\xff",
                                                   std::string(129, 'a')})
    EXPECT_FALSE(library.add(name, root / "map.jpg", error));
  EXPECT_FALSE(library.add("Missing", root / "missing.jpg", error));
  write(root / "map.txt", "not an image");
  EXPECT_FALSE(library.add("Text file", root / "map.txt", error));
  write(root / "empty.png", "");
  EXPECT_FALSE(library.add("Empty", root / "empty.png", error));
  fs::resize_file(root / "empty.png", MaxAssetBytes + 1);
  EXPECT_FALSE(library.add("Large", root / "empty.png", error));
  EXPECT_TRUE(fs::is_empty(campaign.directory / "assets"));
  EXPECT_FALSE(fs::exists(campaign.directory / "scenes.json"));
  ASSERT_TRUE(library.add("Unique name", root / "map.jpg", error));
  auto before = read(campaign.directory / "scenes.json");
  EXPECT_FALSE(library.add("UNIQUE NAME", root / "map.jpg", error));
  EXPECT_EQ(read(campaign.directory / "scenes.json"), before);
  EXPECT_EQ(library.scenes().size(), 1);
}

TEST_F(SceneFiles,
       ExistingImageNamesAreNotOverwrittenAndFailedSaveRollsBackTheCopy) {
  write(root / "map.png", "source image");
  write(campaign.directory / "assets/scenes/scene-1.png", "existing image");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add("New scene", root / "map.png", error)) << error;
  EXPECT_EQ(library.scenes()[0].id, 2);
  EXPECT_EQ(read(campaign.directory / "assets/scenes/scene-1.png"),
            "existing image");
  const auto settings = read(campaign.directory / "scenes.json");
  fs::remove(campaign.directory / "scenes.json");
  fs::create_directory(campaign.directory / "scenes.json");
  EXPECT_FALSE(library.add("Cannot save", root / "map.png", error));
  EXPECT_FALSE(fs::exists(campaign.directory / "assets/scenes/scene-3.png"));
  EXPECT_EQ(library.scenes().size(), 1);
  EXPECT_TRUE(fs::is_directory(campaign.directory / "scenes.json"));
  EXPECT_EQ(read(root / "map.png"), "source image");
}

TEST_F(SceneFiles, SceneMetadataAndImageDirectoriesCannotFollowSymlinks) {
  write(root / "map.png", "source image");
  fs::create_directory(root / "outside");
  fs::create_directory_symlink(root / "outside",
                               campaign.directory / "assets/scenes");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  EXPECT_FALSE(library.add("Unsafe scene", root / "map.png", error));
  EXPECT_TRUE(fs::is_empty(root / "outside"));
  write(root / "outside/index.json", "keep me");
  fs::create_symlink(root / "outside/index.json",
                     campaign.directory / "scenes.json");
  EXPECT_FALSE(library.open(campaign, error));
  EXPECT_EQ(read(root / "outside/index.json"), "keep me");
}

TEST_F(SceneFiles,
       InvalidSceneMetadataRejectsContinueAndPreservesAnActiveCampaign) {
  Session active;
  active.newCampaign();
  ASSERT_TRUE(active.sendChat("keep chat"));
  active.poll();
  const auto scene =
      R"({"id":1,"name":"Scene","image":"scenes/map.png","tileSize":64})";
  const std::vector<std::string> bad{
      "{}",
      "{bad}",
      "[]",
      R"({"version":2,"scenes":[]})",
      R"({"version":1,"scenes":[],"scenes":[]})",
      R"({"version":1,"scenes":[{"id":1,"name":"bad","image":"../escape","tileSize":64}]})",
      R"({"version":1,"scenes":[{"id":1,"name":"bad","image":"scenes/file","tileSize":-1}]})",
      R"({"version":1,"scenes":[{"id":1,"name":"bad","image":"scenes/file","tileSize":1e999}]})",
      R"({"version":1,"scenes":[{"id":1,"name":"bad","image":"scenes/file"}]})",
      R"({"version":1,"scenes":[{"id":1,"name":"bad","image":"scenes/file","tileSize":01}]})",
      "{\"version\":1,\"scenes\":[" + std::string(scene) + "," + scene + "]}",
      std::string(128 * 1024 + 1, ' ')};
  for (const auto &text : bad) {
    SCOPED_TRACE(text.substr(0, 180));
    write(campaign.directory / "scenes.json", text);
    EXPECT_FALSE(active.continueCampaign(campaign.directory / "campaign.json"));
    EXPECT_EQ(active.mode(), Mode::DM);
    EXPECT_FALSE(active.campaign());
    ASSERT_EQ(active.chat().size(), 1);
    EXPECT_EQ(active.chat().front().text.view(), "keep chat");
  }
}

TEST_F(SceneFiles, SceneCountIsBoundedAndOnlyStoredDmCampaignsCanEdit) {
  std::string metadata = "{\"version\":1,\"scenes\":[";
  for (size_t i = 0; i < MaxScenes; ++i) {
    if (i)
      metadata += ',';
    metadata += "{\"id\":" + std::to_string(i + 1) + ",\"name\":\"Scene " +
                std::to_string(i) + "\",\"image\":\"scenes/map-" +
                std::to_string(i) + ".png\",\"tileSize\":0}";
  }
  metadata += "]}";
  write(campaign.directory / "scenes.json", metadata);
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error)) << error;
  ASSERT_EQ(library.scenes().size(), MaxScenes);
  write(root / "map.jpg", "map data");
  EXPECT_FALSE(library.add("Too many", root / "map.jpg", error));
  EXPECT_EQ(read(campaign.directory / "scenes.json"), metadata);
  Session session;
  EXPECT_FALSE(session.createScene("No DM", root / "map.jpg"));
  EXPECT_FALSE(session.setSceneTileSize(1, 64));
  session.newCampaign();
  EXPECT_FALSE(session.createScene("No storage", root / "map.jpg"));
  session.cancelJoin();
  EXPECT_TRUE(session.scenes().empty());
}

TEST(SceneGrid, PositiveTileSizeParsingSupportsFractionsAndRejectsInvalidText) {
  EXPECT_EQ(parseTileSize("64"), 64);
  EXPECT_EQ(parseTileSize(" 32.5 "), 32.5);
  EXPECT_EQ(parseTileSize(".5"), .5);
  EXPECT_EQ(parseTileSize("1e2"), 100);
  for (auto text :
       {"", "0", "-1", "nan", "inf", "1e999", "1e-999", "64px", "32,5", "1 2"})
    EXPECT_FALSE(parseTileSize(text)) << text;
  EXPECT_EQ(formatTileSize(32.5), "32.5");
  EXPECT_EQ(formatTileSize(0), "");
}

TEST(SceneGrid, SquareGridStaysAlignedWithTheImageWhileClippingToThePreview) {
  const auto grid = squareGrid({10, 20, 256, 192}, {25, 30, 200, 150}, 1, 64);
  EXPECT_EQ(grid.vertical, (std::vector<float>{74, 138, 202}));
  EXPECT_EQ(grid.horizontal, (std::vector<float>{84, 148}));
  const auto zoomed = squareGrid({-40, -20, 512, 384}, {0, 0, 300, 200}, 2, 64);
  EXPECT_EQ(zoomed.vertical, (std::vector<float>{88, 216}));
  EXPECT_EQ(zoomed.horizontal, (std::vector<float>{108}));
}

TEST(SceneGrid, TinyOrInvalidTileSizesNeverGenerateUnboundedGridWork) {
  const vtt::Bounds board{0, 0, 1000, 1000}, clip{0, 0, 1000, 1000};
  const auto tiny = squareGrid(board, clip, 1, 1e-12);
  EXPECT_FALSE(tiny.vertical.empty());
  EXPECT_LE(tiny.vertical.size(), 252);
  EXPECT_LE(tiny.horizontal.size(), 252);
  for (double bad : {0., -1., std::numeric_limits<double>::infinity(),
                     std::numeric_limits<double>::quiet_NaN()}) {
    const auto grid = squareGrid(board, clip, 1, bad);
    EXPECT_TRUE(grid.vertical.empty());
    EXPECT_TRUE(grid.horizontal.empty());
  }
  EXPECT_TRUE(squareGrid(board, clip, 0, 64).vertical.empty());
}

TEST(SceneDistance, CountsDiagonalAndStraightStepsEquallyAndFormatsUnits) {
  Scene scene{1,    "Arena", "scenes/a.png",  64, false,
              true, 2.5,     DistanceUnit::Mt};
  EXPECT_EQ(movementDistance(scene, {32, 32}, {96, 32}), 2.5);
  EXPECT_EQ(movementDistance(scene, {32, 32}, {32, 96}), 2.5);
  EXPECT_EQ(movementDistance(scene, {32, 32}, {96, 96}), 2.5);
  EXPECT_EQ(movementDistance(scene, {32, 32}, {224, 160}), 7.5);
  EXPECT_EQ(movementDistance(scene, {224, 160}, {32, 32}), 7.5);
  EXPECT_EQ(movementDistance(scene, {32, 32}, {32, 32}), 0);
  EXPECT_EQ(formatMovementDistance(7.5, DistanceUnit::Mt), "7.50 mt");
  EXPECT_EQ(formatMovementDistance(0, DistanceUnit::Inch), "0.00 inch");
  EXPECT_EQ(formatMovementDistance(1.236, DistanceUnit::Mt), "1.24 mt");
  EXPECT_EQ(formatMovementDistance(1.234, DistanceUnit::Mt), "1.23 mt");
  scene.tileSize = 32.5;
  scene.distanceUnit = DistanceUnit::Inch;
  EXPECT_EQ(movementDistance(scene, {16.25, 16.25}, {81.25, 48.75}), 5);
  EXPECT_EQ(formatMovementDistance(5, scene.distanceUnit), "5.00 inch");
  scene.gridless = true;
  EXPECT_FALSE(movementDistance(scene, {16, 16}, {80, 80}));
  scene.gridless = false;
  EXPECT_FALSE(movementDistance(scene, {NAN, 0}, {80, 80}));
  for (const auto invalid : {0., -1., double(INFINITY), double(NAN)}) {
    scene.distancePerTile = invalid;
    EXPECT_FALSE(movementDistance(scene, {16, 16}, {80, 80}));
  }
}

TEST_F(SceneFiles, TileDistancesPersistValidateAndOldScenesKeepDefaults) {
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  write(root / "map.png", "image");
  ASSERT_TRUE(library.add("Arena", root / "map.png", error,
                          {false, true, 5, DistanceUnit::Inch}));
  ASSERT_TRUE(library.setTileSize(1, 64, error));
  SceneLibrary loaded;
  ASSERT_TRUE(loaded.open(campaign, error));
  EXPECT_EQ(loaded.scenes()[0].distancePerTile, 5);
  EXPECT_EQ(loaded.scenes()[0].distanceUnit, DistanceUnit::Inch);
  ASSERT_TRUE(library.setTileDistance(1, 2.5, DistanceUnit::Mt, error));
  ASSERT_TRUE(loaded.open(campaign, error));
  EXPECT_EQ(loaded.scenes()[0].distancePerTile, 2.5);
  EXPECT_EQ(loaded.scenes()[0].distanceUnit, DistanceUnit::Mt);
  const auto saved = read(campaign.directory / "scenes.json");
  for (const auto invalid : {0., -1., double(INFINITY), double(NAN)})
    EXPECT_FALSE(library.setTileDistance(1, invalid, DistanceUnit::Mt, error));
  EXPECT_FALSE(library.setTileDistance(1, 1, DistanceUnit(255), error));
  EXPECT_EQ(read(campaign.directory / "scenes.json"), saved);
  for (const auto extra :
       {",\"distancePerTile\":0", ",\"distancePerTile\":-2",
        ",\"distanceUnit\":\"feet\"", ",\"distanceUnit\":7"}) {
    write(
        campaign.directory / "scenes.json",
        std::string(
            R"({"version":1,"scenes":[{"id":1,"name":"Arena","image":"scenes/a.png","tileSize":64)") +
            extra + "}]}");
    EXPECT_FALSE(loaded.open(campaign, error));
  }
  write(
      campaign.directory / "scenes.json",
      R"({"version":1,"scenes":[{"id":1,"name":"Old","image":"scenes/a.png","tileSize":64}]})");
  ASSERT_TRUE(loaded.open(campaign, error));
  EXPECT_EQ(loaded.scenes()[0].distancePerTile, 1);
  EXPECT_EQ(loaded.scenes()[0].distanceUnit, DistanceUnit::Mt);
  write(campaign.directory / "scenes.json",
        R"({"version":1,"scenes":[{"id":1,"name":"Old","image":"scenes/a.png","tileSize":64,"distancePerTile":5,"distanceUnit":"cm"}]})");
  ASSERT_TRUE(loaded.open(campaign, error));
  EXPECT_EQ(loaded.scenes()[0].distancePerTile, 5);
  EXPECT_EQ(loaded.scenes()[0].distanceUnit, DistanceUnit::Mt);
  ASSERT_TRUE(loaded.setTileDistance(1, 5, DistanceUnit::Mt, error));
  EXPECT_NE(read(campaign.directory / "scenes.json").find("\"distanceUnit\": \"mt\""), std::string::npos);
}

TEST(SceneSync, DistancesRoundTripAndLegacyEntriesDefaultToOneMt) {
  net::EventParser parser;
  SceneSync entry{
      SceneSyncKind::Entry,
      1,
      0,
      0,
      {1, "Arena", "scenes/a.png", 64, false, true, 2.5, DistanceUnit::Inch}};
  auto packet = parser.serialize(entry);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<SceneSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->scene, entry.scene);
  net::Packet legacy(net::EventType::VTT_SCENE_SYNC);
  legacy.writeBytes(packet->bytes().subspan(
      net::Packet::headerSize, packet->size() - net::Packet::headerSize - 15));
  decoded = parser.parse<SceneSync>(legacy);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->scene.distancePerTile, 1);
  EXPECT_EQ(decoded->scene.distanceUnit, DistanceUnit::Mt);
  entry.scene.distancePerTile = 0;
  EXPECT_FALSE(parser.serialize(entry));
  entry.scene.distancePerTile = 1;
  entry.scene.distanceUnit = DistanceUnit(255);
  EXPECT_FALSE(parser.serialize(entry));
  net::Packet malformed(net::EventType::VTT_SCENE_SYNC);
  malformed.writeBytes(packet->bytes().subspan(
      net::Packet::headerSize, packet->size() - net::Packet::headerSize - 1));
  EXPECT_FALSE(parser.parse<SceneSync>(malformed));
}

TEST(SceneSync, CodecsRoundTripUtf8FractionalTilesAndRejectUnsafeFields) {
  net::EventParser parser;
  SceneSync entry{SceneSyncKind::Entry, 9, 0, 0,
                  {42, "Floresta Épica", "scenes/scene-42.png", 32.5}};
  auto wire = parser.serialize(entry);
  ASSERT_TRUE(wire);
  auto decoded = parser.parse<SceneSync>(*wire);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->scene, entry.scene);
  EXPECT_EQ(decoded->revision, 9);
  for (auto bad : {"../outside.png", "scenes/../../escape.png", "other/map.png"}) {
    auto invalid = entry;
    invalid.scene.image = bad;
    EXPECT_FALSE(parser.serialize(invalid));
  }
  for (auto bad : {-1., std::numeric_limits<double>::infinity(),
                   std::numeric_limits<double>::quiet_NaN()}) {
    auto invalid = entry;
    invalid.scene.tileSize = bad;
    EXPECT_FALSE(parser.serialize(invalid));
  }
  auto invalid = entry;
  invalid.scene.id = 0;
  EXPECT_FALSE(parser.serialize(invalid));
  EXPECT_FALSE(parser.serialize(SceneSync{SceneSyncKind::Begin, 1, 0, MaxScenes+1}));
}

TEST(SceneSync, SnapshotIsAtomicAndRejectsMissingDuplicateAndOutOfOrderEntries) {
  SceneStateReceiver receiver;
  SceneSync begin{SceneSyncKind::Begin, 1, 2, 2};
  SceneSync first{SceneSyncKind::Entry, 1, 0, 0, {1, "Forest", "scenes/a.png", 0}};
  SceneSync second{SceneSyncKind::Entry, 1, 0, 0, {2, "Cave", "scenes/b.png", 64}};
  SceneSync end{SceneSyncKind::End, 1};
  EXPECT_FALSE(receiver.receive(first));
  ASSERT_TRUE(receiver.receive(begin));
  EXPECT_FALSE(receiver.take());
  ASSERT_TRUE(receiver.receive(first));
  EXPECT_FALSE(receiver.receive(first));
  EXPECT_FALSE(receiver.receive(end));
  ASSERT_TRUE(receiver.receive(second));
  EXPECT_FALSE(receiver.take());
  ASSERT_TRUE(receiver.receive(end));
  auto result = receiver.take();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->active, 2);
  EXPECT_EQ(result->scenes, (std::vector<Scene>{first.scene, second.scene}));
  EXPECT_FALSE(receiver.receive(begin)); // Replayed revision.
  begin.revision = 2;
  begin.active = 999;
  begin.count = 0;
  ASSERT_TRUE(receiver.receive(begin));
  end.revision = 2;
  EXPECT_FALSE(receiver.receive(end)); // Active ID absent from the snapshot.
}

TEST(SceneSync, MaximumLibraryStreamsWithoutExceedingPacketOrQueueBounds) {
  net::EventParser parser;
  SceneStateReceiver receiver;
  auto deliver = [&](const SceneSync &event) {
    auto packet = parser.serialize(event);
    EXPECT_TRUE(packet);
    if (!packet) return;
    EXPECT_LT(packet->size(), 1200);
    auto decoded = parser.parse<SceneSync>(*packet);
    ASSERT_TRUE(decoded);
    EXPECT_TRUE(receiver.receive(*decoded));
  };
  deliver({SceneSyncKind::Begin, 1, 128, MaxScenes});
  for (uint32_t id = 1; id <= MaxScenes; ++id)
    deliver({SceneSyncKind::Entry, 1, 0, 0,
             {id, std::string(MaxSceneNameBytes, 'n'),
              "scenes/" + std::string(MaxAssetPathBytes - 7, 'x'), 64}});
  deliver({SceneSyncKind::End, 1});
  auto result = receiver.take();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->scenes.size(), MaxScenes);
}

TEST_F(SceneFiles, GridlessAndMainOptionsPersistAndMainSceneStartsTheCampaign) {
  write(root / "map.png", "image data");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add("Map", root / "map.png", error));
  ASSERT_TRUE(library.setTileSize(1, 64, error));
  EXPECT_EQ(library.mainSceneId(), 1);
  EXPECT_TRUE(library.scenes()[0].allowsTokens());
  ASSERT_TRUE(library.add("Intro", root / "map.png", error, {true, true}));
  ASSERT_TRUE(library.setTileSize(2, 32, error));
  EXPECT_EQ(library.mainSceneId(), 2);
  EXPECT_FALSE(library.scenes()[0].mainScene);
  EXPECT_TRUE(library.scenes()[1].mainScene);
  EXPECT_FALSE(library.scenes()[1].allowsTokens());
  EXPECT_DOUBLE_EQ(library.scenes()[1].gridSize(), 0);
  const auto grid = squareGrid({0, 0, 500, 500}, {0, 0, 500, 500}, 1,
                               library.scenes()[1].gridSize());
  EXPECT_TRUE(grid.horizontal.empty());
  EXPECT_TRUE(grid.vertical.empty());
  Session dm;
  ASSERT_TRUE(dm.continueCampaign(campaign.directory / "campaign.json"));
  EXPECT_EQ(dm.activeSceneId(), 2);
  EXPECT_EQ(dm.scenes(), library.scenes());
  EXPECT_FALSE(dm.canPlaceTokens());
  ASSERT_TRUE(dm.setSceneGridless(2, false));
  EXPECT_TRUE(dm.canPlaceTokens());
  EXPECT_DOUBLE_EQ(dm.activeScene()->gridSize(), 32);
  ASSERT_TRUE(dm.setMainScene(1));
  EXPECT_EQ(dm.activeSceneId(), 2); // Setting a default does not switch play.
  ASSERT_TRUE(library.open(campaign, error));
  EXPECT_EQ(library.mainSceneId(), 1);
  EXPECT_FALSE(library.scenes()[1].mainScene);
  ASSERT_TRUE(dm.continueCampaign(campaign.directory / "campaign.json"));
  EXPECT_EQ(dm.activeSceneId(), 1);
  EXPECT_TRUE(dm.canPlaceTokens());
}

TEST_F(SceneFiles, LegacyScenesDefaultToFirstMainWithoutRewritingTheMetadata) {
  const auto json = R"({"version":1,"scenes":[{"id":42,"name":"First","image":"scenes/a.jpg","tileSize":0},{"id":7,"name":"Second","image":"scenes/b.jpg","tileSize":64}]})";
  write(campaign.directory / "scenes.json", json);
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error)) << error;
  EXPECT_EQ(library.mainSceneId(), 42);
  EXPECT_TRUE(library.scenes()[0].mainScene);
  EXPECT_FALSE(library.scenes()[0].gridless);
  EXPECT_FALSE(library.scenes()[0].allowsTokens());
  EXPECT_EQ(read(campaign.directory / "scenes.json"), json);
  Session dm;
  ASSERT_TRUE(dm.continueCampaign(campaign.directory / "campaign.json"));
  EXPECT_EQ(dm.activeSceneId(), 42);
  EXPECT_FALSE(dm.canPlaceTokens());
  dm.newCampaign();
  EXPECT_EQ(dm.activeScene(), nullptr);
  EXPECT_FALSE(dm.canPlaceTokens());
  EXPECT_FALSE(dm.setSceneGridless(42, true));
  EXPECT_FALSE(dm.setMainScene(42));
}

TEST_F(SceneFiles, InvalidSceneFlagsAndFailedSavesPreserveTheLibrary) {
  write(root / "map.jpg", "image data");
  SceneLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add("First", root / "map.jpg", error));
  ASSERT_TRUE(library.add("Second", root / "map.jpg", error));
  const auto initial = library.scenes();
  const auto metadata = read(campaign.directory / "scenes.json");
  for (const auto &extra : {R"(,"gridless":"true")", R"(,"mainScene":1)",
                             R"(,"gridless":true,"gridless":false)"}) {
    write(campaign.directory / "scenes.json",
          std::string(R"({"version":1,"scenes":[{"id":1,"name":"Scene","image":"scenes/a.jpg","tileSize":64)") + extra + "}]}");
    EXPECT_FALSE(library.open(campaign, error));
    EXPECT_EQ(library.scenes(), initial);
  }
  write(campaign.directory / "scenes.json",
        R"({"version":1,"scenes":[{"id":1,"name":"A","image":"scenes/a.jpg","tileSize":0,"mainScene":true},{"id":2,"name":"B","image":"scenes/b.jpg","tileSize":0,"mainScene":true}]})");
  EXPECT_FALSE(library.open(campaign, error));
  EXPECT_EQ(library.scenes(), initial);
  write(campaign.directory / "scenes.json", metadata);
  EXPECT_FALSE(library.setGridless(999, true, error));
  EXPECT_FALSE(library.setMainScene(999, error));
  EXPECT_EQ(read(campaign.directory / "scenes.json"), metadata);
  fs::remove(campaign.directory / "scenes.json");
  fs::create_directory(campaign.directory / "scenes.json");
  EXPECT_FALSE(library.setGridless(1, true, error));
  EXPECT_FALSE(library.setMainScene(2, error));
  EXPECT_FALSE(library.add("Failed import", root / "map.jpg", error, {true, true}));
  EXPECT_EQ(library.scenes(), initial);
  EXPECT_FALSE(fs::exists(campaign.directory / "assets/scenes/scene-3.jpg"));
}

TEST(SceneSync, GridlessAndMainFlagsRoundTripAndDuplicateMainsAreRejected) {
  net::EventParser parser;
  for (const bool gridless : {false, true})
    for (const bool main : {false, true}) {
      SceneSync entry{SceneSyncKind::Entry, 1, 0, 0,
                      {1, "Scene", "scenes/a.jpg", 64, gridless, main}};
      auto packet = parser.serialize(entry);
      ASSERT_TRUE(packet);
      auto decoded = parser.parse<SceneSync>(*packet);
      ASSERT_TRUE(decoded);
      EXPECT_EQ(decoded->scene, entry.scene);
    }
  SceneStateReceiver receiver;
  ASSERT_TRUE(receiver.receive({SceneSyncKind::Begin, 1, 1, 2}));
  ASSERT_TRUE(receiver.receive({SceneSyncKind::Entry, 1, 0, 0,
                               {1, "A", "scenes/a.jpg", 0, true, true}}));
  ASSERT_TRUE(receiver.receive({SceneSyncKind::Entry, 1, 0, 0,
                               {2, "B", "scenes/b.jpg", 64, false, true}}));
  EXPECT_FALSE(receiver.receive({SceneSyncKind::End, 1}));
  EXPECT_FALSE(receiver.take());
}
