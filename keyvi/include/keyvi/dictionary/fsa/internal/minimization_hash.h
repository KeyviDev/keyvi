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
 * minimization_hash.h
 *
 *  Created on: Apr 28, 2014
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_MINIMIZATION_HASH_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_MINIMIZATION_HASH_H_

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "keyvi/dictionary/fsa/internal/intrinsics.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

/**
 * A memory-efficient (multi-)set that can return an "equal" object (as opposed to "same").
 * This consumes less memory than standard collections.
 * When looking up a key, the key may be of a different type, but it must be possible to map it
 * to an entry of type T.
 * It is a multi-set in that it can contain more than one "equal" object, but it will only
 * return the first one.
 *
 * @tparam T the type of entry.
 */

template <class T>
class MinimizationHash final {
 public:
  struct MemoryLimitConfiguration final {
   public:
    MemoryLimitConfiguration(const size_t memory_limit, const size_t generations,
                             const size_t maximum_number_of_items_per_table)
        : best_fit_memory_limit(memory_limit),
          best_fit_generations(generations),
          best_fit_maximum_number_of_items_per_table(maximum_number_of_items_per_table) {}

    size_t best_fit_memory_limit;
    size_t best_fit_generations;
    size_t best_fit_maximum_number_of_items_per_table;
  };

  MinimizationHash() : MinimizationHash(3) {}

  explicit MinimizationHash(const size_t step_size, const size_t overflow_limit = 8) {
    hash_size_step_ = std::min(step_size, hash_max_size_step_);
    original_hash_size_step_ = hash_size_step_;
    overflow_limit_ = overflow_limit;
    max_cookie_size_ = T::GetMaxCookieSize();
    Clear();
  }

  MemoryLimitConfiguration FindMemoryLimitConfigurationForLRUCache(const size_t memory_limit, const size_t min,
                                                                   const size_t max) const {
    size_t best_fit_memory_limit = 0;
    size_t best_fit_generations = 0;
    size_t best_fit_maximum_number_of_items_per_table = 0;

    const size_t min_memory_limit =
        (hash_size_step_table_[hash_min_size_step_] + (hash_size_step_table_[hash_min_size_step_] >> 2)) * sizeof(T) *
        min;

    if (min_memory_limit > memory_limit) {
      throw std::invalid_argument("memory limit too low, for the given parameters the limit must be at least " +
                                  std::to_string(min_memory_limit) + " bytes");
    }

    // try to find a good number of generations (between given minimum and maximum) with equal size given the memory
    // Limit
    for (size_t i = min; i <= max; ++i) {
      size_t maximum_number_of_items = 0;

      // find the value that fits to it in the HashmapSteptable
      for (size_t step = hash_min_size_step_ + 1; step < hash_max_size_step_; ++step) {
        // the memory usage is the size of the hashtable itself and the size of the array for the overflow buckets which
        // is the number of buckets divided by 4.
        size_t item_forecast_for_hashtable =
            hash_size_step_table_[step] + std::min(hash_size_step_table_[step] >> 2, max_cookie_size_);

        size_t memory_usage_forecast = item_forecast_for_hashtable * sizeof(T) * i;

        if (memory_limit < memory_usage_forecast) {
          maximum_number_of_items = hash_size_step_table_[step - 1];
          break;
        }
      }

      // calculate memory usage
      size_t usage = (maximum_number_of_items + (maximum_number_of_items >> 2)) * sizeof(T) * i;
      if (usage > best_fit_memory_limit) {
        best_fit_memory_limit = usage;
        best_fit_generations = i;
        best_fit_maximum_number_of_items_per_table = static_cast<size_t>(maximum_number_of_items * load_factor_);
      }
    }

    if (best_fit_maximum_number_of_items_per_table == 0) {
      size_t maximum_number_of_items = hash_size_step_table_[hash_max_size_step_ - 1];
      best_fit_memory_limit = (maximum_number_of_items + (maximum_number_of_items >> 2)) * sizeof(T) * max;
      best_fit_generations = max;
      best_fit_maximum_number_of_items_per_table = static_cast<size_t>(maximum_number_of_items * load_factor_);
    }

    return MemoryLimitConfiguration(best_fit_memory_limit, best_fit_generations,
                                    best_fit_maximum_number_of_items_per_table);
  }

  /**
   * Remove all entries from the hash table
   */
  void Clear() {
    const size_t hash_size = hash_size_step_table_[original_hash_size_step_];
    const size_t overflow_entries_size = std::min(hash_size >> 2U, max_cookie_size_);

    // free the old tables first to not increase the peak memory usage, if an allocation fails the hash table can only
    // be destructed
    entries_ = std::vector<T>();
    overflow_entries_ = std::vector<T>();
    entries_ = std::vector<T>(hash_size);
    overflow_entries_ = std::vector<T>(overflow_entries_size);

    hash_size_step_ = original_hash_size_step_;
    hash_size_ = hash_size;
    rehash_limit_ = static_cast<int>(hash_size_ * load_factor_);
    overflow_entries_size_ = overflow_entries_size;
    memory_usage_ = (hash_size_ + overflow_entries_size_) * sizeof(T);
    Reset();
  }

