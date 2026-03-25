#include <unity.h>

#include "uanbus_test_support.h"

namespace {

using TestDiscovery = uanbus_discovery::Discovery<TestUanBusT>;

void test_send_announcement_uses_discovery_payload(void) {
  TwoNodeFixture fixture;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  const uint8_t message_type = TestDiscovery::decode(frame);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement, message_type);
  TEST_ASSERT_EQUAL_UINT8(TestUanBusT::BroadcastId, frame.destination);
}

void test_enumeration_response_uses_announcement_payload_with_unicast_destination(void) {
  TwoNodeFixture fixture;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(discovery.sendEnumerationResponse(fixture.first.bus, 2));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  const uint8_t message_type = TestDiscovery::decode(frame);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement, message_type);
  TEST_ASSERT_EQUAL_UINT8(2, frame.destination);
}

void test_enumeration_request_does_not_auto_respond(void) {
  TwoNodeFixture fixture;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(TestDiscovery::sendEnumerationRequest(fixture.first.bus));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::EnumerationRequest,
                          TestDiscovery::decode(frame));
  TEST_ASSERT_FALSE(fixture.first.bus.receive(frame));
}

void test_decode_accepts_announcement_without_response(void) {
  TwoNodeFixture fixture;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(TestDiscovery::sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement,
                          TestDiscovery::decode(frame));
  TEST_ASSERT_FALSE(fixture.first.bus.receive(frame));
}

void test_consumer_can_explicitly_respond_to_enumeration_request(void) {
  TwoNodeFixture fixture;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(TestDiscovery::sendEnumerationRequest(fixture.first.bus));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  const uint8_t message_type = TestDiscovery::decode(frame);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::EnumerationRequest, message_type);
  TEST_ASSERT_TRUE(TestDiscovery::sendEnumerationResponse(fixture.second.bus, frame.source));

  TEST_ASSERT_TRUE(fixture.first.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement,
                          TestDiscovery::decode(frame));
}

void test_non_discovery_payload_is_ignored(void) {
  TwoNodeFixture fixture;
  TestUanBusT::Frame frame = {};
  static const uint8_t payload[] = {'n', 'o', 'p', 'e'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT8(0, TestDiscovery::decode(frame));
}

}  // namespace

void run_uanbus_discovery_tests() {
  RUN_TEST(test_send_announcement_uses_discovery_payload);
  RUN_TEST(test_enumeration_response_uses_announcement_payload_with_unicast_destination);
  RUN_TEST(test_enumeration_request_does_not_auto_respond);
  RUN_TEST(test_decode_accepts_announcement_without_response);
  RUN_TEST(test_consumer_can_explicitly_respond_to_enumeration_request);
  RUN_TEST(test_non_discovery_payload_is_ignored);
}