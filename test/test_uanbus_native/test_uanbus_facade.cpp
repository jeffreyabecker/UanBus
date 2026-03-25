#include <unity.h>

#include "uanbus_test_support.h"

namespace {

struct CallbackCapture {
  bool called;
  size_t call_count;
  uint16_t control;
  uint8_t source;
  uint8_t destination;
  size_t length;
  uint8_t payload[TestUanBusT::MaxPayloadSize];
};

using TestFilterTable = uan::UanBusCallbackFilterTableT<TestUanBusCallbackFacade::Frame, 2>;

struct FilterCapture {
  uint8_t expected_source;
  uint8_t expected_destination;
  CallbackCapture capture;
};

bool matchSource(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  const FilterCapture* capture = static_cast<const FilterCapture*>(context);
  return frame.source == capture->expected_source;
}

bool matchDestination(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  const FilterCapture* capture = static_cast<const FilterCapture*>(context);
  return frame.destination == capture->expected_destination;
}

bool matchControl(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  const FilterCapture* capture = static_cast<const FilterCapture*>(context);
  return frame.control == capture->capture.control;
}

void captureFrame(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  CallbackCapture* capture = static_cast<CallbackCapture*>(context);
  capture->called = true;
  ++capture->call_count;
  capture->control = frame.control;
  capture->source = frame.source;
  capture->destination = frame.destination;
  capture->length = frame.length;
  if (frame.length != 0) {
    memcpy(capture->payload, frame.payload, frame.length);
  }
}

void captureFilteredFrame(void* context, const TestUanBusCallbackFacade::Frame& frame) {
  FilterCapture* filter_capture = static_cast<FilterCapture*>(context);
  CallbackCapture* capture = &filter_capture->capture;
  capture->called = true;
  ++capture->call_count;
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

void test_filter_table_dispatches_matching_callback(void) {
  TestFilterTable table;
  FilterCapture filter_capture = {};
  TestUanBusCallbackFacade::Frame frame = {};

  filter_capture.expected_source = 7;
  frame.source = filter_capture.expected_source;
  frame.destination = 2;

  TEST_ASSERT_TRUE(table.set(matchSource, captureFilteredFrame, &filter_capture));
  TEST_ASSERT_EQUAL_UINT(1, table.size());
  TEST_ASSERT_TRUE(table.dispatch(frame));
  TEST_ASSERT_TRUE(filter_capture.capture.called);
  TEST_ASSERT_EQUAL_UINT(1, filter_capture.capture.call_count);
  TEST_ASSERT_EQUAL_UINT8(filter_capture.expected_source, filter_capture.capture.source);
}

void test_filter_table_replaces_callback_for_existing_filter(void) {
  TestFilterTable table;
  FilterCapture first_capture = {};
  FilterCapture second_capture = {};
  TestUanBusCallbackFacade::Frame frame = {};

  first_capture.expected_source = 2;
  second_capture.expected_source = 3;
  frame.source = second_capture.expected_source;
  frame.destination = 2;

  TEST_ASSERT_TRUE(table.set(matchSource, captureFilteredFrame, &first_capture));
  TEST_ASSERT_TRUE(table.set(matchSource, captureFilteredFrame, &second_capture));
  TEST_ASSERT_EQUAL_UINT(1, table.size());
  TEST_ASSERT_TRUE(table.dispatch(frame));
  TEST_ASSERT_FALSE(first_capture.capture.called);
  TEST_ASSERT_TRUE(second_capture.capture.called);
  TEST_ASSERT_EQUAL_UINT(1, second_capture.capture.call_count);
}

void test_filter_table_remove_and_capacity_limits(void) {
  TestFilterTable table;
  FilterCapture first_capture = {};
  FilterCapture second_capture = {};
  FilterCapture third_capture = {};
  TestUanBusCallbackFacade::Frame frame = {};

  first_capture.expected_source = 9;
  second_capture.expected_destination = 2;
  third_capture.expected_source = 9;
  third_capture.capture.control = TestUanBusT::DefaultControl;
  frame.source = first_capture.expected_source;
  frame.destination = second_capture.expected_destination;
  frame.control = TestUanBusT::DefaultControl;

  TEST_ASSERT_TRUE(table.set(matchSource, captureFilteredFrame, &first_capture));
  TEST_ASSERT_TRUE(table.set(matchDestination, captureFilteredFrame, &second_capture));
  TEST_ASSERT_FALSE(table.set(matchControl, captureFilteredFrame, &third_capture));
  TEST_ASSERT_EQUAL_UINT(2, table.size());

  TEST_ASSERT_TRUE(table.remove(matchSource));
  TEST_ASSERT_EQUAL_UINT(1, table.size());
  TEST_ASSERT_TRUE(table.dispatch(frame));
  TEST_ASSERT_FALSE(first_capture.capture.called);
  TEST_ASSERT_TRUE(second_capture.capture.called);

  TEST_ASSERT_TRUE(table.set(matchSource, captureFilteredFrame, &third_capture));
  TEST_ASSERT_EQUAL_UINT(2, table.size());
  TEST_ASSERT_TRUE(table.dispatch(frame));
  TEST_ASSERT_EQUAL_UINT(2, second_capture.capture.call_count);
  TEST_ASSERT_TRUE(third_capture.capture.called);
}

}  // namespace

void run_uanbus_facade_tests() {
  RUN_TEST(test_poll_dispatches_registered_receive_callback);
  RUN_TEST(test_on_receive_registers_receive_callback);
  RUN_TEST(test_clearing_receive_callback_leaves_frame_available);
  RUN_TEST(test_filter_table_dispatches_matching_callback);
  RUN_TEST(test_filter_table_replaces_callback_for_existing_filter);
  RUN_TEST(test_filter_table_remove_and_capacity_limits);
}