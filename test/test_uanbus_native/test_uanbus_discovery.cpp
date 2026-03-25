#include <unity.h>

#include "uanbus_test_support.h"

namespace {

using TestDiscoveryDirectory = uanbus_discovery::Directory<TestUanBusT, 8>;
using TestPeripheralDiscovery = uanbus_discovery::Directory<TestUanBusT, 0>;

void test_send_announcement_uses_discovery_payload(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory discovery;
  TestUanBusT::PacketView packet;
  uint8_t payload[TestUanBusT::MaxPayloadSize] = {};
  TestDiscoveryDirectory::Message message;

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.second.bus.receive(packet));
  TEST_ASSERT_EQUAL_UINT8(TestUanBusT::NoSequence, packet.sequence);
  TEST_ASSERT_TRUE(TestDiscoveryDirectory::decode(packet.payload, packet.length, message));
  TEST_ASSERT_EQUAL_UINT8(uanbus_discovery::ConnectionAnnouncement, message.type);
}

void test_enumeration_request_triggers_response_and_tracks_devices(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory first_discovery;
  TestDiscoveryDirectory second_discovery;
  TestUanBusT::PacketView packet;
  uint8_t payload[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(first_discovery.sendEnumerationRequest(fixture.first.bus));

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.second.bus.receive(packet));
  TEST_ASSERT_TRUE(second_discovery.handlePacket(fixture.second.bus, packet, 10U));
  TEST_ASSERT_EQUAL_UINT(1, second_discovery.size());
  TEST_ASSERT_NOT_NULL(second_discovery.find(1));

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.first.bus.receive(packet));
  TEST_ASSERT_TRUE(first_discovery.handlePacket(fixture.first.bus, packet, 20U, false));
  TEST_ASSERT_EQUAL_UINT(1, first_discovery.size());
  TEST_ASSERT_NOT_NULL(first_discovery.find(2));
}

void test_prune_expired_removes_stale_devices(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory discovery;
  TestUanBusT::PacketView packet;
  uint8_t payload[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(discovery.sendAnnouncement(fixture.first.bus));
  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.second.bus.receive(packet));
  TEST_ASSERT_TRUE(discovery.handlePacket(fixture.second.bus, packet, 15U, false));
  TEST_ASSERT_NOT_NULL(discovery.find(1));

  discovery.pruneExpired(40U, 10U);
  TEST_ASSERT_NULL(discovery.find(1));
  TEST_ASSERT_EQUAL_UINT(0, discovery.size());
}

void test_peripheral_discovery_auto_responds_without_tracking_devices(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory controller_discovery;
  TestPeripheralDiscovery peripheral_discovery;
  TestUanBusT::PacketView packet;
  uint8_t payload[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(controller_discovery.sendEnumerationRequest(fixture.first.bus));

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.second.bus.receive(packet));
  TEST_ASSERT_EQUAL_UINT8(TestUanBusT::NoSequence, packet.sequence);
  TEST_ASSERT_TRUE(peripheral_discovery.handlePacket(fixture.second.bus, packet, 10U));
  TEST_ASSERT_EQUAL_UINT(0, peripheral_discovery.size());
  TEST_ASSERT_NULL(peripheral_discovery.find(1));
  TEST_ASSERT_NULL(peripheral_discovery.entry(0));

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.first.bus.receive(packet));
  TEST_ASSERT_EQUAL_UINT8(TestUanBusT::NoSequence, packet.sequence);
  TEST_ASSERT_TRUE(controller_discovery.handlePacket(fixture.first.bus, packet, 20U, false));
  TEST_ASSERT_EQUAL_UINT(1, controller_discovery.size());
  TEST_ASSERT_NOT_NULL(controller_discovery.find(2));
}

void test_peripheral_discovery_can_ignore_requests_without_state(void) {
  TwoNodeFixture fixture;
  TestDiscoveryDirectory controller_discovery;
  TestPeripheralDiscovery peripheral_discovery;
  TestUanBusT::PacketView packet;
  uint8_t payload[TestUanBusT::MaxPayloadSize] = {};

  TEST_ASSERT_TRUE(controller_discovery.sendEnumerationRequest(fixture.first.bus));

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(TestDiscoveryDirectory::PayloadSize, fixture.second.bus.receive(packet));
  TEST_ASSERT_TRUE(peripheral_discovery.handlePacket(fixture.second.bus, packet, 10U, false));
  TEST_ASSERT_EQUAL_UINT(0, peripheral_discovery.size());

  packet.payload = payload;
  packet.length = sizeof(payload);
  TEST_ASSERT_EQUAL_UINT(0, fixture.first.bus.receive(packet));
}

}  // namespace

void run_uanbus_discovery_tests() {
  RUN_TEST(test_send_announcement_uses_discovery_payload);
  RUN_TEST(test_enumeration_request_triggers_response_and_tracks_devices);
  RUN_TEST(test_prune_expired_removes_stale_devices);
  RUN_TEST(test_peripheral_discovery_auto_responds_without_tracking_devices);
  RUN_TEST(test_peripheral_discovery_can_ignore_requests_without_state);
}