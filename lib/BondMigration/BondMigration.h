#pragma once
#include <SlotBonds.h>
#include <array>
#include <optional>
#include <stdint.h>
#include <string>
#include <vector>

/**
 * @brief Bond Migration: plans the one-time move from the old layout (the
 * current slot's bonds in NimBLE's store "nimble_bond", every slot backed up
 * in "ble_bond_N") to all slots' bonds in "nimble_bond" (docs/adr/0003).
 * Pure logic on records already read from NVS; the firmware reads, writes
 * and logs. Removed once the board has migrated.
 *
 * Every NimBLE record blob starts with an address: type, then val[0..5].
 * It is the computer's identity address, except in rpa_rec, which starts
 * with the computer's RPA and carries its identity address at byte 7, and in
 * local_irk, which holds the board's own public address for the slot.
 */
namespace BondMigration {
/** @brief One NVS blob: namespace, key, value. */
struct Record {
  std::string ns;
  std::string key;
  std::vector<uint8_t> blob;
};

/** @brief What became of one slot. */
struct SlotResult {
  /// The computer migrated for this slot; empty when the slot is skipped.
  std::optional<SlotBonds::PeerAddress> computer;
  /// Why a skipped slot was skipped: the missing record kinds ("our_sec",
  /// "peer_sec", "local_irk"), empty when the slot migrated.
  std::vector<std::string> missing;
  /// The earlier slot already migrating the same computer, which a computer
  /// can belong to only once.
  std::optional<uint8_t> sameComputerAs;
};

struct Plan {
  std::vector<Record> writes; ///< Records for "nimble_bond", renumbered.
  SlotBonds::Owners owners;   ///< The owner table to store.
  std::array<SlotResult, SlotBonds::NUM_SLOTS> slots;
};

/**
 * @brief Plans the migration. `records` are every record in "nimble_bond"
 * and "ble_bond_0".."ble_bond_2"; the current slot is taken from
 * "nimble_bond" and every other slot from its backup. `slotAddresses[N]` is
 * the board's public address on slot N, which keys that slot's local_irk.
 */
Plan plan(const std::vector<Record> &records, uint8_t currentSlot,
          const std::array<SlotBonds::PeerAddress, SlotBonds::NUM_SLOTS>
              &slotAddresses);
} // namespace BondMigration
