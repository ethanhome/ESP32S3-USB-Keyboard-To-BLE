#include <BondMigration.h>
#include <unity.h>

#include <algorithm>
#include <map>

using BondMigration::Plan;
using BondMigration::Record;
using SlotBonds::PeerAddress;

namespace {
const PeerAddress WIN = {0, {0x6f, 0xf8, 0xe6, 0xc1, 0x6d, 0x2c}};
const PeerAddress MAC = {0, {0xbd, 0x6f, 0x50, 0x4c, 0xf6, 0x1c}};
const PeerAddress THIRD = {0, {0x8e, 0xf2, 0x80, 0xcd, 0xb5, 0x14}};
const PeerAddress OLD = {1, {0x01, 0x02, 0x03, 0x04, 0x05, 0xc6}};
const PeerAddress RPA = {1, {0x11, 0x12, 0x13, 0x14, 0x15, 0x56}};

// The board's own public address on slots 0, 1 and 2.
const std::array<PeerAddress, SlotBonds::NUM_SLOTS> BOARD = {{
    {0, {0x02, 0x9c, 0x4a, 0x2b, 0x1c, 0x24}},
    {0, {0x03, 0x9c, 0x4a, 0x2b, 0x1c, 0x24}},
    {0, {0x04, 0x9c, 0x4a, 0x2b, 0x1c, 0x24}},
}};

const char *const STORE = "nimble_bond";

std::string backupOf(uint8_t slot) { return "ble_bond_" + std::to_string(slot); }

// A blob of `size` bytes starting with `addr`; `tag` fills the rest so
// records of the same address can be told apart.
std::vector<uint8_t> blobOf(const PeerAddress &addr, size_t size,
                            uint8_t tag) {
  std::vector<uint8_t> blob(size, tag);
  blob[0] = addr.type;
  std::copy(addr.val, addr.val + 6, blob.begin() + 1);
  return blob;
}

// A peer_sec/our_sec blob (88 bytes) with bond_count at byte 8.
std::vector<uint8_t> secOf(const PeerAddress &peer, uint16_t bondCount,
                           uint8_t tag) {
  auto blob = blobOf(peer, 88, tag);
  blob[8] = bondCount & 0xff;
  blob[9] = bondCount >> 8;
  return blob;
}

// An rpa_rec blob: the computer's RPA, then its identity address.
std::vector<uint8_t> rpaRecOf(const PeerAddress &peer) {
  auto blob = blobOf(RPA, 14, 0);
  blob[7] = peer.type;
  std::copy(peer.val, peer.val + 6, blob.begin() + 8);
  return blob;
}

// Every record one complete slot holds: what NimBLE stores for one HID
// computer, plus the board's IRK on that slot.
std::vector<Record> completeSlot(const std::string &ns, const PeerAddress &peer,
                                 const PeerAddress &board, uint8_t tag) {
  return {
      {ns, "our_sec_1", secOf(peer, 1, tag)},
      {ns, "peer_sec_1", secOf(peer, 1, tag + 1)},
      {ns, "cccd_sec_1", blobOf(peer, 16, tag)},
      {ns, "cccd_sec_2", blobOf(peer, 16, tag + 1)},
      {ns, "cccd_sec_3", blobOf(peer, 16, tag + 2)},
      {ns, "cccd_sec_4", blobOf(peer, 16, tag + 3)},
      {ns, "csfc_sec_1", blobOf(peer, 8, tag)},
      {ns, "local_irk_1", blobOf(board, 23, tag)},
      {ns, "rpa_rec_1", rpaRecOf(peer)},
  };
}

std::vector<Record> concat(std::initializer_list<std::vector<Record>> parts) {
  std::vector<Record> all;
  for (const auto &part : parts)
    all.insert(all.end(), part.begin(), part.end());
  return all;
}

// Test names count slots from 1 as the user does; code indexes them from 0.

// The field state of 2026-12-14: slot 2 (index 1) current, holding only
// local_irk and peer_sec; slots 1 and 3 complete in their backups.
std::vector<Record> fieldRecords() {
  return concat({
      completeSlot(backupOf(0), WIN, BOARD[0], 0x10),
      {{backupOf(1), "local_irk_1", blobOf(BOARD[1], 23, 0x20)},
       {backupOf(1), "peer_sec_1", secOf(MAC, 1, 0x21)}},
      completeSlot(backupOf(2), THIRD, BOARD[2], 0x30),
      {{STORE, "local_irk_1", blobOf(BOARD[1], 23, 0x20)},
       {STORE, "peer_sec_1", secOf(MAC, 1, 0x21)}},
  });
}

const std::vector<uint8_t> *written(const Plan &plan, const std::string &key) {
  for (const auto &r : plan.writes)
    if (r.key == key) {
      TEST_ASSERT_EQUAL_STRING(STORE, r.ns.c_str());
      return &r.blob;
    }
  return nullptr;
}

void assertWritten(const Plan &plan, const std::string &key,
                   const std::vector<uint8_t> &expected) {
  const auto *blob = written(plan, key);
  TEST_ASSERT_NOT_NULL_MESSAGE(blob, key.c_str());
  TEST_ASSERT_EQUAL_MESSAGE(expected.size(), blob->size(), key.c_str());
  TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(expected.data(), blob->data(),
                                       expected.size(), key.c_str());
}

void assertSame(const PeerAddress &expected,
                const std::optional<PeerAddress> &actual) {
  TEST_ASSERT_TRUE(actual.has_value());
  TEST_ASSERT_EQUAL_UINT8(expected.type, actual->type);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected.val, actual->val, 6);
}

