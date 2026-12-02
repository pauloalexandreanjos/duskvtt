#include "board.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <thread>

using namespace vtt;
using namespace std::chrono_literals;

static std::deque<ChatEntry> chatMessages(const Session &session) {
  std::deque<ChatEntry> messages;
  for (const auto &entry : session.chat())
    if (entry.kind == ChatKind::Player)
      messages.push_back(entry);
  return messages;
}

TEST(VttValidation, PortAndEndpointRejectMissingInvalidOrTrailingValues) {
  EXPECT_EQ(parsePort("20912"), DefaultPort);
  EXPECT_EQ(parsePort("65535"), 65535);
  for (const auto invalid :
       {"", "0", "65536", "-1", "12x", " 80", "80 ", "999999999999"})
    EXPECT_FALSE(parsePort(invalid)) << invalid;
  auto address = parseEndpoint("192.168.1.10:20912");
  ASSERT_TRUE(address);
  EXPECT_EQ(address->ip, "192.168.1.10");
  EXPECT_EQ(address->port, DefaultPort);
  for (const auto invalid :
       {"127.0.0.1", "127.0.0.1:", "127.0.0.1:0", ":20912", "256.1.1.1:80",
        "1.2.3:80", "1.2.3.4.5:80", "a.b.c.d:80", "1..2.3:80", "::1:80",
        "1.2.3.4:8:9"})
    EXPECT_FALSE(parseEndpoint(invalid)) << invalid;
}

TEST(VttValidation, DmNamesTrimUseTheDefaultAndFollowTheProtocolLimits) {
  EXPECT_EQ(parseDmName(""), "DM");
  EXPECT_EQ(parseDmName("   "), "DM");
  EXPECT_EQ(parseDmName("  Morgana  "), "Morgana");
  EXPECT_EQ(parseDmName("dm"), "dm");
  EXPECT_EQ(parseDmName(std::string(32, 'A')), std::string(32, 'A'));
  EXPECT_FALSE(parseDmName(std::string(33, 'A')));
  EXPECT_FALSE(parseDmName("Alice\n[dm]"));
  EXPECT_FALSE(parseDmName("João"));
}

TEST(PlayerColors, EightDistinctPaletteColorsCycleWithoutUsingDmPurple) {
  ASSERT_EQ(PlayerColors.size(), 8);
  EXPECT_EQ(colorForPlayer(0), DMColor);
  EXPECT_GT(DMColor.red, DMColor.green);
  EXPECT_GT(DMColor.blue, DMColor.green);
  for (size_t i = 0; i < PlayerColors.size(); ++i) {
    EXPECT_NE(PlayerColors[i], DMColor);
    for (size_t j = i + 1; j < PlayerColors.size(); ++j)
      EXPECT_NE(PlayerColors[i], PlayerColors[j]);
  }
  for (uint64_t id = 1; id <= MaxPlayers * 3; ++id) {
    const Player player{id, "Player"};
    EXPECT_NE(player.color(), DMColor);
    EXPECT_NE(std::find(PlayerColors.begin(), PlayerColors.end(), player.color()),
              PlayerColors.end());
    EXPECT_EQ(player.color(), colorForPlayer(id + PlayerColors.size()));
  }
  EXPECT_NE(std::find(PlayerColors.begin(), PlayerColors.end(),
                      colorForPlayer(UINT64_MAX)), PlayerColors.end());
}

TEST(BoardCamera, CentersFitsAndMaintainsAspectRatio) {
  BoardCamera camera;
  camera.resize(1000, 800);
  camera.setBoard(2000, 1000);
  auto bounds = camera.bounds();
  EXPECT_FLOAT_EQ(bounds.width, 850);
  EXPECT_FLOAT_EQ(bounds.height, 425);
  const auto center = camera.toScreen({1000, 500});
  EXPECT_FLOAT_EQ(center.x, 500);
  EXPECT_FLOAT_EQ(center.y, 400);
}

