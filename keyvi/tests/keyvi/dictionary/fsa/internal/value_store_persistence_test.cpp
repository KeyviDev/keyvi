/* * keyvi - A key value store.
 *
 * Copyright 2025 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include "keyvi/dictionary/fsa/internal/value_store_persistence.h"

#include <cstddef>
#include <cstdint>
#include <string>

#include <boost/filesystem/operations.hpp>
#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/memory_map_manager.h"
#include "keyvi/testing/temp_path.h"
#include "keyvi/util/vint.h"

namespace keyvi::dictionary::fsa::internal {

BOOST_AUTO_TEST_SUITE(ValueStorePersistenceTests)

BOOST_AUTO_TEST_CASE(FlaggedCompare) {
  const boost::filesystem::path path(testing::UniqueTempPath());
  boost::filesystem::create_directory(path);
  {
    // the 2nd large value crosses a chunk boundary (like in value stores, a value spans at most 2 chunks)
    MemoryMapManager persistence(100000, path, "flagged compare test");

    // a short value, a value with a 2 byte length prefix and a value longer than the length kept in RawPointer
    for (const size_t size : {size_t{10}, size_t{100}, size_t{70000}}) {
      const std::string value(size, 'a');
      const std::string other_value = std::string(size - 1, 'a') + 'b';

      for (const bool stored_flag : {false, true}) {
        const uint64_t offset = persistence.GetSize();
        std::string length_prefix;
        keyvi::util::encodeFlaggedVarInt(size, stored_flag, &length_prefix);
        persistence.Append(length_prefix.data(), length_prefix.size());
        persistence.Append(value.data(), value.size());

        for (const bool flag : {false, true}) {
          const RawPointerForCompareFlagged<MemoryMapManager> same(value.data(), size, flag, &persistence);
          const RawPointer<> stored(offset, same.GetHashcode(), size);
          BOOST_CHECK_EQUAL(flag == stored_flag, same == stored);

          // same hashcode (collision), but different bytes or a different length
          const RawPointerForCompareFlagged<MemoryMapManager> other(other_value.data(), size, flag, &persistence);
          BOOST_CHECK(!(other == RawPointer<>(offset, other.GetHashcode(), size)));
          const RawPointerForCompareFlagged<MemoryMapManager> shorter(value.data(), size - 1, flag, &persistence);
          BOOST_CHECK(!(shorter == RawPointer<>(offset, shorter.GetHashcode(), size)));
        }
      }
    }
  }
  boost::filesystem::remove_all(path);
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal
