#include "campaign.hpp"
#include "vtt_session.hpp"
#include <gtest/gtest.h>

#include <chrono>
#include <fstream>

namespace fs = std::filesystem;
using namespace vtt;

class CampaignFiles : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    for (int i = 0; i < 32; ++i) {
      const auto candidate = fs::temp_directory_path() /
                             ("duskvtt-campaign-test-" + std::to_string(stamp) +
                              "-" + std::to_string(i));
      if (fs::create_directory(candidate)) {
        root = candidate;
        break;
      }
    }
    ASSERT_FALSE(root.empty());
  }
  void TearDown() override {
    if (!root.empty()) {
      std::error_code error;
      fs::remove_all(root, error);
    }
  }
  static std::string read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  }
};

TEST_F(CampaignFiles, CreatesNamedFolderAndUtf8ManifestUnderTheChosenRoot) {
  const auto created = createCampaignFiles("  Ação Épica  ", 20913, root);
  ASSERT_TRUE(created) << created.error;
  EXPECT_EQ(created.campaign->name, "Ação Épica");
  const auto expected = root / fs::path(u8"Ação Épica");
  EXPECT_EQ(created.campaign->directory, expected);
  EXPECT_TRUE(expected.is_absolute());
  EXPECT_TRUE(fs::is_directory(expected));
  const auto manifest = read(expected / "campaign.json");
  EXPECT_NE(manifest.find("\"version\": 1"), std::string::npos);
  EXPECT_NE(manifest.find("\"name\": \"Ação Épica\""), std::string::npos);
  EXPECT_NE(manifest.find("\"serverPort\": 20913"), std::string::npos);
  EXPECT_EQ(
      std::distance(fs::directory_iterator(root), fs::directory_iterator()), 1);
}

TEST_F(CampaignFiles, InvalidNamesCannotCreateFilesOrTraverseOutsideRoot) {
  for (const auto &name :
       std::vector<std::string>{"",
                                "   ",
                                ".",
                                "..",
                                "../outside",
                                "a/b",
                                "a\\b",
                                "/absolute",
                                "C:\\campaign",
                                "name*",
                                "name?",
                                "name\"",
                                "name:",
                                "name|",
                                "name<",
                                "name>",
                                "name.",
                                "bad\tname",
                                "bad\nname",
                                "\xed\xa0\x80",
                                std::string("a\0b", 3),
                                std::string(MaxCampaignNameBytes + 1, 'a')}) {
    SCOPED_TRACE(testing::PrintToString(name));
    const auto created = createCampaignFiles(name, DefaultPort, root);
    EXPECT_FALSE(created);
    EXPECT_FALSE(created.error.empty());
    EXPECT_TRUE(fs::is_empty(root));
  }
}

TEST_F(CampaignFiles, ExistingDirectoriesAndFilesAreNeverReusedOrOverwritten) {
  auto first = createCampaignFiles("Lost Mine", 20912, root);
  ASSERT_TRUE(first) << first.error;
  const auto manifest = root / "Lost Mine" / "campaign.json";
  const auto original = read(manifest);
  const auto duplicate = createCampaignFiles("Lost Mine", 20913, root);
  EXPECT_FALSE(duplicate);
  EXPECT_NE(duplicate.error.find("already exists"), std::string::npos);
  EXPECT_EQ(read(manifest), original);
  fs::create_directory(root / "Empty Folder");
  EXPECT_FALSE(createCampaignFiles("Empty Folder", DefaultPort, root));
  EXPECT_TRUE(fs::is_empty(root / "Empty Folder"));
  const auto file = root / "Occupied";
  {
    std::ofstream existing(file);
    existing << "Keep this file";
  }
  EXPECT_FALSE(createCampaignFiles("Occupied", DefaultPort, root));
  EXPECT_EQ(read(file), "Keep this file");
}

TEST_F(CampaignFiles, SymlinkNamesCannotRedirectCampaignCreation) {
  fs::create_directory(root / "Target");
  std::error_code error;
  fs::create_directory_symlink(root / "Target", root / "Alias", error);
  if (error)
    GTEST_SKIP() << "Directory symlinks are unavailable: " << error.message();
  EXPECT_FALSE(createCampaignFiles("Alias", DefaultPort, root));
  EXPECT_TRUE(fs::is_empty(root / "Target"));
  EXPECT_TRUE(fs::is_symlink(root / "Alias"));
}

TEST_F(CampaignFiles, FilesystemFailuresAreReportedWithoutCreatingParentPaths) {
  const auto file = root / "Not a directory";
  {
    std::ofstream existing(file);
    existing << "Keep this file";
  }
  auto failed = createCampaignFiles("Adventure", DefaultPort, file);
  EXPECT_FALSE(failed);
  EXPECT_NE(failed.error.find("Could not create"), std::string::npos);
  EXPECT_EQ(read(file), "Keep this file");
  EXPECT_FALSE(createCampaignFiles("Adventure", DefaultPort, root / "Missing"));
  EXPECT_FALSE(fs::exists(root / "Missing"));
}

