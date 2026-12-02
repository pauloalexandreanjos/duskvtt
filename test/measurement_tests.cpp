#include "board_measurements.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

using namespace vtt;
namespace fs = std::filesystem;

TEST(MeasurementGeometry, UsesCircularDiameterAndSceneGrid) {
  Scene scene{1, "Arena", "arena.png", 64};
  MeasureCircle circle{1, 1, 160, 160, 3};
  EXPECT_TRUE(circleContains(circle, scene, {160, 160}));
  EXPECT_TRUE(circleContains(circle, scene, {256, 160}));
  EXPECT_FALSE(circleContains(circle, scene, {257, 160}));
  EXPECT_FALSE(circleContains(circle, scene, {240, 240}));
  EXPECT_FALSE(circleContains(circle, scene, {NAN, 160}));
  scene.id = 2;
  EXPECT_FALSE(circleContains(circle, scene, {160, 160}));
  scene.id = 1;
  scene.gridless = true;
  EXPECT_FALSE(circleContains(circle, scene, {160, 160}));
  scene.gridless = false;
  scene.tileSize = 0;
  EXPECT_FALSE(circleContains(circle, scene, {160, 160}));
  EXPECT_EQ(formatMovementDistance(2.5 * circle.tiles, DistanceUnit::Mt),
            "7.50 mt");
}

TEST(MeasurementGeometry, LineUsesStraightDistanceAndSceneUnits) {
  Scene scene{1, "Arena", "arena.png", 64};
  scene.distancePerTile = 2.5;
  const MeasureLine line{1, 96, 160, 288, 416};
  ASSERT_TRUE(measureLineDistance(line, scene));
  EXPECT_DOUBLE_EQ(*measureLineDistance(line, scene), 12.5);
  EXPECT_EQ(formatMovementDistance(*measureLineDistance(line, scene),
                                   DistanceUnit::Inch),
            "12.50 inch");
  EXPECT_DOUBLE_EQ(*measureLineDistance({1, 96, 160, 128, 160}, scene), 1.25);
  EXPECT_DOUBLE_EQ(*measureLineDistance({1, 96, 160, 96, 160}, scene), 0);
  EXPECT_FALSE(measureLineDistance({2, 96, 160, 288, 416}, scene));
  EXPECT_FALSE(measureLineDistance({1, 96, 160, NAN, 416}, scene));
  scene.gridless = true;
  EXPECT_FALSE(measureLineDistance(line, scene));
  scene.gridless = false;
  scene.distancePerTile = 0;
  EXPECT_FALSE(measureLineDistance(line, scene));
}

TEST(MeasurementProtocol, RoundTripAndRejectMalformedOrForgedSnapshots) {
  net::EventParser parser;
  Measurements state{9, {{1, 1, 160.5, 320, 3}, {2, 2, 64, 64, 1}}};
  auto packet = parser.serialize(state);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<Measurements>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->revision, 9);
  EXPECT_EQ(decoded->circles, state.circles);
  for (size_t size = 0; size < packet->size() - net::Packet::headerSize;
       ++size) {
    net::Packet truncated(net::EventType::VTT_MEASUREMENTS);
    ASSERT_TRUE(truncated.writeBytes(
        packet->bytes().subspan(net::Packet::headerSize, size)));
    // Omitting the new optional-line flag leaves a valid legacy snapshot.
    if (size + 1 == packet->size() - net::Packet::headerSize)
      EXPECT_TRUE(parser.parse<Measurements>(truncated));
    else
      EXPECT_FALSE(parser.parse<Measurements>(truncated));
  }
  net::EventManager<4, Join, ChatSubmit> server;
  EXPECT_EQ(server.route(*packet, 1), net::RouteResult::unsupportedType);
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<Measurements>(*packet));
  for (auto bad :
       std::vector<MeasureCircle>{{0, 1, 1, 1, 1},
                                  {1, 0, 1, 1, 1},
                                  {1, 1, NAN, 1, 1},
                                  {1, 1, 1, INFINITY, 1},
                                  {1, 1, -1, 1, 1},
                                  {1, 1, 1, 1, 0},
                                  {1, 1, 1, 1, MaxMeasureTiles + 1}}) {
    EXPECT_FALSE(parser.serialize(Measurements{1, {bad}}));
    net::Packet malformed(net::EventType::VTT_MEASUREMENTS);
    malformed.writeU64(1);
    malformed.writeU16(1);
    malformed.writeU32(bad.id);
    malformed.writeU32(bad.scene);
    malformed.writeU64(std::bit_cast<uint64_t>(bad.x));
    malformed.writeU64(std::bit_cast<uint64_t>(bad.y));
    malformed.writeU16(bad.tiles);
    EXPECT_FALSE(parser.parse<Measurements>(malformed));
  }
  EXPECT_FALSE(parser.serialize(Measurements{0, {}}));
  EXPECT_FALSE(
      parser.serialize(Measurements{1, {state.circles[0], state.circles[0]}}));
  state.circles.clear();
  for (uint32_t i = 1; i <= MaxMeasureCircles; ++i)
    state.circles.push_back({i, 1, 32, 32, 1});
  ASSERT_TRUE(parser.serialize(state));
  state.circles.push_back({65, 1, 32, 32, 1});
  EXPECT_FALSE(parser.serialize(state));
}

