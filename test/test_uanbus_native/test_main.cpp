#include <unity.h>

#include "uanbus_test_support.h"

void setUp(void) {}

void tearDown(void) {}

int main(int, char**) {
  UNITY_BEGIN();
  run_uanbus_transport_tests();
  run_uanbus_corruption_tests();
  run_uanbus_addressing_tests();
  run_uanbus_receive_tests();
  run_uanbus_channel_tests();
  run_uanbus_format_tests();
  run_uanbus_discovery_tests();
  run_uanbus_ring_buffer_tests();
  return UNITY_END();
}