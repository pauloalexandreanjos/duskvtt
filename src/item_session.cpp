#include "vtt_session.hpp"
#include <algorithm>
namespace vtt {
void Session::publishItems() {
  ++itemRevision_;
  ++revision_;
  error_.clear();
  broadcast(ItemsSync{itemRevision_, items_.items()});
}
bool Session::saveItem(Item item) {
  if (mode_ != Mode::DM || !campaign_)
    return fail("Only the DM can edit items.");
  auto next = items_.items();
  if (!item.id) {
    uint32_t max = 0;
    for (auto &i : next)
      max = std::max(max, i.id);
    if (max == UINT32_MAX)
      return fail("No item IDs available.");
    item.id = max + 1;
    next.push_back(item);
  } else {
    auto found = std::find_if(next.begin(), next.end(),
                              [&](auto &i) { return i.id == item.id; });
    if (found == next.end())
      return fail("Item no longer exists.");
    // Editing appearance and permissions cannot silently change its location.
    item.scene = found->scene;
    item.owner = found->owner;
    item.x = found->x;
    item.y = found->y;
    *found = item;
  }
  std::string error;
  if (!items_.replace(std::move(next), error))
    return fail(error);
  publishItems();
  return true;
}
bool Session::removeItem(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return false;
  auto next = items_.items();
  if (!std::erase_if(next, [&](auto &i) { return i.id == id; }))
    return false;
  std::string e;
  if (!items_.replace(std::move(next), e))
    return fail(e);
  publishItems();
  return true;
}
bool Session::giveItem(uint32_t id, std::string_view player) {
  if (mode_ != Mode::DM || !campaign_ || player.empty() ||
      !validTokenOwner(player))
    return false;
  // Give to an online player; ownership persists after they disconnect.
  bool known = std::any_of(players_.begin(), players_.end(), [&](auto &p) {
    return p.id && p.name.view() == player;
  });
  if (!known)
    return fail("Choose an online player to receive the item.");
  auto next = items_.items();
  auto i = std::find_if(next.begin(), next.end(),
                        [&](auto &i) { return i.id == id; });
  if (i == next.end())
    return false;
  i->owner = player;
  i->scene = 0;
  i->x = i->y = 0;
  std::string e;
  if (!items_.replace(std::move(next), e))
    return fail(e);
  publishItems();
  return true;
}
bool Session::unplaceItem(uint32_t id) {
  if (mode_ != Mode::DM || !campaign_)
    return false;
  auto next = items_.items();
  auto i = std::find_if(next.begin(), next.end(),
                        [&](auto &i) { return i.id == id; });
  if (i == next.end())
    return false;
  i->owner.clear();
  i->scene = 0;
  i->x = i->y = 0;
  std::string e;
  if (!items_.replace(std::move(next), e))
    return fail(e);
  publishItems();
  return true;
}
bool Session::canDragItem(uint32_t id) const {
  if (!inCampaign() || !activeScene() || !activeScene()->allowsTokens())
    return false;
  for (auto &i : items())
    if (i.id == id)
      return mode_ == Mode::DM ||
             (i.draggable && ((i.scene == activeScene_ && i.owner.empty()) ||
                              (!i.scene && itemOwnedBy(i, name_))));
  return false;
}
bool Session::commitItemRequest(const ItemRequest &r,
                                std::optional<std::string_view> actor) {
  if (mode_ != Mode::DM || !campaign_ || !activeScene() ||
      !activeScene()->allowsTokens() || r.scene != activeScene_ ||
      !validItemRequest(r))
    return false;
  auto next = items_.items();
  auto i = std::find_if(next.begin(), next.end(),
                        [&](auto &i) { return i.id == r.item; });
  if (i == next.end())
    return false;
  if (r.operation == ItemOperation::Pickup) {
    if (!actor || i->scene != r.scene || !i->owner.empty() || !i->pickable)
      return false;
    i->scene = 0;
    i->owner = *actor;
    i->x = i->y = 0;
  } else {
    if (actor &&
        (!i->draggable || (r.operation == ItemOperation::Move
                               ? i->scene != r.scene || !i->owner.empty()
                               : i->scene != 0 || !itemOwnedBy(*i, *actor))))
      return false;
    if (!actor && r.operation == ItemOperation::Move && i->scene != r.scene)
      return false;
    const auto size = activeScene()->tileSize;
    i->x = (std::floor(r.x / size) + .5) * size;
    i->y = (std::floor(r.y / size) + .5) * size;
    i->scene = r.scene;
    i->owner.clear();
  }
  std::string error;
  if (!items_.replace(std::move(next), error))
    return fail(error);
  publishItems();
  return true;
}
bool Session::moveItem(uint32_t id, Point p) {
  if (!canDragItem(id))
    return false;
  const auto found = std::find_if(items().begin(), items().end(),
                                  [&](const auto &i) { return i.id == id; });
  if (found == items().end() || found->scene != activeScene_)
    return false;
  ItemRequest r{id, activeScene_, ItemOperation::Move, p.x, p.y};
  if (!validItemRequest(r))
    return false;
  return mode_ == Mode::Player ? send(server_, r) : commitItemRequest(r);
}
bool Session::pickupItem(uint32_t id) {
  if (mode_ != Mode::Player || !inCampaign())
    return false;
  for (auto &i : items())
    if (i.id == id && i.scene == activeScene_ && i.pickable)
      return send(server_,
                  ItemRequest{id, activeScene_, ItemOperation::Pickup});
  return false;
}
bool Session::dropItem(uint32_t id, Point p) {
  if (!canDragItem(id))
    return false;
  ItemRequest r{id, activeScene_, ItemOperation::Drop, p.x, p.y};
  if (!validItemRequest(r))
    return false;
  if (mode_ == Mode::Player) {
    auto found = std::find_if(items().begin(), items().end(),
                              [&](auto &i) { return i.id == id; });
    if (found == items().end() || found->scene || !itemOwnedBy(*found, name_))
      return false;
    return send(server_, r);
  }
  return commitItemRequest(r);
}
} // namespace vtt