TEST(MeasurementProtocol, LineRoundTripsAndRejectsInvalidCoordinatesAndFlags) {
  net::EventParser parser;
  Measurements state{3, {}, MeasureLine{1, 96, 160, 288.5, 416}};
  auto packet = parser.serialize(state);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<Measurements>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->line, state.line);
  for (size_t count = 0; count < packet->size() - net::Packet::headerSize;
       ++count) {
    net::Packet truncated(net::EventType::VTT_MEASUREMENTS);
    ASSERT_TRUE(truncated.writeBytes(
        packet->bytes().subspan(net::Packet::headerSize, count)));
    const auto parsed = parser.parse<Measurements>(truncated);
    if (count == 10) {
      ASSERT_TRUE(
          parsed); // Revision and zero circles, before the new line flag.
      EXPECT_FALSE(parsed->line);
    } else
      EXPECT_FALSE(parsed);
  }
  auto bytes =
      std::vector<uint8_t>(packet->bytes().begin(), packet->bytes().end());
  bytes[net::Packet::headerSize + 10] = 2;
  auto malformed = net::Packet::fromBytes(bytes);
  ASSERT_TRUE(malformed);
  EXPECT_FALSE(parser.parse<Measurements>(*malformed));
  for (const auto &line : std::vector<MeasureLine>{{0, 1, 1, 1, 1},
                                                   {1, -1, 1, 1, 1},
                                                   {1, 1, INFINITY, 1, 1},
                                                   {1, 1, 1, NAN, 1},
                                                   {1, 1, 1, 1, -1},
                                                   {1, 1, 1, 1000001, 1}})
    EXPECT_FALSE(parser.serialize(Measurements{1, {}, line}));
}

class MeasurementSession : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-measurements-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
    std::ofstream(root / "map.png") << "scene bytes";
  }
  void TearDown() override {
    fs::remove_all(root);
    enet_deinitialize();
  }
  void prepare(Session &dm) {
    ASSERT_TRUE(dm.newCampaign("Measurements", 0, root));
    ASSERT_TRUE(dm.createScene("Arena", root / "map.png"));
    ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  }
  void prepareUi(dusk::ui::UIContext &ui, app_ui::Views &views,
                 BoardCamera &camera) {
    views.game = ui.createView("Game");
    views.gameWorkspace = ui.createContainer(1280, 800);
    ASSERT_TRUE(ui.addInnerContainer(ui.rootContainer(views.game),
                                     views.gameWorkspace, {0, 0, 1280, 800}));
    ui.setViewport(1280, 800);
    ui.changeView(views.game);
    ui.update();
    camera.setBoard(1024, 768);
  }
  void startMeasure(app_ui::BoardMeasurements &tool, dusk::ui::UIContext &ui,
                    BoardCamera &camera, Point world, uint32_t action) {
    const auto screen = camera.toScreen(world);
    SDL_Event right{};
    right.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    right.button.button = SDL_BUTTON_RIGHT;
    right.button.x = screen.x;
    right.button.y = screen.y;
    auto menu = tool.menuItems(right, false);
    const auto item =
        std::find_if(menu.begin(), menu.end(),
                     [&](const auto &item) { return item.actionId == action; });
    ASSERT_NE(item, menu.end());
    ASSERT_TRUE(tool.boardPointer(right, false, menu));
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = SDLK_HOME;
    ui.processEvent(key);
    key.key.key = SDLK_DOWN;
    for (auto it = menu.begin(); it != item; ++it)
      ui.processEvent(key);
    key.key.key = SDLK_RETURN;
    ui.processEvent(key);
    for (const auto &event : ui.drainEvents())
      tool.action(event);
    ASSERT_TRUE(tool.localMeasure());
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    do {
      for (auto *session : sessions)
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < end);
    return false;
  }
};