TEST(BoardCamera, CursorAnchoredZoomPanResetAndClientIndependence) {
  BoardCamera first, second;
  first.setBoard(2000, 1000);
  second.setBoard(2000, 1000);
  const auto original = second.bounds();
  Point cursor{300, 250};
  const auto world = first.toWorld(cursor);
  first.zoomAt(3, cursor);
  auto after = first.toScreen(world);
  EXPECT_NEAR(after.x, cursor.x, .001);
  EXPECT_NEAR(after.y, cursor.y, .001);
  first.pan({50, -20});
  after = first.toScreen(world);
  EXPECT_NEAR(after.x, cursor.x + 50, .001);
  EXPECT_NEAR(after.y, cursor.y - 20, .001);
  EXPECT_FLOAT_EQ(second.bounds().x, original.x);
  first.reset();
  EXPECT_FLOAT_EQ(first.bounds().width, original.width);
  first.zoomAt(1e9f, cursor);
  const auto maximum = first.scale();
  first.zoomAt(50, cursor);
  EXPECT_FLOAT_EQ(first.scale(), maximum);
  first.zoomAt(-1e9f, cursor);
  first.zoomAt(-50, cursor);
  EXPECT_GT(first.scale(), 0);
  EXPECT_TRUE(std::isfinite(first.bounds().x));
}

TEST(BoardCamera, GridSnapReturnsCellCentersIncludingNegativeCoordinates) {
  auto point = BoardCamera::snap({65, 129});
  EXPECT_FLOAT_EQ(point.x, 96);
  EXPECT_FLOAT_EQ(point.y, 160);
  point = BoardCamera::snap({-1, -65});
  EXPECT_FLOAT_EQ(point.x, -32);
  EXPECT_FLOAT_EQ(point.y, -96);
}

TEST(VttProtocol, RoundTripsChatRosterAndWelcomeAndRejectsTrailingData) {
  net::EventParser parser;
  const ChatMessage message{{42, "Alice"}, "A new adventure!"};
  auto packet = parser.serialize(message);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<ChatMessage>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(*decoded, message);
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<ChatMessage>(*packet));
  const Roster roster{{{0, "DM"}, {42, "Alice"}}};
  auto rosterPacket = parser.serialize(roster);
  ASSERT_TRUE(rosterPacket);
  auto rosterDecoded = parser.parse<Roster>(*rosterPacket);
  ASSERT_TRUE(rosterDecoded);
  EXPECT_EQ(rosterDecoded->players, roster.players);
  for (size_t i = 0; i < roster.players.size(); ++i)
    EXPECT_EQ(rosterDecoded->players[i].color(), roster.players[i].color());
  auto welcome = parser.serialize(Welcome{42});
  ASSERT_TRUE(welcome);
  EXPECT_EQ(parser.parse<Welcome>(*welcome)->id, 42);
}

TEST(VttProtocol, RejectsInvalidLengthsControlCharactersAndDuplicateRosterIds) {
  net::EventParser parser;
  EXPECT_FALSE(parser.serialize(Join{std::string(33, 'a')}));
  EXPECT_FALSE(parser.serialize(ChatSubmit{""}));
  EXPECT_FALSE(parser.serialize(ChatSubmit{"a\nb"}));
  EXPECT_FALSE(parser.serialize(ChatSubmit{std::string(257, 'x')}));
  EXPECT_FALSE(parser.serialize(Welcome{0}));
  EXPECT_FALSE(parser.serialize(Roster{}));
  Roster tooMany;
  tooMany.players.resize(MaxPlayers + 2, {1, "Player"});
  EXPECT_FALSE(parser.serialize(tooMany));
  auto duplicate = parser.serialize(Roster{{{1, "Alice"}, {1, "Bob"}}});
  ASSERT_TRUE(duplicate);
  EXPECT_FALSE(parser.parse<Roster>(*duplicate));
  net::Packet truncated(net::EventType::VTT_CHAT_SUBMIT);
  truncated.writeU16(256);
  truncated.writeU8('x');
  EXPECT_FALSE(parser.parse<ChatSubmit>(truncated));
}

