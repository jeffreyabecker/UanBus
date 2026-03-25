#include <unity.h>

#include "uanbus_test_support.h"

namespace {

using TestDiscovery = uanbus_discovery::Discovery<TestUanBusT>;

void test_send_announcement_uses_discovery_payload(void) {
  TwoNodeFixture fixture;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};
  TestDiscovery::Message message;

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_TRUE(TestDiscovery::decode(frame.payload, frame.length, message));
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement, message.type);
}

void test_enumeration_request_triggers_response(void) {
  TwoNodeFixture fixture;
  TestDiscovery first_discovery;
  TestDiscovery second_discovery;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(first_discovery.sendEnumerationRequest(fixture.first.bus));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_TRUE(second_discovery.handleFrame(fixture.second.bus, frame, 10U));

  TEST_ASSERT_TRUE(fixture.first.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_TRUE(first_discovery.handleFrame(fixture.first.bus, frame, 20U, false));
}

void test_handle_frame_accepts_announcement_without_response(void) {
  TwoNodeFixture fixture;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_TRUE(discovery.handleFrame(fixture.second.bus, frame, 15U, false));
  TEST_ASSERT_FALSE(fixture.first.bus.receive(frame));
}

void test_handle_frame_can_ignore_requests_without_response(void) {
  TwoNodeFixture fixture;
  TestDiscovery controller_discovery;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};

  TEST_ASSERT_TRUE(controller_discovery.sendEnumerationRequest(fixture.first.bus));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_EQUAL_UINT(TestDiscovery::PayloadSize, frame.length);
  TEST_ASSERT_TRUE(discovery.handleFrame(fixture.second.bus, frame, 10U, false));
  TEST_ASSERT_FALSE(fixture.first.bus.receive(frame));
}

void test_non_discovery_payload_is_ignored(void) {
  TwoNodeFixture fixture;
  TestDiscovery discovery;
  TestUanBusT::Frame frame = {};
  static const uint8_t payload[] = {'n', 'o', 'p', 'e'};

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(frame));
  TEST_ASSERT_FALSE(discovery.handleFrame(fixture.second.bus, frame, 10U, false));
}

}  // namespace

void run_uanbus_discovery_tests() {
  RUN_TEST(test_send_announcement_uses_discovery_payload);
  RUN_TEST(test_enumeration_request_triggers_response);
  RUN_TEST(test_handle_frame_accepts_announcement_without_response);
  RUN_TEST(test_handle_frame_can_ignore_requests_without_response);
  RUN_TEST(test_non_discovery_payload_is_ignored);
}