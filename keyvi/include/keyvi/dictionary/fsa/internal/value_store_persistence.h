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
 * value_store_persistence.h
 *
 *  Created on: Mar 11, 2016
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PERSISTENCE_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PERSISTENCE_H_

#include <cstdint>
#include <functional>
#include <limits>
#include <string>

#include "keyvi/util/hash.h"
#include "keyvi/util/vint.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

template <class HashCodeTypeT = int32_t>
struct RawPointer final {
 public:
  RawPointer() : offset_(0), hashcode_(0), length_(0) {}

  RawPointer(uint64_t offset, HashCodeTypeT hashcode, size_t length)
      : offset_(offset), hashcode_(hashcode), length_(length) {
    if (length > std::numeric_limits<uint16_t>::max()) {
      length_ = std::numeric_limits<uint16_t>::max();
    }
  }

  HashCodeTypeT GetHashcode() const { return hashcode_; }

  uint64_t GetOffset() const { return offset_; }

  uint16_t GetLength() const { return length_; }

  int GetCookie() const { return cookie_; }

  void SetCookie(int value) { cookie_ = static_cast<uint16_t>(value); }

  bool IsEmpty() const { return offset_ == 0 && hashcode_ == 0 && length_ == 0; }

  bool operator==(const RawPointer& l) { return offset_ == l.offset_; }

  static size_t GetMaxCookieSize() { return MaxCookieSize; }

 private:
  static const size_t MaxCookieSize = 0xFFFF;

  uint64_t offset_;
  HashCodeTypeT hashcode_;
  uint16_t length_;
  uint16_t cookie_ = 0;
};

template <class PersistenceT, class HashCodeTypeT = int32_t>
struct RawPointerForCompare final {
 public:
  RawPointerForCompare(const char* value, size_t value_size, PersistenceT* persistence)
      : value_(value),
        value_size_(value_size),
        persistence_(persistence),
        hashcode_(static_cast<HashCodeTypeT>(keyvi::util::HashBytes(value, value_size))) {
    TRACE("hashcode %lld", static_cast<long long>(hashcode_));  // NOLINT(runtime/int)
  }

  HashCodeTypeT GetHashcode() const { return hashcode_; }

  bool operator==(const RawPointer<HashCodeTypeT>& l) const {
    TRACE("check equality, 1st hashcode");

    // First filter - check if hash code  is the same
    if (l.GetHashcode() != hashcode_) {
      return false;
    }

    TRACE("check equality, 2nd length");
    size_t length_l = l.GetLength();

    if (length_l < std::numeric_limits<uint16_t>::max()) {
      if (length_l != value_size_) {
        return false;
      }

      TRACE("check equality, 3rd buffer %d %d %d", l.GetOffset(), value_size_, keyvi::util::getVarintLength(length_l));
      // we know the length, skip the length byte and compare the value
      return persistence_->Compare(l.GetOffset() + keyvi::util::getVarIntLength(length_l),
                                   reinterpret_cast<const void*>(value_), value_size_);
    }

    // we do not know the length, first get it, then compare
    if (persistence_->GetAddressQuickTestOk(l.GetOffset(), 8)) {
      length_l = keyvi::util::decodeVarInt(reinterpret_cast<uint8_t*>(persistence_->GetAddress(l.GetOffset())));
    } else {
      char buf[8];
      persistence_->GetBuffer(l.GetOffset(), buf, 8);

      length_l = keyvi::util::decodeVarInt(reinterpret_cast<uint8_t*>(buf));
    }

    if (length_l != value_size_) {
      return false;
    }

    TRACE("check equality, 3rd buffer %d %d", l.GetOffset(), value_size_);
    return persistence_->Compare(l.GetOffset() + keyvi::util::getVarIntLength(length_l),
                                 reinterpret_cast<const void*>(value_), value_size_);
  }

 private:
  const char* value_;
  size_t value_size_;
  PersistenceT* persistence_;
  HashCodeTypeT hashcode_;
};

