#include "character_sheet_builder.hpp"
#include "character_sheets.hpp"
#include "pdf_fixture.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <thread>

namespace {
vtt::CharacterSheet sheet(std::string pdf = "library/sheet.pdf") {
  return {
      0,
      "Adventurer",
      pdf,
      {{1, "Strength", "10"}},
      {{1, 1, 1, "Strength", vtt::CharacterFieldKind::Text, .1, .2, .3, .05},
       {2, 2, 1, "Strength again", vtt::CharacterFieldKind::Text, .5, .2, .3,
        .05},
       {3, 1, 0, "Inspired", vtt::CharacterFieldKind::Checkbox, .5, .5, .04,
        .04},
       {4, 1, 0, "Notes", vtt::CharacterFieldKind::Text, .1, .7, .7, .1}}};
}
class CharacterSheetTest : public testing::Test {
protected:
  std::filesystem::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = std::filesystem::temp_directory_path() /
           ("duskvtt-characters-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(root));
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    enet_deinitialize();
  }
  template <class F> bool until(F done) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    do {
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (std::chrono::steady_clock::now() < end);
    return false;
  }
};
TEST_F(CharacterSheetTest,
       PersistsLayoutsAssignmentsLinkedAttributesAndIndependentPlayerValues) {
  auto created = vtt::createCampaignFiles("Characters", 0, root);
  ASSERT_TRUE(created);
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error)) << error;
  EXPECT_TRUE(
      std::filesystem::exists(created.campaign->directory / "players.json"));
  ASSERT_TRUE(library.saveSheet(sheet(), error)) << error;
  const auto id = library.data().sheets[0].id;
  ASSERT_TRUE(library.assign("Alice", id, error));
  ASSERT_TRUE(library.assign("Bob", id, error));
  auto &s = library.data().sheets[0];
  EXPECT_EQ(vtt::characterValue(s, vtt::findCharacter(library.data(), "Alice"),
                                s.fields[0]),
            "10");
  ASSERT_TRUE(library.setValue("alice", id, 1, "18", error));
  ASSERT_TRUE(library.setValue("Alice", id, 3, "true", error));
  ASSERT_TRUE(library.setValue("Alice", id, 4, "", error));
  vtt::CharacterSheets restored;
  ASSERT_TRUE(restored.open(*created.campaign, error)) << error;
  EXPECT_EQ(restored.data(), library.data());
  const auto &saved = restored.data().sheets[0];
  EXPECT_EQ(vtt::characterValue(saved,
                                vtt::findCharacter(restored.data(), "Alice"),
                                saved.fields[1]),
            "18");
  EXPECT_EQ(vtt::characterValue(saved,
                                vtt::findCharacter(restored.data(), "Bob"),
                                saved.fields[0]),
            "10");
  EXPECT_EQ(vtt::characterValue(saved,
                                vtt::findCharacter(restored.data(), "Alice"),
                                saved.fields[2]),
            "true");
  auto parsed = vtt::decodePlayers(vtt::encodePlayers(restored.data()), error);
  ASSERT_TRUE(parsed);
  EXPECT_EQ(*parsed, restored.data());
}
TEST_F(
    CharacterSheetTest,
    RejectsBadGeometryLinksDuplicateNamesAndFailedWritesWithoutLosingValues) {
  auto created = vtt::createCampaignFiles("Validation", 0, root);
  ASSERT_TRUE(created);
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error));
  ASSERT_TRUE(library.saveSheet(sheet(), error));
  const auto before = library.data();
  for (int bad = 0; bad < 6; ++bad) {
    auto s = before.sheets[0];
    if (bad == 0)
      s.fields[0].width = 2;
    if (bad == 1)
      s.fields[0].x = -.1;
    if (bad == 2)
      s.fields[0].attribute = 400;
    if (bad == 3)
      s.fields[0].page = 0;
    if (bad == 4)
      s.pdf = "../private.pdf";
    if (bad == 5)
      s.attributes.push_back({2, "strength", "0"});
    EXPECT_FALSE(library.saveSheet(s, error)) << bad;
    EXPECT_EQ(library.data(), before);
  }
  auto second = sheet();
  second.name = "Another layout";
  EXPECT_FALSE(library.saveSheet(second, error)); // One sheet per campaign.
  EXPECT_FALSE(library.assign("Unknown", 999, error));
  ASSERT_TRUE(library.assign("Alice", before.sheets[0].id, error));
  EXPECT_FALSE(
      library.setValue("Alice", before.sheets[0].id, 3, "maybe", error));
  EXPECT_FALSE(library.setValue("Alice", before.sheets[0].id, 99, "x", error));
  const auto values = library.data();
  const auto path = created.campaign->directory / "players.json";
  std::filesystem::remove(path);
  ASSERT_TRUE(std::filesystem::create_directory(path));
  EXPECT_FALSE(library.setValue("Alice", before.sheets[0].id, 1, "20", error));
  EXPECT_EQ(library.data(), values);
  EXPECT_FALSE(library.open(*created.campaign, error));
  EXPECT_EQ(library.data(), values);
}
TEST_F(CharacterSheetTest,
       RejectsMalformedMetadataAndPrunesRemovedAttributeLinksOnSave) {
  std::string error;
  for (const auto *bad :
       {"{}", "{\"version\":2,\"sheets\":[],\"players\":[]}",
        "{\"version\":1,\"version\":1,\"sheets\":[],\"players\":[]}"})
    EXPECT_FALSE(vtt::decodePlayers(bad, error));
  auto created = vtt::createCampaignFiles("Updates", 0, root);
  ASSERT_TRUE(created);
  vtt::CharacterSheets library;
  ASSERT_TRUE(library.open(*created.campaign, error));
  ASSERT_TRUE(library.saveSheet(sheet(), error));
  auto s = library.data().sheets[0];
  ASSERT_TRUE(library.assign("Alice", s.id, error));
  ASSERT_TRUE(library.setValue("Alice", s.id, 1, "15", error));
  std::erase_if(s.attributes, [](const auto &a) {
    return a.role == vtt::CharacterAttributeRole::Generic;
  });
  for (auto &f : s.fields)
    if (f.attribute == 1) f.attribute = 0;
  ASSERT_TRUE(library.saveSheet(s, error));
  EXPECT_TRUE(library.data().players[0].attributes.empty());
  auto bytes = vtt::encodePlayers(library.data());
  bytes += "junk";
  EXPECT_FALSE(vtt::decodePlayers(bytes, error));
  EXPECT_FALSE(vtt::decodePlayers(
      std::string(vtt::MaxPlayersDataBytes + 1, ' '), error));
}
TEST_F(
    CharacterSheetTest,
    SyncsAssignmentsAndValuesAndKeepsEditsOwnedByLoggedInPlayerAcrossReconnect) {
  vtt::Session host, alice, bob;
  ASSERT_TRUE(host.newCampaign("Network Sheets", 0, root));
  auto pdf = root / "sheet.pdf";
  writePdfFixture(pdf);
  auto imported = host.importPdf(pdf);
  ASSERT_TRUE(imported);
  auto s = sheet(*imported);
  ASSERT_TRUE(host.saveCharacterSheet(s));
  const auto id = host.characters().sheets[0].id;
  ASSERT_TRUE(host.assignCharacter("Alice", id));
  ASSERT_TRUE(host.assignCharacter("Bob", id));
  ASSERT_TRUE(host.startServer());
  const auto endpoint = "127.0.0.1:" + std::to_string(host.port());
  ASSERT_TRUE(alice.join("Alice", endpoint, root));
  ASSERT_TRUE(bob.join("Bob", endpoint, root));
  auto pump = [&] {
    host.poll();
    alice.poll();
    bob.poll();
  };
  ASSERT_TRUE(until([&] {
    pump();
    return alice.inCampaign() && bob.inCampaign() &&
           alice.characters() == host.characters() &&
           bob.characters() == host.characters();
  }));
  EXPECT_FALSE(alice.saveCharacterSheet(s));
  EXPECT_FALSE(alice.assignCharacter("Bob", id));
  EXPECT_FALSE(alice.setCharacterValue("Bob", id, 1, "99"));
  ASSERT_TRUE(alice.setCharacterValue("Alice", id, 1, "18"));
  ASSERT_TRUE(until([&] {
    pump();
    const auto *p = vtt::findCharacter(host.characters(), "Alice");
    return p && p->attributes.contains(1) && p->attributes.at(1) == "18" &&
           alice.characters() == host.characters() &&
           bob.characters() == host.characters();
  }));
  EXPECT_TRUE(vtt::findCharacter(host.characters(), "Bob")->attributes.empty());
  ASSERT_TRUE(bob.setCharacterValue("Bob", id, 3, "true"));
  ASSERT_TRUE(until([&] {
    pump();
    auto p = vtt::findCharacter(host.characters(), "Bob");
    return p->fields.contains(3) && alice.characters() == host.characters() &&
           bob.characters() == host.characters();
  }));
  alice.cancelJoin();
  ASSERT_TRUE(until([&] {
    pump();
    return host.players().size() == 2;
  }));
  ASSERT_TRUE(alice.join("Alice", endpoint, root));
  ASSERT_TRUE(until([&] {
    pump();
    return alice.inCampaign() && alice.characters() == host.characters();
  }));
  const auto port = host.port();
  host.stopServer();
  host.cancelJoin();
  {
    std::ofstream metadata(root / "Network Sheets/campaign.json");
    metadata << "{\"version\":1,\"name\":\"Network Sheets\",\"serverPort\":"
             << port << "}";
  }
  ASSERT_TRUE(host.continueCampaign(root / "Network Sheets/campaign.json"))
      << host.error();
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Alice")->attributes.at(1),
            "18");
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Bob")->fields.at(3), "true");
}
TEST_F(CharacterSheetTest,
       CharacterCodecsRoundTripEmptyValuesAndRejectOversizedData) {
  net::EventParser parser;
  auto packet = parser.serialize(vtt::CharacterValueSubmit{1, 4, ""});
  ASSERT_TRUE(packet);
  auto parsed = parser.parse<vtt::CharacterValueSubmit>(*packet);
  ASSERT_TRUE(parsed);
  EXPECT_TRUE(parsed->value.empty());
  EXPECT_FALSE(
      parser.serialize(vtt::CharacterValueSubmit{1, 4, std::string(257, 'a')}));
  EXPECT_FALSE(parser.serialize(
      vtt::CharactersSync{std::string(vtt::MaxPlayersDataBytes + 1, 'x')}));
  auto bytes = parser.serialize(vtt::CharactersSync{vtt::encodePlayers({})});
  ASSERT_TRUE(bytes);
  auto state = parser.parse<vtt::CharactersSync>(*bytes);
  ASSERT_TRUE(state);
  std::string error;
  EXPECT_TRUE(vtt::decodePlayers(state->json, error));
}
} // namespace

