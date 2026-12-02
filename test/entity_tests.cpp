#include "pdf_fixture.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

using namespace vtt;
namespace fs = std::filesystem;

TEST(EntityProtocol, VisibilityOmitsHiddenHealthFromEverySnapshot) {
  net::EventParser parser;
  Token entity{1, 0, 4};
  entity.name = "Goblin";
  entity.maxHealth = 137;
  entity.health = 83;
  for (const bool names : {false, true})
    for (const bool health : {false, true}) {
      const TokenVisibility visibility{names, health};
      auto packet = parser.serialize(TokensSync{1, {entity}, 0, visibility});
      ASSERT_TRUE(packet);
      auto decoded = parser.parse<TokensSync>(*packet);
      ASSERT_TRUE(decoded);
      EXPECT_EQ(decoded->visibility, visibility);
      auto expected = entity;
      if (!health)
        expected.maxHealth = expected.health = 1;
      EXPECT_EQ(decoded->tokens, (std::vector<Token>{expected}));
      if (!health) {
        auto changed = entity;
        changed.maxHealth = 421;
        changed.health = 219;
        auto other = parser.serialize(TokensSync{1, {changed}, 0, visibility});
        ASSERT_TRUE(other);
        EXPECT_TRUE(std::ranges::equal(packet->bytes(), other->bytes()));
      }
      auto empty = parser.serialize(TokensSync{1, {}, 0, visibility});
      ASSERT_TRUE(empty);
      EXPECT_EQ(parser.parse<TokensSync>(*empty)->visibility, visibility);
      auto bytes =
          std::vector<uint8_t>(packet->bytes().begin(), packet->bytes().end());
      // Global visibility follows revision, format, count and GM icon.
      bytes[net::Packet::headerSize + 12] = 4;
      auto invalid = net::Packet::fromBytes(bytes);
      ASSERT_TRUE(invalid);
      EXPECT_FALSE(parser.parse<TokensSync>(*invalid));
    }
}

TEST(EntityProtocol, LegacyEntitiesDefaultToVisibleNamesAndHealth) {
  net::EventParser parser;
  for (const uint8_t format : {4, 5}) {
    net::Packet packet(net::EventType::VTT_TOKENS);
    ASSERT_TRUE(packet.writeU64(1));
    ASSERT_TRUE(packet.writeU8(format));
    ASSERT_TRUE(packet.writeU16(1));
    ASSERT_TRUE(packet.writeU8(0));
    ASSERT_TRUE(packet.writeU32(1));
    ASSERT_TRUE(packet.writeU32(1));
    ASSERT_TRUE(packet.writeU8(0));
    ASSERT_TRUE(packet.writeU64(0));
    ASSERT_TRUE(packet.writeU64(0));
    ASSERT_TRUE(packet.writeU8(0)); // Owner length.
    ASSERT_TRUE(packet.writeU8(0)); // Roster selection.
    ASSERT_TRUE(packet.writeU8(0)); // Name length.
    ASSERT_TRUE(packet.writeU32(26));
    ASSERT_TRUE(packet.writeU32(10));
    ASSERT_TRUE(packet.writeU8(0));
    if (format == 5)
      ASSERT_TRUE(packet.writeU8(0));
    const auto decoded = parser.parse<TokensSync>(packet);
    ASSERT_TRUE(decoded);
    ASSERT_EQ(decoded->tokens.size(), 1);
    EXPECT_TRUE(decoded->visibility.names);
    EXPECT_TRUE(decoded->visibility.health);
    EXPECT_EQ(decoded->tokens.front().health, 10);
  }
}

