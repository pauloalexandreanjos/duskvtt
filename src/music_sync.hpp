#pragma once
#include "event_parser.hpp"
#include "music.hpp"
#include <bit>
namespace net {
template <> struct EventCodec<vtt::MusicState> {
  static constexpr EventType type = EventType::VTT_MUSIC;
  static bool serialize(Packet &p, const vtt::MusicState &e) {
    return vtt::validMusicState(e) && p.writeU64(e.revision) &&
           p.writeU8(uint8_t(e.playback)) &&
           p.writeU16(uint16_t(e.track.size())) &&
           p.writeBytes(
               std::span(reinterpret_cast<const uint8_t *>(e.track.data()),
                         e.track.size())) &&
           p.writeU64(std::bit_cast<uint64_t>(e.position)) &&
           p.writeU64(std::bit_cast<uint64_t>(e.duration)) &&
           p.writeU64(std::bit_cast<uint64_t>(e.volume));
  }
  static std::optional<vtt::MusicState> deserialize(Packet &p) {
    vtt::MusicState e;
    uint8_t playback;
    uint16_t length;
    uint64_t position, duration, volume;
    if (!p.readU64(e.revision) || !p.readU8(playback) || !p.readU16(length) ||
        length > vtt::MaxAssetPathBytes)
      return {};
    e.track.resize(length);
    if (!p.readBytes(
            std::span(reinterpret_cast<uint8_t *>(e.track.data()), length)) ||
        !p.readU64(position) || !p.readU64(duration) || !p.readU64(volume) ||
        p.remaining())
      return {};
    e.playback = vtt::MusicPlayback(playback);
    e.position = std::bit_cast<double>(position);
    e.duration = std::bit_cast<double>(duration);
    e.volume = std::bit_cast<double>(volume);
    return vtt::validMusicState(e) ? std::optional{e} : std::nullopt;
  }
};
} // namespace net
