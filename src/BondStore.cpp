#include "BondStore.h"
#include <nvs.h>

#ifdef USING_NIMBLE_ARDUINO_HEADERS
#include "nimble/nimble/host/include/host/ble_hs.h"
#else
#include "host/ble_hs.h"
#endif

using SlotBonds::Owners;
using SlotBonds::PeerAddress;

namespace {
uint8_t currentSlot = 0;
Owners owners;

void ownerKey(uint8_t slot, char *key, size_t size) {
  snprintf(key, size, "owner_%u", slot);
}

PeerAddress peerOf(const ble_addr_t &addr) {
  PeerAddress peer;
  peer.type = addr.type;
  memcpy(peer.val, addr.val, sizeof(peer.val));
  return peer;
}

ble_addr_t bleAddrOf(const PeerAddress &peer) {
  ble_addr_t addr;
  addr.type = peer.type;
  memcpy(addr.val, peer.val, sizeof(addr.val));
  return addr;
}

std::vector<PeerAddress> bondedPeers() {
  ble_addr_t addrs[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
  int count = 0;
  std::vector<PeerAddress> peers;
  if (ble_store_util_bonded_peers(addrs, &count,
                                  MYNEWT_VAL(BLE_STORE_MAX_BONDS)) != 0) {
    Serial.println("[Bond] Reading bonded computers failed");
    return peers;
  }
  for (int i = 0; i < count; i++)
    peers.push_back(peerOf(addrs[i]));
  return peers;
}

bool forget(const PeerAddress &peer) {
  const ble_addr_t addr = bleAddrOf(peer);
  const int rc = ble_gap_unpair(&addr);
  if (rc != 0)
    Serial.printf("[Bond] Deleting bond of %s failed: %d\n",
                  BondStore::toString(peer).c_str(), rc);
  return rc == 0;
}

/** Whether both of a computer's keys made it into the store: NimBLE reports
 * a bond even when writing them failed. */
bool keysStored(const PeerAddress &peer) {
  struct ble_store_key_sec key = {};
  key.peer_addr = bleAddrOf(peer);
  struct ble_store_value_sec value;
  return ble_store_read_our_sec(&key, &value) == 0 &&
         ble_store_read_peer_sec(&key, &value) == 0;
}

/** The computer a record being written belongs to; empty for local_irk,
 * which is the board's own. */
std::optional<PeerAddress> writerOf(const ble_store_status_event &event) {
  const union ble_store_value *value = event.overflow.value;
  switch (event.overflow.obj_type) {
  case BLE_STORE_OBJ_TYPE_OUR_SEC:
  case BLE_STORE_OBJ_TYPE_PEER_SEC:
    return peerOf(value->sec.peer_addr);
  case BLE_STORE_OBJ_TYPE_CCCD:
    return peerOf(value->cccd.peer_addr);
  case BLE_STORE_OBJ_TYPE_CSFC:
    return peerOf(value->csfc.peer_addr);
  case BLE_STORE_OBJ_TYPE_PEER_ADDR:
    return peerOf(value->rpa_rec.peer_addr);
  default:
    return std::nullopt;
  }
}

/** The store is full: delete a bond no slot owns, never another slot's
 * computer nor the one being written; otherwise fail the write. */
int onOverflow(const ble_store_status_event &event) {
  const auto writer = writerOf(event);
  if (!writer) {
    Serial.printf("[Bond] Store full for record type %d, write fails\n",
                  event.overflow.obj_type);
    return BLE_HS_ESTORE_CAP;
  }
  std::vector<PeerAddress> candidates;
  for (const auto &peer : bondedPeers())
    if (peer != *writer)
      candidates.push_back(peer);
  const auto victim = SlotBonds::overflowVictim(owners, candidates);
  if (!victim) {
    Serial.printf("[Bond] Store full writing %s (record type %d): every bond "
                  "belongs to a slot, write fails\n",
                  BondStore::toString(*writer).c_str(),
                  event.overflow.obj_type);
    return BLE_HS_ESTORE_CAP;
  }
  Serial.printf("[Bond] Store full: deleting %s, which no slot owns\n",
                BondStore::toString(*victim).c_str());
  return forget(*victim) ? 0 : BLE_HS_ESTORE_CAP;
}

class DeviceCallbacks : public NimBLEDeviceCallbacks {
  int onStoreStatus(ble_store_status_event *event, void *) override {
    switch (event->event_code) {
    case BLE_STORE_EVENT_OVERFLOW:
      return onOverflow(*event);
    case BLE_STORE_EVENT_FULL:
      // Go ahead: an overflow, if the write causes one, is handled above.
      return 0;
    default:
      return BLE_HS_EUNKNOWN;
    }
  }
} deviceCallbacks;

Owners loadOwners() {
  Owners loaded;
  nvs_handle_t h;
  if (nvs_open(BondStore::NAMESPACE, NVS_READONLY, &h) != ESP_OK)
    return loaded;
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++) {
    char key[16];
    ownerKey(slot, key, sizeof(key));
    uint8_t blob[7];
    size_t size = sizeof(blob);
    const esp_err_t err = nvs_get_blob(h, key, blob, &size);
    if (err == ESP_OK && size == sizeof(blob)) {
      PeerAddress peer;
      peer.type = blob[0];
      memcpy(peer.val, blob + 1, sizeof(peer.val));
      loaded[slot] = peer;
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
      Serial.printf("[Bond] Reading %s failed: %s\n", key,
                    esp_err_to_name(err));
    }
  }
  nvs_close(h);
  return loaded;
}
} // namespace

