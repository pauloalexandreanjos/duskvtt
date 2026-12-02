#include "chat_commands.hpp"
#include "dice_selection.hpp"
#include "vtt_session.hpp"

#include <gtest/gtest.h>
#include <memory>
#include <sstream>
#include <thread>

using namespace vtt;
using namespace std::chrono_literals;

static void expectRoll(std::string_view text, unsigned count, unsigned sides) {
  ASSERT_TRUE(net::validField(text, 256, net::TextEncoding::Utf8));
  std::istringstream stream{std::string(text)};
  std::string verb;
  unsigned parsedCount, parsedSides, total;
  char d, open, close;
  ASSERT_TRUE(bool(stream >> verb >> total >> open >> parsedCount >> d >>
                   parsedSides >> close));
  EXPECT_EQ(verb, "rolled");
  EXPECT_GE(total, count);
  EXPECT_LE(total, count * sides);
  EXPECT_EQ(open, '(');
  EXPECT_EQ(parsedCount, count);
  EXPECT_EQ(d, 'D');
  EXPECT_EQ(parsedSides, sides);
  EXPECT_EQ(close, ')');
  stream >> std::ws;
  EXPECT_TRUE(stream.eof());
}

TEST(DiceSelection, CountsAreIndependentAndClampedAndClearDisablesRolling) {
  DiceSelection selection;
  EXPECT_TRUE(selection.empty());
  EXPECT_TRUE(selection.commands().empty());
  EXPECT_FALSE(selection.adjust(AnimatedDiceSides.size(), 1));
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i) {
    EXPECT_FALSE(selection.adjust(i, -1));
    for (unsigned count = 1; count <= DiceSelection::MaxPerDie; ++count) {
      EXPECT_TRUE(selection.adjust(i, 1));
      EXPECT_EQ(selection.counts()[i], count);
    }
    EXPECT_FALSE(selection.adjust(i, 1));
    for (size_t other = i + 1; other < AnimatedDiceSides.size(); ++other)
      EXPECT_EQ(selection.counts()[other], 0);
    EXPECT_TRUE(selection.adjust(i, -1));
    EXPECT_EQ(selection.counts()[i], 19);
  }
  EXPECT_FALSE(selection.empty());
  selection.clear();
  EXPECT_TRUE(selection.empty());
  EXPECT_TRUE(selection.commands().empty());
}

TEST(DiceSelection, CompoundSelectionsSplitAtTheExistingCommandLimit) {
  DiceSelection selection;
  selection.adjust(0, 2);
  selection.adjust(1, 3);
  EXPECT_EQ(selection.commands(), (std::vector<std::string>{"/roll 2d4 + 3d6"}));
  selection.clear();
  selection.adjust(0, 15);
  selection.adjust(1, 15);
  EXPECT_EQ(selection.commands(), (std::vector<std::string>{
      "/roll 15d4 + 5d6", "/roll 10d6"}));
  selection.clear();
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i)
    selection.adjust(i, 20);
  ChatCommands commands(42);
  const auto batches = selection.commands();
  ASSERT_EQ(batches.size(), AnimatedDiceSides.size());
  for (size_t i = 0; i < batches.size(); ++i) {
    const auto result = commands.execute(batches[i]);
    ASSERT_TRUE(result.success) << batches[i];
    ASSERT_EQ(result.dice.size(), 1);
    EXPECT_EQ(result.dice[0].sides, AnimatedDiceSides[i]);
    EXPECT_EQ(result.dice[0].count, 20);
    EXPECT_TRUE(validDiceResults(result.dice, result.results));
  }
}

TEST(ChatCommands, OrdinaryUtf8MessagesPassThrough) {
  ChatCommands commands(42);
  for (const auto text :
       {"Olá, aventura! 🎲", "Meet by the tavern/shop", "1d20"}) {
    EXPECT_FALSE(ChatCommands::validate(text));
    const auto result = commands.execute(text);
    EXPECT_TRUE(result.success);
    EXPECT_TRUE(result.dice.empty());
    EXPECT_EQ(result.text, text);
  }
}

