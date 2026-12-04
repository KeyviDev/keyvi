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
 * outgoing_transitions.h
 *
 * Find the outgoing transitions of a state in the sparse array, using SIMD where available.
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_OUTGOING_TRANSITIONS_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_OUTGOING_TRANSITIONS_H_

#include <cstdint>
#include <cstring>

#include "keyvi/dictionary/fsa/internal/intrinsics.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

/**
 * Lookup table to find outgoing transitions quickly (in parallel): a transition for symbol c exists if the label at
 * state + c equals c, so comparing the labels of a state with this table finds all outgoing transitions at once.
 *
 * Aligned for 64 byte SIMD loads.
 */
alignas(64) inline constexpr unsigned char OUTGOING_TRANSITIONS_MASK[256] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12,
    0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
    0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38,
    0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b,
    0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e,
    0x5f, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71,
    0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84,
    0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
    0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa,
    0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd,
    0xbe, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0,
    0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3,
    0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
    0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};

/*
 * All implementations below fill bitmap with the outgoing transitions of a state: bit c (bit c % 64 of word c / 64)
 * is set if labels[c] == c. labels must point to at least 256 readable bytes.
 */

/**
 * Portable implementation, used if no SIMD implementation is available.
 */
inline void OutgoingTransitionsBitmapScalar(const unsigned char* labels, uint64_t bitmap[4]) {
  for (int word = 0; word < 4; ++word) {
    uint64_t bits = 0;
    // check 8 bytes at a time, memcpy avoids unaligned access and strict aliasing violations,
    // compilers turn it into a plain load
    for (int part = 0; part < 8; ++part) {
      const int offset = 64 * word + 8 * part;
      uint64_t labels_as_ll;
      uint64_t mask_as_ll;
      std::memcpy(&labels_as_ll, labels + offset, sizeof(uint64_t));
      std::memcpy(&mask_as_ll, OUTGOING_TRANSITIONS_MASK + offset, sizeof(uint64_t));
      const uint64_t xor_labels_with_mask = labels_as_ll ^ mask_as_ll;

      // find the zero bytes of all 8 bytes at once: adding 0x7f to the lower 7 bits of a byte sets its high bit if
      // any of them is set (without carrying into the next byte), or-ing in the byte itself covers the high bit
      const uint64_t low_bits = 0x7f7f7f7f7f7f7f7fULL;
      const uint64_t non_zero_bytes = ((xor_labels_with_mask & low_bits) + low_bits) | xor_labels_with_mask;
      const uint64_t zero_bytes = ~non_zero_bytes & ~low_bits;

      // move the high bit of byte i to bit i (byte i is the label of offset + i, little endian): the multiplication
      // shifts it to bit 56 + i without overlapping partial products
      bits |= (((zero_bytes >> 7) * 0x0102040810204080ULL) >> 56) << (8 * part);
    }
    bitmap[word] = bits;
  }
}

#if defined(KEYVI_X86_64_SIMD)
inline void OutgoingTransitionsBitmapSse2(const unsigned char* labels, uint64_t bitmap[4]) {
  // compare 16 labels at a time, movemask turns the byte-wise result into a bit mask
  for (int word = 0; word < 4; ++word) {
    uint64_t bits = 0;
    for (int part = 0; part < 4; ++part) {
      const int offset = 64 * word + 16 * part;
      const __m128i labels_m128 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(labels + offset));
      const __m128i mask_m128 = _mm_load_si128(reinterpret_cast<const __m128i*>(OUTGOING_TRANSITIONS_MASK + offset));
      bits |= static_cast<uint64_t>(static_cast<uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(labels_m128, mask_m128))))
              << (16 * part);
    }
    bitmap[word] = bits;
  }
}

KEYVI_TARGET_AVX2 inline void OutgoingTransitionsBitmapAvx2(const unsigned char* labels, uint64_t bitmap[4]) {
  // compare 32 labels at a time, movemask turns the byte-wise result into a bit mask
  for (int word = 0; word < 4; ++word) {
    const unsigned char* labels_word = labels + 64 * word;
    const unsigned char* mask_word = OUTGOING_TRANSITIONS_MASK + 64 * word;
    const __m256i low = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(labels_word)),
                                          _mm256_load_si256(reinterpret_cast<const __m256i*>(mask_word)));
    const __m256i high = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(labels_word + 32)),
                                           _mm256_load_si256(reinterpret_cast<const __m256i*>(mask_word + 32)));
    bitmap[word] = static_cast<uint64_t>(static_cast<uint32_t>(_mm256_movemask_epi8(low))) |
                   (static_cast<uint64_t>(static_cast<uint32_t>(_mm256_movemask_epi8(high))) << 32);
  }
}