void assertMissing(const std::vector<std::string> &expected,
                   const std::vector<std::string> &actual) {
  TEST_ASSERT_EQUAL(expected.size(), actual.size());
  for (const auto &kind : expected)
    TEST_ASSERT_TRUE_MESSAGE(std::count(actual.begin(), actual.end(), kind) ==
                                 1,
                             kind.c_str());
}
} // namespace

void setUp() {}
void tearDown() {}

void test_field_state_migrates_slots_1_and_3_and_skips_slot_2() {
  const Plan plan = BondMigration::plan(fieldRecords(), 1, BOARD);

  assertSame(WIN, plan.owners[0]);
  TEST_ASSERT_FALSE(plan.owners[1].has_value());
  assertSame(THIRD, plan.owners[2]);

  assertSame(WIN, plan.slots[0].computer);
  assertSame(THIRD, plan.slots[2].computer);
  TEST_ASSERT_FALSE(plan.slots[1].computer.has_value());
  assertMissing({"our_sec"}, plan.slots[1].missing);
  TEST_ASSERT_TRUE(plan.slots[0].missing.empty());
  TEST_ASSERT_TRUE(plan.slots[2].missing.empty());

  // Slot 1's computer keeps the first number of each kind, slot 3's the next.
  assertWritten(plan, "our_sec_1", secOf(WIN, 1, 0x10));
  assertWritten(plan, "peer_sec_1", secOf(WIN, 1, 0x11));
  assertWritten(plan, "cccd_sec_1", blobOf(WIN, 16, 0x10));
  assertWritten(plan, "cccd_sec_4", blobOf(WIN, 16, 0x13));
  assertWritten(plan, "csfc_sec_1", blobOf(WIN, 8, 0x10));
  assertWritten(plan, "local_irk_1", blobOf(BOARD[0], 23, 0x10));
  assertWritten(plan, "rpa_rec_1", rpaRecOf(WIN));
  assertWritten(plan, "our_sec_2", secOf(THIRD, 1, 0x30));
  assertWritten(plan, "peer_sec_2", secOf(THIRD, 1, 0x31));
  assertWritten(plan, "cccd_sec_5", blobOf(THIRD, 16, 0x30));
  assertWritten(plan, "cccd_sec_8", blobOf(THIRD, 16, 0x33));
  assertWritten(plan, "csfc_sec_2", blobOf(THIRD, 8, 0x30));
  assertWritten(plan, "local_irk_2", blobOf(BOARD[2], 23, 0x30));
  assertWritten(plan, "rpa_rec_2", rpaRecOf(THIRD));
  // Nothing of the skipped slot is carried over.
  TEST_ASSERT_EQUAL(18, plan.writes.size());
}

