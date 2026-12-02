#pragma once

#include "vtt_events.hpp"
#include <deque>

namespace vtt {
// Only accepted campaign chat is archived; local logs/private errors stay
// local.
class CampaignChatHistory {
public:
  bool open(const Campaign &campaign, std::string &error);
  bool append(const ChatMessage &message, std::string &error);
  void clear() {
    campaign_.reset();
    messages_.clear();
  }
  const std::deque<ChatMessage> &messages() const { return messages_; }
  ChatHistorySnapshot snapshot() const;

private:
  bool save(std::string &error) const;
  std::optional<Campaign> campaign_;
  std::deque<ChatMessage> messages_;
};
} // namespace vtt
