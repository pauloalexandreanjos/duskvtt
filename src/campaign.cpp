#include "campaign.hpp"
#include "event_parser.hpp"

#include <fstream>
#include <iomanip>

namespace vtt {
bool validCampaignName(std::string_view name) {
  return net::validField(name, MaxCampaignNameBytes, net::TextEncoding::Utf8) &&
         name != "." && name != ".." && name.back() != '.' &&
         name.front() != ' ' && name.back() != ' ' &&
         name.find_first_of("<>:\"/\\|?*") == std::string_view::npos;
}

CampaignCreation createCampaignFiles(std::string_view name, uint16_t port,
                                     const std::filesystem::path &root) {
  namespace fs = std::filesystem;
  const auto first = name.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos)
    return {{}, "Enter a campaign name."};
  name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
  if (!net::validField(name, MaxCampaignNameBytes, net::TextEncoding::Utf8))
    return {{},
            "Campaign name: use valid UTF-8 text (1-128 bytes, no control "
            "characters)."};
  if (name == "." || name == ".." || name.back() == '.' ||
      name.find_first_of("<>:\"/\\|?*") != std::string_view::npos)
    return {{},
            "Use a folder name without / \\ < > : \" | ? * or a trailing dot."};
  std::error_code error;
  const auto base =
      root.empty() ? fs::current_path(error) : fs::absolute(root, error);
  if (error)
    return {{}, "Could not locate the campaign directory: " + error.message()};
  const auto directory =
      base / fs::path(std::u8string(name.begin(), name.end()));
  if (!fs::create_directory(directory, error)) {
    if (!error || error == std::errc::file_exists)
      return {{},
              "A file or folder with this campaign name already exists. Choose "
              "another name."};
    return {{}, "Could not create the campaign folder: " + error.message()};
  }
  const auto manifest = directory / "campaign.json";
  std::ofstream file(manifest, std::ios::binary | std::ios::trunc);
  file << "{\n  \"version\": 1,\n  \"name\": " << std::quoted(std::string(name))
       << ",\n  \"serverPort\": " << port << "\n}\n";
  file.close();
  if (!file) {
    // Remove only files created here, and only remove the directory if empty.
    fs::remove(manifest, error);
    fs::remove(directory, error);
    return {{},
            "Could not save campaign.json. Check free space and folder "
            "permissions."};
  }
  if (!fs::create_directory(directory / "assets", error)) {
    fs::remove(manifest, error);
    fs::remove(directory, error);
    return {{}, "Could not create the campaign assets folder."};
  }
  return {Campaign{std::string(name), directory}, {}};
}

CampaignCreation createClientCampaignFiles(std::string_view name,
                                           std::string_view server,
                                           const std::filesystem::path &root) {
  namespace fs = std::filesystem;
  if (!validCampaignName(name) || !net::validField(server, 64))
    return {{}, "Invalid campaign details received from the server."};
  std::error_code error;
  auto base =
      root.empty() ? fs::current_path(error) : fs::absolute(root, error);
  if (error)
    return {{}, "Could not locate the client campaign folder."};
  const std::string folder = std::string(name) + "-client";
  const auto directory =
      base / fs::path(std::u8string(folder.begin(), folder.end()));
  const auto marker = directory / ".duskvtt-client";
  const auto identity = "DuskVTT client cache 1\n" + std::string(name) + "\n" +
                        std::string(server) + "\n";
  const auto status = fs::symlink_status(directory, error);
  const bool exists = fs::exists(status);
  if (error && error != std::errc::no_such_file_or_directory)
    return {{}, "Could not inspect the client campaign folder."};
  error.clear();
  if (exists) {
    if (!fs::is_directory(status) || fs::is_symlink(status) ||
        !fs::is_regular_file(fs::symlink_status(marker, error)) || error)
      return {{},
              "The client campaign folder already exists and is not a client "
              "cache."};
    std::ifstream file(marker, std::ios::binary);
    std::string saved(identity.size() + 1, '\0');
    file.read(saved.data(), static_cast<std::streamsize>(saved.size()));
    saved.resize(static_cast<size_t>(file.gcount()));
    if (saved != identity)
      return {{},
              "The client campaign folder belongs to another campaign server."};
  } else {
    if (!fs::create_directory(directory, error))
      return {{},
              "Could not create the client campaign folder: " +
                  error.message()};
    std::ofstream ownership(marker, std::ios::binary);
    ownership << identity;
    ownership.close();
    std::ofstream metadata(directory / "campaign.json", std::ios::binary);
    metadata << "{\n  \"version\": 1,\n  \"name\": "
             << std::quoted(std::string(name))
             << ",\n  \"client\": true,\n  \"server\": "
             << std::quoted(std::string(server)) << "\n}\n";
    metadata.close();
    if (!ownership || !metadata) {
      fs::remove(marker, error);
      fs::remove(directory / "campaign.json", error);
      fs::remove(directory, error);
      return {{}, "Could not save the client campaign metadata."};
    }
  }
  const auto assets = directory / "assets";
  auto assetsStatus = fs::symlink_status(assets, error);
  if (!fs::exists(assetsStatus)) {
    error.clear();
    if (!fs::create_directory(assets, error))
      return {{}, "Could not create the client assets folder."};
  } else if (error || !fs::is_directory(assetsStatus) ||
             fs::is_symlink(assetsStatus))
    return {{}, "The client assets folder must be a directory, not a link."};
  return {Campaign{std::string(name), directory}, {}};
}
} // namespace vtt
