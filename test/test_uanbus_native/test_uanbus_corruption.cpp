#include <unity.h>

#include "uanbus_test_support.h"

namespace {

void test_crc_corruption_rejects_frame(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'c', 'r', 'c'};

  fixture.faults.flipByte(3, 0x01U);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_protocol_version_mismatch_is_discarded(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  frame.source = 9;
  frame.destination = 2;
  frame.control = makeTestControl(2);
  frame.payload.push_back('v');
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());

  fixture.bus.injectExternal(buildEncodedFrame(frame));

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_overlong_length_field_is_rejected(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  frame.source = 9;
  frame.destination = 2;
  frame.declared_length = static_cast<uint16_t>(TestUanBusT::MaxPayloadSize + 1U);

  fixture.bus.injectExternal(buildEncodedFrame(frame));

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_header_corruption_is_rejected_by_crc(void) {
  TwoNodeFixture fixture;
  static const uint8_t payload[] = {'h', 'd', 'r'};

  fixture.faults.flipByte(4, 0x04U);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_corrupted_escape_sequence_does_not_deliver_packet(void) {
  TwoNodeFixture fixture;
  TestFrameSpec frame;
  frame.source = 9;
  frame.destination = 2;
  frame.payload.push_back(0x7EU);
  frame.declared_length = static_cast<uint16_t>(frame.payload.size());
  std::vector<uint8_t> encoded = buildEncodedFrame(frame);

  for (size_t index = 1; index < encoded.size(); ++index) {
    if (encoded[index] == 0x7DU) {
      encoded[index] = 0x7EU;
      break;
    }
  }

  fixture.bus.injectExternal(encoded);

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

void test_overlong_raw_frame_resets_receiver_and_allows_recovery(void) {
  TwoNodeFixture fixture;
  std::vector<uint8_t> raw_overflow(1U + 129U, 0x11U);
  TestUanBusT::FrameView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};
  static const uint8_t payload[] = {'o', 'k'};
  raw_overflow[0] = 0x7EU;

  fixture.bus.injectExternal(raw_overflow);
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_stray_escape_byte_times_out_and_allows_recovery(void) {
  TwoNodeFixture fixture;
  TestUanBusT::FrameView result;
  uint8_t output[TestUanBusT::MaxPayloadSize] = {};
  static const uint8_t payload[] = {'r', 'e', 'c'};
  const std::vector<uint8_t> malformed = {0x7EU, 0x7DU};

  fixture.bus.injectExternal(malformed);
  fixture.advance(2000U);
  fixture.second.bus.poll();
  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

}  // namespace

void run_uanbus_corruption_tests() {
  RUN_TEST(test_crc_corruption_rejects_frame);
  RUN_TEST(test_protocol_version_mismatch_is_discarded);
  RUN_TEST(test_overlong_length_field_is_rejected);
  RUN_TEST(test_header_corruption_is_rejected_by_crc);
  RUN_TEST(test_corrupted_escape_sequence_does_not_deliver_packet);
  RUN_TEST(test_overlong_raw_frame_resets_receiver_and_allows_recovery);
  RUN_TEST(test_stray_escape_byte_times_out_and_allows_recovery);
}
