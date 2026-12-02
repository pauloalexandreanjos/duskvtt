#pragma once
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>

namespace vtt {
std::string preparePdfTools(std::stop_token stop);

struct PdfInfo {
  unsigned pages = 0;
  std::string error;
  explicit operator bool() const { return pages != 0 && error.empty(); }
};
// Temporary raster files belong to the result and are removed on destruction.
struct PdfRaster {
  std::filesystem::path directory, image;
  std::string error;
  ~PdfRaster();
  explicit operator bool() const { return !image.empty() && error.empty(); }
};
PdfInfo inspectPdf(const std::filesystem::path &file,
                   std::stop_token stop = {});
std::shared_ptr<PdfRaster> renderPdfPage(const std::filesystem::path &file,
                                         unsigned page,
                                         unsigned maxDimension = 3072,
                                         std::stop_token stop = {});
} // namespace vtt
