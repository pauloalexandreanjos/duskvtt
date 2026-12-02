#include "app_ui.hpp"
#include "roll_requests.hpp"
#include "board_lighting.hpp"
#include "scene_editor.hpp"
#include <gtest/gtest.h>
#include <chrono>
#include <fstream>
#include <limits>
#include <thread>

template <class Done>
static bool pollRollSessions(std::initializer_list<vtt::Session *> sessions, Done done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  do {
    for (auto *session : sessions) session->poll();
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  } while (std::chrono::steady_clock::now() < deadline);
  return false;
}

using namespace dusk;
using namespace dusk::ui;

class AppUiTest : public testing::Test {
protected:
  UIContext ui;
  app_ui::Views views{};
  JsonDocument theme;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    theme.fonts["quest-large"] = INVALID_FONT;
    theme.styles["button"]["default"] = ui.createStyle();
    theme.styles["button"]["alt"] = ui.createStyle();
    theme.styles["button"]["simple"] = ui.createStyle();
    theme.styles["button"]["zoom"] = ui.createStyle();
    Style noBackground;
    noBackground.noBackground = true;
    theme.styles["button"]["none"] = ui.createStyle(noBackground);
    noBackground.iconColors.emplace().hover = Color(1, .78f, .2f, 1);
    noBackground.iconColors->pressed = Color(.5f, .5f, .5f, 1);
    theme.styles["button"]["zoom-icon"] = ui.createStyle(noBackground);
    theme.resources["close"] =
        ui.createResource(INVALID_TEXTURE_ID, {24, 96, 24, 24});
    theme.resources["arrow-down-left"] =
        ui.createResource(INVALID_TEXTURE_ID, {96, 120, 24, 24});
    theme.resources["minus"] =
        ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
    theme.resources["plus"] =
        ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
    for (const auto *name : {"zoom-in", "zoom-out"})
      theme.resources[name] = ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
    theme.resources["noface"] = ui.createResource(INVALID_TEXTURE_ID, {458, 26, 840, 840});
    theme.resources["new"] =
        ui.createResource(INVALID_TEXTURE_ID, {48, 96, 24, 24});
    for (const auto *name : {"door-open", "door-closed", "map", "hammer",
                             "clipboard", "arrow-up-right", "dice",
                             "dice-cancel", "music-note", "torch"})
      theme.resources[name] = ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
    for (const auto sides : vtt::AnimatedDiceSides)
      theme.resources["die-d" + std::to_string(sides)] =
          ui.createResource(INVALID_TEXTURE_ID, {0, 0, 48, 48});
    theme.styles["window"]["default-window"] = ui.createStyle();
    theme.styles["container"]["basic-container"] = ui.createStyle();
    theme.styles["container"]["players-online"] = ui.createStyle(noBackground);
    Style chat;
    chat.backgroundType = BackgroundType::SolidColor;
    chat.backgroundColor = Color(0, 0, 0, .5f);
    theme.styles["container"]["chat-container"] = ui.createStyle(chat);
    theme.styles["input"]["default"] = ui.createStyle();
    theme.styles["combo"]["default"] = ui.createStyle();
    theme.styles["checkbox"]["default"] = ui.createStyle();
    theme.styles["label"]["default"] = ui.createStyle();
    theme.styles["label"]["title"] = ui.createStyle();
    theme.styles["label"]["error"] = ui.createStyle();
    Style system;
    system.text = Color(.45f, .8f, 1, 1);
    theme.styles["label"]["system"] = ui.createStyle(system);
    Style roll;
    roll.text = Color(1, .82f, .35f, 1);
    theme.styles["label"]["roll"] = ui.createStyle(roll);
    theme.styles["scrollbar"]["track"] = ui.createStyle();
    theme.styles["scrollbar"]["thumb"] = ui.createStyle();
    ui.setViewport(1280, 800);
    ASSERT_TRUE(app_ui::build(ui, theme, views));
    ui.update();
  }
  void TearDown() override { enet_deinitialize(); }
  void click(ButtonId id) {
    const auto rect = ui.element(ui.button(id)->placement)->rect;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    ui.processEvent(event);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ui.processEvent(event);
  }
  void drag(Pos start, Pos end) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = start.x;
    event.button.y = start.y;
    ASSERT_TRUE(ui.processEvent(event));
    event = {};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.state = SDL_BUTTON_LMASK;
    event.motion.x = end.x;
    event.motion.y = end.y;
    ASSERT_TRUE(ui.processEvent(event));
    ui.update();
    event = {};
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = end.x;
    event.button.y = end.y;
    ASSERT_TRUE(ui.processEvent(event));
    ui.update();
  }
  void expectColor(Color actual, vtt::PlayerColor expected) {
    EXPECT_FLOAT_EQ(actual.red(), expected.red / 255.f);
    EXPECT_FLOAT_EQ(actual.green(), expected.green / 255.f);
    EXPECT_FLOAT_EQ(actual.blue(), expected.blue / 255.f);
    EXPECT_FLOAT_EQ(actual.alpha(), 1);
  }
};

TEST_F(
    AppUiTest,
    GmRosterContextMenuCanKickWithoutAnAssignedSheetAndClosesOnRosterChanges) {
  vtt::Session dm, alice;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", "127.0.0.1:" + std::to_string(dm.port())));
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(3);
  do {
    dm.poll();
    alice.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  } while (alice.players().size() != 2 &&
           std::chrono::steady_clock::now() < deadline);
  ASSERT_EQ(dm.players().size(), 2);
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, dm);
  ui.update();
  const auto target = alice.playerId();
  auto rightClick = [&](size_t row) {
    const auto rect =
        ui.element(ui.button(views.rosterSheetButtons[row])->placement)->rect;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_RIGHT;
    event.button.x = rect.x + 20;
    event.button.y = rect.y + rect.h / 2;
    return app_ui::rosterContextPointer(ui, views, dm, event);
  };
  ASSERT_TRUE(rightClick(1));
  ASSERT_TRUE(ui.contextMenuOpen());
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_DOWN;
  ui.processEvent(key);
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  const auto events = ui.drainEvents();
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].type, UIEventType::ContextMenuSelected);
  EXPECT_EQ(events[0].actionId, app_ui::KickPlayer);
  EXPECT_EQ(events[0].contextId, target);
  ASSERT_TRUE(rightClick(0));
  key.key.key = SDLK_DOWN;
  ui.processEvent(key);
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  EXPECT_TRUE(
      ui.contextMenuOpen()); // Neither a sheet nor a kick exists for this DM.
  EXPECT_TRUE(ui.drainEvents().empty());
  ui.closeContextMenu();
  ASSERT_TRUE(rightClick(1));
  ASSERT_TRUE(dm.kickPlayer(target));
  app_ui::refresh(ui, views, dm);
  EXPECT_FALSE(ui.contextMenuOpen());
  EXPECT_FALSE(views.rosterContextPlayer);
  // Players have no roster hit targets or access to the context actions.
  app_ui::refresh(ui, views, alice);
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_RIGHT;
  EXPECT_FALSE(app_ui::rosterContextPointer(ui, views, alice, event));
}
TEST_F(AppUiTest, BuildsRoleSelectionAndBothDialogs) {
  EXPECT_EQ(ui.activeView(), views.welcome);
  EXPECT_NE(views.welcome, views.game);
  EXPECT_NE(views.dmSetup, views.playerLogin);
  EXPECT_EQ(ui.input(views.port)->text, "20912");
  EXPECT_TRUE(ui.input(views.campaignName)->text.empty());
  EXPECT_EQ(ui.input(views.address)->text, "127.0.0.1:20912");
  EXPECT_TRUE(ui.changeView(views.dmSetup));
  ui.update();
  EXPECT_TRUE(ui.button(views.continueButton)->enabled);
  click(views.continueButton);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click &&
           e.actionId == app_ui::ContinueCampaign;
  }));
}

TEST_F(AppUiTest, DmNameInputFitsTheMinimumSetupAndEnterStartsACampaign) {
  ASSERT_TRUE(ui.changeView(views.dmSetup));
  app_ui::resize(ui, views, 900, 600);
  EXPECT_EQ(ui.input(views.dmName)->text, "DM");
  const auto campaign = ui.element(ui.input(views.campaignName)->placement)->rect;
  const auto name = ui.element(ui.input(views.dmName)->placement)->rect;
  const auto port = ui.element(ui.input(views.port)->placement)->rect;
  const auto start = ui.element(ui.button(views.continueButton)->placement)->rect;
  EXPECT_LT(campaign.y + campaign.h, name.y);
  EXPECT_LT(name.y + name.h, port.y);
  EXPECT_LT(port.y + port.h, start.y);
  for (const auto rect : {campaign, name, port, start}) {
    EXPECT_GE(rect.x, 0);
    EXPECT_GE(rect.y, 0);
    EXPECT_LE(rect.x + rect.w, 900);
    EXPECT_LE(rect.y + rect.h, 600);
  }
  ASSERT_TRUE(ui.setInputText(views.dmName, "Morgana"));
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = name.x + name.w / 2;
  event.button.y = name.y + name.h / 2;
  ui.processEvent(event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  ui.drainEvents();
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_RETURN;
  ui.processEvent(event);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &event) {
    return event.type == UIEventType::Submit && event.actionId == app_ui::NewCampaign;
  }));
}

TEST_F(AppUiTest, ChosenDmNameAppearsInTheRosterAndChatWithDmColor) {
  vtt::Session session;
  ASSERT_TRUE(session.newCampaign(0, "Morgana"));
  ASSERT_TRUE(session.sendChat("Welcome!"));
  session.poll();
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, session);
  ASSERT_FALSE(views.rosterRows.empty());
  const auto *roster = ui.label(views.rosterRows.front().label);
  EXPECT_EQ(roster->text, "Morgana (DM)");
  expectColor(roster->color, vtt::DMColor);
  ASSERT_EQ(views.visibleChatRows, 1);
  const auto *chat = ui.label(views.chatRows.front().label);
  EXPECT_EQ(chat->text, "Morgana: Welcome!");
  expectColor(chat->color, vtt::DMColor);
}

TEST_F(AppUiTest, WindowCloseIconsUseOuterTitleBarsAndDismissActions) {
  struct Window {
    ViewId view;
    ButtonId close;
    uint32_t action;
  };
  for (const auto window : {
           Window{views.welcome, views.welcomeClose, app_ui::CloseApplication},
           Window{views.dmSetup, views.dmSetupClose, app_ui::Cancel},
           Window{views.playerLogin, views.loginClose, app_ui::Cancel},
           Window{views.game, views.exitClose, app_ui::CancelExit},
           Window{views.sceneEditor, views.newSceneClose, app_ui::CancelScene}}) {
    ui.changeView(window.view);
    if (window.view == views.game)
      app_ui::showExitModal(ui, views, true);
    if (window.view == views.sceneEditor)
      app_ui::showSceneModal(ui, views, true);
    for (const auto size : {Size{1280, 800}, Size{900, 600}}) {
      app_ui::resize(ui, views, size.w, size.h);
      const auto *button = ui.button(window.close);
      const auto *element = ui.element(button->placement);
      const auto frame = ui.container(element->parent)->outer;
      EXPECT_EQ(element->layer, Layer::Outer);
      EXPECT_FLOAT_EQ(element->rect.x + element->rect.w,
                      frame.x + frame.w - app_ui::DefaultWindowHeader.closeRight);
      EXPECT_FLOAT_EQ(element->rect.y, frame.y + app_ui::DefaultWindowHeader.closeY);
      EXPECT_TRUE(button->text.empty());
      EXPECT_TRUE(button->icon.valid());
      EXPECT_TRUE(ui.style(button->style)->noBackground);
      ui.drainEvents();
      click(window.close);
      const auto events = ui.drainEvents();
      EXPECT_TRUE(std::any_of(events.begin(), events.end(), [&](const auto &e) {
        return e.type == UIEventType::Click && e.actionId == window.action;
      }));
    }
  }
}

TEST_F(AppUiTest, SharedWindowHeadersReserveButtonSpaceAndRefitWithoutChangingState) {
  const auto window = ui.createContainer(280, 180);
  ASSERT_TRUE(ui.addInnerContainer(ui.rootContainer(views.game), window,
                                   {40, 60, 280, 180}));
  const auto header = app_ui::createWindowHeader(
      ui, theme, window, "Inventory", app_ui::CloseLibrary, "Close inventory", 1);
  ASSERT_TRUE(header);
  const auto restore = ui.createButton("");
  ASSERT_TRUE(ui.addButton(window, restore, Layer::Outer,
                           app_ui::windowHeaderButtonPlacement(1)));
  ui.changeView(views.game);
  for (const auto width : {280.f, 440.f}) {
    ui.setContainerSize(window, width, 180);
    ASSERT_TRUE(app_ui::positionWindowHeader(ui, header));
    ui.update();
    const auto *title = ui.element(ui.label(header.title)->placement);
    const auto *close = ui.element(ui.button(header.close)->placement);
    const auto *back = ui.element(ui.button(restore)->placement);
    EXPECT_EQ(title->layer, Layer::Outer);
    EXPECT_EQ(close->layer, Layer::Outer);
    EXPECT_LE(title->rect.x + title->rect.w, back->rect.x);
    EXPECT_NEAR(back->rect.x + back->rect.w + app_ui::DefaultWindowHeader.buttonGap,
                close->rect.x, .001f);
    EXPECT_FLOAT_EQ(back->rect.y, close->rect.y);
  }
  ui.setVisible(ui.label(header.title)->placement, false);
  ui.setEnabled(ui.button(header.close)->placement, false);
  ASSERT_TRUE(app_ui::positionWindowHeader(ui, header));
  EXPECT_FALSE(ui.element(ui.label(header.title)->placement)->placement.visible);
  EXPECT_FALSE(ui.element(ui.button(header.close)->placement)->placement.enabled);
  ui.setVisible(ui.label(header.title)->placement, true);
  ui.setEnabled(ui.button(header.close)->placement, true);
  ui.update();
  ui.drainEvents();
  click(header.close);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [&](const auto &event) {
    return event.actionId == app_ui::CloseLibrary && event.type == UIEventType::Click;
  }));
  const auto titleOnly = app_ui::createWindowHeader(ui, theme, window, "Heading");
  ASSERT_TRUE(titleOnly);
  EXPECT_FALSE(titleOnly.close.valid());
  ui.destroyContainer(window);
  EXPECT_FALSE(app_ui::positionWindowHeader(ui, header));
  EXPECT_FALSE(app_ui::createWindowHeader(ui, theme, {}, "Invalid"));
}

