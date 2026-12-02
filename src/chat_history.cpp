#include "chat_history.hpp"

#include <atomic>
#include <chrono>
#include <fstream>

namespace vtt {
namespace {
namespace fs = std::filesystem;
constexpr std::string_view Magic = "DUSKCHAT\x01";
constexpr size_t MaxRecordBytes = MaxChatRecordBytes;
constexpr size_t MaxFileBytes =
    11 + MaxCampaignChatHistory * (2 + MaxRecordBytes);
bool fail(std::string &error, std::string text) {
  error = std::move(text);
  return false;
}
bool regularOrMissing(const fs::path &path) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  return ec == std::errc::no_such_file_or_directory ||
         (!ec && (!fs::exists(status) || fs::is_regular_file(status)));
}
void writeSize(std::ostream &out, size_t size) {
  out.put(static_cast<char>(size >> 8));
  out.put(static_cast<char>(size));
}
std::optional<size_t> readSize(std::istream &in) {
  const auto high = in.get(), low = in.get();
  if (high == std::char_traits<char>::eof() ||
      low == std::char_traits<char>::eof())
    return {};
  return (size_t(high) << 8) | size_t(low);
}
} // namespace

bool CampaignChatHistory::open(const Campaign &campaign, std::string &error) {
  const auto path = campaign.directory / "chat-history.bin";
  if (!regularOrMissing(path))
    return fail(error, "Chat history must be a regular file, not a link.");
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && !fs::exists(status))) {
    campaign_ = campaign;
    messages_.clear();
    error.clear();
    return true;
  }
  const auto size = fs::file_size(path, ec);
  if (ec || size < Magic.size() + 2 || size > MaxFileBytes)
    return fail(error, "Invalid chat-history.bin size.");
  std::ifstream in(path, std::ios::binary);
  std::string magic(Magic.size(), '\0');
  in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
  const auto count = readSize(in);
  if (magic != Magic || !count || *count > MaxCampaignChatHistory)
    return fail(error, "Invalid or unsupported chat-history.bin.");
  std::deque<ChatMessage> loaded;
  net::EventParser parser;
  for (size_t i = 0; i < *count; ++i) {
    const auto length = readSize(in);
    if (!length || *length < net::Packet::headerSize ||
        *length > MaxRecordBytes)
      return fail(error, "Invalid chat history record.");
    std::vector<uint8_t> bytes(*length);
    in.read(reinterpret_cast<char *>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
    auto packet = net::Packet::view(bytes);
    auto message = packet ? parser.parse<ChatMessage>(*packet) : std::nullopt;
    if (!in || !message)
      return fail(error, "Invalid or truncated chat history record.");
    loaded.push_back(std::move(*message));
  }
  if (in.peek() != std::char_traits<char>::eof() || in.bad())
    return fail(error, "Unexpected trailing chat history data.");
  campaign_ = campaign;
  messages_ = std::move(loaded);
  error.clear();
  return true;
}

bool CampaignChatHistory::append(const ChatMessage &message,
                                 std::string &error) {
  net::EventParser parser;
  const auto record = parser.serialize(message);
  if (!record || record->size() > MaxRecordBytes)
    return fail(error, "Invalid campaign chat message.");
  messages_.push_back(message);
  if (messages_.size() > MaxCampaignChatHistory)
    messages_.pop_front();
  return save(error);
}

ChatHistorySnapshot CampaignChatHistory::snapshot() const {
  const auto count = std::min(messages_.size(), LoginChatHistory);
  return {std::vector<ChatMessage>(
      messages_.end() - static_cast<std::ptrdiff_t>(count), messages_.end())};
}

bool CampaignChatHistory::save(std::string &error) const {
  error.clear();
  if (!campaign_)
    return true;
  const auto path = campaign_->directory / "chat-history.bin";
  if (!regularOrMissing(path))
    return fail(
        error,
        "Could not save chat history: destination is not a regular file.");
  static std::atomic<uint64_t> sequence{0};
  const auto temporary =
      campaign_->directory /
      (".chat-history-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "-" + std::to_string(sequence.fetch_add(1)) + ".tmp");
  std::error_code ec;
  if (fs::exists(fs::symlink_status(temporary, ec)))
    return fail(error, "Could not create a chat history temporary file.");
  std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
  out.write(Magic.data(), static_cast<std::streamsize>(Magic.size()));
  writeSize(out, messages_.size());
  net::EventParser parser;
  for (const auto &message : messages_) {
    const auto record = parser.serialize(message);
    if (!record || record->size() > MaxRecordBytes) {
      out.setstate(std::ios::failbit);
      break;
    }
    writeSize(out, record->size());
    out.write(reinterpret_cast<const char *>(record->bytes().data()),
              static_cast<std::streamsize>(record->size()));
  }
  out.close();
  if (!out) {
    fs::remove(temporary, ec);
    return fail(error, "Could not save chat history. Check folder permissions "
                       "and free space.");
  }
  fs::rename(temporary, path, ec);
  if (ec) {
    fs::remove(temporary, ec);
    return fail(error, "Could not replace chat-history.bin.");
  }
  return true;
}
} // namespace vtt