TEST(CharacterSheetDefaults,
     ReadsOldFilesAndKeepsSavedValuesWhenDefaultsChange) {
  vtt::PlayersData data;
  auto s = sheet();
  s.id = 1;
  s.fields[3].defaultValue = "New hero";
  s.fields[2].defaultValue = "true";
  data.sheets.push_back(s);
  data.players.push_back({"Alice", 1, {{1, "18"}}, {{4, "Aria"}}});
  EXPECT_EQ(vtt::characterValue(s, nullptr, s.fields[3]), "New hero");
  EXPECT_EQ(vtt::characterValue(s, nullptr, s.fields[2]), "true");
  EXPECT_EQ(vtt::characterValue(s, &data.players[0], s.fields[3]), "Aria");
  std::string error;
  auto decoded = vtt::decodePlayers(vtt::encodePlayers(data), error);
  ASSERT_TRUE(decoded) << error;
  EXPECT_EQ(*decoded, data);
  auto old = vtt::encodePlayers({{sheet()}, {}});
  // Give the template a persistent ID before loading the legacy schema.
  old.replace(old.find("\"id\":0"), 6, "\"id\":1");
  const std::string key = ",\"default\":\"\"";
  for (auto at = old.find(key); at != std::string::npos; at = old.find(key))
    old.erase(at, key.size());
  EXPECT_TRUE(vtt::decodePlayers(old, error)) << error;
}