TEST(ChatCommands, DiceSyntaxLimitsAndUnknownCommandsHaveActionableErrors) {
  ChatCommands commands(42);
  for (const auto valid :
       {"/roll 1d20", " /roll  2D6  ", "/roll 20d1000", "/roll 1d2"})
    EXPECT_FALSE(ChatCommands::validate(valid)) << valid;
  for (const auto invalid : {"/roll",
                             "/roll ",
                             "/roll d20",
                             "/roll 0d20",
                             "/roll -1d20",
                             "/roll +1d20",
                             "/roll 21d6",
                             "/roll 1d0",
                             "/roll 1d1",
                             "/roll 1d1001",
                             "/roll 1d-20",
                             "/roll 1d+20",
                             "/roll 1.5d20",
                             "/roll 1d20.5",
                             "/roll 1 d20",
                             "/roll 1d 20",
                             "/roll 1dd20",
                             "/roll 1d20+5",
                             "/roll 1d20 extra",
                             "/roll 1d20 = 20",
                             "/roll 9999999999999999999999d20",
                             "/roll 1d99999999999999999999"}) {
    SCOPED_TRACE(invalid);
    const auto error = ChatCommands::validate(invalid);
    ASSERT_TRUE(error);
    EXPECT_NE(error->find("Usage: /roll NdM"), std::string::npos);
    const auto result = commands.execute(invalid);
    EXPECT_FALSE(result.success);
    EXPECT_EQ(result.text, *error);
  }
  for (const auto unknown : {"/dance", "/rolling 1d20", "/"}) {
    const auto error = ChatCommands::validate(unknown);
    ASSERT_TRUE(error);
    EXPECT_NE(error->find("Unknown chat command"), std::string::npos);
    EXPECT_NE(error->find("/roll"), std::string::npos);
    EXPECT_FALSE(commands.execute(unknown).success);
  }
}

TEST(ChatCommands, RollTotalsStayInRangeAndFitChatCapacity) {
  ChatCommands commands(42);
  for (int i = 0; i < 32; ++i) {
    auto single = commands.execute("/roll 1d20");
    ASSERT_TRUE(single.success);
    EXPECT_EQ(single.dice, (std::vector<DiceTerm>{{1, 20}}));
    expectRoll(single.text, 1, 20);
    auto multiple = commands.execute("/roll 2D6");
    ASSERT_TRUE(multiple.success);
    EXPECT_EQ(multiple.dice, (std::vector<DiceTerm>{{2, 6}}));
    expectRoll(multiple.text, 2, 6);
    auto maximum = commands.execute("/roll 20d1000");
    ASSERT_TRUE(maximum.success);
    EXPECT_EQ(maximum.dice, (std::vector<DiceTerm>{{20, 1000}}));
    expectRoll(maximum.text, 20, 1000);
  }
}

TEST(ChatCommands, CompoundRollAddsEveryGroupAndPreservesExpressionAndCounts) {
  ChatCommands combined(42), separate(42);
  const auto result = combined.execute(" /roll  2D4+ 1d6  ");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(result.dice, (std::vector<DiceTerm>{{2, 4}, {1, 6}}));
  const auto first = separate.execute("/roll 2d4");
  const auto second = separate.execute("/roll 1d6");
  const auto sum =
      std::stoul(first.text.substr(7)) + std::stoul(second.text.substr(7));
  EXPECT_EQ(result.text, "rolled " + std::to_string(sum) + " (2D4 + 1D6)");
  EXPECT_GE(sum, 3);
  EXPECT_LE(sum, 14);
  EXPECT_FALSE(ChatCommands::validate("/roll 1d6 + 1d4"));
  const auto repeated = combined.execute("/roll 1d4+2d4+1d100");
  ASSERT_TRUE(repeated.success);
  EXPECT_EQ(repeated.dice, (std::vector<DiceTerm>{{1, 4}, {2, 4}, {1, 100}}));
  EXPECT_NE(repeated.text.find(" (1D4 + 2D4 + 1D100)"), std::string::npos);
}

