#include "pdf_fixture.hpp"
#include "vtt_session.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

using namespace vtt;

TEST(RollRequestProtocol,
     RoundTripsRequestsAndCancellationAndRejectsMalformedData) {
  net::EventParser parser;
  for (const auto label : {"Initiative", "Percepção", ""}) {
    auto packet = parser.serialize(RollRequest{42, label});
    ASSERT_TRUE(packet);
    auto request = parser.parse<RollRequest>(*packet);
    ASSERT_TRUE(request);
    EXPECT_EQ(request->revision, 42);
    EXPECT_EQ(request->label, label);
    for (size_t size = 0; size < packet->size() - net::Packet::headerSize;
         ++size) {
      net::Packet truncated(net::EventType::VTT_ROLL_REQUEST);
      truncated.writeBytes(
          packet->bytes().subspan(net::Packet::headerSize, size));
      EXPECT_FALSE(parser.parse<RollRequest>(truncated));
    }
    packet->writeU8(0);
    EXPECT_FALSE(parser.parse<RollRequest>(*packet));
  }
  EXPECT_FALSE(parser.serialize(RollRequest{0, "Initiative"}));
  for (const auto label :
       {std::string(65, 'a'), std::string("Bad\nLabel"), std::string("\xff")})
    EXPECT_FALSE(parser.serialize(RollRequest{1, label}));
  net::Packet invalid(net::EventType::VTT_ROLL_REQUEST);
  invalid.writeU64(1);
  invalid.writeU8(2);
  EXPECT_FALSE(parser.parse<RollRequest>(invalid));
  // A player-supplied request is never registered in the server's event list.
  net::EventManager<4, Join, ChatSubmit> server;
  auto forged = parser.serialize(RollRequest{999, "Initiative"});
  ASSERT_TRUE(forged);
  EXPECT_EQ(server.route(*forged, 1), net::RouteResult::unsupportedType);
}

TEST(RollRequestOptions,
     IncludesAttributesFromEverySheetWithoutDuplicateBuiltins) {
  PlayersData data;
  data.sheets = {
      {1,
       "A",
       "library/a.pdf",
       {{1, "Strength", "10"}, {2, "perception", "0"}}},
      {2, "B", "library/b.pdf", {{1, "Strength", "8"}, {2, "Arcana", "0"}}}};
  EXPECT_EQ(rollRequestOptions(data),
            (std::vector<std::string>{"Initiative", "Perception", "Strength",
                                      "Arcana"}));
}

class RollRequestSessionTest : public testing::Test {
protected:
  std::filesystem::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = std::filesystem::temp_directory_path() /
           ("duskvtt-roll-request-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(root));
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root, error);
    enet_deinitialize();
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
      for (auto *session : sessions)
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
};

TEST_F(RollRequestSessionTest,
       TargetsPlayersCancelsInOrderAndClearsOnDisconnect) {
  Session dm, alice, bob, late;
  ASSERT_TRUE(dm.newCampaign("Roll Requests", 0, root));
  writePdfFixture(root / "sheet.pdf");
  const auto pdf = dm.importPdf(root / "sheet.pdf");
  ASSERT_TRUE(pdf);
  ASSERT_TRUE(dm.saveCharacterSheet({0, "Hero", *pdf, {{1, "Arcana", "0"}}}));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.inCampaign() && bob.inCampaign() && dm.players().size() == 3;
  }));
  const std::array selected{alice.playerId()};
  const std::array everyone{alice.playerId(), bob.playerId()};
  EXPECT_FALSE(alice.requestRoll("Initiative", everyone));
  EXPECT_FALSE(alice.cancelRollRequests());
  EXPECT_FALSE(dm.requestRoll("Not configured", selected));
  EXPECT_FALSE(dm.requestRoll("Initiative", {}));
  EXPECT_FALSE(dm.requestRoll("Initiative", std::array<uint64_t, 1>{0}));
  EXPECT_FALSE(dm.requestRoll("Initiative", std::array<uint64_t, 1>{99999}));
  ASSERT_TRUE(dm.requestRoll("Arcana", selected));
  ASSERT_TRUE(until({&dm, &alice, &bob},
                    [&] { return alice.rollRequest().label == "Arcana"; }));
  EXPECT_TRUE(bob.rollRequest().label.empty());
  EXPECT_TRUE(dm.rollRequest().label.empty());
  // Rapid request/cancel/replacement must leave the most recent request
  // visible.
  ASSERT_TRUE(dm.requestRoll("Perception", everyone));
  ASSERT_TRUE(dm.cancelRollRequests());
  ASSERT_TRUE(dm.requestRoll("Initiative", everyone));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.rollRequest().label == "Initiative" &&
           bob.rollRequest().label == "Initiative";
  }));
  ASSERT_TRUE(late.join("Charlie", address, root));
  ASSERT_TRUE(
      until({&dm, &alice, &bob, &late}, [&] { return late.inCampaign(); }));
  EXPECT_TRUE(late.rollRequest().label.empty());
  ASSERT_TRUE(dm.cancelRollRequests());
  ASSERT_TRUE(until({&dm, &alice, &bob, &late}, [&] {
    return alice.rollRequest().label.empty() && bob.rollRequest().label.empty();
  }));
  ASSERT_TRUE(dm.requestRoll("Perception", selected));
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return !alice.rollRequest().label.empty(); }));
  alice.cancelJoin();
  EXPECT_TRUE(alice.rollRequest().label.empty());
  EXPECT_EQ(alice.rollRequest().revision, 0);
  ASSERT_TRUE(
      until({&dm, &bob, &late}, [&] { return dm.players().size() == 3; }));
  EXPECT_FALSE(dm.requestRoll("Initiative", selected));
}