TEST_F(MeasurementSession, GmControlsWholeTileDiameterAndSessionLifetime) {
  Session dm;
  prepare(dm);
  EXPECT_FALSE(dm.createMeasureCircle({NAN, 3}));
  EXPECT_FALSE(dm.createMeasureCircle({-1, 3}));
  ASSERT_TRUE(dm.createMeasureCircle({70, 130}));
  const auto first = dm.measurements().circles.front();
  EXPECT_EQ(first.x, 96);
  EXPECT_EQ(first.y, 160);
  EXPECT_EQ(first.tiles, 1);
  ASSERT_TRUE(dm.resizeMeasureCircle(first.id, 1));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 2);
  ASSERT_TRUE(dm.resizeMeasureCircle(first.id, INT_MIN));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 1);
  const auto revision = dm.measurements().revision;
  ASSERT_TRUE(dm.resizeMeasureCircle(first.id, -1));
  EXPECT_EQ(dm.measurements().revision, revision);
  ASSERT_TRUE(dm.resizeMeasureCircle(first.id, INT_MAX));
  EXPECT_EQ(dm.measurements().circles.front().tiles, MaxMeasureTiles);
  ASSERT_TRUE(dm.createScene("Other", root / "map.png", {.gridless = true}));
  ASSERT_TRUE(dm.selectScene(dm.scenes().back().id));
  EXPECT_FALSE(dm.createMeasureCircle({32, 32}));
  EXPECT_FALSE(dm.resizeMeasureCircle(first.id, 1));
  EXPECT_FALSE(dm.removeMeasureCircle(first.id));
  ASSERT_TRUE(dm.selectScene(first.scene));
  ASSERT_TRUE(dm.removeMeasureCircle(first.id));
  EXPECT_TRUE(dm.measurements().circles.empty());
  for (size_t i = 0; i < MaxMeasureCircles; ++i)
    ASSERT_TRUE(dm.createMeasureCircle({32, 32}));
  EXPECT_FALSE(dm.createMeasureCircle({32, 32}));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(dm.stopServer());
  EXPECT_TRUE(dm.measurements().circles.empty());
}

TEST_F(MeasurementSession, SharedWithPlayersAndLateJoinersButOnlyGmCanModify) {
  Session dm, alice, bob;
  prepare(dm);
  ASSERT_TRUE(dm.createMeasureCircle({32, 32}));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() &&
           alice.measurements().circles == dm.measurements().circles;
  }));
  EXPECT_FALSE(alice.createMeasureCircle({32, 32}));
  EXPECT_FALSE(alice.resizeMeasureCircle(1, 1));
  EXPECT_FALSE(alice.removeMeasureCircle(1));
  EXPECT_FALSE(
      alice.setSharedMeasureLine({dm.activeSceneId(), 32, 32, 96, 32}));
  EXPECT_FALSE(alice.clearSharedMeasureLine());
  ASSERT_TRUE(dm.resizeMeasureCircle(1, 3));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.measurements().circles == dm.measurements().circles;
  }));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() &&
           bob.measurements().circles == dm.measurements().circles;
  }));
  ASSERT_TRUE(dm.removeMeasureCircle(1));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.measurements().circles.empty() &&
           bob.measurements().circles.empty();
  }));
}