TEST(ChatCommands, CompoundRollRejectsMissingTermsAndLimitsTotalDice) {
  ChatCommands commands(42);
  for (const auto invalid :
       {"/roll +1d6", "/roll 1d6+", "/roll 1d6 + ", "/roll 1d6++1d4",
        "/roll 1d6 + + 1d4", "/roll 1d6+-1d4", "/roll 1d6+0d4", "/roll 1d6+1d1",
        "/roll 1d6+1d1001", "/roll 20d4+1d6", "/roll 11d4+10d6",
        "/roll 1d6+99999999999999999d4", "/roll 1d6+2", "/roll 1d6+1d4*2",
        "/roll 1d6-1d4"}) {
    SCOPED_TRACE(invalid);
    EXPECT_TRUE(ChatCommands::validate(invalid));
    const auto result = commands.execute(invalid);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(result.dice.empty());
  }
  std::string maximum = "/roll 1d1000";
  for (unsigned i = 1; i < MaxRollDice; ++i)
    maximum += " + 1d1000";
  const auto result = commands.execute(maximum);
  ASSERT_TRUE(result.success);
  EXPECT_EQ(result.dice.size(), MaxRollDice);
  EXPECT_TRUE(net::validField(result.text, 256, net::TextEncoding::Utf8));
  EXPECT_FALSE(commands.execute(maximum + " + 1d4").success);
  EXPECT_TRUE(commands.execute("/roll 19d4+1d6").success);
}

TEST(ChatCommands,
     OfflineDmRollsUseTheEventQueueAndInvalidCommandsKeepHistory) {
  Session dm;
  dm.newCampaign();
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  EXPECT_TRUE(dm.chat().empty());
  dm.poll();
  ASSERT_EQ(dm.chat().size(), 1);
  EXPECT_EQ(dm.chat().back().sender.id, 0);
  EXPECT_EQ(dm.chat().back().sender.name.view(), "DM");
  EXPECT_EQ(dm.chat().back().kind, ChatKind::Roll);
  expectRoll(dm.chat().back().text.view(), 1, 20);
  EXPECT_FALSE(dm.sendChat("/roll 0d20"));
  EXPECT_NE(dm.error().find("Usage: /roll"), std::string::npos);
  EXPECT_FALSE(dm.sendChat("/unknown"));
  EXPECT_NE(dm.error().find("Unknown chat command"), std::string::npos);
  dm.poll();
  EXPECT_EQ(dm.chat().size(), 1);
  ASSERT_TRUE(dm.sendChat("Olá, próximo turno!"));
  EXPECT_TRUE(dm.error().empty());
  dm.poll();
  ASSERT_EQ(dm.chat().size(), 2);
  EXPECT_EQ(dm.chat().back().text.view(), "Olá, próximo turno!");
}

TEST(ChatCommands, RollNotificationsAreIndependentOfBoundedAndClearedHistory) {
  Session dm;
  dm.newCampaign();
  for (size_t i = 0; i < MaxChatHistory; ++i) {
    ASSERT_TRUE(dm.sendChat("A normal message"));
    dm.poll();
  }
  EXPECT_EQ(dm.rollCount(), 0);
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 1);
  EXPECT_EQ(dm.chat().size(), MaxChatHistory);
  ASSERT_TRUE(dm.sendChat("Alice rolled 20 (1D20)"));
  EXPECT_FALSE(dm.sendChat("/roll 0d20"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 1);
  ASSERT_TRUE(dm.sendChat("/roll 2d6"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 2);
  dm.newCampaign();
  EXPECT_TRUE(dm.chat().empty());
  EXPECT_EQ(dm.rollCount(), 2);
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 3);
}

TEST(ChatCommands, AnimationCountersSelectEachDieWithoutD20Fallback) {
  Session dm;
  dm.newCampaign();
  for (const auto sides : AnimatedDiceSides) {
    const auto result =
        ChatCommands(42).execute("/roll 2d" + std::to_string(sides));
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.dice, (std::vector<DiceTerm>{{2, sides}}));
    ASSERT_TRUE(dm.sendChat("/roll 2d" + std::to_string(sides)));
  }
  EXPECT_EQ(dm.rollCount(), 0);
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 6);
  ASSERT_EQ(dm.chat().size(), 6);
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i) {
    EXPECT_EQ(animatedDiceIndex(AnimatedDiceSides[i]), i);
    EXPECT_EQ(dm.rollCount(AnimatedDiceSides[i]), 2);
    EXPECT_EQ(dm.chat()[i].dice,
              (std::vector<DiceTerm>{{2, AnimatedDiceSides[i]}}));
  }
  EXPECT_FALSE(animatedDiceIndex(100));
  ASSERT_TRUE(dm.sendChat("/roll 1d100"));
  ASSERT_TRUE(dm.sendChat("rolled 20 (1D20)"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(), 7);
  EXPECT_EQ(dm.rollCount(100), 0);
  EXPECT_EQ(dm.rollCount(20), 2);
  dm.newCampaign();
  ASSERT_TRUE(dm.sendChat("/roll 1d6"));
  dm.poll();
  EXPECT_EQ(dm.rollCount(6), 3);
  EXPECT_EQ(dm.rollCount(20), 2);
}

