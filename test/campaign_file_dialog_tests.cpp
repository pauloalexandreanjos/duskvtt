#include "campaign_file_dialog.hpp"
#include <gtest/gtest.h>
#include <thread>
#include <vector>

namespace {
struct Request {
  SDL_DialogFileCallback callback = nullptr;
  void *userdata = nullptr;
};
std::vector<Request> requests;
void SDLCALL captureDialog(SDL_DialogFileCallback callback, void *userdata,
                           SDL_Window *, const SDL_DialogFileFilter *filters,
                           int count, const char *, bool many) {
  EXPECT_EQ(count, 1);
  EXPECT_STREQ(filters[0].pattern, "json");
  EXPECT_FALSE(many);
  requests.push_back({callback, userdata});
}
} // namespace

TEST(CampaignFileDialog, MainThreadPollConsumesWorkerResultOnce) {
  requests.clear();
  app_ui::CampaignFileDialog dialog;
  dialog.open(nullptr, captureDialog);
  dialog.open(nullptr, captureDialog);
  ASSERT_EQ(requests.size(), 1);
  EXPECT_TRUE(dialog.pending());
  EXPECT_FALSE(dialog.poll());
  std::thread worker([] {
    const char *files[]{"/campaigns/Ação Épica/campaign.json", nullptr};
    requests[0].callback(requests[0].userdata, files, 0);
  });
  worker.join();
  auto result = dialog.poll();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->path, "/campaigns/Ação Épica/campaign.json");
  EXPECT_TRUE(result->error.empty());
  EXPECT_FALSE(dialog.pending());
  EXPECT_FALSE(dialog.poll());
}

TEST(CampaignFileDialog, CancelAndPickerErrorsReturnSeparateResults) {
  requests.clear();
  app_ui::CampaignFileDialog dialog;
  dialog.open(nullptr, captureDialog);
  const char *empty[]{nullptr};
  requests[0].callback(requests[0].userdata, empty, -1);
  auto cancelled = dialog.poll();
  ASSERT_TRUE(cancelled);
  EXPECT_TRUE(cancelled->path.empty());
  EXPECT_TRUE(cancelled->error.empty());
  dialog.open(nullptr, captureDialog);
  std::thread worker([] {
    SDL_SetError("File picker unavailable");
    requests[1].callback(requests[1].userdata, nullptr, -1);
  });
  worker.join();
  auto error = dialog.poll();
  ASSERT_TRUE(error);
  EXPECT_TRUE(error->path.empty());
  EXPECT_EQ(error->error, "File picker unavailable");
}

TEST(CampaignFileDialog,
     LateCallbacksAfterCancelOrDestructionCannotOpenCampaigns) {
  requests.clear();
  {
    app_ui::CampaignFileDialog dialog;
    dialog.open(nullptr, captureDialog);
    dialog.cancel();
    EXPECT_FALSE(dialog.pending());
    dialog.open(nullptr, captureDialog);
    const char *files[]{"/old/campaign.json", nullptr};
    requests[0].callback(requests[0].userdata, files, 0);
    EXPECT_FALSE(dialog.poll());
    const char *empty[]{nullptr};
    requests[1].callback(requests[1].userdata, empty, -1);
    EXPECT_TRUE(dialog.poll());
    dialog.open(nullptr, captureDialog);
  }
  // The callback owns only its independent shared result after App destruction.
  const char *files[]{"/late/campaign.json", nullptr};
  requests[2].callback(requests[2].userdata, files, 0);
}

namespace {
void SDLCALL captureImageDialog(SDL_DialogFileCallback callback, void *userdata,
                                SDL_Window *,
                                const SDL_DialogFileFilter *filters, int count,
                                const char *, bool many) {
  EXPECT_EQ(count, 1);
  EXPECT_NE(std::string(filters[0].pattern).find("png"), std::string::npos);
  EXPECT_NE(std::string(filters[0].pattern).find("jpg"), std::string::npos);
  EXPECT_FALSE(many);
  requests.push_back({callback, userdata});
}
} // namespace
TEST(CampaignFileDialog,
     ImagePickerUsesImageExtensionsAndTheSameSafeCallbackFlow) {
  requests.clear();
  app_ui::CampaignFileDialog picker;
  picker.open(nullptr, captureImageDialog,
              app_ui::CampaignFileDialog::Filter::Image);
  ASSERT_EQ(requests.size(), 1);
  const char *files[]{"/images/scene.jpg", nullptr};
  requests[0].callback(requests[0].userdata, files, 0);
  auto result = picker.poll();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->path, "/images/scene.jpg");
}

TEST(CampaignFileDialog, PdfPickerUsesPdfFilter) {
  requests.clear();
  app_ui::CampaignFileDialog picker;
  picker.open(nullptr,
      [](SDL_DialogFileCallback callback, void *userdata, SDL_Window *,
         const SDL_DialogFileFilter *filters, int count, const char *, bool many) {
        EXPECT_EQ(count, 1);
        EXPECT_EQ(std::string(filters[0].pattern), "pdf");
        EXPECT_FALSE(many);
        requests.push_back({callback, userdata});
      }, app_ui::CampaignFileDialog::Filter::Pdf);
  const char *files[]{"/campaign notes/Rules.pdf", nullptr};
  requests.back().callback(requests.back().userdata, files, 0);
  const auto result = picker.poll();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->path, files[0]);
  EXPECT_TRUE(result->error.empty());
}

TEST(CampaignFileDialog, MusicPickerUsesSupportedAudioExtensions) {
  requests.clear();
  app_ui::CampaignFileDialog picker;
  picker.open(nullptr,
      [](SDL_DialogFileCallback callback, void *userdata, SDL_Window *,
         const SDL_DialogFileFilter *filters, int count, const char *, bool many) {
        EXPECT_EQ(count, 1);
        EXPECT_EQ(std::string(filters[0].pattern), "mp3;wav;ogg;flac;m4a;aac");
        EXPECT_FALSE(many);
        requests.push_back({callback, userdata});
      }, app_ui::CampaignFileDialog::Filter::Music);
  ASSERT_EQ(requests.size(), 1);
  const char *files[]{"/music/Forest ambience.mp3", nullptr};
  requests.front().callback(requests.front().userdata, files, 0);
  const auto selected = picker.poll();
  ASSERT_TRUE(selected);
  EXPECT_EQ(selected->path, "/music/Forest ambience.mp3");
}
