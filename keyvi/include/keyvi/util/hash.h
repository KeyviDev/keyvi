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
 * hash.h
 *
 * Fast hashing primitives for the in-memory minimization hash tables used during compilation.
 */

#ifndef KEYVI_UTIL_HASH_H_
#define KEYVI_UTIL_HASH_H_

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "keyvi/dictionary/fsa/internal/intrinsics.h"

namespace keyvi::util {

namespace hash_constants {
// 64-bit odd constants with a balanced number of set bits (taken from wyhash)
constexpr uint64_t kSecret0 = 0xa0761d6478bd642fULL;
constexpr uint64_t kSecret1 = 0xe7037ed1a0b428dbULL;
constexpr uint64_t kSecret2 = 0x8ebc6af09c88c6e3ULL;
constexpr uint64_t kGoldenRatio = 0x9E3779B97F4A7C15ULL;
}  // namespace hash_constants

/**
 * Multiply 2 64-bit values to a 128-bit product and fold it by xor-ing the high and the low half.
 */
inline uint64_t MultiplyFold(uint64_t lhs, uint64_t rhs) {
  uint64_t high = 0;
  const uint64_t low = dictionary::fsa::internal::Multiply64To128(lhs, rhs, &high);
  return low ^ high;
}

namespace hash_internal {
inline uint64_t Read64(const char* ptr) {
  uint64_t value = 0;
  std::memcpy(&value, ptr, sizeof(value));
  return value;
}

/** Reads 4 bytes, zero-extended to 64 bits. */
inline uint64_t Read32(const char* ptr) {
  uint32_t value = 0;
  std::memcpy(&value, ptr, sizeof(value));
  return value;
}
}  // namespace hash_internal

/**
 * Hash a byte buffer, consumes 16 bytes per multiplication (wyhash style).
 *
 * The result depends on the byte order of the platform, which is fine for in-memory use.
 *
 * @param data the buffer
 * @param size the size of the buffer
 * @return a 64-bit hash
 */
// reading a byte buffer at computed positions requires pointer arithmetic
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
inline uint64_t HashBytes(const char* data, size_t size) {
  using hash_constants::kSecret0;
  using hash_constants::kSecret1;
  using hash_internal::Read32;
  using hash_internal::Read64;

  uint64_t hash = kSecret0 ^ size;
  uint64_t first = 0;
  uint64_t second = 0;

  if (size <= 16) {
    // overlapping reads cover the buffer without reading beyond it
    if (size >= 8) {
      first = Read64(data);
      second = Read64(data + size - 8);
    } else if (size >= 4) {
      first = Read32(data);
      second = Read32(data + size - 4);
    } else if (size > 0) {
      first = static_cast<uint64_t>(static_cast<uint8_t>(data[0])) << 16U |
              static_cast<uint64_t>(static_cast<uint8_t>(data[size >> 1U])) << 8U |
              static_cast<uint64_t>(static_cast<uint8_t>(data[size - 1]));
    }
  } else {
    size_t remaining = size;
    while (remaining > 16) {
      // xor the previous state back in, a zero operand would otherwise erase it
      hash ^= MultiplyFold(Read64(data) ^ kSecret1, Read64(data + 8) ^ hash);
      data += 16;
      remaining -= 16;
    }
    // the last 16 bytes, overlapping with the previous block if the size is not a multiple of 16
    first = Read64(data + remaining - 16);
    second = Read64(data + remaining - 8);
  }

  return MultiplyFold(kSecret1 ^ size, hash ^ MultiplyFold(first ^ kSecret1, second ^ hash));
}
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

/**
 * Incremental hash over a sequence of 64-bit pairs, e.g. the transitions of a state.
 *
 * Usage: hash = HashSeed(...); hash = HashCombine(hash, a, b) for each pair; HashFinalize(hash).
 */
inline uint64_t HashSeed(uint64_t seed) {
  return hash_constants::kGoldenRatio ^ seed;
}

inline uint64_t HashCombine(uint64_t hash, uint64_t first, uint64_t second) {
  // xor the previous state back in, a zero operand would otherwise erase it
  return hash ^ MultiplyFold(hash ^ first ^ hash_constants::kSecret0, second ^ hash_constants::kSecret1);
}

inline uint64_t HashFinalize(uint64_t hash) {
  return MultiplyFold(hash, hash_constants::kSecret2);
}

}  // namespace keyvi::util

#endif  // KEYVI_UTIL_HASH_H_