TEST(EntityProtocol, RoundTripsPlacedAndUnplacedEntitiesAndBoundsFullSnapshot) {
  Token first{1, 0, 2};
  first.name = "Goblin";
  first.maxHealth = 26;
  first.health = 10;
  first.kind = EntityKind::Monster;
  Token second{2, 1, 0, 96, 160, "Alice", true};
  second.name = "Alice";
  second.maxHealth = 100;
  second.health = 0;
  second.kind = EntityKind::Player;
  second.characterLinked = true;
  net::EventParser parser;
  auto packet = parser.serialize(TokensSync{7, {first, second}, 3});
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<TokensSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->tokens, (std::vector<Token>{first, second}));
  EXPECT_EQ(decoded->dmIcon, 3);
  auto malformed = [&](Token bad) {
    EXPECT_FALSE(parser.serialize(TokensSync{1, {bad}}));
  };
  auto bad = first;
  bad.maxHealth = 0;
  malformed(bad);
  bad = first;
  bad.health = 27;
  malformed(bad);
  bad = first;
  bad.maxHealth = MaxEntityHealth + 1;
  malformed(bad);
  bad = first;
  bad.kind = EntityKind(3);
  malformed(bad);
  bad = first;
  bad.name = std::string(MaxEntityNameBytes + 1, 'x');
  malformed(bad);
  bad = first;
  bad.name = "Bad\nName";
  malformed(bad);
  for (size_t count = 0; count < packet->size() - net::Packet::headerSize;
       ++count) {
    net::Packet truncated(net::EventType::VTT_TOKENS);
    truncated.writeBytes(
        packet->bytes().subspan(net::Packet::headerSize, count));
    EXPECT_FALSE(parser.parse<TokensSync>(truncated));
  }
  std::vector<Token> full;
  for (uint32_t id = 1; id <= MaxTokens; ++id) {
    auto token = first;
    token.id = id;
    token.name = std::string(MaxEntityNameBytes, 'n');
    token.owner = std::string(32, 'p');
    token.health = token.maxHealth = MaxEntityHealth;
    full.push_back(token);
  }
  auto maximum = parser.serialize(TokensSync{1, full});
  ASSERT_TRUE(maximum);
  EXPECT_LE(maximum->size(),
            net::Packet::maxPayloadSize + net::Packet::headerSize);
  EXPECT_EQ(parser.parse<TokensSync>(*maximum)->tokens, full);
}

class EntityFiles : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-entities-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
    std::ofstream(root / "map.png") << "image bytes";
  }
  void TearDown() override {
    fs::remove_all(root);
    enet_deinitialize();
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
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

TEST_F(EntityFiles,
       GlobalVisibilityPersistsAndFailedWritesKeepPreviousSettings) {
  auto campaign = createCampaignFiles("Visibility", DefaultPort, root);
  ASSERT_TRUE(campaign);
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(*campaign.campaign, error));
  EXPECT_EQ(library.visibility(), TokenVisibility{});
  ASSERT_TRUE(library.setVisibility({false, false}, error));
  ASSERT_TRUE(
      library.createEntity("Goblin", 4, EntityKind::Monster, 26, 20, error));
  ASSERT_TRUE(library.changeHealth(1, -7, error));
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(*campaign.campaign, error)) << error;
  EXPECT_EQ(restored.tokens(), library.tokens());
  EXPECT_EQ(restored.visibility(), (TokenVisibility{false, false}));
  EXPECT_EQ(restored.tokens().front().health, 13);
  ASSERT_TRUE(restored.setVisibility({true, false}, error));
  ASSERT_TRUE(
      restored.editEntity(1, "Goblin", 4, EntityKind::Monster, 26, 13, error));
  EXPECT_EQ(restored.visibility(), (TokenVisibility{true, false}));
  Session continued;
  ASSERT_TRUE(continued.continueCampaign(campaign.campaign->directory /
                                         "campaign.json"));
  EXPECT_EQ(continued.tokenVisibility(), (TokenVisibility{true, false}));
  ASSERT_TRUE(continued.newCampaign("Other", 0, root));
  EXPECT_EQ(continued.tokenVisibility(), TokenVisibility{});
  fs::remove(campaign.campaign->directory / "tokens.json");
  fs::create_directory(campaign.campaign->directory / "tokens.json");
  EXPECT_FALSE(restored.setVisibility({false, true}, error));
  EXPECT_EQ(restored.visibility(), (TokenVisibility{true, false}));
}

