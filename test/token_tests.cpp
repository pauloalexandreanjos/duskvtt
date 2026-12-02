#include "token_sync.hpp"
#include "token_tabletop.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <fstream>
#include <functional>
#include <gtest/gtest.h>
#include <thread>

using namespace vtt;
namespace fs = std::filesystem;
TEST(TokenGeometry, SnapsCompleteCellsAndRejectsOffTableAndNonfiniteDrops) {
  const auto point = tokenDropPoint({70, 130}, {1024, 768}, 64);
  ASSERT_TRUE(point);
  EXPECT_FLOAT_EQ(point->x, 96);
  EXPECT_FLOAT_EQ(point->y, 160);
  EXPECT_FALSE(tokenDropPoint({-1, 10}, {1024, 768}, 64));
  EXPECT_FALSE(tokenDropPoint({1024, 10}, {1024, 768}, 64));
  EXPECT_FALSE(
      tokenDropPoint({990, 10}, {1000, 768}, 64)); // Partial edge cell.
  EXPECT_FALSE(tokenDropPoint({NAN, 10}, {1024, 768}, 64));
  EXPECT_FALSE(tokenDropPoint({10, 10}, {1024, 768}, INFINITY));
  EXPECT_FALSE(tokenDropPoint({10, 10}, {1024, 768}, 0));
  const auto fractional = tokenDropPoint({40, 70}, {200, 200}, 32.5);
  ASSERT_TRUE(fractional);
  EXPECT_FLOAT_EQ(fractional->x, 48.75);
  EXPECT_FLOAT_EQ(fractional->y, 81.25);
}
TEST(TokenProtocol,
     SnapshotsRoundTripAndRejectInvalidCountsIdsPortraitsAndCoordinates) {
  net::EventParser parser;
  const TokensSync snapshot{8, {{1, 1, 0, 32, 32}, {3, 2, 3, 65.5, 130}}};
  auto packet = parser.serialize(snapshot);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<TokensSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->revision, snapshot.revision);
  EXPECT_EQ(decoded->tokens, snapshot.tokens);
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<TokensSync>(*packet));
  for (const auto &invalid :
       std::vector<Token>{{0, 1, 0, 32, 32},
                          {1, 0, 0, 32, 32},
                          {1, 1, uint8_t(TokenPortraits.size()), 32, 32},
                          {1, 1, 0, -1, 32},
                          {1, 1, 0, NAN, 32},
                          {1, 1, 0, 32, INFINITY}})
    EXPECT_FALSE(parser.serialize(TokensSync{1, {invalid}}));
  EXPECT_FALSE(parser.serialize(TokensSync{0, {}}));
  EXPECT_FALSE(parser.serialize(
      TokensSync{1, {snapshot.tokens[0], snapshot.tokens[0]}}));
  std::vector<Token> many;
  for (uint32_t i = 1; i <= MaxTokens; ++i)
    many.push_back({i, 1, 0, 32, 32});
  ASSERT_TRUE(parser.serialize(TokensSync{1, many}));
  many.push_back({513, 1, 0, 32, 32});
  EXPECT_FALSE(parser.serialize(TokensSync{1, many}));
  net::Packet malformed(net::EventType::VTT_TOKENS);
  ASSERT_TRUE(malformed.writeU64(1));
  ASSERT_TRUE(malformed.writeU16(512));
  EXPECT_FALSE(parser.parse<TokensSync>(malformed));
}
TEST(TokenProtocol, DmIconSyncsWithoutTokensAndLegacySnapshotsDefaultToIdle) {
  net::EventParser parser;
  for (uint8_t icon = 0; icon < DmPortraits.size(); ++icon) {
    auto packet = parser.serialize(TokensSync{1, {}, icon});
    ASSERT_TRUE(packet);
    const auto decoded = parser.parse<TokensSync>(*packet);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->dmIcon, icon);
    EXPECT_TRUE(decoded->tokens.empty());
  }
  EXPECT_FALSE(parser.serialize(TokensSync{1, {}, 8}));
  net::Packet legacy(net::EventType::VTT_TOKENS);
  ASSERT_TRUE(legacy.writeU64(1));
  ASSERT_TRUE(legacy.writeU8(2));
  ASSERT_TRUE(legacy.writeU16(0));
  const auto decoded = parser.parse<TokensSync>(legacy);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->dmIcon, 0);
  for (const auto icon : {8, 255}) {
    net::Packet invalid(net::EventType::VTT_TOKENS);
    ASSERT_TRUE(invalid.writeU64(1));
    ASSERT_TRUE(invalid.writeU8(3));
    ASSERT_TRUE(invalid.writeU16(0));
    ASSERT_TRUE(invalid.writeU8(uint8_t(icon)));
    EXPECT_FALSE(parser.parse<TokensSync>(invalid));
  }
  net::Packet truncated(net::EventType::VTT_TOKENS);
  ASSERT_TRUE(truncated.writeU64(1));
  ASSERT_TRUE(truncated.writeU8(3));
  ASSERT_TRUE(truncated.writeU16(0));
  EXPECT_FALSE(parser.parse<TokensSync>(truncated));
}
TEST(TokenProtocol, MoveRequestsValidateIdsCoordinatesLengthAndTrailingBytes) {
  net::EventParser parser;
  const TokenMove move{17, 3, 65.5, 130.25};
  auto packet = parser.serialize(move);
  ASSERT_TRUE(packet);
  EXPECT_EQ(packet->size(), net::Packet::headerSize + 24);
  const auto decoded = parser.parse<TokenMove>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->token, 17);
  EXPECT_EQ(decoded->scene, 3);
  EXPECT_DOUBLE_EQ(decoded->x, 65.5);
  EXPECT_DOUBLE_EQ(decoded->y, 130.25);
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<TokenMove>(*packet));
  for (const auto invalid : std::vector<TokenMove>{
           {0, 1, 0, 0}, {1, 0, 0, 0}, {1, 1, -1, 0}, {1, 1, 0, -1},
           {1, 1, NAN, 0}, {1, 1, 0, INFINITY},
           {1, 1, MaxTokenCoordinate + 1, 0}}) {
    EXPECT_FALSE(parser.serialize(invalid));
    net::Packet malformed(net::EventType::VTT_TOKEN_MOVE);
    ASSERT_TRUE(malformed.writeU32(invalid.token));
    ASSERT_TRUE(malformed.writeU32(invalid.scene));
    ASSERT_TRUE(malformed.writeU64(std::bit_cast<uint64_t>(invalid.x)));
    ASSERT_TRUE(malformed.writeU64(std::bit_cast<uint64_t>(invalid.y)));
    EXPECT_FALSE(parser.parse<TokenMove>(malformed));
  }
  auto valid = parser.serialize(move);
  ASSERT_TRUE(valid);
  for (size_t size = 0; size < 24; ++size) {
    net::Packet truncated(net::EventType::VTT_TOKEN_MOVE);
    ASSERT_TRUE(truncated.writeBytes(valid->bytes().subspan(net::Packet::headerSize, size)));
    EXPECT_FALSE(parser.parse<TokenMove>(truncated));
  }
}
class TokenFiles : public testing::Test {
protected:
  fs::path root;
  Campaign campaign;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-tokens-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
    auto created = createCampaignFiles("Tokens", 20912, root);
    ASSERT_TRUE(created);
    campaign = *created.campaign;
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(root, ec);
    enet_deinitialize();
  }
  static void write(const fs::path &path, std::string_view value) {
    std::ofstream output(path);
    output << value;
    ASSERT_TRUE(output);
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(4);
    do {
      for (auto *s : sessions)
        s->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
};
TEST_F(TokenFiles,
       PlacementsMovesAndRemovalPersistAndFailedWritesKeepPreviousState) {
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(fs::is_regular_file(campaign.directory / "tokens.json"));
  ASSERT_TRUE(library.add(1, 0, {32, 32}, error));
  ASSERT_TRUE(library.add(2, 3, {96, 96}, error));
  ASSERT_TRUE(library.move(1, {160, 96}, error));
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(campaign, error));
  EXPECT_EQ(restored.tokens(), library.tokens());
  ASSERT_TRUE(library.remove(2, error));
  ASSERT_TRUE(library.add(1, 1, {32, 96}, error));
  EXPECT_EQ(library.tokens().back().id, 3); // A removed ID is not recycled.
  const auto saved = library.tokens();
  EXPECT_FALSE(library.add(1, uint8_t(TokenPortraits.size()), {32, 32}, error));
  EXPECT_FALSE(library.move(1, {NAN, 0}, error));
  EXPECT_FALSE(library.remove(100, error));
  EXPECT_EQ(library.tokens(), saved);
  fs::remove(campaign.directory / "tokens.json");
  ASSERT_TRUE(fs::create_directory(campaign.directory / "tokens.json"));
  EXPECT_FALSE(library.move(1, {32, 32}, error));
  EXPECT_EQ(library.tokens(), saved);
}
TEST_F(TokenFiles, DmIconPersistsIndependentlyAndFailedChangesKeepPreviousState) {
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.selectDmIcon(7, error));
  EXPECT_TRUE(library.tokens().empty());
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(campaign, error));
  EXPECT_EQ(restored.dmIcon(), 7);
  ASSERT_TRUE(library.add(1, 0, {32, 32}, error));
  ASSERT_TRUE(library.assign(1, "Alice", error));
  ASSERT_TRUE(library.select(1, "Alice", error));
  ASSERT_TRUE(library.move(1, {96, 32}, error));
  ASSERT_TRUE(library.remove(1, error));
  ASSERT_TRUE(restored.open(campaign, error));
  EXPECT_EQ(restored.dmIcon(), 7);
  EXPECT_TRUE(restored.tokens().empty());
  EXPECT_FALSE(library.selectDmIcon(8, error));
  EXPECT_EQ(library.dmIcon(), 7);
  fs::remove(campaign.directory / "tokens.json");
  ASSERT_TRUE(fs::create_directory(campaign.directory / "tokens.json"));
  EXPECT_FALSE(library.selectDmIcon(3, error));
  EXPECT_EQ(library.dmIcon(), 7);
  fs::remove(campaign.directory / "tokens.json");
  for (const auto value : {"8", "-1", "1.5", "\"idle\""}) {
    write(campaign.directory / "tokens.json",
          "{\"version\":1,\"tokens\":[],\"dmIcon\":" + std::string(value) + "}");
    EXPECT_FALSE(library.open(campaign, error));
    EXPECT_EQ(library.dmIcon(), 7);
  }
  library.clear();
  EXPECT_EQ(library.dmIcon(), 0);
}
TEST_F(TokenFiles, OnlyGmChoosesDmIconAndChoiceSyncsWithoutAnyTokens) {
  fs::remove_all(campaign.directory);
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Tokens", 0, root, "Keeper"));
  ASSERT_TRUE(dm.selectDmIcon(3));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.inCampaign(); }));
  EXPECT_EQ(alice.dmIcon(), 3);
  EXPECT_FALSE(alice.selectDmIcon(7));
  EXPECT_EQ(dm.dmIcon(), 3);
  ASSERT_TRUE(dm.selectDmIcon(0));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.dmIcon() == 0; }));
  EXPECT_FALSE(dm.selectDmIcon(8));
  EXPECT_EQ(dm.dmIcon(), 0);
  ASSERT_TRUE(dm.selectDmIcon(6));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && alice.dmIcon() == 6 && bob.dmIcon() == 6;
  }));
  EXPECT_TRUE(dm.tokens().empty());
  EXPECT_TRUE(alice.tokens().empty());
  alice.cancelJoin();
  EXPECT_EQ(alice.dmIcon(), 0);
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && alice.dmIcon() == 6;
  }));
  write(dm.campaign()->directory / "campaign.json",
        "{\"version\":1,\"name\":\"Tokens\",\"serverPort\":" +
            std::to_string(dm.port()) + "}");
  Session restored;
  ASSERT_TRUE(restored.continueCampaign(dm.campaign()->directory / "campaign.json"));
  EXPECT_EQ(restored.dmIcon(), 6);
  EXPECT_TRUE(restored.tokens().empty());
  ASSERT_TRUE(restored.newCampaign("Other", 0, root));
  EXPECT_EQ(restored.dmIcon(), 0);
}
TEST_F(TokenFiles, PaletteSlidesAboveChatAndSupportsGmDraggingAndCancellation) {
  using namespace dusk;
  using namespace dusk::ui;
  GraphicsContext gpu;
  const auto source = fs::path(PDF_TEST_SOURCE_DIR);
  if (!gpu.init(64, 64, source / "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << "SDL GPU unavailable";
  auto &renderer = gpu.renderer();
  std::array<SpriteId, TokenSpriteSheets.size()> sprites;
  for (size_t i = 0; i < sprites.size(); ++i) {
    const auto name = std::string(TokenSpriteSheets[i]);
    renderer.textures().load("duskvtt-" + name,
                             (source / "assets" / (name + ".png")).string());
    sprites[i] = renderer.sprites().load(
        name, (source / "assets/sprites" / (name + ".json")).string(),
        renderer.textures());
    ASSERT_NE(sprites[i], INVALID_SPRITE_ID);
  }
  for (const auto &portrait : TokenPortraits) {
    const auto &sheet = renderer.sprites().access(sprites[portrait.sheet]);
    const auto *idle = sheet.animation(std::string(portrait.name) + "-idle");
    ASSERT_NE(idle, nullptr) << portrait.name;
    ASSERT_EQ(idle->frames.size(), 1);
    EXPECT_FALSE(idle->loop);
    const auto *frame = sheet.frame(idle->frames.front());
    ASSERT_NE(frame, nullptr);
    EXPECT_GE(frame->source.x, 0);
    EXPECT_GE(frame->source.y, 0);
    EXPECT_LE(frame->source.x + frame->source.w, portrait.sheet ? 1536 : 1774);
    EXPECT_LE(frame->source.y + frame->source.h, portrait.sheet ? 1024 : 887);
  }
  renderer.textures().load("duskvtt-dust",
                           (source / "assets/dust.png").string());
  const auto dust = renderer.sprites().load(
      "dust", (source / "assets/sprites/dust.json").string(),
      renderer.textures());
  ASSERT_NE(dust, INVALID_SPRITE_ID);
  const auto &dustSheet = renderer.sprites().access(dust);
  const auto *drop = dustSheet.animation("drop");
  ASSERT_NE(drop, nullptr);
  ASSERT_EQ(drop->frames.size(), 32);
  EXPECT_FALSE(drop->loop);
  EXPECT_EQ(drop->frameDurationMs, 30);
  for (const auto index : drop->frames) {
    const auto *frame = dustSheet.frame(index);
    ASSERT_NE(frame, nullptr);
    EXPECT_GE(frame->source.x, 0);
    EXPECT_GE(frame->source.y, 0);
    EXPECT_LE(frame->source.x + frame->source.w, 1774);
    EXPECT_LE(frame->source.y + frame->source.h, 887);
  }
  ASSERT_TRUE(renderer.textures().execute());
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Palette", 0, root));
  ASSERT_TRUE(dm.createScene("Arena", source / "assets/tokens.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  ASSERT_TRUE(dm.setSceneTileDistance(dm.activeSceneId(), 2.5, DistanceUnit::Inch));
  UIContext ui;
  app_ui::Views views;
  views.game = ui.createView("Game");
  views.gameWorkspace = ui.createContainer(1280, 800);
  ASSERT_TRUE(ui.addInnerContainer(ui.rootContainer(views.game),
                                   views.gameWorkspace, {0, 0, 1280, 800}));
  ui.setViewport(1280, 800);
  JsonDocument theme;
  theme.styles["button"]["simple"] = ui.createStyle();
  for (auto group : {"button", "window", "label", "input", "combo", "checkbox", "scrollbar"})
    for (auto name : {"alt", "none", "default-window", "default", "title", "error", "track", "thumb"})
      theme.styles[group][name] = ui.createStyle();
  theme.resources["close"] =
      ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
  theme.resources["arrow-down-left"] =
      ui.createResource(INVALID_TEXTURE_ID, {96, 120, 24, 24});
  theme.resources["wizard"] =
      ui.createResource(INVALID_TEXTURE_ID, {24, 144, 24, 24});
  views.commands = ui.createContainer(260, 436);
  ASSERT_TRUE(ui.addInnerContainer(views.gameWorkspace, views.commands,
                                   {16, 16, 260, 436, Alignment::End, Alignment::End}));
  BoardCamera camera;
  camera.setBoard(1774, 887);
  app_ui::TokenTabletop tokens(dm, ui, views, camera, gpu);
  ASSERT_TRUE(tokens.build(theme, sprites, dust));
  EXPECT_TRUE(ui.button(tokens.toggleButton())->text.empty());
  EXPECT_EQ(ui.button(tokens.toggleButton())->icon, theme.resources.at("wizard"));
  EXPECT_EQ(ui.button(tokens.toggleButton())->style, theme.styles.at("button").at("simple"));
  const auto command = ui.element(ui.button(tokens.toggleButton())->placement)->placement;
  EXPECT_FLOAT_EQ(command.x, 0);
  EXPECT_FLOAT_EQ(command.y, 64);
  EXPECT_FLOAT_EQ(command.width, 48);
  EXPECT_FLOAT_EQ(command.height, 48);
  tokens.setBoardSize({1774, 887});
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  // Exercise image selection through creation, editing, and cancellation.
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::NewEntity}));
  ASSERT_TRUE(views.entityModalOpen);
  std::vector<ButtonId> portraitButtons;
  InputId nameInput, lightInput;
  ContainerId portraitList;
  std::function<void(ContainerId)> inspect = [&](ContainerId id) {
    const auto *container = ui.container(id);
    auto child = [&](ElementId element) {
      const auto ref = ui.element(element)->component;
      if (ref.type == ComponentType::Container)
        inspect({ref.index, ref.generation});
      else if (ref.type == ComponentType::Button) {
        const ButtonId button{ref.index, ref.generation};
        if (ui.button(button)->actionId == app_ui::SelectEntityPortrait) {
          portraitButtons.push_back(button);
          portraitList = ui.element(container->placement)->parent;
        }
      } else if (ref.type == ComponentType::Input) {
        const InputId input{ref.index, ref.generation};
        if (ui.input(input)->placeholder == "Entity name")
          nameInput = input;
        if (ui.input(input)->placeholder == "Light radius")
          lightInput = input;
      }
    };
    for (size_t i = 0; i < container->innerCount; ++i)
      child(container->innerElements[i]);
    for (size_t i = 0; i < container->outerCount; ++i)
      child(container->outerElements[i]);
  };
  inspect(ui.rootContainer(views.game));
  ASSERT_EQ(portraitButtons.size(), TokenPortraits.size());
  ASSERT_TRUE(nameInput.valid());
  ASSERT_TRUE(lightInput.valid());
  ASSERT_TRUE(portraitList.valid());
  EXPECT_GT(ui.container(portraitList)->scrollMaxY, 0);
  ui.setInputText(nameInput, "Monster portrait");
  for (const size_t choice :
       {size_t(4), size_t(28), size_t(52), TokenPortraits.size() - 1}) {
    const auto button = portraitButtons[choice];
    EXPECT_EQ(ui.button(button)->icon, views.tokenResources[choice]);
    const auto *resource = ui.resource(ui.button(button)->icon);
    ASSERT_NE(resource, nullptr);
    EXPECT_EQ(resource->sprite, sprites[TokenPortraits[choice].sheet]);
    ASSERT_TRUE(tokens.action({UIEventType::Click,
                               componentRef(ComponentType::Button, button),
                               app_ui::SelectEntityPortrait}));
  }
  const auto lastStyle = ui.button(portraitButtons.back())->style;
  EXPECT_NE(lastStyle, ui.button(portraitButtons.front())->style);
  ui.setInputText(lightInput, "3");
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::SaveEntity}));
  ASSERT_FALSE(views.entityModalOpen);
  ASSERT_EQ(dm.entities().size(), 1);
  EXPECT_EQ(dm.entities().front().portrait, TokenPortraits.size() - 1);
  EXPECT_DOUBLE_EQ(dm.entities().front().lightRange, 3);
  tokens.update(0);
  // Open the saved row and check that its image is selected and scrolled into
  // view.
  const auto row =
      ui.element(ui.button(tokens.paletteButtons().front())->placement)->parent;
  ButtonId edit;
  for (size_t i = 0; i < ui.container(row)->innerCount; ++i) {
    const auto ref = ui.element(ui.container(row)->innerElements[i])->component;
    if (ref.type == ComponentType::Button &&
        ui.button({ref.index, ref.generation})->actionId == app_ui::EditEntity)
      edit = {ref.index, ref.generation};
  }
  ASSERT_TRUE(edit.valid());
  ASSERT_TRUE(tokens.action({UIEventType::Click,
                             componentRef(ComponentType::Button, edit),
                             app_ui::EditEntity}));
  EXPECT_TRUE(views.entityModalOpen);
  EXPECT_EQ(ui.input(lightInput)->text, "3");
  EXPECT_EQ(ui.button(portraitButtons.back())->style, lastStyle);
  const auto lastRect =
      ui.element(ui.button(portraitButtons.back())->placement)->rect;
  const auto listRect = ui.container(portraitList)->outer;
  EXPECT_GE(lastRect.y, listRect.y);
  EXPECT_LE(lastRect.y + lastRect.h, listRect.y + listRect.h);
  ASSERT_TRUE(
      tokens.action({UIEventType::Click,
                     componentRef(ComponentType::Button, portraitButtons[4]),
                     app_ui::SelectEntityPortrait}));
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::CancelEntity}));
  EXPECT_EQ(dm.entities().front().portrait, TokenPortraits.size() - 1);
  ASSERT_TRUE(dm.removeToken(dm.entities().front().id));
  tokens.update(0);
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::ToggleTokens}));
  tokens.update(.055f);
  ui.update();
  EXPECT_GT(tokens.progress(), 0);
  EXPECT_LT(tokens.progress(), 1);
  EXPECT_LT(ui.container(tokens.panel())->outer.x, 16);
  tokens.update(.25f);
  ui.update();
  EXPECT_FLOAT_EQ(ui.container(tokens.panel())->outer.x, -12);
  EXPECT_FLOAT_EQ(ui.container(tokens.panel())->outer.y, 54);
  EXPECT_FLOAT_EQ(ui.container(tokens.panel())->outer.y +
                      ui.container(tokens.panel())->outer.h,
                  800 - views.chatHeight - 24);
  EXPECT_EQ(ui.element(ui.button(tokens.toggleButton())->placement)->parent,
            views.commands);
  auto eventAt = [](Uint32 type, Point p) {
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
      event.motion.x = p.x;
      event.motion.y = p.y;
    } else {
      event.button.button = SDL_BUTTON_LEFT;
      event.button.x = p.x;
      event.button.y = p.y;
    }
    return event;
  };
  std::vector<CheckboxId> visibilityCheckboxes;
  const auto *entityPanel = ui.container(tokens.panel());
  for (size_t i = 0; i < entityPanel->outerCount; ++i) {
    const auto ref = ui.element(entityPanel->outerElements[i])->component;
    if (ref.type == ComponentType::Checkbox)
      visibilityCheckboxes.push_back({ref.index, ref.generation});
  }
  ASSERT_EQ(visibilityCheckboxes.size(), 2);
  // Both controls apply immediately, even before any entities are created.
  for (const bool checked : {false, true}) {
    for (const auto checkbox : visibilityCheckboxes) {
      EXPECT_NE(ui.checkbox(checkbox)->checked, checked);
      const auto rect = ui.element(ui.checkbox(checkbox)->placement)->rect;
      const Point point{rect.x + rect.w / 2, rect.y + rect.h / 2};
      ui.processEvent(eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN, point));
      ui.processEvent(eventAt(SDL_EVENT_MOUSE_BUTTON_UP, point));
      for (const auto &event : ui.drainEvents())
        tokens.action(event);
      EXPECT_EQ(ui.checkbox(checkbox)->checked, checked);
    }
    EXPECT_EQ(dm.tokenVisibility(), (TokenVisibility{checked, checked}));
  }
  ASSERT_TRUE(dm.setTokenVisibility({true, false}));
  tokens.update(0);
  EXPECT_TRUE(ui.checkbox(visibilityCheckboxes[0])->checked);
  EXPECT_FALSE(ui.checkbox(visibilityCheckboxes[1])->checked);
  ASSERT_TRUE(dm.setTokenVisibility({true, true}));
  tokens.update(0);
  auto begin = [&] {
    ASSERT_TRUE(dm.createEntity("Human", 0, EntityKind::Npc, 10, 10));
    tokens.update(0);
    ui.update();
    auto parent = ui.element(ui.button(tokens.paletteButtons().back())->placement)->parent;
    while (const auto *container = ui.container(parent)) {
      if (container->scrollable) { ui.setScroll(parent, 0, 100000); ui.update(); break; }
      const auto *placement = ui.element(container->placement);
      if (!placement) break;
      parent = placement->parent;
    }
    const auto rect = ui.element(ui.button(tokens.paletteButtons().back())->placement)->rect;
    EXPECT_TRUE(
        tokens.pointer(eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN,
                               {rect.x + rect.w / 2, rect.y + rect.h / 2})));
    EXPECT_TRUE(tokens.dragging());
  };
  const Point mouse{640, 400};
  const auto snapped = tokenDropPoint(camera.toWorld(mouse), {1774, 887}, 64);
  ASSERT_TRUE(snapped);
  begin();
  ASSERT_TRUE(tokens.pointer(eventAt(SDL_EVENT_MOUSE_MOTION, mouse)));
  EXPECT_FALSE(tokens.previewDistance()); // New placements have no starting tile.
  ASSERT_TRUE(tokens.pointer(eventAt(SDL_EVENT_MOUSE_BUTTON_UP, mouse)));
  ASSERT_EQ(dm.tokens().size(), 1);
  EXPECT_DOUBLE_EQ(dm.tokens().front().x, snapped->x);
  EXPECT_DOUBLE_EQ(dm.tokens().front().y, snapped->y);
  EXPECT_EQ(tokens.dropEffectCount(), 1);
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().front()), 1.25f);
  EXPECT_FLOAT_EQ(tokens.displayedOpacity(dm.tokens().front()), .5f);
  tokens.update(NAN);
  tokens.update(-1);
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().front()), 1.25f);
  EXPECT_FLOAT_EQ(tokens.displayedOpacity(dm.tokens().front()), .5f);
  tokens.update(.09f);
  EXPECT_NEAR(tokens.displayedScale(dm.tokens().front()), 1.03125f, .0001f);
  EXPECT_NEAR(tokens.displayedOpacity(dm.tokens().front()), .9375f, .0001f);
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).x, snapped->x);
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).y, snapped->y);
  tokens.update(.1f);
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().front()), 1);
  EXPECT_FLOAT_EQ(tokens.displayedOpacity(dm.tokens().front()), 1);
  tokens.update(.29f);
  EXPECT_EQ(tokens.dropEffectCount(), 1);
  tokens.update(.5f);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  begin();
  const auto panel = ui.container(tokens.panel())->outer;
  ASSERT_TRUE(tokens.pointer(
      eventAt(SDL_EVENT_MOUSE_MOTION, {panel.x + 10, panel.y + 10})));
  ASSERT_TRUE(tokens.pointer(
      eventAt(SDL_EVENT_MOUSE_BUTTON_UP, {panel.x + 10, panel.y + 10})));
  EXPECT_EQ(dm.tokens().size(), 1);
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Invalid drops do not play dust.
  begin();
  EXPECT_TRUE(tokens.escape());
  EXPECT_FALSE(tokens.dragging());
  EXPECT_TRUE(tokens.open());
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Cancelled drags do not play dust.
  // The entity list is taller than the former palette; close it for map hits.
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::CloseTokens}));
  tokens.update(.25f);
  ui.update();
  const auto originalPosition = tokens.displayedPosition(dm.tokens().front());
  const auto originalScreen = camera.toScreen(originalPosition);
  ASSERT_TRUE(tokens.boardPointer(
      eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN, originalScreen), false));
  const Point sameTile{originalScreen.x + 6, originalScreen.y};
  ASSERT_TRUE(tokens.pointer(eventAt(SDL_EVENT_MOUSE_MOTION, sameTile)));
  const auto emitted = tokens.emissionPosition(dm.tokens().front());
  EXPECT_FLOAT_EQ(emitted.x, originalPosition.x);
  EXPECT_FLOAT_EQ(emitted.y, originalPosition.y);
  ASSERT_TRUE(tokens.pointer(eventAt(SDL_EVENT_MOUSE_BUTTON_UP, sameTile)));
  EXPECT_EQ(tokens.dropEffectCount(),
            0); // Re-dropping in the same tile is a move.
  tokens.update(.5f);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  // State updates also animate drops/moves observed by non-dragging clients.
  const auto first = dm.tokens().front().id;
  const auto from = tokens.displayedPosition(dm.tokens().front());
  ASSERT_TRUE(dm.moveToken(first, {96, 96}));
  tokens.update(0);
  auto shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_FLOAT_EQ(shown.x, from.x);
  EXPECT_FLOAT_EQ(shown.y, from.y);
  EXPECT_FLOAT_EQ(tokens.emissionPosition(dm.tokens().front()).x, from.x);
  EXPECT_FLOAT_EQ(tokens.emissionPosition(dm.tokens().front()).y, from.y);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Movement never plays dust.
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().front()), 1);
  tokens.update(.175f);
  shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_NEAR(shown.x, (from.x + 96) / 2, .001);
  EXPECT_NEAR(shown.y, (from.y + 96) / 2, .001);
  EXPECT_FLOAT_EQ(tokens.emissionPosition(dm.tokens().front()).x, shown.x);
  EXPECT_FLOAT_EQ(tokens.emissionPosition(dm.tokens().front()).y, shown.y);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  const auto halfway = shown;
  camera.pan({25, -10});
  camera.zoomAt(1, {640, 400});
  shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_FLOAT_EQ(shown.x, halfway.x); // Motion stays in scene coordinates.
  EXPECT_FLOAT_EQ(shown.y, halfway.y);
  auto rightClick =
      eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN, camera.toScreen(shown));
  rightClick.button.button = SDL_BUTTON_RIGHT;
  ASSERT_TRUE(tokens.boardPointer(rightClick, false));
  ASSERT_TRUE(ui.contextMenuOpen()); // Hits the animated position.
  ui.closeContextMenu();
  tokens.update(0);
  ASSERT_TRUE(tokens.boardPointer(
      eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN, camera.toScreen(shown)), false));
  EXPECT_TRUE(tokens.dragging());
  tokens.cancelDrag();
  ASSERT_TRUE(dm.moveToken(first, {224, 160}));
  tokens.update(0);
  shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_FLOAT_EQ(shown.x, halfway.x); // Retarget from the current position.
  EXPECT_FLOAT_EQ(shown.y, halfway.y);
  tokens.update(NAN);
  tokens.update(-1);
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).x, halfway.x);
  tokens.update(.175f);
  shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_NEAR(shown.x, (halfway.x + 224) / 2, .001);
  EXPECT_NEAR(shown.y, (halfway.y + 160) / 2, .001);
  tokens.update(.18f);
  shown = tokens.displayedPosition(dm.tokens().front());
  EXPECT_FLOAT_EQ(shown.x, 224);
  EXPECT_FLOAT_EQ(shown.y, 160);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // No dust on arrival either.
  ASSERT_TRUE(dm.placeToken(1, {160, 96}));
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(),
            1); // Only the newly added token plays dust.
  const auto second = dm.tokens().back().id;
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().back()), 1.25f);
  ASSERT_TRUE(dm.moveToken(first, {288, 160}));
  ASSERT_TRUE(dm.moveToken(second, {224, 96}));
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  // Moving cancels the drop scale.
  EXPECT_FLOAT_EQ(tokens.displayedScale(dm.tokens().back()), 1);
  EXPECT_FLOAT_EQ(tokens.displayedOpacity(dm.tokens().back()), 1);
  tokens.update(.175f);
  EXPECT_NEAR(tokens.displayedPosition(dm.tokens().front()).x, 256, .001);
  EXPECT_NEAR(tokens.displayedPosition(dm.tokens().back()).x, 192, .001);
  ASSERT_TRUE(dm.removeToken(first)); // Removal cancels a move mid-flight.
  tokens.update(0);
  tokens.update(.18f);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Neither move plays arrival dust.
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).x, 224);
  tokens.update(1);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  ASSERT_TRUE(dm.moveToken(second, {288, 96}));
  tokens.update(0);
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).x, 224);
  ASSERT_TRUE(dm.setSceneGridless(dm.activeSceneId(), true));
  tokens.update(0);
  ASSERT_TRUE(dm.setSceneGridless(dm.activeSceneId(), false));
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Saved tokens are a fresh baseline.
  tokens.update(.5f);
  EXPECT_FLOAT_EQ(tokens.displayedPosition(dm.tokens().front()).x, 288);
  EXPECT_EQ(tokens.dropEffectCount(), 0); // Old movement was discarded.
  {
    ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::CloseTokens}));
    tokens.update(.25f);
    ASSERT_TRUE(dm.startServer());
    Session alice;
    ASSERT_TRUE(alice.join("Alice", "127.0.0.1:" + std::to_string(dm.port()), root));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.inCampaign(); }));
    ASSERT_TRUE(dm.assignToken(second, alice.playerId()));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
    app_ui::TokenTabletop playerTokens(alice, ui, views, camera, gpu);
    ASSERT_TRUE(playerTokens.build(theme, sprites, dust));
    playerTokens.setBoardSize({1774, 887});
    playerTokens.update(0);
    // Joining establishes a saved baseline without a drop animation.
    EXPECT_FLOAT_EQ(playerTokens.displayedScale(alice.tokens().front()), 1);
    EXPECT_FLOAT_EQ(playerTokens.displayedOpacity(alice.tokens().front()), 1);
    ASSERT_TRUE(dm.placeToken(2, {352, 96}));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
    playerTokens.update(0);
    EXPECT_FLOAT_EQ(playerTokens.displayedScale(alice.tokens().back()), 1.25f);
    EXPECT_FLOAT_EQ(playerTokens.displayedOpacity(alice.tokens().back()), .5f);
    playerTokens.update(.2f);
    EXPECT_FLOAT_EQ(playerTokens.displayedScale(alice.tokens().back()), 1);
    EXPECT_FLOAT_EQ(playerTokens.displayedOpacity(alice.tokens().back()), 1);
    ASSERT_TRUE(dm.removeToken(dm.tokens().back().id));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
    playerTokens.update(0);
    ui.update();
    EXPECT_FALSE(ui.element(ui.button(playerTokens.toggleButton())->placement)
                     ->placement.visible);
    EXPECT_FALSE(playerTokens.action({UIEventType::Click, {}, app_ui::ToggleTokens}));
    const auto creature = dm.tokens().front();
    ASSERT_TRUE(dm.editEntity(creature.id, "Moving monster", creature.portrait,
                              EntityKind::Monster, 10, 8));
    const SceneLighting illumination{
        true, {}, {{1, "Destination light", 992, 416, 1.5}}};
    ASSERT_TRUE(dm.setSceneLighting(dm.activeSceneId(), illumination));
    ASSERT_TRUE(until({&dm, &alice}, [&] {
      return alice.tokens() == dm.tokens() &&
             alice.activeScene()->lighting == illumination;
    }));
    playerTokens.update(0);
    auto playerLabels = [&] {
      return playerTokens.labelVisibility(alice.tokens().front(), playerTokens.lightSources());
    };
    EXPECT_EQ(playerLabels(), (TokenVisibility{false, false}));
    const auto start = playerTokens.displayedPosition(alice.tokens().front());
    const Point destination{980, 420};
    auto down = eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN, camera.toScreen(start));
    EXPECT_FALSE(playerTokens.boardPointer(down, true)); // UI consumes clicks first.
    auto right = down;
    right.button.button = SDL_BUTTON_RIGHT;
    EXPECT_FALSE(playerTokens.boardPointer(right, false));
    EXPECT_FALSE(ui.contextMenuOpen()); // Assignment/removal remains GM-only.
    ASSERT_TRUE(playerTokens.boardPointer(down, false));
    EXPECT_TRUE(playerTokens.dragging());
    ASSERT_TRUE(playerTokens.pointer(eventAt(SDL_EVENT_MOUSE_MOTION,
                                               camera.toScreen(destination))));
    ASSERT_TRUE(playerTokens.previewDistance());
    EXPECT_DOUBLE_EQ(*playerTokens.previewDistance(), 27.5);
    playerTokens.update(.1f);
    EXPECT_TRUE(playerTokens.dragging()); // Player drags survive animation updates.
    ASSERT_TRUE(playerTokens.pointer(eventAt(SDL_EVENT_MOUSE_BUTTON_UP,
                                               camera.toScreen(destination))));
    EXPECT_FALSE(playerTokens.dragging());
    EXPECT_FALSE(playerTokens.previewDistance());
    ASSERT_TRUE(until({&dm, &alice}, [&] {
      return dm.tokens().front().x == 992 && alice.tokens() == dm.tokens();
    }));
    playerTokens.update(0);
    EXPECT_FLOAT_EQ(playerTokens.displayedPosition(alice.tokens().front()).x, start.x);
    // The new model position is lit, but labels follow the current animation.
    EXPECT_EQ(playerLabels(), (TokenVisibility{false, false}));
    EXPECT_EQ(playerTokens.dropEffectCount(), 0);
    playerTokens.update(.175f);
    EXPECT_NEAR(playerTokens.displayedPosition(alice.tokens().front()).x,
                (start.x + 992) / 2, .001);
    EXPECT_EQ(playerLabels(), (TokenVisibility{false, false}));
    playerTokens.update(.2f);
    EXPECT_FLOAT_EQ(playerTokens.displayedPosition(alice.tokens().front()).x, 992);
    EXPECT_EQ(playerLabels(), (TokenVisibility{true, true}));
    down = eventAt(SDL_EVENT_MOUSE_BUTTON_DOWN,
                   camera.toScreen(playerTokens.displayedPosition(alice.tokens().front())));
    ASSERT_TRUE(playerTokens.boardPointer(down, false));
    ASSERT_TRUE(dm.unassignToken(second));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
    playerTokens.update(0);
    EXPECT_FALSE(playerTokens.dragging()); // Ownership loss cancels the drag.
    EXPECT_FALSE(playerTokens.boardPointer(down, false));
    ASSERT_TRUE(dm.assignToken(second, alice.playerId()));
    ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
    ASSERT_TRUE(playerTokens.boardPointer(down, false));
    EXPECT_TRUE(playerTokens.escape());
    EXPECT_FALSE(playerTokens.dragging());
    EXPECT_EQ(playerTokens.dropEffectCount(), 0);
  }
  fs::remove(dm.campaign()->directory / "tokens.json");
  ASSERT_TRUE(fs::create_directory(dm.campaign()->directory / "tokens.json"));
  EXPECT_FALSE(dm.placeToken(2, {224, 96}));
  tokens.update(0);
  EXPECT_EQ(tokens.dropEffectCount(), 0);
  ASSERT_TRUE(tokens.action({UIEventType::Click, {}, app_ui::CloseTokens}));
  tokens.update(.25f);
  ui.update();
  EXPECT_FALSE(
      ui.element(ui.container(tokens.panel())->placement)->placement.visible);
  ASSERT_TRUE(dm.join("Alice", "127.0.0.1:9", root));
  tokens.update(0);
  EXPECT_FALSE(ui.element(ui.button(tokens.toggleButton())->placement)
                   ->placement.visible);
  EXPECT_FALSE(tokens.action({UIEventType::Click, {}, app_ui::ToggleTokens}));
}

