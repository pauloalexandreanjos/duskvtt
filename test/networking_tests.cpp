#include "enet_network.hpp"

#include <gtest/gtest.h>

#include <array>

using namespace net;

TEST(NetworkingTest, EnetLoopbackDeliversLoginWithServerAssignedSession) {
  ASSERT_EQ(enet_initialize(), 0);
  ENetAddress address{};
  address.host = ENET_HOST_ANY;
  address.port = 0;
  ENetHost *server = enet_host_create(&address, 4, 1, 0, 0);
  ASSERT_NE(server, nullptr);
  ENetHost *client = enet_host_create(nullptr, 1, 1, 0, 0);
  ASSERT_NE(client, nullptr);
  ENetAddress destination{};
  destination.host = ENET_HOST_BROADCAST;
  destination.port = server->address.port;
  ASSERT_EQ(enet_address_set_host(&destination, "127.0.0.1"), 0);
  ENetPeer *peer = enet_host_connect(client, &destination, 1, 0);
  ASSERT_NE(peer, nullptr);

  EventParser parser;
  EventManager<16, LoginEvent, AuthorizationEvent> manager;
  PeerSessions sessions;
  bool sent = false, received = false;
  for (int attempt = 0; attempt < 100 && !received; ++attempt) {
    ENetEvent event{};
    while (enet_host_service(client, &event, 1) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT && !sent) {
        auto packet = parser.serialize(LoginEvent{"alice", "secret"});
        ASSERT_TRUE(packet);
        ASSERT_TRUE(sendPacket(peer, *packet));
        sent = true;
      }
      if (event.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(event.packet);
    }
    while (enet_host_service(server, &event, 1) > 0) {
      if (event.type == ENET_EVENT_TYPE_CONNECT) sessions.connect(event.peer);
      if (event.type == ENET_EVENT_TYPE_RECEIVE) {
        EXPECT_EQ(receivePacket(event, sessions, manager), RouteResult::queued);
        enet_packet_destroy(event.packet);
        received = true;
      }
      if (event.type == ENET_EVENT_TYPE_DISCONNECT) sessions.disconnect(event.peer);
    }
  }
  ASSERT_TRUE(received);
  manager.drain();
  auto events = manager.buffer<LoginEvent>();
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].event.username.view(), "alice");
  EXPECT_NE(events[0].sessionId, 0u);
  enet_host_destroy(client);
  enet_host_destroy(server);
  enet_deinitialize();
}

TEST(NetworkingTest, RejectsMalformedEnetPayload) {
  EventManager<8, LoginEvent> manager;
  PeerSessions sessions;
  ENetPeer peerStorage{};
  ENetPeer *fakePeer = &peerStorage;
  sessions.connect(fakePeer);
  std::array<uint8_t, 3> invalid{1, 2, 3};
  ENetPacket *packet = enet_packet_create(invalid.data(), invalid.size(), 0);
  ASSERT_NE(packet, nullptr);
  ENetEvent event{};
  event.type = ENET_EVENT_TYPE_RECEIVE;
  event.peer = fakePeer;
  event.packet = packet;
  EXPECT_EQ(receivePacket(event, sessions, manager), RouteResult::malformed);
  enet_packet_destroy(packet);
  sessions.disconnect(fakePeer);
  EXPECT_EQ(sessions.session(fakePeer), std::nullopt);
}
