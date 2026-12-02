#include "pdf_document.hpp"
#include "campaign_assets.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <mutex>
#include <string_view>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#endif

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
         std::string &error, std::stop_token stop,
         std::chrono::seconds timeout = std::chrono::seconds(30)) {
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
    error = "Could not start the PDF renderer. Add Poppler's pdfinfo and "
            "pdftoppm tools to PATH.";
    return false;
  }
  auto *stream = SDL_GetProcessOutput(process.get());
  const auto deadline =
      std::chrono::steady_clock::now() + timeout;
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

#ifdef _WIN32
fs::path appDirectory() {
  const auto *base = SDL_GetBasePath();
  return base ? fs::u8path(base) : fs::path{};
}

fs::path findOnPath(const fs::path &name) {
  const auto *path = SDL_getenv("PATH");
  std::string_view directories = path ? path : "";
  std::error_code error;
  while (!directories.empty()) {
    const auto end = directories.find(';');
    auto directory = directories.substr(0, end);
    if (directory.size() > 1 && directory.front() == '"' && directory.back() == '"')
      directory = directory.substr(1, directory.size() - 2);
    const auto candidate = fs::u8path(directory) / name;
    if (candidate.is_absolute() && fs::is_regular_file(candidate, error))
      return candidate;
    if (end == std::string_view::npos)
      break;
    directories.remove_prefix(end + 1);
  }
  return {};
}

bool hasPdfTools(const fs::path &root) {
  std::error_code error;
  const auto bin = root / "Library" / "bin";
  return fs::is_regular_file(bin / "pdfinfo.exe", error) &&
         fs::is_regular_file(bin / "pdftoppm.exe", error);
}

constexpr unsigned MaxPopplerArchive = 128 * 1024 * 1024;

bool verifyArchive(const fs::path &archive, std::string_view expected) {
  std::ifstream input(archive, std::ios::binary | std::ios::ate);
  const auto size = input.tellg();
  if (size <= 0 || size > MaxPopplerArchive)
    return false;
  std::vector<unsigned char> bytes(static_cast<size_t>(size));
  input.seekg(0);
  if (!input.read(reinterpret_cast<char *>(bytes.data()), bytes.size()))
    return false;
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
    return false;
  unsigned char digest[32];
  const auto status = BCryptHash(algorithm, nullptr, 0, bytes.data(),
                                 static_cast<ULONG>(bytes.size()), digest,
                                 sizeof(digest));
  BCryptCloseAlgorithmProvider(algorithm, 0);
  if (status < 0)
    return false;
  constexpr std::string_view hex = "0123456789abcdef";
  std::string actual;
  for (const auto byte : digest) {
    actual += hex[byte >> 4];
    actual += hex[byte & 15];
  }
  return actual == expected;
}

