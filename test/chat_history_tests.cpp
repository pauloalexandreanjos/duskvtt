#include "chat_history.hpp"
#include "vtt_session.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

using namespace vtt;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

class ChatHistoryTest : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-chat-history-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(root, ec);
    enet_deinitialize();
  }
  static std::string read(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
  static void write(const fs::path &path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(out);
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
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
};

TEST_F(ChatHistoryTest,
       KeepsNewestThousandAndSnapshotsTheLatestHundredInOrder) {
  CampaignChatHistory history;
  std::string error;
  ASSERT_TRUE(history.open({"Campaign", root}, error));
  for (size_t i = 0; i < MaxCampaignChatHistory + 5; ++i)
    ASSERT_TRUE(history.append({{42, "Alice"}, std::to_string(i)}, error));
  ASSERT_EQ(history.messages().size(), 1000);
  EXPECT_EQ(history.messages().front().text.view(), "5");
  EXPECT_EQ(history.messages().back().text.view(), "1004");
  CampaignChatHistory reopened;
  ASSERT_TRUE(reopened.open({"Campaign", root}, error));
  EXPECT_EQ(reopened.messages(), history.messages());
  const auto snapshot = history.snapshot();
  ASSERT_EQ(snapshot.messages.size(), 100);
  for (size_t i = 0; i < snapshot.messages.size(); ++i) {
    EXPECT_EQ(snapshot.messages[i].text.view(), std::to_string(905 + i));
    EXPECT_EQ(snapshot.messages[i].sender.color(), colorForPlayer(42));
  }
  EXPECT_FALSE(history.append({{42, "Alice"}, ""}, error));
  EXPECT_EQ(history.messages().size(), 1000);
  history.clear();
  EXPECT_TRUE(history.messages().empty());
  EXPECT_TRUE(history.snapshot().messages.empty());
}

TEST_F(ChatHistoryTest,
       PersistsUtf8AuthorsDiceAndResultsAndSupportsMissingHistory) {
  CampaignChatHistory history;
  std::string error;
  ASSERT_TRUE(history.open({"Campaign", root}, error));
  EXPECT_TRUE(history.messages().empty());
  EXPECT_FALSE(fs::exists(root / "chat-history.bin"));
  const ChatMessage plain{{42, "Alice"}, "Olá, ação 🎲: \"quoted\" \\"};
  const ChatMessage roll{
      {0, "DM"}, "rolled 9 (2D6)", ChatKind::Roll, {{2, 6}}, {3, 6}};
  ASSERT_TRUE(history.append(plain, error)) << error;
  ASSERT_TRUE(history.append(roll, error)) << error;
  CampaignChatHistory reopened;
  ASSERT_TRUE(reopened.open({"Campaign", root}, error)) << error;
  ASSERT_EQ(reopened.messages().size(), 2);
  EXPECT_EQ(reopened.messages()[0], plain);
  EXPECT_EQ(reopened.messages()[1], roll);
  EXPECT_EQ(reopened.messages()[0].sender.color(), plain.sender.color());
  EXPECT_EQ(
      std::distance(fs::directory_iterator(root), fs::directory_iterator()), 1);
}

TEST_F(ChatHistoryTest, RejectsCorruptArchivesAtomicallyAndDoesNotFollowLinks) {
  CampaignChatHistory history;
  std::string error;
  const Campaign campaign{"Campaign", root};
  ASSERT_TRUE(history.open(campaign, error));
  ASSERT_TRUE(history.append({{0, "DM"}, "Keep this"}, error));
  const auto saved = read(root / "chat-history.bin");
  const auto expected = history.messages();
  std::vector<std::string> corrupt{"", "bad", saved.substr(0, saved.size() - 1),
                                   saved + "x"};
  auto version = saved;
  version[8] = 2;
  corrupt.push_back(version);
  auto count = saved;
  count[9] = 3;
  count[10] = static_cast<char>(233); // 1001 exceeds the retained limit.
  corrupt.push_back(count);
  auto length = saved;
  length[11] = static_cast<char>(255);
  length[12] = static_cast<char>(255);
  corrupt.push_back(length);
  for (const auto &bytes : corrupt) {
    write(root / "chat-history.bin", bytes);
    EXPECT_FALSE(history.open(campaign, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(history.messages(), expected);
  }
  const auto outside = root / "unrelated.bin";
  write(outside, "Keep unrelated content");
  fs::remove(root / "chat-history.bin");
  fs::create_symlink(outside, root / "chat-history.bin");
  EXPECT_FALSE(history.open(campaign, error));
  EXPECT_FALSE(history.append({{0, "DM"}, "Retained in memory"}, error));
  EXPECT_EQ(read(outside), "Keep unrelated content");
  EXPECT_EQ(history.messages().size(), 2);
  fs::remove(root / "chat-history.bin");
  ASSERT_TRUE(history.append({{0, "DM"}, "Retry saves all messages"}, error));
  CampaignChatHistory reopened;
  ASSERT_TRUE(reopened.open(campaign, error));
  EXPECT_EQ(reopened.messages(), history.messages());
}

TEST_F(ChatHistoryTest,
       SnapshotCodecHandlesLargestMessagesAndRejectsBadRecords) {
  net::EventParser parser;
  ChatMessage largest{{UINT64_MAX, std::string(32, 'A')},
                      std::string(256, 'x'),
                      ChatKind::Roll,
                      std::vector<DiceTerm>(20, {1, 1000}),
                      std::vector<uint16_t>(20, 1000)};
  ChatHistorySnapshot snapshot{std::vector<ChatMessage>(100, largest)};
  auto packet = parser.serialize(snapshot);
  ASSERT_TRUE(packet);
  EXPECT_GT(packet->size(), 30000);
  auto decoded = parser.parse<ChatHistorySnapshot>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->messages, snapshot.messages);
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<ChatHistorySnapshot>(*packet));
  EXPECT_TRUE(parser.serialize(ChatHistorySnapshot{}));
  snapshot.messages.push_back(largest);
  EXPECT_FALSE(parser.serialize(snapshot));
  net::Packet excessive(net::EventType::VTT_CHAT_HISTORY);
  excessive.writeU8(101);
  EXPECT_FALSE(parser.parse<ChatHistorySnapshot>(excessive));
  net::Packet truncated(net::EventType::VTT_CHAT_HISTORY);
  truncated.writeU8(1);
  truncated.writeU16(512);
  EXPECT_FALSE(parser.parse<ChatHistorySnapshot>(truncated));
  net::Packet wrongType(net::EventType::VTT_CHAT_HISTORY);
  const auto join = parser.serialize(Join{"Alice"});
  ASSERT_TRUE(join);
  wrongType.writeU8(1);
  wrongType.writeU16(static_cast<uint16_t>(join->size()));
  wrongType.writeBytes(join->bytes());
  EXPECT_FALSE(parser.parse<ChatHistorySnapshot>(wrongType));
}

TEST_F(ChatHistoryTest,
       ContinueRestoresChatWithoutReplayingOldRollsOrLocalLogs) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Adventure", 20912, root));
  ASSERT_TRUE(dm.sendChat("Olá 🎲"));
  dm.poll();
  ASSERT_TRUE(dm.sendChat("/roll 2d6"));
  dm.poll();
  const auto saved = dm.campaignChat();
  ASSERT_EQ(saved.size(), 2);
  const auto manifest = dm.campaign()->directory / "campaign.json";
  dm.cancelJoin();
  ASSERT_TRUE(dm.continueCampaign(manifest)) << dm.error();
  EXPECT_EQ(dm.campaignChat(), saved);
  EXPECT_EQ(dm.chat().size(), 2);
  EXPECT_TRUE(dm.recentDice().empty());
  EXPECT_EQ(dm.rollCount(), 1); // Lifetime notifications do not increase.
  ASSERT_TRUE(dm.sendChat("Continued"));
  dm.poll();
  EXPECT_EQ(dm.campaignChat().size(), 3);
  write(manifest.parent_path() / "chat-history.bin", "invalid");
  EXPECT_FALSE(dm.continueCampaign(manifest));
  EXPECT_EQ(dm.campaignChat().size(),
            3); // Failed load preserves current state.
}

