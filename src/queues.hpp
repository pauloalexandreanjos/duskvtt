
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>
#include <vector>

template <typename T, size_t SIZE> class SPSCQueue {
public:
  bool push(const T &item) { return pushImpl(item); }
  bool push(T &&item) { return pushImpl(std::move(item)); }

  bool pop(T &item) {
    size_t h = head.load(std::memory_order_relaxed);

    if (h == tail.load(std::memory_order_acquire)) {
      return false; // empty
    }

    item = std::move(buffer[h]);
    head.store((h + 1) & (SIZE - 1), std::memory_order_release);
    return true;
  }

private:
  template <typename U> bool pushImpl(U &&item) {
    static_assert(SIZE >= 2);
    static_assert((SIZE & (SIZE - 1)) == 0);

    size_t t = tail.load(std::memory_order_relaxed);
    size_t next = (t + 1) & (SIZE - 1);

    if (next == head.load(std::memory_order_acquire)) {
      return false; // full
    }

    buffer[t] = std::forward<U>(item);
    tail.store(next, std::memory_order_release);
    return true;
  }

  alignas(std::hardware_destructive_interference_size) std::atomic<size_t> head{
      0};
  alignas(std::hardware_destructive_interference_size) std::atomic<size_t> tail{
      0};
  T buffer[SIZE];
};

class FixedBuffer {
public:
  explicit FixedBuffer(size_t size = 8192) : m_buffer(size) {}

  size_t readable() const { return m_write - m_read; }

  size_t writable() const { return m_buffer.size() - m_write; }

  uint8_t *writePtr() { return m_buffer.data() + m_write; }

  uint8_t *readPtr() { return m_buffer.data() + m_read; }

  void hasWritten(size_t n) {
    m_write += n;
  }

  bool empty() { return readable() <= 0; }

  void hasRead(size_t n) {
    m_read += n;

    // reset quando vazio
    if (m_read == m_write) {
      m_read = m_write = 0;
    }
  }

private:
  std::vector<uint8_t> m_buffer;
  size_t m_read = 0;
  size_t m_write = 0;
};
