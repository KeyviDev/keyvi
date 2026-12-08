/* * keyvi - A key value store.
 *
 * Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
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
 * bit_vector.h
 *
 *  Created on: May 2, 2014
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_BIT_VECTOR_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_BIT_VECTOR_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "keyvi/dictionary/fsa/internal/intrinsics.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

/**
 * A bitvector implementation with a fixed length and special methods for finding free slots.
 *
 * @tparam size the size of the BitVector.
 */
template <std::size_t Tsize>
struct BitVector final {
 public:
  template <std::size_t TsizeOther>
  friend struct BitVector;

  BitVector() : bits_() { Clear(); }

  /**
   * Move Assignment operator.
   * @param other BitVector of the same size/type
   * @return a bitvector instance
   */
  BitVector(BitVector&& other) : bits_(std::move(other.bits_)) {}

  BitVector& operator=(const BitVector&& other) {
    bits_ = std::move(other.bits_);
    return *this;
  }

  /**
   * Sets a bit in the bitvector.
   * @param bit the bit to set.
   */
  void Set(const size_t bit) { bits_[bit >> 6U] |= static_cast<uint64_t>(1) << (bit & 63U); }

  /**
   * Sets all bits of the given bitvector
   * @param other a bitvector
   * @param start_bit the start position to set the vector
   */
  template <std::size_t TsizeOther>
  inline void SetVector(const BitVector<TsizeOther>& other, const size_t start_bit) {
    const size_t byte_position = start_bit >> 6U;
    const size_t bit_position = start_bit & 63U;
    const size_t write_length = std::min(bits_.size() - byte_position, other.bits_.size());

    if (bit_position == 0) {
      for (size_t i = 0; i < write_length; ++i) {
        bits_[byte_position + i] |= other.bits_[i];
      }
    } else {
      bits_[byte_position] |= (static_cast<uint64_t>(other.bits_[0]) << bit_position);
      for (size_t i = 1; i < write_length; ++i) {
        bits_[byte_position + i] |= ((other.bits_[i] << bit_position) | (other.bits_[i - 1] >> (64 - bit_position)));
      }
      if (byte_position + write_length < bits_.size()) {
        bits_[byte_position + write_length] |= (other.bits_[write_length - 1] >> (64 - bit_position));
      }
    }
  }

  /**
   * Sets all bits of the given bitvector
   * @param other a bitvector
   * @param start_bit the start position in the given bitvector to use
   */
  template <std::size_t TsizeOther>
  inline void SetVectorAndShiftOther(const BitVector<TsizeOther>& other, const size_t start_bit_other = 0) {
    const size_t byte_position_other = start_bit_other >> 6U;
    const size_t bit_position_other = start_bit_other & 63U;

    const size_t write_length = std::min(bits_.size(), other.bits_.size()) - byte_position_other;

    for (size_t i = 0; i < write_length; ++i) {
      bits_[i] |= other.GetUnderlyingIntegerAtPosition(byte_position_other + i, bit_position_other);
    }
  }

  /**
   * Erase a bit, set it to 0.
   * @param bit the bit to erase.
   */
  void Erase(const size_t bit) { bits_[bit >> 6U] &= static_cast<uint64_t>(~(1ULL << (bit & 63U))); }

  /** Gets the state of the given bit
   *
   * @param bit the bit
   * @return True if set, false otherwise.
   */
  [[nodiscard]] bool Get(const size_t bit) const {
    return (bits_[bit >> 6U] & (static_cast<uint64_t>(1) << (bit & 63U))) != 0;
  }

  /**
   * Get the next non set bit in the bitvector starting from the given position.
   * @param start_bit the bit to start searching from
   * @return the next unset bit.
   */
  [[nodiscard]] size_t GetNextNonSetBit(size_t start_bit) const {
    size_t byte_position = start_bit >> 6U;
    const size_t bit_position = start_bit & 63U;

    uint64_t word = GetUnderlyingIntegerAtPosition(byte_position, bit_position);

    while (word == std::numeric_limits<uint64_t>::max()) {
      ++byte_position;
      start_bit += 64;
      word = GetUnderlyingIntegerAtPosition(byte_position, bit_position);
    }

    // word has at least one unset bit, so ~word is not 0
    return CountTrailingZeros64(~word) + start_bit;
  }