TEST_F(CharacterSheetTest, SavesBatchAtomicallyAndReportsServerFailures) {
  vtt::Session host, alice;
  ASSERT_TRUE(host.newCampaign("Batch Saves", 0, root));
  const auto pdf = root / "sheet.pdf";
  writePdfFixture(pdf);
  const auto imported = host.importPdf(pdf);
  ASSERT_TRUE(imported);
  ASSERT_TRUE(host.saveCharacterSheet(sheet(*imported)));
  ASSERT_TRUE(host.startServer());
  ASSERT_TRUE(
      alice.join("Alice", "127.0.0.1:" + std::to_string(host.port()), root));
  auto pump = [&] {
    host.poll();
    alice.poll();
  };
  ASSERT_TRUE(until([&] {
    pump();
    return alice.inCampaign() &&
           vtt::findCharacter(alice.characters(), "Alice");
  }));
  const auto id = host.characters().sheets[0].id;
  EXPECT_FALSE(alice.saveCharacterValues("Bob", id, {{1, "30"}}));
  const auto before = host.characters();
  ASSERT_TRUE(
      alice.saveCharacterValues("Alice", id, {{1, "18"}, {999, "bad"}}));
  ASSERT_TRUE(until([&] {
    pump();
    return !alice.characterSavePending();
  }));
  EXPECT_FALSE(alice.characterSaveSucceeded());
  EXPECT_FALSE(alice.error().empty());
  EXPECT_EQ(host.characters(), before);
  ASSERT_TRUE(alice.saveCharacterValues("Alice", id, {{1, "18"}, {2, "19"}}));
  ASSERT_TRUE(until([&] {
    pump();
    return !alice.characterSavePending();
  }));
  EXPECT_FALSE(alice.characterSaveSucceeded());
  EXPECT_EQ(host.characters(), before);
  ASSERT_TRUE(alice.saveCharacterValues(
      "Alice", id, {{1, "18"}, {2, "18"}, {3, "true"}, {4, ""}}));
  ASSERT_TRUE(until([&] {
    pump();
    return !alice.characterSavePending() &&
           alice.characters() == host.characters();
  }));
  EXPECT_TRUE(alice.characterSaveSucceeded());
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Alice")->attributes.at(1),
            "18");
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Alice")->fields.at(3),
            "true");
  const auto accepted = host.characters();
  const auto path = host.campaign()->directory / "players.json";
  std::filesystem::remove(path);
  ASSERT_TRUE(std::filesystem::create_directory(path));
  ASSERT_TRUE(
      alice.saveCharacterValues("Alice", id, {{1, "20"}, {3, "false"}}));
  ASSERT_TRUE(until([&] {
    pump();
    return !alice.characterSavePending();
  }));
  EXPECT_FALSE(alice.characterSaveSucceeded());
  EXPECT_EQ(host.characters(), accepted);
}

