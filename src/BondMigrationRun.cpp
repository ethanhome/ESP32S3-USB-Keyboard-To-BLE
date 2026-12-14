#include "BondMigrationRun.h"
#include "BLEManager.h"
#include "BondStore.h"
#include <Arduino.h>
#include <BondMigration.h>
#include <nvs.h>

using BondMigration::Record;

namespace {
constexpr const char *STORE = "nimble_bond";
constexpr const char *LAYOUT_KEY = "bond_layout";
constexpr uint8_t LAYOUT = 2;
// Set by the old firmware when the store held another slot's bonds: the
// current slot's bonds were then only in its backup.
constexpr const char *RESTORE_KEY = "restore_bonds";

String backupOf(uint8_t slot) { return "ble_bond_" + String(slot); }

bool check(esp_err_t err, const char *what, const char *ns,
           const char *key = "") {
  if (err == ESP_OK)
    return true;
  Serial.printf("[Migrate] %s %s %s failed: %s\n", what, ns, key,
                esp_err_to_name(err));
  return false;
}

/** Reads every blob in `ns`: lists the keys, releases the iterator, and only
 * then reads the values. A missing namespace has no records. */
bool readNamespace(const char *ns, std::vector<Record> &records) {
  std::vector<std::string> keys;
  nvs_iterator_t it = nullptr;
  esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, ns, NVS_TYPE_ANY, &it);
  while (err == ESP_OK) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    if (info.type == NVS_TYPE_BLOB)
      keys.push_back(info.key);
    err = nvs_entry_next(&it);
  }
  nvs_release_iterator(it);
  if (err != ESP_ERR_NVS_NOT_FOUND)
    return check(err, "Listing", ns);
  if (keys.empty())
    return true;

  nvs_handle_t h;
  if (!check(nvs_open(ns, NVS_READONLY, &h), "Opening", ns))
    return false;
  bool ok = true;
  for (const auto &key : keys) {
    size_t size = 0;
    ok = check(nvs_get_blob(h, key.c_str(), nullptr, &size), "Reading", ns,
               key.c_str());
    if (!ok)
      break;
    std::vector<uint8_t> blob(size);
    ok = check(nvs_get_blob(h, key.c_str(), blob.data(), &size), "Reading",
               ns, key.c_str());
    if (!ok)
      break;
    records.push_back({ns, key, blob});
  }
  nvs_close(h);
  return ok;
}

/** Empties `ns`, then writes `records` (all of namespace `ns`) to it. */
bool replaceNamespace(const char *ns, const std::vector<Record> &records) {
  nvs_handle_t h;
  if (!check(nvs_open(ns, NVS_READWRITE, &h), "Opening", ns))
    return false;
  bool ok = check(nvs_erase_all(h), "Erasing", ns);
  for (const auto &r : records) {
    if (!ok)
      break;
    ok = check(nvs_set_blob(h, r.key.c_str(), r.blob.data(), r.blob.size()),
               "Writing", ns, r.key.c_str());
  }
  if (ok)
    ok = check(nvs_commit(h), "Committing", ns);
  nvs_close(h);
  return ok;
}

bool eraseNamespace(const char *ns) {
  nvs_handle_t h;
  const esp_err_t err = nvs_open(ns, NVS_READWRITE, &h);
  if (err == ESP_ERR_NVS_NOT_FOUND)
    return true;
  if (!check(err, "Opening", ns))
    return false;
  bool ok = check(nvs_erase_all(h), "Erasing", ns);
  if (ok)
    ok = check(nvs_commit(h), "Committing", ns);
  nvs_close(h);
  return ok;
}

/** Sets one u8 in the firmware's namespace, or removes it when `value` is
 * empty. */