TEST_F(AppUiTest, CommandIconsUseFourColumnsAndShowTheirNamesAsHints) {
  vtt::Session session;
  session.newCampaign(0);
  ASSERT_TRUE(session.startServer());
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, session);
  ui.update();
  struct Command {
    ButtonId button;
    const char *icon, *name;
    size_t column, row;
  };
  const Command commands[] = {
      {views.stopServer, "door-closed", "Stop Server", 0, 0},
      {views.openSceneCreator, "map", "Scene Creator", 1, 0},
      {views.characterBuilder, "hammer", "Character Sheet Builder", 2, 0},
      {views.musicToggle, "music-note", "Music Player", 3, 0},
      {views.requestRoll, "dice", "Request Roll", 1, 1},
      {views.cancelRollRequests, "dice-cancel", "Cancel Rolls", 2, 1},
      {views.endSession, "arrow-up-right", "End Session", 3, 1},
      {views.toggleLighting, "torch", "Turn lighting on", 0, 2}};
  const auto first = ui.element(ui.button(views.stopServer)->placement)->rect;
  for (const auto &command : commands) {
    SCOPED_TRACE(command.name);
    const auto *button = ui.button(command.button);
    const auto *element = ui.element(button->placement);
    EXPECT_TRUE(button->text.empty());
    EXPECT_EQ(button->icon, theme.resources.at(command.icon));
    EXPECT_EQ(button->style, theme.styles.at("button").at("simple"));
    EXPECT_EQ(element->parent, views.commands);
    EXPECT_TRUE(element->placement.visible);
    EXPECT_FLOAT_EQ(element->rect.x, first.x + command.column * 56);
    EXPECT_FLOAT_EQ(element->rect.y, first.y + command.row * 56);
    EXPECT_FLOAT_EQ(element->rect.w, 48);
    EXPECT_FLOAT_EQ(element->rect.h, 48);
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = element->rect.x + element->rect.w / 2;
    motion.motion.y = element->rect.y + element->rect.h / 2;
    ui.processEvent(motion);
    ui.update(HintDelaySeconds + HintFadeSeconds);
    ui.buildRenderCommands();
    EXPECT_TRUE(std::any_of(ui.commands().begin(), ui.commands().end(),
                            [&](const auto &render) {
      return render.type == CommandType::DrawHint && render.text == command.name;
    }));
  }
  ASSERT_TRUE(session.stopServer());
  app_ui::refresh(ui, views, session);
  ui.update();
  const auto server = ui.element(ui.button(views.startServer)->placement)->rect;
  EXPECT_FLOAT_EQ(server.x, first.x);
  EXPECT_FLOAT_EQ(server.y, first.y);
  EXPECT_EQ(ui.button(views.startServer)->icon, theme.resources.at("door-open"));
  session.cancelJoin();
  app_ui::refresh(ui, views, session);
  ui.update();
  const auto logout = ui.element(ui.button(views.logout)->placement)->rect;
  const auto sheet = ui.element(ui.button(views.characterSheet)->placement)->rect;
  EXPECT_FLOAT_EQ(logout.y, sheet.y);
  EXPECT_FLOAT_EQ(sheet.x, logout.x + 56);
  EXPECT_EQ(ui.button(views.characterSheet)->icon, theme.resources.at("clipboard"));
}

TEST_F(AppUiTest, LightingToolsDrawSelectEditMoveAndDeleteOnlyOnGriddedScenes) {
  struct Temporary {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("duskvtt-light-tools-" + std::to_string(SDL_GetTicksNS()));
    ~Temporary() { std::error_code ec; std::filesystem::remove_all(path, ec); }
  } temporary;
  ASSERT_TRUE(std::filesystem::create_directory(temporary.path));
  const auto map = temporary.path / "map.png";
  std::ofstream(map) << "map";
  vtt::Session session;
  ASSERT_TRUE(session.newCampaign("Light tools", 20912, temporary.path));
  ASSERT_TRUE(session.createScene("Arena", map));
  const auto active = session.activeSceneId();
  ASSERT_TRUE(session.setSceneTileSize(active, 64));
  ASSERT_TRUE(session.createScene("Other arena", map));
  const auto scene = session.scenes().back().id;
  auto selected = [&]() -> const vtt::Scene & {
    return *std::find_if(session.scenes().begin(), session.scenes().end(),
                         [&](const auto &value) { return value.id == scene; });
  };
  ASSERT_TRUE(session.setSceneTileSize(scene, 64));
  ASSERT_TRUE(session.setSceneTileDistance(scene, 1.5, vtt::DistanceUnit::Mt));
  const auto viewport = app_ui::scenePreviewBounds(1280, 800);
  vtt::BoardCamera camera; camera.resize(viewport.width, viewport.height); camera.setBoard(1280, 800);
  app_ui::BoardLighting tools(session, ui, views, camera);
  ASSERT_TRUE(tools.build(theme));
  ASSERT_TRUE(ui.changeView(views.sceneEditor));
  tools.setScene(scene, viewport, {1280, 800});
  tools.poll(); app_ui::refresh(ui, views, session);
  app_ui::refreshScenes(ui, views, session.scenes(), scene); ui.update();
  EXPECT_EQ(ui.element(ui.button(views.addWall)->placement)->parent, views.editorWorkspace);
  EXPECT_EQ(ui.element(ui.button(views.addLight)->placement)->parent, views.editorWorkspace);
  EXPECT_EQ(ui.element(ui.button(views.toggleLighting)->placement)->parent, views.commands);
  EXPECT_EQ(ui.button(views.addWall)->text, "Add Wall");
  EXPECT_EQ(ui.button(views.addLight)->text, "Add Light Source");
  auto action = [&](uint32_t id) { return tools.action({UIEventType::Click, {}, id}); };
  auto event = [&](Uint32 type, vtt::Point world) {
    auto screen = camera.toScreen(world);
    screen.x += viewport.x; screen.y += viewport.y;
    SDL_Event e{}; e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
      e.motion.x = screen.x; e.motion.y = screen.y; e.motion.state = SDL_BUTTON_LMASK;
    } else {
      e.button.x = screen.x; e.button.y = screen.y; e.button.button = SDL_BUTTON_LEFT;
    }
    return e;
  };
  EXPECT_TRUE(ui.button(views.addWall)->enabled);
  ASSERT_TRUE(action(app_ui::AddSceneWall));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {800, 320})));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_MOTION, {600, 200})));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {600, 200})));
  ASSERT_EQ(selected().lighting.walls.size(), 1);
  const auto wall = selected().lighting.walls.front();
  EXPECT_NEAR(wall.x, 600, .001); EXPECT_NEAR(wall.y, 200, .001);
  EXPECT_NEAR(wall.width, 200, .001); EXPECT_NEAR(wall.height, 120, .001);
  EXPECT_TRUE(tools.panelOpen());
  EXPECT_EQ(tools.selectedWall(), wall.id);
  EXPECT_NEAR(std::stod(ui.input(tools.wallWidthInput())->text), 4.6875, .001);
  EXPECT_NEAR(std::stod(ui.input(tools.wallHeightInput())->text), 2.8125, .001);
  EXPECT_EQ(ui.input(tools.wallRotationInput())->text, "0");
  ui.setInputText(tools.wallWidthInput(), "6");
  ui.setInputText(tools.wallHeightInput(), "1.5");
  ui.setInputText(tools.wallRotationInput(), "-270");
  ASSERT_TRUE(tools.action({UIEventType::Submit, {}, app_ui::SaveSceneWall}));
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().width, 256);
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().height, 64);
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 90);
  EXPECT_EQ(ui.input(tools.wallRotationInput())->text, "90");
  const auto resized = selected().lighting;
  for (const auto invalid : {"0", "-1", "nan", "inf", "1e999", "1000000000"}) {
    ui.setInputText(tools.wallWidthInput(), invalid);
    ASSERT_TRUE(action(app_ui::SaveSceneWall));
    EXPECT_EQ(selected().lighting, resized);
  }
  ui.setInputText(tools.wallWidthInput(), "6");
  ui.setInputText(tools.wallRotationInput(), "nan");
  ASSERT_TRUE(action(app_ui::SaveSceneWall));
  EXPECT_EQ(selected().lighting, resized);
  auto cursor = camera.toScreen({900, 500});
  SDL_Event wheel{}; wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = cursor.x + viewport.x;
  wheel.wheel.mouse_y = cursor.y + viewport.y;
  wheel.wheel.y = 1;
  EXPECT_FALSE(tools.boardPointer(wheel, true)); // UI-consumed wheels stay local.
  ASSERT_TRUE(tools.boardPointer(wheel, false));
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 95);
  EXPECT_EQ(ui.input(tools.wallRotationInput())->text, "95");
  wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
  ASSERT_TRUE(tools.boardPointer(wheel, false));
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 90);
  wheel.wheel.y = 72;
  ASSERT_TRUE(tools.boardPointer(wheel, false));
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 90);
  wheel.wheel.mouse_x = 100; wheel.wheel.mouse_y = 300;
  EXPECT_FALSE(tools.boardPointer(wheel, false)); // Panel scrolling never rotates.
  // Grab the rotated wall outside its original unrotated bounds, off-center.
  ASSERT_TRUE(tools.boardPointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {728, 150}), false));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_MOTION, {828, 250})));
  EXPECT_NEAR(tools.previewLighting().walls.front().x, 700, .001);
  EXPECT_NEAR(tools.previewLighting().walls.front().y, 300, .001);
  EXPECT_EQ(selected().lighting, resized); // A drag saves only on release.
  ASSERT_TRUE(tools.escape());
  EXPECT_EQ(tools.previewLighting(), resized);
  ASSERT_TRUE(tools.boardPointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {728, 150}), false));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_MOTION, {828, 250})));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {828, 250})));
  EXPECT_NEAR(selected().lighting.walls.front().x, 700, .001);
  EXPECT_NEAR(selected().lighting.walls.front().y, 300, .001);
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 90);
  const auto moved = selected().lighting;
  ASSERT_TRUE(tools.boardPointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {828, 332}), false));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_MOTION, {928, 432})));
  auto outside = event(SDL_EVENT_MOUSE_BUTTON_UP, {928, 432});
  outside.button.x = -10;
  ASSERT_TRUE(tools.pointer(outside));
  EXPECT_EQ(selected().lighting, moved);
  EXPECT_EQ(tools.previewLighting(), moved);
  ASSERT_TRUE(action(app_ui::AddSceneWall));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {600, 380})));
  SDL_Event cancel{}; cancel.type = SDL_EVENT_KEY_DOWN; cancel.key.key = SDLK_ESCAPE;
  ASSERT_TRUE(tools.pointer(cancel));
  EXPECT_EQ(selected().lighting.walls.size(), 1);
  ASSERT_TRUE(action(app_ui::AddSceneLight));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {600, 400})));
  ASSERT_EQ(selected().lighting.lights.size(), 1);
  EXPECT_NE(tools.selectedLight(), 0);
  EXPECT_DOUBLE_EQ(selected().lighting.lights.front().range, 4.5);
  ui.setInputText(tools.nameInput(), "East brazier");
  ui.setInputText(tools.rangeInput(), "3");
  ASSERT_TRUE(action(app_ui::SaveSceneLight));
  EXPECT_EQ(selected().lighting.lights.front().name, "East brazier");
  EXPECT_DOUBLE_EQ(selected().lighting.lights.front().range, 3);
  ASSERT_EQ(tools.lights().size(), 1);
  EXPECT_DOUBLE_EQ(tools.lights().front().radius, 128);
  ui.setInputText(tools.rangeInput(), "-3");
  ASSERT_TRUE(action(app_ui::SaveSceneLight));
  EXPECT_DOUBLE_EQ(selected().lighting.lights.front().range, 3);
  EXPECT_FALSE(selected().lighting.enabled);
  ASSERT_TRUE(tools.boardPointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {600, 400}), false));
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_MOTION, {760, 450})));
  EXPECT_NEAR(tools.lights().front().center.x, 760, .001);
  ASSERT_TRUE(tools.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {760, 450})));
  EXPECT_NEAR(selected().lighting.lights.front().x, 760, .001);
  EXPECT_NEAR(selected().lighting.lights.front().y, 450, .001);
  ASSERT_TRUE(tools.boardPointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {828, 332}), false));
  ASSERT_TRUE(action(app_ui::DeleteLightingSelection));
  EXPECT_TRUE(selected().lighting.walls.empty());
  EXPECT_EQ(selected().lighting.lights.size(), 1);
  ASSERT_TRUE(session.setSceneGridless(scene, true));
  tools.poll(); app_ui::refresh(ui, views, session);
  app_ui::refreshScenes(ui, views, session.scenes(), scene);
  EXPECT_FALSE(ui.button(views.addWall)->enabled);
  EXPECT_FALSE(ui.button(views.addLight)->enabled);
  EXPECT_TRUE(ui.button(views.toggleLighting)->enabled);
  ASSERT_TRUE(action(app_ui::AddSceneLight));
  EXPECT_FALSE(tools.editing()); EXPECT_TRUE(tools.lights().empty());
  EXPECT_FALSE(tools.panelOpen());
  EXPECT_EQ(session.activeSceneId(), active);
  EXPECT_TRUE(session.activeScene()->lighting.walls.empty());
  EXPECT_TRUE(session.activeScene()->lighting.lights.empty());
}

