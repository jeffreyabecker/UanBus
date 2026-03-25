#include <unity.h>

#include "panbus_test_support.h"

namespace {

typedef panbus_discovery::Directory<TestPanBusT, 8> TestDiscoveryDirectory;

void test_send_announcement_uses_discovery_payload(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory discovery;
  TestPanBusT::ReadResult packet;
  uint8_t payload[TestPanBusT::MaxPayloadSize] = {};
  TestDiscoveryDirectory::Message message;

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(packet, payload));
  TEST_ASSERT_TRUE(TestDiscoveryDirectory::decode(payload, packet.length, message));
  TEST_ASSERT_EQUAL_UINT8(panbus_discovery::ConnectionAnnouncement, message.type);
}

void test_enumeration_request_triggers_response_and_tracks_devices(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory first_discovery;
  TestDiscoveryDirectory second_discovery;
  TestPanBusT::ReadResult packet;
  uint8_t payload[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(first_discovery.sendEnumerationRequest(fixture.first.bus));

  TEST_ASSERT_TRUE(fixture.second.bus.receive(packet, payload));
  TEST_ASSERT_TRUE(second_discovery.handlePacket(fixture.second.bus, packet, payload, 10U));
  TEST_ASSERT_EQUAL_UINT(1, second_discovery.size());
  TEST_ASSERT_NOT_NULL(second_discovery.find(1));

  TEST_ASSERT_TRUE(fixture.first.bus.receive(packet, payload));
  TEST_ASSERT_TRUE(first_discovery.handlePacket(fixture.first.bus, packet, payload, 20U, false));
  TEST_ASSERT_EQUAL_UINT(1, first_discovery.size());
  TEST_ASSERT_NOT_NULL(first_discovery.find(2));
}

void test_prune_expired_removes_stale_devices(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory discovery;
  TestPanBusT::ReadResult packet;
  uint8_t payload[TestPanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  TEST_ASSERT_TRUE(fixture.second.bus.receive(packet, payload));
  TEST_ASSERT_TRUE(discovery.handlePacket(fixture.second.bus, packet, payload, 15U, false));
  TEST_ASSERT_NOT_NULL(discovery.find(1));

  discovery.pruneExpired(40U, 10U);
  TEST_ASSERT_NULL(discovery.find(1));
  TEST_ASSERT_EQUAL_UINT(0, discovery.size());
}

}  // namespace

void run_panbus_discovery_tests() {
  RUN_TEST(test_send_announcement_uses_discovery_payload);
  RUN_TEST(test_enumeration_request_triggers_response_and_tracks_devices);
  RUN_TEST(test_prune_expired_removes_stale_devices);
}