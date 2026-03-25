#include <unity.h>

#include "uanbus_test_support.h"

namespace {

void test_wrong_destination_is_ignored(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'n', 'o'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(3, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_broadcast_delivery_reaches_other_nodes(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'b', 'u', 's'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(TestUanBusT::BroadcastId, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8(TestUanBusT::BroadcastId, result.destination);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_self_echo_frame_is_ignored(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  frame.source = 1;
  frame.destination = 1;
  frame.payload.push_back('e');
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  fixture.bus.injectExternal(buildEncodedFrame(frame));

  TEST_ASSERT_EQUAL_INT(0, fixture.first.bus.available());
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_pending_packet_blocks_next_valid_packet(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'1', 's', 't'};
  static const uint8_t second_payload[] = {'2', 'n', 'd'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(first_payload)), fixture.second.bus.available());

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, second_payload, sizeof(second_payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_payload, output, sizeof(first_payload));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_next_packet_is_accepted_after_receive(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'a'};
  static const uint8_t second_payload[] = {'b', 'b'};
  TestUanBusT::PacketView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, first_payload, sizeof(first_payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(first_payload), fixture.second.bus.receive(result));
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(second_payload)), fixture.second.bus.available());
}

}  // namespace

void run_uanbus_addressing_tests() {
  RUN_TEST(test_wrong_destination_is_ignored);
  RUN_TEST(test_broadcast_delivery_reaches_other_nodes);
  RUN_TEST(test_self_echo_frame_is_ignored);
  RUN_TEST(test_pending_packet_blocks_next_valid_packet);
  RUN_TEST(test_next_packet_is_accepted_after_receive);
}
