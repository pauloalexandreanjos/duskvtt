#include "pdf_document.hpp"
#include "campaign_assets.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <vector>

namespace vtt {
namespace fs = std::filesystem;
namespace {
std::string utf8(const fs::path &path) {
  const auto s = path.u8string();
  return {s.begin(), s.end()};
}
bool validFile(const fs::path &file, std::string &error) {
  std::error_code ec;
  const auto status = fs::symlink_status(file, ec);
  if (ec || !fs::is_regular_file(status) || fs::is_symlink(status)) {
    error = "The PDF file is missing or is a link.";
    return false;
  }
  const auto size = fs::file_size(file, ec);
  if (ec || !size || size > MaxAssetBytes) {
    error = "PDF files must be nonempty and at most 64 MiB.";
    return false;
  }
  return true;
}
bool run(const std::vector<std::string> &arguments, std::string &output,
         std::string &error, std::stop_token stop) {
  if (stop.stop_requested()) {
    error = "PDF loading cancelled.";
    return false;
  }
  std::vector<const char *> args;
  for (const auto &arg : arguments)
    args.push_back(arg.c_str());
  args.push_back(nullptr);
  const auto properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                         args.data());
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,
                        SDL_PROCESS_STDIO_APP);
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER,
                        SDL_PROCESS_STDIO_NULL);
  std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> process(
      SDL_CreateProcessWithProperties(properties), SDL_DestroyProcess);
  SDL_DestroyProperties(properties);
  if (!process) {
    error = "Could not start the PDF renderer. Install Poppler (pdfinfo and "
            "pdftoppm).";
    return false;
  }
  auto *stream = SDL_GetProcessOutput(process.get());
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(30);
  int code = -1;
  for (;;) {
    const bool finished = SDL_WaitProcess(process.get(), false, &code);
    char bytes[4096];
    size_t count;
    while (stream && (count = SDL_ReadIO(stream, bytes, sizeof(bytes))) != 0) {
      output.append(bytes, count);
      if (output.size() > 64 * 1024)
        break;
    }
    if (stop.stop_requested() || std::chrono::steady_clock::now() > deadline ||
        output.size() > 64 * 1024) {
      SDL_KillProcess(process.get(), true);
      SDL_WaitProcess(process.get(), true, &code);
      error = stop.stop_requested()
                  ? "PDF loading cancelled."
                  : "The PDF took too long or contains excessive metadata.";
      return false;
    }
    if (finished)
      break;
    SDL_Delay(5);
  }
  if (code != 0) {
    error = "Could not read this PDF. It may be damaged or password-protected.";
    return false;
  }
  return true;
}
} // namespace
PdfRaster::~PdfRaster() {
  if (!directory.empty()) {
    std::error_code ec;
    fs::remove_all(directory, ec);
  }
}
PdfInfo inspectPdf(const fs::path &file, std::stop_token stop) {
  PdfInfo info;
  if (!validFile(file, info.error))
    return info;
  std::string output;
  if (!run({PDFINFO_EXECUTABLE, "-enc", "UTF-8", utf8(fs::absolute(file))},
           output, info.error, stop))
    return info;
  const auto start = output.find("Pages:");
  if (start != std::string::npos) {
    const auto number = output.find_first_not_of(" \t", start + 6);
    if (number != std::string::npos)
      std::from_chars(output.data() + number, output.data() + output.size(),
                      info.pages);
  }
  if (!info.pages || info.pages > 100000) {
    info.pages = 0;
    info.error = "The PDF has no readable pages or too many pages.";
  }
  return info;
}
std::shared_ptr<PdfRaster> renderPdfPage(const fs::path &file, unsigned page,
                                         unsigned maxDimension,
                                         std::stop_token stop) {
  auto result = std::make_shared<PdfRaster>();
  if (!validFile(file, result->error))
    return result;
  if (!page || maxDimension < 64 || maxDimension > 4096) {
    result->error = "Invalid PDF page or render size.";
    return result;
  }
  static std::atomic_uint64_t sequence{0};
  std::error_code ec;
  const auto temporary = fs::temp_directory_path(ec);
  if (ec) {
    result->error = "Could not locate temporary storage for the PDF.";
    return result;
  }
  const auto directory =
      temporary /
      ("duskvtt-pdf-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(++sequence));
  if (!fs::create_directory(directory, ec)) {
    result->error = "Could not create temporary storage for the PDF.";
    return result;
  }
  result->directory = directory;
  std::string output;
  if (!run({PDFTOPPM_EXECUTABLE, "-f", std::to_string(page), "-l",
            std::to_string(page), "-singlefile", "-scale-to",
            std::to_string(maxDimension), "-png", utf8(fs::absolute(file)),
            utf8(directory / "page")},
           output, result->error, stop))
    return result;
  const auto image = directory / "page.png";
  const auto bytes = fs::file_size(image, ec);
  if (ec || !bytes || bytes > 80 * 1024 * 1024) {
    result->error = "Could not render the selected PDF page.";
    return result;
  }
  result->image = image;
  return result;
}
} // namespace vtt
