#pragma once

#include "event_manager.hpp"

#include <enet/enet.h>

#include <cstdint>
#include <optional>
#include <unordered_map>

namespace net {

// Owned by the ENet service thread. Peer pointers are never exposed as client IDs.
class PeerSessions {
public:
  uint64_t connect(ENetPeer *peer) {
    auto [it, inserted] = sessions_.try_emplace(peer, nextId_);
    if (inserted) ++nextId_;
    return it->second;
  }
  void disconnect(ENetPeer *peer) { sessions_.erase(peer); }
  std::optional<uint64_t> session(ENetPeer *peer) const {
    auto it = sessions_.find(peer);
    if (it == sessions_.end()) return std::nullopt;
    return it->second;
  }
private:
  uint64_t nextId_ = 1;
  std::unordered_map<ENetPeer *, uint64_t> sessions_;
};

inline bool sendPacket(ENetPeer *peer, const Packet &packet) {
  ENetPacket *wire = enet_packet_create(packet.bytes().data(), packet.size(),
                                       ENET_PACKET_FLAG_RELIABLE);
  if (!wire) return false;
  if (enet_peer_send(peer, 0, wire) == 0) return true;
  enet_packet_destroy(wire);
  return false;
}

// Does not destroy event.packet; caller owns ENet event cleanup.
template <typename Manager>
RouteResult receivePacket(const ENetEvent &event, const PeerSessions &sessions,
                          Manager &manager) {
  if (event.type != ENET_EVENT_TYPE_RECEIVE || !event.packet)
    return RouteResult::malformed;
  auto id = sessions.session(event.peer);
  if (!id) return RouteResult::unknownSession;
  auto packet = Packet::view(std::span<const uint8_t>(event.packet->data,
                                                     event.packet->dataLength));
  if (!packet) return RouteResult::malformed;
  return manager.route(*packet, *id);
}
} // namespace net