void test_current_slot_is_taken_from_the_store_not_its_backup() {
  // The backup of the current slot is stale: it still holds OLD.
  const auto records = concat({
      completeSlot(backupOf(1), OLD, BOARD[1], 0x40),
      completeSlot(STORE, MAC, BOARD[1], 0x20),
  });
  const Plan plan = BondMigration::plan(records, 1, BOARD);

  assertSame(MAC, plan.owners[1]);
  assertWritten(plan, "our_sec_1", secOf(MAC, 1, 0x20));
  assertWritten(plan, "local_irk_1", blobOf(BOARD[1], 23, 0x20));
  TEST_ASSERT_EQUAL(9, plan.writes.size());
  // Slots 1 and 3 have no backup: their own records are all missing.
  assertMissing({"our_sec", "peer_sec", "local_irk"}, plan.slots[0].missing);
  assertMissing({"our_sec", "peer_sec", "local_irk"}, plan.slots[2].missing);
}

void test_renumbered_keys_are_unique_and_count_up_from_1() {
  // Every source numbers its records from 1, and one uses gaps.
  auto slot2 = completeSlot(backupOf(1), MAC, BOARD[1], 0x20);
  for (auto &r : slot2)
    r.key = r.key.substr(0, r.key.rfind('_') + 1) +
            (r.key.rfind("cccd_sec_", 0) == 0
                 ? std::to_string(std::stoi(r.key.substr(9)) * 3)
                 : "4");
  const auto records = concat({
      completeSlot(backupOf(0), WIN, BOARD[0], 0x10),
      slot2,
      completeSlot(STORE, THIRD, BOARD[2], 0x30),
  });
  const Plan plan = BondMigration::plan(records, 2, BOARD);

  TEST_ASSERT_EQUAL(27, plan.writes.size());
  const std::map<std::string, int> expectedCount = {
      {"our_sec", 3},  {"peer_sec", 3},  {"cccd_sec", 12},
      {"csfc_sec", 3}, {"local_irk", 3}, {"rpa_rec", 3}};
  for (const auto &[kind, count] : expectedCount)
    for (int n = 1; n <= count; n++)
      TEST_ASSERT_NOT_NULL_MESSAGE(
          written(plan, kind + "_" + std::to_string(n)), kind.c_str());
  std::vector<std::string> keys;
  for (const auto &r : plan.writes)
    keys.push_back(r.key);
  std::sort(keys.begin(), keys.end());
  TEST_ASSERT_TRUE(std::adjacent_find(keys.begin(), keys.end()) == keys.end());
  // Slot 2's records follow slot 1's, in their original order.
  assertWritten(plan, "cccd_sec_5", blobOf(MAC, 16, 0x20));
  assertWritten(plan, "cccd_sec_8", blobOf(MAC, 16, 0x23));
  assertSame(MAC, plan.owners[1]);
}

