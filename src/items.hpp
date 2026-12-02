#pragma once
#include "campaign.hpp"
#include "item_sprites.hpp"
#include "scenes.hpp"
#include <cmath>
#include <vector>
namespace vtt {
inline constexpr size_t MaxItems = 400;
struct Item {
  uint32_t id = 0, scene = 0;
  uint8_t sprite = 0;
  std::string name, owner;
  double x = 0, y = 0, lightRange = 0;
  bool pickable = true, draggable = true;
  bool operator==(const Item &) const = default;
};
bool itemOwnedBy(const Item &, std::string_view);
bool validItems(const std::vector<Item> &);
class ItemLibrary {
public:
  bool open(const Campaign &, std::string &error);
  bool replace(std::vector<Item>, std::string &error);
  void clear() {
    items_.clear();
    path_.clear();
  }
  const auto &items() const { return items_; }

private:
  std::filesystem::path path_;
  std::vector<Item> items_;
};
} // namespace vtt