namespace BondStore {
String toString(const PeerAddress &addr) {
  char text[18];
  snprintf(text, sizeof(text), "%02x:%02x:%02x:%02x:%02x:%02x", addr.val[5],
           addr.val[4], addr.val[3], addr.val[2], addr.val[1], addr.val[0]);
  return String(text);
}

esp_err_t saveOwners(const Owners &table) {
  nvs_handle_t h;
  esp_err_t err = nvs_open(NAMESPACE, NVS_READWRITE, &h);
  if (err != ESP_OK)
    return err;
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS && err == ESP_OK;
       slot++) {
    char key[16];
    ownerKey(slot, key, sizeof(key));
    if (table[slot]) {
      uint8_t blob[7] = {table[slot]->type};
      memcpy(blob + 1, table[slot]->val, 6);
      err = nvs_set_blob(h, key, blob, sizeof(blob));
    } else {
      err = nvs_erase_key(h, key);
      if (err == ESP_ERR_NVS_NOT_FOUND)
        err = ESP_OK;
    }
  }
  if (err == ESP_OK)
    err = nvs_commit(h);
  nvs_close(h);
  return err;
}

void begin(uint8_t slot) {
  currentSlot = slot;
  owners = loadOwners();
  for (uint8_t s = 0; s < SlotBonds::NUM_SLOTS; s++)
    Serial.printf("[Bond] Slot %u: %s\n", s + 1,
                  owners[s] ? toString(*owners[s]).c_str() : "no computer");
}

void attach() {
  NimBLEDevice::setDeviceCallbacks(&deviceCallbacks);
  for (const auto &peer : SlotBonds::orphans(owners, bondedPeers())) {
    Serial.printf("[Bond] Deleting %s, which no slot owns\n",
                  toString(peer).c_str());
    forget(peer);
  }
}

void onAuthenticated(const NimBLEConnInfo &info) {
  if (!info.isEncrypted() || !info.isBonded())
    return;
  const PeerAddress peer = peerOf(*info.getIdAddress().getBase());
  const auto decision = SlotBonds::onPaired(owners, currentSlot, peer);
  if (decision.owners == owners)
    return;
  // Otherwise the slot's previous computer would be deleted for a computer
  // whose bond was not saved, losing both.
  if (!keysStored(peer)) {
    Serial.printf("[Bond] %s paired but its keys were not saved; slot %u "
                  "keeps its computer\n",
                  toString(peer).c_str(), currentSlot + 1);
    return;
  }
  // The table first: losing power before the delete leaves the old computer
  // unowned, and the next boot deletes it. The other way round, the new
  // computer would be the unowned one.
  const esp_err_t err = saveOwners(decision.owners);
  if (err != ESP_OK) {
    Serial.printf("[Bond] Saving the owner table failed: %s\n",
                  esp_err_to_name(err));
    return;
  }
  owners = decision.owners;
  Serial.printf("[Bond] Slot %u now belongs to %s\n", currentSlot + 1,
                toString(*owners[currentSlot]).c_str());
  if (decision.forget) {
    Serial.printf("[Bond] Deleting %s, the slot's previous computer\n",
                  toString(*decision.forget).c_str());
    forget(*decision.forget);
  }
}
} // namespace BondStore