TEST_F(AppUiTest, SceneCreatorLightingUsesSelectedSceneAndPreviewCameraWithoutSwitchingPlayers) {
  GraphicsContext gpu;
  const auto source = std::filesystem::path(PDF_TEST_SOURCE_DIR);
  if (!gpu.init(900, 600, source / "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << "GPU unavailable: " << SDL_GetError();
  struct Temporary {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("duskvtt-creator-lighting-" + std::to_string(SDL_GetTicksNS()));
    ~Temporary() { std::error_code ec; std::filesystem::remove_all(path, ec); }
  } temporary;
  ASSERT_TRUE(std::filesystem::create_directory(temporary.path));
  vtt::Session session;
  ASSERT_TRUE(session.newCampaign("Creator lighting", 20912, temporary.path));
  ASSERT_TRUE(session.createScene("Live arena", source / "assets/tokens.png"));
  const auto live = session.activeSceneId();
  ASSERT_TRUE(session.setSceneTileSize(live, 64));
  ASSERT_TRUE(session.createScene("Other arena", source / "assets/tokens.png"));
  const auto other = session.scenes().back().id;
  ASSERT_TRUE(session.setSceneTileSize(other, 32));
  ASSERT_TRUE(session.setSceneTileDistance(other, 2.5, vtt::DistanceUnit::Inch));
  app_ui::SceneEditor creator(session, ui, views, gpu);
  ASSERT_TRUE(creator.build(theme));
  app_ui::resize(ui, views, 900, 600);
  creator.resize(900, 600);
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::OpenSceneCreator}));
  const auto row = std::find_if(views.sceneRows.begin(), views.sceneRows.end(),
                                [&](const auto &value) { return value.id == other; });
  ASSERT_NE(row, views.sceneRows.end());
  ASSERT_TRUE(creator.action({UIEventType::Click,
      componentRef(ComponentType::Button, row->button), app_ui::SelectScene}));
  EXPECT_EQ(session.activeSceneId(), live);
  EXPECT_TRUE(ui.button(views.addLight)->enabled);
  EXPECT_EQ(ui.element(ui.button(views.addLight)->placement)->parent, views.editorWorkspace);
  vtt::BoardCamera expected;
  const auto viewport = app_ui::scenePreviewBounds(900, 600);
  expected.resize(viewport.width, viewport.height); expected.setBoard(1774, 887);
  auto event = [&](Uint32 type, vtt::Point world) {
    auto point = expected.toScreen(world);
    SDL_Event result{}; result.type = type;
    result.button.button = SDL_BUTTON_LEFT;
    result.button.x = point.x + viewport.x; result.button.y = point.y + viewport.y;
    return result;
  };
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::AddSceneLight}));
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {500, 400}), false);
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {500, 400}), false);
  auto selected = [&]() -> const vtt::Scene & {
    return *std::find_if(session.scenes().begin(), session.scenes().end(),
                         [&](const auto &value) { return value.id == other; });
  };
  ASSERT_EQ(selected().lighting.lights.size(), 1);
  EXPECT_NEAR(selected().lighting.lights.front().x, 500, .001);
  EXPECT_NEAR(selected().lighting.lights.front().y, 400, .001);
  EXPECT_DOUBLE_EQ(selected().lighting.lights.front().range, 7.5);
  EXPECT_TRUE(session.activeScene()->lighting.lights.empty());
  EXPECT_FALSE(ui.element(ui.container(views.sceneSidebar)->placement)->placement.visible);
  ui.setInputText(creator.lightingTools().nameInput(), "Preview brazier");
  ui.setInputText(creator.lightingTools().rangeInput(), "5");
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::SaveSceneLight}));
  EXPECT_EQ(selected().lighting.lights.front().name, "Preview brazier");
  EXPECT_DOUBLE_EQ(creator.lightingTools().lights().front().radius, 64);
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::AddSceneWall}));
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {700, 100}), false);
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {900, 200}), false);
  ASSERT_EQ(selected().lighting.walls.size(), 1);
  EXPECT_NEAR(selected().lighting.walls.front().x, 700, .001);
  EXPECT_NEAR(selected().lighting.walls.front().width, 200, .001);
  EXPECT_TRUE(session.activeScene()->lighting.walls.empty());
  SDL_Event rotate{}; rotate.type = SDL_EVENT_MOUSE_WHEEL;
  const auto cursor = expected.toScreen({1000, 300});
  rotate.wheel.mouse_x = cursor.x + viewport.x;
  rotate.wheel.mouse_y = cursor.y + viewport.y;
  rotate.wheel.y = 1;
  creator.pointer(rotate, false);
  EXPECT_DOUBLE_EQ(selected().lighting.walls.front().rotation, 5);
  // Rotation consumes the wheel before the creator's camera can zoom.
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::AddSceneLight}));
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, {1100, 400}), false);
  creator.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, {1100, 400}), false);
  ASSERT_EQ(selected().lighting.lights.size(), 2);
  EXPECT_NEAR(selected().lighting.lights.back().x, 1100, .001);
  EXPECT_NEAR(selected().lighting.lights.back().y, 400, .001);
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::FitScene}));
  ASSERT_TRUE(creator.action({UIEventType::Click, {}, app_ui::CloseSceneCreator}));
  EXPECT_EQ(ui.activeView(), views.game);
  EXPECT_EQ(session.activeSceneId(), live);
  EXPECT_FALSE(session.activeScene()->lighting.enabled);
}

TEST_F(AppUiTest, StartServerEmitsActionAndPlayerCannotSeeIt) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  app_ui::refresh(ui, views, session);
  click(views.startServer);
  auto events = ui.drainEvents();
  std::erase_if(events,
                [](const auto &e) { return e.type != UIEventType::Click; });
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events.front().actionId, app_ui::StartServer);
  EXPECT_EQ(ui.label(views.commandTitle)->text, "DM Commands");
  session.cancelJoin();
  app_ui::refresh(ui, views, session);
  EXPECT_FALSE(
      ui.element(ui.button(views.startServer)->placement)->placement.visible);
  EXPECT_FALSE(
      ui.element(ui.button(views.stopServer)->placement)->placement.visible);
  EXPECT_EQ(ui.label(views.commandTitle)->text, "Player Commands");
}

TEST_F(AppUiTest, GamePanelsCloseAndReopenFromTheTopForBothRoles) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  for (bool dm : {true, false}) {
    if (!dm)
      session.cancelJoin();
    app_ui::refresh(ui, views, session);
    for (auto panel : {app_ui::GamePanel::Players, app_ui::GamePanel::Commands}) {
      const bool players = panel == app_ui::GamePanel::Players;
      const auto container = players ? views.online : views.commands;
      const auto close = players ? views.onlineClose : views.commandsClose;
      const auto reopen = players ? views.reopenOnline : views.reopenCommands;
      const auto hideAction = players ? app_ui::HidePlayers : app_ui::HideCommands;
      const auto showAction = players ? app_ui::ShowPlayers : app_ui::ShowCommands;
      const auto *element = ui.element(ui.button(close)->placement);
      const auto frame = ui.container(container)->outer;
      EXPECT_EQ(element->layer, Layer::Outer);
      EXPECT_FLOAT_EQ(element->rect.x + element->rect.w,
                      frame.x + frame.w - app_ui::DefaultWindowHeader.closeRight);
      EXPECT_FLOAT_EQ(element->rect.y, frame.y + app_ui::DefaultWindowHeader.closeY);
      EXPECT_TRUE(ui.style(ui.button(close)->style)->noBackground);
      EXPECT_TRUE(ui.button(close)->icon.valid());
      ui.drainEvents();
      click(close);
      auto events = ui.drainEvents();
      EXPECT_TRUE(std::any_of(events.begin(), events.end(), [&](const auto &e) {
        return e.type == UIEventType::Click && e.actionId == hideAction;
      }));
      app_ui::showGamePanel(ui, views, panel, false);
      app_ui::resize(ui, views, 900, 600);
      app_ui::refresh(ui, views, session);
      EXPECT_FALSE(ui.element(ui.container(container)->placement)->placement.visible);
      EXPECT_TRUE(ui.element(ui.button(reopen)->placement)->placement.visible);
      const auto rect = ui.element(ui.button(reopen)->placement)->rect;
      EXPECT_FLOAT_EQ(rect.y, 16);
      EXPECT_GE(rect.x, 0);
      EXPECT_LE(rect.x + rect.w, 884);
      click(reopen);
      events = ui.drainEvents();
      EXPECT_TRUE(std::any_of(events.begin(), events.end(), [&](const auto &e) {
        return e.type == UIEventType::Click && e.actionId == showAction;
      }));
      app_ui::showGamePanel(ui, views, panel, true);
      EXPECT_TRUE(ui.element(ui.container(container)->placement)->placement.visible);
      EXPECT_FALSE(ui.element(ui.button(reopen)->placement)->placement.visible);
    }
  }
}

TEST_F(AppUiTest, ExitOverlayBlocksGameMouseAndKeyboardWithoutChangingViews) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  app_ui::refresh(ui, views, session);
  const auto input = ui.element(views.chatInputElement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = input.x + 10;
  event.button.y = input.y + 10;
  ASSERT_TRUE(ui.processEvent(event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  ui.drainEvents();

  app_ui::showExitModal(ui, views, true);
  EXPECT_EQ(ui.activeView(), views.game);
  const auto *style = ui.style(ui.container(views.exitModal)->style);
  ASSERT_NE(style, nullptr);
  EXPECT_EQ(style->backgroundType, BackgroundType::SolidColor);
  EXPECT_FLOAT_EQ(style->backgroundColor.red(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.green(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.blue(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.alpha(), .5f);
  event = {};
  event.type = SDL_EVENT_TEXT_INPUT;
  event.text.text = "must not reach chat";
  ui.processEvent(event);
  EXPECT_TRUE(ui.input(views.chatInput)->text.empty());
  click(views.startServer);
  click(views.openSceneCreator);
  auto events = ui.drainEvents();
  EXPECT_FALSE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click;
  }));
  // Tab stays within the modal rather than returning to game controls.
  for (int i = 0; i < 6; ++i) {
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_TAB;
    ui.processEvent(event);
    event.key.key = SDLK_RETURN;
    ui.processEvent(event);
  }
  click(views.cancelExit);
  click(views.confirmExit);
  events = ui.drainEvents();
  size_t cancel = 0, confirm = 0;
  for (const auto &e : events) {
    if (e.type != UIEventType::Click)
      continue;
    EXPECT_TRUE(e.actionId == app_ui::CancelExit ||
                e.actionId == app_ui::ConfirmExit);
    cancel += e.actionId == app_ui::CancelExit;
    confirm += e.actionId == app_ui::ConfirmExit;
  }
  EXPECT_GT(cancel, 0);
  EXPECT_GT(confirm, 0);

  app_ui::showExitModal(ui, views, false);
  EXPECT_EQ(ui.activeView(), views.game);
  click(views.startServer);
  events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::StartServer;
  }));
}

TEST_F(AppUiTest, ExitOverlayFillsRootAndStaysCenteredAcrossResizes) {
  ui.changeView(views.game);
  for (const bool show : {false, true, false}) {
    app_ui::showExitModal(ui, views, show);
    for (const auto size : {Size{900, 600}, Size{1600, 1000}}) {
      app_ui::resize(ui, views, size.w, size.h);
      const auto *overlay = ui.container(views.exitModal);
      EXPECT_EQ(ui.element(overlay->placement)->placement.visible, show);
      EXPECT_EQ(ui.element(ui.container(views.gameWorkspace)->placement)
                    ->placement.enabled, !show);
      if (!show)
        continue;
      EXPECT_FLOAT_EQ(overlay->outer.x, 0);
      EXPECT_FLOAT_EQ(overlay->outer.y, 0);
      EXPECT_FLOAT_EQ(overlay->outer.w, size.w);
      EXPECT_FLOAT_EQ(overlay->outer.h, size.h);
      const auto window = ui.container(views.exitWindow)->outer;
      EXPECT_FLOAT_EQ(window.x + window.w / 2, size.w / 2);
      EXPECT_FLOAT_EQ(window.y + window.h / 2, size.h / 2);
      for (const auto button : {views.cancelExit, views.confirmExit}) {
        const auto rect = ui.element(ui.button(button)->placement)->rect;
        EXPECT_GE(rect.x, window.x);
        EXPECT_GE(rect.y, window.y);
        EXPECT_LE(rect.x + rect.w, window.x + window.w);
        EXPECT_LE(rect.y + rect.h, window.y + window.h);
      }
    }
  }
}

