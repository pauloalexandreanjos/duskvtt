#include "event_manager.hpp"
#include "event_parser.hpp"
#include "demo_events.hpp"

#include <gtest/gtest.h>

#include <array>
#include <thread>

using namespace net;

TEST(PacketTest, WritesBigEndianHeaderAndFields) {
  Packet packet(EventType::LOGIN);
  EXPECT_GE(packet.capacity(), 1024u);
  ASSERT_TRUE(packet.writeU16(0x1234));
  ASSERT_TRUE(packet.writeU32(0x01020304));
  const auto bytes = packet.bytes();
  ASSERT_EQ(bytes.size(), Packet::headerSize + 6);
  EXPECT_EQ(bytes[0], 0);
  EXPECT_EQ(bytes[1], Packet::protocolVersion);
  EXPECT_EQ(bytes[2], 0);
  EXPECT_EQ(bytes[3], static_cast<uint8_t>(EventType::LOGIN));
  EXPECT_EQ(bytes[4], 0);
  EXPECT_EQ(bytes[5], 0);
  EXPECT_EQ(bytes[6], 0);
  EXPECT_EQ(bytes[7], 6);
  EXPECT_EQ(bytes[8], 0x12);
  EXPECT_EQ(bytes[9], 0x34);
  EXPECT_EQ(bytes[10], 1);
  EXPECT_EQ(bytes[13], 4);
}

TEST(PacketTest, ExpandsAndRejectsMalformedLengthVersionAndOversize) {
  Packet packet(EventType::LOGIN);
  std::array<uint8_t, 1300> payload{};
  ASSERT_TRUE(packet.writeBytes(payload));
  EXPECT_GT(packet.capacity(), 1024u);
  EXPECT_EQ(packet.size(), Packet::headerSize + payload.size());
  auto bytes = std::vector<uint8_t>(packet.bytes().begin(), packet.bytes().end());
  EXPECT_TRUE(Packet::fromBytes(bytes));
  bytes[7]--;
  EXPECT_FALSE(Packet::fromBytes(bytes));
  bytes[7]++;
  bytes[0]++;
  EXPECT_FALSE(Packet::fromBytes(bytes));
  EXPECT_FALSE(Packet::fromBytes(std::span<const uint8_t>(bytes).first(3)));
  Packet tooLarge(EventType::LOGIN);
  EXPECT_FALSE(tooLarge.writeBytes(std::vector<uint8_t>(Packet::maxPayloadSize + 1)));
}

TEST(PacketTest, ReadsEveryPrimitiveAndRejectsTruncatedReads) {
  Packet outbound(EventType::PING);
  ASSERT_TRUE(outbound.writeU8(0xab));
  ASSERT_TRUE(outbound.writeU16(0x1234));
  ASSERT_TRUE(outbound.writeU32(0x01020304));
  ASSERT_TRUE(outbound.writeU64(0x0102030405060708ULL));
  auto inbound = Packet::fromBytes(outbound.bytes());
  ASSERT_TRUE(inbound);
  uint8_t small = 0;
  uint16_t medium = 0;
  uint32_t large = 0;
  uint64_t largest = 0;
  EXPECT_TRUE(inbound->readU8(small));
  EXPECT_TRUE(inbound->readU16(medium));
  EXPECT_TRUE(inbound->readU32(large));
  EXPECT_TRUE(inbound->readU64(largest));
  EXPECT_EQ(small, 0xab);
  EXPECT_EQ(medium, 0x1234);
  EXPECT_EQ(large, 0x01020304u);
  EXPECT_EQ(largest, 0x0102030405060708ULL);
  EXPECT_FALSE(inbound->readU8(small));
  EXPECT_EQ(inbound->remaining(), 0u);
}

