#include "pdf_document.hpp"
#include "pdf_fixture.hpp"
#include <SDL3_image/SDL_image.h>
#include <chrono>
#include <gtest/gtest.h>

class PdfDocumentTest : public testing::Test {
protected:
  std::filesystem::path root, file;
  void SetUp() override {
    root = std::filesystem::temp_directory_path() /
           ("duskvtt-pdf-test-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(root));
    file = root / "Campaign notes ação.pdf";
    writePdfFixture(file);
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};
TEST_F(PdfDocumentTest, ReadsAndRendersBothPagesAtABoundedResolution) {
  const auto info = vtt::inspectPdf(file);
  ASSERT_TRUE(info) << info.error;
  EXPECT_EQ(info.pages, 2);
  auto first = vtt::renderPdfPage(file, 1, 512);
  ASSERT_TRUE(*first) << first->error;
  auto *image = IMG_Load(first->image.string().c_str());
  ASSERT_NE(image, nullptr) << SDL_GetError();
  EXPECT_EQ(image->w, 384);
  EXPECT_EQ(image->h, 512);
  SDL_DestroySurface(image);
  auto second = vtt::renderPdfPage(file, 2, 512);
  ASSERT_TRUE(*second) << second->error;
  image = IMG_Load(second->image.string().c_str());
  ASSERT_NE(image, nullptr);
  EXPECT_EQ(image->w, 512);
  EXPECT_EQ(image->h, 384);
  SDL_DestroySurface(image);
  const auto directory = first->directory;
  first.reset();
  EXPECT_FALSE(std::filesystem::exists(directory));
  EXPECT_TRUE(std::filesystem::exists(second->image));
}
TEST_F(PdfDocumentTest, RejectsMissingDamagedLinkedOversizedAndInvalidPages) {
  EXPECT_FALSE(vtt::inspectPdf(root / "missing.pdf"));
  const auto bad = root / "bad.pdf";
  {
    std::ofstream output(bad);
    output << "%PDF-1.4\nnot a document";
  }
  EXPECT_FALSE(vtt::inspectPdf(bad));
  EXPECT_FALSE(*vtt::renderPdfPage(bad, 1, 512));
  EXPECT_FALSE(*vtt::renderPdfPage(file, 0, 512));
  EXPECT_FALSE(*vtt::renderPdfPage(file, 1, 8192));
  EXPECT_FALSE(*vtt::renderPdfPage(file, 50, 512));
  const auto linked = root / "linked.pdf";
  std::error_code ec;
  std::filesystem::create_symlink(file, linked, ec);
  if (!ec)
    EXPECT_FALSE(vtt::inspectPdf(linked));
  const auto huge = root / "huge.pdf";
  {
    std::ofstream output(huge);
    output << "%PDF-1.4\n";
  }
  std::filesystem::resize_file(huge, 64 * 1024 * 1024 + 1);
  EXPECT_FALSE(vtt::inspectPdf(huge));
}
TEST_F(PdfDocumentTest, CancelledLoadsReturnWithoutRendering) {
  std::stop_source cancel;
  cancel.request_stop();
  const auto info = vtt::inspectPdf(file, cancel.get_token());
  EXPECT_FALSE(info);
  EXPECT_NE(info.error.find("cancelled"), std::string::npos);
  const auto result = vtt::renderPdfPage(file, 1, 512, cancel.get_token());
  EXPECT_FALSE(*result);
  EXPECT_NE(result->error.find("cancelled"), std::string::npos);
}