TEST_F(CampaignFiles,
       NamedSessionRetainsStorageAndFailedCreationKeepsCampaign) {
  Session session;
  ASSERT_TRUE(session.newCampaign("Lost Mine", 20913, root));
  ASSERT_TRUE(session.campaign());
  EXPECT_EQ(session.campaign()->name, "Lost Mine");
  EXPECT_EQ(session.campaign()->directory, root / "Lost Mine");
  EXPECT_EQ(session.connection(), Connection::Offline);
  EXPECT_EQ(session.mode(), Mode::DM);
  EXPECT_EQ(session.port(), 20913);
  ASSERT_TRUE(session.sendChat("Keep this conversation"));
  session.poll();
  EXPECT_FALSE(session.newCampaign("Lost Mine", 20914, root));
  EXPECT_FALSE(session.newCampaign("../bad", 20914, root));
  ASSERT_TRUE(session.campaign());
  EXPECT_EQ(session.campaign()->directory, root / "Lost Mine");
  EXPECT_EQ(session.port(), 20913);
  ASSERT_EQ(session.chat().size(), 1);
  EXPECT_EQ(session.chat().front().text.view(), "Keep this conversation");
  session.cancelJoin();
  EXPECT_FALSE(session.campaign());
  EXPECT_TRUE(fs::exists(root / "Lost Mine" / "campaign.json"));
  session.newCampaign();
  EXPECT_FALSE(session.campaign());
}

TEST_F(CampaignFiles, ChosenDmNameAppliesToNewAndContinuedCampaigns) {
  Session session;
  ASSERT_TRUE(session.newCampaign("Adventure", 20913, root, " Morgana "));
  EXPECT_EQ(session.name(), "Morgana");
  ASSERT_TRUE(session.sendChat("Welcome to the adventure"));
  session.poll();
  const auto manifest = root / "Adventure/campaign.json";
  const auto before = read(manifest);
  EXPECT_FALSE(session.newCampaign("Invalid Host", 20914, root, std::string(33, 'X')));
  EXPECT_FALSE(fs::exists(root / "Invalid Host"));
  EXPECT_FALSE(session.continueCampaign(manifest, "Bad\nName"));
  EXPECT_EQ(session.name(), "Morgana");
  ASSERT_EQ(session.chat().size(), 1);
  ASSERT_TRUE(session.continueCampaign(manifest, "Merlin"));
  EXPECT_EQ(session.name(), "Merlin");
  EXPECT_EQ(session.players().front().name.view(), "Merlin");
  EXPECT_EQ(session.port(), 20913);
  EXPECT_EQ(read(manifest), before);
  ASSERT_EQ(session.chat().size(), 1);
  EXPECT_EQ(session.chat().front().sender.name.view(), "Morgana");
  ASSERT_TRUE(session.sendChat("Back for another session"));
  session.poll();
  EXPECT_EQ(session.chat().back().sender.name.view(), "Merlin");
  ASSERT_TRUE(session.continueCampaign(manifest));
  EXPECT_EQ(session.name(), "DM");
}

TEST_F(CampaignFiles,
       ContinueLoadsSavedSettingsFromAMovedCampaignWithoutChangingFiles) {
  auto created = createCampaignFiles("Ação Épica", 20913, root);
  ASSERT_TRUE(created);
  const auto original = read(created.campaign->directory / "campaign.json");
  {
    std::ofstream asset(created.campaign->directory / "assets/map.bin",
                        std::ios::binary);
    asset << "map contents";
  }
  const auto moved = root / "Renamed folder";
  fs::rename(created.campaign->directory, moved);
  auto loaded = loadCampaignFiles(moved / "campaign.json");
  ASSERT_TRUE(loaded) << loaded.error;
  EXPECT_EQ(loaded.campaign->name, "Ação Épica");
  EXPECT_EQ(loaded.campaign->directory, fs::canonical(moved));
  EXPECT_EQ(loaded.port, 20913);
  Session session;
  ASSERT_TRUE(session.continueCampaign(moved / "campaign.json"))
      << session.error();
  EXPECT_EQ(session.mode(), Mode::DM);
  EXPECT_EQ(session.connection(), Connection::Offline);
  EXPECT_TRUE(session.inCampaign());
  EXPECT_EQ(session.port(), 20913);
  ASSERT_TRUE(session.campaign());
  EXPECT_EQ(session.campaign()->directory, fs::canonical(moved));
  EXPECT_EQ(read(moved / "campaign.json"), original);
  EXPECT_EQ(read(moved / "assets/map.bin"), "map contents");
  EXPECT_FALSE(fs::exists(created.campaign->directory));
}

TEST_F(CampaignFiles, ContinueAcceptsLegacyMetadataAndJsonUnicodeEscapes) {
  const auto file = root / "campaign.json";
  const std::string text = "\xef\xbb\xbf"
                           R"({
    "serverPort": 65535,
    "name": "A\u00e7\u00e3o \ud83c\udfb2",
    "version": 1
  })";
  {
    std::ofstream out(file, std::ios::binary);
    out << text;
  }
  auto loaded = loadCampaignFiles(file);
  ASSERT_TRUE(loaded) << loaded.error;
  EXPECT_EQ(loaded.campaign->name, "Ação 🎲");
  EXPECT_EQ(loaded.port, 65535);
  EXPECT_EQ(loaded.campaign->directory, root);
  EXPECT_FALSE(fs::exists(root / "assets"));
  EXPECT_EQ(read(file), text);
}

