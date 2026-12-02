#include "app_settings.hpp"
#include "first_launch.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>

namespace fs = std::filesystem;
class AppSettings : public testing::Test {
protected:
  fs::path root;
  std::string error;
  void SetUp() override {
    root = fs::temp_directory_path() /
           ("duskvtt-settings-test-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count())) /
           fs::path(u8"Aplicação");
    ASSERT_TRUE(fs::create_directories(root));
  }
  void TearDown() override {
    std::error_code ignored;
    fs::remove_all(root.parent_path(), ignored);
  }
  void write(std::string_view contents) {
    std::ofstream file(root / "vtt.ini", std::ios::binary);
    file << contents;
  }
  std::string read() {
    std::ifstream file(root / "vtt.ini", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
  }
};

TEST_F(AppSettings, MissingSettingsKeepLoginDefaultsAndDoNotMarkFirstLaunch) {
  error = "stale error";
  const auto settings = app_config::loadSettings(root, error);
  EXPECT_TRUE(error.empty());
  EXPECT_TRUE(settings.playerName.empty());
  EXPECT_EQ(settings.playerAddress, "127.0.0.1:20912");
  EXPECT_EQ(settings.dmPort, 20912);
  EXPECT_EQ(settings.dmName, "DM");
  EXPECT_TRUE(settings.showNowPlaying);
  EXPECT_FALSE(fs::exists(root / "vtt.ini"));
  EXPECT_TRUE(app_config::recordLaunch(root).showWelcome);
}

TEST_F(AppSettings, NowPlayingVisibilityPersistsLocallyAndPreservesOtherSettings) {
  const std::string original =
      "; keep me\n[application]\nopened=true\n[other]\nvolume=0.5\n";
  write(original);
  ASSERT_TRUE(app_config::saveNowPlayingVisibility(root, false, error)) << error;
  EXPECT_FALSE(app_config::loadSettings(root, error).showNowPlaying);
  ASSERT_TRUE(app_config::savePlayerSettings(root, "Alice", "127.0.0.1:20912", error));
  ASSERT_TRUE(app_config::saveDmSettings(root, "Keeper", 30000, error));
  const auto loaded = app_config::loadSettings(root, error);
  EXPECT_FALSE(loaded.showNowPlaying);
  EXPECT_EQ(loaded.playerName, "Alice");
  EXPECT_EQ(loaded.dmName, "Keeper");
  EXPECT_TRUE(read().starts_with(original));
  const auto other = root / "other-client";
  ASSERT_TRUE(fs::create_directory(other));
  EXPECT_TRUE(app_config::loadSettings(other, error).showNowPlaying);
  ASSERT_TRUE(app_config::saveNowPlayingVisibility(root, true, error));
  EXPECT_TRUE(app_config::loadSettings(root, error).showNowPlaying);
  const auto saved = read();
  ASSERT_TRUE(app_config::saveNowPlayingVisibility(root, true, error));
  EXPECT_EQ(read(), saved);
  EXPECT_FALSE(app_config::recordLaunch(root).showWelcome);
}

TEST_F(AppSettings, InvalidNowPlayingVisibilityUsesShowAndFailedSavePreservesIni) {
  write("[music]\nshow_now_playing=invalid\n");
  EXPECT_TRUE(app_config::loadSettings(root, error).showNowPlaying);
  write("[music]\nshow_now_playing=0\n");
  EXPECT_FALSE(app_config::loadSettings(root, error).showNowPlaying);
  const auto saved = read();
  EXPECT_FALSE(app_config::saveNowPlayingVisibility(root / "vtt.ini", true, error));
  EXPECT_FALSE(error.empty());
  EXPECT_EQ(read(), saved);
}

TEST_F(AppSettings, DmNameAndPortAreRememberedWithoutChangingPlayerSettings) {
  write("; keep me\n[application]\nopened=true\n[player]\nname=Alice\n"
        "address=127.0.0.1:20912\n[dm]\nname=Old\nport=20912\ncustom=keep\n");
  ASSERT_TRUE(app_config::saveDmSettings(root, "  Morgana;#=[D20]  ", 30000, error));
  ASSERT_TRUE(app_config::saveDmPort(root, 40000, error));
  const auto settings = app_config::loadSettings(root, error);
  EXPECT_TRUE(error.empty());
  EXPECT_EQ(settings.dmName, "Morgana;#=[D20]");
  EXPECT_EQ(settings.dmPort, 40000);
  EXPECT_EQ(settings.playerName, "Alice");
  EXPECT_EQ(settings.playerAddress, "127.0.0.1:20912");
  EXPECT_TRUE(read().starts_with("; keep me\n"));
  EXPECT_NE(read().find("custom=keep"), std::string::npos);
  EXPECT_FALSE(app_config::recordLaunch(root).showWelcome);
}

TEST_F(AppSettings, DmNamesDefaultAndInvalidUpdatesPreserveTheIni) {
  write("[dm]\nname=" + std::string(33, 'X') + "\nport=30000\n");
  EXPECT_EQ(app_config::loadSettings(root, error).dmName, "DM");
  const auto before = read();
  EXPECT_FALSE(app_config::saveDmSettings(root, "Alice\n[dm]\nport=42", 40000, error));
  EXPECT_FALSE(app_config::saveDmSettings(root, std::string(33, 'X'), 40000, error));
  EXPECT_FALSE(app_config::saveDmSettings(root, "Morgana", 0, error));
  EXPECT_EQ(read(), before);
  ASSERT_TRUE(app_config::saveDmSettings(root, " ", 30000, error));
  EXPECT_EQ(app_config::loadSettings(root, error).dmName, "DM");
  EXPECT_FALSE(app_config::saveDmSettings(root / "missing", "Morgana", 30000, error));
  EXPECT_FALSE(error.empty());
}

TEST_F(AppSettings, RoleUpdatesRetainOtherSettingsAndFirstLaunchMarker) {
  const std::string prefix =
      "; user settings\n[application]\nopened=true\n[other]\nvolume=0.5\n";
  write(prefix);
  ASSERT_TRUE(app_config::savePlayerSettings(root, " Alice ",
                                             " 192.168.1.9:32000 ", error))
      << error;
  ASSERT_TRUE(app_config::saveDmPort(root, 65535, error)) << error;
  ASSERT_TRUE(
      app_config::savePlayerSettings(root, "Bob", "10.0.0.2:20913", error))
      << error;
  const auto settings = app_config::loadSettings(root, error);
  EXPECT_TRUE(error.empty());
  EXPECT_EQ(settings.playerName, "Bob");
  EXPECT_EQ(settings.playerAddress, "10.0.0.2:20913");
  EXPECT_EQ(settings.dmPort, 65535);
  EXPECT_TRUE(read().starts_with(prefix));
  EXPECT_FALSE(app_config::recordLaunch(root).showWelcome);
  const auto before = read();
  ASSERT_TRUE(app_config::saveDmPort(root, 65535, error));
  EXPECT_EQ(read(), before);
}

TEST_F(AppSettings, SupportsUnicodeFolderCrLfBomAndNamesWithIniPunctuation) {
  write("\xef\xbb\xbf[application]\r\nopened=true\r\n[player]\r\n"
        "; keep this comment\r\nname=Old\r\naddress=127.0.0.1:20912\r\n"
        "[dm]\r\nport=40000\r\n");
  ASSERT_TRUE(app_config::savePlayerSettings(root, "  Alice;#=[D20]  ",
                                             " 10.1.2.3:030000 ", error))
      << error;
  auto settings = app_config::loadSettings(root, error);
  EXPECT_EQ(settings.playerName, "Alice;#=[D20]");
  EXPECT_EQ(settings.playerAddress, "10.1.2.3:30000");
  EXPECT_EQ(settings.dmPort, 40000);
  EXPECT_TRUE(
      read().starts_with("\xef\xbb\xbf[application]\r\nopened=true\r\n"));
  EXPECT_NE(read().find("; keep this comment\r\n"), std::string::npos);
}

TEST_F(AppSettings, MissingAndRepeatedKeysAreUpdatedInsideTheirSections) {
  write("[application]\nopened=true\n[player]\nname=Old\nname=Older\n"
        "custom=preserve\n[dm]\nport=20912\n[player]\nname=Oldest\n");
  ASSERT_TRUE(
      app_config::savePlayerSettings(root, "Alice", "1.2.3.4:5555", error))
      << error;
  const auto settings = app_config::loadSettings(root, error);
  EXPECT_EQ(settings.playerName, "Alice");
  EXPECT_EQ(settings.playerAddress, "1.2.3.4:5555");
  EXPECT_EQ(settings.dmPort, 20912);
  EXPECT_NE(read().find("custom=preserve"), std::string::npos);
  EXPECT_EQ(read().find("Old"), std::string::npos);
}

TEST_F(AppSettings, InvalidFieldsUseDefaultsAndInvalidSavesLeaveTheFileAlone) {
  write("[player]\nname=DM\naddress=server:0\n[dm]\nport=65536\n");
  const auto settings = app_config::loadSettings(root, error);
  EXPECT_TRUE(error.empty());
  EXPECT_TRUE(settings.playerName.empty());
  EXPECT_EQ(settings.playerAddress, "127.0.0.1:20912");
  EXPECT_EQ(settings.dmPort, 20912);
  const auto before = read();
  EXPECT_FALSE(app_config::saveDmPort(root, 0, error));
  EXPECT_FALSE(error.empty());
  EXPECT_FALSE(app_config::savePlayerSettings(root, "Alice\n[dm]\nport=42",
                                              "127.0.0.1:20912", error));
  EXPECT_FALSE(
      app_config::savePlayerSettings(root, "DM", "127.0.0.1:20912", error));
  EXPECT_FALSE(
      app_config::savePlayerSettings(root, "Alice", "127.0.0.1:0", error));
  EXPECT_EQ(read(), before);
}

TEST_F(AppSettings, MissingIniIsCreatedAndUnusableLocationsReportErrors) {
  ASSERT_TRUE(app_config::saveDmPort(root, 30000, error)) << error;
  EXPECT_FALSE(app_config::recordLaunch(root).showWelcome);
  EXPECT_NE(read().find("[application]\nopened=true\n"), std::string::npos);
  const auto before = read();
  EXPECT_FALSE(app_config::saveDmPort(root / "vtt.ini", 40000, error));
  EXPECT_FALSE(error.empty());
  EXPECT_EQ(read(), before);
  const auto defaults = app_config::loadSettings({}, error);
  EXPECT_FALSE(error.empty());
  EXPECT_EQ(defaults.dmPort, 20912);
  EXPECT_FALSE(app_config::saveDmPort({}, 40000, error));
}

TEST_F(AppSettings, OversizedOrNonFileIniIsPreservedAndReportsErrors) {
  const std::string oversized(64 * 1024 + 1, 'x');
  write(oversized);
  EXPECT_EQ(app_config::loadSettings(root, error).dmPort, 20912);
  EXPECT_FALSE(error.empty());
  EXPECT_FALSE(app_config::saveDmPort(root, 30000, error));
  EXPECT_EQ(read(), oversized);
  ASSERT_TRUE(fs::remove(root / "vtt.ini"));
  ASSERT_TRUE(fs::create_directory(root / "vtt.ini"));
  EXPECT_FALSE(app_config::saveDmPort(root, 30000, error));
  EXPECT_FALSE(error.empty());
  EXPECT_TRUE(fs::is_directory(root / "vtt.ini"));
}
