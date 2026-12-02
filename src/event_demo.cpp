#include "demo_events.hpp"
#include "enet_network.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

using namespace net;
using namespace std::chrono_literals;

int main() {
  if (enet_initialize() != 0) return 1;
  ENetAddress bind{};
  bind.host = ENET_HOST_ANY;
  bind.port = 0;
  ENetHost *server = enet_host_create(&bind, 4, 1, 0, 0);
  ENetHost *client = enet_host_create(nullptr, 1, 1, 0, 0);
  if (!server || !client) {
    if (client) enet_host_destroy(client);
    if (server) enet_host_destroy(server);
    enet_deinitialize();
    return 1;
  }

  EventManager<64, LoginEvent, AuthorizationEvent, PingEvent> manager;
  std::atomic<bool> stop = false;
  std::atomic<bool> failed = false;
  const auto deadline = std::chrono::steady_clock::now() + 5s;

  std::thread networkThread([&] {
    PeerSessions sessions;
    while (!stop && std::chrono::steady_clock::now() < deadline) {
      ENetEvent event{};
      int count = enet_host_service(server, &event, 5);
      if (count < 0) { failed = true; break; }
      if (!count) continue;
      if (event.type == ENET_EVENT_TYPE_CONNECT)
        sessions.connect(event.peer);
      else if (event.type == ENET_EVENT_TYPE_DISCONNECT)
        sessions.disconnect(event.peer);
      else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        if (receivePacket(event, sessions, manager) != RouteResult::queued)
          failed = true;
        enet_packet_destroy(event.packet);
      }
    }
  });

  std::thread clientThread([&] {
    ENetAddress destination{};
    destination.port = server->address.port;
    if (enet_address_set_host(&destination, "127.0.0.1") != 0) {
      failed = true;
      return;
    }
    ENetPeer *peer = enet_host_connect(client, &destination, 1, 0);
    if (!peer) { failed = true; return; }
    EventParser parser;
    bool sent = false;
    while (!stop && std::chrono::steady_clock::now() < deadline) {
      ENetEvent event{};
      int count = enet_host_service(client, &event, 5);
      if (count < 0) { failed = true; break; }
      if (!count) continue;
      if (event.type == ENET_EVENT_TYPE_CONNECT && !sent) {
        auto login = parser.serialize(LoginEvent{"alice", "demo-password"});
        auto ping = parser.serialize(PingEvent{42});
        if (!login || !ping || !sendPacket(peer, *login) ||
            !sendPacket(peer, *ping)) failed = true;
        sent = true;
      } else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        enet_packet_destroy(event.packet);
      }
    }
  });

  bool handledLogin = false, handledPing = false;
  while (!failed && std::chrono::steady_clock::now() < deadline &&
         !(handledLogin && handledPing)) {
    // This thread is the game processing thread. ENet never runs a handler.
    manager.drain();
    for (const auto &item : manager.buffer<LoginEvent>()) {
      std::cout << "LOGIN session=" << item.sessionId
                << " username=" << item.event.username.view() << '\n';
      handledLogin = true;
    }
    for (const auto &item : manager.buffer<PingEvent>()) {
      std::cout << "PING session=" << item.sessionId
                << " sequence=" << item.event.sequence << '\n';
      handledPing = true;
    }
    std::this_thread::sleep_for(1ms);
  }

  stop = true;
  clientThread.join();
  networkThread.join();
  enet_host_destroy(client);
  enet_host_destroy(server);
  enet_deinitialize();
  return handledLogin && handledPing && !failed ? 0 : 1;
}