class ChatCommandNetwork : public testing::Test {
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
  static std::string address(const Session &dm) {
    return "127.0.0.1:" + std::to_string(dm.port());
  }
};

TEST_F(ChatCommandNetwork, FullDiceBarSelectionReachesEveryClientWithoutDrops) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  DiceSelection selection;
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i)
    selection.adjust(i, 20);
  for (const auto &command : selection.commands())
    ASSERT_TRUE(alice.sendChat(command));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.recentDice().size() == 120 && bob.recentDice().size() == 120;
  }));
  std::deque<ChatEntry> hostRolls;
  for (const auto &message : dm.chat())
    if (message.kind == ChatKind::Roll) hostRolls.push_back(message);
  EXPECT_EQ(alice.chat(), hostRolls);
  EXPECT_EQ(bob.chat(), hostRolls);
  for (const auto *session : {&dm, &alice, &bob}) {
    EXPECT_EQ(session->recentDice().size(), 120);
    EXPECT_EQ(session->dieSequence(), 120);
    for (const auto sides : AnimatedDiceSides) {
      EXPECT_EQ(session->rollCount(sides), 20);
      EXPECT_EQ(std::count_if(session->recentDice().begin(),
                             session->recentDice().end(),
                             [=](const auto &die) { return die.sides == sides; }), 20);
    }
    for (const auto &message : session->chat()) {
      if (message.kind != ChatKind::Roll) continue;
      EXPECT_EQ(message.sender.name.view(), "Alice");
      EXPECT_TRUE(validDiceResults(message.dice, message.results));
    }
  }
}

TEST_F(ChatCommandNetwork,
       HostRollsOnceAndSharesAttributedResultsWithEveryone) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  ASSERT_TRUE(alice.sendChat("/roll 1d20"));
  EXPECT_TRUE(alice.chat().empty()); // No speculative result on the client.
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 1 && bob.chat().size() == 1;
  }));
  EXPECT_EQ(alice.chat(), bob.chat());
  EXPECT_EQ(alice.chat().back(), dm.chat().back());
  EXPECT_EQ(bob.chat().back().sender.id, alice.playerId());
  EXPECT_EQ(bob.chat().back().sender.name.view(), "Alice");
  EXPECT_EQ(bob.chat().back().kind, ChatKind::Roll);
  EXPECT_EQ(dm.rollCount(), 1);
  EXPECT_EQ(alice.rollCount(), 1);
  EXPECT_EQ(bob.rollCount(), 1);
  expectRoll(bob.chat().back().text.view(), 1, 20);
  ASSERT_TRUE(dm.sendChat("/roll 2d6"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 2 && bob.chat().size() == 2;
  }));
  EXPECT_EQ(alice.chat(), bob.chat());
  EXPECT_EQ(alice.chat().back(), dm.chat().back());
  EXPECT_EQ(bob.chat().back().sender.name.view(), "DM");
  EXPECT_EQ(bob.chat().back().kind, ChatKind::Roll);
  expectRoll(bob.chat().back().text.view(), 2, 6);
  EXPECT_FALSE(alice.sendChat("/roll 0d20"));
  EXPECT_TRUE(alice.inCampaign());
  EXPECT_EQ(alice.chat().size(), 2);
}