  /**
   * Removes all entries from the hashtable without recreating the table.
   */
  void Reset() {
    std::fill(entries_.begin(), entries_.end(), T());
    count_ = 0;
    overflow_count_ = 1;
  }

  /**
   * Perform a hash lookup. If the hash values are equal,
   * the key's equality operator is called upon each entry with the same hash value.
   * @tparam EqualityType a type that can be used for comparison (must implement a get_hashcode and operator=)
   * @param key key for lookup
   * @return the equal state or an empty value
   */
  template <typename EqualityType>
  inline const T Get(EqualityType& key) const {  // NOLINT
    size_t bucket = GetBucket(key.GetHashcode());

    T entry = entries_[bucket];
    while (!entry.IsEmpty()) {
      if (key == entry) {
        return (entry);
      }

      size_t overflowBucket = entry.GetCookie();
      if (overflowBucket != 0) {
        entry = overflow_entries_[overflowBucket];
      } else {
        return T();
      }
    }

    return T();
  }

  /**
   * Perform a hash lookup. If the hash values are equal,
   * the key's equality operator is called upon each entry with the same hash value.
   * @param key key for lookup
   * @param other another instance of MinimizationHash to move the entry to
   * @return the equal state or an empty value
   */
  template <typename EqualityType>
  inline const T GetAndMove(EqualityType& key, MinimizationHash<T>* other) {  // NOLINT
    size_t bucket = GetBucket(key.GetHashcode());
    T entry = entries_[bucket];

    if (!entry.IsEmpty()) {
      size_t overflow_bucket;
      if (key == entry) {
        // delete the old entry
        overflow_bucket = entry.GetCookie();
        if (overflow_bucket != 0) {
          // overwrite with the entry from overflow
          entries_[bucket] = overflow_entries_[overflow_bucket];
        }

        entry.SetCookie(0);
        other->Add(entry);
        return entry;
      }

      // check for more items in overflow
      overflow_bucket = entry.GetCookie();
      if (overflow_bucket != 0) {
        entry = overflow_entries_[overflow_bucket];
        if (key == entry) {
          // disconnect this entry
          entries_[bucket].SetCookie(entry.GetCookie());

          entry.SetCookie(0);
          other->Add(entry);
          return entry;
        }

        // search further in overflowEntries
        overflow_bucket = entry.GetCookie();
        entry = overflow_entries_[overflow_bucket];

        while (!entry.IsEmpty()) {
          if (key == entry) {
            entry.SetCookie(0);
            other->Add(entry);

            return entry;
          }

          overflow_bucket = entry.GetCookie();
          entry = overflow_entries_[overflow_bucket];
        }
      }
    }

    return T();
  }

  /**
   * Return the number of items in the hash.
   * @return number of items.
   */
  size_t Size() const { return count_; }

  /**
   * Add this entry. This does not test whether the object is already contained in the hash.
   * @param key The key to add.
   */
  inline void Add(const T key) {
    Insert(key);

    // do not increment count in insert as it is used for rehashing
    ++count_;

    // check condition for re-hashing: count reaches limit
    if (count_ > rehash_limit_ && hash_size_step_ < hash_max_size_step_) {
      GrowAndRehash();
    }

    // check condition for re-hashing: overflow reaches limit
    if (overflow_count_ == overflow_entries_size_ && overflow_entries_size_ < max_cookie_size_ &&
        hash_size_step_ < hash_max_size_step_) {
      GrowAndRehash();
    }
  }

  size_t GetMemoryUsage() const { return (memory_usage_); }

  /**
   * Hint the CPU to load the bucket for the given hashcode into the cache, e.g. before adding an entry.
   * @param hashcode the hashcode of a key
   */
  void Prefetch(int64_t hashcode) const { internal::Prefetch(&entries_[GetBucket(hashcode)]); }

 private:
  /**
   * Map a hashcode to a bucket using multiply-shift (fastrange) instead of a modulo.
   *
   * fastrange uses the high bits of the hashcode, the multiplication with an odd constant moves entropy of weak
   * hash functions into the high bits.
   *
   * @param hashcode the hashcode, only the lower 32 bits are used
   * @return the bucket, in the range [0, hash_size_)
   */
  [[nodiscard]] size_t GetBucket(int64_t hashcode) const {
    // all hash sizes are smaller than 2^32, so the result is always smaller than hash_size_
    const uint32_t mixed = static_cast<uint32_t>(hashcode) * 0x9E3779B1U;
    return static_cast<size_t>((static_cast<uint64_t>(mixed) * hash_size_) >> 32U);
  }

