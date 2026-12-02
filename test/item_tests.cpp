#include "item_tabletop.hpp"
#include "token_tabletop.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>
using namespace vtt;
namespace fs = std::filesystem;
TEST(ItemProtocol, BoundedSnapshotsRoundTripAndRejectCorruption) {
  net::EventParser parser;
  Item i;
  i.id = 1;
  i.name = "Lantern \"bright\"";
  i.sprite = 62;
  i.lightRange = 3;
  i.pickable = false;
  auto packet = parser.serialize(ItemsSync{9, {i}});
  ASSERT_TRUE(packet);
  EXPECT_EQ(parser.parse<ItemsSync>(*packet)->items, (std::vector<Item>{i}));
  for (size_t n = 0; n < packet->size() - net::Packet::headerSize; ++n) {
    net::Packet cut(net::EventType::VTT_ITEMS);
    cut.writeBytes(packet->bytes().subspan(net::Packet::headerSize, n));
    EXPECT_FALSE(parser.parse<ItemsSync>(cut));
  }
  EXPECT_FALSE(parser.serialize(ItemsSync{1, {i, i}}));
  for (double value : {-1., double(INFINITY), double(NAN)}) {
    auto bad = i;
    bad.lightRange = value;
    EXPECT_FALSE(parser.serialize(ItemsSync{1, {bad}}));
  }
  auto bad = i;
  bad.scene = 1;
  bad.owner = "Alice";
  EXPECT_FALSE(parser.serialize(ItemsSync{1, {bad}}));
  bad = i;
  bad.sprite = 255;
  EXPECT_FALSE(parser.serialize(ItemsSync{1, {bad}}));
  bad = i;
  bad.name = "bad\nname";
  EXPECT_FALSE(parser.serialize(ItemsSync{1, {bad}}));
  std::vector<Item> full;
  for (uint32_t id = 1; id <= MaxItems; ++id) {
    auto item = i;
    item.id = id;
    item.name = std::string(48, 'n');
    item.owner = std::string(32, 'o');
    full.push_back(item);
  }
  packet = parser.serialize(ItemsSync{1, full});
  ASSERT_TRUE(packet);
  EXPECT_LE(packet->size(),
            net::Packet::maxPayloadSize + net::Packet::headerSize);
  EXPECT_EQ(parser.parse<ItemsSync>(*packet)->items, full);
  full.push_back(i);
  EXPECT_FALSE(parser.serialize(ItemsSync{1, full}));
  for (auto op :
       {ItemOperation::Move, ItemOperation::Pickup, ItemOperation::Drop}) {
    ItemRequest r{17, 3, op, 64.5, 96.25};
    auto request = parser.serialize(r);
    ASSERT_TRUE(request);
    auto restored = parser.parse<ItemRequest>(*request);
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->operation, op);
    EXPECT_DOUBLE_EQ(restored->x, r.x);
  }
  EXPECT_FALSE(parser.serialize(ItemRequest{1, 1, ItemOperation(3)}));
  EXPECT_FALSE(parser.serialize(ItemRequest{1, 0}));
}
class ItemFiles : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-items-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    std::ofstream(root / "map.png") << "image bytes";
  }
  void TearDown() override {
    fs::remove_all(root);
    enet_deinitialize();
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
      for (auto *s : sessions)
        s->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
  void scene(Session &s) {
    ASSERT_TRUE(s.newCampaign("Items", 0, root));
    ASSERT_TRUE(s.createScene("Arena", root / "map.png"));
    ASSERT_TRUE(s.setSceneTileSize(s.activeSceneId(), 64));
  }
};
TEST_F(ItemFiles, PersistenceAndFailedWritesPreserveInventory) {
  auto campaign = createCampaignFiles("Saved", 0, root);
  ASSERT_TRUE(campaign);
  ItemLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(*campaign.campaign, error));
  Item i;
  i.id = 1;
  i.name = "Lantern \"bright\"";
  i.owner = "Alice";
  i.lightRange = 3.5;
  i.draggable = false;
  ASSERT_TRUE(library.replace({i}, error));
  ItemLibrary restored;
  ASSERT_TRUE(restored.open(*campaign.campaign, error));
  EXPECT_EQ(restored.items(), library.items());
  EXPECT_TRUE(itemOwnedBy(i, "alice"));
  fs::remove(campaign.campaign->directory / "items.json");
  fs::create_directory(campaign.campaign->directory / "items.json");
  EXPECT_FALSE(library.replace({}, error));
  EXPECT_EQ(library.items(), (std::vector<Item>{i}));
  EXPECT_FALSE(restored.open(*campaign.campaign, error));
  EXPECT_EQ(restored.items(), library.items());
}
TEST_F(
    ItemFiles,
    PlayersPickupDropAndMoveOnlyPermittedItemsAndOwnershipSurvivesReconnect) {
  Session dm, alice, bob;
  scene(dm);
  Item i;
  i.name = "Lantern";
  i.lightRange = 3;
  i.pickable = false;
  i.draggable = false;
  ASSERT_TRUE(dm.saveItem(i));
  auto id = dm.items().back().id;
  ASSERT_TRUE(dm.dropItem(id, {70, 70}));
  ASSERT_TRUE(dm.startServer());
  auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && bob.inCampaign() &&
           alice.items() == dm.items() && bob.items() == dm.items();
  }));
  EXPECT_FALSE(alice.canDragItem(id));
  EXPECT_FALSE(alice.moveItem(id, {200, 200}));
  EXPECT_FALSE(alice.pickupItem(id));
  EXPECT_FALSE(alice.removeItem(id));
  EXPECT_FALSE(alice.giveItem(id, "Bob"));
  EXPECT_FALSE(alice.saveItem(i));
  // The DM bypasses both player permissions.
  ASSERT_TRUE(dm.moveItem(id, {130, 130}));
  EXPECT_EQ(dm.items().front().x, 160);
  i = dm.items().front();
  i.pickable = true;
  i.draggable = true;
  ASSERT_TRUE(dm.saveItem(i));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.items() == dm.items() && bob.items() == dm.items();
  }));
  ASSERT_TRUE(alice.pickupItem(id));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.items().front().owner == "Alice" && alice.items() == dm.items() &&
           bob.items() == dm.items();
  }));
  EXPECT_FALSE(bob.canDragItem(id));
  EXPECT_FALSE(bob.dropItem(id, {250, 250}));
  EXPECT_FALSE(bob.pickupItem(id));
  EXPECT_FALSE(alice.moveItem(id, {250, 250}));
  ASSERT_TRUE(alice.dropItem(id, {200, 200}));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.items().front().scene == dm.activeSceneId() &&
           alice.items() == dm.items() && bob.items() == dm.items();
  }));
  EXPECT_EQ(dm.items().front().x, 224);
  ASSERT_TRUE(bob.moveItem(id, {300, 300}));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.items().front().x == 288 && alice.items() == dm.items();
  }));
  ASSERT_TRUE(dm.giveItem(id, "Alice"));
  ASSERT_TRUE(
      until({&dm, &alice, &bob}, [&] { return alice.items() == dm.items(); }));
  alice.cancelJoin();
  ASSERT_TRUE(until({&dm, &bob}, [&] { return dm.players().size() == 2; }));
  ASSERT_TRUE(alice.join("alice", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && alice.items() == dm.items();
  }));
  EXPECT_TRUE(alice.canDragItem(id));
  std::ofstream(dm.campaign()->directory / "campaign.json")
      << "{\"version\":1,\"name\":\"Items\",\"serverPort\":" << dm.port()
      << "}";
  Session restored;
  ASSERT_TRUE(
      restored.continueCampaign(dm.campaign()->directory / "campaign.json"))
      << restored.error();
  EXPECT_EQ(restored.items(), dm.items());
  ASSERT_TRUE(dm.removeItem(id));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.items().empty() && bob.items().empty();
  }));
}
TEST_F(ItemFiles, BoardItemsIlluminateMonstersButInventoryItemsDoNot) {
  Session dm;
  scene(dm);
  ASSERT_TRUE(
      dm.setSceneTileDistance(dm.activeSceneId(), 1.5, DistanceUnit::Mt));
  Item i;
  i.name = "Torch";
  i.lightRange = 3;
  ASSERT_TRUE(dm.saveItem(i));
  ASSERT_TRUE(dm.dropItem(dm.items().front().id, {64, 64}));
  dusk::ui::UIContext ui;
  app_ui::Views views;
  BoardCamera camera;
  dusk::GraphicsContext gpu;
  app_ui::TokenTabletop tokens(dm, ui, views, camera, gpu);
  auto lights = tokens.lightSources();
  ASSERT_EQ(lights.size(), 1);
  EXPECT_EQ(lights.front().center.x, 96);
  EXPECT_DOUBLE_EQ(lights.front().radius, 128);
  ASSERT_TRUE(dm.unplaceItem(dm.items().front().id));
  EXPECT_TRUE(tokens.lightSources().empty());
  ASSERT_TRUE(dm.dropItem(dm.items().front().id, {32, 32}));
  ASSERT_TRUE(dm.setSceneGridless(dm.activeSceneId(), true));
  EXPECT_TRUE(tokens.lightSources().empty());
}