TEST(VttProtocol, ServerChatKindsRoundTripAndRejectInvalidMarkers) {
  net::EventParser parser;
  for (const auto kind : {ChatKind::Player, ChatKind::System, ChatKind::Roll}) {
    const ChatMessage message{{42, "Alice"}, "rolled 20 (1D20)", kind};
    auto packet = parser.serialize(message);
    ASSERT_TRUE(packet);
    EXPECT_EQ(parser.parse<ChatMessage>(*packet), message);
    ASSERT_TRUE(packet->writeU8(0));
    EXPECT_FALSE(parser.parse<ChatMessage>(*packet));
  }
  const ChatMessage plain{{42, "Alice"}, "Hello"};
  for (const auto invalid : {0, 3, 255}) {
    auto packet = parser.serialize(plain);
    ASSERT_TRUE(packet);
    ASSERT_TRUE(packet->writeU8(invalid));
    EXPECT_FALSE(parser.parse<ChatMessage>(*packet));
  }
  EXPECT_FALSE(parser.serialize(
      ChatMessage{{42, "Alice"}, "Hello", static_cast<ChatKind>(255)}));
  auto submit = parser.serialize(ChatSubmit{"rolled 20 (1D20)"});
  ASSERT_TRUE(submit);
  ASSERT_TRUE(submit->writeU8(static_cast<uint8_t>(ChatKind::Roll)));
  EXPECT_FALSE(parser.parse<ChatSubmit>(*submit));
}

TEST(VttProtocol, Utf8ChatRoundTripsAndKeepsTheByteLimit) {
  net::EventParser parser;
  std::string boundary;
  for (int i = 0; i < 128; ++i)
    boundary += "é";
  for (const auto &text :
       {std::string("Olá, ação e coração! 世界 🎲 é"),
        std::string("\xc2\xa0\xe0\xa0\x80\xf0\x90\x80\x80\xf4\x8f\xbf\xbf"),
        boundary}) {
    auto submit = parser.serialize(ChatSubmit{text});
    ASSERT_TRUE(submit);
    auto decodedSubmit = parser.parse<ChatSubmit>(*submit);
    ASSERT_TRUE(decodedSubmit);
    EXPECT_EQ(decodedSubmit->text.view(), text);
    const ChatMessage message{{42, "Alice"}, text};
    auto broadcast = parser.serialize(message);
    ASSERT_TRUE(broadcast);
    EXPECT_EQ(parser.parse<ChatMessage>(*broadcast), message);
  }
  EXPECT_FALSE(parser.serialize(ChatSubmit{boundary + "x"}));
  EXPECT_FALSE(parser.serialize(ChatSubmit{std::string(255, 'x') + "é"}));
}

TEST(VttProtocol, RollDieMetadataRoundTripsAndRejectsInvalidOrTruncatedFields) {
  net::EventParser parser;
  for (const auto sides : {4, 6, 8, 10, 12, 20, 100}) {
    const ChatMessage message{
        {42, "Alice"}, "rolled 1", ChatKind::Roll, {{1, uint16_t(sides)}}};
    auto packet = parser.serialize(message);
    ASSERT_TRUE(packet);
    EXPECT_EQ(parser.parse<ChatMessage>(*packet), message);
    ASSERT_TRUE(packet->writeU8(0));
    EXPECT_FALSE(parser.parse<ChatMessage>(*packet));
  }
  for (const auto sides : {1, 1001, 65535})
    EXPECT_FALSE(parser.serialize(ChatMessage{
        {42, "Alice"}, "rolled 1", ChatKind::Roll, {{1, uint16_t(sides)}}}));
  for (const auto kind : {ChatKind::Player, ChatKind::System})
    EXPECT_FALSE(
        parser.serialize(ChatMessage{{42, "Alice"}, "Hello", kind, {{1, 6}}}));
  // Older roll messages without a die type still decode as chat, but have no
  // animation metadata. Invalid or partial extensions must be rejected.
  const ChatMessage legacy{{42, "Alice"}, "rolled 20 (1D20)", ChatKind::Roll};
  auto packet = parser.serialize(legacy);
  ASSERT_TRUE(packet);
  ASSERT_EQ(parser.parse<ChatMessage>(*packet), legacy);
  ASSERT_TRUE(packet->writeU8(20));
  EXPECT_FALSE(parser.parse<ChatMessage>(*packet));
  for (const auto invalid : {0, 1, 1001, 65535}) {
    auto raw = parser.serialize(legacy);
    ASSERT_TRUE(raw);
    ASSERT_TRUE(raw->writeU16(invalid));
    EXPECT_FALSE(parser.parse<ChatMessage>(*raw));
  }
  auto oldSides = parser.serialize(legacy);
  ASSERT_TRUE(oldSides);
  ASSERT_TRUE(oldSides->writeU16(6));
  const auto oldDecoded = parser.parse<ChatMessage>(*oldSides);
  ASSERT_TRUE(oldDecoded);
  EXPECT_EQ(oldDecoded->dice, (std::vector<DiceTerm>{{1, 6}}));
}