TEST_F(ChatHistoryTest,
       LoginAndRejoinReceiveOnlyLatestHundredWithoutRollEffects) {
  Session dm, alice, bob;
  dm.newCampaign(0);
  for (unsigned i = 0; i < 150; ++i) {
    ASSERT_TRUE(dm.sendChat(i == 120 ? "/roll 1d20" : std::to_string(i)));
    dm.poll();
  }
  ASSERT_EQ(dm.campaignChat().size(), 150);
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address));
  // Finish server-side login last in the poll. The client has not consumed
  // the snapshot yet, so the next poll can contain replay and live chat.
  ASSERT_TRUE(until({&alice, &dm}, [&] { return dm.players().size() == 2; }));
  ASSERT_TRUE(alice.chat().empty());
  ASSERT_TRUE(dm.sendChat("live"));
  dm.poll();
  ASSERT_TRUE(until({&dm, &alice}, [&] { return alice.chat().size() == 101; }));
  EXPECT_EQ(alice.chat().front().text.view(), "50");
  EXPECT_EQ(alice.chat()[99].text.view(), "149");
  EXPECT_EQ(alice.rollCount(), 0);
  EXPECT_TRUE(alice.recentDice().empty());
  EXPECT_EQ(alice.chat().back().text.view(), "live");
  ASSERT_TRUE(bob.join("Bob", address));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && bob.chat().size() == 100;
  }));
  EXPECT_EQ(bob.chat().front().text.view(), "51");
  EXPECT_EQ(bob.chat().back().text.view(), "live");
  EXPECT_EQ(alice.chat().size(), 101); // Existing clients get no replay.
  ASSERT_TRUE(dm.sendChat("/roll 2d6"));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.rollCount() == 1 && bob.rollCount() == 1;
  }));
  const auto bobSequence = bob.dieSequence();
  bob.cancelJoin();
  ASSERT_TRUE(until({&dm, &alice}, [&] { return dm.players().size() == 2; }));
  ASSERT_TRUE(bob.join("Bob", address));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return bob.inCampaign() && bob.chat().size() == 100;
  }));
  EXPECT_EQ(bob.rollCount(), 1);
  EXPECT_EQ(bob.dieSequence(), bobSequence);
  EXPECT_TRUE(bob.recentDice().empty());
  EXPECT_EQ(bob.chat().back().results, dm.campaignChat().back().results);
  EXPECT_EQ(dm.campaignChat().size(), 152); // Server start is not archived.
}

