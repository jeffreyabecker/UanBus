#include <unity.h>

#include "panbus_test_support.h"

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
  frame.version = 2;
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
  frame.declared_length = static_cast<uint16_t>(TestPanBusT::MaxPayloadSize + 1U);

  fixture.bus.injectExternal(buildEncodedFrame(frame));

  TEST_ASSERT_EQUAL_INT(0, fixture.second.bus.available());
}

}  // namespace

void run_panbus_corruption_tests() {
  RUN_TEST(test_crc_corruption_rejects_frame);
  RUN_TEST(test_protocol_version_mismatch_is_discarded);
  RUN_TEST(test_overlong_length_field_is_rejected);
}
