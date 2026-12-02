#include "app_settings.hpp"
#include "vtt_session.hpp"

#include <atomic>
#include <chrono>
#include <fstream>
#include <vector>

namespace app_config {
namespace {
std::string trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos)
    return {};
  return std::string(
      text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

bool validName(std::string_view name) {
  return net::validField(name, 32) && name != "DM" && name != "Dm" &&
         name != "dM" && name != "dm";
}

bool readIni(const std::filesystem::path &directory, std::string &contents,
             std::string &error) {
  error.clear();
  if (directory.empty()) {
    error = "Could not locate the application folder for vtt.ini.";
    return false;
  }
  const auto path = directory / "vtt.ini";
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && status.type() == std::filesystem::file_type::not_found))
    return true;
  if (ec || !std::filesystem::is_regular_file(status)) {
    error = "Could not read vtt.ini in the application folder.";
    return false;
  }
  const auto size = std::filesystem::file_size(path, ec);
  if (ec || size > 64 * 1024) {
    error = "Could not read vtt.ini: invalid file size.";
    return false;
  }
  std::ifstream file(path, std::ios::binary);
  contents.resize(static_cast<size_t>(size));
  if (!file ||
      !file.read(contents.data(), static_cast<std::streamsize>(size))) {
    error = "Could not read vtt.ini in the application folder.";
    return false;
  }
  return true;
}

struct Entry {
  std::string section, key, value;
  bool found = false;
};

// Keep original lines for comments and settings owned by other features.
template <typename Visitor>
void visitIni(std::string_view contents, Visitor visitor) {
  std::string section;
  for (size_t offset = 0; offset < contents.size();) {
    const auto end = contents.find('\n', offset);
    const auto length = end == std::string_view::npos ? contents.size() - offset
                                                      : end - offset + 1;
    const auto raw = contents.substr(offset, length);
    auto line = trim(raw);
    if (offset == 0 && line.starts_with("\xef\xbb\xbf"))
      line = trim(std::string_view(line).substr(3));
    offset += length;
    bool header = line.size() >= 2 && line.front() == '[' && line.back() == ']';
    if (header)
      section = trim(std::string_view(line).substr(1, line.size() - 2));
    std::string key, value;
    if (!header && !line.empty() && line.front() != ';' &&
        line.front() != '#') {
      const auto equals = line.find('=');
      if (equals != std::string::npos) {
        key = trim(std::string_view(line).substr(0, equals));
        value = trim(std::string_view(line).substr(equals + 1));
      }
    }
    visitor(raw, section, key, value, header);
  }
}

bool saveEntries(const std::filesystem::path &directory,
                 std::vector<Entry> entries, std::string &error) {
  std::string original;
  if (!readIni(directory, original, error))
    return false;
  std::string result;
  if (original.empty())
    result = "[application]\nopened=true\n";
  const std::string newline =
      original.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  std::string currentSection;
  auto append = [&](const std::string &line) {
    if (!result.empty() && result.back() != '\n')
      result += newline;
    result += line + newline;
  };
  auto flush = [&] {
    for (auto &entry : entries) {
      if (entry.section == currentSection && !entry.found) {
        append(entry.key + "=" + entry.value);
        entry.found = true;
      }
    }
  };
  visitIni(original, [&](auto raw, const auto &section, const auto &key,
                         const auto &, bool header) {
    if (header) {
      flush();
      currentSection = section;
    }
    for (auto &entry : entries) {
      if (!key.empty() && entry.section == section && entry.key == key) {
        append(entry.key + "=" + entry.value);
        entry.found = true;
        return;
      }
    }
    result += raw;
  });
  flush();
  for (auto &entry : entries) {
    if (!entry.found) {
      currentSection = entry.section;
      append("[" + currentSection + "]");
      flush();
    }
  }
  if (result == original)
    return true;

  static std::atomic_uint64_t sequence{0};
  const auto temporary =
      directory /
      ("vtt.ini.tmp-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(sequence++));
  std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
  file.write(result.data(), static_cast<std::streamsize>(result.size()));
  file.close();
  std::error_code ec;
  if (file)
    std::filesystem::rename(temporary, directory / "vtt.ini", ec);
  if (!file || ec) {
    std::filesystem::remove(temporary, ec);
    error = "Could not save vtt.ini in the application folder.";
    return false;
  }
  return true;
}
} // namespace

Settings loadSettings(const std::filesystem::path &directory,
                      std::string &error) {
  Settings settings;
  std::string contents;
  if (!readIni(directory, contents, error))
    return settings;
  visitIni(contents, [&](auto, const auto &section, const auto &key,
                         const auto &value, bool) {
    if (section == "player" && key == "name")
      settings.playerName = validName(value) ? value : "";
    else if (section == "player" && key == "address")
      settings.playerAddress =
          vtt::parseEndpoint(value) ? value : Settings{}.playerAddress;
    else if (section == "dm" && key == "name")
      settings.dmName = vtt::parseDmName(value).value_or(Settings{}.dmName);
    else if (section == "dm" && key == "port")
      settings.dmPort = vtt::parsePort(value).value_or(Settings{}.dmPort);
    else if (section == "music" && key == "show_now_playing")
      settings.showNowPlaying = value != "false" && value != "0";
  });
  return settings;
}

bool saveNowPlayingVisibility(const std::filesystem::path &directory, bool show,
                              std::string &error) {
  error.clear();
  return saveEntries(directory,
                     {{"music", "show_now_playing", show ? "true" : "false"}},
                     error);
}

bool savePlayerSettings(const std::filesystem::path &directory,
                        std::string_view name, std::string_view address,
                        std::string &error) {
  error.clear();
  const auto cleanedName = trim(name);
  const auto endpoint = vtt::parseEndpoint(trim(address));
  if (!validName(cleanedName) || !endpoint) {
    error = "Invalid player name or address for vtt.ini.";
    return false;
  }
  return saveEntries(directory,
                     {{"player", "name", cleanedName},
                      {"player", "address",
                       endpoint->ip + ":" + std::to_string(endpoint->port)}},
                     error);
}

bool saveDmPort(const std::filesystem::path &directory, uint16_t port,
                std::string &error) {
  error.clear();
  if (!port) {
    error = "Invalid DM port for vtt.ini.";
    return false;
  }
  return saveEntries(directory, {{"dm", "port", std::to_string(port)}}, error);
}

bool saveDmSettings(const std::filesystem::path &directory, std::string_view name,
                    uint16_t port, std::string &error) {
  error.clear();
  const auto cleanedName = vtt::parseDmName(name);
  if (!cleanedName || !port) {
    error = "Invalid DM name or port for vtt.ini.";
    return false;
  }
  return saveEntries(directory,
                     {{"dm", "name", *cleanedName},
                      {"dm", "port", std::to_string(port)}}, error);
}
} // namespace app_config