TEST_F(ChatCommandNetwork,
       HostRejectsInvalidRemoteCommandsPrivatelyWithoutLogout) {
  Session dm, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> raw(
      enet_host_create(nullptr, 1, 1, 0, 0), enet_host_destroy);
  ASSERT_NE(raw, nullptr);
  ENetAddress destination{};
  destination.port = dm.port();
  ASSERT_EQ(enet_address_set_host_ip(&destination, "127.0.0.1"), 0);
  auto *peer = enet_host_connect(raw.get(), &destination, 1, 0);
  ASSERT_NE(peer, nullptr);
  bool connected = false;
  net::EventParser parser;
  std::vector<ChatMessage> received;
  auto pump = [&] {
    ENetEvent event{};
    while (enet_host_service(raw.get(), &event, 0) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT)
        connected = true;
      if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        auto packet =
            net::Packet::view({event.packet->data, event.packet->dataLength});
        if (packet) {
          if (auto message = parser.parse<ChatMessage>(*packet))
            received.push_back(*message);
        }
        enet_packet_destroy(event.packet);
      }
    }
  };
  ASSERT_TRUE(until({&dm, &bob}, [&] {
    pump();
    return connected;
  }));
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(Join{"RawPlayer"})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm, &bob}, [&] {
    pump();
    return dm.players().size() == 3 && bob.players().size() == 3;
  }));
  for (const auto invalid : {"/roll 0d20", "/roll 1d20 = 20", "/dance"})
    ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(ChatSubmit{invalid})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm, &bob}, [&] {
    pump();
    return received.size() == 3;
  }));
  for (const auto &message : received) {
    EXPECT_EQ(message.sender.name.view(), "Server");
    EXPECT_EQ(message.kind, ChatKind::System);
  }
  EXPECT_NE(received[0].text.view().find("Usage: /roll"),
            std::string_view::npos);
  EXPECT_NE(received[1].text.view().find("Usage: /roll"),
            std::string_view::npos);
  EXPECT_NE(received[2].text.view().find("Unknown chat command"),
            std::string_view::npos);
  EXPECT_TRUE(bob.chat().empty());
  EXPECT_EQ(dm.chat().size(), 1); // Only its local server-start log.
  EXPECT_EQ(dm.players().size(), 3);
  ASSERT_TRUE(
      net::sendPacket(peer, *parser.serialize(ChatSubmit{"/roll 1d20"})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm, &bob}, [&] {
    pump();
    return received.size() == 4 && bob.chat().size() == 1;
  }));
  EXPECT_EQ(bob.chat().back().text.view(), received.back().text.view());
  EXPECT_EQ(bob.chat().back().sender.name.view(), "RawPlayer");
  EXPECT_EQ(bob.chat().back().kind, ChatKind::Roll);
  expectRoll(bob.chat().back().text.view(), 1, 20);

  // A client cannot submit a server-to-client kind. Even an identical copy of
  // a genuine roll's text must remain ordinary chat when submitted as text.
  const std::string imitation(bob.chat().back().text.view());
  for (const auto kind : {ChatKind::System, ChatKind::Roll})
    ASSERT_TRUE(net::sendPacket(
        peer, *parser.serialize(ChatMessage{
                  {0, "DM"},
                  "rolled 20 (1D20)",
                  kind,
                  kind == ChatKind::Roll ? std::vector<DiceTerm>{{2, 4}, {1, 6}}
                                         : std::vector<DiceTerm>{}})));
  ASSERT_TRUE(net::sendPacket(peer, *parser.serialize(ChatSubmit{imitation})));
  enet_host_flush(raw.get());
  ASSERT_TRUE(until({&dm, &bob}, [&] {
    pump();
    return received.size() == 5 && bob.chat().size() == 2;
  }));
  EXPECT_EQ(dm.chat().size(), 3);
  EXPECT_EQ(bob.chat().back().text.view(), imitation);
  EXPECT_EQ(bob.chat().back().kind, ChatKind::Player);
  EXPECT_EQ(dm.rollCount(), 1);
  EXPECT_EQ(bob.rollCount(), 1);
  EXPECT_EQ(bob.rollCount(20), 1);
  EXPECT_EQ(bob.rollCount(4), 0);
  EXPECT_EQ(bob.rollCount(6), 0);
  EXPECT_EQ(bob.chat().back().sender.name.view(), "RawPlayer");
}