TEST_F(EntityFiles,
       GlobalHiddenHealthPausesUpdatesAndRevealResynchronizesEveryPlayer) {
  Session dm, alice, late;
  ASSERT_TRUE(dm.newCampaign("Visibility", 0, root));
  ASSERT_TRUE(dm.createScene("Arena", root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  ASSERT_TRUE(dm.createEntity("Goblin", 4, EntityKind::Monster, 26, 20));
  ASSERT_TRUE(dm.createEntity("Ogre", 9, EntityKind::Monster, 100, 90));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.entities() == dm.entities();
  }));
  ASSERT_TRUE(dm.setTokenVisibility({false, false}));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.tokenVisibility() == (TokenVisibility{false, false});
  }));
  EXPECT_EQ(alice.entities().front().health, 20);
  const auto clientRevision = alice.revision();
  ASSERT_TRUE(dm.changeEntityHealth(1, -7));
  ASSERT_TRUE(dm.changeEntityHealth(2, -20));
  for (int i = 0; i < 30; ++i) {
    dm.poll();
    alice.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_EQ(alice.revision(), clientRevision);
  EXPECT_EQ(dm.entities().front().health, 13);
  EXPECT_EQ(alice.entities().front().health, 20);
  EXPECT_EQ(alice.entities()[1].health, 90);
  // Placement, edits and new entities must not carry HP in their snapshots.
  ASSERT_TRUE(dm.placeEntity(1, {32, 32}));
  ASSERT_TRUE(
      dm.editEntity(1, "Hidden Goblin", 4, EntityKind::Monster, 50, 35));
  ASSERT_TRUE(
      dm.createEntity("Hidden New Monster", 4, EntityKind::Monster, 80, 70));
  ASSERT_TRUE(dm.setTokenVisibility({true, false}));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.entities().back().name == "Hidden New Monster" &&
           alice.tokenVisibility().names;
  }));
  EXPECT_EQ(alice.entities().front().maxHealth, 26);
  EXPECT_EQ(alice.entities().front().health, 20);
  EXPECT_EQ(alice.entities().back().health, 1);
  ASSERT_TRUE(late.join("Late", address, root));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return late.inCampaign() && !late.entities().empty();
  }));
  EXPECT_EQ(late.tokenVisibility(), (TokenVisibility{true, false}));
  for (const auto &entity : late.entities()) {
    EXPECT_EQ(entity.maxHealth, 1);
    EXPECT_EQ(entity.health, 1);
  }
  ASSERT_TRUE(dm.changeEntityHealth(1, -5));
  EXPECT_FALSE(alice.setTokenVisibility({true, true}));
  ASSERT_TRUE(dm.setTokenVisibility({false, true}));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return alice.entities() == dm.entities() &&
           late.entities() == dm.entities();
  }));
  EXPECT_EQ(alice.tokenVisibility(), (TokenVisibility{false, true}));
  EXPECT_EQ(late.entities().front().maxHealth, 50);
  EXPECT_EQ(late.entities().front().health, 30);
  // Hiding names by itself must keep normal health synchronization working.
  ASSERT_TRUE(dm.changeEntityHealth(2, -1));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return alice.entities() == dm.entities() &&
           late.entities() == dm.entities();
  }));
  EXPECT_EQ(alice.entities()[1].health, 69);
}

