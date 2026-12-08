/* * keyvi - A key value store.
 *
 * Copyright 2026 Hendrik Muhs<hendrik.muhs@gmail.com>
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * hash_test.cpp
 */

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/util/hash.h"

namespace keyvi {
namespace util {

BOOST_AUTO_TEST_SUITE(HashTests)

BOOST_AUTO_TEST_CASE(multiply_fold) {
  BOOST_CHECK_EQUAL(MultiplyFold(0, 0x1234567890abcdefULL), 0ULL);
  BOOST_CHECK_EQUAL(MultiplyFold(1, 1), 1ULL);
  // product 2^64: low half 0, high half 1
  BOOST_CHECK_EQUAL(MultiplyFold(0x8000000000000000ULL, 2), 1ULL);
  // product 2^128 - 2^65 + 1: low half 1, high half 2^64 - 2
  BOOST_CHECK_EQUAL(MultiplyFold(0xffffffffffffffffULL, 0xffffffffffffffffULL), 0xffffffffffffffffULL);
  // product 0x121fa00ad77d7423_a1b8a0e3079719a7
  BOOST_CHECK_EQUAL(MultiplyFold(0x123456789abcdef1ULL, 0xfedcba9876543217ULL),
                    0x121fa00ad77d7423ULL ^ 0xa1b8a0e3079719a7ULL);
}

BOOST_AUTO_TEST_CASE(hash_bytes_deterministic) {
  const std::string value = "the quick brown fox jumps over the lazy dog";
  // the same content in a different buffer
  const std::string other_buffer(value.begin(), value.end());
  BOOST_CHECK_EQUAL(HashBytes(value.data(), value.size()), HashBytes(other_buffer.data(), other_buffer.size()));
}

BOOST_AUTO_TEST_CASE(hash_bytes_all_lengths) {
  // every length takes a different path for the tail, all prefixes of a buffer must hash differently
  const std::string value(100, 'a');
  std::set<uint64_t> hashes;

  for (size_t length = 0; length <= value.size(); ++length) {
    // copy into an exactly sized buffer, so that reads beyond the buffer get detected by sanitizers
    const std::vector<char> buffer(value.begin(), value.begin() + static_cast<std::ptrdiff_t>(length));
    hashes.insert(HashBytes(buffer.data(), buffer.size()));
  }

  BOOST_CHECK_EQUAL(hashes.size(), value.size() + 1);
}

BOOST_AUTO_TEST_CASE(hash_bytes_every_byte_matters) {
  for (size_t length = 1; length <= 70; ++length) {
    std::string value;
    for (size_t i = 0; i < length; ++i) {
      value.push_back(static_cast<char>('a' + (i % 26)));
    }
    const uint64_t hash = HashBytes(value.data(), value.size());

    for (size_t i = 0; i < length; ++i) {
      std::string changed = value;
      changed[i] = static_cast<char>(0xff);
      BOOST_CHECK_MESSAGE(HashBytes(changed.data(), changed.size()) != hash, "length " << length << " position " << i);
    }
  }
}

BOOST_AUTO_TEST_CASE(hash_bytes_short_values) {
  // short values, e.g. decimal numbers, must not cluster
  std::set<uint64_t> hashes;
  std::set<uint32_t> hashes_32;
  for (int i = 0; i < 100000; ++i) {
    const std::string value = std::to_string(i);
    const uint64_t hash = HashBytes(value.data(), value.size());
    hashes.insert(hash);
    hashes_32.insert(static_cast<uint32_t>(hash));
  }

  BOOST_CHECK_EQUAL(hashes.size(), 100000);
  // a random 32-bit hash has ~1 collision for 100000 values
  BOOST_CHECK_GT(hashes_32.size(), 99990);
}

BOOST_AUTO_TEST_CASE(hash_bytes_zero_operand) {
  // a block that zeroes an operand of the multiplication must not erase the previous blocks
  std::string first(48, 'a');
  const uint64_t secret = hash_constants::kSecret1;
  std::memcpy(&first[16], &secret, sizeof(secret));
  std::string second = first;
  second[0] = 'b';

  BOOST_CHECK(HashBytes(first.data(), first.size()) != HashBytes(second.data(), second.size()));
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace util */
} /* namespace keyvi */