TEST_F(TokenFiles, InvalidMetadataAndSymlinksCannotReplaceAnOpenLibrary) {
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add(1, 0, {32, 32}, error));
  const auto saved = library.tokens();
  for (
      const auto invalid :
      {R"({"version":1,"tokens":[{"id":1,"scene":1,"portrait":0,"x":-1,"y":1}]})",
       R"({"version":1,"tokens":[{"id":1,"scene":1,"portrait":255,"x":1,"y":1}]})",
       R"({"version":1,"tokens":[{"id":1,"scene":1,"portrait":0,"x":1}]})",
       R"({"version":1,"tokens":[],"tokens":[]})",
       R"({"version":2,"tokens":[]})"}) {
    write(campaign.directory / "tokens.json", invalid);
    EXPECT_FALSE(library.open(campaign, error));
    EXPECT_EQ(library.tokens(), saved);
  }
  fs::remove(campaign.directory / "tokens.json");
  write(root / "other.json", R"({"version":1,"tokens":[]})");
  fs::create_symlink(root / "other.json", campaign.directory / "tokens.json");
  EXPECT_FALSE(library.open(campaign, error));
  EXPECT_FALSE(library.move(1, {96, 96}, error));
  EXPECT_EQ(library.tokens(), saved);
}
TEST_F(TokenFiles,
       GmPlacementsSyncToPlayersAndLateJoinersAndSurviveCampaignReload) {
  fs::remove_all(campaign.directory);
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Tokens", 0, root));
  write(root / "map.png", "image bytes for synchronization");
  ASSERT_TRUE(dm.createScene("Dungeon", root / "map.png"));
  const auto scene = dm.scenes().front().id;
  EXPECT_FALSE(dm.placeToken(0, {32, 32}));
  ASSERT_TRUE(dm.setSceneTileSize(scene, 64));
  ASSERT_TRUE(dm.placeToken(0, {60, 100}));
  EXPECT_DOUBLE_EQ(dm.tokens().front().x, 32);
  EXPECT_DOUBLE_EQ(dm.tokens().front().y, 96);
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.tokens() == dm.tokens();
  }));
  EXPECT_FALSE(alice.placeToken(1, {32, 32}));
  EXPECT_FALSE(alice.moveToken(1, {96, 96}));
  EXPECT_FALSE(alice.removeToken(1));
  ASSERT_TRUE(dm.moveToken(1, {160, 160}));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return alice.tokens() == dm.tokens(); }));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && bob.tokens() == dm.tokens();
  }));
  ASSERT_TRUE(dm.createScene("Town", root / "map.png", {.gridless = true}));
  const auto town = dm.scenes().back().id;
  ASSERT_TRUE(dm.selectScene(town));
  EXPECT_FALSE(dm.placeToken(1, {32, 32}));
  ASSERT_TRUE(dm.setSceneGridless(town, false));
  ASSERT_TRUE(dm.setSceneTileSize(town, 32));
  ASSERT_TRUE(dm.placeToken(3, {32, 32}));
  EXPECT_EQ(dm.tokens().back().scene, town);
  EXPECT_FALSE(dm.moveToken(1, {32, 32}));
  ASSERT_TRUE(dm.removeToken(1));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.tokens() == dm.tokens() && bob.tokens() == dm.tokens();
  }));
  Session restored;
  write(dm.campaign()->directory / "campaign.json",
        "{\"version\":1,\"name\":\"Tokens\",\"serverPort\":" +
            std::to_string(dm.port()) + "}");
  ASSERT_TRUE(
      restored.continueCampaign(dm.campaign()->directory / "campaign.json"))
      << restored.error();
  EXPECT_EQ(restored.tokens(), dm.tokens());
  alice.cancelJoin();
  EXPECT_TRUE(alice.tokens().empty());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && alice.tokens() == dm.tokens();
  }));
}

