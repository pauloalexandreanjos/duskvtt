#pragma once

#include "event_parser.hpp"
#include "queues.hpp"

#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace net {

enum class RouteResult { queued, malformed, unsupportedType, overflow, unknownSession };

template <typename T> struct EventEnvelope {
  uint64_t sessionId = 0; // Assigned by the server, never read from packet bytes.
  T event{};
};

// One network producer and one game-thread consumer. Each event type has its own
// queue and reusable contiguous tick buffer. Capacity is one less than QueueSize.
template <size_t QueueSize, typename... Events> class EventManager {
  static_assert(QueueSize >= 2 && (QueueSize & (QueueSize - 1)) == 0);
  static_assert(sizeof...(Events) > 0);
  static consteval bool uniqueEventTypes() {
    constexpr EventType types[]{EventCodec<Events>::type...};
    for (size_t i = 0; i < sizeof...(Events); ++i)
      for (size_t j = i + 1; j < sizeof...(Events); ++j)
        if (types[i] == types[j]) return false;
    return true;
  }
  static_assert(uniqueEventTypes(), "Duplicate event type registration");

  template <typename T> struct Store {
    SPSCQueue<EventEnvelope<T>, QueueSize> queue;
    std::vector<EventEnvelope<T>> buffer;
    Store() { buffer.reserve(QueueSize - 1); }
    void drain() {
      buffer.clear();
      EventEnvelope<T> item;
      while (buffer.size() < QueueSize - 1 && queue.pop(item))
        buffer.push_back(std::move(item));
    }
  };

public:
  template <typename T> bool enqueue(uint64_t sessionId, T event) {
    return std::get<Store<T>>(stores_).queue.push({sessionId, std::move(event)});
  }

  void drain() { (std::get<Store<Events>>(stores_).drain(), ...); }

  template <typename T> std::span<const EventEnvelope<T>> buffer() const {
    return std::get<Store<T>>(stores_).buffer;
  }

  RouteResult route(Packet &packet, uint64_t sessionId) {
    if (sessionId == 0) return RouteResult::unknownSession;
    RouteResult result = RouteResult::unsupportedType;
    // The compile-time list is the registration table. Each match has one codec.
    const bool found = ((packet.type() == EventCodec<Events>::type
          ? (result = routeOne<Events>(packet, sessionId), true)
          : false) || ...);
    return found ? result : RouteResult::unsupportedType;
  }

private:
  template <typename T> RouteResult routeOne(Packet &packet, uint64_t sessionId) {
    auto event = parser_.parse<T>(packet);
    if (!event) return RouteResult::malformed;
    return enqueue<T>(sessionId, std::move(*event)) ? RouteResult::queued
                                                    : RouteResult::overflow;
  }
  EventParser parser_;
  std::tuple<Store<Events>...> stores_;
};
} // namespace net