TEST_F(AppUiTest,
       EndSessionConfirmationSharesExitDialogAndRestoresClosePrompt) {
  ui.changeView(views.game);
  const auto window = views.exitWindow;
  const auto style = ui.container(window)->style;
  for (const auto intent :
       {app_ui::ExitIntent::EndSession, app_ui::ExitIntent::CloseApplication,
        app_ui::ExitIntent::EndSession}) {
    app_ui::showExitModal(ui, views, true, intent);
    EXPECT_TRUE(views.exitModalOpen);
    EXPECT_EQ(views.exitIntent, intent);
    EXPECT_EQ(views.exitWindow, window);
    EXPECT_EQ(ui.container(window)->style, style);
    const bool ending = intent == app_ui::ExitIntent::EndSession;
    EXPECT_EQ(
        ui.element(ui.label(views.exitTitle)->placement)->placement.visible,
        !ending);
    EXPECT_EQ(
        ui.element(ui.label(views.exitMessage)->placement)->placement.visible,
        !ending);
    EXPECT_EQ(ui.element(ui.label(views.endSessionTitle)->placement)
                  ->placement.visible,
              ending);
    EXPECT_EQ(ui.element(ui.label(views.endSessionMessage)->placement)
                  ->placement.visible,
              ending);
    EXPECT_FALSE(ui.label(views.endSessionTitle)->dynamic);
    EXPECT_FALSE(ui.element(ui.container(views.gameWorkspace)->placement)
                     ->placement.enabled);
    for (const auto size : {Size{900, 600}, Size{1600, 1000}}) {
      app_ui::resize(ui, views, size.w, size.h);
      const auto rect = ui.container(window)->outer;
      EXPECT_FLOAT_EQ(rect.x + rect.w / 2, size.w / 2);
      EXPECT_FLOAT_EQ(rect.y + rect.h / 2, size.h / 2);
    }
    ui.drainEvents();
    click(views.exitClose);
    const auto events = ui.drainEvents();
    EXPECT_TRUE(
        std::any_of(events.begin(), events.end(), [](const auto &event) {
          return event.type == UIEventType::Click &&
                 event.actionId == app_ui::CancelExit;
        }));
    app_ui::showExitModal(ui, views, false);
    EXPECT_FALSE(views.exitModalOpen);
    EXPECT_EQ(views.exitIntent, app_ui::ExitIntent::CloseApplication);
    EXPECT_TRUE(ui.element(ui.container(views.gameWorkspace)->placement)
                    ->placement.enabled);
  }
}

TEST_F(AppUiTest, CampaignNameInputFitsSetupAndEnterSubmitsNewCampaign) {
  ui.changeView(views.dmSetup);
  app_ui::resize(ui, views, 900, 600);
  const auto name = ui.element(ui.input(views.campaignName)->placement)->rect;
  const auto port = ui.element(ui.input(views.port)->placement)->rect;
  const auto error = ui.element(ui.label(views.dmError)->placement)->rect;
  EXPECT_GE(name.x, 0);
  EXPECT_GE(name.y, 0);
  EXPECT_LE(name.x + name.w, 900);
  EXPECT_LE(name.y + name.h, port.y);
  EXPECT_LT(port.y + port.h, error.y);
  EXPECT_LE(error.y + error.h, 600);
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = name.x + 10;
  event.button.y = name.y + 10;
  ASSERT_TRUE(ui.processEvent(event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  event = {};
  event.type = SDL_EVENT_TEXT_INPUT;
  event.text.text = "Ação Épica";
  ASSERT_TRUE(ui.processEvent(event));
  EXPECT_EQ(ui.input(views.campaignName)->text, "Ação Épica");
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_RETURN;
  ASSERT_TRUE(ui.processEvent(event));
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Submit && e.actionId == app_ui::NewCampaign;
  }));
  EXPECT_TRUE(ui.button(views.continueButton)->enabled);
}

TEST_F(AppUiTest, ChatHasRequestedColorAndPanelsRemainInCornersAfterResize) {
  const auto *style = ui.style(ui.container(views.chat)->style);
  ASSERT_NE(style, nullptr);
  EXPECT_EQ(style->backgroundType, BackgroundType::SolidColor);
  EXPECT_FLOAT_EQ(style->backgroundColor.red(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.green(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.blue(), 0);
  EXPECT_FLOAT_EQ(style->backgroundColor.alpha(), .5f);
  ui.changeView(views.game);
  for (const auto size : {Size{1280, 800}, Size{900, 600}, Size{1600, 1000}}) {
    app_ui::resize(ui, views, size.w, size.h);
    const auto chat = ui.container(views.chat)->outer;
    const auto online = ui.container(views.online)->outer;
    const auto commands = ui.container(views.commands)->outer;
    EXPECT_FLOAT_EQ(chat.x, 16);
    EXPECT_FLOAT_EQ(chat.y + chat.h, size.h - 16);
    EXPECT_FLOAT_EQ(online.x + online.w, size.w - 16);
    EXPECT_FLOAT_EQ(online.y, 68);
    EXPECT_FLOAT_EQ(commands.y + commands.h, size.h - 16);
    EXPECT_FLOAT_EQ(commands.x + commands.w, size.w - 16);
    EXPECT_LE(online.y + online.h, commands.y);
    const auto input = ui.element(views.chatInputElement)->rect;
    EXPECT_GT(input.y, ui.container(views.messages)->outer.y);
    EXPECT_LE(input.x + input.w, chat.x + chat.w);
  }
}

TEST_F(AppUiTest, GamePanelsDragResizeAndKeepUserGeometryOnRefreshAndWindowResize) {
  vtt::Session session;
  session.newCampaign();
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, session);
  for (const auto panel : {app_ui::GamePanel::Players, app_ui::GamePanel::Commands}) {
    app_ui::resize(ui, views, 1280, 800);
    const bool players = panel == app_ui::GamePanel::Players;
    const auto id = players ? views.online : views.commands;
    const auto close = players ? views.onlineClose : views.commandsClose;
    const auto *container = ui.container(id);
    EXPECT_TRUE(container->m_draggable);
    EXPECT_TRUE(container->resizable);
    EXPECT_TRUE(container->scrollable);
    const auto before = container->outer;
    const float dy = players ? 40 : -220;
    drag({before.x + 80, before.y + 20}, {before.x - 220, before.y + 20 + dy});
    auto moved = ui.container(id)->outer;
    EXPECT_FLOAT_EQ(moved.x, before.x - 300);
    EXPECT_FLOAT_EQ(moved.y, before.y + dy);
    drag({moved.x + moved.w - 1, moved.y + moved.h - 1},
         {moved.x + 320, moved.y + 112});
    const auto resized = ui.container(id)->outer;
    EXPECT_FLOAT_EQ(resized.x, moved.x);
    EXPECT_FLOAT_EQ(resized.y, moved.y);
    EXPECT_FLOAT_EQ(resized.w, 320);
    EXPECT_FLOAT_EQ(resized.h, 112);
    const auto closeRect = ui.element(ui.button(close)->placement)->rect;
    EXPECT_FLOAT_EQ(closeRect.x + closeRect.w, resized.x + resized.w - 5);
    EXPECT_FLOAT_EQ(closeRect.y, resized.y + 5);
    app_ui::showGamePanel(ui, views, panel, false);
    app_ui::resize(ui, views, 1600, 1000);
    app_ui::refresh(ui, views, session);
    app_ui::showGamePanel(ui, views, panel, true);
    const auto restored = ui.container(id)->outer;
    EXPECT_FLOAT_EQ(restored.x, resized.x);
    EXPECT_FLOAT_EQ(restored.y, resized.y);
    EXPECT_FLOAT_EQ(restored.w, resized.w);
    EXPECT_FLOAT_EQ(restored.h, resized.h);
  }
}

TEST_F(AppUiTest, ResizedCommandsScrollWhileTheirTitleAndCloseButtonStayFixed) {
  vtt::Session session;
  session.newCampaign();
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::resize(ui, views, 1280, 800);
  app_ui::refresh(ui, views, session);
  ASSERT_TRUE(ui.setContainerSize(views.commands, 260, 112));
  ui.update();
  const auto panel = ui.container(views.commands)->outer;
  const auto title = ui.element(ui.label(views.commandTitle)->placement)->rect;
  const auto close = ui.element(ui.button(views.commandsClose)->placement)->rect;
  ASSERT_GT(ui.container(views.commands)->scrollMaxY, 0);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = panel.x + 100;
  wheel.wheel.mouse_y = panel.y + 72;
  wheel.wheel.y = -20;
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = wheel.wheel.mouse_x;
  motion.motion.y = wheel.wheel.mouse_y;
  ui.processEvent(motion);
  ASSERT_TRUE(ui.processEvent(wheel));
  ui.update();
  EXPECT_GT(ui.container(views.commands)->scrollY, 0);
  const auto titleAfter = ui.element(ui.label(views.commandTitle)->placement)->rect;
  const auto closeAfter = ui.element(ui.button(views.commandsClose)->placement)->rect;
  EXPECT_FLOAT_EQ(titleAfter.y, title.y);
  EXPECT_FLOAT_EQ(closeAfter.y, close.y);
  EXPECT_FLOAT_EQ(closeAfter.x, close.x);
  const auto end = ui.element(ui.button(views.toggleLighting)->placement)->rect;
  EXPECT_GE(end.y, ui.container(views.commands)->content.y);
  EXPECT_LE(end.y + end.h, panel.y + panel.h - 14);
  ui.drainEvents();
  ui.setButtonEnabled(views.toggleLighting, true);
  click(views.toggleLighting);
  auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &event) {
    return event.type == UIEventType::Click && event.actionId == app_ui::ToggleSceneLighting;
  }));
  click(views.commandsClose);
  events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &event) {
    return event.type == UIEventType::Click && event.actionId == app_ui::HideCommands;
  }));
}

TEST_F(AppUiTest, ResizedPlayersPanelScrollsRosterAndClampsWhenGrown) {
  vtt::Session dm;
  std::array<vtt::Session, 4> players;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  for (size_t i = 0; i < players.size(); ++i)
    ASSERT_TRUE(players[i].join("Player " + std::to_string(i),
                              "127.0.0.1:" + std::to_string(dm.port())));
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (dm.players().size() < 5 && std::chrono::steady_clock::now() < deadline) {
    dm.poll();
    for (auto &player : players) player.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_EQ(dm.players().size(), 5);
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::resize(ui, views, 1280, 800);
  app_ui::refresh(ui, views, dm);
  ASSERT_TRUE(ui.setContainerSize(views.online, 260, 112));
  ui.update();
  const auto panel = ui.container(views.online)->outer;
  const auto close = ui.element(ui.button(views.onlineClose)->placement)->rect;
  ASSERT_GT(ui.container(views.online)->scrollMaxY, 0);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = panel.x + 100;
  wheel.wheel.mouse_y = panel.y + 72;
  wheel.wheel.y = -10;
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = wheel.wheel.mouse_x;
  motion.motion.y = wheel.wheel.mouse_y;
  ui.processEvent(motion);
  ASSERT_TRUE(ui.processEvent(wheel));
  ui.update();
  EXPECT_GT(ui.container(views.online)->scrollY, 0);
  const auto last = ui.element(views.rosterRows.back().element)->rect;
  EXPECT_LE(last.y + last.h, panel.y + panel.h - 14);
  EXPECT_FLOAT_EQ(ui.element(ui.button(views.onlineClose)->placement)->rect.y, close.y);
  ASSERT_TRUE(ui.setContainerSize(views.online, 260, 350));
  ui.update();
  EXPECT_FLOAT_EQ(ui.container(views.online)->scrollMaxY, 0);
  EXPECT_FLOAT_EQ(ui.container(views.online)->scrollY, 0);
}

TEST_F(AppUiTest, ChatUsesItsOwnAtlasAndMeasurementsForWrappingAndRowHeight) {
  vtt::Session session;
  session.newCampaign();
  ASSERT_TRUE(session.sendChat("A message whose wrapping uses the chat font metrics."));
  session.poll();
  views.chatFontAtlas = 7;
  ui.changeView(views.game);
  int chatMeasurements = 0;
  app_ui::refresh(ui, views, session,
      [](std::string_view text) {
        EXPECT_FALSE(text.starts_with("DM:"));
        return Size{float(text.size()) * 16, 32};
      }, [&](std::string_view text) {
        ++chatMeasurements;
        return Size{float(text.size()) * 7,
                    float(std::count(text.begin(), text.end(), '\n') + 1) * 14};
      });
  ASSERT_EQ(views.chatRows.size(), 1);
  EXPECT_GT(chatMeasurements, 0);
  const auto row = views.chatRows.front();
  const auto *label = ui.label(row.label);
  EXPECT_EQ(label->fontAtlas, 7);
  const float lines = std::count(label->text.begin(), label->text.end(), '\n') + 1;
  EXPECT_FLOAT_EQ(ui.element(row.element)->placement.height, lines * 14 + 4);
  ui.buildRenderCommands();
  EXPECT_TRUE(std::any_of(ui.commands().begin(), ui.commands().end(), [&](const auto &c) {
    return c.text == label->text && c.fontAtlas == 7;
  }));
}

TEST_F(AppUiTest, ChatRefreshWrapsAndScrollsHistoryAboveInput) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  for (int i = 0; i < 70; ++i)
    ASSERT_TRUE(session.sendChat(std::string(150, 'x')));
  session.poll();
  app_ui::refresh(ui, views, session);
  ui.update();
  ASSERT_EQ(views.chatRows.size(), 70);
  EXPECT_EQ(views.chatGroups.size(), 3);
  EXPECT_NE(ui.label(views.chatRows.front().label)->text.find("DM: "),
            std::string::npos);
  const auto *messages = ui.container(views.messages);
  EXPECT_GT(messages->scrollMaxY, 0);
  EXPECT_FLOAT_EQ(messages->scrollY, messages->scrollMaxY);
  EXPECT_LT(messages->outer.y + messages->outer.h,
            ui.element(views.chatInputElement)->rect.y);
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = messages->outer.x + 10;
  motion.motion.y = messages->outer.y + 10;
  ui.processEvent(motion);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = 1;
  ASSERT_TRUE(ui.processEvent(wheel));
  const float scrolled = ui.container(views.messages)->scrollY;
  EXPECT_LT(scrolled, ui.container(views.messages)->scrollMaxY);
  ASSERT_TRUE(session.sendChat("Do not move my scroll position"));
  session.poll();
  app_ui::refresh(ui, views, session);
  EXPECT_FLOAT_EQ(ui.container(views.messages)->scrollY, scrolled);
  session.newCampaign();
  app_ui::refresh(ui, views, session);
  EXPECT_EQ(views.visibleChatRows, 0);
  for (auto group : views.chatGroups)
    EXPECT_FALSE(ui.element(ui.container(group)->placement)->placement.visible);
}

