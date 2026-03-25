#include <unity.h>

#include "panbus_test_support.h"

namespace {

void test_ring_buffer_starts_empty(void) {
  PanBusRingBuffer<uint8_t, 4> buffer;
  uint8_t value = 0xFFU;

  TEST_ASSERT_TRUE(buffer.empty());
  TEST_ASSERT_FALSE(buffer.full());
  TEST_ASSERT_EQUAL_UINT(0, buffer.size());
  TEST_ASSERT_FALSE(buffer.peek(value));
  TEST_ASSERT_FALSE(buffer.pop(value));
}

void test_ring_buffer_push_pop_preserves_fifo_order(void) {
  PanBusRingBuffer<uint8_t, 4> buffer;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(0x11U));
  TEST_ASSERT_TRUE(buffer.push(0x22U));
  TEST_ASSERT_TRUE(buffer.push(0x33U));
  TEST_ASSERT_EQUAL_UINT(3, buffer.size());

  TEST_ASSERT_TRUE(buffer.peek(value));
  TEST_ASSERT_EQUAL_HEX8(0x11U, value);

  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x11U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x22U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x33U, value);
  TEST_ASSERT_TRUE(buffer.empty());
}

void test_ring_buffer_wraparound_reuses_storage_without_reordering(void) {
  PanBusRingBuffer<uint8_t, 4> buffer;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(1U));
  TEST_ASSERT_TRUE(buffer.push(2U));
  TEST_ASSERT_TRUE(buffer.push(3U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(1U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(2U, value);

  TEST_ASSERT_TRUE(buffer.push(4U));
  TEST_ASSERT_TRUE(buffer.push(5U));
  TEST_ASSERT_EQUAL_UINT(3, buffer.size());

  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(3U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(4U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(5U, value);
  TEST_ASSERT_TRUE(buffer.empty());
}

void test_ring_buffer_full_condition_rejects_new_pushes(void) {
  PanBusRingBuffer<uint8_t, 3> buffer;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(7U));
  TEST_ASSERT_TRUE(buffer.push(8U));
  TEST_ASSERT_TRUE(buffer.push(9U));
  TEST_ASSERT_TRUE(buffer.full());
  TEST_ASSERT_FALSE(buffer.push(10U));
  TEST_ASSERT_EQUAL_UINT(3, buffer.size());

  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(7U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(8U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(9U, value);
}

void test_ring_buffer_clear_resets_state(void) {
  PanBusRingBuffer<uint8_t, 3> buffer;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(0xAAU));
  TEST_ASSERT_TRUE(buffer.push(0xBBU));
  buffer.clear();

  TEST_ASSERT_TRUE(buffer.empty());
  TEST_ASSERT_EQUAL_UINT(0, buffer.size());
  TEST_ASSERT_FALSE(buffer.pop(value));
  TEST_ASSERT_TRUE(buffer.push(0xCCU));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0xCCU, value);
}

void test_ring_buffer_underflow_preserves_empty_state(void) {
  PanBusRingBuffer<uint8_t, 2> buffer;
  uint8_t value = 0x5AU;

  TEST_ASSERT_FALSE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x5AU, value);
  TEST_ASSERT_FALSE(buffer.peek(value));
  TEST_ASSERT_TRUE(buffer.empty());
  TEST_ASSERT_EQUAL_UINT(0, buffer.size());

  TEST_ASSERT_TRUE(buffer.push(0x10U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x10U, value);
  TEST_ASSERT_FALSE(buffer.pop(value));
  TEST_ASSERT_TRUE(buffer.empty());
  TEST_ASSERT_FALSE(buffer.full());
}

void test_ring_buffer_interleaved_push_pop_cycles_preserve_size_and_order(void) {
  PanBusRingBuffer<uint8_t, 4> buffer;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(1U));
  TEST_ASSERT_TRUE(buffer.push(2U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(1U, value);
  TEST_ASSERT_EQUAL_UINT(1, buffer.size());

  TEST_ASSERT_TRUE(buffer.push(3U));
  TEST_ASSERT_TRUE(buffer.push(4U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(2U, value);
  TEST_ASSERT_EQUAL_UINT(2, buffer.size());

  TEST_ASSERT_TRUE(buffer.push(5U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(3U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(4U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_UINT8(5U, value);
  TEST_ASSERT_TRUE(buffer.empty());
}

void test_ring_buffer_reserved_tail_commits_in_fifo_order(void) {
  PanBusRingBuffer<uint8_t, 3> buffer;
  uint8_t *reserved = NULL;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.push(0x11U));
  TEST_ASSERT_TRUE(buffer.reserveTail(reserved));
  TEST_ASSERT_TRUE(buffer.hasReservedTail());
  TEST_ASSERT_NOT_NULL(reserved);
  *reserved = 0x22U;

  TEST_ASSERT_EQUAL_UINT(1, buffer.size());
  TEST_ASSERT_FALSE(buffer.full());
  TEST_ASSERT_FALSE(buffer.push(0x33U));

  TEST_ASSERT_TRUE(buffer.commitReservedTail());
  TEST_ASSERT_FALSE(buffer.hasReservedTail());
  TEST_ASSERT_EQUAL_UINT(2, buffer.size());

  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x11U, value);
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x22U, value);
  TEST_ASSERT_TRUE(buffer.empty());
}

void test_ring_buffer_discard_reserved_tail_restores_capacity(void) {
  PanBusRingBuffer<uint8_t, 2> buffer;
  uint8_t *reserved = NULL;
  uint8_t value = 0;

  TEST_ASSERT_TRUE(buffer.reserveTail(reserved));
  TEST_ASSERT_TRUE(buffer.hasReservedTail());
  TEST_ASSERT_NOT_NULL(reserved);
  *reserved = 0x44U;

  TEST_ASSERT_FALSE(buffer.push(0x55U));
  TEST_ASSERT_FALSE(buffer.reserveTail(reserved));
  TEST_ASSERT_TRUE(buffer.discardReservedTail());
  TEST_ASSERT_FALSE(buffer.hasReservedTail());
  TEST_ASSERT_EQUAL_UINT(0, buffer.size());

  TEST_ASSERT_TRUE(buffer.push(0x66U));
  TEST_ASSERT_TRUE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0x66U, value);
  TEST_ASSERT_TRUE(buffer.empty());
}

void test_ring_buffer_clear_discards_reserved_tail(void) {
  PanBusRingBuffer<uint8_t, 2> buffer;
  uint8_t *reserved = NULL;
  uint8_t value = 0xAAU;

  TEST_ASSERT_TRUE(buffer.push(0x10U));
  TEST_ASSERT_TRUE(buffer.reserveTail(reserved));
  TEST_ASSERT_TRUE(buffer.hasReservedTail());
  TEST_ASSERT_NOT_NULL(reserved);
  *reserved = 0x20U;

  buffer.clear();

  TEST_ASSERT_FALSE(buffer.hasReservedTail());
  TEST_ASSERT_TRUE(buffer.empty());
  TEST_ASSERT_EQUAL_UINT(0, buffer.size());
  TEST_ASSERT_FALSE(buffer.pop(value));
  TEST_ASSERT_EQUAL_HEX8(0xAAU, value);
}

}  // namespace

void run_panbus_ring_buffer_tests() {
  RUN_TEST(test_ring_buffer_starts_empty);
  RUN_TEST(test_ring_buffer_push_pop_preserves_fifo_order);
  RUN_TEST(test_ring_buffer_wraparound_reuses_storage_without_reordering);
  RUN_TEST(test_ring_buffer_full_condition_rejects_new_pushes);
  RUN_TEST(test_ring_buffer_clear_resets_state);
  RUN_TEST(test_ring_buffer_underflow_preserves_empty_state);
  RUN_TEST(test_ring_buffer_interleaved_push_pop_cycles_preserve_size_and_order);
  RUN_TEST(test_ring_buffer_reserved_tail_commits_in_fifo_order);
  RUN_TEST(test_ring_buffer_discard_reserved_tail_restores_capacity);
  RUN_TEST(test_ring_buffer_clear_discards_reserved_tail);
}