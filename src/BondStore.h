/**
 * @file BondStore.h
 * @brief Keeps all slots' bonds in NimBLE's one store (docs/adr/0003): loads
 * and saves the owner table, and wires SlotBonds' decisions into NimBLE.
 */

#ifndef BOND_STORE_H
#define BOND_STORE_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <SlotBonds.h>
#include <esp_err.h>

namespace BondStore {
/** @brief Namespace of the owner table, the slot and the layout version
 * (`bond_layout`: 2 is every slot's bonds in one NimBLE store, written by the
 * migration in commit 283baa0; firmware since then neither reads nor writes
 * it). */
constexpr const char *NAMESPACE = "usb-ble";

/**
 * @brief Loads the owner table and remembers the current slot. Call before
 * BLE starts; afterwards the table is only touched from the NimBLE host
 * task.
 */
void begin(uint8_t slot);

/**
 * @brief Takes over NimBLE's store overflow handling and deletes every bond
 * no slot owns. Call after NimBLE init and before advertising.
 */
void attach();

/** @brief A connection was encrypted: on a bond, the computer becomes the
 * current slot's owner and the slot's previous computer is forgotten. */
void onAuthenticated(const NimBLEConnInfo &info);

/** @brief Saves the owner table (owner_N keys) to NVS. */
esp_err_t saveOwners(const SlotBonds::Owners &owners);

/** @brief "aa:bb:cc:dd:ee:ff" for an address, most significant byte first. */
String toString(const SlotBonds::PeerAddress &addr);
} // namespace BondStore

#endif // BOND_STORE_H
