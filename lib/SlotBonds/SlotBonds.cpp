#include "SlotBonds.h"
#include <string.h>

namespace SlotBonds {
bool operator==(const PeerAddress &a, const PeerAddress &b) {
  return a.type == b.type && memcmp(a.val, b.val, sizeof(a.val)) == 0;
}

namespace {
bool ownsAny(const Owners &owners, const PeerAddress &peer) {
  for (const auto &owner : owners)
    if (owner == peer)
      return true;
  return false;
}
} // namespace

PairedDecision onPaired(const Owners &owners, uint8_t slot,
                        const PeerAddress &peer) {
  PairedDecision d{owners, std::nullopt};
  for (auto &owner : d.owners)
    if (owner == peer)
      owner.reset();
  d.owners[slot] = peer;
  const auto &previous = owners[slot];
  if (previous && *previous != peer && !ownsAny(d.owners, *previous))
    d.forget = previous;
  return d;
}

std::vector<PeerAddress> orphans(const Owners &owners,
                                 const std::vector<PeerAddress> &bonded) {
  std::vector<PeerAddress> found;
  for (const auto &peer : bonded)
    if (!ownsAny(owners, peer))
      found.push_back(peer);
  return found;
}

std::optional<PeerAddress> overflowVictim(const Owners &owners,
                                          const std::vector<PeerAddress> &bonded) {
  const auto found = orphans(owners, bonded);
  if (found.empty())
    return std::nullopt;
  return found.front();
}
} // namespace SlotBonds