TEST_F(AppUiTest, DiceBarIsCompactAndFitsBetweenBottomPanelsAtEveryWindowSize) {
  ASSERT_TRUE(ui.changeView(views.game));
  EXPECT_FALSE(ui.container(views.diceBar)->style.valid());
  EXPECT_FALSE(ui.container(views.diceBar)->hitBackground);
  EXPECT_FALSE(ui.button(views.rollDice)->enabled);
  for (const auto size : {Size{1280, 800}, Size{900, 600}, Size{1600, 1000}}) {
    app_ui::resize(ui, views, size.w, size.h);
    const auto bar = ui.container(views.diceBar)->outer;
    const auto chat = ui.container(views.chat)->outer;
    const auto commands = ui.container(views.commands)->outer;
    EXPECT_FLOAT_EQ(bar.x + bar.w / 2, (chat.x + chat.w + commands.x) / 2);
    EXPECT_FLOAT_EQ(bar.y + bar.h, size.h - 16);
    EXPECT_GE(bar.x, chat.x + chat.w + 12);
    EXPECT_LE(bar.x + bar.w, commands.x - 12);
    EXPECT_LE(bar.w, 420);
    Rect last{};
    for (size_t i = 0; i < views.diceButtons.size(); ++i) {
      const auto *button = ui.button(views.diceButtons[i]);
      const auto rect = ui.element(button->placement)->rect;
      const auto *label = ui.label(views.diceCountLabels[i]);
      const auto count = ui.element(label->placement)->rect;
      EXPECT_EQ(label->text, "0");
      EXPECT_FLOAT_EQ(count.x + count.w + 2, rect.x);
      EXPECT_FLOAT_EQ(rect.w, 32);
      EXPECT_GE(rect.x, bar.x);
      EXPECT_GE(rect.y, bar.y);
      EXPECT_LE(rect.y + rect.h, bar.y + bar.h);
      const auto *style = ui.style(button->style);
      ASSERT_NE(style, nullptr);
      EXPECT_EQ(style->backgroundType, BackgroundType::Texture);
      EXPECT_NE(ui.resource(style->resource), nullptr);
      if (i && last.y == rect.y) EXPECT_LT(last.x + last.w, count.x);
      last = rect;
    }
    const auto roll = ui.element(ui.button(views.rollDice)->placement)->rect;
    EXPECT_GT(roll.x, last.x + last.w);
    EXPECT_LE(roll.x + roll.w, bar.x + bar.w);
    EXPECT_LE(roll.y + roll.h, bar.y + bar.h);
  }
}

TEST_F(AppUiTest, DiceClicksAdjustIndependentCountsAndEnableRollOnlyWithASelection) {
  ASSERT_TRUE(ui.changeView(views.game));
  ui.update();
  auto left = [&](ButtonId button) {
    click(button);
    for (const auto &event : ui.drainEvents())
      app_ui::diceBarAction(ui, views, event);
  };
  auto right = [&](ButtonId button) {
    const auto rect = ui.element(ui.button(button)->placement)->rect;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_RIGHT;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    EXPECT_TRUE(app_ui::diceBarPointer(ui, views, event));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    EXPECT_TRUE(app_ui::diceBarPointer(ui, views, event));
  };
  click(views.rollDice);
  EXPECT_TRUE(ui.drainEvents().empty());
  for (size_t i = 0; i < views.diceButtons.size(); ++i) {
    right(views.diceButtons[i]);
    EXPECT_EQ(views.diceSelection.counts()[i], 0);
    for (unsigned count = 1; count <= 21; ++count) {
      left(views.diceButtons[i]);
      EXPECT_EQ(views.diceSelection.counts()[i], std::min(count, 20u));
      EXPECT_EQ(ui.label(views.diceCountLabels[i])->text,
                std::to_string(std::min(count, 20u)));
      EXPECT_TRUE(ui.button(views.rollDice)->enabled);
    }
    for (size_t other = i + 1; other < views.diceButtons.size(); ++other)
      EXPECT_EQ(views.diceSelection.counts()[other], 0);
  }
  click(views.rollDice);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &event) {
    return event.type == UIEventType::Click &&
           event.actionId == app_ui::RollSelectedDice;
  }));
  for (const auto button : views.diceButtons)
    for (unsigned count = 0; count < 21; ++count) right(button);
  EXPECT_TRUE(views.diceSelection.empty());
  EXPECT_FALSE(ui.button(views.rollDice)->enabled);
  left(views.diceButtons[0]);
  app_ui::resetDiceBar(ui, views);
  EXPECT_TRUE(views.diceSelection.empty());
  EXPECT_EQ(ui.label(views.diceCountLabels[0])->text, "0");
  EXPECT_FALSE(ui.button(views.rollDice)->enabled);
}

TEST_F(AppUiTest, DiceRightClicksCancelOutsideAndModalsAndInactiveSessionsBlockChanges) {
  ASSERT_TRUE(ui.changeView(views.game));
  ui.update();
  click(views.diceButtons[0]);
  for (const auto &event : ui.drainEvents())
    app_ui::diceBarAction(ui, views, event);
  ASSERT_EQ(views.diceSelection.counts()[0], 1);
  const auto rect = ui.element(ui.button(views.diceButtons[0])->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_RIGHT;
  event.button.x = rect.x + rect.w / 2;
  event.button.y = rect.y + rect.h / 2;
  EXPECT_TRUE(app_ui::diceBarPointer(ui, views, event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.x = 0;
  event.button.y = 0;
  EXPECT_TRUE(app_ui::diceBarPointer(ui, views, event));
  EXPECT_EQ(views.diceSelection.counts()[0], 1);
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.x = rect.x + rect.w / 2;
  event.button.y = rect.y + rect.h / 2;
  app_ui::diceBarPointer(ui, views, event);
  SDL_Event focus{};
  focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  app_ui::diceBarPointer(ui, views, focus);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  app_ui::diceBarPointer(ui, views, event);
  EXPECT_EQ(views.diceSelection.counts()[0], 1);
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  app_ui::diceBarPointer(ui, views, event);
  app_ui::showExitModal(ui, views, true);
  app_ui::showExitModal(ui, views, false);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  app_ui::diceBarPointer(ui, views, event);
  EXPECT_EQ(views.diceSelection.counts()[0], 1);
  app_ui::showExitModal(ui, views, true);
  click(views.diceButtons[0]);
  for (const auto &action : ui.drainEvents())
    app_ui::diceBarAction(ui, views, action);
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  app_ui::diceBarPointer(ui, views, event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  app_ui::diceBarPointer(ui, views, event);
  EXPECT_EQ(views.diceSelection.counts()[0], 1);
  app_ui::showExitModal(ui, views, false);
  vtt::Session session;
  app_ui::refresh(ui, views, session);
  EXPECT_FALSE(ui.button(views.rollDice)->enabled);
  for (const auto button : views.diceButtons) EXPECT_FALSE(ui.button(button)->enabled);
  session.newCampaign();
  app_ui::refresh(ui, views, session);
  EXPECT_TRUE(ui.button(views.rollDice)->enabled);
  for (const auto button : views.diceButtons) EXPECT_TRUE(ui.button(button)->enabled);
}

TEST_F(AppUiTest, ServerToggleAndColoredLogsFollowSessionState) {
  vtt::Session session;
  session.newCampaign(0);
  ui.changeView(views.game);
  ASSERT_TRUE(session.startServer());
  ASSERT_TRUE(session.sendChat("A normal message"));
  session.poll();
  app_ui::refresh(ui, views, session);
  EXPECT_FALSE(
      ui.element(ui.button(views.startServer)->placement)->placement.visible);
  EXPECT_TRUE(
      ui.element(ui.button(views.stopServer)->placement)->placement.visible);
  EXPECT_TRUE(ui.button(views.stopServer)->enabled);
  EXPECT_TRUE(ui.button(views.stopServer)->text.empty());
  EXPECT_EQ(ui.button(views.stopServer)->icon, theme.resources.at("door-closed"));
  EXPECT_TRUE(ui.label(views.status)->text.empty());
  ASSERT_EQ(views.visibleChatRows, 2);
  const auto *log = ui.label(views.chatRows[0].label);
  const auto *normal = ui.label(views.chatRows[1].label);
  EXPECT_NE(log->text.find("Server listening on port"), std::string::npos);
  EXPECT_EQ(log->style, views.chatLogStyle);
  EXPECT_EQ(normal->style, views.chatMessageStyle);
  EXPECT_NE(log->color.red(), normal->color.red());
  click(views.stopServer);
  auto events = ui.drainEvents();
  std::erase_if(events,
                [](const auto &e) { return e.type != UIEventType::Click; });
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events.front().actionId, app_ui::StopServer);
  ASSERT_TRUE(session.stopServer());
  app_ui::refresh(ui, views, session);
  EXPECT_TRUE(
      ui.element(ui.button(views.startServer)->placement)->placement.visible);
  EXPECT_FALSE(
      ui.element(ui.button(views.stopServer)->placement)->placement.visible);
  ASSERT_EQ(views.visibleChatRows, 3);
  EXPECT_EQ(ui.label(views.chatRows[2].label)->style, views.chatLogStyle);
}

TEST_F(AppUiTest, SidebarWindowsShareTheFullAreaAndReplaceEachOther) {
  using app_ui::SideWindow;
  ASSERT_TRUE(ui.changeView(views.game));
  const auto entities = ui.createContainer(420, 340);
  ui.setHitBackground(entities, true);
  ASSERT_TRUE(ui.addInnerContainer(views.gameWorkspace, entities, {0, 0, 420, 340}));
  ASSERT_TRUE(app_ui::registerSideWindow(ui, views, theme, SideWindow::Entities, entities));
  const auto shown = [&](ContainerId id) {
    return ui.element(ui.container(id)->placement)->placement.visible;
  };
  app_ui::showGamePanel(ui, views, app_ui::GamePanel::Library, true);
  app_ui::updateSideWindow(ui, views, SideWindow::Library, .055f);
  ui.update();
  EXPECT_GT(app_ui::sideWindow(views, SideWindow::Library).progress, 0);
  EXPECT_LT(app_ui::sideWindow(views, SideWindow::Library).progress, 1);
  EXPECT_LT(ui.container(views.library)->outer.x, -12);
  app_ui::showSideWindow(ui, views, SideWindow::Entities, true);
  EXPECT_FALSE(shown(views.library));
  EXPECT_FALSE(app_ui::sideWindow(views, SideWindow::Library).opened);
  app_ui::updateSideWindow(ui, views, SideWindow::Entities, .25f);
  for (const auto size : {Pos{1280, 800}, Pos{900, 600}, Pos{1600, 1000}}) {
    app_ui::resize(ui, views, size.x, size.y);
    const auto panel = ui.container(entities)->outer;
    const auto chat = ui.container(views.chat)->outer;
    EXPECT_FLOAT_EQ(panel.x, -12);
    EXPECT_FLOAT_EQ(panel.y, 54);
    EXPECT_FLOAT_EQ(panel.y + panel.h, chat.y - 8);
    EXPECT_FLOAT_EQ(panel.x + panel.w, chat.x + chat.w);
    EXPECT_FALSE(app_ui::sideWindow(views, SideWindow::Entities).custom);
    EXPECT_FALSE(ui.element(ui.button(app_ui::sideWindow(views, SideWindow::Entities)
                                         .returnButton)->placement)->placement.visible);
  }
  app_ui::showSideWindow(ui, views, SideWindow::Entities, false);
  app_ui::updateSideWindow(ui, views, SideWindow::Entities, .055f);
  EXPECT_GT(app_ui::sideWindow(views, SideWindow::Entities).progress, 0);
  app_ui::updateSideWindow(ui, views, SideWindow::Entities, .25f);
  EXPECT_FALSE(shown(entities));
}

TEST_F(AppUiTest, DraggedWindowsRememberGeometryCoexistAndReturnUsingTheHeaderButton) {
  using app_ui::SideWindow;
  ASSERT_TRUE(ui.changeView(views.game));
  const auto entities = ui.createContainer(420, 340);
  ui.setHitBackground(entities, true);
  ASSERT_TRUE(ui.addInnerContainer(views.gameWorkspace, entities, {0, 0, 420, 340}));
  ASSERT_TRUE(app_ui::registerSideWindow(ui, views, theme, SideWindow::Entities, entities));
  const auto shown = [&](ContainerId id) {
    return ui.element(ui.container(id)->placement)->placement.visible;
  };
  app_ui::showSideWindow(ui, views, SideWindow::Entities, true);
  // Detaching during the slide must preserve the actual position under the pointer.
  app_ui::updateSideWindow(ui, views, SideWindow::Entities, .11f);
  ui.update();
  auto rect = ui.container(entities)->outer;
  drag({rect.x + 100, rect.y + 20}, {rect.x + 600, rect.y + 120});
  const auto moved = ui.container(entities)->outer;
  app_ui::layoutSideWindows(ui, views);
  ui.update();
  const auto &state = app_ui::sideWindow(views, SideWindow::Entities);
  ASSERT_TRUE(state.custom);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.x, moved.x);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.y, moved.y);
  EXPECT_TRUE(ui.element(ui.button(state.returnButton)->placement)->placement.visible);
  EXPECT_TRUE(ui.style(ui.button(state.returnButton)->style)->noBackground);
  EXPECT_EQ(ui.button(state.returnButton)->icon, theme.resources.at("arrow-down-left"));

  app_ui::showGamePanel(ui, views, app_ui::GamePanel::Library, true);
  app_ui::updateSideWindow(ui, views, SideWindow::Library, .25f);
  ui.update();
  EXPECT_TRUE(state.opened);
  EXPECT_TRUE(shown(entities));
  EXPECT_TRUE(shown(views.library));
  app_ui::showSideWindow(ui, views, SideWindow::Entities, false);
  EXPECT_FALSE(shown(entities));
  app_ui::resize(ui, views, 1600, 1000);
  app_ui::showSideWindow(ui, views, SideWindow::Entities, true);
  EXPECT_TRUE(shown(views.library));
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.x, moved.x);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.y, moved.y);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.w, moved.w);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.h, moved.h);
  ui.drainEvents();
  click(state.returnButton);
  bool returned = false;
  for (const auto &event : ui.drainEvents())
    returned |= app_ui::sideWindowAction(ui, views, event);
  ASSERT_TRUE(returned);
  EXPECT_FALSE(state.custom);
  EXPECT_FALSE(shown(views.library));
  EXPECT_FALSE(ui.element(ui.button(state.returnButton)->placement)->placement.visible);
  EXPECT_EQ(state.progress, 0);
  app_ui::updateSideWindow(ui, views, SideWindow::Entities, .25f);
  ui.update();
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.x, -12);
  EXPECT_FLOAT_EQ(ui.container(entities)->outer.y, 54);
  app_ui::showSideWindow(ui, views, SideWindow::Entities, false, true);
  app_ui::showSideWindow(ui, views, SideWindow::Entities, true);
  EXPECT_FALSE(state.custom);
}

