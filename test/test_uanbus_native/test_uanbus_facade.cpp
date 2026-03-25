#include <unity.h>

#include "uanbus_test_support.h"

namespace {

struct CallbackCapture {
  bool called;
  uint16_t control;
  uint8_t source;
  uint8_t destination;
  size_t length;
  uint8_t payload[TestUanBusT::MaxPayloadSize];
};

void captureFrame(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  CallbackCapture* capture = static_cast<CallbackCapture*>(context);
  capture->called = true;
  capture->control = frame.control;
  capture->source = frame.source;
  capture->destination = frame.destination;
  capture->length = frame.length;
  if (frame.length != 0) {
    memcpy(capture->payload, frame.payload, frame.length);
  }
}

void test_poll_dispatches_registered_receive_callback(void) {
  TwoNodeFixture fixture;
  TestUanBusCallbackFacade facade(2, fixture.second.serial, TestGpio(8));
  CallbackCapture capture = {};
  static const uint8_t payload[] = {'c', 'b', 'k'};

  facade.onReceive(captureFrame, &capture);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  facade.poll();

  TEST_ASSERT_TRUE(capture.called);
  TEST_ASSERT_EQUAL_HEX16(TestUanBusT::DefaultControl, capture.control);
  TEST_ASSERT_EQUAL_UINT8(1, capture.source);
  TEST_ASSERT_EQUAL_UINT8(2, capture.destination);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), capture.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, capture.payload, sizeof(payload));
  TEST_ASSERT_EQUAL_INT(0, facade.available());
}

void test_on_receive_registers_receive_callback(void) {
  TwoNodeFixture fixture;
  TestUanBusCallbackFacade facade(2, fixture.second.serial, TestGpio(8));
  CallbackCapture capture = {};
  static const uint8_t payload[] = {'a', 'l', 'i', 'a', 's'};

  facade.onReceive(captureFrame, &capture);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  facade.poll();

  TEST_ASSERT_TRUE(capture.called);
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), capture.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, capture.payload, sizeof(payload));
}

void test_clearing_receive_callback_leaves_frame_available(void) {
  TwoNodeFixture fixture;
  TestUanBusCallbackFacade facade(2, fixture.second.serial, TestGpio(8));
  CallbackCapture capture = {};
  TestUanBusCallbackFacade::Frame frame = {};
  static const uint8_t payload[] = {'k', 'e', 'e', 'p'};

  facade.onReceive(captureFrame, &capture);
  facade.onReceive(NULL, NULL);

  TEST_ASSERT_TRUE(fixture.first.bus.send(2, payload, sizeof(payload)));
  facade.poll();

  TEST_ASSERT_FALSE(capture.called);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(payload)), facade.available());
  TEST_ASSERT_TRUE(facade.receive(frame));
  TEST_ASSERT_EQUAL_UINT(sizeof(payload), frame.length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, frame.payload, sizeof(payload));
}

}  // namespace

void run_uanbus_facade_tests() {
  RUN_TEST(test_poll_dispatches_registered_receive_callback);
  RUN_TEST(test_on_receive_registers_receive_callback);
  RUN_TEST(test_clearing_receive_callback_leaves_frame_available);
}