KEYVI_TARGET_AVX512BW inline void OutgoingTransitionsBitmapAvx512(const unsigned char* labels, uint64_t bitmap[4]) {
  // compare 64 labels at a time, the comparison returns the bit mask directly
  for (int word = 0; word < 4; ++word) {
    const __m512i labels_m512 = _mm512_loadu_si512(labels + 64 * word);
    const __m512i mask_m512 = _mm512_load_si512(OUTGOING_TRANSITIONS_MASK + 64 * word);
    bitmap[word] = _mm512_cmpeq_epi8_mask(labels_m512, mask_m512);
  }
}
#endif

#if defined(KEYVI_AARCH64_NEON)
/**
 * Turn 4 byte-wise comparison results of 16 bytes each into a 64 bit mask, bit i is set if byte i matched.
 *
 * NEON has no movemask: every byte keeps only its bit within a group of 8 bytes, 3 rounds of pairwise additions
 * then combine 8 bytes into 1.
 */
inline uint64_t NeonMoveMask64(uint8x16_t compare0, uint8x16_t compare1, uint8x16_t compare2, uint8x16_t compare3) {
  static const uint8_t BIT_PER_BYTE[16] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80,
                                           0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80};
  const uint8x16_t bit_per_byte = vld1q_u8(BIT_PER_BYTE);

  uint8x16_t sum0 = vpaddq_u8(vandq_u8(compare0, bit_per_byte), vandq_u8(compare1, bit_per_byte));
  const uint8x16_t sum1 = vpaddq_u8(vandq_u8(compare2, bit_per_byte), vandq_u8(compare3, bit_per_byte));
  sum0 = vpaddq_u8(sum0, sum1);
  sum0 = vpaddq_u8(sum0, sum0);
  return vgetq_lane_u64(vreinterpretq_u64_u8(sum0), 0);
}

inline void OutgoingTransitionsBitmapNeon(const unsigned char* labels, uint64_t bitmap[4]) {
  // compare 16 labels at a time, combine 4 comparisons into a 64 bit word of the bitmap. Not benchmarked on ARM yet.
  for (int word = 0; word < 4; ++word) {
    const unsigned char* labels_word = labels + 64 * word;
    const unsigned char* mask_word = OUTGOING_TRANSITIONS_MASK + 64 * word;
    bitmap[word] = NeonMoveMask64(vceqq_u8(vld1q_u8(labels_word), vld1q_u8(mask_word)),
                                  vceqq_u8(vld1q_u8(labels_word + 16), vld1q_u8(mask_word + 16)),
                                  vceqq_u8(vld1q_u8(labels_word + 32), vld1q_u8(mask_word + 32)),
                                  vceqq_u8(vld1q_u8(labels_word + 48), vld1q_u8(mask_word + 48)));
  }
}
#endif

/**
 * Fill bitmap with the outgoing transitions of a state. On x86-64 the implementation is chosen at runtime based on
 * the CPU, on AArch64 NEON is used.
 *
 * The runtime selection is worth it: in a traversal benchmark AVX2 measured ~5% faster than SSE2 (AMD Zen 4).
 */
inline void OutgoingTransitionsBitmap(const unsigned char* labels, uint64_t bitmap[4]) {
#if defined(KEYVI_X86_64_SIMD)
  switch (GetSimdLevel()) {
    case SimdLevel::AVX512BW:
      OutgoingTransitionsBitmapAvx512(labels, bitmap);
      break;
    case SimdLevel::AVX2:
      OutgoingTransitionsBitmapAvx2(labels, bitmap);
      break;
    default:
      OutgoingTransitionsBitmapSse2(labels, bitmap);
  }
#elif defined(KEYVI_AARCH64_NEON)
  OutgoingTransitionsBitmapNeon(labels, bitmap);
#else
  OutgoingTransitionsBitmapScalar(labels, bitmap);
#endif
}

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_OUTGOING_TRANSITIONS_H_
