#include "queues.hpp"

#include <gtest/gtest.h>

#include <string>
#include <thread>
#include <vector>

TEST(SPSCQueueTest, EmptyPopFailsWithoutChangingOutput) {
  SPSCQueue<int, 4> queue;
  int value = 42;

  EXPECT_FALSE(queue.pop(value));
  EXPECT_EQ(value, 42);
}

TEST(SPSCQueueTest, HoldsOneFewerItemThanItsSize) {
  SPSCQueue<int, 4> queue;

  EXPECT_TRUE(queue.push(1));
  EXPECT_TRUE(queue.push(2));
  EXPECT_TRUE(queue.push(3));
  EXPECT_FALSE(queue.push(4));

  int value = 0;
  ASSERT_TRUE(queue.pop(value));
  EXPECT_EQ(value, 1);
  ASSERT_TRUE(queue.pop(value));
  EXPECT_EQ(value, 2);
  ASSERT_TRUE(queue.pop(value));
  EXPECT_EQ(value, 3);
  EXPECT_FALSE(queue.pop(value));
}

TEST(SPSCQueueTest, PreservesOrderAcrossWraparound) {
  SPSCQueue<std::string, 4> queue;
  ASSERT_TRUE(queue.push("first"));
  ASSERT_TRUE(queue.push("second"));
  ASSERT_TRUE(queue.push("third"));

  std::string value;
  ASSERT_TRUE(queue.pop(value));
  EXPECT_EQ(value, "first");
  ASSERT_TRUE(queue.pop(value));
  EXPECT_EQ(value, "second");

  ASSERT_TRUE(queue.push("fourth"));
  ASSERT_TRUE(queue.push("fifth"));
  EXPECT_FALSE(queue.push("sixth"));

  for (const char *expected : {"third", "fourth", "fifth"}) {
    ASSERT_TRUE(queue.pop(value));
    EXPECT_EQ(value, expected);
  }
  EXPECT_FALSE(queue.pop(value));
}

TEST(SPSCQueueTest, TransfersItemsInOrderBetweenThreads) {
  constexpr int itemCount = 10000;
  SPSCQueue<int, 8> queue;
  std::vector<int> received(itemCount);

  std::thread producer([&] {
    for (int i = 0; i < itemCount; ++i) {
      while (!queue.push(i))
        std::this_thread::yield();
    }
  });
  std::thread consumer([&] {
    for (int &value : received) {
      while (!queue.pop(value))
        std::this_thread::yield();
    }
  });

  producer.join();
  consumer.join();
  for (int i = 0; i < itemCount; ++i) {
    if (received[i] != i) {
      ADD_FAILURE() << "Item " << i << " was " << received[i];
      break;
    }
  }
}