TEST(VttProtocol, RejectsMalformedUtf8AndControlsOnSendAndReceive) {
  net::EventParser parser;
  for (const auto &text : std::vector<std::string>{"\x80",
                                                   "\xff",
                                                   "\xc0\xaf",
                                                   "\xc1\xbf",
                                                   "\xc2",
                                                   "\xc2x",
                                                   "\xe2\x82",
                                                   "\xe2(\xa1",
                                                   "\xe0\x80\xaf",
                                                   "\xed\xa0\x80",
                                                   "\xed\xbf\xbf",
                                                   "\xf0\x90\x80",
                                                   "\xf0\x80\x80\xaf",
                                                   "\xf4\x90\x80\x80",
                                                   "\xf5\x80\x80\x80",
                                                   "\xf8\x88\x80\x80\x80",
                                                   "a\nb",
                                                   "a\rb",
                                                   "a\tb",
                                                   "\x7f",
                                                   "\xc2\x80",
                                                   "\xc2\x9f",
                                                   std::string("a\0b", 3)}) {
    SCOPED_TRACE(testing::PrintToString(text));
    EXPECT_FALSE(parser.serialize(ChatSubmit{text}));
    EXPECT_FALSE(parser.serialize(ChatMessage{{42, "Alice"}, text}));
    // Bypass serialization to verify packets from a remote peer are checked.
    for (const auto type :
         {net::EventType::VTT_CHAT_SUBMIT, net::EventType::VTT_CHAT_MESSAGE}) {
      net::Packet raw(type);
      if (type == net::EventType::VTT_CHAT_MESSAGE) {
        ASSERT_TRUE(raw.writeU64(42));
        ASSERT_TRUE(net::writeField(raw, "Alice", 32));
      }
      ASSERT_TRUE(raw.writeU16(static_cast<uint16_t>(text.size())));
      ASSERT_TRUE(raw.writeBytes(std::span(
          reinterpret_cast<const uint8_t *>(text.data()), text.size())));
      if (type == net::EventType::VTT_CHAT_SUBMIT)
        EXPECT_FALSE(parser.parse<ChatSubmit>(raw));
      else
        EXPECT_FALSE(parser.parse<ChatMessage>(raw));
    }
  }
}

TEST(VttProtocol, CompoundRollMetadataRoundTripsAndRejectsInvalidLists) {
  net::EventParser parser;
  const ChatMessage roll{
      {42, "Alice"}, "rolled 9 (2D4 + 1D6)", ChatKind::Roll, {{2, 4}, {1, 6}}};
  auto encoded = parser.serialize(roll);
  ASSERT_TRUE(encoded);
  EXPECT_EQ(parser.parse<ChatMessage>(*encoded), roll);
  for (const auto &invalid : std::vector<std::vector<DiceTerm>>{
           {{0, 4}}, {{21, 4}}, {{11, 4}, {10, 6}}, {{1, 1}}, {{1, 1001}}}) {
    auto malformed = roll;
    malformed.dice = invalid;
    EXPECT_FALSE(parser.serialize(malformed));
  }
  const ChatMessage legacy{{42, "Alice"}, "rolled 9", ChatKind::Roll};
  auto rawList = [&](uint8_t count) {
    auto packet = parser.serialize(legacy);
    EXPECT_TRUE(packet);
    EXPECT_TRUE(packet->writeU16(0));
    EXPECT_TRUE(packet->writeU8(count));
    return *packet;
  };
  for (const auto count : {0, 21, 255}) {
    auto packet = rawList(count);
    EXPECT_FALSE(parser.parse<ChatMessage>(packet));
  }
  auto truncated = rawList(2);
  ASSERT_TRUE(truncated.writeU8(2));
  ASSERT_TRUE(truncated.writeU16(4)); // Second term is missing.
  EXPECT_FALSE(parser.parse<ChatMessage>(truncated));
  auto overflow = rawList(2);
  ASSERT_TRUE(overflow.writeU8(20));
  ASSERT_TRUE(overflow.writeU16(4));
  ASSERT_TRUE(overflow.writeU8(1));
  ASSERT_TRUE(overflow.writeU16(6));
  EXPECT_FALSE(parser.parse<ChatMessage>(overflow));
  auto badSides = rawList(1);
  ASSERT_TRUE(badSides.writeU8(1));
  ASSERT_TRUE(badSides.writeU16(1));
  EXPECT_FALSE(parser.parse<ChatMessage>(badSides));
}