TEST_F(AppUiTest, RollRequestDialogSelectsRecipientsAndSendAllIncludesEveryPlayer) {
  vtt::Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address));
  ASSERT_TRUE(bob.join("Bob", address));
  ASSERT_TRUE(pollRollSessions({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && bob.inCampaign() && dm.players().size() == 3;
  }));
  app_ui::RollRequests requests(dm, ui, views);
  ASSERT_TRUE(requests.build(theme));
  ui.changeView(views.game);
  app_ui::refresh(ui, views, dm);
  ui.update();
  const auto route = [&] {
    for (const auto &event : ui.drainEvents()) requests.action(event);
  };
  click(views.requestRoll); route(); requests.poll(.25f); ui.update();
  ASSERT_TRUE(requests.isOpen());
  ASSERT_EQ(requests.checkboxes().size(), 2);
  EXPECT_TRUE(ui.element(ui.container(views.gameWorkspace)->placement)->placement.enabled);
  for (const auto size : {Size{900, 600}, Size{1280, 800}}) {
    app_ui::resize(ui, views, size.w, size.h);
    requests.resize();
    ui.update();
    const auto panel = app_ui::sideWindow(views, app_ui::SideWindow::RollRequest).panel;
    const auto *element = ui.element(ui.container(panel)->innerElements[0]);
    ASSERT_EQ(element->component.type, ComponentType::Container);
    const auto list = ui.container({element->component.index, element->component.generation})->outer;
    const auto send = ui.element(ui.button(requests.sendButton())->placement)->rect;
    EXPECT_LE(list.y + list.h + 52, send.y);
    EXPECT_LE(send.y + send.h, ui.container(panel)->outer.y + ui.container(panel)->outer.h);
  }
  EXPECT_FALSE(ui.button(requests.sendButton())->enabled);
  EXPECT_TRUE(ui.button(requests.sendAllButton())->enabled);
  const auto checkbox = requests.checkboxes().front();
  EXPECT_FLOAT_EQ(ui.element(ui.checkbox(checkbox)->placement)->placement.width, 48);
  const auto rect = ui.element(ui.checkbox(checkbox)->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + 16; event.button.y = rect.y + 16;
  ui.processEvent(event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP; ui.processEvent(event); route();
  ASSERT_TRUE(ui.checkbox(checkbox)->checked);
  ASSERT_TRUE(ui.button(requests.sendButton())->enabled);
  const auto first = dm.players()[1].id;
  click(requests.sendButton()); route();
  EXPECT_FALSE(requests.isOpen());
  EXPECT_TRUE(ui.element(ui.container(views.gameWorkspace)->placement)->placement.enabled);
  ASSERT_TRUE(pollRollSessions({&dm, &alice, &bob}, [&] {
    return (first == alice.playerId() ? alice : bob).rollRequest().label == "Initiative";
  }));
  EXPECT_TRUE((first == alice.playerId() ? bob : alice).rollRequest().label.empty());
  click(views.requestRoll); route(); requests.poll(.25f); ui.update();
  ASSERT_TRUE(requests.isOpen());
  EXPECT_FALSE(ui.checkbox(requests.checkboxes().front())->checked);
  const auto combo = ui.element(ui.combo(requests.rollSelector())->placement)->rect;
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.button = SDL_BUTTON_LEFT;
  event.button.x = combo.x + 20; event.button.y = combo.y + 16;
  ui.processEvent(event); event.type = SDL_EVENT_MOUSE_BUTTON_UP; ui.processEvent(event);
  event = {}; event.type = SDL_EVENT_KEY_DOWN; event.key.key = SDLK_DOWN;
  ui.processEvent(event); event.key.key = SDLK_RETURN; ui.processEvent(event); route();
  ASSERT_EQ(ui.combo(requests.rollSelector())->selected, 1);
  requests.poll();
  EXPECT_EQ(ui.combo(requests.rollSelector())->selected, 1);
  click(requests.sendAllButton()); route();
  ASSERT_FALSE(requests.isOpen());
  ASSERT_TRUE(pollRollSessions({&dm, &alice, &bob}, [&] {
    return alice.rollRequest().label == "Perception" && bob.rollRequest().label == "Perception";
  }));
  click(views.cancelRollRequests); route();
  ASSERT_TRUE(pollRollSessions({&dm, &alice, &bob}, [&] {
    return alice.rollRequest().label.empty() && bob.rollRequest().label.empty();
  }));
  app_ui::refresh(ui, views, alice);
  EXPECT_FALSE(ui.element(ui.button(views.requestRoll)->placement)->placement.visible);
  EXPECT_FALSE(ui.element(ui.button(views.cancelRollRequests)->placement)->placement.visible);
}

TEST_F(AppUiTest, RollRequestPromptSelectsOneD20FadesAfterRollingAndCancelsImmediately) {
  vtt::Session dm, alice;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", "127.0.0.1:" + std::to_string(dm.port())));
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return alice.inCampaign(); }));
  ui.changeView(views.game);
  app_ui::refresh(ui, views, alice);
  app_ui::RollRequests requests(alice, ui, views);
  ASSERT_TRUE(requests.build(theme));
  views.diceSelection.adjust(0, 3);
  views.diceSelection.adjust(2, 4);
  const std::array recipients{alice.playerId()};
  ASSERT_TRUE(dm.requestRoll("Perception", recipients));
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return !alice.rollRequest().label.empty(); }));
  requests.poll();
  EXPECT_EQ(requests.prompt(), "Perception");
  EXPECT_EQ(views.diceSelection.commands(), (std::vector<std::string>{"/roll 1d20"}));
  EXPECT_TRUE(ui.button(views.rollDice)->enabled);
  EXPECT_EQ(ui.label(views.diceCountLabels.back())->text, "1");
  requests.poll(20);
  EXPECT_FLOAT_EQ(requests.opacity(), 1);
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  dm.poll(); alice.poll(); requests.poll(.1f);
  EXPECT_FLOAT_EQ(requests.opacity(), 1);
  requests.rolled(); requests.poll(.2f);
  EXPECT_NEAR(requests.opacity(), .75f, .001f);
  ASSERT_TRUE(dm.requestRoll("Initiative", recipients));
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return alice.rollRequest().label == "Initiative"; }));
  requests.poll(1);
  EXPECT_EQ(requests.prompt(), "Initiative");
  EXPECT_FLOAT_EQ(requests.opacity(), 1);
  ASSERT_TRUE(dm.cancelRollRequests());
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return alice.rollRequest().label.empty(); }));
  requests.poll();
  EXPECT_TRUE(requests.prompt().empty());
  EXPECT_FLOAT_EQ(requests.opacity(), 0);
  ASSERT_TRUE(dm.requestRoll("Perception", recipients));
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return !alice.rollRequest().label.empty(); }));
  requests.poll(); requests.rolled(); requests.poll(.81f);
  EXPECT_TRUE(requests.prompt().empty());
  requests.poll();
  EXPECT_TRUE(requests.prompt().empty()); // Consumed requests never reappear.
  ASSERT_TRUE(dm.requestRoll("Initiative", recipients));
  ASSERT_TRUE(pollRollSessions({&dm, &alice}, [&] { return alice.rollRequest().label == "Initiative"; }));
  requests.poll(); alice.cancelJoin(); requests.poll();
  EXPECT_TRUE(requests.prompt().empty());
  EXPECT_FLOAT_EQ(requests.opacity(), 0);
}

TEST_F(AppUiTest, EndSessionAndLogoutBelongToTheirRespectiveCommandPanels) {
  vtt::Session dm, player;
  dm.newCampaign(0);
  ui.changeView(views.game);
  app_ui::refresh(ui, views, dm);
  EXPECT_TRUE(ui.element(ui.button(views.endSession)->placement)->placement.visible);
  EXPECT_FALSE(ui.element(ui.button(views.logout)->placement)->placement.visible);
  EXPECT_EQ(ui.element(ui.button(views.endSession)->placement)->parent, views.commands);
  for (const auto size : {Size{1280, 800}, Size{900, 600}}) {
    app_ui::resize(ui, views, size.w, size.h);
    // The final grid row remains accessible after resizing the window.
    ui.setScroll(views.commands, 0, std::numeric_limits<float>::max());
    ui.update();
    const auto rect = ui.element(ui.button(views.endSession)->placement)->rect;
    const auto server = ui.element(ui.button(views.startServer)->placement)->rect;
    const auto commands = ui.container(views.commands)->outer;
    EXPECT_GE(rect.y, server.y + server.h);
    EXPECT_LE(rect.y + rect.h, commands.y + commands.h);
    EXPECT_LE(rect.x + rect.w, commands.x + commands.w);
    ui.drainEvents();
    click(views.endSession);
    const auto events = ui.drainEvents();
    EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
      return e.type == UIEventType::Click && e.actionId == app_ui::EndSession;
    }));
  }
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(player.join("Alice", "127.0.0.1:" + std::to_string(dm.port())));
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (!player.inCampaign() && std::chrono::steady_clock::now() < deadline) {
    dm.poll();
    player.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_TRUE(player.inCampaign());
  app_ui::refresh(ui, views, player);
  EXPECT_FALSE(ui.element(ui.button(views.endSession)->placement)->placement.visible);
  EXPECT_TRUE(ui.element(ui.button(views.logout)->placement)->placement.visible);
  EXPECT_EQ(ui.element(ui.button(views.logout)->placement)->parent, views.commands);
  EXPECT_TRUE(ui.button(views.logout)->text.empty());
  EXPECT_EQ(ui.button(views.logout)->icon, theme.resources.at("arrow-up-right"));
  EXPECT_EQ(ui.label(views.commandTitle)->text, "Player Commands");
  ui.drainEvents();
  click(views.logout);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::Logout;
  }));
  player.cancelJoin();
  app_ui::refresh(ui, views, player);
  EXPECT_FALSE(ui.element(ui.button(views.endSession)->placement)->placement.visible);
  EXPECT_FALSE(ui.element(ui.button(views.logout)->placement)->placement.visible);
}