TEST_F(ChatCommandNetwork, MixedRollBurstKeepsEachDieTypeOnAllClients) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  for (const auto sides : AnimatedDiceSides)
    ASSERT_TRUE(alice.sendChat("/roll 1d" + std::to_string(sides)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 6 && bob.chat().size() == 6;
  }));
  EXPECT_EQ(alice.chat(), bob.chat());
  for (size_t i = 0; i < AnimatedDiceSides.size(); ++i) {
    const auto sides = AnimatedDiceSides[i];
    EXPECT_EQ(alice.chat()[i].dice, (std::vector<DiceTerm>{{1, sides}}));
    EXPECT_EQ(alice.chat()[i].kind, ChatKind::Roll);
    EXPECT_EQ(alice.rollCount(sides), 1);
    EXPECT_EQ(bob.rollCount(sides), 1);
    EXPECT_EQ(dm.rollCount(sides), 1);
  }
  ASSERT_TRUE(bob.sendChat("/roll 2d6"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.rollCount(6) == 3 && bob.rollCount(6) == 3;
  }));
  EXPECT_EQ(alice.chat().back().dice, (std::vector<DiceTerm>{{2, 6}}));
  EXPECT_EQ(dm.rollCount(20), 1);
  EXPECT_EQ(alice.rollCount(20), 1);
  EXPECT_EQ(bob.rollCount(20), 1);
}

TEST_F(ChatCommandNetwork, CompoundRollAnimatesEveryDieOnAllClients) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(alice.join("Alice", address(dm)));
  ASSERT_TRUE(bob.join("Bob", address(dm)));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.players().size() == 3 && bob.players().size() == 3;
  }));
  ASSERT_TRUE(alice.sendChat("/roll 2d4 + 1d6"));
  EXPECT_EQ(alice.rollCount(4), 0);
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 1 && bob.chat().size() == 1;
  }));
  EXPECT_EQ(alice.chat(), bob.chat());
  EXPECT_EQ(alice.chat().back(), dm.chat().back());
  EXPECT_EQ(alice.chat().back().dice, (std::vector<DiceTerm>{{2, 4}, {1, 6}}));
  ASSERT_EQ(alice.recentDice().size(), 3);
  EXPECT_EQ(alice.recentDice(), bob.recentDice());
  EXPECT_EQ(alice.recentDice(), dm.recentDice());
  for (size_t i = 0; i < 3; ++i)
    EXPECT_EQ(alice.recentDice()[i].value, alice.chat().back().results[i]);
  EXPECT_EQ(alice.chat().back().sender.id, alice.playerId());
  for (const auto *session : {&dm, &alice, &bob}) {
    EXPECT_EQ(session->rollCount(), 1);
    EXPECT_EQ(session->rollCount(4), 2);
    EXPECT_EQ(session->rollCount(6), 1);
    EXPECT_EQ(session->rollCount(20), 0);
  }
  ASSERT_TRUE(dm.sendChat("/roll 1d4 + 2d4 + 1d100"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.chat().size() == 2 && bob.chat().size() == 2;
  }));
  for (const auto *session : {&dm, &alice, &bob}) {
    EXPECT_EQ(session->rollCount(4), 5);
    EXPECT_EQ(session->rollCount(6), 1);
    EXPECT_EQ(session->rollCount(100), 0);
  }
  EXPECT_FALSE(alice.sendChat("/roll 20d4 + 1d6"));
  EXPECT_TRUE(alice.inCampaign());
  EXPECT_EQ(alice.chat().size(), 2);
}

TEST(ChatCommands, IndividualValuesFollowExpressionOrderAndSumToTheReportedTotal) {
  ChatCommands combined(123), separate(123);
  const auto result = combined.execute("/roll 2d4 + 1d100 + 2d20");
  const auto d4 = separate.execute("/roll 2d4");
  const auto d100 = separate.execute("/roll 1d100");
  const auto d20 = separate.execute("/roll 2d20");
  auto expected = d4.results;
  expected.insert(expected.end(), d100.results.begin(), d100.results.end());
  expected.insert(expected.end(), d20.results.begin(), d20.results.end());
  EXPECT_EQ(result.results, expected);
  ASSERT_TRUE(validDiceResults(result.dice, result.results));
  unsigned total = 0;
  for (const auto value : result.results)
    total += value;
  EXPECT_EQ(std::stoul(result.text.substr(7)), total);
  EXPECT_TRUE(combined.execute("ordinary message").results.empty());
}