/**
 * Comparison for value stores with a flagged length prefix (see keyvi::util::encodeFlaggedVarInt), the flag is part of
 * the value: values with the same bytes but a different flag are different.
 */
template <class PersistenceT, class HashCodeTypeT = int32_t>
struct RawPointerForCompareFlagged final {
 public:
  RawPointerForCompareFlagged(const char* value, size_t value_size, bool flag, PersistenceT* persistence)
      : value_(value),
        value_size_(value_size),
        flag_(flag),
        persistence_(persistence),
        hashcode_(static_cast<HashCodeTypeT>(keyvi::util::HashBytes(value, value_size))) {
    TRACE("hashcode %lld", static_cast<long long>(hashcode_));  // NOLINT(runtime/int)
  }

  HashCodeTypeT GetHashcode() const { return hashcode_; }

  bool operator==(const RawPointer<HashCodeTypeT>& stored) const {
    TRACE("check equality, 1st hashcode");

    // First filter - check if hash code  is the same
    if (stored.GetHashcode() != hashcode_) {
      return false;
    }

    TRACE("check equality, 2nd length");
    if (stored.GetLength() < std::numeric_limits<uint16_t>::max()) {
      if (stored.GetLength() != value_size_) {
        return false;
      }

      TRACE("check equality, 3rd buffer %d %d", stored.GetOffset(), value_size_);
      // we know the length, so the length prefix only differs in the flag, which is in the 1st byte: compare the 1st
      // byte, skip the rest of the length prefix and compare the value
      const auto first_byte = static_cast<char>(keyvi::util::getFlaggedVarIntFirstByte(value_size_, flag_));
      return persistence_->Compare(stored.GetOffset(), &first_byte, 1) &&
             persistence_->Compare(stored.GetOffset() + keyvi::util::getFlaggedVarIntLength(value_size_), value_,
                                   value_size_);
    }

    // we do not know the length (large values), compare the length prefix (length and flag), then the value
    if (value_size_ < std::numeric_limits<uint16_t>::max()) {
      return false;
    }
    std::string length_prefix;
    keyvi::util::encodeFlaggedVarInt(value_size_, flag_, &length_prefix);

    TRACE("check equality, 3rd buffer %d %d", stored.GetOffset(), value_size_);
    return persistence_->Compare(stored.GetOffset(), length_prefix.data(), length_prefix.size()) &&
           persistence_->Compare(stored.GetOffset() + length_prefix.size(), value_, value_size_);
  }

 private:
  const char* value_;
  size_t value_size_;
  bool flag_;
  PersistenceT* persistence_;
  HashCodeTypeT hashcode_;
};

/**
 * Comparison for the string value store which does not use length prefixes
 */
template <class PersistenceT, class HashCodeTypeT = int32_t>
struct RawPointerForCompareString final {
 public:
  RawPointerForCompareString(const char* value, size_t value_size, PersistenceT* persistence)
      : value_(value),
        value_size_(value_size),
        persistence_(persistence),
        hashcode_(static_cast<HashCodeTypeT>(keyvi::util::HashBytes(value, value_size))) {
    TRACE("hashcode %lld", static_cast<long long>(hashcode_));  // NOLINT(runtime/int)
  }

  HashCodeTypeT GetHashcode() const { return hashcode_; }

  bool operator==(const RawPointer<HashCodeTypeT>& l) const {
    TRACE("check equality, 1st hashcode");

    // First filter - check if hash code  is the same
    if (l.GetHashcode() != hashcode_) {
      return false;
    }

    TRACE("check equality, 2nd length");
    if (l.GetLength() != value_size_) {
      return false;
    }

    TRACE("check equality, 3rd buffer %d %d", l.GetOffset(), value_size_);

    return persistence_->Compare(l.GetOffset(), reinterpret_cast<const void*>(value_), value_size_);
  }

 private:
  const char* value_;
  size_t value_size_;
  PersistenceT* persistence_;
  HashCodeTypeT hashcode_;
};

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PERSISTENCE_H_