TEST(VttSession, DmCampaignStartsOfflineAndChatUsesEventQueue) {
  Session dm;
  dm.newCampaign();
  EXPECT_TRUE(dm.inCampaign());
  EXPECT_TRUE(dm.canManageScene());
  EXPECT_EQ(dm.connection(), Connection::Offline);
  EXPECT_EQ(dm.port(), DefaultPort);
  ASSERT_EQ(dm.players().size(), 1);
  EXPECT_EQ(dm.players()[0].name.view(), "DM");
  ASSERT_TRUE(dm.sendChat("  Hello party  "));
  EXPECT_TRUE(dm.chat().empty());
  dm.poll();
  ASSERT_EQ(dm.chat().size(), 1);
  EXPECT_EQ(dm.chat().front().sender.id, 0);
  EXPECT_EQ(dm.chat().front().text.view(), "Hello party");
  EXPECT_FALSE(dm.sendChat("  "));
  for (size_t i = 0; i < MaxChatHistory + 10; ++i) {
    ASSERT_TRUE(dm.sendChat(std::to_string(i)));
    dm.poll();
  }
  EXPECT_EQ(dm.chat().size(), MaxChatHistory);
  EXPECT_EQ(dm.chat().front().text.view(), "10");
  dm.newCampaign();
  EXPECT_TRUE(dm.chat().empty());
}

class VttNetwork : public testing::Test {
protected:
  void SetUp() override { ASSERT_EQ(enet_initialize(), 0); }
  void TearDown() override { enet_deinitialize(); }
  template <class Predicate>
  bool until(std::initializer_list<Session *> sessions, Predicate done) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    do {
      for (auto *session : sessions)
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
  static std::string address(Session &dm) {
    return "127.0.0.1:" + std::to_string(dm.port());
  }
};

TEST(VttSession, CustomDmNameAttributesChatAndRollsWithoutChangingTheHostRole) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign(20912, "  Morgana  "));
  EXPECT_EQ(dm.name(), "Morgana");
  EXPECT_EQ(dm.mode(), Mode::DM);
  EXPECT_EQ(dm.playerId(), 0);
  ASSERT_EQ(dm.players().size(), 1);
  EXPECT_EQ(dm.players().front().name.view(), "Morgana");
  EXPECT_EQ(dm.players().front().color(), DMColor);
  ASSERT_TRUE(dm.sendChat("Welcome!"));
  dm.poll();
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  dm.poll();
  ASSERT_EQ(dm.chat().size(), 2);
  for (const auto &message : dm.chat()) {
    EXPECT_EQ(message.sender.id, 0);
    EXPECT_EQ(message.sender.name.view(), "Morgana");
  }
  EXPECT_EQ(dm.chat().back().kind, ChatKind::Roll);
  EXPECT_FALSE(dm.newCampaign(20913, std::string(33, 'X')));
  EXPECT_EQ(dm.name(), "Morgana");
  EXPECT_EQ(dm.port(), 20912);
  EXPECT_EQ(dm.chat().size(), 2);
  ASSERT_TRUE(dm.newCampaign(20913, " "));
  EXPECT_EQ(dm.name(), "DM");
}