  /**
   * Checks whether this bitvector at the given start position and the given bitvector are disjoint.
   * @param other a bitvector to compare with
   * @param start_bit the start position of this bitvector
   * @return true if the sets are disjoint.
   */
  template <std::size_t TsizeOther>
  inline bool Disjoint(const BitVector<TsizeOther>& other, const size_t start_bit) const {
    size_t byte_position = start_bit >> 6U;
    const size_t length_to_check = std::min(other.bits_.size(), bits_.size() - byte_position);
    const size_t bit_position = start_bit & 63U;

    for (size_t i = 0; i < length_to_check; ++i) {
      const uint64_t other_word = other.bits_[i];
      if (other_word != 0) {
        const uint64_t this_word = GetUnderlyingIntegerAtPosition(byte_position, bit_position);

        if ((this_word & other_word) != 0) {
          // shift until it fits
          return false;
        }
      }

      ++byte_position;
    }

    return true;
  }

  /**
   * Checks whether this bitvector at the given start position and the given bitvector are disjoint and
   * otherwise returns the minimum number of bits the "other" has to be shifted.
   * @param other a bitvector to compare with
   * @param start_bit the start positions
   * @return 0 if the sets are disjoint, otherwise the minimum number of shift operations.
   * @remarks This method is a performance critical.
   */
  template <std::size_t TsizeOther>
  size_t DisjointAndShiftOther(const BitVector<TsizeOther>& other, const size_t start_bit) const {
    size_t byte_position = start_bit >> 6U;
    const size_t length_to_check = std::min(other.bits_.size(), bits_.size() - byte_position);
    const size_t bit_position = start_bit & 63U;

    for (size_t i = 0; i < length_to_check; ++i) {
      const uint64_t other_word = other.bits_[i];
      if (other_word != 0) {
        const uint64_t this_word = GetUnderlyingIntegerAtPosition(byte_position, bit_position);

        const uint64_t intersection = this_word & other_word;
        if (intersection != 0) {
          // shift until it fits
          return GetMinimumNumberOfShifts(this_word, other_word, intersection);
        }
      }

      ++byte_position;
    }

    return 0;
  }

  /**
   * Checks whether this bit vector at the given start position and the given bitvector are disjoint and
   * returns the minimum number of bits to shift until it could fit.
   * @param other the bit vector to compare with
   * @param start_bit the starting position in this bit vector
   * @return 0 if the sets are disjoint, otherwise the minimum number of shift operations.
   * @remark This method is a performance hotspot.
   */
  template <std::size_t TsizeOther>
  size_t DisjointAndShiftThis(const BitVector<TsizeOther>& other, const size_t start_bit) const {
    size_t byte_position = start_bit >> 6U;
    const size_t length_to_check = std::min(other.bits_.size(), bits_.size() - byte_position);
    const size_t bit_position = start_bit & 63U;

    for (size_t i = 0; i < length_to_check; ++i) {
      const uint64_t other_word = other.bits_[i];
      if (other_word != 0) {
        const uint64_t this_word = GetUnderlyingIntegerAtPosition(byte_position, bit_position);

        const uint64_t intersection = this_word & other_word;
        if (intersection != 0) {
          // shift until it fits
          return GetMinimumNumberOfShifts(other_word, this_word, intersection);
        }
      }

      ++byte_position;
    }

    return 0;
  }

  /***
   * Clear the bit vector (reset all to 0)
   */
  void Clear() { bits_.fill(0); }

  /***
   * Get the size of the bit vector
   */
  size_t Size() const { return size_; }

#ifndef BITVECTOR_UNIT_TEST

 private:
#endif
  /// internal data
  std::array<uint64_t, (Tsize >> 6U) + 1> bits_;
  const size_t size_ = Tsize;

  /**
   * Minimum number of shifts of shifted until fixed and shifted are disjoint.
   * @param fixed the bits that stay in place
   * @param shifted the bits that get shifted
   * @param intersection fixed & shifted (computed by the caller)
   */
  [[nodiscard]] size_t GetMinimumNumberOfShifts(uint64_t fixed, uint64_t shifted, uint64_t intersection) const {
    size_t shifts = 0;
    while (intersection != 0) {
      // lowest colliding bit: skip the whole run of set bits of shifted it hits,
      // the run length is capped at 63 to keep the shift defined, a longer run takes another iteration
      const uint32_t lowest_conflict = CountTrailingZeros64(intersection);
      const uint32_t run_length = CountTrailingZeros64(~(shifted >> lowest_conflict) | (1ULL << 63U));
      shifted >>= run_length;
      shifts += run_length;
      intersection = shifted & fixed;
    }

    return shifts;
  }

  [[nodiscard]] uint64_t GetUnderlyingIntegerAtPosition(const size_t byte_position, const size_t bit_position) const {
    if (bit_position == 0) {
      return bits_[byte_position];
    }

    if (byte_position + 1 < bits_.size()) {
      return (bits_[byte_position] >> bit_position) | (bits_[byte_position + 1] << (64 - bit_position));
    }

    return bits_[byte_position] >> bit_position;
  }
};

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_BIT_VECTOR_H_
