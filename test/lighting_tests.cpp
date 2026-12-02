#include "board_lighting.hpp"
#include "json_reader.hpp"
#include "lighting_renderer.hpp"
#include "token_tabletop.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <sstream>
#include <thread>

using namespace vtt;
namespace fs = std::filesystem;

TEST(LightingGeometry, UsesSceneUnitsAndRejectsInvalidRanges) {
  Scene scene{1, "Arena", "scenes/map.png", 64};
  scene.distancePerTile = 1.5;
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 3), 128);
  scene.distanceUnit = DistanceUnit::Inch;
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 3), 128);
  scene.distancePerTile = 2.5;
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 1.25), 32);
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 0), 0);
  for (const auto text : {"-1", "nan", "inf", "1000001", "3m", ""})
    EXPECT_FALSE(parseLightRange(text)) << text;
  ASSERT_TRUE(parseLightRange("0"));
  EXPECT_DOUBLE_EQ(*parseLightRange("3.5"), 3.5);
  scene.gridless = true;
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 3), 0);
  scene.gridless = false;
  scene.tileSize = 0;
  EXPECT_DOUBLE_EQ(lightRadiusPixels(scene, 3), 0);
}

TEST(LightingGeometry, IlluminationRequiresAnUnblockedLightInsideItsRadius) {
  Scene scene{1, "Arena", "scenes/map.png", 64};
  scene.lighting = {true, {{1, 100, 90, 12, 76}}, {}};
  std::vector<LightSource> sources{{{64, 128}, 110}};
  EXPECT_TRUE(pointIlluminated(scene, {80, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {128, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {240, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {106, 128}, sources));
  sources.push_back({{144, 128}, 80});
  EXPECT_TRUE(pointIlluminated(scene, {128, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {106, 128}, sources));
  sources = {{{106, 128}, 110}};
  EXPECT_FALSE(pointIlluminated(scene, {80, 128}, sources));
  sources = {{{106, 64}, 260}};
  EXPECT_TRUE(pointIlluminated(scene, {150, 150}, sources));
  scene.lighting.walls.front().rotation = 90;
  EXPECT_FALSE(pointIlluminated(scene, {150, 150}, sources));
  scene.lighting.walls.front().rotation = 45;
  sources = {{{64, 128}, 110}};
  EXPECT_FALSE(pointIlluminated(scene, {140, 128}, sources));
  EXPECT_TRUE(pointIlluminated(scene, {80, 100}, sources));
  scene.lighting.walls.clear();
  sources = {{{64, 128}, 64}};
  EXPECT_FALSE(pointIlluminated(scene, {128, 128}, sources));
  EXPECT_TRUE(pointIlluminated(scene, {127.5f, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {NAN, 128}, sources));
  sources = {{{64, 128}, 0}, {{64, 128}, INFINITY}, {{NAN, 128}, 64}};
  EXPECT_FALSE(pointIlluminated(scene, {64, 128}, sources));
  EXPECT_FALSE(pointIlluminated(scene, {64, 128}, {}));
  scene.lighting.enabled = false;
  EXPECT_TRUE(pointIlluminated(scene, {64, 128}, {}));
  scene.lighting.enabled = true;
  scene.gridless = true;
  EXPECT_TRUE(pointIlluminated(scene, {64, 128}, {}));
}

TEST(LightingGeometry, ValidatesWallDimensionsLightNamesAndStableIds) {
  SceneWall wall{1, 100, 90, 12, 76};
  SceneLighting state{true, {wall}, {{1, "Brazier", 64, 128, 3}}};
  EXPECT_TRUE(validLighting(state));
  state.walls.push_back(wall);
  EXPECT_FALSE(validLighting(state));
  state.walls.pop_back();
  state.lights[0].name = "";
  EXPECT_FALSE(validLighting(state));
  state.lights[0].name = "Brazier";
  state.walls[0].width = -1;
  EXPECT_FALSE(validLighting(state));
}

TEST(LightingGeometry, RotatesWallsAroundTheirCentersAndTestsTheirActualShape) {
  SceneWall wall{1, 100, 80, 80, 20, 90};
  const auto corners = wallCorners(wall);
  EXPECT_NEAR(corners[0].x, 150, .001);
  EXPECT_NEAR(corners[0].y, 50, .001);
  EXPECT_NEAR(corners[2].x, 130, .001);
  EXPECT_NEAR(corners[2].y, 130, .001);
  EXPECT_TRUE(wallContains(wall, {140, 60}));
  EXPECT_FALSE(wallContains(wall, {110, 90}));
  EXPECT_TRUE(wallContains(wall, {126, 90}, 5));
  wall.rotation = 45;
  EXPECT_TRUE(wallContains(wall, {160, 110}));
  EXPECT_FALSE(wallContains(wall, {160, 70}));
  for (const auto text : {"", "nan", "inf", "3deg", "1e999"})
    EXPECT_FALSE(parseWallRotation(text)) << text;
  ASSERT_TRUE(parseWallRotation("-45"));
  EXPECT_DOUBLE_EQ(*parseWallRotation("-45"), 315);
  EXPECT_DOUBLE_EQ(*parseWallRotation("720.5"), .5);
  EXPECT_DOUBLE_EQ(*parseWallRotation("360"), 0);
  SceneLighting state{true, {wall}, {}};
  for (const double angle : {-1., 360., std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
    state.walls[0].rotation = angle;
    EXPECT_FALSE(validLighting(state));
  }
}

TEST(LightingGeometry, ReadsLegacyWallsAndPersistsRotationWithoutLosingFields) {
  const std::string old =
      R"({"enabled":false,"walls":[{"id":1,"x":100,"y":90,"width":12,"height":76}],"lights":[]})";
  detail::JsonReader reader(old);
  SceneLighting state;
  ASSERT_TRUE(readLighting(reader, state));
  ASSERT_TRUE(reader.end());
  ASSERT_EQ(state.walls.size(), 1);
  EXPECT_DOUBLE_EQ(state.walls[0].rotation, 0);
  state.walls[0].rotation = 32.5;
  std::ostringstream out;
  writeLighting(out, state);
  const auto saved = out.str();
  detail::JsonReader restored(saved);
  SceneLighting loaded;
  ASSERT_TRUE(readLighting(restored, loaded));
  EXPECT_EQ(loaded, state);
  // Rotation must not replace one of the previously required coordinates.
  const std::string missing =
      R"({"enabled":false,"walls":[{"id":1,"rotation":30,"y":90,"width":12,"height":76}],"lights":[]})";
  detail::JsonReader malformed(missing);
  SceneLighting invalid;
  EXPECT_FALSE(readLighting(malformed, invalid));
}

class LightingFiles : public testing::Test {
protected:
  fs::path root, map;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-lighting-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
    map = root / "map.png";
    std::ofstream(map) << "map data";
  }
  void TearDown() override {
    std::error_code error;
    fs::remove_all(root, error);
    enet_deinitialize();
  }
  void campaign(Session &dm, uint16_t port = DefaultPort) {
    ASSERT_TRUE(dm.newCampaign("Lighting", port, root));
    ASSERT_TRUE(dm.createScene("Arena", map));
    ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
    ASSERT_TRUE(
        dm.setSceneTileDistance(dm.activeSceneId(), 1.5, DistanceUnit::Mt));
  }
  template <class Done> bool until(Session &dm, Session &player, Done done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
      dm.poll();
      player.poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
};

TEST_F(LightingFiles, PersistsWallsNamedLightsAndEntityEmissionAtomically) {
  Session dm;
  campaign(dm);
  const auto id = dm.activeSceneId();
  SceneLighting lighting{
      true, {{1, 100, 90, 12, 76, 32.5}}, {{1, "Brazier", 64, 128, 3}}};
  ASSERT_TRUE(dm.setSceneLighting(id, lighting)) << dm.error();
  ASSERT_TRUE(
      dm.createEntity("Fire elemental", 1, EntityKind::Monster, 20, 15, 3));
  const auto token = dm.entities().front().id;
  ASSERT_TRUE(dm.placeEntity(token, {224, 160}));
  auto invalid = lighting;
  invalid.lights[0].range = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(dm.setSceneLighting(id, invalid));
  EXPECT_EQ(dm.activeScene()->lighting, lighting);
  EXPECT_FALSE(dm.editEntity(token, "Fire elemental", 1, EntityKind::Monster,
                             20, 15, -1));
  EXPECT_DOUBLE_EQ(dm.entities().front().lightRange, 3);
  const auto directory = dm.campaign()->directory;
  Session loaded;
  ASSERT_TRUE(loaded.continueCampaign(directory / "campaign.json"))
      << loaded.error();
  EXPECT_EQ(loaded.activeScene()->lighting, lighting);
  EXPECT_DOUBLE_EQ(loaded.entities().front().lightRange, 3);
  ASSERT_TRUE(dm.setSceneGridless(id, true));
  EXPECT_FALSE(dm.setSceneLighting(id, lighting));
  EXPECT_EQ(dm.activeScene()->lighting, lighting);
  EXPECT_DOUBLE_EQ(lightRadiusPixels(*dm.activeScene(), 3), 0);
  ASSERT_TRUE(dm.setSceneGridless(id, false));
  const auto before = dm.activeScene()->lighting;
  fs::rename(directory / "scenes.json", directory / "saved-scenes.json");
  fs::create_directory(directory / "scenes.json");
  auto changed = lighting;
  changed.enabled = false;
  EXPECT_FALSE(dm.setSceneLighting(id, changed));
  EXPECT_EQ(dm.activeScene()->lighting, before);
}

TEST_F(LightingFiles, HostSyncsLiveLightingAndEmissionAndPlayersCannotEditIt) {
  Session dm, player;
  campaign(dm, 0);
  const auto scene = dm.activeSceneId();
  SceneLighting lighting{
      true, {{1, 100, 90, 12, 76, 45}}, {{1, "Brazier", 64, 128, 3}}};
  ASSERT_TRUE(dm.setSceneLighting(scene, lighting));
  ASSERT_TRUE(dm.createEntity("Lantern bearer", 1, EntityKind::Npc, 10, 8, 3));
  ASSERT_TRUE(dm.setTokenVisibility({true, false}));
  ASSERT_TRUE(dm.startServer());
  const auto endpoint = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(player.join("Alice", endpoint, root));
  ASSERT_TRUE(until(dm, player, [&] { return player.inCampaign(); }));
  ASSERT_NE(player.activeScene(), nullptr);
  EXPECT_EQ(player.activeScene()->lighting, lighting);
  ASSERT_FALSE(player.entities().empty());
  EXPECT_DOUBLE_EQ(player.entities().front().lightRange, 3);
  EXPECT_EQ(player.entities().front().health,
            1); // Emission does not disclose hidden health.
  EXPECT_FALSE(player.setSceneLighting(scene, {}));
  EXPECT_FALSE(player.editEntity(dm.entities().front().id, "Lantern bearer", 1,
                                 EntityKind::Npc, 10, 8, 20));
  lighting.enabled = false;
  lighting.lights.front().name = "East brazier";
  lighting.lights.front().range = 4.5;
  lighting.walls.front() = {1, 140, 80, 24, 50, 95};
  ASSERT_TRUE(dm.setSceneLighting(scene, lighting));
  ASSERT_TRUE(dm.editEntity(dm.entities().front().id, "Lantern bearer", 1,
                            EntityKind::Npc, 10, 8, 6));
  ASSERT_TRUE(until(dm, player, [&] {
    return player.activeScene()->lighting == lighting &&
           player.entities().front().lightRange == 6;
  }));
  ASSERT_TRUE(dm.setSceneGridless(scene, true));
  ASSERT_TRUE(
      until(dm, player, [&] { return player.activeScene()->gridless; }));
  EXPECT_DOUBLE_EQ(lightRadiusPixels(*player.activeScene(), 6), 0);
  player.cancelJoin();
  ASSERT_TRUE(until(dm, player, [&] { return dm.players().size() == 1; }));
  ASSERT_TRUE(player.join("Alice", endpoint, root));
  ASSERT_TRUE(until(dm, player, [&] { return player.inCampaign(); }));
  EXPECT_EQ(player.activeScene()->lighting, lighting);
  EXPECT_DOUBLE_EQ(player.entities().front().lightRange, 6);
}

TEST_F(LightingFiles, OnlyPlayersMonsterLabelsDependOnSceneAndTokenLighting) {
  Session dm, player;
  campaign(dm, 0);
  const auto scene = dm.activeSceneId();
  ASSERT_TRUE(dm.createEntity("Goblin", 4, EntityKind::Monster, 20, 15));
  const auto monster = dm.entities().back().id;
  ASSERT_TRUE(dm.placeEntity(monster, {160, 96}));
  SceneLighting state{true, {}, {{1, "Brazier", 64, 96, 3}}};
  ASSERT_TRUE(dm.setSceneLighting(scene, state));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(
      player.join("Alice", "127.0.0.1:" + std::to_string(dm.port()), root));
  ASSERT_TRUE(until(dm, player, [&] { return player.inCampaign(); }));
  dusk::ui::UIContext ui;
  app_ui::Views views;
  BoardCamera camera;
  dusk::GraphicsContext gpu;
  app_ui::TokenTabletop hostTokens(dm, ui, views, camera, gpu);
  app_ui::TokenTabletop playerTokens(player, ui, views, camera, gpu);
  const TokenVisibility shown{true, true}, hidden{false, false};
  auto hostMonster = [&]() -> const Token & {
    return *std::find_if(
        dm.tokens().begin(), dm.tokens().end(),
        [&](const auto &token) { return token.id == monster; });
  };
  auto playerMonster = [&]() -> const Token & {
    return *std::find_if(
        player.tokens().begin(), player.tokens().end(),
        [&](const auto &token) { return token.id == monster; });
  };
  auto visibility = [&] {
    return playerTokens.labelVisibility(playerMonster(),
                                        playerTokens.lightSources());
  };
  auto syncLighting = [&] {
    return until(dm, player, [&] {
      return player.activeScene()->lighting == dm.activeScene()->lighting;
    });
  };
  EXPECT_EQ(visibility(), shown);
  state.walls.push_back({1, 100, 64, 12, 64});
  ASSERT_TRUE(dm.setSceneLighting(scene, state));
  ASSERT_TRUE(syncLighting());
  EXPECT_EQ(visibility(), hidden);
  EXPECT_EQ(
      hostTokens.labelVisibility(hostMonster(), hostTokens.lightSources()),
      shown);
  for (const auto kind : {EntityKind::Npc, EntityKind::Player}) {
    auto token = playerMonster();
    token.kind = kind;
    EXPECT_EQ(playerTokens.labelVisibility(token, playerTokens.lightSources()),
              shown);
  }
  state.lights.push_back({2, "Other brazier", 192, 96, 1.5});
  ASSERT_TRUE(dm.setSceneLighting(scene, state));
  ASSERT_TRUE(syncLighting());
  EXPECT_EQ(visibility(), shown);
  for (const TokenVisibility flags :
       {TokenVisibility{true, false}, TokenVisibility{false, true}, hidden}) {
    ASSERT_TRUE(dm.setTokenVisibility(flags));
    ASSERT_TRUE(
        until(dm, player, [&] { return player.tokenVisibility() == flags; }));
    EXPECT_EQ(visibility(), flags);
    EXPECT_EQ(
        hostTokens.labelVisibility(hostMonster(), hostTokens.lightSources()),
        flags);
  }
  ASSERT_TRUE(dm.setTokenVisibility(shown));
  ASSERT_TRUE(
      until(dm, player, [&] { return player.tokenVisibility() == shown; }));
  state.lights.clear();
  state.walls.clear();
  ASSERT_TRUE(dm.setSceneLighting(scene, state));
  ASSERT_TRUE(syncLighting());
  EXPECT_EQ(visibility(),
            hidden); // Ambient light alone does not reveal labels.
  ASSERT_TRUE(dm.createEntity("Lantern bearer", 1, EntityKind::Npc, 10, 10, 3));
  const auto lantern = dm.entities().back().id;
  ASSERT_TRUE(dm.placeEntity(lantern, {96, 96}));
  ASSERT_TRUE(
      until(dm, player, [&] { return player.tokens() == dm.tokens(); }));
  ASSERT_EQ(playerTokens.lightSources().size(), 1);
  EXPECT_DOUBLE_EQ(playerTokens.lightSources().front().radius, 128);
  EXPECT_EQ(visibility(), shown);
  ASSERT_TRUE(dm.moveToken(lantern, {352, 96}));
  ASSERT_TRUE(
      until(dm, player, [&] { return player.tokens() == dm.tokens(); }));
  EXPECT_EQ(visibility(), hidden);
  ASSERT_TRUE(dm.removeToken(lantern));
  ASSERT_TRUE(
      until(dm, player, [&] { return player.tokens() == dm.tokens(); }));
  EXPECT_TRUE(playerTokens.lightSources()
                  .empty()); // Unplaced emitters do not light the board.
  state.enabled = false;
  ASSERT_TRUE(dm.setSceneLighting(scene, state));
  ASSERT_TRUE(syncLighting());
  EXPECT_EQ(visibility(), shown);
}

TEST(LightingProtocol, BoundsAndValidatesSceneLightingAndLegacyDefaults) {
  Scene scene{1, "Arena", "scenes/map.png", 64};
  for (uint32_t i = 1; i <= MaxSceneWalls; ++i)
    scene.lighting.walls.push_back({i, double(i), 90, 12, 76, double(i % 360)});
  for (uint32_t i = 1; i <= MaxSceneLights; ++i)
    scene.lighting.lights.push_back(
        {i, std::string(MaxLightNameBytes, 'L'), double(i), 128, 3});
  net::EventParser parser;
  auto packet =
      parser.serialize(SceneSync{SceneSyncKind::Entry, 1, 0, 0, scene});
  ASSERT_TRUE(packet);
  EXPECT_LT(packet->size(), net::Packet::maxPayloadSize);
  auto decoded = parser.parse<SceneSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->scene, scene);
  scene.lighting.lights.push_back(scene.lighting.lights.front());
  EXPECT_FALSE(
      parser.serialize(SceneSync{SceneSyncKind::Entry, 1, 0, 0, scene}));
  auto legacy = Scene{1, "Old arena", "scenes/old.png", 64};
  auto old = parser.serialize(SceneSync{SceneSyncKind::Entry, 2, 0, 0, legacy});
  ASSERT_TRUE(old);
  // Remove the complete optional lighting extension, leaving the previous
  // format.
  net::Packet previous(net::EventType::VTT_SCENE_SYNC);
  ASSERT_TRUE(previous.writeBytes(old->bytes().subspan(
      net::Packet::headerSize, old->size() - net::Packet::headerSize - 6)));
  auto restored = parser.parse<SceneSync>(previous);
  ASSERT_TRUE(restored);
  EXPECT_EQ(restored->scene.lighting, SceneLighting{});
  // Version 1 lighting records contain no angle and default to zero degrees.
  net::Packet versionOne(net::EventType::VTT_SCENE_SYNC);
  ASSERT_TRUE(
      versionOne.writeBytes(previous.bytes().subspan(net::Packet::headerSize)));
  ASSERT_TRUE(versionOne.writeU8(1));
  ASSERT_TRUE(versionOne.writeU8(1));
  ASSERT_TRUE(versionOne.writeU16(1));
  ASSERT_TRUE(versionOne.writeU32(7));
  for (double value : {100., 90., 12., 76.})
    ASSERT_TRUE(versionOne.writeU64(std::bit_cast<uint64_t>(value)));
  ASSERT_TRUE(versionOne.writeU16(0));
  auto oldLighting = parser.parse<SceneSync>(versionOne);
  ASSERT_TRUE(oldLighting);
  EXPECT_EQ(oldLighting->scene.lighting,
            (SceneLighting{true, {{7, 100, 90, 12, 76, 0}}, {}}));
  // A partial extension cannot be mistaken for a valid complete snapshot.
  net::Packet truncated(net::EventType::VTT_SCENE_SYNC);
  ASSERT_TRUE(truncated.writeBytes(packet->bytes().subspan(
      net::Packet::headerSize, packet->size() - net::Packet::headerSize - 1)));
  EXPECT_FALSE(parser.parse<SceneSync>(truncated));
}

TEST(LightingGpu, ShadowsAreIndependentAndTheUiIsNotDarkened) {
  using namespace dusk;
  GraphicsContext gpu;
  if (!gpu.init(256, 256,
                fs::path(PDF_TEST_SOURCE_DIR) /
                    "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << "GPU unavailable: " << SDL_GetError();
  app_ui::LightingRenderer lighting;
  ASSERT_TRUE(lighting.init(gpu, APP_LIGHT_SHADER_PATH)) << SDL_GetError();
  auto &renderer = gpu.renderer();
  BoardCamera camera;
  camera.resize(256, 256);
  camera.setBoard(256, 256);
  Scene scene{1, "Arena", "scenes/map.png", 64};
  scene.lighting = {true, {{1, 100, 90, 12, 76}}, {}};
  std::vector<app_ui::RenderLight> lights{{{64, 128}, 110}};
  std::vector<Uint8> pixels;
  int width = 256, height = 256;
  Point offset{};
  auto render = [&](Rect clip) {
    auto frame = renderer.begin();
    ASSERT_TRUE(frame);
    ASSERT_EQ(frame->getSwapchainTarget().width(), width);
    ASSERT_EQ(frame->getSwapchainTarget().height(), height);
    ASSERT_TRUE(lighting.prepare(renderer, *frame, camera,
                                 {float(width), float(height)}, scene, lights,
                                 offset));
    auto result = renderer.createPostProcessingTarget(*frame, width, height);
    ASSERT_FALSE(result.error());
    auto &target = frame->getPostProcessingTarget(result.id());
    target.clear().color(Color::white()).beginPass();
    ASSERT_TRUE(lighting.draw(*frame, target, clip));
    target.endPass();
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = width * height * 4;
    auto *device = gpu.getDevice().pointer();
    auto *download = SDL_CreateGPUTransferBuffer(device, &info);
    ASSERT_NE(download, nullptr);
    auto *copy = SDL_BeginGPUCopyPass(frame->getCommandBuffer());
    ASSERT_NE(copy, nullptr);
    SDL_GPUTextureRegion region{};
    region.texture = target.getTexture();
    region.w = width;
    region.h = height;
    region.d = 1;
    SDL_GPUTextureTransferInfo transfer{};
    transfer.transfer_buffer = download;
    SDL_DownloadFromGPUTexture(copy, &region, &transfer);
    SDL_EndGPUCopyPass(copy);
    ASSERT_TRUE(renderer.render(*frame));
    ASSERT_TRUE(SDL_WaitForGPUIdle(device));
    const auto *data = static_cast<const Uint8 *>(
        SDL_MapGPUTransferBuffer(device, download, false));
    ASSERT_NE(data, nullptr);
    pixels.assign(data, data + info.size);
    SDL_UnmapGPUTransferBuffer(device, download);
    SDL_ReleaseGPUTransferBuffer(device, download);
  };
  auto pixel = [&](Point world) {
    auto p = camera.toScreen(world);
    p.x += offset.x;
    p.y += offset.y;
    return pixels[(size_t(p.y) * width + size_t(p.x)) * 4];
  };
  render({0, 0, 192, 256});
  ASSERT_FALSE(pixels.empty());
  EXPECT_GT(pixel({80, 128}), 200);
  EXPECT_LT(pixel({128, 128}), 25); // In the left light's wall shadow.
  EXPECT_EQ(pixels[(128 * 256 + 240) * 4], 255); // Outside the board clip.
  lights = {{{106, 64}, 260}};
  render({0, 0, 256, 256});
  EXPECT_GT(pixel({150, 150}), 100);
  scene.lighting.walls.front().rotation = 90;
  render({0, 0, 256, 256});
  EXPECT_LT(pixel({150, 150}), 25); // Rotating the wall moves its shadow.
  EXPECT_LT(pixel({140, 128}), pixel({140, 100}));
  lights = {{{106, 95}, 80}};
  render({0, 0, 256, 256});
  EXPECT_GT(pixel({106, 80}),
            180); // Outside the rotated wall, inside its old box.
  lights = {{{140, 128}, 80}};
  render({0, 0, 256, 256});
  EXPECT_LT(pixel({140, 100}), 25); // Embedded in the actual rotated rectangle.
  scene.lighting.walls.front().rotation = 45;
  lights = {{{64, 128}, 110}};
  render({0, 0, 256, 256});
  EXPECT_LT(pixel({140, 128}), 25);
  EXPECT_GT(pixel({80, 100}),
            100); // Arbitrary-angle shadows use the same corners.
  scene.lighting.walls.front().rotation = 0;
  lights = {{{64, 128}, 110}};
  lights.push_back({{144, 128}, 80});
  render({0, 0, 256, 256});
  EXPECT_GT(pixel({128, 128}),
            180); // A second light can illuminate that shadow.
  EXPECT_LT(pixel({106, 128}), 25); // The solid wall itself remains occluded.
  lights = {{{64, 64}, 80}};
  render({0, 0, 256, 256});
  EXPECT_GT(pixel({64, 64}), 240);
  EXPECT_LT(pixel({64, 192}),
            25); // The mask follows board coordinates without a Y flip.
  lights.assign(24, {{64, 128}, 110});
  render({0, 0, 256, 256});
  EXPECT_GT(pixel({80, 128}),
            240); // More lights than the frame's 16-target limit.
  EXPECT_LT(pixel({128, 128}), 25);
  scene.gridless = true;
  render({0, 0, 256, 256});
  EXPECT_EQ(pixel({128, 128}), 255);
  scene.gridless = false;
  scene.lighting.enabled = false;
  render({0, 0, 256, 256});
  EXPECT_EQ(pixel({128, 128}), 255);
  scene.lighting.enabled = true;
  lights = {{{64, 64}, 80}};
  offset = {48, 64};
  camera.resize(160, 128);
  camera.pan({5, -4});
  camera.zoomAt(1, {80, 64});
  render({48, 64, 160, 128});
  EXPECT_GT(pixel({64, 64}), 240);
  EXPECT_LT(pixel({192, 192}), 25);
  EXPECT_EQ(pixels[(10 * width + 10) * 4], 255);
  offset = {};
  camera.reset();
  for (const auto size : {Size{320, 192}, Size{192, 320}, Size{256, 256}}) {
    width = int(size.w);
    height = int(size.h);
    ASSERT_TRUE(SDL_SetWindowSize(
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), width, height));
    SDL_PumpEvents();
    camera.resize(width, height);
    render({0, 0, float(width), float(height)});
    EXPECT_GT(pixel({64, 64}), 235);
    EXPECT_LT(pixel({192, 192}), 25);
  }
}