TEST_F(
    EntityFiles,
    PersistsEntitiesWithoutPlacementAndKeepsHealthOwnerAndIdWhenPlacedAgain) {
  auto campaign = createCampaignFiles("Entities", DefaultPort, root);
  ASSERT_TRUE(campaign);
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(*campaign.campaign, error));
  ASSERT_TRUE(library.createEntity("Guard", 1, EntityKind::Npc, 26, 10, error));
  ASSERT_TRUE(
      library.createEntity("Hero", 0, EntityKind::Player, 12, 12, error));
  EXPECT_EQ(library.tokens()[0].id, 1);
  EXPECT_EQ(library.tokens()[1].id, 2);
  ASSERT_TRUE(library.assign(2, "Alice", error));
  ASSERT_TRUE(library.placeEntity(2, 1, {96, 160}, error));
  ASSERT_TRUE(library.changeHealth(2, -10, error));
  EXPECT_EQ(library.tokens()[1].health, 2);
  ASSERT_TRUE(library.changeHealth(2, -1, error));
  EXPECT_EQ(library.tokens()[1].health, 1);
  ASSERT_TRUE(library.changeHealth(2, INT_MIN, error));
  EXPECT_EQ(library.tokens()[1].health, 0);
  ASSERT_TRUE(library.changeHealth(2, 1, error));
  ASSERT_TRUE(library.changeHealth(2, INT_MAX, error));
  EXPECT_EQ(library.tokens()[1].health, 12);
  ASSERT_TRUE(library.placeEntity(2, 0, {}, error));
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(*campaign.campaign, error)) << error;
  EXPECT_EQ(restored.tokens(), library.tokens());
  ASSERT_TRUE(restored.placeEntity(2, 2, {32, 32}, error));
  EXPECT_EQ(restored.tokens().size(), 2);
  EXPECT_EQ(restored.tokens()[1].owner, "Alice");
  EXPECT_EQ(restored.tokens()[1].health, 12);
  ASSERT_TRUE(restored.editEntity(2, "Renamed Hero", 3, EntityKind::Player, 50,
                                  30, error));
  EXPECT_EQ(restored.tokens()[1].scene, 2);
  EXPECT_EQ(restored.tokens()[1].owner, "Alice");
  const auto before = restored.tokens();
  EXPECT_FALSE(
      restored.editEntity(2, "Invalid", 3, EntityKind::Player, 20, 30, error));
  EXPECT_FALSE(restored.createEntity(" ", 0, EntityKind::Npc, 1, 1, error));
  EXPECT_FALSE(restored.createEntity("Too long" + std::string(50, 'x'), 0,
                                     EntityKind::Npc, 1, 1, error));
  EXPECT_EQ(restored.tokens(), before);
  const auto file = campaign.campaign->directory / "tokens.json";
  fs::remove(file);
  fs::create_directory(file);
  EXPECT_FALSE(restored.changeHealth(2, -10, error));
  EXPECT_EQ(restored.tokens(), before);
}

TEST_F(
    EntityFiles,
    SyncsEntityInventoryHealthAndPlacementWithHostOnlyChangesAndPlayerMovement) {
  Session dm, alice, late;
  ASSERT_TRUE(dm.newCampaign("Entities", 0, root));
  ASSERT_TRUE(dm.createScene("Arena", root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  ASSERT_TRUE(dm.createEntity("Goblin", 1, EntityKind::Monster, 26, 10));
  ASSERT_TRUE(dm.createEntity("Hero", 0, EntityKind::Player, 12, 12));
  EXPECT_EQ(dm.entities().size(), 2);
  EXPECT_TRUE(dm.tokens().empty());
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.entities() == dm.entities();
  }));
  EXPECT_TRUE(alice.tokens().empty());
  EXPECT_FALSE(alice.createEntity("Cheat", 0, EntityKind::Player, 100, 100));
  EXPECT_FALSE(alice.editEntity(1, "Cheat", 0, EntityKind::Player, 100, 100));
  EXPECT_FALSE(alice.changeEntityHealth(1, 10));
  EXPECT_FALSE(alice.placeEntity(1, {32, 32}));
  EXPECT_FALSE(alice.unplaceEntity(1));
  ASSERT_TRUE(dm.placeEntity(1, {70, 130}));
  EXPECT_EQ(dm.tokens().front().x, 96);
  EXPECT_EQ(dm.tokens().front().y, 160);
  ASSERT_TRUE(dm.assignToken(1, alice.playerId()));
  ASSERT_TRUE(dm.changeEntityHealth(1, -10));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return alice.entities() == dm.entities(); }));
  EXPECT_EQ(alice.tokens().front().health, 0);
  ASSERT_TRUE(alice.moveToken(1, {224, 160}));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return dm.tokens().front().x == 224 && alice.entities() == dm.entities();
  }));
  ASSERT_TRUE(late.join("Late", address, root));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return late.inCampaign() && late.entities() == dm.entities();
  }));
  ASSERT_TRUE(dm.unplaceEntity(1));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return alice.tokens().empty() && late.tokens().empty();
  }));
  EXPECT_EQ(dm.entities().size(), 4);
  EXPECT_EQ(dm.entities().front().health, 0);
  ASSERT_TRUE(dm.placeEntity(1, {32, 32}));
  ASSERT_TRUE(dm.placeEntity(1, {96, 32}));
  EXPECT_EQ(dm.tokens().size(), 1);
  ASSERT_TRUE(dm.removeToken(1));
  ASSERT_TRUE(until({&dm, &alice, &late}, [&] {
    return alice.entities() == dm.entities() &&
           late.entities() == dm.entities();
  }));
  EXPECT_EQ(dm.entities().size(), 3);
}