TEST_F(TokenFiles, PlayersMoveAssignedTokensWithHostOwnershipAndSceneValidation) {
  fs::remove_all(campaign.directory);
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Tokens", 0, root));
  write(root / "map.png", "fixture");
  ASSERT_TRUE(dm.createScene("Map", root / "map.png"));
  const auto scene = dm.activeSceneId();
  ASSERT_TRUE(dm.setSceneTileSize(scene, 64));
  ASSERT_TRUE(dm.placeToken(0, {32, 32}));
  ASSERT_TRUE(dm.placeToken(1, {96, 32}));
  ASSERT_TRUE(dm.placeToken(2, {160, 32}));
  ASSERT_TRUE(dm.placeToken(3, {224, 32}));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && bob.inCampaign();
  }));
  ASSERT_TRUE(dm.assignToken(1, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(2, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(3, bob.playerId()));
  const auto synced = [&] {
    return alice.tokens() == dm.tokens() && bob.tokens() == dm.tokens();
  };
  const auto processed = [&](std::string_view marker) {
    return std::any_of(dm.chat().begin(), dm.chat().end(),
                       [&](const auto &entry) { return entry.text == marker; });
  };
  ASSERT_TRUE(until({&dm, &alice, &bob}, synced));
  EXPECT_TRUE(alice.canMoveToken(1));
  EXPECT_TRUE(alice.canMoveToken(2)); // The non-roster token is controllable too.
  EXPECT_FALSE(alice.canMoveToken(3));
  EXPECT_FALSE(alice.canMoveToken(4));
  EXPECT_FALSE(alice.moveToken(3, {96, 96}));
  EXPECT_FALSE(alice.moveToken(4, {96, 96}));
  EXPECT_FALSE(alice.moveToken(999, {96, 96}));
  EXPECT_FALSE(alice.moveToken(1, {NAN, 96}));
  EXPECT_FALSE(alice.moveToken(1, {-1, 96}));
  EXPECT_FALSE(alice.placeToken(0, {96, 96}));
  EXPECT_FALSE(alice.removeToken(1));
  EXPECT_FALSE(alice.assignToken(1, bob.playerId()));
  ASSERT_TRUE(alice.moveToken(2, {130, 70}));
  EXPECT_DOUBLE_EQ(alice.tokens()[1].x, 96); // Wait for host acceptance.
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.tokens()[1].x == 160 && dm.tokens()[1].y == 96 && synced();
  }));
  TokenLibrary saved;
  std::string error;
  ASSERT_TRUE(saved.open(*dm.campaign(), error));
  EXPECT_EQ(saved.tokens(), dm.entities());
  // The client still sees ownership, but the host reassigns before processing
  // the queued request. The previous owner must not move the token.
  ASSERT_TRUE(alice.moveToken(1, {288, 96}));
  ASSERT_TRUE(alice.sendChat("reassigned move"));
  ASSERT_TRUE(dm.assignToken(1, bob.playerId()));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return processed("reassigned move") && synced();
  }));
  EXPECT_DOUBLE_EQ(dm.tokens()[0].x, 32);
  EXPECT_FALSE(alice.canMoveToken(1));
  ASSERT_TRUE(bob.moveToken(1, {224, 96}));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.tokens()[0].x == 224 && synced();
  }));
  // A request queued before switching scenes cannot move an old-scene token.
  ASSERT_TRUE(alice.moveToken(2, {288, 160}));
  ASSERT_TRUE(alice.sendChat("old scene move"));
  ASSERT_TRUE(dm.createScene("Other", root / "map.png"));
  const auto other = dm.scenes().back().id;
  ASSERT_TRUE(dm.setSceneTileSize(other, 64));
  ASSERT_TRUE(dm.selectScene(other));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.activeSceneId() == other && processed("old scene move") && synced();
  }));
  EXPECT_DOUBLE_EQ(dm.tokens()[1].x, 160);
  EXPECT_FALSE(alice.canMoveToken(2));
  ASSERT_TRUE(dm.selectScene(scene));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.activeSceneId() == scene && alice.canMoveToken(2);
  }));
  ASSERT_TRUE(alice.moveToken(2, {288, 160}));
  ASSERT_TRUE(alice.sendChat("gridless move"));
  ASSERT_TRUE(dm.setSceneGridless(scene, true));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.activeScene()->gridless && processed("gridless move") && synced();
  }));
  EXPECT_DOUBLE_EQ(dm.tokens()[1].x, 160);
  EXPECT_FALSE(alice.canMoveToken(2));
  ASSERT_TRUE(dm.setSceneGridless(scene, false));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] { return alice.canMoveToken(2); }));
  ASSERT_TRUE(alice.moveToken(2, {288, 160}));
  ASSERT_TRUE(alice.sendChat("unassigned move"));
  ASSERT_TRUE(dm.unassignToken(2));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return processed("unassigned move") && synced();
  }));
  EXPECT_DOUBLE_EQ(dm.tokens()[1].x, 160);
  EXPECT_FALSE(alice.canMoveToken(2));
  ASSERT_TRUE(dm.moveToken(4, {288, 160})); // The GM still controls all tokens.
  ASSERT_TRUE(until({&dm, &alice, &bob}, synced));
}