TEST_F(VttNetwork, OnlyTheHostCanKickAnOnlinePlayerAndOthersStayConnected) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  const auto aliceId = alice.playerId();
  const auto bobId = bob.playerId();
  EXPECT_FALSE(alice.kickPlayer(bobId));
  EXPECT_FALSE(dm.kickPlayer(0));
  EXPECT_FALSE(dm.kickPlayer(UINT64_MAX));
  EXPECT_EQ(dm.players().size(), 3);
  ASSERT_TRUE(dm.kickPlayer(aliceId));
  EXPECT_EQ(dm.players().size(), 2);
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.connection() == Connection::Offline &&
           bob.players().size() == 2;
  }));
  EXPECT_NE(alice.error().find("kicked"), std::string::npos);
  EXPECT_FALSE(alice.inCampaign());
  EXPECT_TRUE(alice.players().empty());
  EXPECT_EQ(bob.connection(), Connection::Joined);
  EXPECT_EQ(bob.playerId(), bobId);
  EXPECT_FALSE(dm.kickPlayer(aliceId));
  ASSERT_TRUE(bob.sendChat("Still connected"));
  ASSERT_TRUE(until({&dm, &bob}, [&] { return !chatMessages(dm).empty(); }));
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  EXPECT_NE(alice.playerId(), aliceId); // A kick is not a ban.
}
TEST_F(VttNetwork, CustomDmIdentityReachesClientsAndSurvivesServerRestart) {
  Session dm, alice;
  ASSERT_TRUE(dm.newCampaign(0, "Morgana"));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("mORgAnA", address(dm)));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Offline;
  }));
  EXPECT_NE(alice.error().find("already in use"), std::string::npos);
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.players().size() == 2; }));
  EXPECT_EQ(alice.players().front().id, 0);
  EXPECT_EQ(alice.players().front().name.view(), "Morgana");
  EXPECT_EQ(alice.players().front().color(), DMColor);
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return !alice.recentDice().empty(); }));
  EXPECT_EQ(alice.chat().back().sender.name.view(), "Morgana");
  EXPECT_EQ(alice.chat().back().sender.id, 0);
  ASSERT_TRUE(dm.stopServer());
  EXPECT_EQ(dm.players().front().name.view(), "Morgana");
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.connection() == Connection::Offline;
  }));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.players().size() == 2; }));
  EXPECT_EQ(alice.players().front().name.view(), "Morgana");
}

TEST_F(VttNetwork, Utf8ChatIsPreservedLocallyAndAcrossClients) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.sendChat("Preparação: ação e coração 🎲"));
  dm.poll();
  ASSERT_EQ(dm.chat().size(), 1);
  EXPECT_EQ(dm.chat().front().text.view(), "Preparação: ação e coração 🎲");
  EXPECT_FALSE(dm.sendChat("\xed\xa0\x80"));
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  const std::string playerText = "Olá, vocês! 世界 🎲";
  ASSERT_TRUE(alice.sendChat(playerText));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 2 && bob.chat().size() == 2;
  }));
  EXPECT_EQ(dm.chat().back().text.view(), playerText);
  EXPECT_EQ(alice.chat().back().text.view(), playerText);
  EXPECT_EQ(bob.chat(), alice.chat());
  EXPECT_EQ(bob.chat().back().sender.id, alice.playerId());
  const std::string dmText = "Ótimo! Próxima missão: 日本語 🐉";
  ASSERT_TRUE(dm.sendChat(dmText));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 3 && bob.chat().size() == 3;
  }));
  EXPECT_EQ(alice.chat(), bob.chat());
  EXPECT_EQ(alice.chat().back().text.view(), dmText);
  EXPECT_EQ(alice.chat().back().sender.id, 0);
}

TEST_F(VttNetwork,
       TwoPlayersReceiveRosterAndServerAttributedChatAndDisconnectUpdates) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  EXPECT_EQ(dm.connection(), Connection::Hosting);
  EXPECT_NE(dm.port(), 0);
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  EXPECT_FALSE(alice.inCampaign());
  EXPECT_FALSE(alice.canManageScene());
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return alice.players().size() == 2; }));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  EXPECT_EQ(alice.players(), dm.players());
  EXPECT_EQ(bob.players(), dm.players());
  EXPECT_EQ(dm.players().front().color(), DMColor);
  EXPECT_NE(colorForPlayer(alice.playerId()), DMColor);
  EXPECT_NE(colorForPlayer(bob.playerId()), colorForPlayer(alice.playerId()));
  EXPECT_NE(alice.playerId(), bob.playerId());
  ASSERT_TRUE(alice.sendChat("Hello from Alice"));
  ASSERT_TRUE(bob.sendChat("Hello from Bob"));
  ASSERT_TRUE(dm.sendChat("Welcome"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 3 && bob.chat().size() == 3;
  }));
  EXPECT_EQ(alice.chat(), chatMessages(dm));
  EXPECT_EQ(bob.chat(), chatMessages(dm));
  for (const auto &message : dm.chat()) {
    if (message.text.view() == "Hello from Alice")
      EXPECT_EQ(message.sender.id, alice.playerId());
    if (message.text.view() == "Hello from Bob")
      EXPECT_EQ(message.sender.id, bob.playerId());
  }
  bob.cancelJoin();
  EXPECT_EQ(bob.mode(), Mode::None);
  EXPECT_EQ(bob.connection(), Connection::Offline);
  EXPECT_FALSE(bob.inCampaign());
  EXPECT_TRUE(bob.players().empty());
  EXPECT_TRUE(bob.chat().empty());
  EXPECT_TRUE(bob.recentDice().empty());
  EXPECT_FALSE(bob.sendChat("Logged out"));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return alice.players().size() == 2; }));
  EXPECT_EQ(alice.players(), dm.players());
  EXPECT_EQ(dm.players()[1].name.view(), "Alice");
  EXPECT_EQ(dm.connection(), Connection::Hosting);
  EXPECT_EQ(alice.connection(), Connection::Joined);
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && alice.players().size() == 3;
  }));
  dm.newCampaign(); // Closing the host notifies connected clients.
  ASSERT_TRUE(until({&alice},
                    [&] { return alice.connection() == Connection::Offline; }));
  EXPECT_FALSE(alice.inCampaign());
  EXPECT_TRUE(alice.players().empty());
  EXPECT_FALSE(alice.error().empty());
}

