// Host tests: RingLog, the 8 KB console ring the web page reads (registered from test_main.cpp).
#include <string.h>
#include <unity.h>

#include "model/ring_log.h"

static void test_ring_write_then_read_all() {
  RingLog r(16);
  r.write("hello", 5);
  char out[32] = {};
  uint64_t next = 99;
  bool gap = true;
  const size_t n = r.read(0, out, sizeof out, &next, &gap);
  TEST_ASSERT_EQUAL_UINT(5, n);
  TEST_ASSERT_EQUAL_MEMORY("hello", out, 5);
  TEST_ASSERT_EQUAL_UINT64(5, next);
  TEST_ASSERT_FALSE(gap);
}

static void test_ring_read_from_head_is_empty() {
  RingLog r(16);
  r.write("hello", 5);
  char out[32];
  uint64_t next = 0;
  bool gap = true;
  TEST_ASSERT_EQUAL_UINT(0, r.read(5, out, sizeof out, &next, &gap));
  TEST_ASSERT_EQUAL_UINT64(5, next);
  TEST_ASSERT_FALSE(gap);
}

static void test_ring_wraparound_keeps_newest() {
  RingLog r(8);
  r.write("abcdefghij", 10);
  char out[32] = {};
  uint64_t next = 0;
  bool gap = false;
  const size_t n = r.read(0, out, sizeof out, &next, &gap);
  TEST_ASSERT_EQUAL_UINT(8, n);
  TEST_ASSERT_EQUAL_MEMORY("cdefghij", out, 8);
  TEST_ASSERT_TRUE(gap);
  TEST_ASSERT_EQUAL_UINT64(10, next);
  TEST_ASSERT_EQUAL_UINT64(10, r.head());
}

static void test_ring_partial_max() {
  RingLog r(16);
  r.write("abcdef", 6);
  char out[32] = {};
  uint64_t next = 0;
  bool gap = true;
  TEST_ASSERT_EQUAL_UINT(4, r.read(0, out, 4, &next, &gap));
  TEST_ASSERT_EQUAL_MEMORY("abcd", out, 4);
  TEST_ASSERT_EQUAL_UINT64(4, next);
  TEST_ASSERT_FALSE(gap);
  TEST_ASSERT_EQUAL_UINT(2, r.read(next, out, sizeof out, &next, &gap));
  TEST_ASSERT_EQUAL_MEMORY("ef", out, 2);
  TEST_ASSERT_EQUAL_UINT64(6, next);
}

static void test_ring_since_in_future_clamps() {
  RingLog r(16);
  r.write("hello", 5);
  char out[32];
  uint64_t next = 0;
  bool gap = true;
  TEST_ASSERT_EQUAL_UINT(0, r.read(99, out, sizeof out, &next, &gap));
  TEST_ASSERT_EQUAL_UINT64(5, next);
  TEST_ASSERT_FALSE(gap);
}

// Writes that straddle the end of the buffer, and a single write bigger than the ring.
static void test_ring_wrapped_writes_read_in_order() {
  RingLog r(8);
  r.write("abcde", 5);
  r.write("fghij", 5);   // wraps
  r.write("klmnopqrstuv", 12);   // bigger than the ring: only the newest 8 kept
  char out[32] = {};
  uint64_t next = 0;
  bool gap = false;
  TEST_ASSERT_EQUAL_UINT(8, r.read(10, out, sizeof out, &next, &gap));
  TEST_ASSERT_EQUAL_MEMORY("opqrstuv", out, 8);
  TEST_ASSERT_TRUE(gap);
  TEST_ASSERT_EQUAL_UINT64(22, next);
  TEST_ASSERT_EQUAL_UINT(3, r.read(19, out, sizeof out, &next, &gap));
  TEST_ASSERT_EQUAL_MEMORY("tuv", out, 3);
  TEST_ASSERT_FALSE(gap);
}

void runRingLogTests() {
  RUN_TEST(test_ring_write_then_read_all);
  RUN_TEST(test_ring_read_from_head_is_empty);
  RUN_TEST(test_ring_wraparound_keeps_newest);
  RUN_TEST(test_ring_partial_max);
  RUN_TEST(test_ring_since_in_future_clamps);
  RUN_TEST(test_ring_wrapped_writes_read_in_order);
}