TEST_F(AppUiTest, RosterAndChatSharePlayerColorsAcrossClientsAndRosterChanges) {
  vtt::Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address));
  ASSERT_TRUE(bob.join("Bob", address));
  auto until = [&](auto done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
      for (auto *session : {&dm, &alice, &bob})
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  };
  ASSERT_TRUE(until([&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  const auto bobId = bob.playerId();
  ASSERT_TRUE(alice.sendChat("Olá 🎲"));
  ASSERT_TRUE(bob.sendChat("Hi"));
  ASSERT_TRUE(dm.sendChat("Welcome"));
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  ASSERT_TRUE(until([&] {
    return alice.chat().size() == 4 && bob.chat().size() == 4;
  }));
  ui.changeView(views.game);
  // Reuse the UI rows between the host/client histories: their local system
  // entries differ, so rows must reset both kind styling and sender color.
  for (const auto *session : {&dm, &alice, &bob, &dm}) {
    app_ui::resize(ui, views, 900, 600);
    app_ui::refresh(ui, views, *session);
    ASSERT_EQ(views.rosterRows.size(), 3);
    float previousBottom = 0;
    for (size_t i = 0; i < session->players().size(); ++i) {
      const auto row = views.rosterRows[i];
      const auto &player = session->players()[i];
      EXPECT_NE(ui.label(row.label)->text.find(player.name.view()), std::string::npos);
      expectColor(ui.label(row.label)->color, player.color());
      const auto rect = ui.element(row.element)->rect;
      EXPECT_GE(rect.y, previousBottom);
      previousBottom = rect.y + rect.h;
    }
    for (size_t i = 0; i < session->chat().size(); ++i) {
      const auto *label = ui.label(views.chatRows[i].label);
      const auto &message = session->chat()[i];
      if (message.kind == vtt::ChatKind::Player) {
        expectColor(label->color, message.sender.color());
      } else {
        const auto style = message.kind == vtt::ChatKind::Roll
                               ? views.chatRollStyle : views.chatLogStyle;
        EXPECT_EQ(label->style, style);
        EXPECT_FLOAT_EQ(label->color.red(), ui.style(style)->text.red());
        EXPECT_FLOAT_EQ(label->color.green(), ui.style(style)->text.green());
        EXPECT_FLOAT_EQ(label->color.blue(), ui.style(style)->text.blue());
      }
    }
  }
  bob.cancelJoin();
  ASSERT_TRUE(until([&] { return dm.players().size() == 2; }));
  app_ui::refresh(ui, views, dm);
  EXPECT_FALSE(ui.element(views.rosterRows[2].element)->placement.visible);
  ASSERT_TRUE(bob.join("Charlie", address));
  ASSERT_TRUE(until([&] {
    return bob.inCampaign() && dm.players().size() == 3;
  }));
  ASSERT_NE(bobId, bob.playerId());
  app_ui::refresh(ui, views, dm);
  ASSERT_EQ(views.rosterRows.size(), 3); // Reuses the hidden row.
  EXPECT_EQ(ui.label(views.rosterRows[2].label)->text, "Charlie");
  expectColor(ui.label(views.rosterRows[2].label)->color,
              vtt::colorForPlayer(bob.playerId()));
  for (size_t i = 0; i < dm.chat().size(); ++i)
    if (dm.chat()[i].sender.id == bobId)
      expectColor(ui.label(views.chatRows[i].label)->color,
                  vtt::colorForPlayer(bobId));
  dm.cancelJoin();
  app_ui::refresh(ui, views, dm);
  for (const auto row : views.rosterRows)
    EXPECT_FALSE(ui.element(row.element)->placement.visible);
}

TEST_F(AppUiTest, ChatInputAndWrappingPreserveUtf8Characters) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  app_ui::refresh(ui, views, session);
  const auto rect = ui.element(views.chatInputElement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + 10;
  event.button.y = rect.y + 10;
  ASSERT_TRUE(ui.processEvent(event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  std::string message = "Olá, ação e coração: 世界 ";
  for (int i = 0; i < 60; ++i)
    message += "é";
  message += " 🎲";
  event = {};
  event.type = SDL_EVENT_TEXT_INPUT;
  event.text.text = message.c_str();
  ASSERT_TRUE(ui.processEvent(event));
  EXPECT_EQ(ui.input(views.chatInput)->text, message);
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_BACKSPACE;
  ASSERT_TRUE(ui.processEvent(event));
  EXPECT_EQ(ui.input(views.chatInput)->text,
            message.substr(0, message.size() - 4));
  event = {};
  event.type = SDL_EVENT_TEXT_INPUT;
  event.text.text = "🎲";
  ASSERT_TRUE(ui.processEvent(event));
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_RETURN;
  ASSERT_TRUE(ui.processEvent(event));
  auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Submit && e.actionId == app_ui::SendChat;
  }));
  ASSERT_TRUE(session.sendChat(ui.input(views.chatInput)->text));
  session.poll();
  app_ui::refresh(ui, views, session, [](std::string_view text) {
    std::string unwrapped(text);
    std::erase(unwrapped, '\n');
    // No measurement call may receive a partial UTF-8 character, even when
    // the line width is reached in the middle of its encoded bytes.
    if (!unwrapped.empty())
      EXPECT_TRUE(net::validField(unwrapped, unwrapped.size(),
                                  net::TextEncoding::Utf8));
    return Size{float(text.size()) * 8, 20};
  });
  ASSERT_EQ(views.visibleChatRows, 1);
  auto rendered = ui.label(views.chatRows.front().label)->text;
  EXPECT_NE(rendered.find('\n'), std::string::npos);
  std::erase(rendered, '\n');
  EXPECT_EQ(rendered, "DM: " + message);
}

TEST_F(AppUiTest, GenuineRollUsesSystemFormatAndColorWhileImitationsStayPlain) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  ASSERT_TRUE(session.sendChat("/roll 1d20"));
  session.poll();
  ASSERT_EQ(session.chat().size(), 1);
  const std::string result(session.chat().back().text.view());
  ASSERT_TRUE(session.sendChat(result));
  session.poll();
  app_ui::refresh(ui, views, session);
  ASSERT_EQ(views.visibleChatRows, 2);
  const auto *roll = ui.label(views.chatRows[0].label);
  const auto *imitation = ui.label(views.chatRows[1].label);
  EXPECT_EQ(roll->text, "DM " + result);
  EXPECT_EQ(roll->style, views.chatRollStyle);
  EXPECT_EQ(imitation->text, "DM: " + result);
  EXPECT_EQ(imitation->style, views.chatMessageStyle);
  EXPECT_NE(roll->color.blue(), imitation->color.blue());
  EXPECT_NE(views.chatRollStyle, views.chatLogStyle);
  EXPECT_NE(roll->text.find(" (1D20)"), std::string::npos);
}

TEST_F(AppUiTest, CompoundRollKeepsGoldSystemFormatAndFullExpression) {
  vtt::Session session;
  session.newCampaign();
  ui.changeView(views.game);
  ASSERT_TRUE(session.sendChat("/roll 2d4 + 1d6"));
  session.poll();
  app_ui::refresh(ui, views, session);
  ASSERT_EQ(views.visibleChatRows, 1);
  const auto *label = ui.label(views.chatRows.front().label);
  EXPECT_EQ(label->style, views.chatRollStyle);
  EXPECT_TRUE(label->text.starts_with("DM rolled "));
  EXPECT_TRUE(label->text.ends_with(" (2D4 + 1D6)"));
  EXPECT_EQ(session.rollCount(4), 2);
  EXPECT_EQ(session.rollCount(6), 1);
}

TEST_F(AppUiTest,
       SceneCreatorIsDmOnlyAndEditorHasSceneListTileInputAndPlusIcon) {
  vtt::Session session;
  session.newCampaign();
  app_ui::refresh(ui, views, session);
  EXPECT_TRUE(ui.element(ui.button(views.openSceneCreator)->placement)
                  ->placement.visible);
  EXPECT_FALSE(ui.button(views.openSceneCreator)
                   ->enabled); // In-memory tests have no campaign directory.
  session.cancelJoin();
  app_ui::refresh(ui, views, session);
  EXPECT_FALSE(ui.element(ui.button(views.openSceneCreator)->placement)
                   ->placement.visible);
  ui.changeView(views.sceneEditor);
  ui.update();
  EXPECT_TRUE(ui.container(views.sceneList)->scrollable);
  EXPECT_EQ(ui.combo(views.newTileDistanceUnit)->items,
            (std::vector<std::string>{"mt", "inch"}));
  EXPECT_EQ(ui.input(views.newTileDistance)->text, "1");
  EXPECT_FALSE(ui.element(ui.input(views.tileDistance)->placement)->placement.enabled);
  EXPECT_TRUE(ui.button(views.addScene)->icon.valid());
  EXPECT_FALSE(views.sceneModalOpen);
  EXPECT_FALSE(
      ui.element(ui.container(views.sceneModal)->placement)->placement.visible);
  EXPECT_FALSE(
      ui.element(ui.input(views.tileSize)->placement)->placement.enabled);
  click(views.addScene);
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::AddScene;
  }));
}

TEST_F(AppUiTest,
       SceneListSupportsManyScenesSelectionAndScrollingAcrossChildGroups) {
  std::vector<vtt::Scene> scenes;
  for (uint32_t i = 1; i <= 90; ++i)
    scenes.push_back(
        {i, "Scene " + std::to_string(i), "scenes/example.jpg", 64});
  ui.changeView(views.sceneEditor);
  app_ui::resize(ui, views, 1280, 800);
  app_ui::refreshScenes(ui, views, scenes, 2);
  ASSERT_EQ(views.sceneRows.size(), scenes.size());
  EXPECT_EQ(ui.button(views.sceneRows[1].button)->style,
            views.selectedSceneStyle);
  EXPECT_EQ(ui.label(views.selectedSceneName)->text, "Scene 2");
  EXPECT_TRUE(
      ui.element(ui.input(views.tileSize)->placement)->placement.enabled);
  EXPECT_TRUE(ui.element(ui.input(views.tileDistance)->placement)->placement.enabled);
  EXPECT_TRUE(ui.element(ui.combo(views.tileDistanceUnit)->placement)->placement.enabled);
  EXPECT_GT(ui.container(views.sceneList)->scrollMaxY, 0);
  ui.setScroll(views.sceneList, 0, 100000);
  ui.update();
  const auto lastRect =
      ui.element(ui.button(views.sceneRows.back().button)->placement)->rect;
  const auto listRect = ui.container(views.sceneList)->content;
  const auto lastElement = ui.button(views.sceneRows.back().button)->placement;
  const auto hit =
      ui.hitTest(lastRect.x + lastRect.w / 2, lastRect.y + lastRect.h / 2);
  EXPECT_EQ(hit, lastElement)
      << "hit type "
      << (ui.element(hit) ? int(ui.element(hit)->component.type) : -1);
  EXPECT_GE(lastRect.y, listRect.y) << ui.container(views.sceneList)->scrollY;
  EXPECT_LE(lastRect.y + lastRect.h, listRect.y + listRect.h)
      << "scroll " << ui.container(views.sceneList)->scrollY;
  click(views.sceneRows.back().button);
  auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(),
                          [](const auto &e) {
                            return e.type == UIEventType::Click &&
                                   e.actionId == app_ui::SelectScene;
                          }))
      << "Last row " << lastRect.x << ',' << lastRect.y << ',' << lastRect.w
      << ',' << lastRect.h << " list " << listRect.x << ',' << listRect.y << ','
      << listRect.w << ',' << listRect.h;
  scenes.resize(1);
  app_ui::refreshScenes(ui, views, scenes, 1);
  ASSERT_EQ(views.sceneRows.size(), 1);
  EXPECT_EQ(ui.label(views.selectedSceneName)->text, "Scene 1");
  app_ui::refreshScenes(ui, views, {}, 0);
  EXPECT_TRUE(views.sceneRows.empty());
  EXPECT_FALSE(
      ui.element(ui.input(views.tileSize)->placement)->placement.enabled);
}

TEST_F(AppUiTest, NewSceneModalBlocksBackgroundAndEmitsCreateAndCancelActions) {
  ui.changeView(views.sceneEditor);
  ui.update();
  app_ui::showSceneModal(ui, views, true);
  app_ui::resize(ui, views, 1280, 800);
  EXPECT_FALSE(ui.element(ui.container(views.editorWorkspace)->placement)
                   ->placement.enabled);
  EXPECT_TRUE(views.sceneModalOpen);
  EXPECT_FALSE(ui.element(ui.container(views.editorWorkspace)->placement)
                   ->placement.enabled);
  click(views.addScene);
  auto events = ui.drainEvents();
  EXPECT_FALSE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::AddScene;
  }));
  click(views.createScene);
  events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::CreateScene;
  }));
  click(views.cancelScene);
  events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::CancelScene;
  }));
  app_ui::showSceneModal(ui, views, false);
  EXPECT_FALSE(views.sceneModalOpen);
  EXPECT_TRUE(ui.element(ui.container(views.editorWorkspace)->placement)
                  ->placement.enabled);
}

TEST_F(AppUiTest, SceneEditorAndNewSceneModalRemainInsideTheMinimumWindow) {
  ui.changeView(views.sceneEditor);
  app_ui::resize(ui, views, 900, 600);
  EXPECT_FALSE(
      ui.element(ui.container(views.sceneModal)->placement)->placement.visible);
  auto tile = ui.element(ui.input(views.tileSize)->placement)->rect;
  EXPECT_GE(tile.x, 0);
  EXPECT_GE(tile.y, 0);
  EXPECT_LE(tile.x + tile.w, 900);
  EXPECT_LE(tile.y + tile.h, 600);
  app_ui::showSceneModal(ui, views, true);
  for (auto button :
       {views.createScene, views.cancelScene, views.browseSceneImage}) {
    const auto rect = ui.element(ui.button(button)->placement)->rect;
    EXPECT_GE(rect.x, 0);
    EXPECT_GE(rect.y, 0);
    EXPECT_LE(rect.x + rect.w, 900);
    EXPECT_LE(rect.y + rect.h, 600);
  }
  auto preview = app_ui::scenePreviewBounds(900, 600);
  EXPECT_GT(preview.width, 0);
  EXPECT_GT(preview.height, 0);
  EXPECT_LE(preview.x + preview.width, 900);
  EXPECT_LE(preview.y + preview.height, 600);
}