TEST_F(MeasurementSession, ContextMenuAndWheelUseBoardCoordinatesAndRespectUi) {
  using namespace dusk::ui;
  Session dm;
  prepare(dm);
  UIContext ui;
  app_ui::Views views;
  views.game = ui.createView("Game");
  views.gameWorkspace = ui.createContainer(1280, 800);
  ASSERT_TRUE(ui.addInnerContainer(ui.rootContainer(views.game),
                                   views.gameWorkspace, {0, 0, 1280, 800}));
  ui.setViewport(1280, 800);
  ui.changeView(views.game);
  ui.update();
  BoardCamera camera;
  camera.setBoard(1024, 768);
  app_ui::BoardMeasurements marks(dm, ui, views, camera);
  marks.setBoardSize({1024, 768});
  const auto mouse = camera.toScreen({352, 352});
  SDL_Event right{};
  right.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  right.button.button = SDL_BUTTON_RIGHT;
  right.button.x = mouse.x;
  right.button.y = mouse.y;
  EXPECT_TRUE(marks.menuItems(right, true).empty());
  auto menu = marks.menuItems(right, false);
  ASSERT_EQ(menu.size(), 3);
  EXPECT_EQ(menu[1].text, "Measure");
  EXPECT_EQ(menu[2].text, "Measure shared");
  ASSERT_TRUE(marks.boardPointer(right, false, menu));
  // Exercise the UI's actual menu selection, including its context ID.
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_HOME;
  ui.processEvent(key);
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  for (const auto &action : ui.drainEvents())
    marks.action(action);
  ASSERT_EQ(dm.measurements().circles.size(), 1);
  EXPECT_EQ(dm.measurements().circles.front().x, 352);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = mouse.x;
  wheel.wheel.mouse_y = mouse.y;
  wheel.wheel.y = 1;
  const auto scale = camera.scale();
  ASSERT_TRUE(marks.boardPointer(wheel, false));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 2);
  EXPECT_EQ(camera.scale(), scale);
  wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
  ASSERT_TRUE(marks.boardPointer(wheel, false));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 1);
  ASSERT_TRUE(marks.boardPointer(wheel, false));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 1);
  wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
  wheel.wheel.y = .5f;
  ASSERT_TRUE(marks.boardPointer(wheel, false));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 1);
  ASSERT_TRUE(marks.boardPointer(wheel, false));
  EXPECT_EQ(dm.measurements().circles.front().tiles, 2);
  EXPECT_FALSE(marks.boardPointer(wheel, true));
  views.exitModalOpen = true;
  EXPECT_FALSE(marks.boardPointer(wheel, false));
  views.exitModalOpen = false;
  auto outside = camera.toScreen({900, 700});
  wheel.wheel.mouse_x = outside.x;
  wheel.wheel.mouse_y = outside.y;
  EXPECT_FALSE(marks.boardPointer(wheel, false));
  camera.pan({20, 30});
  const auto moved = camera.toScreen({352, 352});
  right.button.x = moved.x;
  right.button.y = moved.y;
  menu = marks.menuItems(right, false);
  ASSERT_EQ(menu.size(), 4);
  EXPECT_EQ(menu[1].text, "Remove measure mark");
  ASSERT_TRUE(marks.boardPointer(right, false, menu));
  key.key.key = SDLK_HOME;
  ui.processEvent(key);
  key.key.key = SDLK_DOWN;
  ui.processEvent(key);
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  for (const auto &action : ui.drainEvents())
    marks.action(action);
  EXPECT_TRUE(dm.measurements().circles.empty());
  menu = marks.menuItems(right, false);
  ASSERT_TRUE(marks.boardPointer(right, false, menu));
  ASSERT_TRUE(dm.createScene("Town", root / "map.png"));
  ASSERT_TRUE(dm.selectScene(dm.scenes().back().id));
  marks.poll();
  EXPECT_FALSE(ui.contextMenuOpen());
  marks.action(
      {UIEventType::ContextMenuSelected, {}, app_ui::CreateMeasureCircle, 0});
  EXPECT_TRUE(dm.measurements().circles.empty());
}

