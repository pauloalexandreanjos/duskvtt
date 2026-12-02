#include "campaign.hpp"
#include "json_reader.hpp"

#include <fstream>
#include <set>

namespace vtt {

CampaignLoad loadCampaignFiles(const std::filesystem::path &manifest) {
  namespace fs = std::filesystem;
  std::error_code ec;
  // A file picker may return a symlink. Resolve the manifest itself so assets
  // stay alongside the actual saved campaign, including after a folder move.
  const auto path = fs::canonical(manifest, ec);
  if (ec || !fs::is_regular_file(path, ec) || ec)
    return {{}, 0, "Could not open the selected campaign JSON file."};
  const auto directory = path.parent_path();
  const auto marker = fs::symlink_status(directory / ".duskvtt-client", ec);
  if (ec && ec != std::errc::no_such_file_or_directory)
    return {{}, 0, "Could not inspect the campaign folder."};
  if (fs::exists(marker))
    return {{}, 0, "This is a player cache. Select the DM's campaign.json."};
  ec.clear();
  constexpr size_t MaxManifestBytes = 16 * 1024;
  const auto size = fs::file_size(path, ec);
  if (ec || !size || size > MaxManifestBytes)
    return {{}, 0, "Campaign JSON must be a nonempty file of at most 16 KiB."};
  std::ifstream input(path, std::ios::binary);
  std::string text(MaxManifestBytes + 1, '\0');
  input.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<size_t>(input.gcount()));
  if (!input.eof() || input.bad() || text.empty() ||
      text.size() > MaxManifestBytes)
    return {{}, 0, "Could not read the campaign JSON file."};
  // UTF-8 BOMs are common in files edited on Windows.
  std::string_view json(text);
  if (json.starts_with("\xef\xbb\xbf"))
    json.remove_prefix(3);
  detail::JsonReader reader(json);
  const auto invalid = []() -> CampaignLoad {
    return {
        {}, 0, "Invalid campaign.json. Expected version, name and serverPort."};
  };
  if (!reader.consume('{'))
    return invalid();
  std::set<std::string> fields;
  std::optional<std::string> name;
  std::optional<uint32_t> version, port;
  bool client = false;
  if (!reader.consume('}')) {
    do {
      auto key = reader.string();
      if (!key || !fields.insert(*key).second || !reader.consume(':'))
        return invalid();
      if (*key == "name") {
        name = reader.string();
        if (!name)
          return invalid();
      } else if (*key == "version") {
        version = reader.integer();
        if (!version)
          return invalid();
      } else if (*key == "serverPort") {
        port = reader.integer();
        if (!port)
          return invalid();
      } else if (*key == "client") {
        auto flag = reader.boolean();
        if (!flag)
          return invalid();
        client = *flag;
      } else
        return invalid();
      if (reader.consume('}'))
        break;
      if (!reader.consume(','))
        return invalid();
    } while (true);
  }
  if (!reader.end())
    return invalid();
  if (client)
    return {{}, 0, "This is a player cache. Select the DM's campaign.json."};
  if (!version || !name || !port)
    return invalid();
  if (*version != 1)
    return {{}, 0, "Unsupported campaign file version."};
  if (!validCampaignName(*name))
    return {{}, 0, "The saved campaign name is invalid."};
  if (!*port || *port > 65535)
    return {{}, 0, "The saved server port must be between 1 and 65535."};
  const auto assets = fs::symlink_status(directory / "assets", ec);
  if (ec == std::errc::no_such_file_or_directory)
    ec.clear();
  if (ec || (fs::exists(assets) &&
             (!fs::is_directory(assets) || fs::is_symlink(assets))))
    return {
        {}, 0, "The campaign assets folder must be a directory, not a link."};
  return {
      Campaign{std::move(*name), directory}, static_cast<uint16_t>(*port), {}};
}
} // namespace vtt
