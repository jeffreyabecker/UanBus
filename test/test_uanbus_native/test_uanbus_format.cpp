#include <unity.h>

#include <vector>

#include "uanbus_test_support.h"

namespace {

void test_uint16_identifier_serializes_little_endian_on_wire(void) {
  TwoNodeFixtureT<uint16_t, uint16_t> fixture(0x1234U, 0x3456U);
  static const uint8_t payload[] = {'i', 'd'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x3456U, payload, sizeof(payload)));
  TEST_ASSERT_EQUAL_UINT(1, fixture.bus.transmissions().size());

  const std::vector<uint8_t> raw = decodeWireFrame(fixture.bus.transmissions()[0].bytes);
  TEST_ASSERT_EQUAL_HEX8(0x34, raw[2]);
  TEST_ASSERT_EQUAL_HEX8(0x12, raw[3]);
  TEST_ASSERT_EQUAL_HEX8(0x56, raw[4]);
  TEST_ASSERT_EQUAL_HEX8(0x34, raw[5]);
}

void test_uint16_identifier_round_trip_preserves_addressing(void) {
  TwoNodeFixtureT<uint16_t, uint16_t> fixture(0x1111U, 0x2222U);
  static const uint8_t payload[] = {'1', '6'};
  UanBusTestType<uint16_t, uint16_t>::PacketView result;
  uint8_t output[UanBusTestType<uint16_t, uint16_t>::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x2222U, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_HEX16(0x1111U, result.source);
  TEST_ASSERT_EQUAL_HEX16(0x2222U, result.destination);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_uint32_identifier_round_trip_preserves_addressing(void) {
  TwoNodeFixtureT<uint32_t, uint16_t> fixture(0x01020304UL, 0xA0B0C0D0UL);
  static const uint8_t payload[] = {'3', '2'};
  UanBusTestType<uint32_t, uint16_t>::PacketView result;
  uint8_t output[UanBusTestType<uint32_t, uint16_t>::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0xA0B0C0D0UL, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_HEX32(0x01020304UL, result.source);
  TEST_ASSERT_EQUAL_HEX32(0xA0B0C0D0UL, result.destination);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_uint16_crc_serializes_little_endian_on_wire(void) {
  TwoNodeFixtureT<uint8_t, uint16_t> fixture(0x12U, 0x34U);
  static const uint8_t payload[] = {'c', '1', '6'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x34U, payload, sizeof(payload)));
  const std::vector<uint8_t> raw = decodeWireFrame(fixture.bus.transmissions()[0].bytes);
  const uint16_t expected_crc =
      computeTestCrc<uint16_t>(raw.data(), raw.size() - sizeof(uint16_t));
  const uint16_t actual_crc =
      readLittleEndianValue<uint16_t>(&raw[raw.size() - sizeof(uint16_t)]);

  TEST_ASSERT_EQUAL_HEX16(expected_crc, actual_crc);
}

void test_uint8_crc_round_trip_succeeds(void) {
  TwoNodeFixtureT<uint8_t, uint8_t> fixture(0x21U, 0x22U);
  static const uint8_t payload[] = {'c', '8'};
  UanBusTestType<uint8_t, uint8_t>::PacketView result;
  uint8_t output[UanBusTestType<uint8_t, uint8_t>::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x22U, payload, sizeof(payload)));
  result.payload = output;
  result.length = sizeof(output);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), fixture.second.bus.receive(result));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, output, sizeof(payload));
}

void test_uint32_crc_serializes_little_endian_on_wire(void) {
  TwoNodeFixtureT<uint8_t, uint32_t> fixture(0x31U, 0x32U);
  static const uint8_t payload[] = {'c', '3', '2'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(0x32U, payload, sizeof(payload)));
  const std::vector<uint8_t> raw = decodeWireFrame(fixture.bus.transmissions()[0].bytes);
  const uint32_t expected_crc =
      computeTestCrc<uint32_t>(raw.data(), raw.size() - sizeof(uint32_t));
  const uint32_t actual_crc =
      readLittleEndianValue<uint32_t>(&raw[raw.size() - sizeof(uint32_t)]);

  TEST_ASSERT_EQUAL_HEX32(expected_crc, actual_crc);
}

}  // namespace

void run_uanbus_format_tests() {
  RUN_TEST(test_uint16_identifier_serializes_little_endian_on_wire);
  RUN_TEST(test_uint16_identifier_round_trip_preserves_addressing);
  RUN_TEST(test_uint32_identifier_round_trip_preserves_addressing);
  RUN_TEST(test_uint16_crc_serializes_little_endian_on_wire);
  RUN_TEST(test_uint8_crc_round_trip_succeeds);
  RUN_TEST(test_uint32_crc_serializes_little_endian_on_wire);
}