#include <unity.h>

#include <vector>

#include "panbus_test_support.h"

namespace {

void test_zero_length_payload_frame_is_received(void) {
  TwoNodeFixture fixture;
  static const uint8_t placeholder[] = {0};
  TestPanBusT::ReadResult result;
  uint8_t output[1] = {0xFFU};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, placeholder, 0));
  fixture.second.bus.poll();
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output, 0));
  TEST_ASSERT_EQUAL_UINT(0, result.length);
  TEST_ASSERT_EQUAL_UINT(0, result.bytes_read);
  TEST_ASSERT_FALSE(result.truncated);
}

void test_maximum_payload_round_trip(void) {
  TwoNodeFixture fixture;
  std::vector<uint8_t> payload(TestPanBusT::MaxPayloadSize);
  std::vector<uint8_t> output(TestPanBusT::MaxPayloadSize);
  TestPanBusT::ReadResult result;

  for (size_t index = 0; index < payload.size(); ++index) {
    payload[index] = static_cast<uint8_t>(index & 0xFFU);
  }

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload.data(), payload.size()));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(payload.size()), fixture.second.bus.available());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output.data(), output.size()));
  TEST_ASSERT_EQUAL_UINT(payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload.data(), output.data(), payload.size());
}

void test_escaped_payload_bytes_round_trip(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {0x7EU, 0x7DU, 'x'};
  TestPanBusT::ReadResult result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_receive_recovers_after_timeout_from_truncated_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t first_payload[] = {'b', 'a', 'd'};
  static const uint8_t second_payload[] = {'g', 'o', 'o', 'd'};
  TestPanBusT::ReadResult result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};

  fixture.faults.truncateDelivery(3);
  TEST_ASSERT_TRUE(fixture.first.bus.send(2, first_payload, sizeof(first_payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());

  fixture.faults.reset();
  fixture.advance(2000);
  fixture.second.bus.poll();

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, second_payload, sizeof(second_payload)));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_payload, output, sizeof(second_payload));
}

void test_poll_only_receive_progression_handles_bytewise_arrival(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  TestPanBusT::ReadResult result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  frame.source = 9;
  frame.destination = 2;
  frame.payload.push_back('s');
  frame.payload.push_back('l');
  frame.payload.push_back('o');
  frame.payload.push_back('w');
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());
  const std::vector<uint8_t> encoded = buildEncodedFrame(frame);

  for (size_t index = 0; index < encoded.size(); ++index) {
    scheduleExternalInjection(fixture.bus,
                              static_cast<uint32_t>((index + 1U) * 100U),
                              std::vector<uint8_t>(1U, encoded[index]));
  }

  for (size_t index = 0; index < encoded.size() - 1U; ++index) {
    fixture.advance(100U);
    fixture.second.bus.poll();
    TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
  }

  fixture.advance(100U);
  TEST_ASSERT_EQUAL_INT(4, fixture.second.bus.available());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.payload.data(), output, frame.payload.size());
}

void test_multiple_frames_in_one_serial_drain_are_received_one_by_one(void) {
  TwoNodeFixture fixture;
  TestFrameSpec first_frame;
  TestFrameSpec second_frame;
  TestPanBusT::ReadResult result;
  uint8_t output[TestPanBusT::MaxPayloadSize] = {};
  std::vector<uint8_t> encoded;

  first_frame.source = 9;
  first_frame.destination = 2;
  first_frame.payload.assign({'o', 'n', 'e'});
  first_frame.declared_length = static_cast<uint16_t>(first_frame.payload.size());

  second_frame.source = 9;
  second_frame.destination = 2;
  second_frame.payload.assign({'t', 'w', 'o'});
  second_frame.declared_length = static_cast<uint16_t>(second_frame.payload.size());

  encoded = buildEncodedFrame(first_frame);
  {
    const std::vector<uint8_t> second_encoded = buildEncodedFrame(second_frame);
    encoded.insert(encoded.end(), second_encoded.begin(), second_encoded.end());
  }

  fixture.bus.injectExternal(encoded);

  TEST_ASSERT_EQUAL_INT(static_cast<int>(first_frame.payload.size()), fixture.second.bus.available());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(first_frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(first_frame.payload.data(), output, first_frame.payload.size());

  memset(output, 0, sizeof(output));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(second_frame.payload.size()), fixture.second.bus.available());
  TEST_ASSERT_TRUE(fixture.second.bus.receive(result, output));
  TEST_ASSERT_EQUAL_UINT(second_frame.payload.size(), result.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second_frame.payload.data(), output, second_frame.payload.size());
}

}  // namespace

void run_panbus_receive_tests() {
  RUN_TEST(test_zero_length_payload_frame_is_received);
  RUN_TEST(test_maximum_payload_round_trip);
  RUN_TEST(test_escaped_payload_bytes_round_trip);
  RUN_TEST(test_receive_recovers_after_timeout_from_truncated_frame);
  RUN_TEST(test_poll_only_receive_progression_handles_bytewise_arrival);
  RUN_TEST(test_multiple_frames_in_one_serial_drain_are_received_one_by_one);
}