TEST(CharacterSheetSaveCodecs, BoundsCountsValuesAndAcknowledgements) {
  net::EventParser parser;
  vtt::CharacterSaveSubmit batch{7, 1, {{1, ""}, {2, "true"}}};
  auto bytes = parser.serialize(batch);
  ASSERT_TRUE(bytes);
  const auto parsed = parser.parse<vtt::CharacterSaveSubmit>(*bytes);
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->values, batch.values);
  EXPECT_EQ(parsed->request, 7);
  batch.values[3] = std::string(257, 'x');
  EXPECT_FALSE(parser.serialize(batch));
  batch.values.clear();
  for (unsigned i = 1; i <= 129; ++i)
    batch.values[i] = "x";
  EXPECT_FALSE(parser.serialize(batch));
  auto ack =
      parser.serialize(vtt::CharacterSaved{7, "Could not save players.json."});
  ASSERT_TRUE(ack);
  auto result = parser.parse<vtt::CharacterSaved>(*ack);
  ASSERT_TRUE(result);
  EXPECT_EQ(result->request, 7);
  EXPECT_EQ(result->error, "Could not save players.json.");
}

TEST(CharacterSheetDefaults, NewCampaignLayoutHasLinkedNameAndHealthFields) {
  const auto fresh = vtt::newCharacterSheet("library/sheet.pdf");
  ASSERT_EQ(fresh.attributes.size(), 2);
  ASSERT_EQ(fresh.fields.size(), 2);
  EXPECT_EQ(fresh.name, "Character Sheet");
  EXPECT_EQ(fresh.pdf, "library/sheet.pdf");
  EXPECT_EQ(fresh.fields[0].name, "Name");
  EXPECT_EQ(fresh.fields[1].name, "Max Health");
  EXPECT_EQ(vtt::characterValue(fresh, nullptr, fresh.fields[0]), "Player");
  EXPECT_EQ(vtt::characterValue(fresh, nullptr, fresh.fields[1]), "1");
  for (const auto &field : fresh.fields) {
    EXPECT_NE(field.attribute, 0);
    EXPECT_EQ(field.page, 1);
    EXPECT_LT(field.x, .05);
    EXPECT_LT(field.y, .2);
  }
  EXPECT_NE(fresh.fields[0].y, fresh.fields[1].y);
}