TEST_F(MeasurementSession,
       LocalRulerTracksMouseAndEitherClickDismissesAnywhere) {
  using namespace dusk::ui;
  Session dm;
  prepare(dm);
  ASSERT_TRUE(
      dm.setSceneTileDistance(dm.activeSceneId(), 2.5, DistanceUnit::Inch));
  UIContext ui;
  app_ui::Views views;
  BoardCamera camera;
  prepareUi(ui, views, camera);
  app_ui::BoardMeasurements tool(dm, ui, views, camera);
  tool.setBoardSize({1024, 768});
  const auto revision = dm.measurements().revision;
  startMeasure(tool, ui, camera, {70, 130}, app_ui::MeasureDistance);
  ASSERT_TRUE(tool.localMeasure());
  EXPECT_EQ(tool.localMeasure()->x, 96);
  EXPECT_EQ(tool.localMeasure()->y, 160);
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  const auto end = camera.toScreen({288, 416});
  motion.motion.x = end.x;
  motion.motion.y = end.y;
  tool.pointer(motion);
  tool.poll();
  ASSERT_TRUE(tool.localMeasure());
  EXPECT_NEAR(tool.localMeasure()->endX, 288, .001);
  EXPECT_NEAR(tool.localMeasure()->endY, 416, .001);
  EXPECT_NEAR(*measureLineDistance(*tool.localMeasure(), *dm.activeScene()),
              12.5, .001);
  EXPECT_FALSE(dm.measurements().line);
  EXPECT_EQ(dm.measurements().revision, revision);
  camera.pan({20, 30});
  camera.zoomAt(1, {640, 400});
  tool.poll();
  EXPECT_EQ(tool.localMeasure()->x, 96);
  const auto snapped = tokenDropPoint(camera.toWorld(end), {1024, 768}, 64);
  ASSERT_TRUE(snapped);
  EXPECT_NEAR(tool.localMeasure()->endX, snapped->x, .001);
  // The dismissal path runs before UI hit testing, including over controls.
  auto overlay = ui.createContainer(100, 100);
  ui.setHitBackground(overlay, true);
  ASSERT_TRUE(
      ui.addInnerContainer(views.gameWorkspace, overlay, {0, 0, 100, 100}));
  ui.update();
  SDL_Event click{};
  click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  click.button.button = SDL_BUTTON_LEFT;
  click.button.x = click.button.y = 10;
  ASSERT_TRUE(ui.hitTest(10, 10).valid());
  EXPECT_TRUE(tool.pointer(click));
  EXPECT_FALSE(tool.localMeasure());
  startMeasure(tool, ui, camera, {352, 352}, app_ui::MeasureDistance);
  click.button.button = SDL_BUTTON_RIGHT;
  EXPECT_TRUE(tool.pointer(click));
  EXPECT_FALSE(tool.localMeasure());
  EXPECT_FALSE(ui.contextMenuOpen());
  startMeasure(tool, ui, camera, {352, 352}, app_ui::MeasureDistance);
  views.entityModalOpen = true;
  tool.poll();
  EXPECT_FALSE(tool.localMeasure());
  views.entityModalOpen = false;
  startMeasure(tool, ui, camera, {352, 352}, app_ui::MeasureDistance);
  ASSERT_TRUE(dm.setSceneGridless(dm.activeSceneId(), true));
  tool.poll();
  EXPECT_FALSE(tool.localMeasure());
}

TEST_F(MeasurementSession,
       RulerSnapsToTileCentersAndCtrlUsesPreciseMousePosition) {
  using namespace dusk::ui;
  struct RestoreModifiers {
    SDL_Keymod saved = SDL_GetModState();
    ~RestoreModifiers() { SDL_SetModState(saved); }
  } restoreModifiers;
  SDL_SetModState(SDL_KMOD_NONE);
  Session dm;
  prepare(dm);
  UIContext ui;
  app_ui::Views views;
  BoardCamera camera;
  prepareUi(ui, views, camera);
  app_ui::BoardMeasurements tool(dm, ui, views, camera);
  tool.setBoardSize({1024, 768});
  startMeasure(tool, ui, camera, {70, 130}, app_ui::MeasureDistanceShared);
  ASSERT_TRUE(tool.localMeasure());
  EXPECT_EQ(tool.localMeasure()->endX, 96);
  EXPECT_EQ(tool.localMeasure()->endY, 160);
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  auto screen = camera.toScreen({275, 401});
  motion.motion.x = screen.x;
  motion.motion.y = screen.y;
  tool.pointer(motion);
  EXPECT_EQ(tool.localMeasure()->endX, 288);
  EXPECT_EQ(tool.localMeasure()->endY, 416);
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_LCTRL;
  SDL_SetModState(SDL_KMOD_LCTRL);
  tool.pointer(key); // Modifier changes apply even when the mouse stays still.
  EXPECT_NEAR(tool.localMeasure()->endX, 275, .001);
  EXPECT_NEAR(tool.localMeasure()->endY, 401, .001);
  tool.poll();
  EXPECT_NEAR(tool.localMeasure()->endX, 275, .001);
  screen = camera.toScreen({301, 437});
  motion.motion.x = screen.x;
  motion.motion.y = screen.y;
  tool.pointer(motion);
  EXPECT_NEAR(tool.localMeasure()->endX, 301, .001);
  EXPECT_NEAR(tool.localMeasure()->endY, 437, .001);
  SDL_SetModState(SDL_KMOD_NONE);
  key.type = SDL_EVENT_KEY_UP;
  tool.pointer(key);
  EXPECT_EQ(tool.localMeasure()->endX, 288);
  EXPECT_EQ(tool.localMeasure()->endY, 416);
  SDL_SetModState(SDL_KMOD_RCTRL);
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_RCTRL;
  tool.pointer(key);
  EXPECT_NEAR(tool.localMeasure()->endX, 301, .001);
  SDL_SetModState(SDL_KMOD_NONE);
  key.type = SDL_EVENT_KEY_UP;
  tool.pointer(key);
  // Edge tiles and points exactly on the image border keep the last tile
  // center.
  screen = camera.toScreen({1024, 768});
  motion.motion.x = screen.x;
  motion.motion.y = screen.y;
  tool.pointer(motion);
  EXPECT_EQ(tool.localMeasure()->endX, 992);
  EXPECT_EQ(tool.localMeasure()->endY, 736);
  tool.setBoardSize({1000, 750});
  screen = camera.toScreen({998, 749});
  motion.motion.x = screen.x;
  motion.motion.y = screen.y;
  tool.pointer(motion);
  EXPECT_EQ(tool.localMeasure()->endX, 992);
  EXPECT_EQ(tool.localMeasure()->endY, 736);
  EXPECT_EQ(tool.localMeasure()->x, 96);
  EXPECT_EQ(tool.localMeasure()->y, 160);
}

