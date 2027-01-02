/* Tests for the TLS session cache kept across deep sleep.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#include <cstring>
#include <unity.h>

#include "tls_session_cache.h"
#include "../test_harness.h"

namespace tls_session_cache_tests {

void setUp(void) { tlsSessionCacheClear(); }
void tearDown(void) { tlsSessionCacheClear(); }

// A recognizable session blob of `length` bytes.
static void fillBlob(uint8_t *blob, size_t length, uint8_t seed) {
  for (size_t i = 0; i < length; ++i) {
    blob[i] = static_cast<uint8_t>(seed + i);
  }
}

static void test_key_separates_host_port_and_verification(void) {
  const uint32_t key = tlsSessionCacheKey("api.example.org", 443, true);
  TEST_ASSERT_NOT_EQUAL(0, key);
  TEST_ASSERT_EQUAL_UINT32(key, tlsSessionCacheKey("api.example.org", 443, true));
  TEST_ASSERT_NOT_EQUAL(key, tlsSessionCacheKey("api.example.com", 443, true));
  TEST_ASSERT_NOT_EQUAL(key, tlsSessionCacheKey("api.example.org", 8443, true));
  // A session negotiated without verification must not serve a verified connection.
  TEST_ASSERT_NOT_EQUAL(key, tlsSessionCacheKey("api.example.org", 443, false));
}

static void test_store_then_load_returns_the_session(void) {
  const uint32_t key = tlsSessionCacheKey("a.example.org", 443, true);
  uint8_t stored[200];
  fillBlob(stored, sizeof(stored), 7);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, stored, sizeof(stored)));

  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES] = {};
  TEST_ASSERT_EQUAL_UINT32(sizeof(stored), tlsSessionCacheLoad(key, loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(stored, loaded, sizeof(stored));
}

static void test_load_of_unknown_key_is_empty(void) {
  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  TEST_ASSERT_EQUAL_UINT32(
      0, tlsSessionCacheLoad(tlsSessionCacheKey("none.example.org", 443, true), loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(0, loaded, sizeof(loaded)));
}

static void test_load_into_a_short_buffer_is_refused(void) {
  const uint32_t key = tlsSessionCacheKey("a.example.org", 443, true);
  uint8_t stored[200];
  fillBlob(stored, sizeof(stored), 1);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, stored, sizeof(stored)));

  uint8_t small[100];
  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(key, small, sizeof(small)));
  // The session is still there for a buffer that fits it.
  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  TEST_ASSERT_EQUAL_UINT32(sizeof(stored), tlsSessionCacheLoad(key, loaded, sizeof(loaded)));
}

static void test_store_replaces_the_previous_session_of_a_key(void) {
  const uint32_t key = tlsSessionCacheKey("a.example.org", 443, true);
  uint8_t first[120];
  uint8_t second[300];
  fillBlob(first, sizeof(first), 10);
  fillBlob(second, sizeof(second), 90);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, first, sizeof(first)));
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, second, sizeof(second)));

  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  TEST_ASSERT_EQUAL_UINT32(sizeof(second), tlsSessionCacheLoad(key, loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(second, loaded, sizeof(second));
}

static void test_largest_session_fits_and_a_larger_one_is_rejected(void) {
  const uint32_t key = tlsSessionCacheKey("a.example.org", 443, true);
  static uint8_t blob[TLS_SESSION_CACHE_MAX_BYTES + 1];
  fillBlob(blob, sizeof(blob), 3);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, blob, TLS_SESSION_CACHE_MAX_BYTES));

  // Too large: refused, and the session it would have replaced is dropped too
  // (the server has just issued a session that cannot be kept).
  TEST_ASSERT_FALSE(tlsSessionCacheStore(key, blob, TLS_SESSION_CACHE_MAX_BYTES + 1));
  static uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(key, loaded, sizeof(loaded)));

  TEST_ASSERT_FALSE(tlsSessionCacheStore(key, blob, 0));
  TEST_ASSERT_FALSE(tlsSessionCacheStore(0, blob, 16));
}

static void test_forget_drops_only_that_key(void) {
  const uint32_t keyA = tlsSessionCacheKey("a.example.org", 443, true);
  const uint32_t keyB = tlsSessionCacheKey("b.example.org", 443, true);
  uint8_t blob[64];
  fillBlob(blob, sizeof(blob), 5);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(keyA, blob, sizeof(blob)));
  TEST_ASSERT_TRUE(tlsSessionCacheStore(keyB, blob, sizeof(blob)));

  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  uint32_t generation = 0;
  TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(keyA, loaded, sizeof(loaded), &generation));
  TEST_ASSERT_NOT_EQUAL(0, generation);
  tlsSessionCacheForget(keyA, generation);

  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(keyA, loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(keyB, loaded, sizeof(loaded)));
}

// Two connections to one server at a time: the first loads a session, the
// second stores `storedSince` under the same key, then the first fails and
// forgets what it loaded. Returns the length the cache holds afterwards.
static size_t lengthLeftAfterLateForget(const uint8_t *storedSince, size_t storedSinceLength) {
  const uint32_t key = tlsSessionCacheKey("api.example.org", 443, true);
  uint8_t first[64];
  fillBlob(first, sizeof(first), 1);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, first, sizeof(first)));
  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  uint32_t generation = 0;
  TEST_ASSERT_EQUAL_UINT32(sizeof(first), tlsSessionCacheLoad(key, loaded, sizeof(loaded), &generation));

  if (storedSince != nullptr) {
    TEST_ASSERT_TRUE(tlsSessionCacheStore(key, storedSince, storedSinceLength));
  }
  tlsSessionCacheForget(key, generation);
  return tlsSessionCacheLoad(key, loaded, sizeof(loaded));
}

static void test_forget_spares_a_session_stored_since_the_load(void) {
  TEST_ASSERT_EQUAL_UINT32(0, lengthLeftAfterLateForget(nullptr, 0));  // nothing stored since: dropped

  uint8_t newer[80];
  fillBlob(newer, sizeof(newer), 9);
  TEST_ASSERT_EQUAL_UINT32(sizeof(newer), lengthLeftAfterLateForget(newer, sizeof(newer)));

  // The same session stored again: another connection has just used it.
  uint8_t same[64];
  fillBlob(same, sizeof(same), 1);
  TEST_ASSERT_EQUAL_UINT32(sizeof(same), lengthLeftAfterLateForget(same, sizeof(same)));
}

static void test_forget_needs_the_generation_of_a_load(void) {
  const uint32_t key = tlsSessionCacheKey("api.example.org", 443, true);
  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  uint32_t generation = 7;
  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(key, loaded, sizeof(loaded), &generation));
  TEST_ASSERT_EQUAL_UINT32(0, generation);  // nothing loaded, nothing to forget

  uint8_t blob[64];
  fillBlob(blob, sizeof(blob), 3);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(key, blob, sizeof(blob)));
  tlsSessionCacheForget(key, generation);  // a connection that found the cache empty
  TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(key, loaded, sizeof(loaded)));
}

static void test_full_cache_replaces_the_session_stored_longest_ago(void) {
  uint32_t keys[TLS_SESSION_CACHE_SLOTS + 1];
  uint8_t blob[48];
  char host[32];
  for (size_t i = 0; i < TLS_SESSION_CACHE_SLOTS + 1; ++i) {
    snprintf(host, sizeof(host), "host%u.example.org", static_cast<unsigned>(i));
    keys[i] = tlsSessionCacheKey(host, 443, true);
  }
  for (size_t i = 0; i < TLS_SESSION_CACHE_SLOTS; ++i) {
    fillBlob(blob, sizeof(blob), static_cast<uint8_t>(i));
    TEST_ASSERT_TRUE(tlsSessionCacheStore(keys[i], blob, sizeof(blob)));
  }
  // Storing the first host's unchanged session again marks it as in use, so
  // the second host is now the one stored longest ago.
  fillBlob(blob, sizeof(blob), 0);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(keys[0], blob, sizeof(blob)));

  fillBlob(blob, sizeof(blob), 200);
  TEST_ASSERT_TRUE(tlsSessionCacheStore(keys[TLS_SESSION_CACHE_SLOTS], blob, sizeof(blob)));

  uint8_t loaded[TLS_SESSION_CACHE_MAX_BYTES];
  TEST_ASSERT_EQUAL_UINT32(0, tlsSessionCacheLoad(keys[1], loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(keys[0], loaded, sizeof(loaded)));
  TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(keys[TLS_SESSION_CACHE_SLOTS], loaded, sizeof(loaded)));
  for (size_t i = 2; i < TLS_SESSION_CACHE_SLOTS; ++i) {
    TEST_ASSERT_EQUAL_UINT32(sizeof(blob), tlsSessionCacheLoad(keys[i], loaded, sizeof(loaded)));
  }
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(tls_session_cache_tests::test_key_separates_host_port_and_verification);
  RUN_TEST(tls_session_cache_tests::test_store_then_load_returns_the_session);
  RUN_TEST(tls_session_cache_tests::test_load_of_unknown_key_is_empty);
  RUN_TEST(tls_session_cache_tests::test_load_into_a_short_buffer_is_refused);
  RUN_TEST(tls_session_cache_tests::test_store_replaces_the_previous_session_of_a_key);
  RUN_TEST(tls_session_cache_tests::test_largest_session_fits_and_a_larger_one_is_rejected);
  RUN_TEST(tls_session_cache_tests::test_forget_drops_only_that_key);
  RUN_TEST(tls_session_cache_tests::test_forget_spares_a_session_stored_since_the_load);
  RUN_TEST(tls_session_cache_tests::test_forget_needs_the_generation_of_a_load);
  RUN_TEST(tls_session_cache_tests::test_full_cache_replaces_the_session_stored_longest_ago);
}

}  // namespace tls_session_cache_tests
