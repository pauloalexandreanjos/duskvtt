#pragma once
#include "event_parser.hpp"
#include "lighting.hpp"
#include <bit>

namespace vtt {
inline bool writeLighting(net::Packet &p, const SceneLighting &lighting) {
  if (!validLighting(lighting) || !p.writeU8(2) ||
      !p.writeU8(lighting.enabled ? 1 : 0) ||
      !p.writeU16(uint16_t(lighting.walls.size())))
    return false;
  const auto number = [&](double v) {
    return p.writeU64(std::bit_cast<uint64_t>(v));
  };
  for (const auto &w : lighting.walls)
    if (!p.writeU32(w.id) || !number(w.x) || !number(w.y) || !number(w.width) ||
        !number(w.height) || !number(w.rotation))
      return false;
  if (!p.writeU16(uint16_t(lighting.lights.size())))
    return false;
  for (const auto &l : lighting.lights)
    if (!p.writeU32(l.id) ||
        !net::writeField(p, l.name, MaxLightNameBytes,
                         net::TextEncoding::Utf8) ||
        !number(l.x) || !number(l.y) || !number(l.range))
      return false;
  return true;
}
inline bool readLighting(net::Packet &p, SceneLighting &lighting) {
  uint8_t version, enabled;
  uint16_t count;
  if (!p.readU8(version) || (version != 1 && version != 2) ||
      !p.readU8(enabled) || enabled > 1 || !p.readU16(count) ||
      count > MaxSceneWalls)
    return false;
  lighting.enabled = enabled;
  const auto number = [&](double &v) {
    uint64_t bits;
    if (!p.readU64(bits))
      return false;
    v = std::bit_cast<double>(bits);
    return true;
  };
  for (unsigned i = 0; i < count; ++i) {
    SceneWall w;
    if (!p.readU32(w.id) || !number(w.x) || !number(w.y) || !number(w.width) ||
        !number(w.height) || (version >= 2 && !number(w.rotation)))
      return false;
    lighting.walls.push_back(w);
  }
  if (!p.readU16(count) || count > MaxSceneLights)
    return false;
  for (unsigned i = 0; i < count; ++i) {
    SceneLight l;
    if (!p.readU32(l.id))
      return false;
    auto name = net::readField<MaxLightNameBytes>(p, net::TextEncoding::Utf8);
    if (!name || !number(l.x) || !number(l.y) || !number(l.range))
      return false;
    l.name = name->view();
    lighting.lights.push_back(std::move(l));
  }
  return validLighting(lighting);
}
} // namespace vtt
