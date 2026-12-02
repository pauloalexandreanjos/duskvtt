#pragma once

#include "campaign.hpp"
#include "dice_types.hpp"
#include "event_parser.hpp"
#include "player_colors.hpp"
#include <vector>

namespace vtt {
constexpr uint16_t DefaultPort = 20912;
constexpr size_t MaxPlayers = 16, MaxChatHistory = 200;
constexpr size_t MaxCampaignChatHistory = 1000, LoginChatHistory = 100;
constexpr size_t MaxChatRecordBytes = 512;
struct Player {
  uint64_t id = 0;
  net::FixedText<32> name;
  constexpr PlayerColor color() const { return colorForPlayer(id); }
  bool operator==(const Player &) const = default;
};
struct Join {
  net::FixedText<32> name;
};
struct Welcome {
  uint64_t id = 0;
  net::FixedText<MaxCampaignNameBytes> campaign;
};
struct Roster {
  std::vector<Player> players;
};
struct ChatSubmit {
  net::FixedText<256> text;
};
// Only server-to-client messages carry a kind. ChatSubmit is always plain text.
enum class ChatKind : uint8_t { Player = 0, System = 1, Roll = 2 };
struct ChatMessage {
  Player sender;
  net::FixedText<256> text;
  ChatKind kind = ChatKind::Player;
  std::vector<DiceTerm> dice;
  std::vector<uint16_t> results;
  bool operator==(const ChatMessage &) const = default;
};
struct Reject {
  net::FixedText<256> reason;
};
struct ChatHistorySnapshot {
  std::vector<ChatMessage> messages;
};
} // namespace vtt

