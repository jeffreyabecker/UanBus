#include <unity.h>

#include "uanbus_test_support.h"

namespace {

void test_available_reports_pending_payload_size(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'a', 'b', 'c', 'd', 'e'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), fixture.second.bus.available());
}

void test_receive_copies_payload_and_metadata(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'p', 'i', 'n', 'g'};
  TestUanBusT::Frame result = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_HEX16(TestUanBusT::DefaultControl, result.control);
  TEST_ASSERT_EQUAL_UINT8(1, result.source);
  TEST_ASSERT_EQUAL_UINT8(2, result.destination);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, result.payload, sizeof(payload));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_receive_preserves_full_payload_in_owned_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'1', '2', '3', '4', '5', '6'};
  TestUanBusT::Frame result = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(TestUanBusT::BroadcastId, payload, sizeof(payload)));

  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), fixture.second.bus.available());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, result.payload, sizeof(payload));
}

}  // namespace

void run_uanbus_transport_tests() {
  RUN_TEST(test_available_reports_pending_payload_size);
  RUN_TEST(test_receive_copies_payload_and_metadata);
  RUN_TEST(test_receive_preserves_full_payload_in_owned_frame);
}