bool writeSetting(const char *key, std::optional<uint8_t> value) {
  nvs_handle_t h;
  if (!check(nvs_open(BondStore::NAMESPACE, NVS_READWRITE, &h), "Opening",
             BondStore::NAMESPACE))
    return false;
  esp_err_t err = value ? nvs_set_u8(h, key, *value) : nvs_erase_key(h, key);
  if (!value && err == ESP_ERR_NVS_NOT_FOUND)
    err = ESP_OK;
  bool ok = check(err, "Writing", BondStore::NAMESPACE, key);
  if (ok)
    ok = check(nvs_commit(h), "Committing", BondStore::NAMESPACE);
  nvs_close(h);
  return ok;
}

uint8_t readSetting(const char *key) {
  nvs_handle_t h;
  uint8_t value = 0;
  if (nvs_open(BondStore::NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
    nvs_get_u8(h, key, &value);
    nvs_close(h);
  }
  return value;
}

String joined(const std::vector<std::string> &parts) {
  String text;
  for (const auto &part : parts)
    text += (text.isEmpty() ? "" : ", ") + String(part.c_str());
  return text;
}

void logResult(const BondMigration::Plan &plan) {
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++) {
    const auto &result = plan.slots[slot];
    if (result.computer)
      Serial.printf("[Migrate] Slot %u: migrated %s\n", slot + 1,
                    BondStore::toString(*result.computer).c_str());
    else if (result.sameComputerAs)
      Serial.printf("[Migrate] Slot %u: skipped, same computer as slot %u\n",
                    slot + 1, *result.sameComputerAs + 1);
    else
      Serial.printf("[Migrate] Slot %u: skipped, missing %s\n", slot + 1,
                    joined(result.missing).c_str());
  }
}
} // namespace

namespace BondMigrationRun {
void run(uint8_t currentSlot) {
  if (readSetting(LAYOUT_KEY) == LAYOUT)
    return;
  Serial.printf("[Migrate] Moving every slot's bonds into %s\n", STORE);

  // 1. Read every source into memory before writing anything.
  std::vector<Record> store;
  std::array<std::vector<Record>, SlotBonds::NUM_SLOTS> backups;
  if (!readNamespace(STORE, store))
    return;
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++)
    if (!readNamespace(backupOf(slot).c_str(), backups[slot]))
      return;

  // 2. The store is the current slot's only copy, and step 4 empties it. Back
  // it up first, and mark the backup as the copy to use: a migration cut short
  // after that then starts again from the backup.
  if (!readSetting(RESTORE_KEY)) {
    const String backup = backupOf(currentSlot);
    std::vector<Record> copy;
    for (const auto &r : store)
      copy.push_back({backup.c_str(), r.key, r.blob});
    if (!replaceNamespace(backup.c_str(), copy) ||
        !writeSetting(RESTORE_KEY, 1))
      return;
    backups[currentSlot] = copy;
  }

  // 3. Plan, with the current slot's backup standing in for the store.
  std::vector<Record> sources;
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++)
    for (const auto &r : backups[slot])
      sources.push_back({slot == currentSlot ? STORE : r.ns, r.key, r.blob});
  std::array<SlotBonds::PeerAddress, SlotBonds::NUM_SLOTS> slotAddresses;
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++) {
    slotAddresses[slot] = BLEManager::slotAddress(slot);
    Serial.printf("[Migrate] Slot %u board address %s\n", slot + 1,
                  BondStore::toString(slotAddresses[slot]).c_str());
  }
  const auto plan = BondMigration::plan(sources, currentSlot, slotAddresses);

  // 4. Write the store and the owner table, then the layout, and only then
  // drop the backups.
  if (!replaceNamespace(STORE, plan.writes))
    return;
  if (!check(BondStore::saveOwners(plan.owners), "Writing owner table",
             BondStore::NAMESPACE))
    return;
  if (!writeSetting(LAYOUT_KEY, LAYOUT))
    return;
  // The migration is complete; a failure here only leaves stale backups.
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++)
    eraseNamespace(backupOf(slot).c_str());
  writeSetting(RESTORE_KEY, std::nullopt);

  Serial.printf("[Migrate] Done: %u records written\n",
                static_cast<unsigned>(plan.writes.size()));
  logResult(plan);
}
} // namespace BondMigrationRun