TEST_F(MeasurementSession,
       PlayerRulerIsLocalAndSharedRulerUpdatesAndClearsForEveryone) {
  using namespace dusk::ui;
  Session dm, alice, late;
  prepare(dm);
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.activeScene() &&
           alice.activeScene()->allowsTokens();
  }));
  UIContext playerUi, dmUi;
  app_ui::Views playerViews, dmViews;
  BoardCamera playerCamera, dmCamera;
  prepareUi(playerUi, playerViews, playerCamera);
  prepareUi(dmUi, dmViews, dmCamera);
  app_ui::BoardMeasurements playerTool(alice, playerUi, playerViews,
                                       playerCamera),
      dmTool(dm, dmUi, dmViews, dmCamera);
  playerTool.setBoardSize({1024, 768});
  dmTool.setBoardSize({1024, 768});
  const auto screen = playerCamera.toScreen({352, 352});
  SDL_Event right{};
  right.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  right.button.button = SDL_BUTTON_RIGHT;
  right.button.x = screen.x;
  right.button.y = screen.y;
  auto playerMenu = playerTool.menuItems(right, false);
  ASSERT_EQ(playerMenu.size(), 1);
  EXPECT_EQ(playerMenu.front().text, "Measure");
  startMeasure(playerTool, playerUi, playerCamera, {352, 352},
               app_ui::MeasureDistance);
  EXPECT_FALSE(dm.measurements().line);
  EXPECT_FALSE(alice.measurements().line);
  startMeasure(dmTool, dmUi, dmCamera, {70, 130},
               app_ui::MeasureDistanceShared);
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.measurements().line == dm.measurements().line;
  }));
  ASSERT_TRUE(alice.measurements().line);
  EXPECT_TRUE(playerTool.localMeasure()); // Local and shared rulers coexist.
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  const auto end = dmCamera.toScreen({288, 416});
  motion.motion.x = end.x;
  motion.motion.y = end.y;
  dmTool.pointer(motion);
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    dmTool.poll();
    return alice.measurements().line == dmTool.localMeasure();
  }));
  EXPECT_NEAR(alice.measurements().line->endX, 288, .001);
  ASSERT_TRUE(late.join("Late", address, root));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return late.inCampaign() &&
           late.measurements().line == dm.measurements().line;
  }));
  // A player's dismissal clears only their own local ruler.
  EXPECT_TRUE(playerTool.pointer(right));
  EXPECT_FALSE(playerTool.localMeasure());
  EXPECT_TRUE(dm.measurements().line);
  right.button.x = right.button.y = 10;
  EXPECT_TRUE(dmTool.pointer(right));
  EXPECT_FALSE(dmTool.localMeasure());
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return !alice.measurements().line && !late.measurements().line;
  }));
  startMeasure(dmTool, dmUi, dmCamera, {352, 352},
               app_ui::MeasureDistanceShared);
  ASSERT_TRUE(dm.createScene("Other", root / "map.png"));
  ASSERT_TRUE(dm.selectScene(dm.scenes().back().id));
  dmTool.poll();
  EXPECT_FALSE(dmTool.localMeasure());
  EXPECT_FALSE(dm.measurements().line);
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return !alice.measurements().line && !late.measurements().line;
  }));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  startMeasure(dmTool, dmUi, dmCamera, {352, 352},
               app_ui::MeasureDistanceShared);
  ASSERT_TRUE(dm.stopServer());
  dmTool.poll();
  EXPECT_FALSE(dmTool.localMeasure());
  EXPECT_FALSE(dm.measurements().line);
}
