#include <unity.h>

#include "panbus_test_support.h"

void setUp(void) {}

void tearDown(void) {}

int main(int, char**) {
  UNITY_BEGIN();
  run_panbus_transport_tests();
  run_panbus_corruption_tests();
  run_panbus_addressing_tests();
  run_panbus_receive_tests();
  run_panbus_channel_tests();
  run_panbus_format_tests();
  run_panbus_discovery_tests();
  run_panbus_ring_buffer_tests();
  return UNITY_END();
}