TEST_F(CharacterSheetTest,
       SavingCreatesMissingAttributeFieldsWithoutChangingValues) {
  const auto created = vtt::createCampaignFiles("Attribute Fields", 0, root);
  ASSERT_TRUE(created);
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error));
  auto layout = vtt::newCharacterSheet("library/sheet.pdf");
  ASSERT_TRUE(library.saveSheet(layout, error));
  layout = library.data().sheets.front();
  ASSERT_TRUE(library.assign("Alice", layout.id, error));
  ASSERT_TRUE(
      library.setValue("Alice", layout.id, layout.fields[1].id, "12", error));
  layout.attributes.push_back({3, "Strength", "10"});
  layout.fields.erase(layout.fields.begin() +
                      1); // Existing attribute needs a replacement.
  ASSERT_TRUE(library.saveSheet(layout, error)) << error;
  const auto &saved = library.data().sheets.front();
  ASSERT_EQ(saved.fields.size(), 3);
  for (const auto &attribute : saved.attributes)
    EXPECT_TRUE(std::any_of(
        saved.fields.begin(), saved.fields.end(),
        [&](const auto &field) { return field.attribute == attribute.id; }));
  EXPECT_EQ(vtt::findCharacter(library.data(), "Alice")->attributes.at(2),
            "12");
  auto full = saved;
  while (full.fields.size() < 128)
    full.fields.push_back({uint32_t(full.fields.size() + 100), 1, 0, "Extra"});
  full.attributes.push_back({4, "Too many fields", ""});
  const auto before = library.data();
  EXPECT_FALSE(library.saveSheet(full, error));
  EXPECT_EQ(library.data(), before);
}

