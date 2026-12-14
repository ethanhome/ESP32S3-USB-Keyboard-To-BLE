#include <SlotBonds.h>
#include <unity.h>

using SlotBonds::Owners;
using SlotBonds::PeerAddress;

namespace {
const PeerAddress MAC = {0, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66}};
const PeerAddress WIN = {1, {0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xc6}};
const PeerAddress PHONE = {1, {0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xf6}};
const PeerAddress LAPTOP = {0, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};

// The owner table with slots 0, 1 and 2 owned by the given computers;
// nullptr leaves a slot empty.
Owners ownersOf(const PeerAddress *slot0, const PeerAddress *slot1,
                const PeerAddress *slot2) {
  Owners owners{};
  const PeerAddress *given[] = {slot0, slot1, slot2};
  for (uint8_t slot = 0; slot < SlotBonds::NUM_SLOTS; slot++)
    if (given[slot])
      owners[slot] = *given[slot];
  return owners;
}

void assertSame(const PeerAddress &expected,
                const std::optional<PeerAddress> &actual) {
  TEST_ASSERT_TRUE(actual.has_value());
  TEST_ASSERT_EQUAL_UINT8(expected.type, actual->type);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected.val, actual->val, 6);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_first_pairing_on_empty_slot_owns_it_and_forgets_nothing() {
  const auto d = SlotBonds::onPaired(Owners{}, 1, MAC);
  assertSame(MAC, d.owners[1]);
  TEST_ASSERT_FALSE(d.owners[0].has_value());
  TEST_ASSERT_FALSE(d.owners[2].has_value());
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_pairing_new_computer_replaces_slots_old_computer() {
  const auto d = SlotBonds::onPaired(ownersOf(&WIN, &MAC, nullptr), 1, LAPTOP);
  assertSame(LAPTOP, d.owners[1]);
  assertSame(WIN, d.owners[0]);
  assertSame(MAC, d.forget);
}

void test_same_computer_pairing_again_forgets_nothing() {
  const auto d = SlotBonds::onPaired(ownersOf(&WIN, &MAC, nullptr), 1, MAC);
  assertSame(MAC, d.owners[1]);
  assertSame(WIN, d.owners[0]);
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_computer_moving_to_another_slot_leaves_its_old_slot() {
  const auto d = SlotBonds::onPaired(ownersOf(&WIN, &MAC, nullptr), 2, MAC);
  assertSame(MAC, d.owners[2]);
  TEST_ASSERT_FALSE(d.owners[1].has_value());
  assertSame(WIN, d.owners[0]);
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_computer_moving_onto_owned_slot_replaces_that_slots_computer() {
  const auto d = SlotBonds::onPaired(ownersOf(&WIN, &MAC, nullptr), 0, MAC);
  assertSame(MAC, d.owners[0]);
  TEST_ASSERT_FALSE(d.owners[1].has_value());
  TEST_ASSERT_FALSE(d.owners[2].has_value());
  assertSame(WIN, d.forget);
}

void test_pairing_never_forgets_a_computer_another_slot_still_owns() {
  // A damaged owner table naming WIN twice must not cost slot 0 its bond.
  const auto d = SlotBonds::onPaired(ownersOf(&WIN, &WIN, nullptr), 1, MAC);
  assertSame(MAC, d.owners[1]);
  assertSame(WIN, d.owners[0]);
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_overflow_deletes_a_computer_no_slot_owns() {
  assertSame(PHONE, SlotBonds::overflowVictim(ownersOf(&WIN, &MAC, &LAPTOP),
                                              {WIN, MAC, PHONE, LAPTOP}));
}

void test_overflow_never_deletes_another_slots_computer() {
  TEST_ASSERT_FALSE(SlotBonds::overflowVictim(ownersOf(&WIN, &MAC, &LAPTOP),
                                              {WIN, MAC, LAPTOP})
                        .has_value());
}

void test_boot_cleanup_returns_every_computer_no_slot_owns() {
  const Owners owners = ownersOf(&WIN, nullptr, &MAC);
  const auto found = SlotBonds::orphans(owners, {PHONE, WIN, LAPTOP, MAC});
  TEST_ASSERT_EQUAL(2, found.size());
  assertSame(PHONE, found[0]);
  assertSame(LAPTOP, found[1]);
  TEST_ASSERT_TRUE(SlotBonds::orphans(owners, {WIN, MAC}).empty());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_pairing_on_empty_slot_owns_it_and_forgets_nothing);
  RUN_TEST(test_pairing_new_computer_replaces_slots_old_computer);
  RUN_TEST(test_same_computer_pairing_again_forgets_nothing);
  RUN_TEST(test_computer_moving_to_another_slot_leaves_its_old_slot);
  RUN_TEST(test_computer_moving_onto_owned_slot_replaces_that_slots_computer);
  RUN_TEST(test_pairing_never_forgets_a_computer_another_slot_still_owns);
  RUN_TEST(test_overflow_deletes_a_computer_no_slot_owns);
  RUN_TEST(test_overflow_never_deletes_another_slots_computer);
  RUN_TEST(test_boot_cleanup_returns_every_computer_no_slot_owns);
  return UNITY_END();
}