TEST_F(ChatHistoryTest,
       ContinuedNamedCampaignSendsHistoryWithAssetsButKeepsArchiveLocal) {
  Session original;
  ASSERT_TRUE(original.newCampaign("Adventure", 0, root));
  for (unsigned i = 0; i < 140; ++i) {
    ASSERT_TRUE(original.sendChat(i == 105 ? "/roll 1d20" : std::to_string(i)));
    original.poll();
  }
  ASSERT_TRUE(original.startServer());
  const auto port = original.port();
  const auto manifest = original.campaign()->directory / "campaign.json";
  // Match the saved application port after using an ephemeral test port.
  write(manifest, "{\"version\":1,\"name\":\"Adventure\",\"serverPort\":" +
                      std::to_string(port) + "}");
  ASSERT_TRUE(original.stopServer());
  original.cancelJoin();
  Session dm, client;
  ASSERT_TRUE(dm.continueCampaign(manifest)) << dm.error();
  ASSERT_EQ(dm.campaignChat().size(), 140);
  EXPECT_EQ(dm.rollCount(), 0);
  ASSERT_TRUE(dm.startServer());
  ASSERT_TRUE(client.join("Alice", "127.0.0.1:" + std::to_string(port), root));
  ASSERT_TRUE(until({&dm, &client}, [&] {
    return client.inCampaign() && client.chat().size() == 100;
  })) << client.error();
  EXPECT_EQ(client.chat().front().text.view(), "40");
  EXPECT_EQ(client.chat().back().text.view(), "139");
  EXPECT_EQ(client.rollCount(), 0);
  EXPECT_TRUE(client.recentDice().empty());
  ASSERT_TRUE(client.campaign());
  EXPECT_FALSE(fs::exists(client.campaign()->directory / "chat-history.bin"));
  EXPECT_FALSE(
      fs::exists(client.campaign()->directory / "assets/chat-history.bin"));
  EXPECT_TRUE(fs::is_regular_file(manifest.parent_path() / "chat-history.bin"));
}