void test_nothing_to_migrate_plans_no_writes_and_no_owners() {
  const auto records = std::vector<Record>{
      {backupOf(0), "cccd_sec_1", blobOf(WIN, 16, 0x10)},
      {backupOf(0), "local_irk_1", blobOf(BOARD[0], 23, 0x10)},
      {backupOf(2), "our_sec_1", secOf(THIRD, 1, 0x30)},
      {STORE, "peer_sec_1", secOf(MAC, 1, 0x21)},
  };
  const Plan plan = BondMigration::plan(records, 1, BOARD);

  TEST_ASSERT_TRUE(plan.writes.empty());
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++) {
    TEST_ASSERT_FALSE(plan.owners[slot].has_value());
    TEST_ASSERT_FALSE(plan.slots[slot].computer.has_value());
  }
  assertMissing({"our_sec", "peer_sec"}, plan.slots[0].missing);
  assertMissing({"our_sec", "local_irk"}, plan.slots[1].missing);
  assertMissing({"peer_sec", "local_irk"}, plan.slots[2].missing);
}

void test_slot_holding_a_replaced_computer_migrates_the_newest_pairing() {
  // OLD paired on slot 1 first (bond count 1), then WIN replaced it.
  auto records = completeSlot(backupOf(0), WIN, BOARD[0], 0x10);
  for (auto &r : records)
    if (r.key == "our_sec_1")
      r.blob = secOf(WIN, 2, 0x10);
    else if (r.key == "peer_sec_1")
      r.blob = secOf(WIN, 2, 0x11);
  records.push_back({backupOf(0), "our_sec_2", secOf(OLD, 1, 0x50)});
  records.push_back({backupOf(0), "peer_sec_2", secOf(OLD, 1, 0x51)});
  records.push_back({backupOf(0), "cccd_sec_5", blobOf(OLD, 16, 0x50)});
  const Plan plan = BondMigration::plan(records, 1, BOARD);

  assertSame(WIN, plan.owners[0]);
  assertWritten(plan, "our_sec_1", secOf(WIN, 2, 0x10));
  TEST_ASSERT_NULL(written(plan, "our_sec_2"));
  TEST_ASSERT_NULL(written(plan, "cccd_sec_5"));
  TEST_ASSERT_EQUAL(9, plan.writes.size());
}

void test_local_irk_of_another_slots_address_does_not_count() {
  auto records = completeSlot(backupOf(0), WIN, BOARD[0], 0x10);
  for (auto &r : records)
    if (r.key == "local_irk_1")
      r.blob = blobOf(BOARD[1], 23, 0x10);
  const Plan plan = BondMigration::plan(records, 1, BOARD);

  TEST_ASSERT_FALSE(plan.owners[0].has_value());
  assertMissing({"local_irk"}, plan.slots[0].missing);
  TEST_ASSERT_TRUE(plan.writes.empty());
}

void test_computer_complete_in_two_slots_migrates_only_for_the_first() {
  const auto records = concat({
      completeSlot(backupOf(0), WIN, BOARD[0], 0x10),
      completeSlot(backupOf(2), WIN, BOARD[2], 0x30),
  });
  const Plan plan = BondMigration::plan(records, 1, BOARD);

  assertSame(WIN, plan.owners[0]);
  TEST_ASSERT_FALSE(plan.owners[2].has_value());
  TEST_ASSERT_FALSE(plan.slots[2].computer.has_value());
  TEST_ASSERT_TRUE(plan.slots[2].sameComputerAs.has_value());
  TEST_ASSERT_EQUAL_UINT8(0, *plan.slots[2].sameComputerAs);
  TEST_ASSERT_EQUAL(9, plan.writes.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_field_state_migrates_slots_1_and_3_and_skips_slot_2);
  RUN_TEST(test_current_slot_is_taken_from_the_store_not_its_backup);
  RUN_TEST(test_renumbered_keys_are_unique_and_count_up_from_1);
  RUN_TEST(test_nothing_to_migrate_plans_no_writes_and_no_owners);
  RUN_TEST(test_slot_holding_a_replaced_computer_migrates_the_newest_pairing);
  RUN_TEST(test_local_irk_of_another_slots_address_does_not_count);
  RUN_TEST(test_computer_complete_in_two_slots_migrates_only_for_the_first);
  return UNITY_END();
}
