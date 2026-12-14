#pragma once
#include <array>
#include <optional>
#include <stdint.h>
#include <vector>

/**
 * @brief Slot Bonds: decides which computer belongs to which slot and whose
 * bond to delete, with all three slots' bonds kept in one NimBLE store
 * (docs/adr/0003). A computer belongs to at most one slot, and a computer
 * some slot owns is never chosen for deletion. Pure logic on addresses and
 * slot numbers; the firmware reads and writes the bonds and the owner table.
 *
 * The owner table is stored in the "usb-ble" NVS namespace, one blob per
 * owned slot: key "owner_N" (N = slot, 0-based like "slot"), 7 bytes: the
 * address type, then val[0..5]. An empty slot has no key.
 */
namespace SlotBonds {
constexpr uint8_t NUM_SLOTS = 3;

/**
 * @brief A computer's identity address: address type and the 6 address bytes
 * in NimBLE's order (val[0] is the least significant byte).
 */
struct PeerAddress {
  uint8_t type;
  uint8_t val[6];
};

bool operator==(const PeerAddress &a, const PeerAddress &b);
inline bool operator!=(const PeerAddress &a, const PeerAddress &b) {
  return !(a == b);
}

/** @brief Which computer each slot (0-based) belongs to; empty when none. */
using Owners = std::array<std::optional<PeerAddress>, NUM_SLOTS>;

struct PairedDecision {
  Owners owners;                     ///< The owner table to store.
  std::optional<PeerAddress> forget; ///< Computer whose bond to delete.
};

/**
 * @brief Computer `peer` just paired on `slot` (below NUM_SLOTS): it becomes
 * the slot's owner and leaves any other slot it owned. The slot's previous,
 * different owner is the computer to forget, unless another slot still owns
 * it.
 */
PairedDecision onPaired(const Owners &owners, uint8_t slot,
                        const PeerAddress &peer);

/** @brief The bonded computers no slot owns, in `bonded` order. At boot all
 * of them are deleted. */
std::vector<PeerAddress> orphans(const Owners &owners,
                                 const std::vector<PeerAddress> &bonded);

/**
 * @brief The bond store is full: the computer whose bond may be deleted to
 * make room, the first of `bonded` that no slot owns; empty when every bonded
 * computer belongs to a slot, so the write must fail instead.
 */
std::optional<PeerAddress> overflowVictim(const Owners &owners,
                                          const std::vector<PeerAddress> &bonded);
} // namespace SlotBonds
