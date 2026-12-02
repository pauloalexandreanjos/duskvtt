#include "first_launch.hpp"
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>

namespace fs = std::filesystem;
class FirstLaunch : public testing::Test {
protected:
  fs::path root;
  void SetUp() override {
    root = fs::temp_directory_path() /
           ("duskvtt-first-launch-test-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
  }
  void TearDown() override {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
  static std::string read(const fs::path &path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  }
};

TEST_F(FirstLaunch, CreatesIniBesideTheApplicationAndSkipsLaterLaunches) {
  const auto application = root / fs::path(u8"Aplicação");
  ASSERT_TRUE(fs::create_directory(application));
  auto first = app_config::recordLaunch(application);
  EXPECT_TRUE(first.showWelcome);
  EXPECT_TRUE(first.error.empty());
  EXPECT_EQ(read(application / "vtt.ini"), "[application]\nopened=true\n");
  EXPECT_FALSE(fs::exists(root / "vtt.ini"));
  auto second = app_config::recordLaunch(application);
  EXPECT_FALSE(second.showWelcome);
  EXPECT_TRUE(second.error.empty());
  EXPECT_TRUE(fs::remove(application / "vtt.ini"));
  EXPECT_TRUE(app_config::recordLaunch(application).showWelcome);
}

TEST_F(FirstLaunch, ExistingSettingsArePreservedVerbatim) {
  const std::string existing =
      "[application]\nopened=true\n[other]\nvolume=0.5\n";
  {
    std::ofstream file(root / "vtt.ini");
    file << existing;
  }
  auto result = app_config::recordLaunch(root);
  EXPECT_FALSE(result.showWelcome);
  EXPECT_TRUE(result.error.empty());
  EXPECT_EQ(read(root / "vtt.ini"), existing);
}

TEST_F(FirstLaunch, FailureToSaveStillAllowsTheWelcomeVideoAndReportsTheError) {
  const auto blocked = root / "not-a-directory";
  {
    std::ofstream file(blocked);
    file << "preserve";
  }
  auto result = app_config::recordLaunch(blocked);
  EXPECT_TRUE(result.showWelcome);
  EXPECT_FALSE(result.error.empty());
  EXPECT_EQ(read(blocked), "preserve");
  EXPECT_FALSE(fs::exists(root / "vtt.ini"));
  result = app_config::recordLaunch({});
  EXPECT_TRUE(result.showWelcome);
  EXPECT_FALSE(result.error.empty());
}