  /// magic constants definition of good hash table sizes
  const size_t hash_size_step_table_[23] = {997,       2029,      4079,       8171,       16363,     32749,
                                            65519,     131041,    262127,     524269,     1048559,   2097133,
                                            4194287,   8388587,   16777199,   33554393,   67108837,  134217689,
                                            268435399, 536870879, 1073741789, 2147483629, 4294967291};

  /// Load factor of the hash table, used to calculate the rehashLimit.
  const float load_factor_ = 0.6;

  /// minimum size of the hash_table
  const size_t hash_min_size_step_ = 1;

  /// maximum size of the hash table
  const size_t hash_max_size_step_ = 22;

  /// Size of hash table at construction
  size_t original_hash_size_step_ = 0;

  /// the current step of the hash table
  size_t hash_size_step_ = 0;

  /// Size of the current hash table
  size_t hash_size_ = 0;

  /// limit of current hashtable
  size_t rehash_limit_ = 0;

  /// the actual data storage
  std::vector<T> entries_;

  /// overflow data storage for colliding entries
  std::vector<T> overflow_entries_;

  /// number of items in the data
  size_t count_ = 0;

  /// number of items in the overflow buffer
  size_t overflow_count_ = 0;

  /// number of slots uses in overflow buffer
  size_t overflow_entries_size_ = 0;

  /// limit the number of overflows to avoid long overflow chains
  size_t overflow_limit_ = 0;

  /// max size of a cookie used for overflow
  size_t max_cookie_size_ = 0;

  /// memory used by hash and overflow table
  size_t memory_usage_ = 0;

  inline void Insert(const T key) {
    size_t bucket = GetBucket(key.GetHashcode());

    if (entries_[bucket].IsEmpty()) {
      entries_[bucket] = key;
    } else {
      // overflow handling

      // overflowing is limited to the address space in PrivateUse, if we run out we drop the entries
      if (overflow_count_ == max_cookie_size_) {
        return;
      }

      size_t overflowBucket = entries_[bucket].GetCookie();

      if (overflowBucket == 0) {
        entries_[bucket].SetCookie(overflow_count_);
        overflow_entries_[overflow_count_++] = key;
      } else {
        size_t number_of_overflows = 0;
        while (overflow_entries_[overflowBucket].GetCookie() != 0 && number_of_overflows < overflow_limit_) {
          overflowBucket = overflow_entries_[overflowBucket].GetCookie();
          ++number_of_overflows;
        }

        if (number_of_overflows == overflow_limit_) {
          TRACE("Drop entry to avoid overflow");
          return;
        }

        overflow_entries_[overflowBucket].SetCookie(overflow_count_);
        overflow_entries_[overflow_count_++] = key;
      }
    }
  }

  /**
   * Enlarge the hash table: make larger and re-hash
   */
  inline void GrowAndRehash() {
    TRACE("Re-size hash table(type: %s): size: %zd, overflow size: %zd entries:%zd, collisions: %zd", typeid(T).name(),
          hash_size_, overflow_entries_size_, count_, overflow_count_);

    // allocate before changing any member, if an allocation fails the hash table stays unchanged
    const size_t hash_size = hash_size_step_table_[hash_size_step_ + 1];
    const size_t overflow_entries_size = std::min(hash_size >> 2U, max_cookie_size_);
    std::vector<T> new_entries(hash_size);
    std::vector<T> new_overflow_entries(overflow_entries_size);

    const std::vector<T> old_entries = std::exchange(entries_, std::move(new_entries));
    const std::vector<T> old_overflow_entries = std::exchange(overflow_entries_, std::move(new_overflow_entries));
    const size_t old_overflow_count = overflow_count_;

    ++hash_size_step_;
    hash_size_ = hash_size;
    rehash_limit_ = static_cast<int>(hash_size_ * load_factor_);
    overflow_entries_size_ = overflow_entries_size;
    overflow_count_ = 1;

    memory_usage_ = (hash_size_ + overflow_entries_size_) * sizeof(T);

    for (T entry : old_entries) {
      if (!entry.IsEmpty()) {
        // clear PrivateUse
        entry.SetCookie(0);
        Insert(entry);
      }
    }

    // overflowEntries[0] does not exist, therefore starting with 1
    for (size_t i = 1; i < old_overflow_count; ++i) {
      T entry = old_overflow_entries[i];

      // clear PrivateUse
      entry.SetCookie(0);
      Insert(entry);
    }
  }
};
} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_MINIMIZATION_HASH_H_
