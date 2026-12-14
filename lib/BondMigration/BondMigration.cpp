#include "BondMigration.h"
#include <algorithm>
#include <map>

using SlotBonds::PeerAddress;

namespace BondMigration {
namespace {
const char *const STORE = "nimble_bond";
const char *const OUR_SEC = "our_sec";
const char *const PEER_SEC = "peer_sec";
const char *const LOCAL_IRK = "local_irk";
const char *const RPA_REC = "rpa_rec";
// The kinds that belong to the computer, written after its our_sec and
// peer_sec.
const char *const PER_COMPUTER[] = {"cccd_sec", "csfc_sec"};

constexpr size_t ADDRESS_SIZE = 7;
constexpr size_t RPA_REC_IDENTITY_AT = 7;
constexpr size_t BOND_COUNT_AT = 8;

/** A record of one source, split into its kind and number: "cccd_sec_3". */
struct Entry {
  std::string kind;
  int number;
  const std::vector<uint8_t> *blob;
};

std::optional<Entry> entryOf(const Record &r) {
  const auto underscore = r.key.rfind('_');
  if (underscore == std::string::npos || underscore + 1 == r.key.size())
    return std::nullopt;
  const std::string digits = r.key.substr(underscore + 1);
  if (!std::all_of(digits.begin(), digits.end(),
                   [](char c) { return c >= '0' && c <= '9'; }))
    return std::nullopt;
  return Entry{r.key.substr(0, underscore), std::stoi(digits), &r.blob};
}

std::optional<PeerAddress> addressAt(const std::vector<uint8_t> &blob,
                                     size_t at) {
  if (blob.size() < at + ADDRESS_SIZE)
    return std::nullopt;
  PeerAddress addr;
  addr.type = blob[at];
  std::copy(blob.begin() + at + 1, blob.begin() + at + ADDRESS_SIZE, addr.val);
  return addr;
}

/** The address a record is keyed by: the computer's identity address, or
 * the board's own address for local_irk. */
std::optional<PeerAddress> addressOf(const Entry &e) {
  return addressAt(*e.blob, e.kind == RPA_REC ? RPA_REC_IDENTITY_AT : 0);
}

uint16_t bondCountOf(const Entry &e) {
  const auto &blob = *e.blob;
  if (blob.size() < BOND_COUNT_AT + 2)
    return 0;
  return blob[BOND_COUNT_AT] | blob[BOND_COUNT_AT + 1] << 8;
}

/** One source's records, ordered by kind and then number. */
std::vector<Entry> sourceEntries(const std::vector<Record> &records,
                                 const std::string &ns) {
  std::vector<Entry> entries;
  for (const auto &r : records)
    if (r.ns == ns)
      if (auto e = entryOf(r))
        entries.push_back(*e);
  std::stable_sort(entries.begin(), entries.end(),
                   [](const Entry &a, const Entry &b) {
                     return a.kind != b.kind ? a.kind < b.kind
                                             : a.number < b.number;
                   });
  return entries;
}

std::vector<const Entry *> entriesFor(const std::vector<Entry> &entries,
                                      const std::string &kind,
                                      const PeerAddress &addr) {
  std::vector<const Entry *> found;
  for (const auto &e : entries)
    if (e.kind == kind && addressOf(e) == addr)
      found.push_back(&e);
  return found;
}

/** The computer a slot's records name: the one with both our_sec and
 * peer_sec, the newest by bond count when several have; otherwise the first
 * one any sec record names, to report what it lacks. */
std::optional<PeerAddress> computerOf(const std::vector<Entry> &entries) {
  const Entry *newest = nullptr;
  for (const auto &e : entries)
    if (e.kind == OUR_SEC) {
      const auto addr = addressOf(e);
      if (addr && !entriesFor(entries, PEER_SEC, *addr).empty() &&
          (!newest || bondCountOf(e) > bondCountOf(*newest)))
        newest = &e;
    }
  if (newest)
    return addressOf(*newest);
  for (const auto &e : entries)
    if (e.kind == OUR_SEC || e.kind == PEER_SEC)
      if (auto addr = addressOf(e))
        return addr;
  return std::nullopt;
}
} // namespace

Plan plan(const std::vector<Record> &records, uint8_t currentSlot,
          const std::array<PeerAddress, SlotBonds::NUM_SLOTS> &slotAddresses) {
  Plan migration{};
  std::map<std::string, int> lastNumber;
  const auto write = [&](const Entry &e) {
    const int number = ++lastNumber[e.kind];
    migration.writes.push_back(
        {STORE, e.kind + "_" + std::to_string(number), *e.blob});
  };

  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++) {
    const std::string source =
        slot == currentSlot ? STORE : "ble_bond_" + std::to_string(slot);
    const auto entries = sourceEntries(records, source);
    auto &result = migration.slots[slot];

    const auto computer = computerOf(entries);
    const auto computerEntries = [&](const char *kind) {
      return computer ? entriesFor(entries, kind, *computer)
                      : std::vector<const Entry *>{};
    };
    const auto ourSecs = computerEntries(OUR_SEC);
    const auto peerSecs = computerEntries(PEER_SEC);
    const auto localIrks = entriesFor(entries, LOCAL_IRK, slotAddresses[slot]);
    if (ourSecs.empty())
      result.missing.push_back(OUR_SEC);
    if (peerSecs.empty())
      result.missing.push_back(PEER_SEC);
    if (localIrks.empty())
      result.missing.push_back(LOCAL_IRK);
    if (!result.missing.empty())
      continue;

    for (uint8_t earlier = 0; earlier < slot; earlier++)
      if (migration.owners[earlier] == computer)
        result.sameComputerAs = earlier;
    if (result.sameComputerAs)
      continue;

    result.computer = computer;
    migration.owners[slot] = computer;
    // The newest our_sec and peer_sec: an address has one of each in a
    // healthy store.
    const auto newest = [](const std::vector<const Entry *> &found) {
      return *std::max_element(found.begin(), found.end(),
                               [](const Entry *a, const Entry *b) {
                                 return bondCountOf(*a) < bondCountOf(*b);
                               });
    };
    write(*newest(ourSecs));
    write(*newest(peerSecs));
    for (const char *kind : PER_COMPUTER)
      for (const Entry *e : computerEntries(kind))
        write(*e);
    write(*localIrks.front());
    for (const Entry *e : computerEntries(RPA_REC))
      write(*e);
  }
  return migration;
}
} // namespace BondMigration
