#include <SlotBonds.h>
#include <unity.h>

using SlotBonds::Owners;

namespace {
const PeerAddress MAC = {0, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66}};
const PeerAddress WIN = {1, {0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xc6}};
const PeerAddress PHONE = {1, {0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xf6}};
const PeerAddress LAPTOP = {0, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};

void assertOwner(const PeerAddress &expected, const Owners &owners,
                 uint8_t slot) {
  TEST_ASSERT_TRUE(owners[slot].has_value());
  TEST_ASSERT_TRUE(*owners[slot] == expected);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_first_pairing_on_empty_slot_owns_it_and_forgets_nothing() {
  const auto d = SlotBonds::onPaired(Owners{}, 1, MAC);
  assertOwner(MAC, d.owners, 1);
  TEST_ASSERT_FALSE(d.owners[0].has_value());
  TEST_ASSERT_FALSE(d.owners[2].has_value());
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_pairing_new_computer_replaces_slots_old_computer() {
  Owners owners{};
  owners[0] = WIN;
  owners[1] = MAC;
  const auto d = SlotBonds::onPaired(owners, 1, LAPTOP);
  assertOwner(LAPTOP, d.owners, 1);
  assertOwner(WIN, d.owners, 0);
  TEST_ASSERT_TRUE(d.forget.has_value());
  TEST_ASSERT_TRUE(*d.forget == MAC);
}

void test_same_computer_pairing_again_forgets_nothing() {
  Owners owners{};
  owners[0] = WIN;
  owners[1] = MAC;
  const auto d = SlotBonds::onPaired(owners, 1, MAC);
  assertOwner(MAC, d.owners, 1);
  assertOwner(WIN, d.owners, 0);
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_computer_moving_to_another_slot_leaves_its_old_slot() {
  Owners owners{};
  owners[0] = WIN;
  owners[1] = MAC;
  const auto d = SlotBonds::onPaired(owners, 2, MAC);
  assertOwner(MAC, d.owners, 2);
  TEST_ASSERT_FALSE(d.owners[1].has_value());
  assertOwner(WIN, d.owners, 0);
  TEST_ASSERT_FALSE(d.forget.has_value());
}

void test_overflow_deletes_a_computer_no_slot_owns() {
  Owners owners{};
  owners[0] = WIN;
  owners[1] = MAC;
  owners[2] = LAPTOP;
  const auto victim =
      SlotBonds::overflowVictim(owners, {WIN, MAC, PHONE, LAPTOP});
  TEST_ASSERT_TRUE(victim.has_value());
  TEST_ASSERT_TRUE(*victim == PHONE);
}

void test_overflow_never_deletes_another_slots_computer() {
  Owners owners{};
  owners[0] = WIN;
  owners[1] = MAC;
  owners[2] = LAPTOP;
  TEST_ASSERT_FALSE(
      SlotBonds::overflowVictim(owners, {WIN, MAC, LAPTOP}).has_value());
}

void test_boot_cleanup_returns_every_computer_no_slot_owns() {
  Owners owners{};
  owners[0] = WIN;
  owners[2] = MAC;
  const auto found =
      SlotBonds::orphans(owners, {PHONE, WIN, LAPTOP, MAC});
  TEST_ASSERT_EQUAL(2, found.size());
  TEST_ASSERT_TRUE(found[0] == PHONE);
  TEST_ASSERT_TRUE(found[1] == LAPTOP);
  TEST_ASSERT_TRUE(SlotBonds::orphans(owners, {WIN, MAC}).empty());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_pairing_on_empty_slot_owns_it_and_forgets_nothing);
  RUN_TEST(test_pairing_new_computer_replaces_slots_old_computer);
  RUN_TEST(test_same_computer_pairing_again_forgets_nothing);
  RUN_TEST(test_computer_moving_to_another_slot_leaves_its_old_slot);
  RUN_TEST(test_overflow_deletes_a_computer_no_slot_owns);
  RUN_TEST(test_overflow_never_deletes_another_slots_computer);
  RUN_TEST(test_boot_cleanup_returns_every_computer_no_slot_owns);
  return UNITY_END();
}