TEST_F(ItemFiles, ServerRejectsForgedPickupMoveAndInventoryTheft) {
  Session dm;
  scene(dm);
  Item i;
  i.name = "Chest";
  i.draggable = false;
  i.pickable = false;
  ASSERT_TRUE(dm.saveItem(i));
  auto id = dm.items().front().id;
  ASSERT_TRUE(dm.dropItem(id, {32, 32}));
  ASSERT_TRUE(dm.startServer());
  struct Raw {
    ENetHost *host = enet_host_create(nullptr, 1, 1, 0, 0);
    ~Raw() {
      if (host)
        enet_host_destroy(host);
    }
  } raw;
  ASSERT_NE(raw.host, nullptr);
  ENetAddress address{};
  address.port = dm.port();
  ASSERT_EQ(enet_address_set_host_ip(&address, "127.0.0.1"), 0);
  auto *peer = enet_host_connect(raw.host, &address, 1, 0);
  ASSERT_NE(peer, nullptr);
  net::EventParser parser;
  size_t replies = 0;
  auto pump = [&] {
    ENetEvent e;
    while (enet_host_service(raw.host, &e, 0) > 0) {
      if (e.type == ENET_EVENT_TYPE_CONNECT) {
        auto p = parser.serialize(Join{"Mallory"});
        if (p)
          net::sendPacket(peer, *p);
        enet_host_flush(raw.host);
      } else if (e.type == ENET_EVENT_TYPE_RECEIVE) {
        auto p = net::Packet::view({e.packet->data, e.packet->dataLength});
        if (p && p->type() == net::EventType::VTT_ITEMS)
          ++replies;
        enet_packet_destroy(e.packet);
      }
    }
  };
  ASSERT_TRUE(until({&dm}, [&] {
    pump();
    return replies && dm.players().size() == 2;
  }));
  auto reject = [&](ItemRequest r) {
    auto before = dm.items();
    auto count = replies;
    auto p = parser.serialize(r);
    ASSERT_TRUE(p);
    ASSERT_TRUE(net::sendPacket(peer, *p));
    enet_host_flush(raw.host);
    ASSERT_TRUE(until({&dm}, [&] {
      pump();
      return replies > count;
    }));
    EXPECT_EQ(dm.items(), before);
  };
  reject({id, dm.activeSceneId(), ItemOperation::Pickup});
  reject({id, dm.activeSceneId(), ItemOperation::Move, 160, 160});
  reject({id, dm.activeSceneId(), ItemOperation::Drop, 160, 160});
  i = dm.items().front();
  i.draggable = true;
  i.pickable = true;
  ASSERT_TRUE(dm.saveItem(i));
  // Even a draggable item cannot be dropped out of someone else's inventory.
  i.id = 0;
  i.scene = 0;
  i.owner = "Alice";
  ASSERT_TRUE(dm.saveItem(i));
  auto owned = dm.items().back().id;
  reject({owned, dm.activeSceneId(), ItemOperation::Drop, 160, 160});
  reject({owned, dm.activeSceneId(), ItemOperation::Move, 160, 160});
  reject({id, dm.activeSceneId() + 1, ItemOperation::Pickup});
}
TEST_F(ItemFiles, SpritePickerInventoryGridAndBoardDragWorkTogether) {
  using namespace dusk;
  using namespace dusk::ui;
  GraphicsContext gpu;
  const auto source = fs::path(PDF_TEST_SOURCE_DIR);
  if (!gpu.init(64, 64, source / "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << "SDL GPU unavailable";
  auto &r = gpu.renderer();
  r.textures().load("duskvtt-items", (source / "assets/items.png").string());
  auto sheet = r.sprites().load(
      "items", (source / "assets/sprites/items.json").string(), r.textures());
  ASSERT_NE(sheet, INVALID_SPRITE_ID);
  for (auto name : ItemSprites) {
    auto a = r.sprites().access(sheet).animation(std::string(name) + "-idle");
    ASSERT_NE(a, nullptr) << name;
    ASSERT_EQ(a->frames.size(), 1);
    auto f = r.sprites().access(sheet).frame(a->frames.front());
    ASSERT_NE(f, nullptr);
    EXPECT_GE(f->source.x, 0);
    EXPECT_GE(f->source.y, 0);
    EXPECT_LE(f->source.x + f->source.w, 1536);
    EXPECT_LE(f->source.y + f->source.h, 1024);
  }
  ASSERT_TRUE(r.textures().execute());
  Session dm;
  scene(dm);
  UIContext ui;
  app_ui::Views views;
  for (const auto &[name, file] :
       std::initializer_list<std::pair<const char *, const char *>>{
           {"duskvtt-container", "vtt-container.png"},
           {"duskvtt-window", "vtt-window.png"},
           {"duskui-components", "vtt-components.png"},
           {"duskvtt-pdf-icon", "pdf.svg"},
           {"duskvtt-zoom-in", "zoom-in.svg"},
           {"duskvtt-zoom-out", "zoom-out.svg"},
           {"duskvtt-noface", "noface.png"},
           {"duskvtt-musical-note", "musical-note.svg"}})
    r.textures().load(name, (source / "assets" / file).string());
  auto loaded = loadUIJson(ui, source / "assets/ui/vtt.json",
                           {.renderer = &r, .spriteDirectory = source});
  ASSERT_TRUE(loaded) << loaded.error;
  const auto &theme = loaded.document;
  ASSERT_TRUE(app_ui::build(ui, theme, views));
  ASSERT_TRUE(ui.changeView(views.game));
  app_ui::resize(ui, views, 1280, 800);
  BoardCamera camera;
  camera.resize(1280, 800);
  camera.setBoard(1024, 1024);
  app_ui::ItemTabletop items(dm, ui, views, camera, gpu);
  ASSERT_TRUE(items.build(theme, sheet));
  items.setBoardSize({1024, 1024});
  items.update();
  ui.update();
  std::vector<ButtonId> choices;
  InputId name, light;
  auto buttons = [&](uint32_t action) {
    std::vector<ButtonId> found;
    std::function<void(ContainerId)> walk = [&](ContainerId id) {
      auto c = *ui.container(id);
      auto visit = [&](ElementId e) {
        auto ref = ui.element(e)->component;
        if (ref.type == ComponentType::Container)
          walk({ref.index, ref.generation});
        if (ref.type == ComponentType::Button) {
          ButtonId b{ref.index, ref.generation};
          if (ui.button(b)->actionId == action)
            found.push_back(b);
        }
        if (ref.type == ComponentType::Input) {
          InputId input{ref.index, ref.generation};
          if (ui.input(input)->placeholder == "Item name")
            name = input;
          if (ui.input(input)->placeholder == "Light radius")
            light = input;
        }
      };
      for (size_t n = 0; n < c.innerCount; ++n)
        visit(c.innerElements[n]);
      for (size_t n = 0; n < c.outerCount; ++n)
        visit(c.outerElements[n]);
    };
    walk(ui.rootContainer(views.game));
    return found;
  };
  ASSERT_TRUE(items.action({UIEventType::Click, {}, app_ui::ToggleInventory}));
  items.update(.25f);
  ui.update();
  auto newButtons = buttons(app_ui::NewItem);
  ASSERT_EQ(newButtons.size(), 1);
  const auto newRect =
      ui.element(ui.button(newButtons.front())->placement)->rect;
  const vtt::Point newCenter{newRect.x + newRect.w / 2,
                             newRect.y + newRect.h / 2};
  ASSERT_EQ(ui.hitTest(newCenter.x, newCenter.y),
            ui.button(newButtons.front())->placement);
  for (auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP}) {
    SDL_Event click{};
    click.type = type;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.x = newCenter.x;
    click.button.y = newCenter.y;
    ASSERT_FALSE(items.pointer(click));
    ASSERT_TRUE(ui.processEvent(click));
    app_ui::layoutSideWindows(ui, views);
    for (const auto &action : ui.drainEvents())
      items.action(action);
  }
  ASSERT_TRUE(views.itemModalOpen);
  choices = buttons(app_ui::SelectItemSprite);
  ASSERT_EQ(choices.size(), ItemSprites.size());
  ASSERT_TRUE(name.valid());
  ASSERT_TRUE(light.valid());
  const auto dialog = ui.element(ui.input(name)->placement)->parent;
  const auto modal = ui.element(ui.container(dialog)->placement)->parent;
  EXPECT_FLOAT_EQ(ui.container(modal)->width, 1280);
  EXPECT_FLOAT_EQ(ui.container(modal)->height, 800);
  const auto assertEditorVisible = [&] {
    const auto rect = ui.element(ui.input(name)->placement)->rect;
    EXPECT_GE(rect.x, 0);
    EXPECT_GE(rect.y, 0);
    EXPECT_EQ(ui.hitTest(rect.x + rect.w / 2, rect.y + rect.h / 2),
              ui.input(name)->placement);
  };
  assertEditorVisible();
  app_ui::resize(ui, views, 1000, 650);
  items.resize();
  ui.update();
  EXPECT_FLOAT_EQ(ui.container(modal)->width, 1000);
  EXPECT_FLOAT_EQ(ui.container(modal)->height, 650);
  assertEditorVisible();
  app_ui::resize(ui, views, 1280, 800);
  items.resize();
  ui.update();
  ASSERT_TRUE(items.action({UIEventType::Click,
                            componentRef(ComponentType::Button, choices.back()),
                            app_ui::SelectItemSprite}));
  ui.setInputText(name, "Skull");
  ui.setInputText(light, "3");
  ASSERT_TRUE(items.action({UIEventType::Click, {}, app_ui::SaveItem}));
  EXPECT_FALSE(views.itemModalOpen);
  ASSERT_EQ(dm.items().size(), 1);
  EXPECT_EQ(dm.items().front().sprite, ItemSprites.size() - 1);
  EXPECT_DOUBLE_EQ(dm.items().front().lightRange, 3);
  items.update(.25f);
  ui.update();
  auto cells = buttons(app_ui::EditItem);
  ASSERT_EQ(cells.size(), 1);
  const auto cell = ui.element(ui.button(cells.front())->placement)->rect;
  vtt::Point start{cell.x + cell.w / 2, cell.y + cell.h / 2};
  auto event = [](uint32_t type, vtt::Point p) {
    SDL_Event e{};
    e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
      e.motion.x = p.x;
      e.motion.y = p.y;
    } else {
      e.button.button = SDL_BUTTON_LEFT;
      e.button.x = p.x;
      e.button.y = p.y;
    }
    return e;
  };
  ASSERT_TRUE(items.pointer(event(SDL_EVENT_MOUSE_BUTTON_DOWN, start)));
  auto destination = camera.toScreen({800, 500});
  ASSERT_FALSE(ui.hitTest(destination.x, destination.y).valid());
  ASSERT_TRUE(items.pointer(event(SDL_EVENT_MOUSE_MOTION, destination)));
  ASSERT_TRUE(items.pointer(event(SDL_EVENT_MOUSE_BUTTON_UP, destination)));
  ASSERT_EQ(dm.items().front().scene, dm.activeSceneId());
  EXPECT_EQ(dm.items().front().x, 800);
  EXPECT_EQ(dm.items().front().y, 480);
  ASSERT_TRUE(items.boardPointer(
      event(SDL_EVENT_MOUSE_BUTTON_DOWN, camera.toScreen({800, 480})), false));
  ASSERT_TRUE(items.pointer(
      event(SDL_EVENT_MOUSE_MOTION, camera.toScreen({900, 600}))));
  ASSERT_TRUE(items.escape());
  EXPECT_EQ(dm.items().front().x, 800);
}
