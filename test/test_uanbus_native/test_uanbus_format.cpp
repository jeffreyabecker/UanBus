#include <unity.h>

#include <vector>

#include "uanbus_test_support.h"

namespace {

void test_uint8_identifier_serializes_on_wire(void) {
  TwoNodeFixture fixture(0x12U, 0x34U);
  static const uint8_t payload[] = {'i', 'd'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x34U, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(1, fixture.bus.transmissions().size());

  const std::vector<uint8_t> raw = decodeWireFrame(fixture.bus.transmissions()[0].bytes);
  TEST_ASSERT_EQUAL_HEX8(0x00, raw[0]);
  TEST_ASSERT_EQUAL_HEX8(0x10, raw[1]);
  TEST_ASSERT_EQUAL_HEX8(0x12, raw[2]);
  TEST_ASSERT_EQUAL_HEX8(0x34, raw[3]);
}

void test_uint16_crc_serializes_little_endian_on_wire(void) {
  TwoNodeFixture fixture(0x12U, 0x34U);
  static const uint8_t payload[] = {'c', '1', '6'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x34U, payload, sizeof(payload)));
  const std::vector<uint8_t> raw = decodeWireFrame(fixture.bus.transmissions()[0].bytes);
  const uint16_t expected_crc = computeTestCrc16(raw.data(), raw.size() - sizeof(uint16_t));
  const uint16_t actual_crc =
      readLittleEndianValue<uint16_t>(&raw[raw.size() - sizeof(uint16_t)]);

  TEST_ASSERT_EQUAL_HEX16(expected_crc, actual_crc);
}

void test_crc16_round_trip_succeeds(void) {
  TwoNodeFixture fixture(0x21U, 0x22U);
  static const uint8_t payload[] = {'c', '1', '6', 'r'};
  UanBusTestType::FrameView result;
  uint8_t output[UanBusTestType::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x22U, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_direct_frame_encoding_sets_protocol_version(void) {
  TestUanBusT::Core framing(0x12U);
  TestUanBusT::Frame frame = {};
  uint8_t encoded[TestUanBusT::Core::MaxEncodedFrameSize] = {};
  size_t encoded_size = 0;
  static const uint8_t payload[] = {'v', 'e', 'r'};

  frame.control = 0x002AU;
  frame.source = 0x12U;
  frame.destination = 0x34U;
  frame.length = sizeof(payload);
  memcpy(frame.payload, payload, sizeof(payload));

  TEST_ASSERT_TRUE(framing.encodeFrame(frame, encoded, encoded_size));

  const std::vector<uint8_t> raw =
      decodeWireFrame(std::vector<uint8_t>(encoded, encoded + encoded_size));
  const uint16_t encoded_control = readLittleEndianValue<uint16_t>(raw.data());

  TEST_ASSERT_EQUAL_HEX16(TestUanBusT::makeControl(0x002AU), encoded_control);
}

}  // namespace

void run_uanbus_format_tests() {
  RUN_TEST(test_uint8_identifier_serializes_on_wire);
  RUN_TEST(test_uint16_crc_serializes_little_endian_on_wire);
  RUN_TEST(test_crc16_round_trip_succeeds);
  RUN_TEST(test_direct_frame_encoding_sets_protocol_version);
}