TEST_F(CharacterSheetTest,
       LegacyMultipleLayoutsKeepBackupAndMapPlayerValuesByName) {
  const auto created = vtt::createCampaignFiles("Legacy Sheets", 0, root);
  ASSERT_TRUE(created);
  auto first = sheet();
  first.id = 1;
  auto second = sheet();
  second.id = 2;
  second.name = "Old second sheet";
  second.attributes[0].id = 9;
  second.fields[0].attribute = second.fields[1].attribute = 9;
  second.fields[3].id = 20;
  const vtt::PlayersData old{{first, second},
                             {{"Alice", 1, {{1, "18"}}, {}},
                              {"Bob", 2, {{9, "16"}}, {{20, "Old notes"}}}}};
  const auto bytes = vtt::encodePlayers(old);
  std::ofstream(created.campaign->directory / "players.json") << bytes;
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error)) << error;
  ASSERT_EQ(library.data().sheets.size(), 1);
  const auto *alice = vtt::findCharacter(library.data(), "Alice");
  const auto *bob = vtt::findCharacter(library.data(), "Bob");
  ASSERT_NE(alice, nullptr);
  ASSERT_NE(bob, nullptr);
  EXPECT_EQ(alice->attributes.at(1), "18");
  EXPECT_EQ(bob->sheet, 1);
  EXPECT_EQ(bob->attributes.at(1), "16");
  EXPECT_EQ(bob->fields.at(4), "Old notes");
  bool backup = false;
  for (const auto &entry :
       std::filesystem::directory_iterator(created.campaign->directory))
    if (entry.path().filename().string().starts_with(
            "players-multiple-sheets-")) {
      std::ifstream input(entry.path());
      EXPECT_EQ(std::string(std::istreambuf_iterator<char>(input), {}), bytes);
      backup = true;
    }
  EXPECT_TRUE(backup);
  vtt::CharacterSheets restored;
  ASSERT_TRUE(restored.open(*created.campaign, error));
  EXPECT_EQ(restored.data(), library.data());
}