namespace net {
template <> struct EventCodec<vtt::Join> {
  static constexpr EventType type = EventType::VTT_JOIN;
  static bool serialize(Packet &p, const vtt::Join &e) {
    return writeField(p, e.name);
  }
  static std::optional<vtt::Join> deserialize(Packet &p) {
    auto name = readField<32>(p);
    if (!name)
      return {};
    return vtt::Join{*name};
  }
};
template <> struct EventCodec<vtt::Welcome> {
  static constexpr EventType type = EventType::VTT_WELCOME;
  static bool serialize(Packet &p, const vtt::Welcome &e) {
    return e.id && p.writeU64(e.id) &&
           (e.campaign.view().empty() ||
            (vtt::validCampaignName(e.campaign.view()) &&
             writeField(p, e.campaign, TextEncoding::Utf8)));
  }
  static std::optional<vtt::Welcome> deserialize(Packet &p) {
    uint64_t id;
    if (!p.readU64(id) || !id)
      return {};
    vtt::Welcome result{id};
    if (p.remaining()) {
      auto campaign = readField<vtt::MaxCampaignNameBytes>(p, TextEncoding::Utf8);
      if (!campaign || !vtt::validCampaignName(campaign->view()))
        return {};
      result.campaign = *campaign;
    }
    return result;
  }
};
template <> struct EventCodec<vtt::Roster> {
  static constexpr EventType type = EventType::VTT_ROSTER;
  static bool serialize(Packet &p, const vtt::Roster &e) {
    if (e.players.empty() || e.players.size() > vtt::MaxPlayers + 1)
      return false;
    if (!p.writeU8(static_cast<uint8_t>(e.players.size())))
      return false;
    for (const auto &player : e.players)
      if (!p.writeU64(player.id) || !writeField(p, player.name))
        return false;
    return true;
  }
  static std::optional<vtt::Roster> deserialize(Packet &p) {
    uint8_t size;
    if (!p.readU8(size) || !size || size > vtt::MaxPlayers + 1)
      return {};
    vtt::Roster roster;
    for (uint8_t i = 0; i < size; ++i) {
      uint64_t id;
      if (!p.readU64(id))
        return {};
      auto name = readField<32>(p);
      if (!name)
        return {};
      for (const auto &existing : roster.players)
        if (existing.id == id || existing.name == *name)
          return {};
      roster.players.push_back({id, *name});
    }
    return roster;
  }
};
template <> struct EventCodec<vtt::ChatSubmit> {
  static constexpr EventType type = EventType::VTT_CHAT_SUBMIT;
  static bool serialize(Packet &p, const vtt::ChatSubmit &e) {
    return writeField(p, e.text, TextEncoding::Utf8);
  }
  static std::optional<vtt::ChatSubmit> deserialize(Packet &p) {
    auto text = readField<256>(p, TextEncoding::Utf8);
    if (!text)
      return {};
    return vtt::ChatSubmit{*text};
  }
};
template <> struct EventCodec<vtt::ChatMessage> {
  static constexpr EventType type = EventType::VTT_CHAT_MESSAGE;
  static bool serialize(Packet &p, const vtt::ChatMessage &e) {
    if (e.kind != vtt::ChatKind::Player && e.kind != vtt::ChatKind::System &&
        e.kind != vtt::ChatKind::Roll)
      return false;
    if (!e.dice.empty() &&
        (e.kind != vtt::ChatKind::Roll || !vtt::validDiceTerms(e.dice)))
      return false;
    if (!e.results.empty() &&
        (e.kind != vtt::ChatKind::Roll || !vtt::validDiceResults(e.dice, e.results)))
      return false;
    if (!(p.writeU64(e.sender.id) && writeField(p, e.sender.name) &&
          writeField(p, e.text, TextEncoding::Utf8) &&
          (e.kind == vtt::ChatKind::Player ||
           p.writeU8(static_cast<uint8_t>(e.kind)))))
      return false;
    if (e.dice.empty())
      return true;
    // Zero distinguishes a term list from the older single-side-count field.
    if (!p.writeU16(0) || !p.writeU8(static_cast<uint8_t>(e.dice.size())))
      return false;
    for (const auto &term : e.dice)
      if (!p.writeU8(term.count) || !p.writeU16(term.sides))
        return false;
    if (!e.results.empty()) {
      if (!p.writeU8(static_cast<uint8_t>(e.results.size())))
        return false;
      for (const auto value : e.results)
        if (!p.writeU16(value))
          return false;
    }
    return true;
  }
  static std::optional<vtt::ChatMessage> deserialize(Packet &p) {
    uint64_t id;
    if (!p.readU64(id))
      return {};
    auto name = readField<32>(p);
    auto text = readField<256>(p, TextEncoding::Utf8);
    if (!name || !text)
      return {};
    auto kind = vtt::ChatKind::Player;
    if (p.remaining()) {
      uint8_t value;
      if (!p.readU8(value) ||
          (value != static_cast<uint8_t>(vtt::ChatKind::System) &&
           value != static_cast<uint8_t>(vtt::ChatKind::Roll)))
        return {};
      kind = static_cast<vtt::ChatKind>(value);
    }
    std::vector<vtt::DiceTerm> dice;
    if (p.remaining()) {
      uint16_t sides;
      if (kind != vtt::ChatKind::Roll || !p.readU16(sides))
        return {};
      if (sides) {
        dice.push_back({1, sides});
      } else {
        uint8_t terms;
        if (!p.readU8(terms) || !terms || terms > vtt::MaxRollDice)
          return {};
        for (uint8_t i = 0; i < terms; ++i) {
          uint8_t count;
          if (!p.readU8(count) || !p.readU16(sides))
            return {};
          dice.push_back({count, sides});
        }
      }
      if (!vtt::validDiceTerms(dice))
        return {};
    }
    std::vector<uint16_t> results;
    if (p.remaining()) {
      uint8_t count;
      if (!p.readU8(count) || !count || count > vtt::MaxRollDice)
        return {};
      for (unsigned i = 0; i < count; ++i) {
        uint16_t value;
        if (!p.readU16(value))
          return {};
        results.push_back(value);
      }
      if (!vtt::validDiceResults(dice, results))
        return {};
    }
    return vtt::ChatMessage{{id, *name}, *text, kind, std::move(dice),
                            std::move(results)};
  }
};
template <> struct EventCodec<vtt::Reject> {
  static constexpr EventType type = EventType::VTT_REJECT;
  static bool serialize(Packet &p, const vtt::Reject &e) {
    return writeField(p, e.reason);
  }
  static std::optional<vtt::Reject> deserialize(Packet &p) {
    auto text = readField<256>(p);
    if (!text)
      return {};
    return vtt::Reject{*text};
  }
};
template <> struct EventCodec<vtt::ChatHistorySnapshot> {
  static constexpr EventType type = EventType::VTT_CHAT_HISTORY;
  static bool serialize(Packet &p, const vtt::ChatHistorySnapshot &e) {
    if (e.messages.size() > vtt::LoginChatHistory ||
        !p.writeU8(static_cast<uint8_t>(e.messages.size())))
      return false;
    EventParser parser;
    for (const auto &message : e.messages) {
      const auto record = parser.serialize(message);
      if (!record || record->size() > vtt::MaxChatRecordBytes ||
          !p.writeU16(static_cast<uint16_t>(record->size())) ||
          !p.writeBytes(record->bytes()))
        return false;
    }
    return true;
  }
  static std::optional<vtt::ChatHistorySnapshot> deserialize(Packet &p) {
    uint8_t count;
    if (!p.readU8(count) || count > vtt::LoginChatHistory)
      return {};
    EventParser parser;
    vtt::ChatHistorySnapshot snapshot;
    for (unsigned i = 0; i < count; ++i) {
      uint16_t length;
      if (!p.readU16(length) || length < Packet::headerSize ||
          length > vtt::MaxChatRecordBytes || length > p.remaining())
        return {};
      std::vector<uint8_t> bytes(length);
      if (!p.readBytes(bytes))
        return {};
      auto record = Packet::view(bytes);
      auto message = record ? parser.parse<vtt::ChatMessage>(*record)
                            : std::nullopt;
      if (!message)
        return {};
      snapshot.messages.push_back(std::move(*message));
    }
    return snapshot;
  }
};
} // namespace net