TEST(ChatCommands, RollValueCodecRejectsIncorrectCountRangeAndTruncation) {
  net::EventParser parser;
  ChatMessage message{{0, "DM"}, "rolled 25 (2D4 + 1D20)", ChatKind::Roll,
                      {{2, 4}, {1, 20}}, {1, 4, 20}};
  auto packet = parser.serialize(message);
  ASSERT_TRUE(packet);
  auto decoded = parser.parse<ChatMessage>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(*decoded, message);
  for (const auto &values : std::vector<std::vector<uint16_t>>{
           {1}, {1, 4}, {1, 4, 20, 1}, {0, 4, 20}, {5, 4, 20}, {1, 4, 21}}) {
    auto invalid = message;
    invalid.results = values;
    EXPECT_FALSE(parser.serialize(invalid));
  }
  auto invalid = message;
  invalid.kind = ChatKind::Player;
  EXPECT_FALSE(parser.serialize(invalid));
  invalid = message;
  invalid.dice.clear();
  EXPECT_FALSE(parser.serialize(invalid));
  auto legacy = message;
  legacy.results.clear();
  auto legacyPacket = parser.serialize(legacy);
  ASSERT_TRUE(legacyPacket);
  auto legacyDecoded = parser.parse<ChatMessage>(*legacyPacket);
  ASSERT_TRUE(legacyDecoded);
  EXPECT_EQ(*legacyDecoded, legacy);
  // Supply a well-framed packet with an incomplete value list to exercise
  // decoder validation independently of serializer validation.
  net::Packet truncated(net::EventType::VTT_CHAT_MESSAGE);
  ASSERT_TRUE(net::EventCodec<ChatMessage>::serialize(truncated, legacy));
  ASSERT_TRUE(truncated.writeU8(3));
  ASSERT_TRUE(truncated.writeU16(1));
  EXPECT_FALSE(parser.parse<ChatMessage>(truncated));
}

TEST(ChatCommands, ValueNotificationsStayBoundedAndKeepUnsupportedDiceAligned) {
  Session dm;
  dm.newCampaign();
  ASSERT_TRUE(dm.sendChat("/roll 1d100 + 2d4 + 1d20"));
  dm.poll();
  const auto &values = dm.chat().back().results;
  ASSERT_EQ(values.size(), 4);
  ASSERT_EQ(dm.recentDice().size(), 3);
  EXPECT_EQ(dm.recentDice()[0].value, values[1]);
  EXPECT_EQ(dm.recentDice()[0].sides, 4);
  EXPECT_EQ(dm.recentDice()[1].value, values[2]);
  EXPECT_EQ(dm.recentDice()[2].value, values[3]);
  EXPECT_EQ(dm.recentDice()[2].sides, 20);
  constexpr unsigned batches = MaxRecentDice / MaxRollDice + 1;
  for (unsigned i = 0; i < batches; ++i) {
    ASSERT_TRUE(dm.sendChat("/roll 20d6"));
    dm.poll();
  }
  ASSERT_EQ(dm.recentDice().size(), MaxRecentDice);
  EXPECT_EQ(dm.dieSequence(), 3 + batches * MaxRollDice);
  uint64_t previous = dm.recentDice().front().sequence - 1;
  for (const auto &die : dm.recentDice()) {
    EXPECT_EQ(die.sequence, ++previous);
    EXPECT_EQ(die.sides, 6);
    EXPECT_GE(die.value, 1);
    EXPECT_LE(die.value, 6);
  }
  const auto sequence = dm.dieSequence();
  ASSERT_TRUE(dm.sendChat("DM rolled 20 (1D20)"));
  dm.poll();
  EXPECT_EQ(dm.dieSequence(), sequence);
  dm.newCampaign();
  EXPECT_TRUE(dm.recentDice().empty());
  ASSERT_TRUE(dm.sendChat("/roll 1d20"));
  dm.poll();
  EXPECT_GT(dm.recentDice().front().sequence, sequence);
}