TEST_F(CharacterSheetTest,
       BuilderSeparatesAttributeManagerAndCreationModalAndKeepsLinks) {
  using namespace dusk;
  using namespace dusk::ui;
  const auto source = std::filesystem::path(PDF_TEST_SOURCE_DIR);
  GraphicsContext gpu;
  if (!gpu.init(64, 64, source / "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << "SDL GPU unavailable";
  vtt::Session dm;
  ASSERT_TRUE(dm.newCampaign("Builder", 0, root));
  writePdfFixture(root / "sheet.pdf");
  ASSERT_TRUE(dm.importPdf(root / "sheet.pdf"));
  UIContext ui;
  app_ui::Views views;
  views.game = ui.createView("Game");
  ui.setViewport(1280, 800);
  JsonDocument theme;
  for (const auto group :
       {"button", "input", "label", "combo", "window", "scrollbar"})
    for (const auto name : {"default", "none", "title", "error",
                            "default-window", "track", "thumb"})
      theme.styles[group][name] = ui.createStyle();
  theme.resources["close"] =
      ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
  theme.resources["arrow-down-left"] =
      ui.createResource(INVALID_TEXTURE_ID, {96, 120, 24, 24});
  app_ui::CharacterSheetBuilder builder(dm, ui, views, gpu);
  ASSERT_TRUE(builder.build(theme));
  ASSERT_TRUE(
      builder.action({UIEventType::Click, {}, app_ui::OpenCharacterBuilder}));
  ASSERT_TRUE(builder.active());
  ASSERT_TRUE(until([&] {
    builder.poll();
    return builder.viewer().pageReady();
  }));
  EXPECT_EQ(builder.draft().fields.size(), 2);
  auto find = [&](auto &&self, ContainerId parent, ComponentType type,
                  uint32_t action,
                  std::string_view placeholder = {}) -> ComponentRef {
    const auto container = *ui.container(parent);
    for (const auto layer : {Layer::Inner, Layer::Outer}) {
      const auto count =
          layer == Layer::Inner ? container.innerCount : container.outerCount;
      for (size_t i = 0; i < count; ++i) {
        const auto ref =
            ui.element(layer == Layer::Inner ? container.innerElements[i]
                                             : container.outerElements[i])
                ->component;
        if (ref.type == type) {
          if (type == ComponentType::Input) {
            const auto *input = ui.input({ref.index, ref.generation});
            if (input->placeholder == placeholder)
              return ref;
          }
          if (type == ComponentType::Button &&
              ui.button({ref.index, ref.generation})->actionId == action)
            return ref;
          if (type == ComponentType::Combo &&
              ui.combo({ref.index, ref.generation})->actionId == action)
            return ref;
        }
        if (ref.type == ComponentType::Container)
          if (const auto child = self(self, {ref.index, ref.generation}, type,
                                      action, placeholder);
              child.generation)
            return child;
      }
    }
    return {};
  };
  const auto rootView = ui.rootContainer(builder.view());
  EXPECT_EQ(
      find(find, rootView, ComponentType::Input, 0, "Sheet name").generation,
      0);
  EXPECT_EQ(find(find, rootView, ComponentType::Combo,
                 app_ui::SelectCharacterTemplate)
                .generation,
            0);
  auto act = [&](uint32_t action) {
    const auto ref = find(find, rootView, ComponentType::Button, action);
    EXPECT_NE(ref.generation, 0);
    const auto button = ui.button({ref.index, ref.generation});
    ui.update();
    const auto r = ui.element(button->placement)->rect;
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = r.x + r.w / 2;
    e.button.y = r.y + r.h / 2;
    ui.processEvent(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ui.processEvent(e);
    for (const auto &event : ui.drainEvents())
      builder.action(event);
    ui.update();
  };
  auto text = [&](const char *name, const char *value) {
    const auto ref = find(find, rootView, ComponentType::Input, 0, name);
    ASSERT_NE(ref.generation, 0);
    ui.setInputText({ref.index, ref.generation}, value);
  };
  act(app_ui::OpenCampaignAttributes);
  act(app_ui::OpenCreateAttribute);
  text("Attribute name", "name");
  act(app_ui::AddCharacterAttribute); // Case-insensitive duplicate stays in
                                      // modal.
  EXPECT_EQ(builder.draft().attributes.size(), 2);
  text("Attribute name", "Strength");
  text("Default attribute value", "10");
  act(app_ui::AddCharacterAttribute);
  ASSERT_EQ(builder.draft().attributes.size(), 3);
  ASSERT_EQ(builder.draft().fields.size(), 3);
  const auto attribute = builder.draft().attributes.back().id;
  const auto field = builder.draft().fields.back();
  EXPECT_EQ(field.attribute, attribute);
  EXPECT_EQ(field.defaultValue, "10");
  act(app_ui::CloseCampaignAttributes);
  act(app_ui::DeleteCharacterField); // Cannot orphan an attribute.
  EXPECT_EQ(builder.draft().fields.size(), 3);
  act(app_ui::SaveCharacterTemplate);
  ASSERT_EQ(dm.characters().sheets.size(), 1);
  EXPECT_EQ(dm.characters().sheets.front().attributes.size(), 3);
  act(app_ui::OpenCampaignAttributes);
  act(app_ui::OpenCreateAttribute);
  text("Attribute name", "Canceled");
  ASSERT_TRUE(builder.escape()); // Closes only creation modal.
  EXPECT_EQ(builder.draft().attributes.size(), 3);
  act(app_ui::DeleteCharacterAttribute);
  EXPECT_EQ(builder.draft().attributes.size(), 2);
  EXPECT_EQ(builder.draft().fields.back().attribute, 0);
  ASSERT_TRUE(builder.escape()); // Closes manager.
  ASSERT_TRUE(builder.active());
  act(app_ui::SaveCharacterTemplate);
  ASSERT_TRUE(builder.escape());
  builder.action({UIEventType::Click, {}, app_ui::OpenCharacterBuilder});
  EXPECT_EQ(builder.draft().attributes.size(), 2);
  EXPECT_EQ(builder.draft().fields.size(), 3);
  EXPECT_EQ(dm.characters().sheets.size(), 1);
}

TEST_F(CharacterSheetTest, RequiredIdentityAndMaximumHealthCannotBeRemovedOrInvalid) {
  auto created = vtt::createCampaignFiles("Mandatory fields", 0, root);
  ASSERT_TRUE(created);
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error));
  ASSERT_TRUE(library.saveSheet(vtt::newCharacterSheet("library/sheet.pdf"), error));
  auto layout = library.data().sheets.front();
  ASSERT_TRUE(library.assign("Alice", layout.id, error));
  const auto before = library.data();
  auto removed = layout;
  removed.attributes.erase(removed.attributes.begin());
  std::erase_if(removed.fields, [](const auto &f) { return f.attribute == 1; });
  EXPECT_FALSE(library.saveSheet(removed, error));
  for (const auto &value : std::vector<std::string>{"", " ", "Name\n", "Long" + std::string(48, 'x')}) {
    EXPECT_FALSE(library.setValue("Alice", layout.id, layout.fields[0].id, value, error));
    EXPECT_EQ(library.data(), before);
  }
  for (const auto &value : {"", "0", "-1", "1.5", "abc", "1000001", "1x"}) {
    EXPECT_FALSE(library.setValue("Alice", layout.id, layout.fields[1].id, value, error));
    EXPECT_EQ(library.data(), before);
  }
  EXPECT_FALSE(library.setValues("Alice", layout.id,
                                {{layout.fields[0].id, "New name"}, {layout.fields[1].id, "0"}}, error));
  EXPECT_EQ(library.data(), before);
  auto invalidDefault = layout;
  invalidDefault.attributes[1].defaultValue = "0";
  EXPECT_FALSE(library.saveSheet(invalidDefault, error));
  layout.attributes[0].name = "Character Name";
  layout.attributes[1].name = "Hit point maximum";
  ASSERT_TRUE(library.saveSheet(layout, error)) << error;
  ASSERT_TRUE(library.setValues("Alice", layout.id,
                               {{layout.fields[0].id, "Meahuned Dagon"}, {layout.fields[1].id, "26"}}, error));
  vtt::CharacterSheets restored;
  ASSERT_TRUE(restored.open(*created.campaign, error)) << error;
  EXPECT_EQ(restored.data(), library.data());
  EXPECT_EQ(vtt::characterAttribute(restored.data().sheets.front(), vtt::CharacterAttributeRole::MaxHealth)->id, 2);
}

TEST_F(CharacterSheetTest, LegacyRequiredAttributesKeepTheirFieldsAndPlayerValues) {
  auto created = vtt::createCampaignFiles("Legacy identity", 0, root);
  ASSERT_TRUE(created);
  auto layout = vtt::newCharacterSheet("library/sheet.pdf");
  layout.id = 1;
  for (auto &a : layout.attributes) a.role = vtt::CharacterAttributeRole::Generic;
  layout.attributes[1].name = "Health Points";
  const vtt::PlayersData old{{layout}, {{"Alice", 1, {{1, "Hero"}, {2, "26"}}, {}}}};
  std::ofstream(created.campaign->directory / "players.json") << vtt::encodePlayers(old);
  vtt::CharacterSheets library;
  std::string error;
  ASSERT_TRUE(library.open(*created.campaign, error)) << error;
  EXPECT_EQ(library.data().players, old.players);
  EXPECT_EQ(library.data().sheets.front().fields, layout.fields);
  EXPECT_EQ(vtt::characterAttribute(library.data().sheets.front(), vtt::CharacterAttributeRole::Name)->id, 1);
  EXPECT_EQ(vtt::characterAttribute(library.data().sheets.front(), vtt::CharacterAttributeRole::MaxHealth)->id, 2);
}