TEST_F(CampaignFiles, ContinueRejectsMalformedUnsupportedAndInvalidMetadata) {
  const auto file = root / "campaign.json";
  const std::vector<std::string> invalid{
      "",
      "{",
      "[]",
      "null",
      "{}",
      R"({"version":1,"name":"Adventure"})",
      R"({"version":1,"name":"Adventure","serverPort":20912} garbage)",
      R"({"version":1,"name":"Adventure","serverPort":20912,})",
      R"({"version":1,"version":1,"name":"Adventure","serverPort":20912})",
      R"({"version":2,"name":"Adventure","serverPort":20912})",
      R"({"version":1.0,"name":"Adventure","serverPort":20912})",
      R"({"version":true,"name":"Adventure","serverPort":20912})",
      R"({"version":1,"name":"Adventure","serverPort":"20912"})",
      R"({"version":1,"name":"Adventure","serverPort":0})",
      R"({"version":1,"name":"Adventure","serverPort":-1})",
      R"({"version":1,"name":"Adventure","serverPort":65536})",
      R"({"version":1,"name":"Adventure","serverPort":20912.5})",
      R"({"version":1,"name":"Adventure","serverPort":020912})",
      R"({"version":1,"name":"Adventure","serverPort":9999999999999999999999999})",
      R"({"version":1,"name":"../Escape","serverPort":20912})",
      R"({"version":1,"name":"Adventure ","serverPort":20912})",
      R"({"version":1,"name":"Bad\u0000name","serverPort":20912})",
      R"({"version":1,"name":"Bad\ud800","serverPort":20912})",
      R"({"version":1,"name":"Bad\udc00","serverPort":20912})",
      R"({"version":1,"name":"Bad\ud800\u0000","serverPort":20912})",
      R"({"version":1,"name":"Bad\x","serverPort":20912})",
      R"({"version":1,"name":"Adventure","serverPort":20912,"client":true})",
      R"({"version":1,"name":"Adventure","serverPort":20912,"client":null})",
      R"({"version":1,"name":"Adventure","serverPort":20912,"unexpected":[]})",
      std::string(16 * 1024 + 1, ' '),
      std::string("{\"version\":1,\"name\":\"bad") + '\xff' +
          "\",\"serverPort\":20912}"};
  for (const auto &text : invalid) {
    SCOPED_TRACE(text.substr(0, 200));
    {
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
    }
    const auto loaded = loadCampaignFiles(file);
    EXPECT_FALSE(loaded);
    EXPECT_FALSE(loaded.error.empty());
    EXPECT_EQ(read(file), text);
  }
}

TEST_F(CampaignFiles, FailedContinuePreservesTheActiveCampaignAndChat) {
  Session session;
  ASSERT_TRUE(session.newCampaign("Original", 20914, root));
  ASSERT_TRUE(session.sendChat("Keep this conversation"));
  session.poll();
  EXPECT_FALSE(session.continueCampaign(root / "missing.json"));
  EXPECT_FALSE(session.continueCampaign(root));
  {
    std::ofstream invalid(root / "invalid.json");
    invalid << "{bad json}";
  }
  EXPECT_FALSE(session.continueCampaign(root / "invalid.json"));
  ASSERT_TRUE(session.campaign());
  EXPECT_EQ(session.campaign()->directory, root / "Original");
  EXPECT_EQ(session.port(), 20914);
  EXPECT_EQ(session.mode(), Mode::DM);
  ASSERT_EQ(session.chat().size(), 1);
  EXPECT_EQ(session.chat().front().text.view(), "Keep this conversation");
  EXPECT_FALSE(session.error().empty());
}

TEST_F(CampaignFiles, ContinueRejectsClientCachesAndLinkedAssetDirectories) {
  const auto client =
      createClientCampaignFiles("Player Copy", "127.0.0.1:20912", root);
  ASSERT_TRUE(client);
  EXPECT_FALSE(loadCampaignFiles(client.campaign->directory / "campaign.json"));
  // Even edited DM-shaped metadata in an owned client cache cannot host.
  {
    std::ofstream out(client.campaign->directory / "campaign.json");
    out << R"({"version":1,"name":"Player Copy","serverPort":20912})";
  }
  EXPECT_FALSE(loadCampaignFiles(client.campaign->directory / "campaign.json"));
  const auto dm = createCampaignFiles("Adventure", DefaultPort, root);
  ASSERT_TRUE(dm);
  fs::remove(dm.campaign->directory / "assets");
  fs::create_directory(root / "outside");
  fs::create_directory_symlink(root / "outside",
                               dm.campaign->directory / "assets");
  EXPECT_FALSE(loadCampaignFiles(dm.campaign->directory / "campaign.json"));
  EXPECT_TRUE(fs::is_empty(root / "outside"));
}