TEST_F(VttNetwork, DuplicateNamesAreRejectedAndCancelAllowsRetry) {
  Session dm, alice, duplicate;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.inCampaign(); }));
  ASSERT_TRUE(duplicate.join("alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &duplicate}, [&] {
    return duplicate.connection() == Connection::Offline;
  }));
  EXPECT_EQ(duplicate.error(), "That name is already in use.");
  EXPECT_EQ(dm.players().size(), 2);
  duplicate.cancelJoin();
  EXPECT_TRUE(duplicate.error().empty());
  ASSERT_TRUE(duplicate.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &duplicate},
                    [&] { return duplicate.players().size() == 3; }));
  EXPECT_EQ(duplicate.players(), dm.players());
}

TEST_F(VttNetwork, InvalidLoginAndNonDmServerStartFail) {
  Session player;
  EXPECT_FALSE(player.startServer());
  EXPECT_FALSE(player.stopServer());
  EXPECT_FALSE(player.join("", "127.0.0.1:20912"));
  EXPECT_FALSE(player.join("DM", "127.0.0.1:20912"));
  EXPECT_FALSE(player.join("Alice", "invalid"));
  EXPECT_FALSE(player.sendChat("hello"));
  EXPECT_FALSE(player.inCampaign());
  ASSERT_TRUE(player.join("Alice", "127.0.0.1:20912"));
  EXPECT_EQ(player.connection(), Connection::Connecting);
  player.cancelJoin();
  player.poll();
  EXPECT_EQ(player.connection(), Connection::Offline);
  EXPECT_EQ(player.mode(), Mode::None);
}

TEST_F(VttNetwork, PortConflictIsReportedAndRepeatedServerStartIsSafe) {
  Session first, second;
  first.newCampaign(0);
  ASSERT_TRUE(first.startServer());
  const auto port = first.port();
  EXPECT_TRUE(first.startServer());
  EXPECT_EQ(first.port(), port);
  second.newCampaign(port);
  EXPECT_FALSE(second.startServer());
  EXPECT_EQ(second.connection(), Connection::Offline);
  EXPECT_FALSE(second.error().empty());
}

TEST_F(VttNetwork, UnauthenticatedChatAndForgedServerEventsAreIgnored) {
  Session dm;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> raw(
      enet_host_create(nullptr, 1, 1, 0, 0), enet_host_destroy);
  ASSERT_NE(raw, nullptr);
  ENetAddress destination{};
  destination.port = dm.port();
  ASSERT_EQ(enet_address_set_host_ip(&destination, "127.0.0.1"), 0);
  auto *peer = enet_host_connect(raw.get(), &destination, 1, 0);
  ASSERT_NE(peer, nullptr);
  bool connected = false;
  ASSERT_TRUE(until({&dm}, [&] {
    ENetEvent event{};
    while (enet_host_service(raw.get(), &event, 0) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT)
        connected = true;
      if (event.type == ENET_EVENT_TYPE_RECEIVE)
        enet_packet_destroy(event.packet);
    }
    return connected;
  }));
  net::EventParser parser;
  ASSERT_TRUE(
      net::sendPacket(peer, *parser.serialize(ChatSubmit{"not logged in"})));
  ASSERT_TRUE(net::sendPacket(
      peer, *parser.serialize(ChatMessage{{0, "DM"}, "forged"})));
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(
      ChatHistorySnapshot{{ChatMessage{{0, "DM"}, "forged history"}}})));
  ASSERT_TRUE(
      net::sendPacket(peer, *parser.serialize(Roster{{{0, "Attacker"}}})));
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(Join{"RealPlayer"})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm}, [&] { return dm.players().size() == 2; }));
  EXPECT_TRUE(chatMessages(dm).empty());
  EXPECT_TRUE(dm.campaignChat().empty());
  EXPECT_EQ(dm.players().back().name.view(), "RealPlayer");
  EXPECT_EQ(dm.players().front().name.view(), "DM");
}