TEST_F(EntityFiles, ContinueRestoresEntitiesBeforeAnySceneOrPlacementExists) {
  auto campaign = createCampaignFiles("Off Map", DefaultPort, root);
  ASSERT_TRUE(campaign);
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(*campaign.campaign, error));
  ASSERT_TRUE(
      library.createEntity("Merchant", 2, EntityKind::Npc, 26, 10, error));
  Session restored;
  ASSERT_TRUE(
      restored.continueCampaign(campaign.campaign->directory / "campaign.json"))
      << restored.error();
  EXPECT_TRUE(restored.tokens().empty());
  ASSERT_EQ(restored.entities().size(), 1);
  EXPECT_EQ(restored.entities().front().name, "Merchant");
  EXPECT_EQ(restored.entities().front().health, 10);
  EXPECT_EQ(restored.entities().front().maxHealth, 26);
  ASSERT_TRUE(restored.createEntity("Another", 0, EntityKind::Monster, 4, 4));
  EXPECT_EQ(restored.entities().back().id, 2);
  EXPECT_FALSE(
      restored.placeEntity(1, {32, 32})); // Still requires a configured grid.
}

TEST_F(EntityFiles, EveryPortraitPersistsAndSynchronizesWithStableIds) {
  auto campaign = createCampaignFiles("Portraits", DefaultPort, root);
  ASSERT_TRUE(campaign);
  TokenLibrary library;
  std::string error;
  ASSERT_TRUE(library.open(*campaign.campaign, error));
  for (size_t i = 0; i < TokenPortraits.size(); ++i) {
    ASSERT_TRUE(library.createEntity(std::string(TokenPortraits[i].label),
                                     uint8_t(i), EntityKind::Monster, 10, 10,
                                     error))
        << error;
  }
  TokenLibrary restored;
  ASSERT_TRUE(restored.open(*campaign.campaign, error)) << error;
  EXPECT_EQ(restored.tokens(), library.tokens());
  net::EventParser parser;
  auto packet = parser.serialize(TokensSync{1, restored.tokens()});
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<TokensSync>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->tokens, library.tokens());
  EXPECT_EQ(decoded->tokens[0].portrait, 0);
  EXPECT_EQ(decoded->tokens[3].portrait, 3);
  EXPECT_FALSE(library.createEntity("Invalid", uint8_t(TokenPortraits.size()),
                                    EntityKind::Monster, 1, 1, error));
}

