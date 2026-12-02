#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>

inline void writeMusicFixture(const std::filesystem::path &path,
                              double seconds = 4, uint16_t seed = 0) {
  std::ofstream output(path, std::ios::binary);
  const uint32_t frames = uint32_t(seconds * 8000), bytes = frames * 2;
  const auto u16 = [&](uint16_t value) {
    output.put(char(value));
    output.put(char(value >> 8));
  };
  const auto u32 = [&](uint32_t value) {
    u16(uint16_t(value));
    u16(uint16_t(value >> 16));
  };
  output.write("RIFF", 4);
  u32(36 + bytes);
  output.write("WAVEfmt ", 8);
  u32(16);
  u16(1);
  u16(1);
  u32(8000);
  u32(16000);
  u16(2);
  u16(16);
  output.write("data", 4);
  u32(bytes);
  for (uint32_t i = 0; i < frames; ++i)
    u16(seed);
}
