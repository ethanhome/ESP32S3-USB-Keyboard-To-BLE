#include "SlotBonds.h"
#include <string.h>

bool operator==(const PeerAddress &a, const PeerAddress &b) {
  return a.type == b.type && memcmp(a.val, b.val, sizeof(a.val)) == 0;
}

namespace SlotBonds {
PairedDecision onPaired(const Owners &owners, uint8_t slot,
                        const PeerAddress &peer) {
  PairedDecision d{owners, std::nullopt};
  if (owners[slot] && !(*owners[slot] == peer))
    d.forget = owners[slot];
  for (auto &owner : d.owners)
    if (owner && *owner == peer)
      owner.reset();
  d.owners[slot] = peer;
  return d;
}

namespace {
bool ownsAny(const Owners &owners, const PeerAddress &peer) {
  for (const auto &owner : owners)
    if (owner && *owner == peer)
      return true;
  return false;
}
} // namespace

std::optional<PeerAddress> overflowVictim(const Owners &owners,
                                          const std::vector<PeerAddress> &bonded) {
  for (const auto &peer : bonded)
    if (!ownsAny(owners, peer))
      return peer;
  return std::nullopt;
}

std::vector<PeerAddress> orphans(const Owners &owners,
                                 const std::vector<PeerAddress> &bonded) {
  std::vector<PeerAddress> found;
  for (const auto &peer : bonded)
    if (!ownsAny(owners, peer))
      found.push_back(peer);
  return found;
}
} // namespace SlotBonds
