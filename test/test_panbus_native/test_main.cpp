#include <unity.h>

#include "panbus_test_support.h"

void setUp(void) {}

void tearDown(void) {}

int main(int, char**) {
  UNITY_BEGIN();
  run_panbus_transport_tests();
  return UNITY_END();
}