TEST_F(TokenFiles,
       AssignmentsAndRosterChoicePersistAndRecoverAfterTransferOrRemoval) {
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_TRUE(library.add(1, 0, {32, 32}, error));
  ASSERT_TRUE(library.add(1, 1, {96, 32}, error));
  ASSERT_TRUE(library.add(2, 2, {32, 32}, error));
  ASSERT_TRUE(library.assign(1, "Alice", error));
  ASSERT_TRUE(library.assign(2, "Alice", error));
  ASSERT_TRUE(library.assign(3, "Bob", error));
  ASSERT_NE(rosterToken(library.tokens(), "alice"), nullptr);
  EXPECT_EQ(rosterToken(library.tokens(), "ALICE")->id, 1);
  ASSERT_TRUE(library.select(2, "Alice", error));
  EXPECT_EQ(rosterToken(library.tokens(), "Alice")->id, 2);
  EXPECT_FALSE(library.select(3, "Alice", error));
  EXPECT_FALSE(library.assign(1, " Alice", error));
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(campaign, error));
  EXPECT_EQ(restored.tokens(), library.tokens());
  ASSERT_TRUE(library.assign(2, "Bob", error));
  EXPECT_EQ(rosterToken(library.tokens(), "Alice")->id, 1);
  EXPECT_EQ(rosterToken(library.tokens(), "Bob")->id, 3);
  ASSERT_TRUE(library.remove(3, error));
  EXPECT_EQ(rosterToken(library.tokens(), "Bob")->id, 2);
  ASSERT_TRUE(library.assign(1, "", error));
  EXPECT_EQ(rosterToken(library.tokens(), "Alice"), nullptr);
  const auto saved = library.tokens();
  fs::remove(campaign.directory / "tokens.json");
  ASSERT_TRUE(fs::create_directory(campaign.directory / "tokens.json"));
  EXPECT_FALSE(library.assign(1, "Alice", error));
  EXPECT_FALSE(library.select(2, "Bob", error));
  EXPECT_EQ(library.tokens(), saved);
}
TEST(TokenProtocol,
     OwnershipRoundTripsAndRejectsInvalidPreferencesAndSelections) {
  net::EventParser parser;
  TokensSync owned{
      4, {{1, 1, 0, 32, 32, "Alice", true}, {2, 1, 1, 96, 32, "Alice", false}}};
  auto packet = parser.serialize(owned);
  ASSERT_TRUE(packet);
  const auto decoded = parser.parse<TokensSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->tokens, owned.tokens);
  owned.tokens.back().owner = "ALICE";
  owned.tokens.back().selected = true;
  EXPECT_FALSE(parser.serialize(owned));
  owned.tokens.back().selected = false;
  owned.tokens.front().owner.clear();
  EXPECT_FALSE(parser.serialize(owned));
  EXPECT_FALSE(parser.serialize(TokenSelect{}));
  auto choice = parser.serialize(TokenSelect{17});
  ASSERT_TRUE(choice);
  EXPECT_EQ(parser.parse<TokenSelect>(*choice)->token, 17);
  ASSERT_TRUE(choice->writeU8(0));
  EXPECT_FALSE(parser.parse<TokenSelect>(*choice));
  std::vector<Token> many;
  for (uint32_t i = 1; i <= MaxTokens; ++i)
    many.push_back({i, 1, 0, 32, 32, std::string(32, 'A'), i == 1});
  auto maximum = parser.serialize(TokensSync{1, many});
  ASSERT_TRUE(maximum);
  // Formats 4/5 add 11 bytes per entity, format 6 adds global visibility,
  // and format 7 adds eight bytes of light radius per entity.
  EXPECT_EQ(maximum->size(), net::Packet::headerSize + 30221 + MaxTokens * 19);
  ASSERT_TRUE(parser.parse<TokensSync>(*maximum));
}
TEST_F(TokenFiles,
       PlayerCanSelectOnlyOwnedTokensAndChoicesSyncAcrossReconnects) {
  fs::remove_all(campaign.directory);
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Tokens", 0, root));
  write(root / "map.png", "fixture");
  ASSERT_TRUE(dm.createScene("Map", root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  ASSERT_TRUE(dm.placeToken(0, {32, 32}));
  ASSERT_TRUE(dm.placeToken(1, {96, 32}));
  ASSERT_TRUE(dm.placeToken(2, {160, 32}));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob},
                    [&] { return alice.inCampaign() && bob.inCampaign(); }));
  ASSERT_TRUE(dm.assignToken(1, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(2, alice.playerId()));
  ASSERT_TRUE(dm.assignToken(3, bob.playerId()));
  EXPECT_FALSE(dm.assignToken(1, UINT64_MAX));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.tokens() == dm.tokens() && bob.tokens() == dm.tokens();
  }));
  EXPECT_FALSE(alice.assignToken(3, alice.playerId()));
  EXPECT_FALSE(alice.unassignToken(3));
  EXPECT_FALSE(alice.selectRosterToken(3));
  EXPECT_FALSE(bob.selectRosterToken(1));
  // A modified client can bypass its local API; the host still derives the
  // chooser identity from the authenticated peer instead of the requested
  // token.
  struct RawClient {
    ENetHost *host = enet_host_create(nullptr, 1, 2, 0, 0);
    ~RawClient() {
      if (host)
        enet_host_destroy(host);
    }
  } raw;
  ASSERT_NE(raw.host, nullptr);
  ENetAddress endpoint{};
  endpoint.port = dm.port();
  ASSERT_EQ(enet_address_set_host_ip(&endpoint, "127.0.0.1"), 0);
  auto *peer = enet_host_connect(raw.host, &endpoint, 2, 0);
  ASSERT_NE(peer, nullptr);
  net::EventParser parser;
  size_t replies = 0;
  const auto pumpRaw = [&] {
    ENetEvent event;
    while (enet_host_service(raw.host, &event, 0) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT) {
        const auto join = parser.serialize(Join{"Mallory"});
        if (join)
          net::sendPacket(peer, *join);
        enet_host_flush(raw.host);
      } else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        const auto packet =
            net::Packet::view({event.packet->data, event.packet->dataLength});
        if (packet && packet->type() == net::EventType::VTT_TOKENS)
          ++replies;
        enet_packet_destroy(event.packet);
      }
    }
  };
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    pumpRaw();
    return dm.players().size() == 4 && replies > 0;
  }));
  const auto before = replies;
  const auto forged = parser.serialize(TokenSelect{2});
  ASSERT_TRUE(forged);
  ASSERT_TRUE(net::sendPacket(peer, *forged));
  enet_host_flush(raw.host);
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    pumpRaw();
    return replies > before;
  }));
  EXPECT_EQ(rosterToken(dm.tokens(), "Alice")->id, 1);
  const auto beforeMove = replies;
  const auto positions = dm.tokens();
  const auto forgedMove = parser.serialize(TokenMove{2, dm.activeSceneId(), 288, 160});
  ASSERT_TRUE(forgedMove);
  ASSERT_TRUE(net::sendPacket(peer, *forgedMove));
  enet_host_flush(raw.host);
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    pumpRaw();
    return replies > beforeMove;
  }));
  EXPECT_EQ(dm.tokens(), positions); // Bypassing the player API cannot bypass ownership.
  enet_peer_disconnect(peer, 0);
  enet_host_flush(raw.host);
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    pumpRaw();
    return dm.players().size() == 3;
  }));
  ASSERT_TRUE(alice.selectRosterToken(2));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return rosterToken(dm.tokens(), "Alice")->id == 2 &&
           alice.tokens() == dm.tokens() && bob.tokens() == dm.tokens();
  }));
  alice.cancelJoin();
  ASSERT_TRUE(until({&dm, &bob}, [&] { return dm.players().size() == 2; }));
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && alice.tokens() == dm.tokens();
  }));
  EXPECT_EQ(rosterToken(alice.tokens(), "Alice")->id, 2);
  ASSERT_TRUE(dm.unassignToken(2));
  ASSERT_TRUE(until({&dm, &alice, &bob},
                    [&] { return alice.tokens() == dm.tokens(); }));
  EXPECT_EQ(rosterToken(alice.tokens(), "Alice")->id, 1);
}

TEST_F(TokenFiles, LegacyTokensWithoutOwnershipStillLoad) {
  write(
      campaign.directory / "tokens.json",
      R"({"version":1,"tokens":[{"id":1,"scene":1,"portrait":0,"x":32,"y":32}]})");
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(campaign, error));
  ASSERT_EQ(library.tokens().size(), 1);
  EXPECT_EQ(library.dmIcon(), 0);
  EXPECT_TRUE(library.tokens().front().owner.empty());
  EXPECT_FALSE(library.tokens().front().selected);
  ASSERT_TRUE(library.assign(1, "Alice", error));
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(campaign, error));
  EXPECT_EQ(restored.tokens(), library.tokens());
}