TEST_F(EntityFiles,
       PlayerConnectionLinksOnePersistentEntityToMandatorySheetFields) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Linked players", 0, root));
  ASSERT_TRUE(dm.createScene("Arena", root / "map.png"));
  ASSERT_TRUE(dm.setSceneTileSize(dm.activeSceneId(), 64));
  writePdfFixture(root / "sheet.pdf");
  ASSERT_TRUE(dm.importPdf(root / "sheet.pdf"));
  ASSERT_TRUE(dm.saveCharacterSheet(newCharacterSheet("library/sheet.pdf")))
      << dm.error();
  const auto layout = dm.characters().sheets.front();
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.entities() == dm.entities();
  }));
  ASSERT_EQ(dm.entities().size(), 1);
  const auto id = dm.entities().front().id;
  EXPECT_TRUE(dm.entities().front().characterLinked);
  EXPECT_EQ(dm.entities().front().owner, "Alice");
  EXPECT_EQ(dm.entities().front().name, "Player");
  EXPECT_EQ(dm.entities().front().scene, 0);
  ASSERT_TRUE(alice.saveCharacterValues(
      "Alice", layout.id,
      {{layout.fields[0].id, "Meahuned Dagon"}, {layout.fields[1].id, "26"}}));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return dm.entities().front().name == "Meahuned Dagon" &&
           dm.entities().front().maxHealth == 26 &&
           alice.entities() == dm.entities();
  }));
  ASSERT_TRUE(
      dm.editEntity(id, "Meahuned Dagon", 3, EntityKind::Player, 26, 20));
  EXPECT_FALSE(dm.editEntity(id, "Different", 3, EntityKind::Player, 26, 20));
  ASSERT_TRUE(
      dm.editEntity(id, "Meahuned Dagon", 3, EntityKind::Player, 30, 20));
  const auto *updatedPlayer = findCharacter(dm.characters(), "Alice");
  ASSERT_NE(updatedPlayer, nullptr);
  EXPECT_EQ(characterValue(dm.characters().sheets.front(), updatedPlayer,
                           layout.fields[1]),
            "30");
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    const auto *remotePlayer = findCharacter(alice.characters(), "Alice");
    return remotePlayer &&
           characterValue(alice.characters().sheets.front(), remotePlayer,
                          layout.fields[1]) == "30" &&
           alice.entities() == dm.entities();
  }));
  const auto beforeInvalid = dm.characters();
  EXPECT_FALSE(
      dm.editEntity(id, "Changed name", 3, EntityKind::Player, 40, 20));
  EXPECT_EQ(dm.characters(), beforeInvalid);
  EXPECT_FALSE(dm.unassignToken(id));
  EXPECT_FALSE(dm.removeToken(id));
  ASSERT_TRUE(dm.placeEntity(id, {32, 32}));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.canMoveToken(id); }));
  ASSERT_TRUE(alice.moveToken(id, {160, 32}));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return dm.tokens().front().x == 160; }));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && bob.entities() == dm.entities();
  }));
  EXPECT_FALSE(bob.canMoveToken(id));
  EXPECT_FALSE(dm.assignToken(id, bob.playerId()));
  EXPECT_FALSE(alice.unplaceEntity(id));
  EXPECT_FALSE(alice.placeEntity(id, {96, 32}));
  ASSERT_TRUE(dm.unplaceEntity(id));
  ASSERT_TRUE(
      until({&dm, &alice, &bob}, [&] { return alice.tokens().empty(); }));
  ASSERT_TRUE(dm.saveCharacterValues("Alice", layout.id,
                                     {{layout.fields[1].id, "12"}}));
  EXPECT_EQ(dm.entities().front().health,
            12); // Lower maximum clamps, never heals.
  alice.cancelJoin();
  ASSERT_TRUE(until({&dm, &bob}, [&] { return dm.players().size() == 2; }));
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && alice.entities() == dm.entities();
  }));
  ASSERT_EQ(dm.entities().size(), 2);
  EXPECT_EQ(dm.entities().front().id, id);
  EXPECT_EQ(dm.entities().front().portrait, 3);
  EXPECT_EQ(dm.entities().front().health, 12);
  EXPECT_EQ(dm.entities().front().maxHealth, 12);
  EXPECT_EQ(dm.entities().front().scene, 0);
  ASSERT_TRUE(dm.placeEntity(id, {96, 32}));
  ASSERT_TRUE(
      until({&dm, &alice, &bob}, [&] { return alice.canMoveToken(id); }));
  ASSERT_TRUE(dm.setTokenVisibility({true, false}));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return !alice.tokenVisibility().health && !bob.tokenVisibility().health;
  }));
  ASSERT_TRUE(
      dm.editEntity(id, "Meahuned Dagon", 3, EntityKind::Player, 50, 9));
  ASSERT_TRUE(
      dm.saveCharacterValues("Alice", layout.id, {{layout.fields[1].id, "8"}}));
  EXPECT_EQ(alice.entities().front().maxHealth, 12);
  EXPECT_EQ(alice.entities().front().health, 12);
  ASSERT_TRUE(dm.setTokenVisibility({false, true}));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.entities() == dm.entities() && bob.entities() == dm.entities();
  }));
  EXPECT_EQ(alice.entities().front().health, 8);
  TokenLibrary persisted;
  std::string error;
  ASSERT_TRUE(persisted.open(*dm.campaign(), error)) << error;
  EXPECT_EQ(persisted.tokens(), dm.entities());
}