TEST(EventParserTest, RoundTripsAndRejectsWrongTypeAndInvalidFields) {
  EventParser parser;
  LoginEvent login{"alice", "secret"};
  auto wire = parser.serialize(login);
  ASSERT_TRUE(wire);
  auto received = Packet::fromBytes(wire->bytes());
  ASSERT_TRUE(received);
  EXPECT_EQ(parser.parse<LoginEvent>(*received), login);
  EXPECT_FALSE(parser.parse<AuthorizationEvent>(*received));
  EXPECT_FALSE(parser.serialize(LoginEvent{"", "secret"}));
  EXPECT_FALSE(parser.serialize(LoginEvent{std::string(33, 'x'), "secret"}));
  EXPECT_FALSE(parser.serialize(AuthorizationEvent{""}));
  Packet malformed(EventType::LOGIN);
  ASSERT_TRUE(malformed.writeU16(5));
  ASSERT_TRUE(malformed.writeBytes(std::array<uint8_t, 2>{'a', 'b'}));
  EXPECT_FALSE(parser.parse<LoginEvent>(malformed));
  Packet trailing(EventType::AUTHORIZATION);
  ASSERT_TRUE(trailing.writeU16(1));
  ASSERT_TRUE(trailing.writeU8('x'));
  ASSERT_TRUE(trailing.writeU8(42));
  EXPECT_FALSE(parser.parse<AuthorizationEvent>(trailing));
}

TEST(EventManagerTest, DrainsTypedFifoBuffersAndReportsOverflow) {
  EventManager<4, LoginEvent, AuthorizationEvent> manager;
  ASSERT_TRUE(manager.enqueue<LoginEvent>(7, {"a", "one"}));
  ASSERT_TRUE(manager.enqueue<AuthorizationEvent>(8, {"token"}));
  ASSERT_TRUE(manager.enqueue<LoginEvent>(9, {"b", "two"}));
  ASSERT_TRUE(manager.enqueue<LoginEvent>(10, {"c", "three"}));
  EXPECT_FALSE(manager.enqueue<LoginEvent>(11, {"d", "four"}));
  manager.drain();
  auto logins = manager.buffer<LoginEvent>();
  ASSERT_EQ(logins.size(), 3);
  EXPECT_EQ(logins[0].sessionId, 7u);
  EXPECT_EQ(logins[1].event.username.view(), "b");
  EXPECT_EQ(logins[2].sessionId, 10u);
  ASSERT_EQ(manager.buffer<AuthorizationEvent>().size(), 1);
  auto *storage = logins.data();
  manager.drain();
  EXPECT_TRUE(manager.buffer<LoginEvent>().empty());
  ASSERT_TRUE(manager.enqueue<LoginEvent>(12, {"e", "five"}));
  manager.drain();
  EXPECT_EQ(manager.buffer<LoginEvent>().data(), storage);
}

TEST(EventManagerTest, CanAddCodecAndQueueWithoutEditingExistingEvents) {
  EventParser parser;
  EventManager<8, LoginEvent, PingEvent> manager;
  auto packet = parser.serialize(PingEvent{12345});
  ASSERT_TRUE(packet);
  EXPECT_EQ(manager.route(*packet, 55), RouteResult::queued);
  manager.drain();
  ASSERT_EQ(manager.buffer<PingEvent>().size(), 1);
  EXPECT_EQ(manager.buffer<PingEvent>()[0].event.sequence, 12345u);
  EXPECT_EQ(manager.buffer<PingEvent>()[0].sessionId, 55u);
  Packet unsupported(static_cast<EventType>(999));
  EXPECT_EQ(manager.route(unsupported, 55), RouteResult::unsupportedType);
}

TEST(EventManagerTest, TransfersBetweenOneProducerAndOneConsumer) {
  EventManager<64, LoginEvent> manager;
  constexpr uint32_t count = 1000;
  std::thread producer([&] {
    for (uint32_t i = 0; i < count; ++i) {
      while (!manager.enqueue<LoginEvent>(i, {"alice", "secret"}))
        std::this_thread::yield();
    }
  });
  uint32_t received = 0;
  while (received < count) {
    manager.drain();
    for (const auto &item : manager.buffer<LoginEvent>())
      EXPECT_EQ(item.sessionId, received++);
  }
  producer.join();
}