TEST_F(VttNetwork,
       StopServerLogsOutAllPlayersAndCanRestartWithoutClearingCampaign) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  const auto port = dm.port();
  ASSERT_EQ(dm.chat().size(), 1);
  EXPECT_EQ(dm.chat().front().kind, ChatKind::System);
  EXPECT_EQ(dm.chat().front().text.view(),
            "Server listening on port " + std::to_string(port) + ".");
  ASSERT_TRUE(dm.startServer());
  EXPECT_EQ(dm.chat().size(), 1); // No duplicate log when already hosting.
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  ASSERT_TRUE(dm.sendChat("Keep this conversation"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 1 && bob.chat().size() == 1;
  }));
  ASSERT_TRUE(dm.stopServer());
  EXPECT_EQ(dm.mode(), Mode::DM);
  EXPECT_TRUE(dm.inCampaign());
  EXPECT_EQ(dm.connection(), Connection::Offline);
  EXPECT_EQ(dm.port(), port);
  ASSERT_EQ(dm.players().size(), 1);
  EXPECT_EQ(dm.players().front().name.view(), "DM");
  EXPECT_EQ(chatMessages(dm).front().text.view(), "Keep this conversation");
  ASSERT_EQ(dm.chat().size(), 3);
  EXPECT_EQ(dm.chat().back().kind, ChatKind::System);
  EXPECT_EQ(dm.chat().back().text.view(),
            "Server stopped. All players have been disconnected.");
  ASSERT_TRUE(dm.stopServer());
  EXPECT_EQ(dm.chat().size(), 3);
  ASSERT_TRUE(until({&alice, &bob}, [&] {
    return alice.connection() == Connection::Offline &&
           bob.connection() == Connection::Offline;
  }));
  for (const auto *player : {&alice, &bob}) {
    EXPECT_FALSE(player->inCampaign());
    EXPECT_TRUE(player->players().empty());
    EXPECT_EQ(player->playerId(), 0);
    EXPECT_EQ(player->error(),
              "The DM stopped the server. Log in again when it restarts.");
  }
  ASSERT_TRUE(dm.startServer()); // Same UDP port was released.
  EXPECT_EQ(dm.port(), port);
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return alice.players().size() == 2; }));
  EXPECT_EQ(dm.players().size(), 2);
  EXPECT_EQ(dm.chat().size(), 4);
}

TEST_F(VttNetwork, EndingSessionClearsHostDisconnectsPlayersAndReleasesPort) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  const auto port = dm.port();
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return !alice.recentDice().empty() && !bob.recentDice().empty();
  }));
  // End Session uses the existing server-stop notification before clearing
  // the local campaign. Stop Server alone deliberately retains the campaign.
  ASSERT_TRUE(dm.stopServer());
  dm.cancelJoin();
  EXPECT_EQ(dm.mode(), Mode::None);
  EXPECT_EQ(dm.connection(), Connection::Offline);
  EXPECT_FALSE(dm.inCampaign());
  EXPECT_FALSE(dm.campaign());
  EXPECT_TRUE(dm.players().empty());
  EXPECT_TRUE(dm.chat().empty());
  EXPECT_TRUE(dm.recentDice().empty());
  EXPECT_TRUE(dm.scenes().empty());
  EXPECT_FALSE(dm.sendChat("Session ended"));
  ASSERT_TRUE(until({&alice, &bob}, [&] {
    return alice.connection() == Connection::Offline &&
           bob.connection() == Connection::Offline;
  }));
  for (const auto *player : {&alice, &bob}) {
    EXPECT_FALSE(player->inCampaign());
    EXPECT_TRUE(player->players().empty());
    EXPECT_EQ(player->playerId(), 0);
  }
  dm.newCampaign(port);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.inCampaign(); }));
}