bool installPoppler(const fs::path &base, std::string &error, std::stop_token stop) {
  static std::timed_mutex installMutex;
  std::unique_lock lock(installMutex, std::defer_lock);
  while (!stop.stop_requested() && !lock.try_lock_for(std::chrono::milliseconds(50))) {}
  if (stop.stop_requested()) {
    error = "PDF loading cancelled.";
    return false;
  }
  const auto destination = base / "poppler";
  if (hasPdfTools(destination))
    return true;
  if (fs::exists(destination)) {
    if (hasPdfTools(destination))
      return true;
    error = "The local Poppler folder is incomplete. Move it aside and reopen the PDF.";
    return false;
  }
  std::ifstream config(base / "pdf-dependencies.conf");
  std::string url, hash;
  if (!std::getline(config, url) || !std::getline(config, hash) ||
      !url.starts_with("url=https://") || url.size() <= 12 || url.size() > 2048 ||
      !hash.starts_with("sha256=") || hash.size() != 71 ||
      hash.find_first_not_of("0123456789abcdef", 7) != std::string::npos) {
    error = "pdf-dependencies.conf must contain an HTTPS URL and a SHA-256 hash.";
    return false;
  }
  // Keep staging on the same volume so the finished directory can be renamed.
  const auto stage = base / (".poppler-install-" + std::to_string(GetCurrentProcessId()) +
                             "-" + std::to_string(SDL_GetTicksNS()));
  if (!fs::create_directory(stage)) {
    error = "Could not create temporary storage for Poppler.";
    return false;
  }
  struct Cleanup {
    const fs::path &path;
    ~Cleanup() {
      std::error_code ignored;
      fs::remove_all(path, ignored);
    }
  } cleanup{stage};
  wchar_t systemDirectory[MAX_PATH];
  const auto length = GetSystemDirectoryW(systemDirectory, MAX_PATH);
  if (!length || length >= MAX_PATH) {
    error = "Could not locate the Windows tools for installing Poppler.";
    return false;
  }
  const fs::path systemTools(systemDirectory);
  const auto archive = stage / "poppler.zip";
  auto curl = findOnPath(L"curl.exe");
  if (curl.empty())
    curl = systemTools / "curl.exe";
  std::string output;
  if (!run({utf8(curl), "--disable", "--fail", "--location", "--silent", "--globoff",
            "--proto", "=https", "--proto-redir", "=https", "--max-time", "120",
            "--max-filesize", std::to_string(MaxPopplerArchive), "--output",
            utf8(archive), url.substr(4)}, output, error, stop,
           std::chrono::seconds(125))) {
    if (!stop.stop_requested())
      error = "Could not download Poppler. Check your connection and reopen the PDF.";
    return false;
  }
  if (!verifyArchive(archive, std::string_view(hash).substr(7))) {
    error = "The Poppler download failed its SHA-256 check.";
    return false;
  }
  const auto unpacked = stage / "unpacked";
  fs::create_directory(unpacked);
  output.clear();
  if (!run({utf8(systemTools / "tar.exe"), "-xf", utf8(archive),
            "-C", utf8(unpacked)}, output, error, stop)) {
    if (!stop.stop_requested())
      error = "Could not extract the Poppler archive.";
    return false;
  }
  fs::path root;
  if (hasPdfTools(unpacked)) {
    root = unpacked;
  } else {
    for (const auto &entry : fs::directory_iterator(unpacked)) {
      if (entry.is_directory() && hasPdfTools(entry.path())) {
        root = entry.path();
        break;
      }
    }
  }
  if (root.empty()) {
    error = "The Poppler archive does not contain pdfinfo.exe and pdftoppm.exe.";
    return false;
  }
  std::error_code moveError;
  fs::rename(root, destination, moveError);
  if (moveError && !hasPdfTools(destination)) {
    error = "Could not install Poppler in the DuskVTT folder.";
    return false;
  }
  return true;
}
#endif

std::string pdfTool(const fs::path &configured, std::string_view program,
                    std::string &error, std::stop_token stop) {
  if (stop.stop_requested()) {
    error = "PDF loading cancelled.";
    return {};
  }
  std::error_code ignored;
#ifdef _WIN32
  const auto base = appDirectory();
  const auto destination = base / "poppler";
  const auto name = std::string(program) + ".exe";
  if (!base.empty() && hasPdfTools(destination))
    return utf8(destination / "Library" / "bin" / name);
#endif
  if (fs::is_regular_file(configured, ignored))
    return utf8(configured);
#ifdef _WIN32
  if (const auto existing = findOnPath(name); !existing.empty())
    return utf8(existing);
  if (base.empty()) {
    error = "Could not locate the DuskVTT folder for installing Poppler.";
    return {};
  }
  try {
    if (installPoppler(base, error, stop))
      return utf8(destination / "Library" / "bin" / name);
  } catch (const fs::filesystem_error &) {
    error = "Could not write Poppler files in the DuskVTT folder.";
  }
  return {};
#else
  return std::string(program);
#endif
}
} // namespace
std::string preparePdfTools(std::stop_token stop) {
  std::string error;
#ifdef _WIN32
  if (!pdfTool(PDFINFO_EXECUTABLE, "pdfinfo", error, stop).empty())
    pdfTool(PDFTOPPM_EXECUTABLE, "pdftoppm", error, stop);
#else
  (void)stop;
#endif
  return error;
}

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
  const auto tool = pdfTool(PDFINFO_EXECUTABLE, "pdfinfo", info.error, stop);
  if (tool.empty())
    return info;
  std::string output;
  if (!run({tool, "-enc", "UTF-8", utf8(fs::absolute(file))},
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
  const auto tool = pdfTool(PDFTOPPM_EXECUTABLE, "pdftoppm", result->error, stop);
  if (tool.empty())
    return result;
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
  if (!run({tool, "-f", std::to_string(page), "-l",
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