TEST_F(AppUiTest, GameSceneComboTracksImportedScenesAndEmitsSelectionByStableId) {
  struct TemporaryDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("duskvtt-game-scenes-ui-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TemporaryDirectory() { std::error_code ec; std::filesystem::remove_all(path, ec); }
  } temporary;
  ASSERT_TRUE(std::filesystem::create_directory(temporary.path));
  vtt::Session session;
  ASSERT_TRUE(session.newCampaign("Adventure", 20912, temporary.path)) << session.error();
  ui.changeView(views.game);
  app_ui::refresh(ui, views, session);
  EXPECT_EQ(ui.combo(views.scene)->items, (std::vector<std::string>{"No scenes"}));
  EXPECT_FALSE(ui.element(ui.combo(views.scene)->placement)->placement.enabled);
  const auto image = temporary.path / "map.png";
  { std::ofstream file(image); file << "image data"; }
  ASSERT_TRUE(session.createScene("Forest", image));
  ASSERT_TRUE(session.createScene("Cave", image));
  app_ui::refresh(ui, views, session);
  EXPECT_EQ(ui.combo(views.scene)->items,
            (std::vector<std::string>{"Forest", "Cave"}));
  EXPECT_EQ(views.gameSceneIds, (std::vector<uint32_t>{1, 2}));
  EXPECT_TRUE(ui.element(ui.combo(views.scene)->placement)->placement.enabled);
  auto rect = ui.element(ui.combo(views.scene)->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + 30;
  event.button.y = rect.y + 20;
  ASSERT_TRUE(ui.processEvent(event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  for (auto key : {SDLK_DOWN, SDLK_RETURN}) {
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = key;
    ASSERT_TRUE(ui.processEvent(event));
  }
  const auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::ValueChanged &&
           e.actionId == app_ui::ChooseGameScene;
  }));
  ASSERT_EQ(ui.combo(views.scene)->selected, 1);
  ASSERT_TRUE(session.selectScene(views.gameSceneIds[ui.combo(views.scene)->selected]));
  app_ui::refresh(ui, views, session);
  EXPECT_EQ(ui.combo(views.scene)->items.front(), "Cave");
  EXPECT_EQ(views.gameSceneIds.front(), session.activeSceneId());
  // Ordinary refreshes preserve the component and popup interaction state.
  const auto stable = views.scene;
  app_ui::refresh(ui, views, session);
  EXPECT_EQ(stable, views.scene);
  // A live scene update must not attach the replacement combo outside the
  // disabled game workspace while the exit confirmation is visible.
  app_ui::showExitModal(ui, views, true);
  ASSERT_TRUE(session.createScene("Town", image));
  app_ui::refresh(ui, views, session);
  rect = ui.element(ui.combo(views.scene)->placement)->rect;
  event = {};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + 30;
  event.button.y = rect.y + 20;
  ui.processEvent(event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  EXPECT_FALSE(ui.combo(views.scene)->open);
  EXPECT_EQ(ui.activeView(), views.game);
  app_ui::showExitModal(ui, views, false);
  session.cancelJoin();
  app_ui::refresh(ui, views, session);
  EXPECT_FALSE(ui.element(ui.combo(views.scene)->placement)->placement.visible);
  EXPECT_TRUE(views.gameSceneIds.empty());
}

TEST_F(AppUiTest, SceneSettingsDisableGridlessTilesAndIdentifyTheMainScene) {
  std::vector<vtt::Scene> scenes{
      {1, "Intro", "scenes/intro.jpg", 64, true, true},
      {2, "Map", "scenes/map.jpg", 32, false, false}};
  ui.changeView(views.sceneEditor);
  app_ui::resize(ui, views, 1280, 800);
  app_ui::refreshScenes(ui, views, scenes, 1);
  EXPECT_TRUE(ui.checkbox(views.sceneGridless)->checked);
  EXPECT_FALSE(ui.element(ui.input(views.tileSize)->placement)->placement.enabled);
  EXPECT_FALSE(ui.button(views.mainScene)->enabled);
  EXPECT_NE(ui.label(views.selectedSceneName)->text.find("Main scene"), std::string::npos);
  EXPECT_EQ(ui.label(views.tileHint)->text, "No grid or tokens.");
  const auto rect = ui.element(ui.checkbox(views.sceneGridless)->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + rect.w / 2;
  event.button.y = rect.y + rect.h / 2;
  ASSERT_TRUE(ui.processEvent(event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  auto events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::ValueChanged && e.actionId == app_ui::ToggleSceneGridless;
  }));
  app_ui::refreshScenes(ui, views, scenes, 2);
  EXPECT_FALSE(ui.checkbox(views.sceneGridless)->checked);
  EXPECT_TRUE(ui.element(ui.input(views.tileSize)->placement)->placement.enabled);
  EXPECT_TRUE(ui.button(views.mainScene)->enabled);
  click(views.mainScene);
  events = ui.drainEvents();
  EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click && e.actionId == app_ui::SetMainScene;
  }));
  app_ui::refreshScenes(ui, views, {}, 0);
  EXPECT_FALSE(ui.checkbox(views.sceneGridless)->enabled);
  EXPECT_FALSE(ui.button(views.mainScene)->enabled);
}

TEST_F(AppUiTest, GridlessAndMainCreationOptionsFitAndRemainInsideTheModal) {
  ui.changeView(views.sceneEditor);
  app_ui::resize(ui, views, 900, 600);
  app_ui::showSceneModal(ui, views, true);
  for (auto id : {views.newSceneGridless, views.newSceneMain}) {
    const auto rect = ui.element(ui.checkbox(id)->placement)->rect;
    EXPECT_GE(rect.x, 0);
    EXPECT_GE(rect.y, 0);
    EXPECT_LE(rect.x + rect.w, 900);
    EXPECT_LE(rect.y + rect.h, 600);
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    ASSERT_TRUE(ui.processEvent(event));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ui.processEvent(event);
    EXPECT_TRUE(ui.checkbox(id)->checked);
  }
  EXPECT_FALSE(ui.element(ui.container(views.editorWorkspace)->placement)->placement.enabled);
  const auto create = ui.element(ui.button(views.createScene)->placement)->rect;
  const auto options = ui.element(ui.checkbox(views.newSceneMain)->placement)->rect;
  EXPECT_GT(create.y, options.y + options.h);
}

TEST_F(AppUiTest,
       AssignedTokenIconsOpenOnlyTheOwnersPickerAndSelectionIsSynced) {
  namespace fs = std::filesystem;
  struct Temporary {
    fs::path root =
        fs::temp_directory_path() /
        ("duskvtt-roster-tokens-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Temporary() {
      std::error_code error;
      fs::remove_all(root, error);
    }
  } temporary;
  ASSERT_TRUE(fs::create_directory(temporary.root));
  vtt::Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Roster", 0, temporary.root));
  {
    std::ofstream file(temporary.root / "map.png");
    file << "test map";
  }
  ASSERT_TRUE(dm.createScene("Arena", temporary.root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  ASSERT_TRUE(dm.placeToken(0, {32, 32}));
  ASSERT_TRUE(dm.placeToken(1, {96, 32}));
  ASSERT_TRUE(dm.placeToken(2, {160, 32}));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", "127.0.0.1:" + std::to_string(dm.port()),
                         temporary.root));
  auto until = [&](auto done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
      dm.poll();
      alice.poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  };
  ASSERT_TRUE(
      until([&] { return alice.inCampaign() && alice.players().size() == 2; }));
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, alice);
  ui.update();
  ASSERT_EQ(views.rosterTokenButtons.size(), 2);
  const auto placeholder = views.rosterTokenButtons[1];
  EXPECT_EQ(ui.button(placeholder)->icon, views.defaultRosterIcon);
  EXPECT_TRUE(ui.element(ui.button(placeholder)->placement)->placement.visible);
  ASSERT_TRUE(dm.assignToken(1, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(2, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(3, 0));
  ASSERT_TRUE(until([&] { return alice.tokens() == dm.tokens(); }));
  for (auto &resource : views.tokenResources)
    resource = ui.createResource(INVALID_TEXTURE_ID, {0, 0, 64, 64});
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, alice);
  ui.update();
  ASSERT_EQ(views.rosterTokenButtons.size(), 2);
  const auto icon = views.rosterTokenButtons[1];
  EXPECT_EQ(ui.button(icon)->icon, views.tokenResources[0]);
  const auto iconRect = ui.element(ui.button(icon)->placement)->rect;
  const auto nameRect = ui.element(views.rosterRows[1].element)->rect;
  EXPECT_GE(nameRect.x, iconRect.x + iconRect.w);
  EXPECT_TRUE(ui.element(ui.button(icon)->placement)->placement.visible);
  click(views.rosterTokenButtons[0]);
  for (const auto &event : ui.drainEvents())
    app_ui::rosterTokenAction(ui, views, alice, event);
  EXPECT_FALSE(ui.contextMenuOpen()); // Another player's icon cannot change
                                      // their selection.
  click(icon);
  for (const auto &event : ui.drainEvents())
    app_ui::rosterTokenAction(ui, views, alice, event);
  ASSERT_TRUE(ui.contextMenuOpen());
  ui.buildRenderCommands();
  EXPECT_TRUE(std::any_of(
      ui.commands().begin(), ui.commands().end(), [](const auto &c) {
        return c.text.find("#1 - Arena") != std::string::npos;
      }));
  EXPECT_TRUE(std::any_of(
      ui.commands().begin(), ui.commands().end(), [](const auto &c) {
        return c.text.find("#2 - Arena") != std::string::npos;
      }));
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_HOME;
  ui.processEvent(key);
  key.key.key = SDLK_DOWN;
  ui.processEvent(key);
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  for (const auto &event : ui.drainEvents())
    app_ui::rosterTokenAction(ui, views, alice, event);
  ASSERT_TRUE(until([&] {
    return vtt::rosterToken(dm.tokens(), "Alice")->id == 2 &&
           alice.tokens() == dm.tokens();
  }));
  app_ui::refresh(ui, views, alice);
  ui.update();
  EXPECT_EQ(ui.button(icon)->icon, views.tokenResources[1]);
  click(icon);
  for (const auto &event : ui.drainEvents())
    app_ui::rosterTokenAction(ui, views, alice, event);
  ASSERT_TRUE(ui.contextMenuOpen());
  ASSERT_TRUE(dm.unassignToken(2));
  ASSERT_TRUE(until([&] { return alice.tokens() == dm.tokens(); }));
  app_ui::refresh(ui, views, alice);
  ui.update();
  EXPECT_FALSE(ui.contextMenuOpen()); // A stale ownership list is dismissed.
  EXPECT_EQ(ui.button(icon)->icon, views.tokenResources[0]);
  ASSERT_TRUE(dm.unassignToken(1));
  ASSERT_TRUE(until([&] { return alice.tokens() == dm.tokens(); }));
  app_ui::refresh(ui, views, alice);
  ui.update();
  EXPECT_TRUE(ui.element(ui.button(icon)->placement)->placement.visible);
  EXPECT_EQ(ui.button(icon)->icon, views.tokenResources[0]);
  EXPECT_TRUE(vtt::rosterToken(alice.entities(), "Alice")->characterLinked);
}

TEST_F(AppUiTest, GmCanChooseAnyDmExpressionWithoutAnAssignedToken) {
  namespace fs = std::filesystem;
  struct Temporary {
    fs::path root = fs::temp_directory_path() /
        ("duskvtt-dm-icon-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Temporary() { std::error_code ec; fs::remove_all(root, ec); }
  } temporary;
  ASSERT_TRUE(fs::create_directory(temporary.root));
  vtt::Session dm, alice;
  ASSERT_TRUE(dm.newCampaign("Roster", 0, temporary.root, "Keeper"));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", "127.0.0.1:" + std::to_string(dm.port()),
                         temporary.root));
  const auto until = [&](auto done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
      dm.poll(); alice.poll();
      if (done()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  };
  ASSERT_TRUE(until([&] { return alice.inCampaign() && alice.players().size() == 2; }));
  for (auto &resource : views.dmResources)
    resource = ui.createResource(INVALID_TEXTURE_ID, {0, 0, 221, 245});
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::refresh(ui, views, dm);
  ui.update();
  const auto icon = views.rosterTokenButtons[0];
  EXPECT_TRUE(ui.element(ui.button(icon)->placement)->placement.visible);
  EXPECT_EQ(ui.button(icon)->icon, views.dmResources[0]);
  const auto name = ui.element(views.rosterRows[0].element)->rect;
  const auto image = ui.element(ui.button(icon)->placement)->rect;
  EXPECT_GE(name.x, image.x + image.w);
  const auto route = [&](vtt::Session &session) {
    for (const auto &event : ui.drainEvents())
      app_ui::rosterTokenAction(ui, views, session, event);
  };
  const auto choose = [&](SDL_Keycode keycode) {
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = keycode;
    ui.processEvent(key);
    key.key.key = SDLK_RETURN;
    ui.processEvent(key);
    route(dm);
  };
  click(icon); route(dm);
  ASSERT_TRUE(ui.contextMenuOpen());
  EXPECT_EQ(views.rosterMenuTokens.size(), vtt::DmPortraits.size());
  app_ui::refresh(ui, views, dm);
  EXPECT_TRUE(ui.contextMenuOpen()); // No assigned tokens are required.
  ui.buildRenderCommands();
  EXPECT_TRUE(std::any_of(ui.commands().begin(), ui.commands().end(),
      [](const auto &c) { return c.text == "Angry"; }));
  choose(SDLK_END);
  EXPECT_EQ(dm.dmIcon(), 7);
  EXPECT_FALSE(ui.contextMenuOpen());
  ASSERT_TRUE(until([&] { return alice.dmIcon() == 7; }));
  app_ui::refresh(ui, views, alice);
  ui.update();
  EXPECT_EQ(ui.button(icon)->icon, views.dmResources[7]);
  click(icon); route(alice);
  EXPECT_FALSE(ui.contextMenuOpen()); // A player cannot edit the DM's icon.
  app_ui::refresh(ui, views, dm);
  ui.update();
  click(icon); route(dm);
  ASSERT_TRUE(ui.contextMenuOpen());
  choose(SDLK_HOME);
  EXPECT_EQ(dm.dmIcon(), 0); // Index zero must remain a valid menu choice.
  ASSERT_TRUE(until([&] { return alice.dmIcon() == 0; }));
  EXPECT_TRUE(dm.tokens().empty());
  EXPECT_TRUE(alice.tokens().empty());
}
